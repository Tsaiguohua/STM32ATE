#include "bsp_touch.h"
#include "stm32f4xx_hal.h"
#include "bsp_panel_pins.h"
#define SCL BSP_TOUCH_SCL_PIN
#define SDA BSP_TOUCH_SDA_PIN
static volatile uint8_t s_irq;
static uint8_t s_ready,s_pressed;
static uint32_t s_last;
static void pause(void) {volatile uint32_t n;for (n=0U;n<160U;++n) {__NOP();}}
static void data(uint8_t high) {HAL_GPIO_WritePin(GPIOA,SDA,high ? GPIO_PIN_SET : GPIO_PIN_RESET);pause();}
static uint8_t clock(uint8_t high)
{
    uint32_t n;HAL_GPIO_WritePin(GPIOA,SCL,high ? GPIO_PIN_SET : GPIO_PIN_RESET);pause();
    if (high) {for (n=0U;n<1000U;++n) {if (HAL_GPIO_ReadPin(GPIOA,SCL)==GPIO_PIN_SET) {return 1U;}}return 0U;}return 1U;
}
static uint8_t start(void) {data(1U);if (!clock(1U)) {return 0U;}data(0U);return clock(0U);}
static void stop(void) {data(0U);(void)clock(1U);data(1U);}
static uint8_t write_byte(uint8_t byte)
{
    uint32_t n;uint8_t ack;
    for (n=0U;n<8U;++n) {data((byte&0x80U)!=0U);if (!clock(1U)) {return 0U;}(void)clock(0U);byte<<=1U;}
    data(1U);if (!clock(1U)) {return 0U;}ack=HAL_GPIO_ReadPin(GPIOA,SDA)==GPIO_PIN_RESET;(void)clock(0U);return ack;
}
static uint8_t read_byte(uint8_t *byte,uint8_t ack)
{
    uint32_t n;uint8_t value=0U;data(1U);
    for (n=0U;n<8U;++n) {if (!clock(1U)) {return 0U;}value=(uint8_t)((value<<1U)|(HAL_GPIO_ReadPin(GPIOA,SDA)==GPIO_PIN_SET));(void)clock(0U);}
    data(!ack);if (!clock(1U)) {return 0U;}(void)clock(0U);data(1U);*byte=value;return 1U;
}
static uint8_t read_regs(uint8_t reg,uint8_t *bytes,uint32_t count)
{
    uint32_t n;uint8_t ok=start() && write_byte(0x2AU) && write_byte(reg) && start() && write_byte(0x2BU);
    for (n=0U;ok && n<count;++n) {ok=read_byte(&bytes[n],n+1U<count);}stop();return ok;
}
uint8_t BSP_TouchInit(uint8_t *chip_id)
{
    GPIO_InitTypeDef gpio={0};uint8_t id=0U,ok;
    __HAL_RCC_GPIOA_CLK_ENABLE();__HAL_RCC_GPIOB_CLK_ENABLE();__HAL_RCC_GPIOE_CLK_ENABLE();
    HAL_GPIO_WritePin(GPIOA,SCL|SDA,GPIO_PIN_SET);gpio.Pin=SCL|SDA;gpio.Mode=GPIO_MODE_OUTPUT_OD;
    gpio.Pull=GPIO_PULLUP;gpio.Speed=GPIO_SPEED_FREQ_LOW;HAL_GPIO_Init(GPIOA,&gpio);
    HAL_GPIO_WritePin(GPIOE,GPIO_PIN_5,GPIO_PIN_SET);gpio.Pin=GPIO_PIN_5;gpio.Mode=GPIO_MODE_OUTPUT_PP;gpio.Pull=GPIO_NOPULL;HAL_GPIO_Init(GPIOE,&gpio);
    HAL_GPIO_WritePin(GPIOE,GPIO_PIN_5,GPIO_PIN_RESET);HAL_Delay(10U);HAL_GPIO_WritePin(GPIOE,GPIO_PIN_5,GPIO_PIN_SET);HAL_Delay(100U);
    ok=read_regs(0xA7U,&id,1U);s_ready=ok && id!=0U && id!=0xFFU;*chip_id=id;
    if (s_ready)
    {
        ok=start() && write_byte(0x2AU) && write_byte(0xF9U) && write_byte(5U);stop();s_ready=ok;
        gpio.Pin=GPIO_PIN_1;gpio.Mode=GPIO_MODE_IT_FALLING;gpio.Pull=GPIO_PULLUP;HAL_GPIO_Init(GPIOB,&gpio);
        __HAL_GPIO_EXTI_CLEAR_IT(GPIO_PIN_1);HAL_NVIC_SetPriority(EXTI1_IRQn,7U,0U);HAL_NVIC_EnableIRQ(EXTI1_IRQn);
    }
    s_irq=0U;s_pressed=0U;s_last=HAL_GetTick();return s_ready;
}
uint8_t BSP_TouchRead(BspTouchPoint *point)
{
    uint8_t bytes[6],irq;uint32_t mask=__get_PRIMASK(),now=HAL_GetTick();
    point->pressed=0U;
    if (!s_ready) {return 0U;}
    __disable_irq();irq=s_irq;s_irq=0U;__set_PRIMASK(mask);
    if (!irq && (uint32_t)(now-s_last)<(s_pressed ? 10U : 100U)) {return 2U;}
    s_last=now;
    if (!read_regs(0x01U,bytes,6U)) {s_pressed=0U;return 0U;}
    point->x=(uint16_t)(((bytes[2]&0x0FU)<<8U)|bytes[3]);point->y=(uint16_t)(((bytes[4]&0x0FU)<<8U)|bytes[5]);
    s_pressed=(bytes[1]&0x0FU)==1U && point->x<240U && point->y<280U;point->pressed=s_pressed;return 1U;
}
void BSP_TouchIRQ(void)
{if (__HAL_GPIO_EXTI_GET_IT(GPIO_PIN_1)!=RESET) {__HAL_GPIO_EXTI_CLEAR_IT(GPIO_PIN_1);s_irq=1U;}}
