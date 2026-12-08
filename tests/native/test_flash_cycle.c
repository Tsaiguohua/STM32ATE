#include "app_swd_test.h"
#include "swd_core.h"
#include "ate_config.h"
#include "ate_swd_contract.h"
#include "ate_target_identity.h"
#include "bsp_uart.h"
#include "bsp_swd_port.h"
#include "flash_fixture.h"
#include "flash_algo_blob.h"
#include "flash_init_reference.h"
#include "app_flash_cycle.h"
#include "ate_target_image.h"
#include "app_image_verify.h"
#include "crc32_stream.h"
#include <assert.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

/* 实际App+swd_core代码，模拟DCRSR握手/核心寄存器/受限Thumb载荷。
 * 不模拟线缆电气、Cortex-M流水线、异常栈或物理复位时序。
 */
static const char *testcase;
static uint32_t file_size,swd_connects;
static uint8_t file_payload[ATE_FLASH_TEST_BYTES+1U];
static uint32_t ram[64],original[32],regs[17],original_regs[17];
static uint32_t tick,counter,ctrl,dcrdr,core_requests,core_writes,ram_writes,exec_calls,resume_calls;
static uint8_t halted,ready=1U,reset_sticky,fault_off,one_shot,ready_delay;
static uint8_t flash_mem[ATE_FLASH_TEST_BYTES],original_flash[ATE_FLASH_TEST_BYTES],fixture[ATE_TARGET_IMAGE_BYTES];
static uint32_t workspace[ATE_FLASH_WORK_BYTES/4U],original_work[ATE_FLASH_WORK_BYTES/4U];
static uint32_t flash_cr,flash_acr,flash_sr,flash_opt,original_cr,original_acr,key_stage,erases,programs,uploads;
static uint8_t is_case(const char *name) { return strcmp(testcase,name)==0; }
static uint8_t inject(const char *name)
{
    if (fault_off!=0U) { return 0U; }
    if (is_case(name)) { return 1U; }
    if (strncmp(testcase,"init_",5U)==0 || strncmp(testcase,"file_",5U)==0)
    {
        return strcmp(testcase+5U,strncmp(name,"flash_",6U)==0 ? name+6U : name)==0;
    }
    return 0U;
}
void Swd_Init(void) {}
void Swd_Close(void) {}
void Swd_CloseRetainDebug(void) {}
void Swd_GetStats(SwdStats *stats) { memset(stats,0,sizeof(*stats)); }
const char *Swd_StatusName(SwdStatus status) { (void)status;return "MODEL"; }
SwdStatus Swd_Connect(uint32_t *dp,uint32_t *ap) { ++swd_connects;*dp=0x2BA01477U;*ap=0x24770011U;return SWD_OK; }
SwdStatus Swd_Read32(uint32_t address,uint32_t *value)
{
    ++tick;
    if (address==SWD_DHCSR_ADDRESS)
    {
        if (ready_delay!=0U) { --ready_delay;if (ready_delay==0U) { ready=1U; } }
        *value=ctrl|(halted!=0U ? SWD_DHCSR_HALT_STATUS : 0U)|(ready!=0U ? 0x10000U : 0U)|
            (reset_sticky!=0U ? 0x02000000U : 0U);
        reset_sticky=0U;
    }
    else if (address==SWD_CORE_DCRDR) { *value=dcrdr; }
    else if (address==ATE_SWD_DBGMCU_ADDRESS) { *value=0x101F6413U; }
    else if (address==ATE_SWD_FLASH_WORD_ADDRESS) { *value=1024U<<16U; }
    else if (address==ATE_SWD_COUNTER_ADDRESS) { *value=counter; }
    else if (address==ATE_FLASH_SR) { *value=flash_sr; }
    else if (address==ATE_FLASH_CR) { *value=flash_cr; }
    else if (address==ATE_FLASH_ACR) { *value=flash_acr; }
    else if (address==ATE_FLASH_OPTCR) { *value=flash_opt; }
    else { assert(!"unexpected read address"); }
    return SWD_OK;
}
static void run_thumb_probe(void)
{
    uint32_t index=(regs[0]-ATE_SWD_RESERVED_BASE)/4U;
    uint8_t *code=(uint8_t *)&ram[16];
    assert(regs[15]==ATE_SWD_TEST_BASE && regs[16]==SWD_CORE_THUMB);
    assert(index==16U+ATE_EXEC_DATA_OFFSET/4U);
    /* 独立解码已由ARMASM重建核对的三条指令，而非由主机直接写期望结果。 */
    assert(code[0]==0x01U && code[1]==0x68U);regs[1]=ram[index];
    assert(code[2]==0xC9U && code[3]==0x43U);regs[1]=~regs[1];
    regs[16]=(regs[16]&~0xC0000000U)|(regs[1]&0x80000000U)|(regs[1]==0U ? 0x40000000U : 0U);
    assert(code[4]==0x41U && code[5]==0x60U);ram[index+1U]=regs[1];
    assert(code[6]==0x00U && code[7]==0xBEU);regs[15]=ATE_SWD_TEST_BASE+6U;
    if (inject("bad_result")) { ram[index+1U]^=1U; }
    if (inject("wrong_pc")) { regs[15]=0x08003330U; }
    if (inject("pc_after_bkpt")) { regs[15]+=2U; }
    if (inject("unsafe_sp")) { regs[13]^=8U; }
}

