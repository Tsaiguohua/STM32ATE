#include "app_image_verify.h"
#include "app_host_progress.h"
#include "app_swd_test.h"
#include "ate_config.h"
#include "ate_swd_contract.h"
#include "ate_target_identity.h"
#include "ate_target_image.h"
#include "bsp_uart.h"
#include "bsp_swd_port.h"
#include "crc32_stream.h"
#include <string.h>

#if ATE_BOARD_ROLE != ATE_ROLE_HOST_A
#error "app_image_verify.c is only built for HOST_A."
#endif
#if ATE_IMAGE_CHUNK_WORDS < 1U || ATE_IMAGE_CHUNK_WORDS > 256U
#error "Invalid bounded image read buffer."
#endif
#if ATE_TARGET_IMAGE_BYTES < 8U || ATE_TARGET_IMAGE_BYTES > 0x100000U
#error "Expected image must fit the single STM32F407ZG Flash."
#endif

static ImageVerifyReport s_report;
static uint32_t s_buffer[ATE_IMAGE_CHUNK_WORDS];
#define LOG(...) do { if (BSP_UartPrintf(__VA_ARGS__) != HAL_OK) { s_report.log_failed = 1U; } } while (0)

static SwdStatus read_profile(void)
{
    uint32_t dp = 0U, ap = 0U, chip = 0U, capacity = 0U;
    uint32_t uid[3] = {0U}, contract[6] = {0U};
    SwdStats connect_stats;
    SwdStatus status = Swd_Connect(&dp, &ap);
    Swd_GetStats(&connect_stats);
    /* 连接失败也保留原值；未读到的字段仍为0，不能当成有效器件身份。 */
    LOG("[HOST_A] IMAGE CONNECT status=%s, DP=0x%08lX, AP=0x%08lX\r\n",
        Swd_StatusName(status), (unsigned long)dp, (unsigned long)ap);
    LOG("[HOST_A] IMAGE CONNECT_STATS transfers=%lu, last_ack=0x%02lX\r\n",
        (unsigned long)connect_stats.transfers, (unsigned long)connect_stats.last_ack);
    if (status != SWD_OK) { return status; }
    s_report.stage = "READ_CHIP";
    status = Swd_Read32(ATE_SWD_DBGMCU_ADDRESS, &chip);
    if (status != SWD_OK) { return status; }
    s_report.stage = "READ_UID";
    status = Swd_ReadWords(ATE_SWD_UID_ADDRESS, uid, 3U);
    if (status != SWD_OK) { return status; }
    s_report.stage = "READ_CAPACITY";
    status = Swd_Read32(ATE_SWD_FLASH_WORD_ADDRESS, &capacity);
    if (status != SWD_OK) { return status; }
    LOG("[HOST_A] IMAGE UID=%08lX-%08lX-%08lX, Flash=%lu KB\r\n",
        (unsigned long)uid[0], (unsigned long)uid[1], (unsigned long)uid[2],
        (unsigned long)(capacity >> 16U));
    LOG("[HOST_A] IMAGE EXPECTED_UID=%08lX-%08lX-%08lX, DBGMCU=0x%08lX\r\n",
        (unsigned long)ATE_FIXTURE_UID0, (unsigned long)ATE_FIXTURE_UID1,
        (unsigned long)ATE_FIXTURE_UID2, (unsigned long)chip);
    s_report.stage = "CHECK_IDENTITY";
    if ((chip & 0xFFFU) != 0x413U || (capacity >> 16U) != 1024U ||
        uid[0] != ATE_FIXTURE_UID0 || uid[1] != ATE_FIXTURE_UID1 || uid[2] != ATE_FIXTURE_UID2)
    {
        LOG("[HOST_A] IMAGE ID_REJECT chip_match=%u, flash_match=%u, uid_match=%u\r\n",
            (unsigned int)((chip & 0xFFFU) == 0x413U),
            (unsigned int)((capacity >> 16U) == 1024U),
            (unsigned int)(uid[0] == ATE_FIXTURE_UID0 && uid[1] == ATE_FIXTURE_UID1 && uid[2] == ATE_FIXTURE_UID2));
        return SWD_UNSUPPORTED;
    }
    s_report.stage = "READ_CONTRACT";
    status = Swd_ReadWords(ATE_SWD_RESERVED_BASE, contract, 6U);
    if (status != SWD_OK) { return status; }
    LOG("[HOST_A] IMAGE CONTRACT magic=%08lX, inverse=%08lX, version=%lu, base=%08lX, bytes=%lu, counter=%lu\r\n",
        (unsigned long)contract[0], (unsigned long)contract[1], (unsigned long)contract[2],
        (unsigned long)contract[3], (unsigned long)contract[4], (unsigned long)contract[5]);
    s_report.stage = "CHECK_CONTRACT";
    if (contract[0] != ATE_SWD_MAGIC || contract[1] != ~ATE_SWD_MAGIC ||
        contract[2] != ATE_SWD_CONTRACT_VERSION || contract[3] != ATE_SWD_TEST_BASE ||
        contract[4] != ATE_SWD_TEST_BYTES)
    {
        return SWD_UNSUPPORTED;
    }
    s_report.counter_before = contract[5];
    return SWD_OK;
}

