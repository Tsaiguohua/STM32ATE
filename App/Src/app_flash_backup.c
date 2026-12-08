#include "app_flash_backup.h"
#include "app_image_verify.h"
#include "app_swd_test.h"
#include "ate_config.h"
#include "ate_swd_contract.h"
#include "ate_target_identity.h"
#include "ate_target_image.h"
#include "flash_fixture.h"
#include "bsp_uart.h"
#include "crc32_stream.h"
#include <string.h>

#if ATE_BOARD_ROLE != ATE_ROLE_HOST_A
#error "app_flash_backup.c is only built for HOST_A."
#endif
#if ATE_DUMP_BLOCK_BYTES != 32U || (ATE_FLASH_TEST_BYTES % ATE_DUMP_BLOCK_BYTES) != 0U
#error "Dump framing requires fixed aligned 32-byte blocks."
#endif

static FlashBackupReport s_report;
static uint32_t s_session;
static uint32_t s_words[ATE_DUMP_BLOCK_BYTES / 4U];
static char s_hex[ATE_DUMP_BLOCK_BYTES * 2U + 1U];
#define LOG(...) do { if (BSP_UartPrintf(__VA_ARGS__) != HAL_OK) { s_report.log_failed = 1U; } } while (0)

static uint8_t pending(void)
{
    SwdTestReport report;
    App_SwdTestGetReport(&report);
    return report.pending_restore != 0U || report.pending_control != 0U ||
           report.pending_registers != 0U || report.pending_flash != 0U ||
           report.pending_flash_controller != 0U;
}

static uint8_t in_budget(uint32_t started)
{
    if ((uint32_t)(HAL_GetTick() - started) >= ATE_DUMP_BUDGET_MS)
    {
        s_report.stage = "BUDGET";
        s_report.status = SWD_STATE_TIMEOUT;
        return 0U;
    }
    return 1U;
}

static SwdStatus profile(void)
{
    uint32_t dp = 0U, ap = 0U, chip = 0U, capacity = 0U, sr = 0U, dhcsr = 0U;
    uint32_t uid[3] = {0U};
    SwdStatus status = Swd_Connect(&dp, &ap);
    if (status == SWD_OK) { status = Swd_Read32(ATE_SWD_DBGMCU_ADDRESS, &chip); }
    if (status == SWD_OK) { status = Swd_Read32(ATE_SWD_FLASH_WORD_ADDRESS, &capacity); }
    if (status == SWD_OK) { status = Swd_ReadWords(ATE_SWD_UID_ADDRESS, uid, 3U); }
    if (status != SWD_OK) { return status; }
    if ((chip & 0xFFFU) != 0x413U || (capacity >> 16U) != 1024U ||
        uid[0] != ATE_FIXTURE_UID0 || uid[1] != ATE_FIXTURE_UID1 || uid[2] != ATE_FIXTURE_UID2)
    {
        return SWD_UNSUPPORTED;
    }
    status = Swd_Read32(SWD_DHCSR_ADDRESS, &dhcsr);
    if (status == SWD_OK && (dhcsr & SWD_DHCSR_HALT_STATUS) != 0U) { return SWD_CORE_CONTEXT; }
    if (status == SWD_OK) { status = Swd_Read32(ATE_FLASH_SR, &sr); }
    if (status == SWD_OK && (sr & (ATE_FLASH_BUSY | ATE_FLASH_ERRORS)) != 0U) { return SWD_FLASH_GUARD; }
    return status;
}

