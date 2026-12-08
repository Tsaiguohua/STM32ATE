#include "bsp_board.h"

volatile uint32_t g_ate_fault_code = 0U;

void BSP_BoardInit(void)
{
    GPIO_InitTypeDef gpio = {0};

    __HAL_RCC_GPIOF_CLK_ENABLE();
    __HAL_RCC_GPIOB_CLK_ENABLE();

    /* 先写 ODR，再切输出，避免初始化时出现一次点亮或误选中。 */
    HAL_GPIO_WritePin(BSP_LED_PORT,
                      BSP_LED_HEARTBEAT | BSP_LED_ROLE, GPIO_PIN_SET);
    gpio.Pin = BSP_LED_HEARTBEAT | BSP_LED_ROLE;
    gpio.Mode = GPIO_MODE_OUTPUT_PP;
    gpio.Pull = GPIO_NOPULL;
    gpio.Speed = GPIO_SPEED_FREQ_LOW;
    HAL_GPIO_Init(BSP_LED_PORT, &gpio);

    HAL_GPIO_WritePin(BSP_FLASH_CS_PORT, BSP_FLASH_CS_PIN, GPIO_PIN_SET);
    gpio.Pin = BSP_FLASH_CS_PIN;
    HAL_GPIO_Init(BSP_FLASH_CS_PORT, &gpio);
}

void BSP_LedSet(uint16_t pin, uint8_t on)
{
    HAL_GPIO_WritePin(BSP_LED_PORT, pin,
                      on != 0U ? GPIO_PIN_RESET : GPIO_PIN_SET);
}

void BSP_LedToggleHeartbeat(void)
{
    HAL_GPIO_TogglePin(BSP_LED_PORT, BSP_LED_HEARTBEAT);
}

void BSP_BoardFatal(AteFaultCode code)
{
    g_ate_fault_code = (uint32_t)code;
    __disable_irq();
    BSP_BoardInit();
    BSP_LedSet(BSP_LED_HEARTBEAT | BSP_LED_ROLE, 1U);
    /* 初始化或处理器异常时，两个状态 LED 常亮，保留现场供调试。 */
    while (1)
    {
        __NOP();
    }
}
