#include "app_eeprom_test.h"
#include "ate_config.h"
#include "ate_test_fixture.h"
#include "bsp_eeprom.h"
#include "bsp_uart.h"
#include "crc32.h"
#include <string.h>

#if ATE_BOARD_ROLE != ATE_ROLE_TARGET_B
#error "app_eeprom_test.c is only built for TARGET_B."
#endif
#if BSP_EEPROM_TEST_BYTES != 8U
#error "This fixture uses an eight-byte test region."
#endif

static const uint8_t s_patterns[2][BSP_EEPROM_TEST_BYTES] = {
    {0x55U, 0xAAU, 0x00U, 0xFFU, 0x12U, 0x34U, 0x56U, 0x78U},
    {0xAAU, 0x55U, 0xFFU, 0x00U, 0x87U, 0x65U, 0x43U, 0x21U}
};
static uint8_t s_before[BSP_EEPROM_CAPACITY_BYTES];
static uint8_t s_verify[BSP_EEPROM_CAPACITY_BYTES];
static uint8_t s_backup_valid;
static uint8_t s_restore_pending;
static uint32_t s_runs;
static EepromTestReport s_report;

/* 日志失败只记录，不中断恢复流程；不能在修改 NVM 后直接 fatal。 */
#define TEST_LOG(...) do { \
    if (BSP_UartPrintf(__VA_ARGS__) != HAL_OK) { s_report.log_failed = 1U; } \
} while (0)

static uint8_t fixture_matches_board(void)
{
    return (HAL_GetUIDw0() == ATE_FIXTURE_UID0) &&
           (HAL_GetUIDw1() == ATE_FIXTURE_UID1) &&
           (HAL_GetUIDw2() == ATE_FIXTURE_UID2);
}

static uint8_t outside_region_matches(const uint8_t *data, const uint8_t *expected)
{
    uint32_t index;
    for (index = 0U; index < BSP_EEPROM_CAPACITY_BYTES; ++index)
    {
        if ((index < BSP_EEPROM_TEST_ADDRESS) ||
            (index >= BSP_EEPROM_TEST_ADDRESS + BSP_EEPROM_TEST_BYTES))
        {
            if (data[index] != expected[index]) { return 0U; }
        }
    }
    return 1U;
}

static void record_failure(const char *stage, HAL_StatusTypeDef status)
{
    if (s_report.failure_stage == NULL)
    {
        s_report.failure_stage = stage;
        s_report.hal_status = (uint32_t)status;
        s_report.hal_error = BSP_EepromGetError();
    }
    TEST_LOG("[%s] EEPROM_RW stage=%s FAIL, hal=%u, error=0x%08lX\r\n",
             ATE_ROLE_NAME, stage, (unsigned int)status,
             (unsigned long)BSP_EepromGetError());
}

static const char *result_name(EepromTestResult result)
{
    switch (result)
    {
        case EEPROM_TEST_PASS: return "PASS";
        case EEPROM_TEST_PASS_RECOVERED: return "PASS_RECOVERED";
        case EEPROM_TEST_FAILED: return "TEST_FAIL";
        case EEPROM_TEST_RESTORE_FAILED: return "RESTORE_FAIL";
        case EEPROM_TEST_RESTORED: return "RESTORED";
        case EEPROM_TEST_REFUSED: return "REFUSED";
        case EEPROM_TEST_LOG_FAILED: return "LOG_FAIL";
        default: return "NOT_RUN";
    }
}

static EepromTestResult finish(EepromTestResult result, uint32_t started)
{
    if ((s_report.log_failed != 0U) &&
        (result != EEPROM_TEST_RESTORE_FAILED) && (result != EEPROM_TEST_REFUSED))
    {
        result = EEPROM_TEST_LOG_FAILED;
    }
    s_report.result = result;
    s_report.pending_restore = s_restore_pending;
    s_report.elapsed_ms = HAL_GetTick() - started;
    TEST_LOG("[%s] EEPROM_RW result=%s, patterns=%lu/2, restored=%s, pending=%s\r\n",
             ATE_ROLE_NAME, result_name(result), (unsigned long)s_report.patterns_passed,
             s_report.restored != 0U ? "YES" : "NO", s_restore_pending != 0U ? "YES" : "NO");
    TEST_LOG("[%s] EEPROM_RW crc_before=0x%08lX, crc_after=0x%08lX, restore_attempts=%lu, elapsed_ms=%lu\r\n",
             ATE_ROLE_NAME, (unsigned long)s_report.crc_before,
             (unsigned long)s_report.crc_after, (unsigned long)s_report.restore_attempts,
             (unsigned long)s_report.elapsed_ms);
    if ((s_report.log_failed != 0U) &&
        (s_report.result != EEPROM_TEST_RESTORE_FAILED) &&
        (s_report.result != EEPROM_TEST_REFUSED))
    {
        s_report.result = EEPROM_TEST_LOG_FAILED;
    }
    return s_report.result;
}

