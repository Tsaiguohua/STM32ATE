/* Isolated CONST64 copy. Keep the normal SWD port unchanged. */
#include "bsp_swd_port.h"
#include "ate_config.h"
#include "stm32f4xx_hal.h"

#if ATE_BOARD_ROLE != ATE_ROLE_HOST_A
#error "bsp_swd_port.c is only built for HOST_A."
#endif

#if !defined(ATE_LONGREAD_CONST64) || ATE_LONGREAD_CONST64 != 1 || ATE_SWD_DELAY_LOOPS != 64U
#error "CONST64 port requires its isolated profile and fixed 64 delay."
#endif

#define SWD_PORT GPIOC
#define SWD_CLOCK_PIN GPIO_PIN_0
#define SWD_DATA_PIN GPIO_PIN_1
#define SWD_RESET_PIN GPIO_PIN_2
static uint32_t s_delay_loops=ATE_SWD_DELAY_LOOPS;
static uint8_t s_port_open;

void BSP_SwdPortDirection(uint8_t output)
{
    GPIO_InitTypeDef gpio = {0};
    gpio.Pin = SWD_DATA_PIN;
    gpio.Mode = output != 0U ? GPIO_MODE_OUTPUT_PP : GPIO_MODE_INPUT;
    gpio.Pull = GPIO_PULLUP;
    gpio.Speed = GPIO_SPEED_FREQ_LOW;
    /* 时钟为低，先准备高电平再接管数据线，不产生采样沿。 */
    if (output != 0U)
    {
        HAL_GPIO_WritePin(SWD_PORT, SWD_DATA_PIN, GPIO_PIN_SET);
    }
    HAL_GPIO_Init(SWD_PORT, &gpio);
}

void BSP_SwdPortInit(void)
{
    GPIO_InitTypeDef gpio = {0};
    __HAL_RCC_GPIOC_CLK_ENABLE();
    /* NRST只拉低或释放，绝不推挽输出高。此版本不主动复位B。 */
    HAL_GPIO_WritePin(SWD_PORT, SWD_RESET_PIN, GPIO_PIN_SET);
    gpio.Pin = SWD_RESET_PIN;
    gpio.Mode = GPIO_MODE_OUTPUT_OD;
    gpio.Pull = GPIO_NOPULL;
    gpio.Speed = GPIO_SPEED_FREQ_LOW;
    HAL_GPIO_Init(SWD_PORT, &gpio);
    BSP_SwdPortClose();
}

void BSP_SwdPortOpen(void)
{
    GPIO_InitTypeDef gpio = {0};
    HAL_GPIO_WritePin(SWD_PORT, SWD_CLOCK_PIN, GPIO_PIN_RESET);
    gpio.Pin = SWD_CLOCK_PIN;
    gpio.Mode = GPIO_MODE_OUTPUT_PP;
    gpio.Pull = GPIO_NOPULL;
    gpio.Speed = GPIO_SPEED_FREQ_LOW;
    HAL_GPIO_Init(SWD_PORT, &gpio);
    BSP_SwdPortDirection(1U);
    BSP_SwdPortReset(0U);
    s_port_open=1U;
}

void BSP_SwdPortClose(void)
{
    GPIO_InitTypeDef gpio = {0};
    gpio.Pin = SWD_CLOCK_PIN | SWD_DATA_PIN;
    gpio.Mode = GPIO_MODE_INPUT;
    gpio.Pull = GPIO_NOPULL;
    HAL_GPIO_Init(SWD_PORT, &gpio);
    BSP_SwdPortReset(0U);
    s_port_open=0U;
}

void BSP_SwdPortClock(uint8_t high)
{
    HAL_GPIO_WritePin(SWD_PORT, SWD_CLOCK_PIN,
                      high != 0U ? GPIO_PIN_SET : GPIO_PIN_RESET);
}

void BSP_SwdPortData(uint8_t high)
{
    HAL_GPIO_WritePin(SWD_PORT, SWD_DATA_PIN,
                      high != 0U ? GPIO_PIN_SET : GPIO_PIN_RESET);
}

uint8_t BSP_SwdPortRead(void)
{
    return HAL_GPIO_ReadPin(SWD_PORT, SWD_DATA_PIN) == GPIO_PIN_SET ? 1U : 0U;
}

void BSP_SwdPortDelay(void)
{
    volatile uint32_t index;
    /* 有限的软件延时，IRQ可延长周期；未用示波器测量前不标称精确SWCLK。 */
    for (index = 0U; index < ATE_SWD_DELAY_LOOPS; ++index)
    {
        __NOP();
    }
}
uint32_t BSP_SwdPortDelayLoops(void) {return s_delay_loops;}
uint8_t BSP_SwdPortSetDelayLoops(uint32_t loops)
{
    if (s_port_open || loops!=ATE_SWD_DELAY_LOOPS) {return 0U;}
    s_delay_loops=loops;return 1U;
}

void BSP_SwdPortReset(uint8_t asserted)
{
    HAL_GPIO_WritePin(SWD_PORT, SWD_RESET_PIN,
                      asserted != 0U ? GPIO_PIN_RESET : GPIO_PIN_SET);
}

uint32_t BSP_SwdPortNowMs(void) { return HAL_GetTick(); }
void BSP_SwdPortSleepMs(uint32_t ms) { HAL_Delay(ms); }
