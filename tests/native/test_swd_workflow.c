#include "app_swd_test.h"
#include "ate_swd_contract.h"
#include "ate_target_identity.h"
#include "ate_config.h"
#include "bsp_uart.h"
#include <assert.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

/* 实际app_swd_test.c的目标模型；不模拟线缆电气和SWCLK时序。 */
static const char *testcase;
static uint32_t memory[64], original[32], tick, counter;
static uint32_t read_calls, write_calls, halt_calls, resume_calls, connect_calls;
static uint8_t halted, fault_disabled;

static uint8_t is_case(const char *name) { return strcmp(testcase, name) == 0; }
void Swd_Init(void) {}
void Swd_Close(void) {}
void Swd_GetStats(SwdStats *stats) { memset(stats, 0, sizeof(*stats)); }
const char *Swd_StatusName(SwdStatus status) { (void)status; return "MODEL"; }
SwdStatus Swd_Connect(uint32_t *dp, uint32_t *ap)
{
    ++connect_calls;
    *dp = 0x2BA01477U; *ap = 0x24770011U;
    return is_case("connect_fail") ? SWD_PROTOCOL : SWD_OK;
}
SwdStatus Swd_Read32(uint32_t address, uint32_t *value)
{
    ++tick;
    if (address == ATE_SWD_DBGMCU_ADDRESS) { *value = 0x10006413U; }
    else if (address == ATE_SWD_FLASH_WORD_ADDRESS) { *value = 1024U << 16U; }
    else if (address == SWD_DHCSR_ADDRESS) { *value = halted != 0U ? SWD_DHCSR_HALT_STATUS : 0U; }
    else if (address == ATE_SWD_COUNTER_ADDRESS) { *value = counter; }
    else { assert(!"unexpected address"); }
    return SWD_OK;
}
SwdStatus Swd_ReadWords(uint32_t address, uint32_t *values, uint32_t count)
{
    uint32_t uid[3] = {ATE_FIXTURE_UID0, ATE_FIXTURE_UID1, ATE_FIXTURE_UID2};
    tick += count;
    if (address == ATE_SWD_UID_ADDRESS)
    {
        assert(count == 3U);
        if (is_case("wrong_uid")) { uid[0] ^= 1U; }
        if (is_case("previous_uid"))
        {
            uid[0] = 0x00420058U; uid[1] = 0x33335110U; uid[2] = 0x32343731U;
        }
        memcpy(values, uid, sizeof(uid));
    }
    else if (address == ATE_SWD_RESERVED_BASE)
    {
        assert(count == 6U); memcpy(values, memory, 24U);
    }
    else
    {
        assert(address == 0x2001FF40U && count == 32U && halted != 0U);
        ++read_calls;
        if ((is_case("backup_fail") && read_calls == 1U) ||
            (is_case("pattern_read_fail") && read_calls == 2U)) { return SWD_FAULT; }
        memcpy(values, &memory[16], 128U);
        if (is_case("pattern_mismatch") && read_calls == 2U) { values[0] ^= 1U; }
        if (is_case("budget") && read_calls == 1U) { tick += ATE_SWD_TEST_BUDGET_MS; }
    }
    return SWD_OK;
}
SwdStatus Swd_WriteWords(uint32_t address, const uint32_t *values, uint32_t count)
{
    uint8_t restore;
    assert(address == 0x2001FF40U && count == 32U && halted != 0U);
    ++write_calls; tick += count;
    restore = memcmp(values, original, sizeof(original)) == 0;
    if (fault_disabled == 0U)
    {
        if (is_case("partial_write") && write_calls == 1U)
        {
            memcpy(&memory[16], values, 28U); return SWD_FAULT;
        }
        if (restore != 0U && (is_case("restore_fail") ||
            (is_case("restore_retry") && write_calls == 4U))) { return SWD_FAULT; }
    }
    memcpy(&memory[16], values, 128U);
    return SWD_OK;
}
SwdStatus Swd_Halt(void)
{
    ++halt_calls; halted = 1U;
    return is_case("halt_reply_fail") && halt_calls == 1U ? SWD_FAULT : SWD_OK;
}
SwdStatus Swd_Resume(uint32_t original_control)
{
    assert(original_control == 0U); ++resume_calls;
    if (is_case("resume_fail") && fault_disabled == 0U) { return SWD_FAULT; }
    halted = 0U; return SWD_OK;
}
uint32_t HAL_GetTick(void) { return tick; }
void HAL_Delay(uint32_t ms)
{
    tick += ms;
    if (halted == 0U && !is_case("no_progress")) { ++counter; }
}
HAL_StatusTypeDef BSP_UartPrintf(const char *format, ...)
{
    char line[ATE_LOG_BUFFER_SIZE];
    va_list ap;
    int length;
    va_start(ap, format); length = vsnprintf(line, sizeof(line), format, ap); va_end(ap);
    assert(length >= 0 && (size_t)length < sizeof(line));
    return is_case("log_fail") ? HAL_ERROR : HAL_OK;
}

