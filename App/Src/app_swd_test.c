#include "app_swd_test.h"
#include "ate_config.h"
#include "ate_swd_contract.h"
#include "ate_target_identity.h"
#include "bsp_uart.h"
#include "crc32.h"
#include "crc32_stream.h"
#include "swd_core.h"
#include "ram_probe_blob.h"
#include "flash_fixture.h"
#include "flash_algo_blob.h"
#include "app_flash_cycle.h"
#include <string.h>

#if ATE_BOARD_ROLE != ATE_ROLE_HOST_A
#error "app_swd_test.c is only built for HOST_A."
#endif

static SwdTestReport s_report;
static uint32_t s_backup[ATE_FLASH_WORK_BYTES/4U];
static uint32_t s_readback[ATE_FLASH_WORK_BYTES/4U];
static uint32_t s_pattern[ATE_FLASH_WORK_BYTES/4U];
static uint32_t s_ram_base=ATE_SWD_TEST_BASE,s_ram_bytes=ATE_SWD_TEST_BYTES;
static uint8_t s_pending_restore;
static uint8_t s_pending_control;
static uint32_t s_original_debug_enable;
static uint8_t s_pending_registers;
static const uint8_t s_probe_selectors[4]={0U,1U,SWD_CORE_PC,SWD_CORE_XPSR};
static const uint8_t s_flash_selectors[10]={0U,1U,2U,3U,4U,5U,6U,7U,SWD_CORE_PC,SWD_CORE_XPSR};
static const uint8_t *s_core_selectors=s_probe_selectors;
static uint32_t s_core_count=4U;
static uint32_t s_core_backup[10];
static uint32_t s_original_sp, s_original_lr;
static uint32_t s_exec_seed=ATE_EXEC_INPUT_SEED;

#if ATE_RAM_PROBE_BYTES > ATE_EXEC_DATA_OFFSET || ATE_EXEC_DATA_OFFSET + 8U > ATE_SWD_TEST_BYTES
#error "RAM probe code/data must fit the approved target RAM test area."
#endif
#if ATE_FLASH_ALGO_BYTES > ATE_FLASH_CODE_LIMIT || ATE_FLASH_DATA_OFFSET + ATE_FLASH_DATA_BYTES > ATE_FLASH_WORK_BYTES
#error "Flash algorithm must fit its linker-reserved workspace."
#endif
#if ATE_FLASH_WORK_BASE + ATE_FLASH_WORK_BYTES > ATE_SWD_RESERVED_BASE
#error "Flash workspace overlaps the fixed target mailbox."
#endif

/* 日志失败不得打断数据恢复或让目标一直暂停。 */
#define LOG(...) do { if (BSP_UartPrintf(__VA_ARGS__) != HAL_OK) { \
    s_report.log_failed = 1U; } } while (0)

static SwdStatus connect_target(void)
{
    SwdStatus status;
    uint32_t flash_word;
    uint32_t contract[6];
    status = Swd_Connect(&s_report.dp_id, &s_report.ap_id);
    if (status != SWD_OK) { return status; }
    status = Swd_Read32(ATE_SWD_DBGMCU_ADDRESS, &s_report.chip_id);
    if (status == SWD_OK) { status = Swd_ReadWords(ATE_SWD_UID_ADDRESS, s_report.uid, 3U); }
    if (status == SWD_OK) { status = Swd_Read32(ATE_SWD_FLASH_WORD_ADDRESS, &flash_word); }
    if (status != SWD_OK) { return status; }
    s_report.flash_kb = flash_word >> 16U;
    if ((s_report.chip_id & 0xFFFU) != 0x413U || s_report.flash_kb != 1024U ||
        s_report.uid[0] != ATE_FIXTURE_UID0 || s_report.uid[1] != ATE_FIXTURE_UID1 ||
        s_report.uid[2] != ATE_FIXTURE_UID2)
    {
        return SWD_UNSUPPORTED;
    }
    status = Swd_ReadWords(ATE_SWD_RESERVED_BASE, contract, 6U);
    if (status != SWD_OK) { return status; }
    if (contract[0] != ATE_SWD_MAGIC || contract[1] != ~ATE_SWD_MAGIC ||
        contract[2] != ATE_SWD_CONTRACT_VERSION || contract[3] != ATE_SWD_TEST_BASE ||
        contract[4] != ATE_SWD_TEST_BYTES)
    {
        return SWD_UNSUPPORTED;
    }
    return SWD_OK;
}

