#include "ate_config.h"
#include "bsp_uart.h"
#include "byte_ring.h"
#include "mock_hal.h"
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

static void test_ring(void)
{
    ByteRing ring;
    uint8_t storage[4];
    uint8_t byte;
    uint32_t i;

    assert(ByteRing_Init(NULL, storage, sizeof(storage)) == 0U);
    assert(ByteRing_Init(&ring, NULL, sizeof(storage)) == 0U);
    assert(ByteRing_Push(&ring, 1U) == 0U);
    assert(ByteRing_Init(&ring, storage, 0U) == 0U);
    assert(ByteRing_Init(&ring, storage, sizeof(storage)) == 1U);
    assert(ByteRing_Pop(&ring, &byte) == 0U);
    for (i=0U; i<4U; ++i) { assert(ByteRing_Push(&ring, (uint8_t)(10U+i)) == 1U); }
    assert(ByteRing_Push(&ring, 99U) == 0U);
    assert(ByteRing_Count(&ring) == 4U);
    assert(ByteRing_Pop(&ring, &byte) == 1U && byte == 10U);
    assert(ByteRing_Pop(&ring, &byte) == 1U && byte == 11U);
    assert(ByteRing_Push(&ring, 14U) == 1U);
    assert(ByteRing_Push(&ring, 15U) == 1U);
    for (i=12U; i<16U; ++i) { assert(ByteRing_Pop(&ring, &byte) == 1U && byte == i); }
    for (i=0U; i<5000U; ++i)
    {
        assert(ByteRing_Push(&ring, (uint8_t)i) == 1U);
        assert(ByteRing_Pop(&ring, &byte) == 1U && byte == (uint8_t)i);
    }
    assert(ByteRing_Init(&ring, storage, 1U) == 1U);
    assert(ByteRing_Push(&ring, 0xFFU) == 1U);
    assert(ByteRing_Push(&ring, 0U) == 0U);
    assert(ByteRing_Pop(&ring, &byte) == 1U && byte == 0xFFU);
    puts("Ring empty/full/FIFO/wrap/one-byte capacity: PASS");
}

static void test_tx_time_receive(void)
{
    BspUartRxStats stats;
    uint8_t byte;

    assert(BSP_UartInit() == HAL_OK);
    assert(g_mock_irq_enabled != 0U);
    assert(g_mock_enabled_it == (UART_IT_RXNE | UART_IT_ERR | UART_IT_PE));
    assert(g_mock_irq_priority == ATE_UART_IRQ_PRIORITY);
    Mock_InjectRx(USART_SR_RXNE, 'p');
    assert(BSP_UartPollByte(&byte) == HAL_OK && byte == 'p');
    Mock_InjectCrLfDuringNextTx();
    assert(BSP_UartPrintf("[HOST_A] PONG\r\n") == HAL_OK);
    assert(BSP_UartPollByte(&byte) == HAL_OK && byte == '\r');
    assert(BSP_UartPollByte(&byte) == HAL_OK && byte == '\n');
    assert(BSP_UartPollByte(&byte) == HAL_BUSY);
    assert(BSP_UartPollByte(NULL) == HAL_ERROR);
    BSP_UartGetRxStats(&stats);
    assert(stats.received_bytes == 3U && stats.error_events == 0U);
    assert(stats.buffer_overflow == 0U && stats.buffer_peak == 2U);
    puts("CR/LF received during blocking PONG TX: PASS");
}

static void test_overflow_and_critical_section(void)
{
    BspUartRxStats stats;
    uint8_t byte;
    uint32_t i;

    assert(BSP_UartInit() == HAL_OK);
    for (i=0U; i<ATE_UART_RX_CAPACITY; ++i) { Mock_InjectRx(USART_SR_RXNE, (uint8_t)i); }
    Mock_InjectRx(USART_SR_RXNE, 99U);
    BSP_UartGetRxStats(&stats);
    assert(stats.queued_bytes == ATE_UART_RX_CAPACITY);
    assert(stats.buffer_peak == ATE_UART_RX_CAPACITY);
    assert(stats.buffer_overflow == 1U && stats.error_events == 0U);
    for (i=0U; i<ATE_UART_RX_CAPACITY; ++i)
    {
        assert(BSP_UartPollByte(&byte) == HAL_OK && byte == (uint8_t)i);
    }
    assert(BSP_UartPollByte(&byte) == HAL_BUSY);
    g_mock_primask=1U;
    BSP_UartGetRxStats(&stats);
    assert(g_mock_primask == 1U);
    assert(BSP_UartPollByte(&byte) == HAL_BUSY && g_mock_primask == 1U);
    g_mock_primask=0U;
    puts("Overflow preserves queued bytes; PRIMASK restored: PASS");
}

static void test_error_classification(void)
{
    BspUartRxStats stats;
    uint8_t byte;

    assert(BSP_UartInit() == HAL_OK);
    Mock_InjectRx(USART_SR_RXNE | USART_SR_ORE | USART_SR_FE | USART_SR_NE | USART_SR_PE, 'p');
    BSP_UartGetRxStats(&stats);
    assert(stats.error_events == 1U && stats.received_bytes == 1U);
    assert(stats.overrun_errors == 1U && stats.framing_errors == 1U);
    assert(stats.noise_errors == 1U && stats.parity_errors == 1U);
    assert(stats.last_error_flags == 0x0FU && stats.queued_bytes == 0U);
    assert(BSP_UartPollByte(&byte) == HAL_BUSY);
    assert(g_mock_usart1.SR == 0U);
    Mock_InjectRx(USART_SR_ORE, 0U);
    BSP_UartGetRxStats(&stats);
    assert(stats.error_events == 2U && stats.overrun_errors == 2U);
    assert(stats.received_bytes == 1U && stats.last_error_flags == USART_SR_ORE);
    puts("Error flags classified; bad bytes discarded; SR/DR clear: PASS");
}

static void test_log_bounds(void)
{
    char too_long[ATE_LOG_BUFFER_SIZE+1U];
    memset(too_long, 'x', sizeof(too_long)-1U);
    too_long[sizeof(too_long)-1U]='\0';
    assert(BSP_UartPrintf("%s", too_long) == HAL_ERROR);
    assert(BSP_UartPrintf("[TARGET_B] heartbeat=%lu, uptime_ms=%lu, rx_errors=%lu, ore=%lu, fe=%lu, ne=%lu, pe=%lu, drop=%lu\r\n",
                           4294967295UL,4294967295UL,4294967295UL,4294967295UL,
                           4294967295UL,4294967295UL,4294967295UL,4294967295UL) == HAL_OK);
    puts("Log overflow rejected; maximum counter heartbeat fits: PASS");
}

int main(void)
{
    test_ring();
    test_tx_time_receive();
    test_overflow_and_critical_section();
    test_error_classification();
    test_log_bounds();
    puts("All native UART/ByteRing tests passed. Hardware timing is not simulated.");
    return 0;
}
