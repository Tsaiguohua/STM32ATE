#ifndef BSP_BOARD_H
#define BSP_BOARD_H

#include "stm32f4xx_hal.h"
#include <stdint.h>

/* 开发指南 V1.3：PF9/PF10 的 LED 由 GPIO 灌电流，低电平点亮。 */
#define BSP_LED_PORT         GPIOF
#define BSP_LED_HEARTBEAT    GPIO_PIN_9
#define BSP_LED_ROLE         GPIO_PIN_10
#define BSP_FLASH_CS_PORT    GPIOB
#define BSP_FLASH_CS_PIN     GPIO_PIN_14

typedef enum
{
    ATE_FAULT_HAL_INIT = 1,
    ATE_FAULT_OSCILLATOR,
    ATE_FAULT_CLOCK_SWITCH,
    ATE_FAULT_UART_INIT,
    ATE_FAULT_UART_TX,
    ATE_FAULT_NMI = 10,
    ATE_FAULT_HARD,
    ATE_FAULT_MEMORY,
    ATE_FAULT_BUS,
    ATE_FAULT_USAGE
} AteFaultCode;

/* 出错时可在 Keil Watch 查看，正常值为 0。 */
extern volatile uint32_t g_ate_fault_code;

void BSP_BoardInit(void);
void BSP_LedSet(uint16_t pin, uint8_t on);
void BSP_LedToggleHeartbeat(void);
void BSP_BoardFatal(AteFaultCode code);

#endif