static uint32_t crc_words(const uint32_t *words)
{
    return Crc32_Ieee((const uint8_t *)words,s_ram_bytes);
}

static SwdStatus halt_for_cleanup(void)
{
    return s_report.exec_mode!=0U ? SwdCore_Halt() : Swd_Halt();
}

static SwdStatus restore_core(void)
{
    uint32_t attempt,n,value=0U;
    SwdStatus status=SWD_OK;
    for (attempt=0U;attempt<ATE_SWD_RESTORE_ATTEMPTS;++attempt)
    {
        status=connect_target();
        if (status==SWD_OK) { status=SwdCore_Halt(); }
        if (status==SWD_OK) { status=SwdCore_Read(SWD_CORE_XPSR,&value); }
        if (status==SWD_OK && (value & SWD_CORE_IPSR_MASK)!=0U) { status=SWD_CORE_CONTEXT; }
        /* PC先恢复，xPSR最后恢复，随后逐项回读，涵盖原IT/条件标志。
         * x恢复R0/R1/PC/xPSR；w另恢复R2~R7，SP/LR只检查，不盲目改栈。 */
        for (n=0U;n<s_core_count && status==SWD_OK;++n)
        {
            status=SwdCore_Write(s_core_selectors[n],s_core_backup[n]);
        }
        for (n=0U;n<s_core_count && status==SWD_OK;++n)
        {
            status=SwdCore_Read(s_core_selectors[n],&value);
            if (status==SWD_OK && value!=s_core_backup[n]) { status=SWD_VERIFY_MISMATCH; }
        }
        if (status==SWD_OK) { status=SwdCore_Read(13U,&value); }
        if (status==SWD_OK && value!=s_original_sp) { status=SWD_CORE_CONTEXT; }
        if (status==SWD_OK) { status=SwdCore_Read(14U,&value); }
        if (status==SWD_OK && value!=s_original_lr) { status=SWD_CORE_CONTEXT; }
        LOG("[HOST_A] EXEC CORE_RESTORE attempt=%lu, status=%s\r\n",
            (unsigned long)(attempt+1U),Swd_StatusName(status));
        if (status==SWD_OK)
        {
            s_pending_registers=0U;
            s_report.registers_restored=1U;
            break;
        }
        if (status==SWD_CORE_RESET || status==SWD_CORE_CONTEXT) { break; }
    }
    return status;
}

static SwdStatus backup_core(void)
{
    uint32_t n;
    SwdStatus status;
    s_report.stage="CORE_BACKUP";
    for (n=0U;n<s_core_count;++n)
    {
        status=SwdCore_Read(s_core_selectors[n],&s_core_backup[n]);
        if (status!=SWD_OK) { return status; }
    }
    if ((s_core_backup[s_core_count-1U] & SWD_CORE_IPSR_MASK)!=0U ||
        (s_core_backup[s_core_count-1U] & SWD_CORE_THUMB)==0U)
    {
        s_report.result=SWD_TEST_REFUSED;
        return SWD_CORE_CONTEXT;
    }
    status=SwdCore_Read(13U,&s_original_sp);
    if (status==SWD_OK) { status=SwdCore_Read(14U,&s_original_lr); }
    if (status!=SWD_OK) { return status; }
    LOG("[HOST_A] EXEC CORE_BACKUP pc=0x%08lX, xpsr=0x%08lX, sp=0x%08lX\r\n",
        (unsigned long)s_core_backup[s_core_count-2U],(unsigned long)s_core_backup[s_core_count-1U],(unsigned long)s_original_sp);
    return SWD_OK;
}

