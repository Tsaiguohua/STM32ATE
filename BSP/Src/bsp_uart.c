#include "bsp_uart.h"
#include "ate_config.h"
#include "byte_ring.h"
#include <stdarg.h>
#include <stdio.h>
#if defined(ATE_HOST_RTOS)
#include "app_host_runtime.h"
#endif

#define UART_RX_ERROR_MASK (USART_SR_ORE | USART_SR_FE | USART_SR_NE | USART_SR_PE)

static UART_HandleTypeDef s_uart;
static ByteRing s_rx_ring;
static uint8_t s_rx_storage[ATE_UART_RX_CAPACITY];
static volatile BspUartRxStats s_rx_stats;

HAL_StatusTypeDef BSP_UartInit(void)
{
    GPIO_InitTypeDef gpio = {0};
    HAL_StatusTypeDef status;

    HAL_NVIC_DisableIRQ(USART1_IRQn);
    if (ByteRing_Init(&s_rx_ring, s_rx_storage, sizeof(s_rx_storage)) == 0U)
    {
        return HAL_ERROR;
    }
    s_rx_stats = (BspUartRxStats){0};

    __HAL_RCC_GPIOA_CLK_ENABLE();
    __HAL_RCC_USART1_CLK_ENABLE();

    gpio.Pin = GPIO_PIN_9 | GPIO_PIN_10;
    gpio.Mode = GPIO_MODE_AF_PP;
    gpio.Pull = GPIO_PULLUP;
    gpio.Speed = GPIO_SPEED_FREQ_VERY_HIGH;
    gpio.Alternate = GPIO_AF7_USART1;
    HAL_GPIO_Init(GPIOA, &gpio);

    s_uart.Instance = USART1;
    s_uart.Init.BaudRate = ATE_UART_BAUDRATE;
    s_uart.Init.WordLength = UART_WORDLENGTH_8B;
    s_uart.Init.StopBits = UART_STOPBITS_1;
    s_uart.Init.Parity = UART_PARITY_NONE;
    s_uart.Init.Mode = UART_MODE_TX_RX;
    s_uart.Init.HwFlowCtl = UART_HWCONTROL_NONE;
    s_uart.Init.OverSampling = UART_OVERSAMPLING_16;
    status = HAL_UART_Init(&s_uart);
    if (status != HAL_OK)
    {
        return status;
    }
    /* 本模块接管 RX IRQ，HAL 仅负责初始化和阻塞 TX。
     * 不同时调用 HAL_UART_Receive/Receive_IT/IRQHandler，避免两套 RX 状态抢 DR。
     */
    __HAL_UART_CLEAR_OREFLAG(&s_uart);
    HAL_NVIC_ClearPendingIRQ(USART1_IRQn);
    HAL_NVIC_SetPriority(USART1_IRQn, ATE_UART_IRQ_PRIORITY, 0U);
    __HAL_UART_ENABLE_IT(&s_uart, UART_IT_RXNE);
    __HAL_UART_ENABLE_IT(&s_uart, UART_IT_ERR);
    __HAL_UART_ENABLE_IT(&s_uart, UART_IT_PE);
    HAL_NVIC_EnableIRQ(USART1_IRQn);
    return HAL_OK;
}

HAL_StatusTypeDef BSP_UartPrintf(const char *format, ...)
{
    char buffer[ATE_LOG_BUFFER_SIZE];
    int length;
    va_list args;

    va_start(args, format);
    length = vsnprintf(buffer, sizeof(buffer), format, args);
    va_end(args);
    if ((length < 0) || ((uint32_t)length >= sizeof(buffer)))
    {
        return HAL_ERROR;
    }

#if defined(ATE_HOST_RTOS)
    {
        HAL_StatusTypeDef status;
        if (!App_RuntimeLogLock()) {return HAL_BUSY;}
        status=HAL_UART_Transmit(&s_uart,(uint8_t *)buffer,(uint16_t)length,ATE_UART_TIMEOUT_MS);
        App_RuntimeLogUnlock();return status;
    }
#else
    /* 裸机第一轮允许有超时的阻塞发送，不在中断中调用。 */
    return HAL_UART_Transmit(&s_uart, (uint8_t *)buffer,
                             (uint16_t)length, ATE_UART_TIMEOUT_MS);
#endif
}

HAL_StatusTypeDef BSP_UartPollByte(uint8_t *byte)
{
    uint32_t primask;
    uint8_t popped;

    if (byte == NULL)
    {
        return HAL_ERROR;
    }
    primask = __get_PRIMASK();
    __disable_irq();
    popped = ByteRing_Pop(&s_rx_ring, byte);
    __set_PRIMASK(primask);
    return popped != 0U ? HAL_OK : HAL_BUSY;
}

void BSP_UartGetRxStats(BspUartRxStats *stats)
{
    uint32_t primask;

    if (stats == NULL)
    {
        return;
    }
    primask = __get_PRIMASK();
    __disable_irq();
    *stats = s_rx_stats;
    stats->queued_bytes = ByteRing_Count(&s_rx_ring);
    __set_PRIMASK(primask);
}

void BSP_UartRxIRQHandler(void)
{
    uint32_t status = READ_REG(USART1->SR);
    uint32_t errors = status & UART_RX_ERROR_MASK;
    uint32_t depth;
    uint8_t byte;

    if ((status & (USART_SR_RXNE | UART_RX_ERROR_MASK)) == 0U)
    {
        return;
    }
    /* 必须先读 SR 再读 DR：同时取数据、清 RXNE 和错误标志。 */
    byte = (uint8_t)(READ_REG(USART1->DR) & 0xFFU);
    if ((status & USART_SR_RXNE) != 0U)
    {
        ++s_rx_stats.received_bytes;
    }
    if (errors != 0U)
    {
        ++s_rx_stats.error_events;
        s_rx_stats.last_error_flags = errors;
        if ((errors & USART_SR_ORE) != 0U) { ++s_rx_stats.overrun_errors; }
        if ((errors & USART_SR_FE) != 0U) { ++s_rx_stats.framing_errors; }
        if ((errors & USART_SR_NE) != 0U) { ++s_rx_stats.noise_errors; }
        if ((errors & USART_SR_PE) != 0U) { ++s_rx_stats.parity_errors; }
        /* 无法保证该字节可靠，不把错误数据当成有效命令。 */
        return;
    }
    if (ByteRing_Push(&s_rx_ring, byte) == 0U)
    {
        ++s_rx_stats.buffer_overflow;
        return;
    }
    depth = ByteRing_Count(&s_rx_ring);
    if (depth > s_rx_stats.buffer_peak)
    {
        s_rx_stats.buffer_peak = depth;
    }
}
