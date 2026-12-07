#include "vega.h"
#include "stm32g4xx_hal.h"
/* First physical CAN test only: no flash programming, no LCD protocol changes.
 * Loaded at the legacy reset address AFTER original firmware is backed up.
 * Echo node 1, request 0x601 / response 0x681, opcode 0x20. */
int main(void)
{
    HAL_Init();
    __HAL_RCC_GPIOA_CLK_ENABLE(); __HAL_RCC_GPIOB_CLK_ENABLE();
    HAL_GPIO_WritePin(GPIOA,GPIO_PIN_4|GPIO_PIN_5|GPIO_PIN_7,GPIO_PIN_RESET);
    HAL_GPIO_WritePin(GPIOB,GPIO_PIN_0|GPIO_PIN_1,GPIO_PIN_RESET);
    GPIO_InitTypeDef g={0}; g.Mode=GPIO_MODE_OUTPUT_PP;
    g.Pin=GPIO_PIN_4|GPIO_PIN_5|GPIO_PIN_7; HAL_GPIO_Init(GPIOA,&g);
    g.Pin=GPIO_PIN_0|GPIO_PIN_1; HAL_GPIO_Init(GPIOB,&g);
    if(!vega_can_init(false)) for(;;) { }
    for(;;) vega_can_poll();
}
void SysTick_Handler(void) {HAL_IncTick();}
void _init(void) { }
void _fini(void) { }
