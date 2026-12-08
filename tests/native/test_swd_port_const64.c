#include "bsp_swd_port.h"
#include "stm32f4xx_hal.h"
#include "ate_config.h"
#include <assert.h>
#include <stdio.h>
GPIO_TypeDef mock_gpioc;
static uint32_t nops,clocks;
void MockNop(void) {++nops;}
void MockClock(void) {++clocks;}
uint32_t HAL_GetTick(void) {return 0U;}
void HAL_Delay(uint32_t ms) {(void)ms;}
void HAL_GPIO_Init(GPIO_TypeDef *port,GPIO_InitTypeDef *g)
{
    assert(port==GPIOC && !(g->Pin&~7U));
    assert(g->Speed==GPIO_SPEED_FREQ_LOW);
    if (g->Pin==GPIO_PIN_2) {assert(g->Mode==GPIO_MODE_OUTPUT_OD && g->Pull==GPIO_NOPULL);}
}
void HAL_GPIO_WritePin(GPIO_TypeDef *port,uint32_t pin,GPIO_PinState state)
{
    assert(port==GPIOC && !(pin&~7U));
    if (pin==GPIO_PIN_2) {assert(state==GPIO_PIN_SET);}
    if (state) {port->odr|=pin;}else {port->odr&=~pin;}
}
GPIO_PinState HAL_GPIO_ReadPin(GPIO_TypeDef *port,uint32_t pin)
{assert(port==GPIOC && pin==GPIO_PIN_1);return (port->odr&pin) ? GPIO_PIN_SET : GPIO_PIN_RESET;}
int main(void)
{
    assert(BSP_SwdPortDelayLoops()==64U);
    assert(!BSP_SwdPortSetDelayLoops(0U) && !BSP_SwdPortSetDelayLoops(65U) && !BSP_SwdPortSetDelayLoops(256U));
    assert(!BSP_SwdPortSetDelayLoops(128U) && BSP_SwdPortDelayLoops()==64U);
    assert(BSP_SwdPortSetDelayLoops(64U));BSP_SwdPortInit();assert(clocks==1U);
    BSP_SwdPortDelay();assert(nops==64U);
    BSP_SwdPortOpen();assert(!BSP_SwdPortSetDelayLoops(64U) && !BSP_SwdPortSetDelayLoops(128U));
    BSP_SwdPortDelay();assert(nops==128U && BSP_SwdPortDelayLoops()==64U);
    BSP_SwdPortClose();assert(BSP_SwdPortSetDelayLoops(64U) && !BSP_SwdPortSetDelayLoops(128U));
    BSP_SwdPortDelay();assert(nops==192U);
    puts("Actual CONST64 port: 64 NOP loops, 128/invalid/open refusal, GPIO/NRST release PASS; no waveform measurement.");
    return 0;
}
