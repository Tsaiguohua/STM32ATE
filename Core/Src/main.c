#include "main.h"
#include "bsp_board.h"
#include "bsp_uart.h"
#include "app_baseline.h"
#if defined(ATE_HOST_RTOS)
#include "app_host_runtime.h"
#endif

int main(void)
{
    uint32_t reset_flags = RCC->CSR;

    if (HAL_Init() != HAL_OK)
    {
        BSP_BoardFatal(ATE_FAULT_HAL_INIT);
    }

    /* 先设置 LED 和 SPI Flash 片选默认态，方便识别初始化失败。 */
    BSP_BoardInit();
    SystemClock_Config();

    if (BSP_UartInit() != HAL_OK)
    {
        BSP_BoardFatal(ATE_FAULT_UART_INIT);
    }

    App_BaselineInit(reset_flags);
    __HAL_RCC_CLEAR_RESET_FLAGS();

#if defined(ATE_HOST_RTOS)
    App_RuntimeStart();
#endif
    while (1)
    {
        App_BaselinePoll();
    }
}

void SystemClock_Config(void)
{
    RCC_OscInitTypeDef osc = {0};
    RCC_ClkInitTypeDef clock = {0};

    /* 正点原子资料：HSE 为 8 MHz；PLL 输出 168 MHz。 */
    __HAL_RCC_PWR_CLK_ENABLE();
    __HAL_PWR_VOLTAGESCALING_CONFIG(PWR_REGULATOR_VOLTAGE_SCALE1);

    osc.OscillatorType = RCC_OSCILLATORTYPE_HSE;
    osc.HSEState = RCC_HSE_ON;
    osc.PLL.PLLState = RCC_PLL_ON;
    osc.PLL.PLLSource = RCC_PLLSOURCE_HSE;
    osc.PLL.PLLM = HSE_VALUE / 1000000U;
    osc.PLL.PLLN = 336U;
    osc.PLL.PLLP = RCC_PLLP_DIV2;
    osc.PLL.PLLQ = 7U;
    if (HAL_RCC_OscConfig(&osc) != HAL_OK)
    {
        BSP_BoardFatal(ATE_FAULT_OSCILLATOR);
    }

    clock.ClockType = RCC_CLOCKTYPE_SYSCLK | RCC_CLOCKTYPE_HCLK |
                      RCC_CLOCKTYPE_PCLK1 | RCC_CLOCKTYPE_PCLK2;
    clock.SYSCLKSource = RCC_SYSCLKSOURCE_PLLCLK;
    clock.AHBCLKDivider = RCC_SYSCLK_DIV1;
    clock.APB1CLKDivider = RCC_HCLK_DIV4;
    clock.APB2CLKDivider = RCC_HCLK_DIV2;
    if (HAL_RCC_ClockConfig(&clock, FLASH_LATENCY_5) != HAL_OK)
    {
        BSP_BoardFatal(ATE_FAULT_CLOCK_SWITCH);
    }
}