static void run_flash_algorithm(void)
{
    uint32_t *p=&workspace[ATE_FLASH_PARAMS_OFFSET/4U];
    uint8_t *data=(uint8_t *)workspace+ATE_FLASH_DATA_OFFSET;
    uint32_t op=p[0],address=p[1],bytes=p[2],n,result=0U,completed=0U;
    assert(regs[0]==ATE_FLASH_WORK_BASE+ATE_FLASH_PARAMS_OFFSET);
    assert(memcmp(workspace,s_flash_algo_words,ATE_FLASH_ALGO_BYTES)==0);
    assert((flash_cr&ATE_FLASH_LOCK)==0U && (flash_acr&ATE_FLASH_CACHE_ENABLES)==0U);
    if (inject("flash_bad_param") && op==1U) { address=0x08000000U; }
    if (op==0U)
    {
        ++erases;
        if ((inject("flash_cleanup_erase_fail") && erases>=2U) ||
            (inject("initial_erase_error") && erases==1U)) { result=3U; }
        else { memset(flash_mem,0xFF,sizeof(flash_mem)); }
        if (inject("flash_blank_verify_fail") && erases>=2U) { flash_mem[1000]=0U; }
        if (inject("first_blank_bad") && erases==1U) { flash_mem[1000]=0U; }
    }
    else if (op==1U)
    {
        ++programs;
        if (address<ATE_FLASH_TEST_BASE || address>=ATE_FLASH_TEST_END || bytes==0U ||
            bytes>ATE_FLASH_DATA_BYTES || bytes>ATE_FLASH_TEST_END-address) { result=1U; }
        else
        {
            for (n=0U;n<bytes;++n)
            {
                flash_mem[address-ATE_FLASH_TEST_BASE+n]&=data[n];++completed;
                if (inject("flash_program_error") && n==7U) { result=3U;break; }
            }
        }
        if (inject("flash_bad_completed")) { completed=bytes-1U; }
    }
    else { result=1U; }
    if (inject("program_budget") && op==1U && programs==1U) { tick+=ATE_FLASH_BUDGET_MS; }
    if (inject("source_mutation") && op==1U && programs==1U) { file_payload[3000]^=1U; }
    for (n=1U;n<8U;++n) { regs[n]=0xCC000000U+n; }
    flash_cr=0U;flash_sr=result==3U ? 0x80U : 1U;
    p[4]=result;p[5]=flash_sr;p[6]=completed;p[7]=ATE_FLASH_RETURN_MAGIC;
    regs[15]=ATE_FLASH_WORK_BASE+ATE_FLASH_ALGO_BKPT_OFFSET;regs[16]=SWD_CORE_THUMB|0x80000000U;
}

