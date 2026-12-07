#include "vega.h"
#include "stm32g4xx_hal.h"
/* Fixed top 256 bytes of SRAM excluded from both linkers and startup .bss. */
volatile VegaRetained vega_retained __attribute__((section(".retained")));
void vega_retain_save(void)
{
    vega_retained.magic=VEGA_RETAIN_MAGIC;
    vega_retained.check=~(vega_retained.magic^vega_retained.enter^vega_retained.failures^vega_retained.pending);
    __DMB();
}
void vega_retain_load(uint32_t flags)
{
    if((flags&RCC_CSR_BORRSTF) || vega_retained.magic!=VEGA_RETAIN_MAGIC ||
       vega_retained.check!=~(vega_retained.magic^vega_retained.enter^vega_retained.failures^vega_retained.pending)) {
        vega_retained.enter=0; vega_retained.failures=0; vega_retained.pending=0;
    } else if(vega_retained.pending || (flags&(RCC_CSR_IWDGRSTF|RCC_CSR_WWDGRSTF))) {
        if(vega_retained.failures<3) vega_retained.failures++;
    }
    vega_retain_save();
}
void vega_app_healthy(void)
{
    vega_retained.pending=0; vega_retained.failures=0; vega_retain_save();
}
