#include "app_baseline.h"
#include "ate_config.h"
#include "app_report_list_const64_profile.h"
#include "app_tf_catalog.h"
#include "app_checks.h"
#include "app_report.h"
#include "app_report_read.h"
#include "app_report_list.h"
#include "bsp_board.h"
#include "bsp_uart.h"
#if ATE_BOARD_ROLE == ATE_ROLE_TARGET_B
#include "bsp_flash.h"
#include "bsp_eeprom.h"
#include "crc32.h"
#include "app_eeprom_test.h"
#include "app_swd_target.h"
#include "ate_swd_contract.h"
#include <string.h>
#else
#include "app_swd_test.h"
#include "app_image_verify.h"
#include "app_flash_backup.h"
#include "app_file_transfer.h"
#include "app_deploy.h"
#include "app_tf_verify.h"
#include "app_tf_prepare.h"
#include "job_guard.h"
#if defined(ATE_HOST_RTOS)
#include "app_host_runtime.h"
#endif
#include "swd_host.h"
#endif

static uint32_t s_reset_flags;
static uint32_t s_last_led_ms;
static uint32_t s_last_log_ms;
static uint32_t s_heartbeat_count;

#if ATE_BOARD_ROLE == ATE_ROLE_TARGET_B
typedef struct
{
    uint32_t jedec_id;
    const char *name;
    uint32_t nominal_mb;
} FlashProfile;

/* NM25Q128EVB 的 ID/容量核对于 SFUD 原项目的芯片表，不推断擦写兼容性。 */
static const FlashProfile s_flash_profiles[] = {
    {0xEF4018U, "W25Q128", 16U},
    {0x522118U, "NM25Q128EVB", 16U}
};
static uint8_t s_eeprom_reference[BSP_EEPROM_CAPACITY_BYTES];
static uint8_t s_eeprom_sample[BSP_EEPROM_CAPACITY_BYTES];

static const FlashProfile *find_flash_profile(uint32_t jedec_id)
{
    uint32_t index;
    for (index = 0U; index < sizeof(s_flash_profiles) / sizeof(s_flash_profiles[0]); ++index)
    {
        if (s_flash_profiles[index].jedec_id == jedec_id)
        {
            return &s_flash_profiles[index];
        }
    }
    return NULL;
}