SwdStatus Swd_Write32(uint32_t address,uint32_t value)
{
    uint32_t next,reg;
    ++tick;
    if (address==ATE_FLASH_OPTCR) { assert(!"never change option bytes"); }
    if (address==ATE_FLASH_ACR)
    {
        assert(halted!=0U && (value&0xFU)==(original_acr&0xFU));
        if ((value&ATE_FLASH_CACHE_RESETS)!=0U) { assert((value&ATE_FLASH_CACHE_ENABLES)==0U); }
        if (inject("flash_cache_restore_fail") && value==original_acr && erases>=2U) { return SWD_FAULT; }
        flash_acr=value;return SWD_OK;
    }
    if (address==ATE_FLASH_KEYR)
    {
        assert((flash_sr&ATE_FLASH_BUSY)==0U && halted!=0U);
        if (key_stage==0U) { assert(value==0x45670123U);key_stage=1U; }
        else { assert(value==0xCDEF89ABU);key_stage=0U;if (!inject("flash_unlock_fail")) { flash_cr&=~ATE_FLASH_LOCK; } }
        return SWD_OK;
    }
    if (address==ATE_FLASH_CR)
    {
        assert((flash_sr&ATE_FLASH_BUSY)==0U && halted!=0U && (value&7U)==0U && (value&0x10000U)==0U);
        if (inject("flash_lock_restore_fail") && (value&ATE_FLASH_LOCK)!=0U && erases>=2U) { return SWD_FAULT; }
        flash_cr=value;return SWD_OK;
    }
    if (address==ATE_FLASH_SR) { assert((value&~ATE_FLASH_CLEAR_FLAGS)==0U);flash_sr&=~value;return SWD_OK; }
    if (address==SWD_DHCSR_ADDRESS)
    {
        assert((value>>16U)==0xA05FU);next=value&0xFU;
        /* 重点断言：禁止运行中改MASK，禁止清HALT与改MASK合并。 */
        if ((ctrl&1U)!=0U && (next&1U)!=0U && ((ctrl^next)&8U)!=0U)
        {
            assert(halted!=0U && (next&2U)!=0U);
        }
        if ((next&2U)!=0U) { ctrl=next;halted=1U;return SWD_OK; }
        if ((next&9U)==9U)
        {
            ++exec_calls;ctrl=next;
            if (inject("ignored_run")) { halted=1U;ctrl|=2U;return SWD_OK; }
            if (inject("reset_during_exec"))
            {
                reset_sticky=1U;halted=0U;regs[15]=0x0800019CU;regs[16]=SWD_CORE_THUMB;return SWD_OK;
            }
            if (regs[15]==ATE_FLASH_WORK_BASE)
            {
                if (inject("flash_reset_during_exec"))
                {
                    reset_sticky=1U;halted=0U;regs[15]=0x0800019CU;regs[16]=SWD_CORE_THUMB;return SWD_OK;
                }
                run_flash_algorithm();
            }
            else { run_thumb_probe(); }
            if (inject("exception")) { regs[16]|=3U;halted=0U; }
            else { halted=inject("no_halt") ? 0U : 1U; }
            if (halted!=0U) { ctrl|=2U; }
            return SWD_OK;
        }
        ++resume_calls;
        if (inject("resume_fail") || inject("flash_resume_fail")) { return SWD_FAULT; }
        ctrl=next;halted=0U;
        return inject("resume_ack_fail") || inject("flash_resume_ack_fail") ? SWD_FAULT : SWD_OK;
    }
    assert(halted!=0U);
    if (address==SWD_CORE_DCRDR) { dcrdr=value;return SWD_OK; }
    assert(address==SWD_CORE_DCRSR);reg=value&0x1FU;assert(reg<=16U);++core_requests;
    ready=inject("reg_ready_timeout") ? 0U : 1U;
    if (is_case("reg_ready_delayed")) { ready=0U;ready_delay=3U; }
    if ((value&0x10000U)==0U)
    {
        if (inject("core_backup_fail") && one_shot==0U) { one_shot=1U;return SWD_FAULT; }
        dcrdr=regs[reg];return SWD_OK;
    }
    ++core_writes;regs[reg]=reg==15U ? dcrdr&~1U : dcrdr;
    if (reg==15U) { regs[16]&=~0x0600FC00U; }
    if (inject("setup_fail") && one_shot==0U) { one_shot=1U;return SWD_FAULT; }
    if (inject("flash_core_restore_fail") && exec_calls>=4U && dcrdr==original_regs[reg]) { return SWD_FAULT; }
    if (exec_calls!=0U && dcrdr==original_regs[reg])
    {
        if (inject("restore_reg_fail")) { return SWD_FAULT; }
        if (inject("restore_reg_mismatch") && reg==1U) { regs[reg]^=1U; }
    }
    return SWD_OK;
}
SwdStatus Swd_ReadWords(uint32_t address,uint32_t *values,uint32_t count)
{
    uint32_t uid[3]={ATE_FIXTURE_UID0,ATE_FIXTURE_UID1,ATE_FIXTURE_UID2};
    tick+=count;
    if (address==ATE_SWD_UID_ADDRESS)
    {
        assert(count==3U);if (inject("wrong_uid")) { uid[0]^=1U; }
        memcpy(values,uid,sizeof(uid));return SWD_OK;
    }
    if (address==ATE_SWD_RESERVED_BASE) { assert(count==6U);memcpy(values,ram,24U);return SWD_OK; }
    if (address==ATE_SWD_TEST_BASE)
    {
        assert(halted!=0U && count==32U);memcpy(values,&ram[16],128U);
        if (inject("upload_mismatch") && ram_writes==1U) { values[0]^=1U; }
        return SWD_OK;
    }
    if (address>=ATE_TARGET_IMAGE_BASE && address<ATE_TARGET_IMAGE_BASE+ATE_TARGET_IMAGE_BYTES)
    {
        assert(halted!=0U && (flash_acr&ATE_FLASH_CACHE_ENABLES)==0U);
        assert(address+count*4U<=ATE_TARGET_IMAGE_BASE+ATE_TARGET_IMAGE_BYTES);
        memcpy(values,fixture+address-ATE_TARGET_IMAGE_BASE,count*4U);
        if (inject("flash_read_fail")) { return SWD_FAULT; }
        if (inject("flash_budget")) { tick+=ATE_FLASH_BUDGET_MS; }
        return SWD_OK;
    }
    if (address>=ATE_FLASH_TEST_BASE && address<ATE_FLASH_TEST_END)
    {
        assert(halted!=0U && (flash_acr&ATE_FLASH_CACHE_ENABLES)==0U && address+count*4U<=ATE_FLASH_TEST_END);
        memcpy(values,flash_mem+address-ATE_FLASH_TEST_BASE,count*4U);
        if (inject("flash_verify_mismatch") && erases==1U &&
            programs==(strncmp(testcase,"file_",5U)==0 ? (file_size+255U)/256U : 2U)) { values[0]^=1U; }
        if (inject("source_read_fail") && erases==0U) { return SWD_FAULT; }
        if (inject("source_budget") && erases==0U) { tick+=ATE_FLASH_BUDGET_MS; }
        if (inject("padding_mismatch") && erases==1U && programs==(file_size+255U)/256U &&
            address+count*4U==ATE_FLASH_TEST_END) { values[count-1U]^=1U; }
        return SWD_OK;
    }
    if (address==ATE_FLASH_WORK_BASE)
    {
        assert(count==ATE_FLASH_WORK_BYTES/4U && halted!=0U);memcpy(values,workspace,sizeof(workspace));
        if (inject("flash_upload_mismatch") && uploads==1U) { values[0]^=1U; }
        return SWD_OK;
    }
    if (address==ATE_FLASH_WORK_BASE+ATE_FLASH_PARAMS_OFFSET+16U)
    {
        assert(count==4U && halted!=0U);memcpy(values,&workspace[(ATE_FLASH_PARAMS_OFFSET+16U)/4U],16U);return SWD_OK;
    }
    assert(address==ATE_SWD_TEST_BASE+ATE_EXEC_DATA_OFFSET && count==2U && halted!=0U);
    memcpy(values,&ram[16U+ATE_EXEC_DATA_OFFSET/4U],8U);return SWD_OK;
}
SwdStatus Swd_WriteWords(uint32_t address,const uint32_t *values,uint32_t count)
{
    uint8_t restore;
    if (address==ATE_FLASH_WORK_BASE)
    {
        assert(count==ATE_FLASH_WORK_BYTES/4U && halted!=0U);
        if (memcmp(values,original_work,sizeof(workspace))!=0) { ++uploads; }
        else if (inject("flash_ram_restore_fail")) { return SWD_FAULT; }
        memcpy(workspace,values,sizeof(workspace));return SWD_OK;
    }
    assert(address==ATE_SWD_TEST_BASE && count==32U && halted!=0U);
    ++ram_writes;tick+=count;restore=memcmp(values,original,128U)==0;
    if (inject("upload_fail") && restore==0U)
    {
        memcpy(&ram[16],values,20U);return SWD_FAULT;
    }
    if (inject("restore_ram_fail") && restore!=0U) { return SWD_FAULT; }
    memcpy(&ram[16],values,128U);return SWD_OK;
}
SwdStatus Swd_Halt(void) { halted=1U;ctrl=3U;return SWD_OK; }
SwdStatus Swd_Resume(uint32_t original_debug_enable)
{
    assert((ctrl&8U)==0U);ctrl=original_debug_enable&1U;halted=0U;++resume_calls;return SWD_OK;
}
uint32_t HAL_GetTick(void) { return tick; }
void HAL_Delay(uint32_t ms) { tick+=ms;if (halted==0U && !inject("no_progress")) { ++counter; } }
uint32_t BSP_SwdPortNowMs(void) { return tick; }
void BSP_SwdPortSleepMs(uint32_t ms) { tick+=ms; }
HAL_StatusTypeDef BSP_UartPrintf(const char *format,...)
{
    char line[ATE_LOG_BUFFER_SIZE];int length;va_list ap;
    va_start(ap,format);length=vsnprintf(line,sizeof(line),format,ap);va_end(ap);
    assert(length>=0 && (size_t)length<sizeof(line));
    if (strstr(line,"FLASH RETURN")!=NULL) { assert(length>=2 && line[length-2]==13 && line[length-1]==10); }
    if (inject("progress_log_fail") && strstr(line,"FLASH FILE PROGRESS")!=NULL) { return HAL_ERROR; }
    if ((inject("source_log_fail") && strstr(line,"FLASH INIT SOURCE")!=NULL) ||
        (inject("after_erase_log_fail") && strstr(line,"FLASH INIT blank")!=NULL)) { return HAL_ERROR; }
    return inject("log_fail") || inject("flash_log_fail") ? HAL_ERROR : HAL_OK;
}
static void assert_restored(void)
{
    assert(memcmp(&ram[16],original,128U)==0);
    assert(memcmp(regs,original_regs,sizeof(regs))==0);
    assert(halted==0U && ctrl==(is_case("debug_enabled") ? 1U : 0U));
}
static void test_core_api(void)
{
    uint32_t value=0U,before;
    if (is_case("core_arguments"))
    {
        before=core_requests;assert(SwdCore_Read(17U,&value)==SWD_ARGUMENT);
        assert(SwdCore_Read(0U,NULL)==SWD_ARGUMENT && SwdCore_Write(17U,0U)==SWD_ARGUMENT);
        assert(SwdCore_SetMask(2U)==SWD_ARGUMENT && core_requests==before);
    }
    else if (is_case("core_running"))
    {
        assert(SwdCore_Read(0U,&value)==SWD_CORE_CONTEXT && SwdCore_SetMask(1U)==SWD_CORE_CONTEXT);
        assert(core_requests==0U && core_writes==0U);
    }
    else
    {
        assert(SwdCore_Halt()==SWD_OK && SwdCore_WatchBegin()==SWD_OK);
        if (is_case("core_reset_latch"))
        {
            reset_sticky=1U;assert(SwdCore_Read(0U,&value)==SWD_CORE_RESET);
            Swd_Init();assert(SwdCore_Read(0U,&value)==SWD_CORE_RESET && SwdCore_ResetSeen()!=0U);
        }
        else
        {
            assert(SwdCore_Read(0U,&value)==SWD_OK && value==original_regs[0]);
            assert(SwdCore_Write(1U,0xA5A5U)==SWD_OK && regs[1]==0xA5A5U);
            assert(SwdCore_SetMask(1U)==SWD_OK && SwdCore_Resume(0U)==SWD_OK);
            assert(halted==0U && ctrl==0U);
        }
        SwdCore_WatchEnd();
    }
}

