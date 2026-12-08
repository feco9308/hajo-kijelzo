#include "vega.h"
#include "stm32g4xx_hal.h"
#include <string.h>
#ifdef VEGA_CAN_APPLICATION
#include "boat_demo.h"
#include "nmea_display.h"
typedef struct {uint32_t id,tick;uint8_t data[8];} NmeaFrame;
static NmeaFrame nmea_queue[64];
static volatile uint32_t nmea_head,nmea_tail;
static NmeaFrame control_queue[32];
static volatile uint32_t control_head,control_tail;
volatile uint32_t nmea_rx_dropped;
static BoatDemoData instrument_data;
static uint8_t instrument_cycle,instrument_mask;
static uint32_t instrument_started;
static void instrument_frame(const uint8_t data[8])
{
    if(data[0]!=1 || data[2]>=8 || data[3]) return;
    if(data[1]!=instrument_cycle || HAL_GetTick()-instrument_started>1000) {
        instrument_cycle=data[1]; instrument_mask=0; instrument_started=HAL_GetTick();
    }
    memcpy((uint8_t *)&instrument_data+4U*data[2],data+4,4);
    instrument_mask|=(uint8_t)(1U<<data[2]);
    if(instrument_mask==255) {
        instrument_mask=0;
        if(boat_demo_data_valid(&instrument_data)) (void)boat_demo_set_data(&instrument_data);
    }
}
#endif

/* Classic CAN, stop-and-wait transport. No RX interrupt performs flash writes.
 * One updater owns a node at a time. Every frame is exactly eight bytes:
 * protocol=1, opcode, fragment/sequence LE16, four payload bytes. */
static FDCAN_HandleTypeDef can;
#ifdef VEGA_CAN_APPLICATION
void FDCAN1_IT0_IRQHandler(void) {HAL_FDCAN_IRQHandler(&can);}
void HAL_FDCAN_RxFifo0Callback(FDCAN_HandleTypeDef *h,uint32_t flags)
{
    if(h->Instance!=FDCAN1) return;
    if(flags&FDCAN_IT_RX_FIFO0_MESSAGE_LOST) nmea_rx_dropped++;
    while(HAL_FDCAN_GetRxFifoFillLevel(h,FDCAN_RX_FIFO0)) {
        FDCAN_RxHeaderTypeDef rx; uint8_t bytes[64];
        if(HAL_FDCAN_GetRxMessage(h,FDCAN_RX_FIFO0,&rx,bytes)!=HAL_OK) break;
        if(rx.IdType!=FDCAN_STANDARD_ID || rx.RxFrameType!=FDCAN_DATA_FRAME ||
           rx.FDFormat!=FDCAN_CLASSIC_CAN || rx.DataLength!=FDCAN_DLC_BYTES_8) continue;
        uint32_t next=(control_head+1U)&31U;
        if(next==control_tail) {nmea_rx_dropped++;continue;}
        control_queue[control_head].id=rx.Identifier;
        control_queue[control_head].tick=HAL_GetTick();
        memcpy(control_queue[control_head].data,bytes,8);
        __DMB(); control_head=next;
    }
}
void HAL_FDCAN_RxFifo1Callback(FDCAN_HandleTypeDef *h,uint32_t flags)
{
    if(h->Instance!=FDCAN1) return;
    if(flags&FDCAN_IT_RX_FIFO1_MESSAGE_LOST) nmea_rx_dropped++;
    while(HAL_FDCAN_GetRxFifoFillLevel(h,FDCAN_RX_FIFO1)) {
        FDCAN_RxHeaderTypeDef rx; uint8_t bytes[64];
        if(HAL_FDCAN_GetRxMessage(h,FDCAN_RX_FIFO1,&rx,bytes)!=HAL_OK) break;
        if(rx.IdType!=FDCAN_EXTENDED_ID || rx.RxFrameType!=FDCAN_DATA_FRAME ||
           rx.FDFormat!=FDCAN_CLASSIC_CAN || rx.DataLength!=FDCAN_DLC_BYTES_8) continue;
        uint32_t next=(nmea_head+1U)&63U;
        if(next==nmea_tail) {nmea_rx_dropped++;continue;}
        nmea_queue[nmea_head].id=rx.Identifier;
        nmea_queue[nmea_head].tick=HAL_GetTick();
        memcpy(nmea_queue[nmea_head].data,bytes,8);
        __DMB(); nmea_head=next;
    }
}
#endif
static RNG_HandleTypeDef rng;
static const VegaConfig *config=(const VegaConfig *)VEGA_CONFIG_BASE;
static bool is_boot,ready,hold,unlocked,active,verified,finished,nonce_valid;
static bool app_valid_cache;
static uint8_t node,nonce[16],control[80];
static uint8_t assembling;
static uint16_t fragment;
static uint32_t last_activity,nonce_time,last_discovery;
#ifdef VEGA_BOOTLOADER
static VegaManifest manifest;
static uint8_t last_data[4];
static uint16_t next_sequence;
#endif
static uint32_t last_error;
#ifdef VEGA_CAN_DIAGNOSTIC
volatile uint32_t vega_probe_psr,vega_probe_ecr;
#endif

