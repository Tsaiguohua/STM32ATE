#include "mock_hal.h"
#include "bsp_uart.h"

USART_TypeDef g_mock_usart1;
uint32_t g_mock_primask;
uint32_t g_mock_irq_enabled;
uint32_t g_mock_enabled_it;
uint32_t g_mock_irq_priority;
static uint8_t s_sr_was_read;
static uint8_t s_inject_tx_tail;

uint32_t Mock_ReadRegister(volatile uint32_t *reg)
{
    uint32_t value = *reg;
    if (reg == &g_mock_usart1.SR)
    {
        s_sr_was_read = 1U;
    }
    else if ((reg == &g_mock_usart1.DR) && (s_sr_was_read != 0U))
    {
        g_mock_usart1.SR &= ~(USART_SR_RXNE | USART_SR_ORE | USART_SR_FE |
                               USART_SR_NE | USART_SR_PE);
        s_sr_was_read = 0U;
    }
    return value;
}

void Mock_InjectRx(uint32_t status, uint8_t byte)
{
    g_mock_usart1.SR = status;
    g_mock_usart1.DR = byte;
    if ((g_mock_irq_enabled != 0U) && (g_mock_primask == 0U))
    {
        BSP_UartRxIRQHandler();
    }
}

void Mock_InjectCrLfDuringNextTx(void) { s_inject_tx_tail=1U; }
void HAL_GPIO_Init(void *port, GPIO_InitTypeDef *gpio) { (void)port; (void)gpio; }
HAL_StatusTypeDef HAL_UART_Init(UART_HandleTypeDef *uart)
{
    (void)uart;
    g_mock_enabled_it = 0U;
    return HAL_OK;
}
HAL_StatusTypeDef HAL_UART_Transmit(UART_HandleTypeDef *uart, uint8_t *data,
                                   uint16_t length, uint32_t timeout)
{
    (void)uart; (void)data; (void)length; (void)timeout;
    /* 模拟主循环正在阻塞 TX 时到来的两个 RX 字节，执行真实 BSP ISR。 */
    if (s_inject_tx_tail != 0U)
    {
        s_inject_tx_tail = 0U;
        Mock_InjectRx(USART_SR_RXNE, '\r');
        Mock_InjectRx(USART_SR_RXNE, '\n');
    }
    return HAL_OK;
}
void HAL_NVIC_DisableIRQ(int irq) { (void)irq; g_mock_irq_enabled=0U; }
void HAL_NVIC_ClearPendingIRQ(int irq) { (void)irq; }
void HAL_NVIC_SetPriority(int irq, uint32_t priority, uint32_t subpriority)
{ (void)irq; (void)subpriority; g_mock_irq_priority=priority; }
void HAL_NVIC_EnableIRQ(int irq) { (void)irq; g_mock_irq_enabled=1U; }