static void flash_workflow(int argc,char **argv)
{
    FILE *file;uint32_t n,writes;SwdTestResult result;SwdTestReport report;FlashCycleReport flash_report;
    assert(argc==3);file=fopen(argv[2],"rb");assert(file!=NULL);
    assert(fread(fixture,1U,sizeof(fixture),file)==sizeof(fixture));fclose(file);
    memset(flash_mem,0xFF,sizeof(flash_mem));
    if (is_case("flash_nonblank")) { flash_mem[10]=3U; }
    if (is_case("flash_wrong_image")) { fixture[1000]^=1U; }
    memcpy(original_flash,flash_mem,sizeof(flash_mem));
    for (n=0U;n<ATE_FLASH_WORK_BYTES/4U;++n) { workspace[n]=0xA7000000U^n; }
    memcpy(original_work,workspace,sizeof(workspace));
    flash_cr=ATE_FLASH_LOCK|0x200U;flash_acr=0x705U;flash_opt=0x0FFFAAEDU;
    if (is_case("flash_protected")) { flash_opt&=~(1U<<18U); }
    if (is_case("flash_rdp")) { flash_opt=(flash_opt&~0xFF00U)|0xBB00U; }
    if (is_case("flash_unlocked")) { flash_cr&=~ATE_FLASH_LOCK; }
    if (is_case("flash_initial_error")) { flash_sr=0x20U; }
    if (is_case("flash_initial_busy")) { flash_sr=ATE_FLASH_BUSY; }
    if (is_case("flash_cache_off")) { flash_acr=0x105U; }
    original_cr=flash_cr;original_acr=flash_acr;
    if (is_case("flash_tick_wrap")) { tick=0xFFFFFF00U; }
    result=App_SwdFlashRun();App_SwdTestGetReport(&report);App_FlashCycleGetReport(&flash_report);
    assert(report.result==result && report.exec_mode==2U);
    if (is_case("flash_reset_during_exec"))
    {
        assert(result==SWD_TEST_RECOVERY_REQUIRED && report.reset_seen!=0U && resume_calls==0U);
        writes=core_writes;assert(App_SwdTestRun()==SWD_TEST_RECOVERY_REQUIRED && App_SwdExecRun()==SWD_TEST_RECOVERY_REQUIRED);
        assert(App_SwdFlashRun()==SWD_TEST_RECOVERY_REQUIRED && core_writes==writes);
        assert(App_SwdTestRecover()==SWD_TEST_RECOVERY_REQUIRED);
        printf("PASS flash_cycle/%s\n",testcase);return;
    }
    if (is_case("flash_cleanup_erase_fail") || is_case("flash_blank_verify_fail") ||
        is_case("flash_cache_restore_fail") || is_case("flash_lock_restore_fail") ||
        is_case("flash_ram_restore_fail") || is_case("flash_core_restore_fail") || is_case("flash_initial_busy") || is_case("flash_resume_fail") || is_case("flash_resume_ack_fail"))
    {
        assert(result==SWD_TEST_RECOVERY_REQUIRED && report.pending_control!=0U);
        if (is_case("flash_resume_ack_fail"))
        {
            assert(halted==0U && report.pending_registers==0U && report.pending_restore==0U);
        }
        else { assert(halted!=0U); }
        writes=core_writes;assert(App_SwdFlashRun()==SWD_TEST_RECOVERY_REQUIRED);
        assert(App_ImageVerifyRun()==IMAGE_VERIFY_REFUSED);
        assert(App_SwdTestRun()==SWD_TEST_RECOVERY_REQUIRED && App_SwdExecRun()==SWD_TEST_RECOVERY_REQUIRED && writes==core_writes);
        fault_off=1U;flash_sr=0U;assert(App_SwdTestRecover()==SWD_TEST_RECOVERED);
        App_SwdTestGetReport(&report);App_FlashCycleGetReport(&flash_report);
        assert(report.pending_control==0U && report.pending_restore==0U && report.pending_registers==0U);
        assert(!App_FlashCyclePending());
    }
    else if (is_case("flash_nonblank") || is_case("flash_wrong_image") || is_case("flash_protected") ||
        is_case("flash_rdp") || is_case("flash_unlocked") || is_case("flash_initial_error") || is_case("flash_unlock_fail"))
    {
        assert(result==SWD_TEST_REFUSED && erases==0U && programs==0U);
        assert(memcmp(flash_mem,original_flash,sizeof(flash_mem))==0);
    }
    else if (is_case("flash_normal") || is_case("flash_repeat") || is_case("flash_tick_wrap") || is_case("flash_cache_off") || is_case("flash_run_limit"))
    {
        assert(result==SWD_TEST_PASS && flash_report.flash_restored!=0U && flash_report.controller_restored!=0U);
        assert(report.registers_restored!=0U && report.restored!=0U && report.crc_before==report.crc_after);
        assert(flash_report.actual_crc==flash_report.expected_crc && flash_report.initial_blank!=0U && erases==2U && programs==2U);
        if (is_case("flash_repeat")) { assert(App_SwdFlashRun()==SWD_TEST_PASS); }
        if (is_case("flash_run_limit"))
        {
            assert(App_SwdFlashRun()==SWD_TEST_PASS && App_SwdFlashRun()==SWD_TEST_PASS);
            assert(App_SwdFlashRun()==SWD_TEST_REFUSED && erases==6U);
        }
    }
    else if (is_case("flash_log_fail")) { assert(result==SWD_TEST_LOG_FAILED); }
    else { assert(result==SWD_TEST_FAILED); }
    if (!is_case("flash_nonblank"))
    {
        for (n=0U;n<sizeof(flash_mem);++n) { assert(flash_mem[n]==0xFFU); }
    }
    assert(memcmp(workspace,original_work,sizeof(workspace))==0);
    assert(memcmp(regs,original_regs,sizeof(regs))==0 && halted==0U && ctrl==0U);
    assert(flash_cr==original_cr && flash_acr==original_acr && !App_FlashCyclePending());
    printf("PASS flash_cycle/%s\n",testcase);
}