static void probe_flash_id(void)
{
    BspFlashJedecId id = {0};
    uint32_t first_id = 0U;
    uint32_t raw_id;
    uint32_t sample;
    uint8_t stable = 1U;
    const char *result;
    const FlashProfile *profile;
    HAL_StatusTypeDef status = BSP_FlashInit();

    if (status != HAL_OK)
    {
        if (BSP_UartPrintf("[%s] FLASH result=SPI_INIT_FAIL, hal=%u, error=0x%08lX\r\n",
                           ATE_ROLE_NAME, (unsigned int)status,
                           (unsigned long)BSP_FlashGetError()) != HAL_OK)
        {
            BSP_BoardFatal(ATE_FAULT_UART_TX);
        }
        return;
    }
    if (BSP_UartPrintf("[%s] SPI1 Mode0, clock=%lu Hz, CS=PB14\r\n",
                       ATE_ROLE_NAME, (unsigned long)BSP_FlashGetClockHz()) != HAL_OK)
    {
        BSP_BoardFatal(ATE_FAULT_UART_TX);
    }
    HAL_Delay(ATE_FLASH_SETTLE_DELAY_MS);

    for (sample = 0U; sample < ATE_FLASH_PROBE_READS; ++sample)
    {
        status = BSP_FlashReadJedecId(&id);
        if (status != HAL_OK)
        {
            if (BSP_UartPrintf("[%s] FLASH result=SPI_TRANSFER_FAIL, sample=%lu, hal=%u, error=0x%08lX\r\n",
                               ATE_ROLE_NAME, (unsigned long)(sample + 1U),
                               (unsigned int)status,
                               (unsigned long)BSP_FlashGetError()) != HAL_OK)
            {
                BSP_BoardFatal(ATE_FAULT_UART_TX);
            }
            return;
        }
        raw_id = ((uint32_t)id.manufacturer << 16U) |
                 ((uint32_t)id.memory_type << 8U) | (uint32_t)id.capacity;
        if (sample == 0U)
        {
            first_id = raw_id;
        }
        else if (raw_id != first_id)
        {
            stable = 0U;
        }
        if (BSP_UartPrintf("[%s] FLASH sample=%lu, JEDEC_ID=%02X %02X %02X\r\n",
                           ATE_ROLE_NAME, (unsigned long)(sample + 1U),
                           (unsigned int)id.manufacturer,
                           (unsigned int)id.memory_type,
                           (unsigned int)id.capacity) != HAL_OK)
        {
            BSP_BoardFatal(ATE_FAULT_UART_TX);
        }
        if ((sample + 1U) < ATE_FLASH_PROBE_READS)
        {
            HAL_Delay(ATE_FLASH_SAMPLE_DELAY_MS);
        }
    }

    profile = find_flash_profile(first_id);
    if (stable == 0U)
    {
        result = "UNSTABLE_ID";
    }
    else if ((first_id == 0U) || (first_id == 0xFFFFFFU))
    {
        result = "BAD_ID";
    }
    else if (profile == NULL)
    {
        result = "UNSUPPORTED_ID";
    }
    else
    {
        result = "PASS";
    }
    if (BSP_UartPrintf("[%s] FLASH result=%s, stable=%s, samples=%lu, first_id=0x%06lX\r\n",
                       ATE_ROLE_NAME, result, stable != 0U ? "YES" : "NO",
                       (unsigned long)ATE_FLASH_PROBE_READS,
                       (unsigned long)first_id) != HAL_OK)
    {
        BSP_BoardFatal(ATE_FAULT_UART_TX);
    }
    if ((stable != 0U) && (profile != NULL))
    {
        if (BSP_UartPrintf("[%s] NOR matched=%s, nominal_capacity=%lu MB; ID check only\r\n",
                           ATE_ROLE_NAME, profile->name,
                           (unsigned long)profile->nominal_mb) != HAL_OK)
        {
            BSP_BoardFatal(ATE_FAULT_UART_TX);
        }
    }
}

static void print_eeprom_error(const char *stage, HAL_StatusTypeDef status, uint32_t sample)
{
    if (BSP_UartPrintf("[%s] EEPROM result=%s, sample=%lu, hal=%u, error=0x%08lX\r\n",
                       ATE_ROLE_NAME, stage, (unsigned long)sample,
                       (unsigned int)status, (unsigned long)BSP_EepromGetError()) != HAL_OK)
    {
        BSP_BoardFatal(ATE_FAULT_UART_TX);
    }
}

static void dump_eeprom_reference(void)
{
    uint32_t offset;
    const uint8_t *row;

    for (offset = 0U; offset < BSP_EEPROM_CAPACITY_BYTES; offset += 16U)
    {
        row = &s_eeprom_reference[offset];
        if (BSP_UartPrintf("[%s] EEPROM %02lX: %02X %02X %02X %02X %02X %02X %02X %02X %02X %02X %02X %02X %02X %02X %02X %02X\r\n",
                           ATE_ROLE_NAME, (unsigned long)offset,
                           (unsigned int)row[0], (unsigned int)row[1],
                           (unsigned int)row[2], (unsigned int)row[3],
                           (unsigned int)row[4], (unsigned int)row[5],
                           (unsigned int)row[6], (unsigned int)row[7],
                           (unsigned int)row[8], (unsigned int)row[9],
                           (unsigned int)row[10], (unsigned int)row[11],
                           (unsigned int)row[12], (unsigned int)row[13],
                           (unsigned int)row[14], (unsigned int)row[15]) != HAL_OK)
        {
            BSP_BoardFatal(ATE_FAULT_UART_TX);
        }
    }
}