int main(int argc, char **argv)
{
    uint32_t n, before_calls;
    SwdTestResult result;
    SwdTestReport report;
    assert(argc == 2); testcase = argv[1];
    for (n = 0U; n < 64U; ++n) { memory[n] = 0xB6000000U ^ n; }
    memory[0] = ATE_SWD_MAGIC; memory[1] = ~ATE_SWD_MAGIC;
    memory[2] = ATE_SWD_CONTRACT_VERSION; memory[3] = ATE_SWD_TEST_BASE;
    memory[4] = ATE_SWD_TEST_BYTES;
    memcpy(original, &memory[16], sizeof(original));
    if (is_case("old_contract")) { memory[2] = 0U; }
    if (is_case("initial_halted")) { halted = 1U; }
    if (is_case("tick_wrap")) { tick = 0xFFFFFF00U; }
    result = App_SwdTestRun(); App_SwdTestGetReport(&report);
    if (is_case("wrong_uid") || is_case("previous_uid") || is_case("old_contract") || is_case("connect_fail"))
    {
        assert(result == SWD_TEST_FAILED && halt_calls == 0U && write_calls == 0U && resume_calls == 0U);
        if (is_case("previous_uid"))
        {
            assert(report.status == SWD_UNSUPPORTED && report.ram_touched == 0U);
            assert(report.pending_restore == 0U && report.pending_control == 0U);
        }
    }
    else if (is_case("initial_halted"))
    {
        assert(result == SWD_TEST_REFUSED && halt_calls == 0U && resume_calls == 0U && halted != 0U);
    }
    else if (is_case("restore_fail") || is_case("resume_fail"))
    {
        assert(result == SWD_TEST_RECOVERY_REQUIRED && report.pending_control != 0U && halted != 0U);
        before_calls = connect_calls;
        assert(App_SwdTestRun() == SWD_TEST_RECOVERY_REQUIRED && connect_calls == before_calls);
        fault_disabled = 1U;
        assert(App_SwdTestRecover() == SWD_TEST_RECOVERED);
        App_SwdTestGetReport(&report);
        assert(report.pending_restore == 0U && report.pending_control == 0U && halted == 0U);
        assert(memcmp(original, &memory[16], sizeof(original)) == 0);
    }
    else
    {
        assert(halted == 0U && report.resumed != 0U);
        assert(memcmp(original, &memory[16], sizeof(original)) == 0);
        if (is_case("normal") || is_case("tick_wrap") || is_case("restore_retry"))
        {
            assert(result == SWD_TEST_PASS && report.patterns_passed == 3U);
            assert(report.restored != 0U && report.progress_seen != 0U && report.crc_before == report.crc_after);
            if (is_case("restore_retry")) { assert(report.restore_attempts == 2U); }
            if (is_case("tick_wrap")) { assert(tick < 0xFFFFFF00U && report.elapsed_ms < 5000U); }
        }
        else if (is_case("log_fail")) { assert(result == SWD_TEST_LOG_FAILED && report.restored != 0U); }
        else
        {
            assert(result == SWD_TEST_FAILED);
            if (is_case("no_progress")) { assert(report.progress_seen == 0U); }
            if (is_case("budget") || is_case("backup_fail") || is_case("halt_reply_fail"))
            {
                assert(report.ram_touched == 0U && write_calls == 0U);
            }
        }
        before_calls = connect_calls;
        (void)App_SwdTestRecover(); assert(connect_calls == before_calls);
    }
    assert(memory[0] == ATE_SWD_MAGIC && memory[3] == ATE_SWD_TEST_BASE);
    for (n = 32U; n < 48U; ++n) { assert(memory[n + 16U] == (0xB6000000U ^ (n + 16U))); }
    printf("PASS swd_workflow/%s\n", testcase);
    return 0;
}

/* RAM-test-only regression model: core execution APIs are not exercised here. */
SwdStatus Swd_Write32(uint32_t address,uint32_t value)
{ (void)address;(void)value;assert(!"unexpected core write in RAM-only regression");return SWD_ARGUMENT; }
void Swd_CloseRetainDebug(void) {}
uint32_t BSP_SwdPortNowMs(void) { return HAL_GetTick(); }
void BSP_SwdPortSleepMs(uint32_t ms) { HAL_Delay(ms); }
