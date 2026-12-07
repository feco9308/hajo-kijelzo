#include "vega.h"
#include "stm32g4xx_hal.h"
#include <string.h>
static uint32_t written;
static uint8_t pair[8];
static bool program(uint32_t address,const void *data,size_t count)
{
    /* No API can program bootloader or identity page. All writes doubleword aligned. */
    if(address<VEGA_APP_BASE || address>=VEGA_CONFIG_BASE || (address&7U) ||
       !count || (count&7U) || count>VEGA_CONFIG_BASE-address) return false;
    if(HAL_FLASH_Unlock()!=HAL_OK) return false;
    bool ok=true;
    for(size_t i=0;i<count && ok;i+=8) {
        uint64_t word; memcpy(&word,(const uint8_t *)data+i,8);
        ok=HAL_FLASH_Program(FLASH_TYPEPROGRAM_DOUBLEWORD,address+(uint32_t)i,word)==HAL_OK;
        if(ok) ok=memcmp((const void *)(uintptr_t)(address+i),(const uint8_t *)data+i,8)==0;
    }
    HAL_FLASH_Lock(); return ok;
}
static bool erase_page(uint32_t address)
{
    if(address<VEGA_APP_BASE || address>=VEGA_CONFIG_BASE || (address&2047U)) return false;
    FLASH_EraseInitTypeDef e={0}; uint32_t error;
    e.TypeErase=FLASH_TYPEERASE_PAGES; e.Banks=FLASH_BANK_1;
    e.Page=(address-0x08000000U)/2048U; e.NbPages=1;
    if(HAL_FLASH_Unlock()!=HAL_OK) return false;
    bool ok=HAL_FLASHEx_Erase(&e,&error)==HAL_OK;
    HAL_FLASH_Lock(); return ok;
}
bool vega_boot_app_valid(void)
{
    const VegaConfig *c=(const VegaConfig *)VEGA_CONFIG_BASE;
    const VegaMetadata *m=(const VegaMetadata *)VEGA_META_BASE;
    bool valid=vega_config_valid(c) && m->magic==VEGA_META_MAGIC && m->crc==vega_crc(m,56) &&
               vega_image_valid(&m->image,c->key);
    return valid && !vega_flash_ecc_fault;
}
bool vega_flash_start(const VegaManifest *m)
{
    if(!vega_manifest_valid(m)) return false;
    /* Invalidate the old commit BEFORE any application page is touched. */
    if(!erase_page(VEGA_META_BASE)) return false;
    for(uint32_t a=VEGA_APP_BASE;a<VEGA_APP_BASE+m->size;a+=2048)
        if(!erase_page(a)) return false;
    vega_flash_ecc_fault=false; written=0; memset(pair,0xFF,8); return true;
}
bool vega_flash_data(uint32_t offset,const uint8_t data[4])
{
    if(offset!=written || offset>VEGA_APP_MAX-4 || (offset&3U)) return false;
    memcpy(pair+(offset&4U),data,4); written+=4;
    return !(written&7U) ? program(VEGA_APP_BASE+written-8,pair,8) : true;
}
bool vega_flash_verify(const VegaManifest *m)
{
    if(!vega_manifest_valid(m) || written!=((m->size+3U)&~3U)) return false;
    if(written&7U) {
        memset(pair+4,0xFF,4);
        if(!program(VEGA_APP_BASE+written-4,pair,8)) return false;
        written+=4; /* VERIFY is called once; protocol caches success. */
    }
    return vega_image_valid(m,((const VegaConfig *)VEGA_CONFIG_BASE)->key);
}
bool vega_flash_finish(const VegaManifest *m)
{
    VegaMetadata meta={0};
    meta.magic=VEGA_META_MAGIC; meta.image=*m; meta.crc=vega_crc(&meta,56);
    /* Validity marker is in first doubleword; write it LAST. */
    if(!program(VEGA_META_BASE+8,(const uint8_t *)&meta+8,56)) return false;
    return program(VEGA_META_BASE,&meta,8) && vega_boot_app_valid();
}