static uint8_t image_guard(const char *label)
{
    ImageVerifyReport image;
    ImageVerifyResult result = App_ImageVerifyRun();
    App_ImageVerifyGetReport(&image);
    if (result == IMAGE_VERIFY_LOG_FAILED) { s_report.log_failed = 1U; }
    if (result != IMAGE_VERIFY_PASS || image.crc_complete == 0U ||
        image.bytes_verified != ATE_TARGET_IMAGE_BYTES || image.crc_actual != ATE_TARGET_IMAGE_CRC32)
    {
        s_report.status = image.status == SWD_OK ? SWD_VERIFY_MISMATCH : image.status;
        return 0U;
    }
    LOG("[HOST_A] DUMP %s session=%lu, image=PASS, crc=0x%08lX\r\n",
        label, (unsigned long)s_report.session, (unsigned long)image.crc_actual);
    return s_report.log_failed == 0U;
}

static SwdStatus read_pass(uint32_t pass, uint32_t started)
{
    static const char hex[] = "0123456789ABCDEF";
    uint32_t offset, n, block_crc;
    const uint8_t *bytes = (const uint8_t *)s_words;
    SwdStatus status;
    for (offset = 0U; offset < ATE_FLASH_TEST_BYTES; offset += ATE_DUMP_BLOCK_BYTES)
    {
        if (in_budget(started) == 0U) { return SWD_STATE_TIMEOUT; }
        status = Swd_ReadWords(ATE_FLASH_TEST_BASE + offset, s_words, ATE_DUMP_BLOCK_BYTES / 4U);
        if (status != SWD_OK) { return status; }
        if (in_budget(started) == 0U) { return SWD_STATE_TIMEOUT; }
        block_crc = Crc32_IeeeExtend(0U, bytes, ATE_DUMP_BLOCK_BYTES);
        for (n = 0U; n < ATE_DUMP_BLOCK_BYTES; ++n)
        {
            s_hex[n * 2U] = hex[bytes[n] >> 4U];
            s_hex[n * 2U + 1U] = hex[bytes[n] & 0xFU];
        }
        s_hex[ATE_DUMP_BLOCK_BYTES * 2U] = '\0';
        LOG("[HOST_A] DUMP DATA session=%lu, pass=%lu, offset=0x%04lX, length=32, crc=0x%08lX, data=%s\r\n",
            (unsigned long)s_report.session, (unsigned long)(pass + 1U), (unsigned long)offset,
            (unsigned long)block_crc, s_hex);
        if (s_report.log_failed != 0U) { return SWD_OK; }
        if (in_budget(started) == 0U) { return SWD_STATE_TIMEOUT; }
        /* 只有整块读取、发送都成功，才计入完整导出。 */
        s_report.crc[pass] = Crc32_IeeeExtend(s_report.crc[pass], bytes, ATE_DUMP_BLOCK_BYTES);
        s_report.bytes[pass] += ATE_DUMP_BLOCK_BYTES;
    }
    LOG("[HOST_A] DUMP PASS_END session=%lu, pass=%lu, bytes=%lu, crc=0x%08lX\r\n",
        (unsigned long)s_report.session, (unsigned long)(pass + 1U),
        (unsigned long)s_report.bytes[pass], (unsigned long)s_report.crc[pass]);
    if (s_report.log_failed == 0U) { ++s_report.completed_passes; }
    return SWD_OK;
}