static void probe_eeprom_read(void)
{
    static const uint8_t crc_check[] = "123456789";
    HAL_StatusTypeDef status;
    uint8_t *buffer;
    uint8_t stable = 1U;
    uint32_t sample;
    uint32_t crc;

    /* 标准测试向量检查 CRC 软件；器件数据一致性另外用逐字节比较。 */
    if (Crc32_Ieee(crc_check, sizeof(crc_check) - 1U) != 0xCBF43926U)
    {
        if (BSP_UartPrintf("[%s] EEPROM result=CRC_SELFTEST_FAIL\r\n", ATE_ROLE_NAME) != HAL_OK)
        {
            BSP_BoardFatal(ATE_FAULT_UART_TX);
        }
        return;
    }
    status = BSP_EepromInit();
    if (status != HAL_OK)
    {
        print_eeprom_error("I2C_INIT_FAIL", status, 0U);
        return;
    }
    status = BSP_EepromCheckReady();
    if (status != HAL_OK)
    {
        print_eeprom_error("DEVICE_NOT_READY", status, 0U);
        return;
    }
    if (BSP_UartPrintf("[%s] EEPROM addr_7bit=0x%02X ACK, I2C1=%lu Hz, SCL=PB8, SDA=PB9\r\n",
                       ATE_ROLE_NAME, (unsigned int)BSP_EEPROM_ADDRESS_7BIT,
                       (unsigned long)ATE_EEPROM_CLOCK_HZ) != HAL_OK)
    {
        BSP_BoardFatal(ATE_FAULT_UART_TX);
    }

    for (sample = 0U; sample < ATE_EEPROM_PROBE_READS; ++sample)
    {
        buffer = sample == 0U ? s_eeprom_reference : s_eeprom_sample;
        status = BSP_EepromRead(0U, buffer, BSP_EEPROM_CAPACITY_BYTES);
        if (status != HAL_OK)
        {
            print_eeprom_error("READ_FAIL", status, sample + 1U);
            return;
        }
        crc = Crc32_Ieee(buffer, BSP_EEPROM_CAPACITY_BYTES);
        if ((sample != 0U) &&
            (memcmp(s_eeprom_reference, buffer, BSP_EEPROM_CAPACITY_BYTES) != 0))
        {
            stable = 0U;
        }
        if (BSP_UartPrintf("[%s] EEPROM sample=%lu, bytes=%u, CRC32=0x%08lX\r\n",
                           ATE_ROLE_NAME, (unsigned long)(sample + 1U),
                           (unsigned int)BSP_EEPROM_CAPACITY_BYTES,
                           (unsigned long)crc) != HAL_OK)
        {
            BSP_BoardFatal(ATE_FAULT_UART_TX);
        }
    }
    if (BSP_UartPrintf("[%s] EEPROM result=%s, stable=%s, samples=%lu, mode=READ_ONLY\r\n",
                       ATE_ROLE_NAME, stable != 0U ? "PASS_READ_ONLY" : "UNSTABLE_DATA",
                       stable != 0U ? "YES" : "NO",
                       (unsigned long)ATE_EEPROM_PROBE_READS) != HAL_OK)
    {
        BSP_BoardFatal(ATE_FAULT_UART_TX);
    }
    /* 完整输出第一份读回数据，供用户备份和选择后续测试区域。 */
    dump_eeprom_reference();
}
#endif

static void print_uart_stats(void)
{
    BspUartRxStats stats;

    BSP_UartGetRxStats(&stats);
    if ((BSP_UartPrintf("[%s] UART rx_bytes=%lu, pending=%lu, peak=%lu, rx_errors=%lu\r\n",
                        ATE_ROLE_NAME, (unsigned long)stats.received_bytes,
                        (unsigned long)stats.queued_bytes,
                        (unsigned long)stats.buffer_peak,
                        (unsigned long)stats.error_events) != HAL_OK) ||
        (BSP_UartPrintf("[%s] UART ore=%lu, fe=%lu, ne=%lu, pe=%lu, drop=%lu, last=0x%02lX\r\n",
                        ATE_ROLE_NAME, (unsigned long)stats.overrun_errors,
                        (unsigned long)stats.framing_errors,
                        (unsigned long)stats.noise_errors,
                        (unsigned long)stats.parity_errors,
                        (unsigned long)stats.buffer_overflow,
                        (unsigned long)stats.last_error_flags) != HAL_OK))
    {
        BSP_BoardFatal(ATE_FAULT_UART_TX);
    }
}

