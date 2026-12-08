#ifndef BSP_UART_H
#define BSP_UART_H

#include "stm32f4xx_hal.h"

typedef struct
{
    uint32_t received_bytes;
    uint32_t error_events;
    uint32_t overrun_errors;
    uint32_t framing_errors;
    uint32_t noise_errors;
    uint32_t parity_errors;
    uint32_t buffer_overflow;
    uint32_t buffer_peak;
    uint32_t last_error_flags;
    uint32_t queued_bytes;
} BspUartRxStats;

HAL_StatusTypeDef BSP_UartInit(void);
HAL_StatusTypeDef BSP_UartPrintf(const char *format, ...);
/* 从 ISR 填充的队列取字节：HAL_BUSY=空，HAL_ERROR=参数错误。 */
HAL_StatusTypeDef BSP_UartPollByte(uint8_t *byte);
void BSP_UartGetRxStats(BspUartRxStats *stats);
void BSP_UartRxIRQHandler(void);

#endif