static void flash_init_workflow(int argc,char **argv)
{
    FILE *file;uint32_t n,writes;SwdTestResult result;SwdTestReport report;FlashCycleReport fr;
    assert(argc==3 || argc==4);file=fopen(argv[2],"rb");assert(file!=NULL);
    assert(fread(fixture,1U,sizeof(fixture),file)==sizeof(fixture));fclose(file);
    memcpy(flash_mem,s_flash_init_reference,sizeof(flash_mem));
    if (is_case("init_blank")) { memset(flash_mem,0xFF,sizeof(flash_mem)); }
    if (is_case("init_unknown_head")) { flash_mem[0]^=1U; }
    if (is_case("init_unknown_middle")) { flash_mem[8192]^=1U; }
    if (is_case("init_unknown_tail")) { flash_mem[16383]^=1U; }
    if (is_case("init_crc_collision"))
    {
        assert(argc==4);file=fopen(argv[3],"rb");assert(file!=NULL);
        assert(fread(flash_mem,1U,sizeof(flash_mem),file)==sizeof(flash_mem));fclose(file);
        assert(memcmp(flash_mem,s_flash_init_reference,sizeof(flash_mem))!=0);
    }
    if (is_case("init_wrong_image")) { fixture[1000]^=1U; }
    memcpy(original_flash,flash_mem,sizeof(flash_mem));
    for (n=0U;n<ATE_FLASH_WORK_BYTES/4U;++n) { workspace[n]=0xA7000000U^n; }
    memcpy(original_work,workspace,sizeof(workspace));
    flash_cr=ATE_FLASH_LOCK|0x200U;flash_acr=0x705U;flash_opt=0x0FFFAAEDU;
    if (inject("flash_protected")) { flash_opt&=~(1U<<18U); }
    if (inject("flash_rdp")) { flash_opt=(flash_opt&~0xFF00U)|0xBB00U; }
    if (inject("flash_initial_error")) { flash_sr=0x20U; }
    original_cr=flash_cr;original_acr=flash_acr;
    if (is_case("init_tick_wrap")) { tick=0xFFFFFF00U; }
    result=App_SwdFlashInitRun();App_SwdTestGetReport(&report);App_FlashCycleGetReport(&fr);
    assert(report.result==result && report.exec_mode==3U);
    if (is_case("init_reset_during_exec"))
    {
        assert(result==SWD_TEST_RECOVERY_REQUIRED && report.reset_seen!=0U && resume_calls==0U);
        assert(erases==0U && memcmp(flash_mem,original_flash,sizeof(flash_mem))==0);
        assert(App_SwdFlashInitRun()==SWD_TEST_RECOVERY_REQUIRED);
        assert(App_SwdTestRecover()==SWD_TEST_RECOVERY_REQUIRED);
        printf("PASS flash_init/%s\n",testcase);return;
    }
    if (is_case("init_cleanup_erase_fail") || is_case("init_blank_verify_fail") ||
        is_case("init_core_restore_fail") || is_case("init_ram_restore_fail") ||
        is_case("init_resume_ack_fail"))
    {
        assert(result==SWD_TEST_RECOVERY_REQUIRED && report.pending_control!=0U);
        writes=core_writes;assert(App_SwdFlashInitRun()==SWD_TEST_RECOVERY_REQUIRED);
        assert(App_SwdFlashRun()==SWD_TEST_RECOVERY_REQUIRED && core_writes==writes);
        fault_off=1U;assert(App_SwdTestRecover()==SWD_TEST_RECOVERED);
        App_SwdTestGetReport(&report);App_FlashCycleGetReport(&fr);
        assert(report.pending_control==0U && report.pending_registers==0U && report.pending_restore==0U);
    }
    else if (is_case("init_normal") || is_case("init_blank") || is_case("init_repeat") ||
             is_case("init_then_w") || is_case("init_tick_wrap") || is_case("init_limit"))
    {
        assert(result==SWD_TEST_PASS && erases==2U && programs==2U);
        assert(fr.initialization_requested!=0U && fr.initialization_verified!=0U && fr.flash_restored!=0U);
        assert(fr.reference_match==(is_case("init_blank") ? 0U : 1U));
        assert(fr.initial_blank==(is_case("init_blank") ? 1U : 0U));
        assert(fr.actual_crc==0xA3465E79U && fr.blank_crc==0x690B37D3U);
        if (is_case("init_repeat"))
        {
            assert(App_SwdFlashInitRun()==SWD_TEST_PASS);App_FlashCycleGetReport(&fr);
            assert(fr.initial_blank!=0U && fr.reference_match==0U && erases==4U);
        }
        if (is_case("init_then_w")) { assert(App_SwdFlashRun()==SWD_TEST_PASS && erases==4U); }
        if (is_case("init_limit"))
        {
            assert(App_SwdFlashInitRun()==SWD_TEST_PASS && App_SwdFlashInitRun()==SWD_TEST_PASS);
            assert(App_SwdFlashInitRun()==SWD_TEST_REFUSED && erases==6U);
        }
    }
    else if (is_case("init_wrong_uid")) { assert(result==SWD_TEST_FAILED && erases==0U); }
    else if (is_case("init_source_read_fail") || is_case("init_source_budget"))
    {
        assert(result==SWD_TEST_FAILED && erases==0U && programs==0U);
        assert(memcmp(flash_mem,original_flash,sizeof(flash_mem))==0);
    }
    else if (is_case("init_log_fail") || is_case("init_source_log_fail") || is_case("init_after_erase_log_fail"))
    {
        assert(result==SWD_TEST_LOG_FAILED);
        if (!is_case("init_after_erase_log_fail")) { assert(erases==0U); }
    }
    else if (is_case("init_unknown_head") || is_case("init_unknown_middle") || is_case("init_unknown_tail") ||
             is_case("init_crc_collision") || is_case("init_wrong_image") || is_case("init_protected") ||
             is_case("init_rdp") || is_case("init_initial_error") || is_case("init_unlock_fail"))
    {
        assert(result==SWD_TEST_REFUSED && erases==0U && programs==0U);
        assert(memcmp(flash_mem,original_flash,sizeof(flash_mem))==0);
        if (is_case("init_crc_collision")) { assert(fr.initial_crc==ATE_FLASH_INIT_REFERENCE_CRC32 && fr.reference_match==0U); }
    }
    else { assert(result==SWD_TEST_FAILED); }
    if (erases!=0U)
    {
        for (n=0U;n<sizeof(flash_mem);++n) { assert(flash_mem[n]==0xFFU); }
    }
    assert(memcmp(workspace,original_work,sizeof(workspace))==0);
    assert(memcmp(regs,original_regs,sizeof(regs))==0 && halted==0U && ctrl==0U);
    assert(flash_cr==original_cr && flash_acr==original_acr && !App_FlashCyclePending());
    printf("PASS flash_init/%s\n",testcase);
}