#if ATE_BOARD_ROLE == ATE_ROLE_HOST_A
static HAL_StatusTypeDef print_host_help(void)
{
    return BSP_UartPrintf("REPORT_LIST_CONST64: h=PANEL v=VERIFY t=TF_VERIFY n=FILES z=CHECKS y=REPORT_LIST o=SAVE_REPORT e=READ_HISTORY f=DEPLOY q=RECOVER j=STATS; p/i/u/?=INFO\r\n");
}
#endif

static void print_info(void)
{
    uint16_t flash_kb = *(const uint16_t *)FLASHSIZE_BASE;

    if ((BSP_UartPrintf("%s boot, version=%s\r\n",
                        ATE_ROLE_NAME, APP_REPORT_LIST_CONST64_VERSION) != HAL_OK) ||
        (BSP_UartPrintf("HCLK=%lu Hz, PCLK1=%lu Hz, PCLK2=%lu Hz\r\n",
                        (unsigned long)HAL_RCC_GetHCLKFreq(),
                        (unsigned long)HAL_RCC_GetPCLK1Freq(),
                        (unsigned long)HAL_RCC_GetPCLK2Freq()) != HAL_OK) ||
        (BSP_UartPrintf("UID=%08lX-%08lX-%08lX, Flash=%u KB\r\n",
                        (unsigned long)HAL_GetUIDw0(),
                        (unsigned long)HAL_GetUIDw1(),
                        (unsigned long)HAL_GetUIDw2(),
                        (unsigned int)flash_kb) != HAL_OK) ||
        (BSP_UartPrintf("ResetFlags=0x%08lX, HAL=0x%08lX\r\n",
                        (unsigned long)s_reset_flags,
                        (unsigned long)HAL_GetHalVersion()) != HAL_OK) ||
#if ATE_BOARD_ROLE == ATE_ROLE_TARGET_B
        (BSP_UartPrintf("UART1=115200 8N1; p=PONG, i=INFO, f=FLASH_ID, e=EEPROM_READ, w=EEPROM_TEST, r=RESTORE, u=UART_STATS, ?=HELP\r\n") != HAL_OK))
#else
        (BSP_UartPrintf("UART1=115200 8N1; REPORT_LIST_CONST64 h=PANEL v=VERIFY t=TF_VERIFY n=FILES z=CHECKS y=REPORT_LIST o=SAVE_REPORT e=READ_HISTORY f=DEPLOY q=RECOVER j=STATS\r\n") != HAL_OK))
#endif
    {
        BSP_BoardFatal(ATE_FAULT_UART_TX);
    }
}

void App_BaselineInit(uint32_t reset_flags)
{
    s_reset_flags = reset_flags;
    s_heartbeat_count = 0U;

    /* PF9 是心跳；PF10 常亮表示 B，熄灭表示 A。 */
    BSP_LedSet(BSP_LED_HEARTBEAT, 0U);
    BSP_LedSet(BSP_LED_ROLE, ATE_BOARD_ROLE == ATE_ROLE_TARGET_B ? 1U : 0U);
    print_info();
#if ATE_BOARD_ROLE == ATE_ROLE_TARGET_B
    App_SwdTargetInit();
    if (BSP_UartPrintf("[TARGET_B] SWD_MAILBOX=0x%08lX, reserved=%u, test=0x%08lX, bytes=%u\r\n",
        (unsigned long)ATE_SWD_RESERVED_BASE, (unsigned int)ATE_SWD_RESERVED_BYTES,
        (unsigned long)ATE_SWD_TEST_BASE, (unsigned int)ATE_SWD_TEST_BYTES) != HAL_OK)
    {
        BSP_BoardFatal(ATE_FAULT_UART_TX);
    }
    probe_flash_id();
    probe_eeprom_read();
#else
    Swd_Init();
    if (BSP_UartPrintf("[HOST_A] REPORT_LIST_CONST64 READY PC0=CLK PC1=IO PC2=NRST; fixed64; panel auto; START required; q=pending TF only\r\n") != HAL_OK)
    {
        BSP_BoardFatal(ATE_FAULT_UART_TX);
    }
#endif
    s_last_led_ms = HAL_GetTick();
    s_last_log_ms = s_last_led_ms;
}