static SwdStatus execute_probe(void)
{
    uint32_t value=0U,data[2]={0U};
    SwdStatus status=backup_core();
    if (status!=SWD_OK) { return status; }
    memcpy(s_pattern,s_backup,s_ram_bytes);
    memcpy(s_pattern,s_ram_probe_words,ATE_RAM_PROBE_BYTES);
    s_report.exec_input=s_exec_seed++;
    s_pattern[ATE_EXEC_DATA_OFFSET/4U]=s_report.exec_input;
    s_pattern[ATE_EXEC_DATA_OFFSET/4U+1U]=s_report.exec_input; /* 初值必不等于按位取反结果。 */
    s_report.stage="EXEC_UPLOAD";
    s_pending_restore=1U;
    s_report.ram_touched=1U;
    status=Swd_WriteWords(ATE_SWD_TEST_BASE,s_pattern,ATE_SWD_TEST_WORDS);
    if (status==SWD_OK) { status=Swd_ReadWords(ATE_SWD_TEST_BASE,s_readback,ATE_SWD_TEST_WORDS); }
    if (status==SWD_OK && memcmp(s_pattern,s_readback,s_ram_bytes)!=0) { status=SWD_VERIFY_MISMATCH; }
    if (status!=SWD_OK) { return status; }
    LOG("[HOST_A] EXEC UPLOAD PASS, entry=0x%08lX, code_bytes=%u\r\n",
        (unsigned long)ATE_SWD_TEST_BASE,(unsigned int)ATE_RAM_PROBE_BYTES);
    s_report.stage="EXEC_START";
    status=SwdCore_SetMask(1U);
    if (status!=SWD_OK) { return status; }
    s_pending_registers=1U; /* 第一笔寄存器写之前置位，覆盖部分生效后报错。 */
    status=SwdCore_Write(0U,ATE_SWD_TEST_BASE+ATE_EXEC_DATA_OFFSET);
    if (status==SWD_OK) { status=SwdCore_Write(SWD_CORE_PC,ATE_SWD_TEST_BASE|1U); }
    if (status==SWD_OK) { status=SwdCore_Write(SWD_CORE_XPSR,SWD_CORE_THUMB); }
    if (status!=SWD_OK) { return status; }
    s_report.stage="EXEC_WAIT_BKPT";
    status=SwdCore_RunToHalt();
    if (status==SWD_OK) { status=SwdCore_Read(SWD_CORE_XPSR,&value); }
    if (status==SWD_OK && (value & SWD_CORE_IPSR_MASK)!=0U) { status=SWD_CORE_CONTEXT; }
    if (status==SWD_OK) { status=SwdCore_Read(SWD_CORE_PC,&s_report.exec_pc); }
    if (status!=SWD_OK) { return status; }
    /* 不同调试返回表示可能指向BKPT或其下一半字；同时核对运算结果。 */
    if (s_report.exec_pc!=ATE_SWD_TEST_BASE+ATE_RAM_PROBE_BKPT_OFFSET &&
        s_report.exec_pc!=ATE_SWD_TEST_BASE+ATE_RAM_PROBE_BKPT_OFFSET+2U) { return SWD_VERIFY_MISMATCH; }
    s_report.stage="EXEC_RESULT";
    status=Swd_ReadWords(ATE_SWD_TEST_BASE+ATE_EXEC_DATA_OFFSET,data,2U);
    s_report.exec_output=data[1];
    if (status==SWD_OK && (data[0]!=s_report.exec_input || data[1]!=~s_report.exec_input)) { status=SWD_VERIFY_MISMATCH; }
    LOG("[HOST_A] EXEC RESULT input=0x%08lX, output=0x%08lX, expected=0x%08lX, pc=0x%08lX\r\n",
        (unsigned long)s_report.exec_input,(unsigned long)s_report.exec_output,
        (unsigned long)~s_report.exec_input,(unsigned long)s_report.exec_pc);
    if (status==SWD_OK) { s_report.exec_passed=1U; }
    return status;
}

