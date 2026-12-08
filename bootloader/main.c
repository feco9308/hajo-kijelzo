#include "vega.h"
#include "stm32g4xx_hal.h"
static IWDG_HandleTypeDef watchdog;
static void safe_lcd(void)
{
    __HAL_RCC_GPIOA_CLK_ENABLE(); __HAL_RCC_GPIOB_CLK_ENABLE();
    HAL_GPIO_WritePin(GPIOA,GPIO_PIN_4|GPIO_PIN_5|GPIO_PIN_7,GPIO_PIN_RESET);
    HAL_GPIO_WritePin(GPIOB,GPIO_PIN_0|GPIO_PIN_1,GPIO_PIN_RESET);
    GPIO_InitTypeDef g={0}; g.Mode=GPIO_MODE_OUTPUT_PP; g.Speed=GPIO_SPEED_FREQ_LOW;
    g.Pin=GPIO_PIN_4|GPIO_PIN_5|GPIO_PIN_7; HAL_GPIO_Init(GPIOA,&g);
    g.Pin=GPIO_PIN_0|GPIO_PIN_1; HAL_GPIO_Init(GPIOB,&g);
}
__attribute__((naked,noreturn)) static void branch_to_app(uint32_t sp __attribute__((unused)),uint32_t pc __attribute__((unused)))
{
    __asm volatile("msr msp, r0\n movs r2, #0\n msr control, r2\n isb\n cpsie i\n bx r1");
}
static void jump(void)
{
    vega_retained.pending=1; vega_retain_save();
    HAL_RCC_DeInit();
    __disable_irq();
    SysTick->CTRL=0; SysTick->LOAD=0; SysTick->VAL=0;
    for(unsigned i=0;i<8;i++) {NVIC->ICER[i]=0xFFFFFFFFU; NVIC->ICPR[i]=0xFFFFFFFFU;}
    SCB->ICSR=SCB_ICSR_PENDSTCLR_Msk|SCB_ICSR_PENDSVCLR_Msk;
    /* Keep CAN transceiver TXD recessive throughout peripheral reset and LCD startup. */
    HAL_GPIO_WritePin(GPIOA,GPIO_PIN_12,GPIO_PIN_SET);
    GPIO_InitTypeDef tx={0}; tx.Pin=GPIO_PIN_12; tx.Mode=GPIO_MODE_OUTPUT_PP;
    HAL_GPIO_Init(GPIOA,&tx);
    __HAL_RCC_FDCAN_FORCE_RESET(); __HAL_RCC_FDCAN_RELEASE_RESET();
    __HAL_RCC_RNG_FORCE_RESET(); __HAL_RCC_RNG_RELEASE_RESET();
    SCB->VTOR=VEGA_APP_BASE; __DSB(); __ISB();
    const uint32_t *v=(const uint32_t *)VEGA_APP_BASE;
    branch_to_app(v[0],v[1]);
}
int main(void)
{
    uint32_t reset=RCC->CSR;
    HAL_Init(); safe_lcd(); vega_retain_load(reset); __HAL_RCC_CLEAR_RESET_FLAGS();
    /* Default reset HSI16 bus clock is shared with the existing application. */
    watchdog.Instance=IWDG; watchdog.Init.Prescaler=IWDG_PRESCALER_256;
    watchdog.Init.Reload=4095; watchdog.Init.Window=IWDG_WINDOW_DISABLE;
    if(HAL_IWDG_Init(&watchdog)!=HAL_OK) for(;;) { }
    bool can_ok=vega_can_init(true);
    /* If validation itself repeatedly faulted, do not keep touching the bad
     * image. A fresh authenticated update can still repair the application. */
    bool valid=vega_retained.failures<3 && vega_boot_app_valid();
    vega_can_set_app_valid(valid);
    uint32_t start=HAL_GetTick();
    for(;;) {
        HAL_IWDG_Refresh(&watchdog);
        if(can_ok) vega_can_poll();
        if(HAL_GetTick()-start>=500 && valid && !vega_can_stay()) jump();
    }
}
void SysTick_Handler(void) {HAL_IncTick();}
void NMI_Handler(void)
{
    /* A reset during a flash doubleword write can leave an ECC fault. A bad
     * application must not trap the bootloader in the weak default NMI loop.
     * Clear the hardware flag, latch failure, let validation reject the image.
     * Unexpected NMI remains fatal and is followed by watchdog recovery. */
    if(__HAL_FLASH_GET_FLAG(FLASH_FLAG_ECCD)) {
        vega_flash_ecc_fault=true; __HAL_FLASH_CLEAR_FLAG(FLASH_FLAG_ECCD); return;
    }
    for(;;) { }
}
void _init(void) { }
void _fini(void) { }