ImageVerifyResult App_ImageVerifyRun(void)
{
    uint32_t started = HAL_GetTick();
    uint32_t count, bytes, remaining, next_progress = ATE_IMAGE_PROGRESS_BYTES;
    uint32_t vectors[2] = {0U};
    uint8_t opened = 0U;
    SwdTestReport ram_report;
    SwdStats stats;
    static const char *const names[] = {"NOT_RUN", "PASS", "TEST_FAIL", "REFUSED", "LOG_FAIL"};

    memset(&s_report, 0, sizeof(s_report));
    memset(&stats, 0, sizeof(stats));
    s_report.result = IMAGE_VERIFY_FAILED;
    s_report.status = SWD_OK;
    s_report.stage = "PENDING_CHECK";
    App_SwdTestGetReport(&ram_report);
    if (ram_report.pending_restore != 0U || ram_report.pending_control != 0U || ram_report.pending_registers != 0U ||
        ram_report.pending_flash != 0U || ram_report.pending_flash_controller != 0U)
    {
        s_report.result = IMAGE_VERIFY_REFUSED;
        LOG("[HOST_A] IMAGE REFUSED_PENDING: send r first; retain A power\r\n");
        goto finish;
    }
    LOG("[HOST_A] IMAGE START: base=0x%08lX, bytes=%lu, expected_crc=0x%08lX\r\n",
        (unsigned long)ATE_TARGET_IMAGE_BASE, (unsigned long)ATE_TARGET_IMAGE_BYTES,
        (unsigned long)ATE_TARGET_IMAGE_CRC32);
    LOG("[HOST_A] IMAGE mode=READ_ONLY, fixture=TARGET_B %s; no HALT/RAM/Flash writes\r\n",
        ATE_TARGET_IMAGE_VERSION);
    LOG("[HOST_A] IMAGE TIMING delay_loops=%lu; software delay, uncalibrated SWCLK\r\n",(unsigned long)BSP_SwdPortDelayLoops());
    if (s_report.log_failed != 0U) { goto finish; }
    Swd_Init();
    opened = 1U;
    s_report.stage = "CONNECT_PROFILE";
    s_report.status = read_profile();
    if (s_report.status != SWD_OK) { goto finish; }
    s_report.stage = "VECTORS";
    s_report.status = Swd_ReadWords(ATE_TARGET_IMAGE_BASE, vectors, 2U);
    if (s_report.status != SWD_OK) { goto finish; }
    s_report.initial_sp = vectors[0];
    s_report.reset_vector = vectors[1];
    LOG("[HOST_A] IMAGE SP=0x%08lX, RESET=0x%08lX\r\n",
        (unsigned long)vectors[0], (unsigned long)vectors[1]);
    if (vectors[0] != ATE_TARGET_IMAGE_SP || vectors[1] != ATE_TARGET_IMAGE_RESET)
    {
        s_report.status = SWD_VERIFY_MISMATCH;
        goto finish;
    }
    s_report.stage = "FLASH_READ";
    while (s_report.bytes_verified < ATE_TARGET_IMAGE_BYTES)
    {
        if ((uint32_t)(HAL_GetTick() - started) >= ATE_IMAGE_BUDGET_MS)
        {
            s_report.stage = "READ_BUDGET";
            s_report.status = SWD_STATE_TIMEOUT;
            goto finish;
        }
        remaining = ATE_TARGET_IMAGE_BYTES - s_report.bytes_verified;
        bytes = remaining < sizeof(s_buffer) ? remaining : sizeof(s_buffer);
        count = (bytes + 3U) / 4U;
        s_report.status = Swd_ReadWords(ATE_TARGET_IMAGE_BASE + s_report.bytes_verified, s_buffer, count);
        if (s_report.status != SWD_OK) { goto finish; }
        /* 只提交完整成功的块；最终块仅纳入BIN实际字节，不把补齐字节算进CRC。 */
        s_report.crc_actual = Crc32_IeeeExtend(s_report.crc_actual, (const uint8_t *)s_buffer, bytes);
        s_report.bytes_verified += bytes;
        APP_HOST_PROGRESS("IMAGE_VERIFY",s_report.bytes_verified,ATE_TARGET_IMAGE_BYTES);
        if ((uint32_t)(HAL_GetTick() - started) >= ATE_IMAGE_BUDGET_MS)
        {
            s_report.stage = "READ_BUDGET";
            s_report.status = SWD_STATE_TIMEOUT;
            goto finish;
        }
        if (s_report.bytes_verified >= next_progress || s_report.bytes_verified == ATE_TARGET_IMAGE_BYTES)
        {
            LOG("[HOST_A] IMAGE PROGRESS bytes=%lu/%lu\r\n",
                (unsigned long)s_report.bytes_verified, (unsigned long)ATE_TARGET_IMAGE_BYTES);
            next_progress += ATE_IMAGE_PROGRESS_BYTES;
        }
    }
    s_report.crc_complete = 1U;
    s_report.stage = "CRC_COMPARE";
    if (s_report.crc_actual != ATE_TARGET_IMAGE_CRC32)
    {
        s_report.status = SWD_VERIFY_MISMATCH;
        goto finish;
    }
    s_report.stage = "RUN_OBSERVATION";
    s_report.status = Swd_Read32(ATE_SWD_COUNTER_ADDRESS, &s_report.counter_after);
    if (s_report.status != SWD_OK) { goto finish; }
    s_report.progress_seen = s_report.counter_after != s_report.counter_before;
    s_report.stage = "COMPLETE";
    s_report.result = IMAGE_VERIFY_PASS;
finish:
    if (opened != 0U)
    {
        Swd_GetStats(&stats);
        Swd_Close();
    }
    s_report.elapsed_ms = (uint32_t)(HAL_GetTick() - started);
    if (s_report.log_failed != 0U) { s_report.result = IMAGE_VERIFY_LOG_FAILED; }
    LOG("[HOST_A] IMAGE CRC actual=0x%08lX, expected=0x%08lX, complete=%s\r\n",
        (unsigned long)s_report.crc_actual, (unsigned long)ATE_TARGET_IMAGE_CRC32,
        s_report.crc_complete != 0U ? "YES" : "NO");
    LOG("[HOST_A] IMAGE observed_progress=%s, counter=%lu->%lu\r\n",
        s_report.progress_seen != 0U ? "YES" : "NO", (unsigned long)s_report.counter_before,
        (unsigned long)s_report.counter_after);
    LOG("[HOST_A] IMAGE transfers=%lu, wait=%lu, fault=%lu, parity=%lu, protocol=%lu\r\n",
        (unsigned long)stats.transfers, (unsigned long)stats.waits, (unsigned long)stats.faults,
        (unsigned long)stats.parity_errors, (unsigned long)stats.protocol_errors);
    LOG("[HOST_A] IMAGE ACK last=0x%02lX first_valid=%lu status=%s transfer=%lu\r\n",
        (unsigned long)stats.last_ack,(unsigned long)stats.first_valid,
        stats.first_valid ? Swd_StatusName((SwdStatus)stats.first_status) : "NONE",(unsigned long)stats.first_transfer);
    if (stats.first_valid)
    {
        LOG("[HOST_A] IMAGE FIRST ACK=0x%02lX AP=%lu READ=%lu REG=0x%02lX\r\n",
            (unsigned long)stats.first_ack,(unsigned long)stats.first_ap,(unsigned long)stats.first_read,(unsigned long)stats.first_reg);
        LOG("[HOST_A] IMAGE MEMORY valid=%lu write=%lu request=0x%08lX\r\n",
            (unsigned long)stats.first_mem_valid,(unsigned long)stats.first_mem_write,(unsigned long)stats.first_mem_addr);
    }
    if (s_report.status!=SWD_OK && strcmp(s_report.stage,"FLASH_READ")==0)
    {LOG("[HOST_A] IMAGE BLOCK next=0x%08lX committed=%lu; block start, not exact fault address\r\n",
        (unsigned long)(ATE_TARGET_IMAGE_BASE+s_report.bytes_verified),(unsigned long)s_report.bytes_verified);}
    if (s_report.log_failed != 0U) { s_report.result = IMAGE_VERIFY_LOG_FAILED; }
    LOG("[HOST_A] IMAGE summary result=%s, stage=%s, status=%s, bytes=%lu/%lu, elapsed_ms=%lu\r\n",
        names[s_report.result], s_report.stage, Swd_StatusName(s_report.status),
        (unsigned long)s_report.bytes_verified, (unsigned long)ATE_TARGET_IMAGE_BYTES,
        (unsigned long)s_report.elapsed_ms);
    if (s_report.log_failed != 0U) { s_report.result = IMAGE_VERIFY_LOG_FAILED; }
    return s_report.result;
}