static SwdStatus invoke_flash(uint32_t operation,uint32_t address,const uint8_t *data,uint32_t bytes)
{
    uint32_t params[8],value=0U,result[4]={0U};
    SwdStatus status;
    if ((operation==0U && (address!=ATE_FLASH_TEST_BASE || bytes!=0U)) ||
        (operation==1U && (data==NULL || bytes==0U || bytes>ATE_FLASH_DATA_BYTES ||
         address<ATE_FLASH_TEST_BASE || address>=ATE_FLASH_TEST_END || bytes>ATE_FLASH_TEST_END-address)) || operation>1U)
    {
        return SWD_ARGUMENT;
    }
    status=SwdCore_Halt();
    if (status==SWD_OK) { status=SwdCore_Read(SWD_CORE_XPSR,&value); }
    if (status==SWD_OK && (value&SWD_CORE_IPSR_MASK)!=0U) { status=SWD_CORE_CONTEXT; }
    if (status==SWD_OK) { status=Swd_Read32(ATE_FLASH_SR,&value); }
    if (status==SWD_OK && (value&ATE_FLASH_BUSY)!=0U) { status=SWD_STATE_TIMEOUT; }
    if (status==SWD_OK) { status=Swd_Write32(ATE_FLASH_SR,ATE_FLASH_CLEAR_FLAGS); }
    if (status!=SWD_OK) { return status; }
    memcpy(s_pattern,s_backup,s_ram_bytes);
    memcpy(s_pattern,s_flash_algo_words,ATE_FLASH_ALGO_BYTES);
    params[0]=operation;params[1]=address;params[2]=bytes;params[3]=ATE_FLASH_POLL_LOOPS;
    params[4]=0xFFFFFFFFU;params[5]=0U;params[6]=0U;params[7]=0U;
    memcpy((uint8_t *)s_pattern+ATE_FLASH_PARAMS_OFFSET,params,sizeof(params));
    if (bytes!=0U) { memcpy((uint8_t *)s_pattern+ATE_FLASH_DATA_OFFSET,data,bytes); }
    s_pending_restore=1U;s_report.ram_touched=1U;
    status=Swd_WriteWords(s_ram_base,s_pattern,s_ram_bytes/4U);
    if (status==SWD_OK) { status=Swd_ReadWords(s_ram_base,s_readback,s_ram_bytes/4U); }
    if (status==SWD_OK && memcmp(s_pattern,s_readback,s_ram_bytes)!=0) { status=SWD_VERIFY_MISMATCH; }
    if (status==SWD_OK) { status=SwdCore_SetMask(1U); }
    if (status!=SWD_OK) { return status; }
    s_pending_registers=1U;
    status=SwdCore_Write(0U,ATE_FLASH_WORK_BASE+ATE_FLASH_PARAMS_OFFSET);
    if (status==SWD_OK) { status=SwdCore_Write(SWD_CORE_PC,ATE_FLASH_WORK_BASE|1U); }
    if (status==SWD_OK) { status=SwdCore_Write(SWD_CORE_XPSR,SWD_CORE_THUMB); }
    if (status==SWD_OK) { status=SwdCore_RunToHaltFor(ATE_FLASH_EXEC_MS); }
    if (status==SWD_OK) { status=SwdCore_Read(SWD_CORE_XPSR,&value); }
    if (status==SWD_OK && (value&SWD_CORE_IPSR_MASK)!=0U) { status=SWD_CORE_CONTEXT; }
    if (status==SWD_OK) { status=SwdCore_Read(SWD_CORE_PC,&value); }
    if (status==SWD_OK && value!=ATE_FLASH_WORK_BASE+ATE_FLASH_ALGO_BKPT_OFFSET &&
        value!=ATE_FLASH_WORK_BASE+ATE_FLASH_ALGO_BKPT_OFFSET+2U) { status=SWD_VERIFY_MISMATCH; }
    if (status==SWD_OK)
    {
        status=Swd_ReadWords(ATE_FLASH_WORK_BASE+ATE_FLASH_PARAMS_OFFSET+16U,result,4U);
        if (status==SWD_OK)
        {
            App_FlashCycleSetResult(result[0],result[1],result[2]);
            LOG("[HOST_A] FLASH RETURN result=%lu, SR=0x%08lX, completed=%lu, pc=0x%08lX\r\n",
                (unsigned long)result[0],(unsigned long)result[1],(unsigned long)result[2],(unsigned long)value);
            if (result[3]!=ATE_FLASH_RETURN_MAGIC || result[0]!=0U ||
                (result[1]&(ATE_FLASH_BUSY|ATE_FLASH_ERRORS))!=0U || result[2]!=bytes)
            {
                status=SWD_FLASH_OPERATION;
            }
        }
    }
    LOG("[HOST_A] FLASH ALGO op=%lu, address=0x%08lX, bytes=%lu, status=%s\r\n",
        (unsigned long)operation,(unsigned long)address,(unsigned long)bytes,Swd_StatusName(status));
    return status;
}