static EepromTestResult refuse(const char *reason, uint32_t started)
{
    s_report.failure_stage = reason;
    TEST_LOG("[%s] EEPROM_RW REFUSED reason=%s; no new test write\r\n", ATE_ROLE_NAME, reason);
    return finish(EEPROM_TEST_REFUSED, started);
}

static HAL_StatusTypeDef restore_and_verify(void)
{
    uint32_t attempt;
    HAL_StatusTypeDef status;

    if (s_backup_valid == 0U) { return HAL_ERROR; }
    for (attempt = 1U; attempt <= ATE_EEPROM_RESTORE_ATTEMPTS; ++attempt)
    {
        s_report.restore_attempts = attempt;
        status = BSP_EepromInit();
        if (status == HAL_OK)
        {
            status = BSP_EepromWriteTestArea(BSP_EEPROM_TEST_ADDRESS,
                         &s_before[BSP_EEPROM_TEST_ADDRESS], BSP_EEPROM_TEST_BYTES);
        }
        if (status == HAL_OK)
        {
            status = BSP_EepromRead(0U, s_verify, BSP_EEPROM_CAPACITY_BYTES);
        }
        if (status == HAL_OK)
        {
            s_report.crc_after = Crc32_Ieee(s_verify, BSP_EEPROM_CAPACITY_BYTES);
            if (memcmp(s_before, s_verify, BSP_EEPROM_CAPACITY_BYTES) == 0)
            {
                s_report.restored = 1U;
                s_restore_pending = 0U;
                TEST_LOG("[%s] EEPROM_RW RESTORE PASS, attempt=%lu, full_data_match=YES\r\n",
                         ATE_ROLE_NAME, (unsigned long)attempt);
                return HAL_OK;
            }
            status = HAL_ERROR;
        }
        record_failure("RESTORE_VERIFY", status);
    }
    return HAL_ERROR;
}

EepromTestResult App_EepromTestRun(void)
{
    uint32_t started = HAL_GetTick();
    uint32_t pattern;
    HAL_StatusTypeDef status;
    EepromTestResult result;

    s_report = (EepromTestReport){ .result = EEPROM_TEST_NOT_RUN };
    if (s_restore_pending != 0U) { return refuse("RESTORE_PENDING_USE_r", started); }
    if (s_runs >= ATE_EEPROM_MAX_TEST_RUNS) { return refuse("RUN_LIMIT_REACHED", started); }
    if (fixture_matches_board() == 0U) { return refuse("UID_MISMATCH", started); }
    if (Crc32_Ieee(ate_fixture_eeprom, sizeof(ate_fixture_eeprom)) != ATE_FIXTURE_EEPROM_CRC32)
    {
        return refuse("FIXTURE_CRC_MISMATCH", started);
    }
    s_backup_valid = 0U;
    status = BSP_EepromInit();
    if (status == HAL_OK) { status = BSP_EepromRead(0U, s_before, BSP_EEPROM_CAPACITY_BYTES); }
    if (status != HAL_OK)
    {
        record_failure("BACKUP_READ", status);
        return finish(EEPROM_TEST_FAILED, started);
    }
    s_report.crc_before = Crc32_Ieee(s_before, BSP_EEPROM_CAPACITY_BYTES);
    if (memcmp(s_before, ate_fixture_eeprom, BSP_EEPROM_CAPACITY_BYTES) != 0)
    {
        return refuse("BASELINE_CHANGED", started);
    }
    s_backup_valid = 1U;
    TEST_LOG("[%s] EEPROM_RW BACKUP E0: %02X %02X %02X %02X %02X %02X %02X %02X\r\n",
             ATE_ROLE_NAME, s_before[0xE0], s_before[0xE1], s_before[0xE2], s_before[0xE3],
             s_before[0xE4], s_before[0xE5], s_before[0xE6], s_before[0xE7]);
    if (s_report.log_failed != 0U) { return finish(EEPROM_TEST_LOG_FAILED, started); }

    ++s_runs;
    s_restore_pending = 1U; /* 第一次写尝试前置位，超时也可能已部分写入。 */
    TEST_LOG("[%s] EEPROM_RW START, region=E0..E7, run=%lu/%lu\r\n",
             ATE_ROLE_NAME, (unsigned long)s_runs, (unsigned long)ATE_EEPROM_MAX_TEST_RUNS);
    for (pattern = 0U; pattern < 2U; ++pattern)
    {
        status = BSP_EepromWriteTestArea(BSP_EEPROM_TEST_ADDRESS,
                                          s_patterns[pattern], BSP_EEPROM_TEST_BYTES);
        if (status != HAL_OK) { record_failure("PATTERN_WRITE", status); break; }
        status = BSP_EepromRead(BSP_EEPROM_TEST_ADDRESS, s_verify, BSP_EEPROM_TEST_BYTES);
        if (status != HAL_OK) { record_failure("PATTERN_READ", status); break; }
        if (memcmp(s_verify, s_patterns[pattern], BSP_EEPROM_TEST_BYTES) != 0)
        {
            record_failure("PATTERN_MISMATCH", HAL_ERROR);
            break;
        }
        ++s_report.patterns_passed;
        TEST_LOG("[%s] EEPROM_RW PATTERN_%lu PASS\r\n", ATE_ROLE_NAME, (unsigned long)(pattern + 1U));
    }
    if (restore_and_verify() != HAL_OK)
    {
        return finish(EEPROM_TEST_RESTORE_FAILED, started);
    }
    if (s_report.patterns_passed != 2U) { result = EEPROM_TEST_FAILED; }
    else if (s_report.restore_attempts > 1U) { result = EEPROM_TEST_PASS_RECOVERED; }
    else { result = EEPROM_TEST_PASS; }
    return finish(result, started);
}