void App_BaselinePoll(void)
{
    uint32_t now = HAL_GetTick();
    uint8_t byte;
    HAL_StatusTypeDef rx_status;
    HAL_StatusTypeDef tx_status = HAL_OK;
    BspUartRxStats stats;

#if ATE_BOARD_ROLE == ATE_ROLE_TARGET_B
    App_SwdTargetPoll();
#endif
    /* 无符号差值允许 32 位毫秒计数正常回绕。 */
    if ((uint32_t)(now - s_last_led_ms) >= ATE_LED_INTERVAL_MS)
    {
        s_last_led_ms = now;
        BSP_LedToggleHeartbeat();
    }
#if ATE_BOARD_ROLE == ATE_ROLE_HOST_A
    /* 上传会话优先排空RX，避免心跳阻塞打印挤满128字节队列。 */
    if (App_FileTransferActive()!=0U)
    {
        App_FileTransferPoll();
#if defined(ATE_HOST_RTOS)
        App_RuntimeFilePollEnd();
#endif
        return;
    }
#endif
    if ((uint32_t)(now - s_last_log_ms) >= ATE_LOG_INTERVAL_MS)
    {
        s_last_log_ms = now;
        ++s_heartbeat_count;
        BSP_UartGetRxStats(&stats);
        if (BSP_UartPrintf("[%s] heartbeat=%lu, uptime_ms=%lu, rx_errors=%lu, ore=%lu, fe=%lu, ne=%lu, pe=%lu, drop=%lu\r\n",
                           ATE_ROLE_NAME,
                           (unsigned long)s_heartbeat_count,
                           (unsigned long)now,
                           (unsigned long)stats.error_events,
                           (unsigned long)stats.overrun_errors,
                           (unsigned long)stats.framing_errors,
                           (unsigned long)stats.noise_errors,
                           (unsigned long)stats.parity_errors,
                           (unsigned long)stats.buffer_overflow) != HAL_OK)
        {
            BSP_BoardFatal(ATE_FAULT_UART_TX);
        }
    }

#if defined(ATE_HOST_RTOS)
    rx_status=App_RuntimeTakeCommand(&byte)!=0U ? HAL_OK : BSP_UartPollByte(&byte);
#else
    rx_status = BSP_UartPollByte(&byte);
#endif
    if (rx_status == HAL_OK)
    {
#if ATE_BOARD_ROLE == ATE_ROLE_HOST_A
        if (!App_ReportListCommandAllowed(byte))
        {if (BSP_UartPrintf("[HOST_A] REPORT_LIST_CONST64 REFUSED cmd=0x%02X; h/v/t/n/z/o/e/f/q/j/basic info only\r\n",(unsigned int)byte)!=HAL_OK) {BSP_BoardFatal(ATE_FAULT_UART_TX);}return;}
        if (ATE_HOST_SWD_DIAGNOSTIC_ONLY && !JobGuard_ReadOnlyCommand(byte) && byte!='p' && byte!='i' && byte!='u' && byte!='?' && byte!='j' && byte!='h' && byte!='k' && byte!='X' && byte!='\r' && byte!='\n')
        {if (BSP_UartPrintf("[HOST_A] DIAG REFUSED cmd=0x%02X; target/card writes disabled\r\n",(unsigned int)byte)!=HAL_OK) {BSP_BoardFatal(ATE_FAULT_UART_TX);}return;}
        if (App_DeployPending()!=0U && byte!='q' && byte!='p' && byte!='i' && byte!='u' && byte!='?' && byte!='j' && byte!='h' && byte!='\r' && byte!='\n')
        {
            if (BSP_UartPrintf("[HOST_A] DEPLOY REFUSED_PENDING: keep A powered, use q; other target commands blocked\r\n")!=HAL_OK) { BSP_BoardFatal(ATE_FAULT_UART_TX); }
            return;
        }
#endif
#if defined(ATE_HOST_RTOS)
        if (!App_RuntimeCommandEnter(byte)) {return;}
#endif
        switch (byte)
        {
            case 'p':
                tx_status = BSP_UartPrintf("[%s] PONG\r\n", ATE_ROLE_NAME);
                break;
            case 'i':
                print_info();
                break;
            case 'u':
                print_uart_stats();
                break;
            case '?':
#if ATE_BOARD_ROLE == ATE_ROLE_TARGET_B
                tx_status = BSP_UartPrintf("p=PONG, i=INFO, f=FLASH_ID, e=EEPROM_READ, w=EEPROM_TEST, r=RESTORE, u=UART_STATS, ?=HELP\r\n");
#else
                tx_status = print_host_help();
#endif
                break;
#if ATE_BOARD_ROLE == ATE_ROLE_TARGET_B
            case 'f':
                probe_flash_id();
                break;
            case 'e':
                probe_eeprom_read();
                break;
            case 'w':
                (void)App_EepromTestRun();
                break;
            case 'r':
                (void)App_EepromTestRestore();
                break;
#else
#if defined(ATE_HOST_RTOS)
            case 'j':
                App_RuntimePrintStats();break;
            case 'h':
                App_RuntimePanelRequest();break;
            case 'k':
                if (!App_RuntimePanelColorRequest()) {tx_status=BSP_UartPrintf("[HOST_A] PANEL STATIC_REFUSED busy, file session or pending recovery\r\n");}
                break;
#endif
            case 'X':
                tx_status=BSP_UartPrintf("[HOST_A] LOAD BYE\r\n");
                break;
            case 'b':
                (void)App_DeployRun();
                break;
            case 'q':
                (void)App_DeployRecover();
                break;
            case 'l':
                App_FileTransferStart();
                break;
            case 'c':
                (void)App_SwdFlashInitRun();
                break;
            case 'd':
                (void)App_FlashBackupRun();
                break;
            case 'v':
                (void)App_ImageVerifyRun();
                break;
            case 'a':
                (void)App_ImageVerifySlowRun();
                break;
            case 'e':
                (void)App_ReportReadRun();
                break;
            case 'y':
                (void)App_ReportListRun();
                break;
            case 'o':
                (void)App_ReportRun();
                break;
            case 'z':
                (void)App_ChecksRun();
                break;
            case 'n':
                (void)App_TfCatalogRun();
                break;
            case 't':
                (void)App_TfVerifyRun();
                break;
            case 'g':
                (void)App_TfPrepareRun();
                break;
            case 'f':
                (void)App_TfDeployRun();
                break;
            case 'w':
                (void)App_SwdFlashRun();
                break;
            case 'x':
                (void)App_SwdExecRun();
                break;
            case 's':
                (void)App_SwdTestRun();
                break;
            case 'r':
                (void)App_SwdTestRecover();
                break;
#endif
            case '\r':
            case '\n':
                break;
            default:
                tx_status = BSP_UartPrintf("[%s] RX=0x%02X\r\n",
                                          ATE_ROLE_NAME, (unsigned int)byte);
                break;
        }
#if defined(ATE_HOST_RTOS)
        App_RuntimeCommandLeave(byte);
#endif
        if (tx_status != HAL_OK)
        {
            BSP_BoardFatal(ATE_FAULT_UART_TX);
        }
    }
}