static uint8_t restore_and_resume(void)
{
    uint32_t attempt;
    SwdStatus status = SWD_OK;
    if (s_report.exec_mode>=2U && s_pending_control!=0U)
    {
        status=connect_target();
        if (status==SWD_OK) { status=App_FlashCycleRecover(invoke_flash); }
        if (status!=SWD_OK)
        {
            s_report.stage="FLASH_CLEANUP";s_report.status=status;return 0U;
        }
    }
    if (s_pending_registers!=0U)
    {
        status=restore_core();
        if (status!=SWD_OK)
        {
            s_report.stage="CORE_RESTORE";
            s_report.status=status;
            return 0U;
        }
    }
    if (s_pending_restore != 0U)
    {
        for (attempt = 0U; attempt < ATE_SWD_RESTORE_ATTEMPTS; ++attempt)
        {
            ++s_report.restore_attempts;
            status = connect_target();
            if (status == SWD_OK) { status = halt_for_cleanup(); }
            if (status == SWD_OK) { status = Swd_WriteWords(s_ram_base,s_backup,s_ram_bytes/4U); }
            if (status == SWD_OK) { status = Swd_ReadWords(s_ram_base,s_readback,s_ram_bytes/4U); }
            if (status == SWD_OK && memcmp(s_backup,s_readback,s_ram_bytes) != 0)
            {
                status = SWD_VERIFY_MISMATCH;
            }
            if (status == SWD_OK)
            {
                s_report.crc_after = crc_words(s_readback);
                s_pending_restore = 0U;
                s_report.restored = 1U;
            }
            LOG("[HOST_A] SWD RESTORE attempt=%lu, transport=%s, match=%s\r\n",
                (unsigned long)s_report.restore_attempts, Swd_StatusName(status),
                s_pending_restore == 0U ? "YES" : "NO");
            if (s_pending_restore == 0U) { break; }
        }
        if (s_pending_restore != 0U)
        {
            s_report.stage = "RESTORE";
            s_report.status = status;
            return 0U;
        }
    }
    if (s_pending_control != 0U)
    {
        /* 原连接可能已经FAULT/丢失，重新同步但不复位目标。 */
        status = connect_target();
        if (status == SWD_OK) { status = Swd_Read32(ATE_SWD_COUNTER_ADDRESS, &s_report.counter_before); }
        if (status == SWD_OK)
        {
            status=s_report.exec_mode!=0U ? SwdCore_Resume(s_original_debug_enable) : Swd_Resume(s_original_debug_enable);
        }
        if (status != SWD_OK)
        {
            s_report.stage = "RESUME";
            s_report.status = status;
            return 0U;
        }
        s_pending_control = 0U;
        s_report.resumed = 1U;
        if (s_report.exec_mode!=0U) { SwdCore_WatchEnd(); }
        for (attempt = 0U; attempt < 5U; ++attempt)
        {
            HAL_Delay(20U);
            status = Swd_Read32(ATE_SWD_COUNTER_ADDRESS, &s_report.counter_after);
            if (status != SWD_OK) { break; }
            if (s_report.counter_after != s_report.counter_before)
            {
                s_report.progress_seen = 1U;
                break;
            }
        }
        LOG("[HOST_A] SWD RUN resumed=YES, progress=%s, counter=%lu->%lu\r\n",
            s_report.progress_seen != 0U ? "YES" : "NO",
            (unsigned long)s_report.counter_before, (unsigned long)s_report.counter_after);
        if (s_report.progress_seen == 0U)
        {
            s_report.stage = "RUN_PROGRESS";
            s_report.status = status == SWD_OK ? SWD_STATE_TIMEOUT : status;
            return 0U;
        }
    }
    return 1U;
}