EepromTestResult App_EepromTestRestore(void)
{
    uint32_t started = HAL_GetTick();
    HAL_StatusTypeDef status;

    s_report = (EepromTestReport){ .result = EEPROM_TEST_NOT_RUN };
    if (fixture_matches_board() == 0U) { return refuse("UID_MISMATCH", started); }
    if (Crc32_Ieee(ate_fixture_eeprom, sizeof(ate_fixture_eeprom)) != ATE_FIXTURE_EEPROM_CRC32)
    {
        return refuse("FIXTURE_CRC_MISMATCH", started);
    }
    status = BSP_EepromInit();
    if (status == HAL_OK) { status = BSP_EepromRead(0U, s_verify, BSP_EEPROM_CAPACITY_BYTES); }
    if (status != HAL_OK)
    {
        record_failure("RECOVERY_READ", status);
        return finish(EEPROM_TEST_RESTORE_FAILED, started);
    }
    if (s_backup_valid == 0U)
    {
        memcpy(s_before, ate_fixture_eeprom, BSP_EEPROM_CAPACITY_BYTES);
        s_backup_valid = 1U;
        TEST_LOG("[%s] EEPROM_RW recovery_backup=BOUND_FIXTURE\r\n", ATE_ROLE_NAME);
    }
    else
    {
        TEST_LOG("[%s] EEPROM_RW recovery_backup=RAM\r\n", ATE_ROLE_NAME);
    }
    s_report.crc_before = Crc32_Ieee(s_before, BSP_EEPROM_CAPACITY_BYTES);
    s_report.crc_after = Crc32_Ieee(s_verify, BSP_EEPROM_CAPACITY_BYTES);
    if (outside_region_matches(s_verify, s_before) == 0U)
    {
        return refuse("OUTSIDE_TEST_AREA_CHANGED", started);
    }
    if (memcmp(s_before, s_verify, BSP_EEPROM_CAPACITY_BYTES) == 0)
    {
        s_restore_pending = 0U;
        s_report.restored = 1U;
        TEST_LOG("[%s] EEPROM_RW already_original=YES; no write needed\r\n", ATE_ROLE_NAME);
        return finish(EEPROM_TEST_RESTORED, started);
    }
    s_restore_pending = 1U;
    if (restore_and_verify() != HAL_OK) { return finish(EEPROM_TEST_RESTORE_FAILED, started); }
    return finish(EEPROM_TEST_RESTORED, started);
}

void App_EepromTestGetReport(EepromTestReport *report)
{
    if (report != NULL) { *report = s_report; }
}