static void send_frame(uint8_t command,uint16_t seq,const uint8_t data[4])
{
    uint8_t packet[8]={1,command,(uint8_t)seq,(uint8_t)(seq>>8),0,0,0,0};
    if(data) memcpy(packet+4,data,4);
    FDCAN_TxHeaderTypeDef h={0};
    h.Identifier=0x680U+node; h.IdType=FDCAN_STANDARD_ID; h.TxFrameType=FDCAN_DATA_FRAME;
    h.DataLength=FDCAN_DLC_BYTES_8; h.ErrorStateIndicator=FDCAN_ESI_ACTIVE;
    h.BitRateSwitch=FDCAN_BRS_OFF; h.FDFormat=FDCAN_CLASSIC_CAN;
    h.TxEventFifoControl=FDCAN_NO_TX_EVENTS;
    uint32_t start=HAL_GetTick();
    while(!HAL_FDCAN_GetTxFifoFreeLevel(&can)) {
        if(HAL_GetTick()-start>20) {last_error=V_TIMEOUT; return;}
    }
    if(HAL_FDCAN_AddMessageToTxFifoQ(&can,&h,packet)!=HAL_OK) last_error=V_TIMEOUT;
}
static void response(uint8_t command,const void *data,size_t size)
{
    for(size_t i=0;i<size;i+=4) send_frame(command,(uint16_t)(i/4),(const uint8_t *)data+i);
}
static void result(bool ok,uint32_t value,uint16_t seq)
{
    if(!ok) last_error=value;
    send_frame(ok?V_ACK:V_NACK,seq,(const uint8_t *)&value);
}
static void reset_device(bool enter)
{
    /* Allow ACK to leave the hardware FIFO before reset. */
    uint32_t start=HAL_GetTick();
    while(HAL_FDCAN_GetTxFifoFreeLevel(&can)<3 && HAL_GetTick()-start<100) { }
    vega_retained.enter=enter?1:0; vega_retained.pending=0; vega_retain_save();
    NVIC_SystemReset();
}
static bool authenticate(uint8_t command,const uint8_t *payload,size_t length,const uint8_t tag[32])
{
    if(!nonce_valid || HAL_GetTick()-nonce_time>5000) return false;
    nonce_valid=false; /* Single use, including a failed MAC. */
    uint8_t prefix[23],digest[32];
    memcpy(prefix,"VEGA1",5); prefix[5]=node; prefix[6]=command; memcpy(prefix+7,nonce,16);
    vega_mac(config->key,prefix,sizeof(prefix),payload,length,digest);
    return vega_equal(digest,tag,32);
}
static void execute(uint8_t cmd)
{
    if(cmd==V_ENTER) {
        if(!authenticate(cmd,NULL,0,control)) {result(false,V_AUTH,0); return;}
        result(true,0,0);
        if(!is_boot) reset_device(true);
        hold=true; unlocked=true;
    } else if(cmd==V_START) {
        if(!is_boot || !unlocked) {result(false,V_STATE,0); return;}
        if(!authenticate(cmd,control,48,control+48)) {result(false,V_AUTH,0); return;}
        VegaManifest candidate; memcpy(&candidate,control,sizeof(candidate));
        if(!vega_manifest_valid(&candidate)) {result(false,V_RANGE,0); return;}
#ifdef VEGA_BOOTLOADER
        active=false; verified=false; finished=false;
        app_valid_cache=false;
        if(!vega_flash_start(&candidate)) {result(false,V_FLASH,0); return;}
        manifest=candidate; active=true; next_sequence=0;
        memset(last_data,0,4); result(true,0,0);
#else
        result(false,V_STATE,0);
#endif
    } else if(cmd==V_REBOOT) {
        if(!authenticate(cmd,NULL,0,control) || active) {result(false,V_AUTH,0); return;}
        result(true,0,0); reset_device(false);
    }
}
static unsigned control_length(uint8_t cmd)
{
    return cmd==V_START?80U:(cmd==V_ENTER || cmd==V_REBOOT)?32U:0U;
}
static void packet(uint8_t cmd,uint16_t seq,const uint8_t data[4])
{
    uint32_t now=HAL_GetTick();
    if(cmd==V_DISCOVERY || cmd==V_STATUS) {
        uint8_t status[16]={is_boot?1:2,1,0,(uint8_t)vega_retained.failures};
        const VegaMetadata *m=(const VegaMetadata *)VEGA_META_BASE;
#ifdef VEGA_BOOTLOADER
        status[2]=app_valid_cache?1:0;
#else
        status[2]=1;
#endif
        uint32_t version=VEGA_VERSION;
        uint32_t size=m->magic==VEGA_META_MAGIC?m->image.size:0;
        memcpy(status+4,&size,4); memcpy(status+8,&version,4); memcpy(status+12,&last_error,4);
        response(cmd,status,sizeof(status)); return;
    }
    if(cmd==V_VERSION) {uint32_t v=VEGA_VERSION; response(cmd,&v,4); return;}
    if(cmd==V_CHALLENGE) {
        nonce_valid=false;
        for(unsigned i=0;i<4;i++) {
            uint32_t word;
            if(HAL_RNG_GenerateRandomNumber(&rng,&word)!=HAL_OK) {result(false,V_AUTH,0); return;}
            memcpy(nonce+4*i,&word,4);
        }
        nonce_valid=true; nonce_time=now;
        response(cmd,nonce,sizeof(nonce)); return;
    }
    unsigned length=control_length(cmd);
    if(length) {
        if(seq==0) {assembling=cmd; fragment=0;}
        if(cmd!=assembling || seq!=fragment || (unsigned)seq*4U>=length) {
            assembling=0; result(false,V_SEQUENCE,seq); return;
        }
        memcpy(control+(unsigned)seq*4U,data,4); fragment++;
        /* Idle timeout must not erase a partially received control message
         * on the next poll after a long quiet period. */
        last_activity=now;
        if((unsigned)fragment*4U==length) {assembling=0; execute(cmd); last_activity=now;}
        return;
    }
#ifdef VEGA_BOOTLOADER
    if(cmd==V_DATA) {
        if(!active || verified) {result(false,V_STATE,seq); return;}
        uint32_t offset=(uint32_t)seq*4U;
        if(seq+1U==next_sequence && vega_equal(data,last_data,4)) {
            last_activity=now; result(true,next_sequence,seq); return;
        }
        if(seq!=next_sequence) {result(false,V_SEQUENCE,seq); return;}
        if(offset>=manifest.size) {result(false,V_RANGE,seq); return;}
        for(unsigned i=0;i<4;i++) if(offset+i>=manifest.size && data[i]!=0xFF) {
            result(false,V_BAD_PACKET,seq); return;
        }
        if(!vega_flash_data(offset,data)) {active=false; result(false,V_FLASH,seq); return;}
        memcpy(last_data,data,4); next_sequence++; last_activity=now;
        result(true,next_sequence,seq); return;
    }
    if(cmd==V_VERIFY) {
        if(!active) {result(false,V_STATE,0); return;}
        if(!verified) verified=vega_flash_verify(&manifest);
        last_activity=now; result(verified,verified?0:V_INTEGRITY,0); return;
    }
    if(cmd==V_FINISH) {
        if(finished) {result(true,0,0); return;}
        if(!active || !verified) {result(false,V_STATE,0); return;}
        if(!vega_flash_finish(&manifest)) {active=false; result(false,V_FLASH,0); return;}
        active=false; finished=true; unlocked=false; app_valid_cache=true;
        vega_retained.failures=0; vega_retained.pending=0; vega_retain_save();
        result(true,0,0); return;
    }
#endif
    result(false,V_BAD_PACKET,seq);
}
bool vega_can_init(bool bootloader)
{
    is_boot=bootloader; ready=false;
#ifdef VEGA_CAN_DIAGNOSTIC
    node=1; /* Probe target has no provisioning and cannot authenticate commands. */
#else
    if(!vega_config_valid(config)) {last_error=V_NOT_PROVISIONED; return false;}
    node=(uint8_t)config->id;
#endif
    __HAL_RCC_GPIOA_CLK_ENABLE();
    /* Hold TX recessive while clock/RNG/FDCAN are still starting. Routing an
     * unclocked AF output to TXD could otherwise disturb the entire bus. */
    GPIO_InitTypeDef g={0}; g.Pin=GPIO_PIN_12; g.Mode=GPIO_MODE_OUTPUT_PP;
    HAL_GPIO_WritePin(GPIOA,GPIO_PIN_12,GPIO_PIN_SET); HAL_GPIO_Init(GPIOA,&g);
    g.Pin=GPIO_PIN_11; g.Mode=GPIO_MODE_AF_PP;
    g.Pull=GPIO_NOPULL; g.Speed=GPIO_SPEED_FREQ_HIGH; g.Alternate=GPIO_AF9_FDCAN1;
    HAL_GPIO_Init(GPIOA,&g);
    RCC_OscInitTypeDef o={0}; o.OscillatorType=RCC_OSCILLATORTYPE_HSI48; o.HSI48State=RCC_HSI48_ON;
    if(HAL_RCC_OscConfig(&o)!=HAL_OK) return false;
    RCC_PeriphCLKInitTypeDef p={0}; p.PeriphClockSelection=RCC_PERIPHCLK_FDCAN|RCC_PERIPHCLK_RNG;
    p.FdcanClockSelection=RCC_FDCANCLKSOURCE_PCLK1; p.RngClockSelection=RCC_RNGCLKSOURCE_HSI48;
    if(HAL_RCCEx_PeriphCLKConfig(&p)!=HAL_OK || HAL_RCC_GetPCLK1Freq()!=16000000U) return false;
    __HAL_RCC_RNG_CLK_ENABLE(); rng.Instance=RNG; rng.Init.ClockErrorDetection=RNG_CED_ENABLE;
    if(HAL_RNG_Init(&rng)!=HAL_OK) return false;
    __HAL_RCC_FDCAN_CLK_ENABLE();
    can.Instance=FDCAN1; can.Init.ClockDivider=FDCAN_CLOCK_DIV1;
    can.Init.FrameFormat=FDCAN_FRAME_CLASSIC; can.Init.Mode=FDCAN_MODE_NORMAL;
    /* No endless retransmit on absent bus; stop-and-wait retries are host controlled. */
    can.Init.AutoRetransmission=DISABLE; can.Init.TransmitPause=DISABLE; can.Init.ProtocolException=DISABLE;
    /* 16 MHz / (4 * (1+13+2)) = 250 kbit/s, sample point 87.5%. */
    can.Init.NominalPrescaler=4; can.Init.NominalSyncJumpWidth=2;
    can.Init.NominalTimeSeg1=13; can.Init.NominalTimeSeg2=2;
    can.Init.DataPrescaler=1; can.Init.DataSyncJumpWidth=1;
    can.Init.DataTimeSeg1=1; can.Init.DataTimeSeg2=1;
    can.Init.StdFiltersNbr=2; can.Init.ExtFiltersNbr=0; can.Init.TxFifoQueueMode=FDCAN_TX_FIFO_OPERATION;
#ifdef VEGA_CAN_APPLICATION
    can.Init.ExtFiltersNbr=4;
#endif
    if(HAL_FDCAN_Init(&can)!=HAL_OK) return false;
    FDCAN_FilterTypeDef f={0}; f.IdType=FDCAN_STANDARD_ID; f.FilterIndex=0;
    f.FilterType=FDCAN_FILTER_DUAL; f.FilterConfig=FDCAN_FILTER_TO_RXFIFO0;
    f.FilterID1=0x600U; f.FilterID2=0x600U+node;
    if(HAL_FDCAN_ConfigFilter(&can,&f)!=HAL_OK) return false;
    f.FilterIndex=1; f.FilterID1=0x400U+node; f.FilterID2=0x400U+node;
    if(HAL_FDCAN_ConfigFilter(&can,&f)!=HAL_OK) return false;
#ifdef VEGA_CAN_APPLICATION
    const uint32_t pgns[4]={130306U,129026U,129283U,129284U};
    f.IdType=FDCAN_EXTENDED_ID; f.FilterType=FDCAN_FILTER_MASK; f.FilterConfig=FDCAN_FILTER_TO_RXFIFO1;
    for(unsigned i=0;i<4;i++) {
        f.FilterIndex=i; f.FilterID1=pgns[i]<<8; f.FilterID2=0x03FFFF00U;
        if(HAL_FDCAN_ConfigFilter(&can,&f)!=HAL_OK) return false;
    }
    nmea_head=0; nmea_tail=0; control_head=0; control_tail=0;
    HAL_NVIC_SetPriority(FDCAN1_IT0_IRQn,3,0); HAL_NVIC_EnableIRQ(FDCAN1_IT0_IRQn);
    if(HAL_FDCAN_ActivateNotification(&can,FDCAN_IT_RX_FIFO1_NEW_MESSAGE|FDCAN_IT_RX_FIFO1_MESSAGE_LOST|
        FDCAN_IT_RX_FIFO0_NEW_MESSAGE|FDCAN_IT_RX_FIFO0_MESSAGE_LOST,0)!=HAL_OK) return false;
#endif
    if(
       HAL_FDCAN_ConfigGlobalFilter(&can,FDCAN_REJECT,FDCAN_REJECT,FDCAN_REJECT_REMOTE,FDCAN_REJECT_REMOTE)!=HAL_OK ||
       HAL_FDCAN_Start(&can)!=HAL_OK) return false;
    g.Pin=GPIO_PIN_12; HAL_GPIO_Init(GPIOA,&g);
    ready=true; last_activity=HAL_GetTick();
    hold=bootloader && (vega_retained.enter || vega_retained.failures>=3);
    vega_retained.enter=0; vega_retain_save();
    return true;
}
void vega_can_poll(void)
{
    if(!ready) return;
#ifdef VEGA_CAN_APPLICATION
    for(unsigned budget=0;budget<64 && nmea_tail!=nmea_head;budget++) {
        __DMB(); NmeaFrame frame=nmea_queue[nmea_tail];
        __DMB(); nmea_tail=(nmea_tail+1U)&63U;
        nmea_receive(&nmea_debug,frame.id,frame.data,frame.tick);
    }
#endif
#ifdef VEGA_CAN_DIAGNOSTIC
    /* Standalone physical test heartbeat, never part of production firmware.
     * ID 0x681, 01 21 counterLE16 43 41 4E 21 (ASCII CAN!). */
    static uint32_t heartbeat_tick;
    static uint16_t heartbeat_count;
    if(HAL_GetTick()-heartbeat_tick>=1000U) {
        const uint8_t signature[4]={'C','A','N','!'};
        heartbeat_tick=HAL_GetTick();
        vega_probe_ecr=can.Instance->ECR;
        vega_probe_psr=can.Instance->PSR;
        /* Permit cable/adapter corrections without reflashing the diagnostic
         * target. Recovery is rate limited to one attempt per second. */
        if(vega_probe_psr&FDCAN_PSR_BO) {
            if(HAL_FDCAN_Stop(&can)!=HAL_OK || HAL_FDCAN_Start(&can)!=HAL_OK) return;
        }
        send_frame(0x21U,heartbeat_count++,signature);
    }
#endif
    if(HAL_GetTick()-last_activity>30000) {
        unlocked=false; active=false; verified=false; finished=false; assembling=0;
        last_activity=HAL_GetTick();
    }
    /* Budget avoids starving USB/LCD when normal bus traffic is present. */
    for(unsigned budget=0;budget<32;budget++) {
#ifdef VEGA_CAN_APPLICATION
        if(control_tail==control_head) break;
        __DMB(); NmeaFrame frame=control_queue[control_tail];
        __DMB(); control_tail=(control_tail+1U)&31U;
        uint32_t identifier=frame.id;
        uint8_t data[8]; memcpy(data,frame.data,8);
        if(data[0]!=1) continue;
#else
        if(!HAL_FDCAN_GetRxFifoFillLevel(&can,FDCAN_RX_FIFO0)) break;
        FDCAN_RxHeaderTypeDef h; uint8_t data[64];
        if(HAL_FDCAN_GetRxMessage(&can,FDCAN_RX_FIFO0,&h,data)!=HAL_OK) return;
        if(h.IdType!=FDCAN_STANDARD_ID || h.RxFrameType!=FDCAN_DATA_FRAME ||
           h.FDFormat!=FDCAN_CLASSIC_CAN || h.DataLength!=FDCAN_DLC_BYTES_8 || data[0]!=1) continue;
        uint32_t identifier=h.Identifier;
#endif
#ifdef VEGA_CAN_APPLICATION
        if(identifier==0x400U+node) {instrument_frame(data); continue;}
#endif
        if(identifier==0x600U) {
            /* Broadcast is read-only and rate limited. */
            if(data[1]!=V_DISCOVERY || HAL_GetTick()-last_discovery<100) continue;
            last_discovery=HAL_GetTick();
            /* Spread simultaneous replies from up to 63 displays so the
             * three-entry TX FIFO is not held behind many higher-priority IDs. */
            HAL_Delay((uint32_t)node*2U);
        } else if(identifier!=0x600U+node) continue;
#ifdef VEGA_CAN_DIAGNOSTIC
        /* Physical-layer probe: nonce-independent four-byte echo, no updater. */
        if(data[1]==0x20U) send_frame(0x20U,(uint16_t)data[2]|((uint16_t)data[3]<<8),data+4);
#else
        packet(data[1],(uint16_t)data[2]|((uint16_t)data[3]<<8),data+4);
#endif
    }
}
bool vega_can_stay(void) {return hold;}
void vega_can_set_app_valid(bool valid) {app_valid_cache=valid;}