static void finish(uint32_t started)
{
    SwdStats stats;
    FlashCycleReport flash_report;
    static const char *const names[] = {"NOT_RUN", "PASS", "TEST_FAIL", "REFUSED",
        "RECOVERY_REQUIRED", "RECOVERED", "LOG_FAIL"};
    s_report.pending_restore = s_pending_restore;
    s_report.pending_control = s_pending_control;
    s_report.pending_registers=s_pending_registers;
    s_report.reset_seen=s_report.exec_mode!=0U ? SwdCore_ResetSeen() : 0U;
    memset(&flash_report,0,sizeof(flash_report));
    if (s_report.exec_mode>=2U)
    {
        App_FlashCycleGetReport(&flash_report);
        s_report.pending_flash=flash_report.pending_flash;
        s_report.pending_flash_controller=flash_report.pending_controller;
        if (flash_report.log_failed!=0U) { s_report.log_failed=1U; }
    }
    Swd_GetStats(&stats);
    if (s_report.exec_mode!=0U && (s_pending_restore!=0U || s_pending_registers!=0U || s_pending_control!=0U))
    {
        Swd_CloseRetainDebug();
    }
    else { Swd_Close(); }
    s_report.elapsed_ms = (uint32_t)(HAL_GetTick() - started);
    if (s_report.log_failed != 0U && s_report.result != SWD_TEST_RECOVERY_REQUIRED)
    {
        s_report.result = SWD_TEST_LOG_FAILED;
    }
    if (s_report.exec_mode>=2U)
    {
        LOG("[HOST_A] FLASH summary result=%s, stage=%s, status=%s, verified=%s\r\n",
            names[s_report.result],s_report.stage,Swd_StatusName(s_report.status),s_report.exec_passed!=0U ? "YES" : "NO");
        LOG("[HOST_A] FLASH blank_restored=%s, controller_restored=%s, pending_flash=%lu, pending_controller=%lu\r\n",
            flash_report.flash_restored!=0U ? "YES" : "NO",flash_report.controller_restored!=0U ? "YES" : "NO",
            (unsigned long)flash_report.pending_flash,(unsigned long)flash_report.pending_controller);
        if (s_report.exec_mode==3U)
        {
            LOG("[HOST_A] FLASH INIT backup_match=%s, initial_blank=%s, blank_verified=%s\r\n",
                flash_report.reference_match!=0U ? "YES" : "NO",flash_report.initial_blank!=0U ? "YES" : "NO",
                flash_report.initialization_verified!=0U ? "YES" : "NO");
        }
        LOG("[HOST_A] FLASH core_restored=%s, pending_core=%lu, reset_seen=%s\r\n",
            s_report.registers_restored!=0U ? "YES" : "NO",(unsigned long)s_pending_registers,
            s_report.reset_seen!=0U ? "YES" : "NO");
    }
    else if (s_report.exec_mode!=0U)
    {
        LOG("[HOST_A] EXEC summary result=%s, stage=%s, status=%s, verified=%s\r\n",
            names[s_report.result],s_report.stage,Swd_StatusName(s_report.status),s_report.exec_passed!=0U ? "YES" : "NO");
        LOG("[HOST_A] EXEC core_restored=%s, pending_core=%lu, reset_seen=%s\r\n",
            s_report.registers_restored!=0U ? "YES" : "NO",(unsigned long)s_pending_registers,
            s_report.reset_seen!=0U ? "YES" : "NO");
    }
    else
    {
        LOG("[HOST_A] SWD summary result=%s, stage=%s, status=%s, patterns=%lu/3\r\n",
            names[s_report.result], s_report.stage, Swd_StatusName(s_report.status),
            (unsigned long)s_report.patterns_passed);
    }
    LOG("[HOST_A] SWD restored=%s, resumed=%s, pending_ram=%lu, pending_control=%lu, elapsed_ms=%lu\r\n",
        s_report.restored != 0U ? "YES" : "NO", s_report.resumed != 0U ? "YES" : "NO",
        (unsigned long)s_report.pending_restore, (unsigned long)s_report.pending_control,
        (unsigned long)s_report.elapsed_ms);
    LOG("[HOST_A] SWD CRC before=0x%08lX, after=0x%08lX, touched=%lu\r\n",
        (unsigned long)s_report.crc_before, (unsigned long)s_report.crc_after,
        (unsigned long)s_report.ram_touched);
    LOG("[HOST_A] SWD transfers=%lu, wait=%lu, fault=%lu, parity=%lu, protocol=%lu, last_ack=%lu\r\n",
        (unsigned long)stats.transfers, (unsigned long)stats.waits, (unsigned long)stats.faults,
        (unsigned long)stats.parity_errors, (unsigned long)stats.protocol_errors,
        (unsigned long)stats.last_ack);
    if (s_report.log_failed != 0U && s_report.result != SWD_TEST_RECOVERY_REQUIRED)
    {
        s_report.result = SWD_TEST_LOG_FAILED;
        LOG("[HOST_A] SWD LOG_IO_FAILED: inspect report; cleanup was not skipped\r\n");
    }
}

