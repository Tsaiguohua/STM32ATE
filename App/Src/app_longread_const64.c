/* Dedicated read-only long-read control. Never add this entry to normal HOST_A. */
#if !defined(ATE_LONGREAD_CONST64) || ATE_LONGREAD_CONST64 != 1
#error "CONST64 entry requires its isolated CONST64 target."
#endif
#include "app_baseline.h"
#include "ate_config.h"
#include "ate_target_image.h"
#include "app_image_verify.h"
#include "app_swd_test.h"
#include "bsp_board.h"
#include "bsp_uart.h"
#include <string.h>

#if !defined(ATE_LONGREAD_CONTROL) || ATE_LONGREAD_CONTROL != 1
#error "Long-read control requires its isolated build target."
#endif
#if ATE_BOARD_ROLE != ATE_ROLE_HOST_A || defined(ATE_HOST_RTOS) || !ATE_HOST_SWD_DIAGNOSTIC_ONLY
#error "Long-read control must be read-only HOST_A without RTOS."
#endif

static uint32_t s_led_ms,s_log_ms,s_heartbeat,s_reset_flags;
static uint8_t s_command;

static void check_tx(HAL_StatusTypeDef status)
{if (status!=HAL_OK) {BSP_BoardFatal(ATE_FAULT_UART_TX);}}

static void print_info(void)
{
    check_tx(BSP_UartPrintf("HOST_A boot, version=" ATE_FIRMWARE_VERSION "-BM-C64\r\n"));
    check_tx(BSP_UartPrintf("HCLK=%lu PCLK1=%lu PCLK2=%lu ResetFlags=0x%08lX\r\n",
        (unsigned long)HAL_RCC_GetHCLKFreq(),(unsigned long)HAL_RCC_GetPCLK1Freq(),
        (unsigned long)HAL_RCC_GetPCLK2Freq(),(unsigned long)s_reset_flags));
    check_tx(BSP_UartPrintf("UID=%08lX-%08lX-%08lX, Flash=%u KB\r\n",
        (unsigned long)HAL_GetUIDw0(),(unsigned long)HAL_GetUIDw1(),(unsigned long)HAL_GetUIDw2(),
        (unsigned int)*(const uint16_t *)FLASHSIZE_BASE));
    check_tx(BSP_UartPrintf("[HOST_A] CONTROL MODE=BAREMETAL READ_ONLY; profile=CONST64; shared SWD/image code, no RTOS/UI/TF/deploy\r\n"));
}

static void print_help(void)
{
    check_tx(BSP_UartPrintf("v=IMAGE_VERIFY j=LAST_RESULT p=PONG i=INFO u=UART_STATS ?=HELP; fixed64, a/writes disabled\r\n"));
}

static void print_uart_stats(void)
{
    BspUartRxStats stats;BSP_UartGetRxStats(&stats);
    check_tx(BSP_UartPrintf("[HOST_A] UART rx_errors=%lu ore=%lu fe=%lu ne=%lu pe=%lu drop=%lu\r\n",
        (unsigned long)stats.error_events,(unsigned long)stats.overrun_errors,
        (unsigned long)stats.framing_errors,(unsigned long)stats.noise_errors,
        (unsigned long)stats.parity_errors,(unsigned long)stats.buffer_overflow));
}

/* Both comparison profiles start with no pending write/recovery operation. */
void App_SwdTestGetReport(SwdTestReport *report)
{if (report!=NULL) {memset(report,0,sizeof(*report));}}

void App_BaselineInit(uint32_t reset_flags)
{
    s_reset_flags=reset_flags;s_heartbeat=0U;s_command=0U;
    BSP_LedSet(BSP_LED_HEARTBEAT,0U);BSP_LedSet(BSP_LED_ROLE,0U);
    Swd_Init();print_info();print_help();
    s_led_ms=HAL_GetTick();s_log_ms=s_led_ms;
}

void App_BaselinePoll(void)
{
    uint8_t byte;uint32_t now=HAL_GetTick();
    if ((uint32_t)(now-s_led_ms)>=ATE_LED_INTERVAL_MS)
    {s_led_ms=now;BSP_LedToggleHeartbeat();}
    if ((uint32_t)(now-s_log_ms)>=ATE_LOG_INTERVAL_MS)
    {
        BspUartRxStats stats;s_log_ms=now;++s_heartbeat;BSP_UartGetRxStats(&stats);
        check_tx(BSP_UartPrintf("[HOST_A] CONTROL heartbeat=%lu uptime_ms=%lu rx_errors=%lu drop=%lu\r\n",
            (unsigned long)s_heartbeat,(unsigned long)now,(unsigned long)stats.error_events,
            (unsigned long)stats.buffer_overflow));
    }
    if (BSP_UartPollByte(&byte)!=HAL_OK) {return;}
    switch (byte)
    {
        case 'v':s_command=byte;(void)App_ImageVerifyRun();break;
        case 'a':check_tx(BSP_UartPrintf("[HOST_A] CONTROL REFUSED cmd=0x61; CONST64 has no slow mode\r\n"));break;
        case 'j':
        {
            ImageVerifyReport report;App_ImageVerifyGetReport(&report);
            check_tx(BSP_UartPrintf("[HOST_A] CONTROL JOB cmd=0x%02X result=%u phase=%s bytes=%lu/%lu; no RTOS stack stats\r\n",
                (unsigned int)s_command,(unsigned int)report.result,report.stage!=NULL ? report.stage : "READY",
                (unsigned long)report.bytes_verified,(unsigned long)ATE_TARGET_IMAGE_BYTES));
            break;
        }
        case 'p':check_tx(BSP_UartPrintf("[HOST_A] PONG\r\n"));break;
        case 'i':print_info();break;
        case 'u':print_uart_stats();break;
        case '?':print_help();break;
        case '\r':case '\n':break;
        default:
            check_tx(BSP_UartPrintf("[HOST_A] CONTROL REFUSED cmd=0x%02X; read-only long-read control\r\n",(unsigned int)byte));
            break;
    }
}
