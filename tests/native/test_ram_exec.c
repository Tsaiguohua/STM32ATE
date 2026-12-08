#include "app_swd_test.h"
#include "swd_core.h"
#include "ate_config.h"
#include "ate_swd_contract.h"
#include "ate_target_identity.h"
#include "bsp_uart.h"
#include "bsp_swd_port.h"
#include <assert.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

/* 实际App+swd_core代码，模拟DCRSR握手/核心寄存器/受限Thumb载荷。
 * 不模拟线缆电气、Cortex-M流水线、异常栈或物理复位时序。
 */
static const char *testcase;
static uint32_t ram[64],original[32],regs[17],original_regs[17];
static uint32_t tick,counter,ctrl,dcrdr,core_requests,core_writes,ram_writes,exec_calls,resume_calls;
static uint8_t halted,ready=1U,reset_sticky,fault_off,one_shot,ready_delay;
static uint8_t is_case(const char *name) { return strcmp(testcase,name)==0; }
static uint8_t inject(const char *name) { return fault_off==0U && is_case(name); }
void Swd_Init(void) {}
void Swd_Close(void) {}
void Swd_CloseRetainDebug(void) {}
void Swd_GetStats(SwdStats *stats) { memset(stats,0,sizeof(*stats)); }
const char *Swd_StatusName(SwdStatus status) { (void)status;return "MODEL"; }
SwdStatus Swd_Connect(uint32_t *dp,uint32_t *ap) { *dp=0x2BA01477U;*ap=0x24770011U;return SWD_OK; }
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
SwdStatus Swd_Write32(uint32_t address,uint32_t value)
{
    uint32_t next,reg;
    ++tick;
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
            run_thumb_probe();
            if (inject("exception")) { regs[16]|=3U;halted=0U; }
            else { halted=inject("no_halt") ? 0U : 1U; }
            if (halted!=0U) { ctrl|=2U; }
            return SWD_OK;
        }
        ++resume_calls;
        if (inject("resume_fail")) { return SWD_FAULT; }
        ctrl=next;halted=0U;
        return inject("resume_ack_fail") ? SWD_FAULT : SWD_OK;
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
    assert(address==ATE_SWD_TEST_BASE+ATE_EXEC_DATA_OFFSET && count==2U && halted!=0U);
    memcpy(values,&ram[16U+ATE_EXEC_DATA_OFFSET/4U],8U);return SWD_OK;
}
SwdStatus Swd_WriteWords(uint32_t address,const uint32_t *values,uint32_t count)
{
    uint8_t restore;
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
    assert(length>=0 && (size_t)length<sizeof(line));return inject("log_fail") ? HAL_ERROR : HAL_OK;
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
        assert(SwdCore_RunToHaltFor(0U)==SWD_ARGUMENT && SwdCore_RunToHaltFor(10001U)==SWD_ARGUMENT);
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
int main(int argc,char **argv)
{
    uint32_t n,writes;
    SwdTestResult result;SwdTestReport report;
    assert(argc==2);testcase=argv[1];
    for (n=0U;n<64U;++n) { ram[n]=0xB6000000U^n; }
    ram[0]=ATE_SWD_MAGIC;ram[1]=~ATE_SWD_MAGIC;ram[2]=ATE_SWD_CONTRACT_VERSION;
    ram[3]=ATE_SWD_TEST_BASE;ram[4]=ATE_SWD_TEST_BYTES;
    memcpy(original,&ram[16],128U);
    for (n=0U;n<17U;++n) { regs[n]=0xA1000000U+n; }
    regs[13]=0x20001000U;regs[14]=0x08000335U;regs[15]=0x08001234U;regs[16]=0x21008000U;
    if (is_case("handler")) { regs[16]|=15U; }
    memcpy(original_regs,regs,sizeof(regs));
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