static SwdTestResult run_test(uint8_t exec_mode,const uint8_t *file,uint32_t file_bytes,uint32_t file_crc)
{
    uint32_t started = HAL_GetTick();
    uint32_t dhcsr;
    uint32_t pattern;
    uint32_t n;
    uint8_t clean;
    if (s_pending_restore != 0U || s_pending_control != 0U || s_pending_registers!=0U || App_FlashCyclePending()!=0U)
    {
        LOG("[HOST_A] SWD REFUSED_PENDING: use r; keep A powered to retain RAM backup\r\n");
        return SWD_TEST_RECOVERY_REQUIRED;
    }
    memset(&s_report, 0, sizeof(s_report));
    s_report.result = SWD_TEST_FAILED;
    s_report.status = SWD_OK;
    s_report.stage = "CONNECT_PROFILE";
    s_report.exec_mode=exec_mode;
    s_ram_base=exec_mode>=2U ? ATE_FLASH_WORK_BASE : ATE_SWD_TEST_BASE;
    s_ram_bytes=exec_mode>=2U ? ATE_FLASH_WORK_BYTES : ATE_SWD_TEST_BYTES;
    s_core_selectors=exec_mode>=2U ? s_flash_selectors : s_probe_selectors;
    s_core_count=exec_mode>=2U ? 10U : 4U;
    if (exec_mode>=2U) { App_FlashCycleReset(); }
    Swd_Init();
    if (exec_mode>=2U)
    {
        if (exec_mode==4U)
        {
            LOG("[HOST_A] FLASH FILE_TEST START bytes=%lu, CRC=0x%08lX; sector=2 only; final state=BLANK\r\n",
                (unsigned long)file_bytes,(unsigned long)file_crc);
        }
        if (exec_mode==3U)
        {
            LOG("[HOST_A] FLASH INIT_TEST START sector=2; source must match BACKUP_019 or all FF; final state=BLANK\r\n");
        }
        LOG("[HOST_A] FLASH START sector=2, base=0x%08lX, bytes=%lu; guarded source check\r\n",
            (unsigned long)ATE_FLASH_TEST_BASE,(unsigned long)ATE_FLASH_TEST_BYTES);
    }
    else { LOG("[HOST_A] SWD START: PC0=CLK, PC1=IO, PC2=RESET; no target reset/Flash writes\r\n"); }
    s_report.status = connect_target();
    LOG("[HOST_A] SWD DP=0x%08lX, AP=0x%08lX, DBGMCU=0x%08lX, Flash=%lu KB\r\n",
        (unsigned long)s_report.dp_id, (unsigned long)s_report.ap_id,
        (unsigned long)s_report.chip_id, (unsigned long)s_report.flash_kb);
    LOG("[HOST_A] SWD UID=%08lX-%08lX-%08lX\r\n", (unsigned long)s_report.uid[0],
        (unsigned long)s_report.uid[1], (unsigned long)s_report.uid[2]);
    if (s_report.status != SWD_OK) { goto done; }
    s_report.stage = "INITIAL_STATE";
    s_report.status = Swd_Read32(SWD_DHCSR_ADDRESS, &dhcsr);
    if (s_report.status != SWD_OK) { goto done; }
    if ((dhcsr & (SWD_DHCSR_HALT_STATUS | 0xEU)) != 0U)
    {
        s_report.result = SWD_TEST_REFUSED;
        goto done;
    }
    s_original_debug_enable = dhcsr & SWD_DHCSR_DEBUG_ENABLE;
    s_pending_control = 1U; /* 写暂停指令可能已生效，即使随后读回失败也须释放。 */
    s_report.stage = "HALT";
    s_report.status = Swd_Halt();
    if (s_report.status != SWD_OK) { goto cleanup; }
    LOG("[HOST_A] SWD HALT PASS; test_base=0x%08lX, bytes=%u\r\n",
        (unsigned long)s_ram_base, (unsigned int)s_ram_bytes);
    if (exec_mode!=0U)
    {
        s_report.stage="RESET_WATCH";
        s_report.status=SwdCore_WatchBegin();
        if (s_report.status!=SWD_OK) { goto cleanup; }
    }
    s_report.stage = "BACKUP";
    s_report.status = Swd_ReadWords(s_ram_base,s_backup,s_ram_bytes/4U);
    if (s_report.status != SWD_OK) { goto cleanup; }
    s_report.crc_before = crc_words(s_backup);
    if (exec_mode>=2U)
    {
        FlashCycleReport flash_report;
        s_report.status=backup_core();
        if (s_report.status==SWD_OK)
        {
            if (exec_mode>=3U && s_report.log_failed!=0U) { s_report.status=SWD_FLASH_GUARD; }
            else if (exec_mode==4U) { s_report.status=App_FlashCycleFileRun(invoke_flash,file,file_bytes,file_crc); }
            else { s_report.status=exec_mode==3U ? App_FlashCycleInitRun(invoke_flash) : App_FlashCycleRun(invoke_flash); }
            App_FlashCycleGetReport(&flash_report);
            if (s_report.status==SWD_OK) { s_report.exec_passed=1U; }
            else
            {
                s_report.stage=flash_report.stage;
                if (s_report.status==SWD_FLASH_GUARD || s_report.status==SWD_FLASH_NOT_BLANK) { s_report.result=SWD_TEST_REFUSED; }
            }
        }
        if (s_report.status==SWD_OK) { s_report.stage="COMPLETE";s_report.result=SWD_TEST_PASS; }
        goto cleanup;
    }
    if (exec_mode!=0U)
    {
        s_report.status=execute_probe();
        if (s_report.status==SWD_OK)
        {
            s_report.stage="COMPLETE";
            s_report.result=SWD_TEST_PASS;
        }
        goto cleanup;
    }
    for (pattern = 0U; pattern < 3U; ++pattern)
    {
        if ((uint32_t)(HAL_GetTick() - started) >= ATE_SWD_TEST_BUDGET_MS)
        {
            s_report.stage = "TEST_BUDGET";
            s_report.status = SWD_STATE_TIMEOUT;
            goto cleanup;
        }
        for (n = 0U; n < ATE_SWD_TEST_WORDS; ++n)
        {
            s_pattern[n] = pattern == 0U ? 0x55555555U :
                (pattern == 1U ? 0xAAAAAAAAU : (ATE_SWD_TEST_BASE + n * 4U) ^ 0xA55A3CC3U);
        }
        s_report.stage = "PATTERN_WRITE";
        s_pending_restore = 1U; /* 先置位，再写，覆盖部分成功后报错。 */
        s_report.ram_touched = 1U;
        s_report.status = Swd_WriteWords(ATE_SWD_TEST_BASE, s_pattern, ATE_SWD_TEST_WORDS);
        if (s_report.status != SWD_OK) { goto cleanup; }
        s_report.stage = "PATTERN_READ";
        s_report.status = Swd_ReadWords(ATE_SWD_TEST_BASE, s_readback, ATE_SWD_TEST_WORDS);
        if (s_report.status != SWD_OK) { goto cleanup; }
        if (memcmp(s_pattern,s_readback,s_ram_bytes) != 0)
        {
            s_report.stage = "PATTERN_MISMATCH";
            s_report.status = SWD_VERIFY_MISMATCH;
            goto cleanup;
        }
        ++s_report.patterns_passed;
        LOG("[HOST_A] SWD PATTERN_%lu PASS\r\n", (unsigned long)(pattern + 1U));
    }
    s_report.stage = "COMPLETE";
    s_report.result = SWD_TEST_PASS;
cleanup:
    clean = restore_and_resume();
    if (clean == 0U)
    {
        s_report.result = (s_pending_restore != 0U || s_pending_control != 0U || s_pending_registers!=0U || App_FlashCyclePending()!=0U) ?
            SWD_TEST_RECOVERY_REQUIRED : SWD_TEST_FAILED;
    }
done:
    finish(started);
    return s_report.result;
}