ImageVerifyResult App_ImageVerifySlowRun(void)
{
    static const char *const names[]={"NOT_RUN","PASS","TEST_FAIL","REFUSED","LOG_FAIL"};
    uint32_t previous=BSP_SwdPortDelayLoops();uint8_t restored;
    if (!BSP_SwdPortSetDelayLoops(ATE_SWD_SLOW_DELAY_LOOPS))
    {
        memset(&s_report,0,sizeof(s_report));s_report.result=IMAGE_VERIFY_REFUSED;
        s_report.status=SWD_ARGUMENT;s_report.stage="TIMING_SELECT";
        LOG("[HOST_A] IMAGE SLOW REFUSED: timing changes require a closed SWD port\r\n");return s_report.result;
    }
    (void)App_ImageVerifyRun();
    restored=BSP_SwdPortSetDelayLoops(previous);
    if (!restored) {s_report.result=IMAGE_VERIFY_FAILED;s_report.status=SWD_ARGUMENT;s_report.stage="TIMING_RESTORE";}
    LOG("[HOST_A] IMAGE SLOW summary result=%s restore=%s delay_loops=%lu\r\n",
        names[s_report.result],restored ? "YES" : "NO",(unsigned long)BSP_SwdPortDelayLoops());
    if (s_report.log_failed) {s_report.result=IMAGE_VERIFY_LOG_FAILED;}
    return s_report.result;
}

void App_ImageVerifyGetReport(ImageVerifyReport *report)
{
    if (report != NULL) { *report = s_report; }
}
