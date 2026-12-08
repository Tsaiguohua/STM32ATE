#include "app_deploy.h"
#include "app_swd_test.h"
#include "swd_core.h"
#include "ate_config.h"
#include "ate_swd_contract.h"
#include "ate_target_identity.h"
#include "ate_target_image.h"
#include "deploy_fixture.h"
#include "deploy_image_blob.h"
#include "deploy_algo_blob.h"
#include "bsp_uart.h"
#include <assert.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#if defined(ATE_TF_DEPLOY_INTEGRATION)
#include "app_tf_verify.h"
#include <stdlib.h>
void MockTfOpen(const char *path);
void MockTfFinish(void);
void MockTfAssertClosed(void);
#endif

/* Actual deployment application + swd_core run here. Flash algorithm effects and
 * Cortex-M reset semantics are modeled, not emulated ARM or electrical proof. */
static const char *testcase;
static uint8_t flash[0xC000],initial[0xC000];
static uint32_t work[192],original_work[192],mailbox[64],regs[17],dcrdr;
static uint32_t cr,acr,demcr,aircr,original_cr,original_acr,ctrl,tick,counter;
static uint32_t erases,programs,execs,resets,resumes,key_stage,connects,uploads;
static uint8_t halted,reset_sticky,off,once,booting,swapped;
static FILE *capture;
static int is(const char *s) { return strcmp(testcase,s)==0; }
static int inject(const char *s) { return !off && is(s); }
void Swd_Init(void) {}
void Swd_Close(void) {}
void Swd_CloseRetainDebug(void) {}
void Swd_GetStats(SwdStats *s) { memset(s,0,sizeof(*s)); }
const char *Swd_StatusName(SwdStatus s) { return s==SWD_OK ? "OK" : "MODEL_ERROR"; }
void App_SwdTestGetReport(SwdTestReport *s) { memset(s,0,sizeof(*s));s->pending_restore=is("old_pending"); }
SwdStatus Swd_Connect(uint32_t *dp,uint32_t *ap)
{
#if defined(ATE_TF_DEPLOY_INTEGRATION)
    MockTfAssertClosed();
#endif
    ++connects;*dp=0x2BA01477U;*ap=0x24770011U;return inject("connect_fail") ? SWD_PROTOCOL : SWD_OK;
}
static void publish(void)
{
    mailbox[0]=ATE_SWD_MAGIC;mailbox[1]=~ATE_SWD_MAGIC;mailbox[2]=ATE_SWD_CONTRACT_VERSION;
    mailbox[3]=ATE_SWD_TEST_BASE;mailbox[4]=ATE_SWD_TEST_BYTES;mailbox[5]=counter;
}
uint32_t HAL_GetTick(void) { return tick; }
void HAL_Delay(uint32_t n)
{
    tick+=n;
    if (!halted)
    {
        if (booting && !inject("boot_no_mailbox")) { publish(); }
        if (!inject("boot_no_progress")) { counter+=n+1U;mailbox[5]=counter; }
    }
}
uint32_t BSP_SwdPortNowMs(void) { return tick; }
void BSP_SwdPortSleepMs(uint32_t n) { HAL_Delay(n); }
SwdStatus Swd_Read32(uint32_t address,uint32_t *value)
{
    ++tick;
    if (address==SWD_DHCSR_ADDRESS)
    { *value=ctrl|0x10000U|(halted ? SWD_DHCSR_HALT_STATUS : 0U)|((reset_sticky || (resets!=0U && inject("reset_sticky_forever"))) ? ATE_DEPLOY_RESET_STATUS : 0U);reset_sticky=0U; }
    else if (address==SWD_CORE_DCRDR) { *value=dcrdr; }
    else if (address==ATE_SWD_DBGMCU_ADDRESS) { *value=0x101F6413U; }
    else if (address==ATE_SWD_FLASH_WORD_ADDRESS) { *value=(inject("wrong_capacity") ? 512U : 1024U)<<16U; }
    else if (address==ATE_FLASH_SR) { *value=inject("initial_busy") ? ATE_FLASH_BUSY : (inject("initial_error") ? 0x20U : 0U); }
    else if (address==ATE_FLASH_CR) { *value=cr; }
    else if (address==ATE_FLASH_ACR) { *value=acr; }
    else if (address==ATE_FLASH_OPTCR) { *value=inject("protected") ? 0x0FFEAAEDU : (inject("rdp") ? 0x0FFFBBEDU : 0x0FFFAAEDU); }
    else if (address==ATE_DEPLOY_DEMCR) { *value=demcr; }
    else if (address==ATE_DEPLOY_AIRCR) { *value=aircr; }
    else if (address==ATE_SWD_RESERVED_BASE) { *value=mailbox[0]; }
    else { assert(!"unexpected 32-bit read"); }
    return SWD_OK;
}
static void algorithm(void)
{
    uint32_t *p=&work[ATE_FLASH_PARAMS_OFFSET/4U];
    uint8_t *data=(uint8_t *)work+ATE_FLASH_DATA_OFFSET;
    uint32_t op=p[0],address=p[1],bytes=p[2],n,result=0U,completed=0U;
    assert(regs[0]==ATE_FLASH_WORK_BASE+ATE_FLASH_PARAMS_OFFSET);
    assert(memcmp(work,s_deploy_algo_words,ATE_DEPLOY_ALGO_BYTES)==0);
    assert((cr&ATE_FLASH_LOCK)==0U && (acr&ATE_FLASH_CACHE_ENABLES)==0U);
    if (op==0U)
    {
        assert(bytes==0U && (address==ATE_DEPLOY_BASE || address==ATE_DEPLOY_BASE+0x4000U));
        ++erases;
        memset(flash+address-ATE_DEPLOY_BASE,0xFF,0x4000U);
        if ((inject("erase_fail0") && erases==1U) || (inject("erase_fail1") && erases==2U)) { result=3U; }
        if (inject("neighbour_corrupt") && erases==1U) { flash[0x8000]^=1U; }
    }
    else
    {
        assert(op==1U && bytes>0U && bytes<=256U && address>=ATE_DEPLOY_BASE && address+bytes<=ATE_DEPLOY_END);
        ++programs;
        for (n=0U;n<bytes;++n)
        {
            flash[address-ATE_DEPLOY_BASE+n]&=data[n];++completed;
            if ((((inject("program_fail") || inject("recover_wrong_target")) && programs==1U) || inject("attempt_limit")) && n==7U) { result=3U;break; }
        }
        if (inject("bad_completed")) { completed=bytes-1U; }
        if (programs==85U)
        {
            if (inject("verify_fail")) { flash[1000]^=1U; }
            if (inject("tail_verify_fail")) { flash[0x7000]=0U; }
        }
    }
    if (op==1U && programs==1U && inject("program_budget")) { tick+=ATE_DEPLOY_PROGRAM_MS; }
    p[4]=result;p[5]=result==3U ? 0x80U : 0U;p[6]=completed;p[7]=ATE_FLASH_RETURN_MAGIC;
    if (inject("bad_magic")) { p[7]^=1U; }
    cr=0U;
    for (n=1U;n<8U;++n) { regs[n]=0xCC000000U+n; }
    regs[15]=ATE_FLASH_WORK_BASE+ATE_DEPLOY_ALGO_BKPT_OFFSET;regs[16]=SWD_CORE_THUMB;
    if (inject("wrong_stop")) { regs[15]+=4U; }
    if (inject("handler_during_algo")) { regs[16]|=3U; }
}
SwdStatus Swd_Write32(uint32_t address,uint32_t value)
{
    uint32_t next,reg,n;++tick;
    if (address==ATE_FLASH_OPTCR) { assert(!"never write option bytes"); }
    if (address==ATE_FLASH_ACR)
    {
        assert(halted && (value&0xFU)==(original_acr&0xFU));
        if ((value&ATE_FLASH_CACHE_RESETS)!=0U) { assert((value&ATE_FLASH_CACHE_ENABLES)==0U); }
        acr=value;
        if (inject("cache_fail") && !once) { once=1U;return SWD_FAULT; }
        if ((inject("controller_restore_fail") && programs>=85U && value==original_acr) ||
            (inject("precommit_restore_fail") && value==original_acr)) { return SWD_FAULT; }
        return SWD_OK;
    }
    if (address==ATE_FLASH_KEYR)
    {
        assert(halted);
        if (key_stage==0U) { assert(value==0x45670123U);key_stage=1U; }
        else { assert(value==0xCDEF89ABU);key_stage=0U;if (!inject("unlock_fail")) { cr&=~ATE_FLASH_LOCK; } }
        return SWD_OK;
    }
    if (address==ATE_FLASH_CR) { assert(halted && (value&0x10007U)==0U);cr=value;return SWD_OK; }
    if (address==ATE_FLASH_SR) { assert((value&~ATE_FLASH_CLEAR_FLAGS)==0U);return SWD_OK; }
    if (address==ATE_DEPLOY_DEMCR) { assert(halted);demcr=value;return SWD_OK; }
    if (address==ATE_DEPLOY_AIRCR)
    {
        assert(halted && (demcr&1U)!=0U && (value&0xFFFF0004U)==0x05FA0004U && (value&0x700U)==0x300U);
        ++resets;
        if (inject("reset_no_event")) { return SWD_OK; }
        reset_sticky=1U;ctrl=3U;halted=1U;booting=0U;counter=0U;
        for (n=0U;n<17U;++n) { regs[n]=0U; }
        regs[13]=ATE_TARGET_IMAGE_SP;regs[15]=ATE_TARGET_IMAGE_RESET&~1U;regs[16]=SWD_CORE_THUMB;
        if (inject("reset_wrong_pc")) { regs[15]+=4U; }
        return inject("reset_write_fail") ? SWD_FAULT : SWD_OK;
    }
    if (address==ATE_SWD_RESERVED_BASE) { assert(halted && value==0U);mailbox[0]=value;return SWD_OK; }
    if (address==SWD_DHCSR_ADDRESS)
    {
        assert((value>>16U)==0xA05FU);next=value&15U;
        if ((ctrl&1U)!=0U && (next&1U)!=0U && ((next^ctrl)&8U)!=0U) { assert(halted && (next&2U)!=0U); }
        if ((next&2U)!=0U) { ctrl=next;halted=1U;return SWD_OK; }
        if ((next&9U)==9U)
        {
            assert(halted && regs[15]==ATE_FLASH_WORK_BASE);++execs;ctrl=next;
            if (inject("unexpected_reset")) { reset_sticky=1U;halted=0U;return SWD_OK; }
            algorithm();halted=1U;ctrl|=2U;return SWD_OK;
        }
        ++resumes;ctrl=next;halted=0U;
        if (resets!=0U) { assert(mailbox[0]==0U);booting=1U; }
        return inject("resume_ack_fail") && resets!=0U ? SWD_FAULT : SWD_OK;
    }
    assert(halted);
    if (address==SWD_CORE_DCRDR) { dcrdr=value;return SWD_OK; }
    assert(address==SWD_CORE_DCRSR);reg=value&31U;assert(reg<=16U);
    if ((value&0x10000U)!=0U) { regs[reg]=reg==15U ? dcrdr&~1U : dcrdr; }
    else { dcrdr=regs[reg]; }
    return SWD_OK;
}
SwdStatus Swd_ReadWords(uint32_t address,uint32_t *values,uint32_t count)
{
    uint32_t uid[3]={ATE_FIXTURE_UID0,ATE_FIXTURE_UID1,ATE_FIXTURE_UID2};tick+=count;
    if (address==ATE_SWD_UID_ADDRESS)
    { assert(count==3U);if (inject("wrong_uid") || swapped) {uid[0]^=1U;}memcpy(values,uid,12U);return SWD_OK; }
    if (address==ATE_SWD_RESERVED_BASE) { assert(count==6U);memcpy(values,mailbox,24U);return SWD_OK; }
    if (address>=ATE_DEPLOY_BASE && address<ATE_DEPLOY_BASE+sizeof(flash))
    {
        assert(halted && (acr&ATE_FLASH_CACHE_ENABLES)==0U && count<=64U && address+count*4U<=ATE_DEPLOY_BASE+sizeof(flash));
        memcpy(values,flash+address-ATE_DEPLOY_BASE,count*4U);
        if (inject("source_read_fail") && erases==0U && address==ATE_DEPLOY_BASE) { return SWD_FAULT; }
        if (inject("source_budget") && erases==0U && address==ATE_DEPLOY_BASE) { tick+=ATE_DEPLOY_SCAN_MS; }
        if (inject("neighbour_read_fail") && erases!=0U && address==ATE_FLASH_TEST_BASE) { return SWD_FAULT; }
        return SWD_OK;
    }
    if (address==ATE_FLASH_WORK_BASE)
    {
        assert(halted && count==192U);memcpy(values,work,sizeof(work));
        if (inject("ram_backup_fail") && uploads==0U) { return SWD_FAULT; }
        if (inject("upload_mismatch") && uploads==1U) { values[0]^=1U; }
        return SWD_OK;
    }
    assert(address==ATE_FLASH_WORK_BASE+ATE_FLASH_PARAMS_OFFSET+16U && count==4U);
    memcpy(values,&work[(ATE_FLASH_PARAMS_OFFSET+16U)/4U],16U);return SWD_OK;
}
SwdStatus Swd_WriteWords(uint32_t address,const uint32_t *values,uint32_t count)
{
    assert(address==ATE_FLASH_WORK_BASE && count==192U && halted);
    if (memcmp(values,original_work,sizeof(work))==0)
    {
        memcpy(work,values,20U);
        if (inject("ram_restore_fail") || inject("recovery_image_changed")) { return SWD_FAULT; }
    }
    else
    {
        ++uploads;
        if (inject("upload_fail") && !once) { once=1U;memcpy(work,values,20U);return SWD_FAULT; }
    }
    memcpy(work,values,sizeof(work));return SWD_OK;
}
HAL_StatusTypeDef BSP_UartPrintf(const char *format,...)
{
    char line[ATE_LOG_BUFFER_SIZE];int n;va_list args;va_start(args,format);n=vsnprintf(line,sizeof(line),format,args);va_end(args);
    assert(n>1 && (size_t)n<sizeof(line));assert(line[n-2]=='\r' && line[n-1]=='\n');
    if (capture) { assert(fwrite(line,1U,(size_t)n,capture)==(size_t)n); }
#if defined(ATE_TF_DEPLOY_INTEGRATION)
    if (is("tick_wrap") && strstr(line,"TF DEPLOY SOURCE_READY")) {tick=0xFFFFFFF0U;}
#endif
    if (inject("log_precommit") || (inject("log_program") && strstr(line,"DEPLOY PROGRAM bytes=")!=NULL)) { return HAL_ERROR; }
    return HAL_OK;
}
int main(int argc,char **argv)
{
    uint32_t n,old_erases,old_programs;DeployResult result;DeployReport report;
    assert(argc==2 || argc==3);testcase=argv[1];if (argc==3) {capture=fopen(argv[2],"wb");assert(capture);}
    memset(flash,0xFF,sizeof(flash));memcpy(flash,s_deploy_image,ATE_DEPLOY_IMAGE_BYTES);
    for (n=0x8000U;n<sizeof(flash);++n) { flash[n]=(uint8_t)(n*13U+17U); }
    for (n=0U;n<192U;++n) { work[n]=0xA5000000U^n; }
    memcpy(original_work,work,sizeof(work));
    for (n=0U;n<17U;++n) { regs[n]=0xA1000000U+n; }
    regs[13]=0x20001598U;regs[15]=0x08001586U;regs[16]=SWD_CORE_THUMB;
    if (is("handler")) { regs[16]|=15U; }
    if (is("source_mismatch") || is("precommit_restore_fail")) { flash[1000]^=1U; }
    if (is("tail_unknown")) { flash[0x7FFFU]=0U; }
    if (is("initial_debug")) { ctrl=1U; }
    if (is("tick_wrap")) { tick=0xFFFFFFF0U; }
    memcpy(initial,flash,sizeof(flash));cr=original_cr=ATE_FLASH_LOCK;acr=original_acr=0x705U;aircr=0xFA050300U;
    publish();
    if (is("input_null") || is("input_length") || is("input_bad") || is("snapshot_changed") || is("switch_builtin"))
    {
        static uint8_t ram_image[ATE_DEPLOY_IMAGE_BYTES];uint32_t old_connects;
        memcpy(ram_image,s_deploy_image,sizeof(ram_image));
        if (is("snapshot_changed"))
        {
            testcase="ram_restore_fail";assert(App_DeployRunTf(ram_image,sizeof(ram_image))==DEPLOY_RECOVERY_REQUIRED);
            ram_image[100]^=1U;old_connects=connects;old_erases=erases;old_programs=programs;
            assert(App_DeployRecover()==DEPLOY_RECOVERY_REQUIRED && connects==old_connects && erases==old_erases && programs==old_programs);
            ram_image[100]^=1U;off=1U;result=App_DeployRecover();App_DeployGetReport(&report);assert(report.source_tf);
            testcase="snapshot_changed";goto checked;
        }
        if (is("switch_builtin"))
        {assert(App_DeployRunTf(ram_image,sizeof(ram_image))==DEPLOY_PASS);App_DeployGetReport(&report);assert(report.source_tf);}
        else
        {
            if (is("input_bad")) {ram_image[100]^=1U;}
            result=App_DeployRunTf(is("input_null") ? NULL : ram_image,is("input_length") ? sizeof(ram_image)-1U : sizeof(ram_image));
            App_DeployGetReport(&report);assert(result==DEPLOY_REFUSED && !connects && !erases && !programs && !strcmp(report.stage,"IMAGE_INPUT"));
        }
        result=App_DeployRun();App_DeployGetReport(&report);assert(!report.source_tf);testcase="source_api_retry";goto checked;
    }
#if defined(ATE_TF_DEPLOY_INTEGRATION)
    assert(getenv("ATE_TF_FIXTURE"));MockTfOpen(getenv("ATE_TF_FIXTURE"));(void)App_TfDeployRun();App_DeployGetReport(&report);result=report.result;
    if (getenv("ATE_TF_EXPECT_REJECT"))
    {
        assert(!connects && !erases && !programs && !resets && !App_DeployPending());
        assert(!strcmp(App_TfDeployResult(),"TEST_FAIL") && memcmp(flash,initial,sizeof(flash))==0);goto finish;
    }
    if (is("old_pending")) {result=DEPLOY_REFUSED;}
    if (is("log_precommit")) {assert(!connects && !erases && !programs && !strcmp(App_TfDeployResult(),"LOG_FAIL"));goto finish;}
    if (!is("old_pending")) {assert(report.source_tf && report.image_crc==ATE_TARGET_IMAGE_CRC32);}
#else
    result=App_DeployRun();App_DeployGetReport(&report);
#endif
checked:
    if (is("old_pending")) { assert(result==DEPLOY_REFUSED && connects==0U && erases==0U);goto finish; }
    assert(report.result==result);
    if (is("connect_fail") || is("wrong_uid") || is("wrong_capacity") || is("initial_debug") || is("handler") ||
        is("protected") || is("rdp") || is("initial_busy") || is("initial_error") || is("source_mismatch") ||
        is("tail_unknown") || is("source_budget") || is("source_read_fail") || is("ram_backup_fail") || is("cache_fail") || is("log_precommit"))
    {
        assert(!App_DeployPending() && erases==0U && programs==0U && resets==0U);
        assert(memcmp(flash,initial,sizeof(flash))==0 && memcmp(work,original_work,sizeof(work))==0);
        assert(cr==original_cr && acr==original_acr && ctrl==(is("initial_debug") ? 1U : 0U));goto finish;
    }
    if (is("unexpected_reset") || is("neighbour_corrupt") || is("handler_during_algo"))
    {
        assert(result==DEPLOY_RECOVERY_REQUIRED && App_DeployPending());old_erases=erases;old_programs=programs;
        assert(App_DeployRun()==DEPLOY_REFUSED);assert(App_DeployRecover()==DEPLOY_RECOVERY_REQUIRED);
        assert(erases==old_erases && programs==old_programs);goto finish;
    }
    if (is("precommit_restore_fail"))
    {
        assert(result==DEPLOY_RECOVERY_REQUIRED && erases==0U);off=1U;
        assert(App_DeployRecover()==DEPLOY_RECOVERED && !App_DeployPending() && erases==0U);goto finish;
    }
    if (is("attempt_limit"))
    {
        assert(result==DEPLOY_RECOVERY_REQUIRED);
        assert(App_DeployRecover()==DEPLOY_RECOVERY_REQUIRED && App_DeployRecover()==DEPLOY_RECOVERY_REQUIRED);
        old_erases=erases;old_programs=programs;
        assert(App_DeployRecover()==DEPLOY_RECOVERY_REQUIRED && erases==old_erases && programs==old_programs);
        App_DeployGetReport(&report);assert(report.attempts==3U);goto finish;
    }
    if (is("recovery_image_changed"))
    {
        assert(result==DEPLOY_RECOVERY_REQUIRED && report.image_verified!=0U);
        old_erases=erases;old_programs=programs;flash[100]^=1U;off=1U;
        assert(App_DeployRecover()==DEPLOY_RECOVERY_REQUIRED);App_DeployGetReport(&report);
        assert(report.image_verified==0U && erases==old_erases && programs==old_programs);goto finish;
    }
    if (result==DEPLOY_RECOVERY_REQUIRED)
    {
        assert(App_DeployPending());old_erases=erases;old_programs=programs;
        assert(App_DeployRun()==DEPLOY_REFUSED);
#if defined(ATE_TF_DEPLOY_INTEGRATION)
        assert(!App_TfDeployRun() && !strcmp(App_TfDeployResult(),"REFUSED"));
#endif
        if (is("recover_wrong_target"))
        {
            swapped=1U;assert(App_DeployRecover()==DEPLOY_RECOVERY_REQUIRED && erases==old_erases && programs==old_programs);swapped=0U;
        }
        off=1U;assert(App_DeployRecover()==DEPLOY_PASS);App_DeployGetReport(&report);
#if defined(ATE_TF_DEPLOY_INTEGRATION)
        assert(report.source_tf);
#endif
        if (is("ram_restore_fail") || is("controller_restore_fail") || is("reset_write_fail") || is("reset_no_event") ||
            is("reset_wrong_pc") || is("reset_sticky_forever") || is("boot_no_mailbox") || is("boot_no_progress") || is("resume_ack_fail"))
        { assert(erases==old_erases && programs==old_programs); }
    }
    assert(report.result==DEPLOY_PASS && !App_DeployPending());
    assert(report.image_verified && report.neighbour_verified && report.controller_restored && report.ram_restored && report.reset_seen && report.boot_ready);
    assert(report.ram_crc_before==report.ram_crc_after && report.final_crc==ATE_DEPLOY_SPAN_CRC32);
    assert(memcmp(flash,s_deploy_image,ATE_DEPLOY_IMAGE_BYTES)==0);
    for (n=ATE_DEPLOY_IMAGE_BYTES;n<ATE_DEPLOY_SPAN;++n) { assert(flash[n]==0xFFU); }
    assert(memcmp(flash+0x8000U,initial+0x8000U,0x4000U)==0 && memcmp(work,original_work,sizeof(work))==0);
    assert(!halted && ctrl==0U && demcr==0U && mailbox[0]==ATE_SWD_MAGIC && report.counter_after!=report.counter_before);
    if (is("normal") || is("tick_wrap")) { assert(erases==2U && programs==85U && resets==1U); }
finish:
#if defined(ATE_TF_DEPLOY_INTEGRATION)
    MockTfFinish();
#endif
    if (capture) { fclose(capture); }
    printf("deploy %s PASS\n",argv[1]);return 0;
}