SwdTestResult App_SwdTestRun(void) { return run_test(0U,NULL,0U,0U); }
SwdTestResult App_SwdExecRun(void) { return run_test(1U,NULL,0U,0U); }
SwdTestResult App_SwdFlashRun(void) { return run_test(2U,NULL,0U,0U); }
SwdTestResult App_SwdFlashInitRun(void) { return run_test(3U,NULL,0U,0U); }

SwdTestResult App_SwdFileRun(const uint8_t *data,uint32_t bytes,uint32_t crc)
{
    if (data==NULL || bytes==0U || bytes>ATE_FLASH_TEST_BYTES || Crc32_IeeeExtend(0U,data,bytes)!=crc)
    { return SWD_TEST_REFUSED; }
    return run_test(4U,data,bytes,crc);
}

SwdTestResult App_SwdTestRecover(void)
{
    uint32_t started = HAL_GetTick();
    if (s_pending_restore == 0U && s_pending_control == 0U && s_pending_registers==0U && App_FlashCyclePending()==0U)
    {
        LOG("[HOST_A] SWD RECOVER: nothing pending; no target access\r\n");
        return s_report.result;
    }
    s_report.log_failed = 0U;
    s_report.stage = "MANUAL_RECOVERY";
    s_report.status = SWD_OK;
    Swd_Init();
    if (restore_and_resume() != 0U) { s_report.result = SWD_TEST_RECOVERED; }
    else
    {
        s_report.result = (s_pending_restore != 0U || s_pending_control != 0U || s_pending_registers!=0U || App_FlashCyclePending()!=0U) ?
            SWD_TEST_RECOVERY_REQUIRED : SWD_TEST_FAILED;
    }
    finish(started);
    return s_report.result;
}

void App_SwdTestGetReport(SwdTestReport *report)
{
    if (report != NULL) { *report = s_report; }
}