static void file_workflow(int argc,char **argv)
{
    FILE *f;uint32_t n,crc,writes;SwdTestResult result;SwdTestReport report;FlashCycleReport fr;
    assert(argc==3);f=fopen(argv[2],"rb");assert(f!=NULL);
    assert(fread(fixture,1U,sizeof(fixture),f)==sizeof(fixture));fclose(f);
    file_size=is_case("file_one") ? 1U : (is_case("file_page") ? 256U : (is_case("file_maximum") ? 16384U : 4099U));
    if (is_case("file_zero")) { file_size=0U; }
    if (is_case("file_oversize")) { file_size=16385U; }
    for (n=0U;n<sizeof(file_payload);++n) { file_payload[n]=(uint8_t)(n*37U+(n>>8U)); }
    crc=Crc32_IeeeExtend(0U,file_payload,file_size);if (is_case("file_bad_crc")) { crc^=1U; }
    memset(flash_mem,0xFF,sizeof(flash_mem));if (is_case("file_nonblank")) { flash_mem[10]=1U; }
    if (is_case("file_wrong_image")) { fixture[1000]^=1U; }
    memcpy(original_flash,flash_mem,sizeof(flash_mem));
    for (n=0U;n<ATE_FLASH_WORK_BYTES/4U;++n) { workspace[n]=0xA7000000U^n; }
    memcpy(original_work,workspace,sizeof(workspace));
    flash_cr=ATE_FLASH_LOCK|0x200U;flash_acr=0x705U;flash_opt=0x0FFFAAEDU;
    original_cr=flash_cr;original_acr=flash_acr;
    if (is_case("file_tick_wrap")) { tick=0xFFFFFF00U; }
    result=App_SwdFileRun(is_case("file_null") ? NULL : file_payload,file_size,crc);
    App_SwdTestGetReport(&report);App_FlashCycleGetReport(&fr);
    if (is_case("file_null") || is_case("file_zero") || is_case("file_oversize") || is_case("file_bad_crc"))
    {
        assert(result==SWD_TEST_REFUSED && erases==0U && swd_connects==0U);
        printf("PASS flash_file/%s\n",testcase);return;
    }
    assert(report.result==result && report.exec_mode==4U);
    if (is_case("file_cleanup_erase_fail") || is_case("file_ram_restore_fail") || is_case("file_core_restore_fail") || is_case("file_resume_ack_fail"))
    {
        assert(result==SWD_TEST_RECOVERY_REQUIRED && report.pending_control!=0U);
        writes=core_writes;assert(App_SwdFileRun(file_payload,file_size,crc)==SWD_TEST_RECOVERY_REQUIRED && writes==core_writes);
        fault_off=1U;assert(App_SwdTestRecover()==SWD_TEST_RECOVERED);
    }
    else if (is_case("file_normal") || is_case("file_one") || is_case("file_page") || is_case("file_maximum") || is_case("file_repeat") || is_case("file_tick_wrap"))
    {
        assert(result==SWD_TEST_PASS && erases==2U && programs==(file_size+255U)/256U);
        assert(fr.file_bytes==file_size && fr.file_crc_actual==crc && fr.file_crc_expected==crc);
        assert(fr.flash_restored!=0U && report.restored!=0U && report.registers_restored!=0U);
        if (is_case("file_repeat")) { assert(App_SwdFileRun(file_payload,file_size,crc)==SWD_TEST_PASS && erases==4U); }
    }
    else if (is_case("file_nonblank") || is_case("file_wrong_image"))
    { assert(result==SWD_TEST_REFUSED && erases==0U && programs==0U); }
    else if (is_case("file_progress_log_fail")) { assert(result==SWD_TEST_LOG_FAILED && programs==1U && erases==2U); }
    else if (is_case("file_wrong_uid")) { assert(result==SWD_TEST_FAILED && erases==0U); }
    else { assert(result==SWD_TEST_FAILED); }
    if (erases!=0U) { for (n=0U;n<sizeof(flash_mem);++n) { assert(flash_mem[n]==0xFFU); } }
    else { assert(memcmp(flash_mem,original_flash,sizeof(flash_mem))==0); }
    assert(memcmp(workspace,original_work,sizeof(workspace))==0 && memcmp(regs,original_regs,sizeof(regs))==0);
    assert(halted==0U && ctrl==0U && flash_cr==original_cr && flash_acr==original_acr && !App_FlashCyclePending());
    printf("PASS flash_file/%s\n",testcase);
}