FlashBackupResult App_FlashBackupRun(void)
{
    static const char *const names[] = {"NOT_RUN", "PASS", "TEST_FAIL", "REFUSED", "LOG_FAIL"};
    uint32_t started = HAL_GetTick(), pass;
    uint8_t opened = 0U;
    SwdStats stats;
    memset(&s_report, 0, sizeof(s_report));
    memset(&stats, 0, sizeof(stats));
    s_report.result = FLASH_BACKUP_FAILED;
    s_report.status = SWD_OK;
    s_report.stage = "PENDING_CHECK";
    if (pending() != 0U || s_session == 0xFFFFFFFFU)
    {
        s_report.result = FLASH_BACKUP_REFUSED;
        LOG("[HOST_A] DUMP REFUSED: pending recovery or exhausted session; no export begun\r\n");
        if (s_report.log_failed != 0U) { s_report.result = FLASH_BACKUP_LOG_FAILED; }
        return s_report.result;
    }
    s_report.session = ++s_session;
    LOG("[HOST_A] DUMP BEGIN v=1, session=%lu, sector=2, base=0x08008000, bytes=16384, block=32, passes=2\r\n",
        (unsigned long)s_report.session);
    if (s_report.log_failed != 0U) { goto finish; }
    s_report.stage = "PREFLIGHT";
    if (image_guard("PREFLIGHT") == 0U) { goto finish; }
    if (in_budget(started) == 0U) { goto finish; }
    Swd_Init(); opened = 1U;
    s_report.stage = "PROFILE";
    s_report.status = profile();
    if (s_report.status != SWD_OK) { goto finish; }
    LOG("[HOST_A] DUMP UID session=%lu, value=%08lX-%08lX-%08lX\r\n",
        (unsigned long)s_report.session, (unsigned long)ATE_FIXTURE_UID0,
        (unsigned long)ATE_FIXTURE_UID1, (unsigned long)ATE_FIXTURE_UID2);
    if (s_report.log_failed != 0U) { goto finish; }
    for (pass = 0U; pass < ATE_DUMP_PASSES; ++pass)
    {
        s_report.stage = pass == 0U ? "READ_PASS1" : "READ_PASS2";
        s_report.status = read_pass(pass, started);
        if (s_report.status != SWD_OK || s_report.log_failed != 0U) { goto finish; }
        s_report.stage = "PASS_PROFILE";
        s_report.status = profile();
        if (s_report.status != SWD_OK) { goto finish; }
        if (in_budget(started) == 0U) { goto finish; }
    }
    s_report.stage = "CRC_COMPARE";
    if (s_report.crc[0] != s_report.crc[1])
    {
        s_report.status = SWD_VERIFY_MISMATCH;
        goto finish;
    }
    /* 此处MCU只比较CRC；电脑工具还必须逐字节比较两份完整数据。 */
    LOG("[HOST_A] DUMP CRC session=%lu, first=0x%08lX, second=0x%08lX, equal=YES\r\n",
        (unsigned long)s_report.session, (unsigned long)s_report.crc[0], (unsigned long)s_report.crc[1]);
    if (s_report.log_failed != 0U) { goto finish; }
    if (in_budget(started) == 0U) { goto finish; }
    Swd_GetStats(&stats); Swd_Close(); opened = 0U;
    s_report.stage = "POSTCHECK";
    if (image_guard("POSTCHECK") == 0U) { goto finish; }
    if (in_budget(started) == 0U) { goto finish; }
    s_report.stage = "COMPLETE";
    s_report.result = FLASH_BACKUP_PASS;
finish:
    if (opened != 0U) { Swd_GetStats(&stats); Swd_Close(); }
    s_report.elapsed_ms = (uint32_t)(HAL_GetTick() - started);
    LOG("[HOST_A] DUMP STATS session=%lu, transfers=%lu, wait=%lu, fault=%lu, parity=%lu, protocol=%lu\r\n",
        (unsigned long)s_report.session, (unsigned long)stats.transfers, (unsigned long)stats.waits,
        (unsigned long)stats.faults, (unsigned long)stats.parity_errors, (unsigned long)stats.protocol_errors);
    if (s_report.log_failed != 0U) { s_report.result = FLASH_BACKUP_LOG_FAILED; }
    LOG("[HOST_A] DUMP END session=%lu, result=%s, stage=%s, status=%s, passes=%lu, elapsed_ms=%lu\r\n",
        (unsigned long)s_report.session, names[s_report.result], s_report.stage,
        Swd_StatusName(s_report.status), (unsigned long)s_report.completed_passes,
        (unsigned long)s_report.elapsed_ms);
    if (s_report.log_failed != 0U) { s_report.result = FLASH_BACKUP_LOG_FAILED; }
    return s_report.result;
}

void App_FlashBackupGetReport(FlashBackupReport *report)
{
    if (report != NULL) { *report = s_report; }
}