int main(int argc,char **argv)
{
    uint32_t n,writes;
    SwdTestResult result;SwdTestReport report;
    assert(argc>=2);testcase=argv[1];
    for (n=0U;n<64U;++n) { ram[n]=0xB6000000U^n; }
    ram[0]=ATE_SWD_MAGIC;ram[1]=~ATE_SWD_MAGIC;ram[2]=ATE_SWD_CONTRACT_VERSION;
    ram[3]=ATE_SWD_TEST_BASE;ram[4]=ATE_SWD_TEST_BYTES;
    memcpy(original,&ram[16],128U);
    for (n=0U;n<17U;++n) { regs[n]=0xA1000000U+n; }
    regs[13]=0x20001000U;regs[14]=0x08000335U;regs[15]=0x08001234U;regs[16]=0x21008000U;
    if (is_case("handler")) { regs[16]|=15U; }
    memcpy(original_regs,regs,sizeof(regs));
    if (strncmp(testcase,"file_",5U)==0) { file_workflow(argc,argv);return 0; }
    if (strncmp(testcase,"init_",5U)==0) { flash_init_workflow(argc,argv);return 0; }
    if (strncmp(testcase,"flash_",6U)==0) { flash_workflow(argc,argv);return 0; }
    if (is_case("core_arguments") || is_case("core_running") || is_case("core_transfer_mask") || is_case("core_reset_latch"))
    {
        test_core_api();printf("PASS ram_exec/%s\n",testcase);return 0;
    }
    if (is_case("tick_wrap")) { tick=0xFFFFFFF0U; }
    if (is_case("initial_halted")) { halted=1U;ctrl=3U; }
    if (is_case("debug_enabled")) { ctrl=1U; }
    result=App_SwdExecRun();App_SwdTestGetReport(&report);
    assert(report.result==result && report.exec_mode==1U);
    if (is_case("wrong_uid") || is_case("initial_halted"))
    {
        assert(ram_writes==0U && core_writes==0U && resume_calls==0U);
        assert(result==(is_case("initial_halted") ? SWD_TEST_REFUSED : SWD_TEST_FAILED));
    }
    else if (is_case("reset_during_exec") || is_case("exception") || is_case("unsafe_sp"))
    {
        assert(result==SWD_TEST_RECOVERY_REQUIRED && report.pending_registers!=0U && resume_calls==0U);
        if (is_case("reset_during_exec")) { assert(report.reset_seen!=0U); }
        writes=core_writes;assert(App_SwdTestRun()==SWD_TEST_RECOVERY_REQUIRED);
        assert(App_SwdExecRun()==SWD_TEST_RECOVERY_REQUIRED && core_writes==writes);
        assert(App_SwdTestRecover()==SWD_TEST_RECOVERY_REQUIRED);
    }
    else if (is_case("restore_reg_fail") || is_case("restore_reg_mismatch") ||
             is_case("restore_ram_fail") || is_case("resume_fail") || is_case("resume_ack_fail"))
    {
        assert(result==SWD_TEST_RECOVERY_REQUIRED);
        writes=core_writes;assert(App_SwdTestRun()==SWD_TEST_RECOVERY_REQUIRED);
        assert(App_SwdExecRun()==SWD_TEST_RECOVERY_REQUIRED && core_writes==writes);
        fault_off=1U;assert(App_SwdTestRecover()==SWD_TEST_RECOVERED);
        App_SwdTestGetReport(&report);assert(report.pending_restore==0U && report.pending_registers==0U && report.pending_control==0U);
        assert_restored();
    }
    else
    {
        assert_restored();assert(report.pending_restore==0U && report.pending_registers==0U && report.pending_control==0U);
        if (is_case("normal") || is_case("repeat") || is_case("tick_wrap") || is_case("pc_after_bkpt") ||
            is_case("debug_enabled") || is_case("reg_ready_delayed"))
        {
            assert(result==SWD_TEST_PASS && report.exec_passed!=0U && report.registers_restored!=0U);
            assert(report.crc_before==report.crc_after && report.exec_output==~report.exec_input);
            assert(report.progress_seen!=0U && report.reset_seen==0U);
            if (is_case("repeat")) { assert(App_SwdExecRun()==SWD_TEST_PASS);assert_restored(); }
        }
        else if (is_case("handler")) { assert(result==SWD_TEST_REFUSED && core_writes==0U && ram_writes==0U); }
        else if (is_case("log_fail")) { assert(result==SWD_TEST_LOG_FAILED && report.registers_restored!=0U); }
        else { assert(result==SWD_TEST_FAILED); }
    }
    for (n=48U;n<64U;++n) { assert(ram[n]==(0xB6000000U^n)); }
    printf("PASS ram_exec/%s\n",testcase);return 0;
}
