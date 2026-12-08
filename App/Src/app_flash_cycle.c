#include "app_flash_cycle.h"
#include "flash_fixture.h"
#include "ate_config.h"
#include "bsp_uart.h"
#include "crc32_stream.h"
#include "swd_core.h"
#include "ate_target_image.h"
#include "flash_init_reference.h"
#include <string.h>
#if ATE_TARGET_IMAGE_BASE + ATE_TARGET_IMAGE_BYTES > ATE_FLASH_TEST_BASE
#error "Fixture application overlaps the Flash test sector."
#endif

static FlashCycleReport s_report;
static uint32_t s_started,s_runs;
static const uint8_t *s_file;
static uint32_t s_file_bytes,s_file_crc;
static uint32_t s_words[64];
static uint8_t s_expected[256],s_program[256];
#define LOG(...) do { if (BSP_UartPrintf(__VA_ARGS__)!=HAL_OK) { s_report.log_failed=1U; } } while (0)

static uint8_t pattern_byte(uint32_t index,uint8_t tail)
{
    uint8_t value=(uint8_t)((index*73U+0x5AU)^(index>>1U));
    return tail!=0U ? (uint8_t)(value^0xA5U) : value;
}

static SwdStatus wait_idle(void)
{
    uint32_t started=HAL_GetTick(),n;
    SwdStatus status;
    for (n=0U;n<4096U;++n)
    {
        status=Swd_Read32(ATE_FLASH_SR,&s_report.last_sr);
        if (status!=SWD_OK) { return status; }
        if ((s_report.last_sr&ATE_FLASH_BUSY)==0U) { return SWD_OK; }
        if ((uint32_t)(HAL_GetTick()-started)>=ATE_FLASH_EXEC_MS) { break; }
        HAL_Delay(1U);
    }
    return SWD_STATE_TIMEOUT;
}

static SwdStatus scan(uint8_t patterned)
{
    uint32_t offset,n,actual=0U,expected=0U;
    uint8_t *bytes=(uint8_t *)s_words;
    SwdStatus status;
    s_report.verified_bytes=0U;
    if (patterned!=0U) { s_report.file_crc_actual=0U; }
    for (offset=0U;offset<ATE_FLASH_TEST_BYTES;offset+=sizeof(s_words))
    {
        if ((uint32_t)(HAL_GetTick()-s_started)>=ATE_FLASH_BUDGET_MS) { return SWD_STATE_TIMEOUT; }
        status=Swd_ReadWords(ATE_FLASH_TEST_BASE+offset,s_words,64U);
        if (status!=SWD_OK) { return status; }
        for (n=0U;n<sizeof(s_expected);++n)
        {
            uint32_t at=offset+n;
            s_expected[n]=0xFFU;
            if (patterned!=0U)
            {
                if (s_file!=NULL) { s_expected[n]=at<s_file_bytes ? s_file[at] : 0xFFU; }
                else if (at<ATE_FLASH_DATA_BYTES) { s_expected[n]=pattern_byte(at,0U); }
                else if (at>=ATE_FLASH_TEST_BYTES-ATE_FLASH_DATA_BYTES)
                {
                    s_expected[n]=pattern_byte(at-(ATE_FLASH_TEST_BYTES-ATE_FLASH_DATA_BYTES),1U);
                }
            }
            if (bytes[n]!=s_expected[n])
            {
                s_report.first_nonblank=ATE_FLASH_TEST_BASE+at;
                LOG("[HOST_A] FLASH MISMATCH address=0x%08lX, actual=0x%02X, expected=0x%02X\r\n",
                    (unsigned long)s_report.first_nonblank,(unsigned int)bytes[n],(unsigned int)s_expected[n]);
                return patterned!=0U ? SWD_VERIFY_MISMATCH : SWD_FLASH_NOT_BLANK;
            }
        }
        if (patterned!=0U && s_file!=NULL && offset<s_file_bytes)
        {
            uint32_t file_count=s_file_bytes-offset;
            if (file_count>sizeof(s_words)) { file_count=sizeof(s_words); }
            s_report.file_crc_actual=Crc32_IeeeExtend(s_report.file_crc_actual,bytes,file_count);
        }
        actual=Crc32_IeeeExtend(actual,bytes,sizeof(s_words));
        expected=Crc32_IeeeExtend(expected,s_expected,sizeof(s_expected));
        s_report.verified_bytes+=sizeof(s_words);
        if ((s_report.verified_bytes%4096U)==0U)
        {
            LOG("[HOST_A] FLASH SCAN mode=%s, bytes=%lu/%lu\r\n",patterned!=0U ? "PATTERN" : "BLANK",
                (unsigned long)s_report.verified_bytes,(unsigned long)ATE_FLASH_TEST_BYTES);
        }
    }
    if (actual!=expected || (patterned!=0U && s_file!=NULL && s_report.file_crc_actual!=s_file_crc))
    { return SWD_VERIFY_MISMATCH; }
    if (patterned!=0U) { s_report.actual_crc=actual;s_report.expected_crc=expected; }
    else { s_report.blank_crc=actual; }
    return SWD_OK;
}

/* Initialization may only destroy the exact archived 019 bytes, or an all-FF sector.
 * Both candidates are checked over the entire sector; CRC is supplementary, not the authorization test.
 */
static SwdStatus inspect_initialization_source(void)
{
    uint32_t offset,n,crc=0U;
    uint8_t same=1U,blank=1U;
    const uint8_t *bytes=(const uint8_t *)s_words;
    SwdStatus status;
    s_report.stage="FLASH_INIT_SOURCE";
    for (offset=0U;offset<ATE_FLASH_TEST_BYTES;offset+=sizeof(s_words))
    {
        if ((uint32_t)(HAL_GetTick()-s_started)>=ATE_FLASH_BUDGET_MS) { return SWD_STATE_TIMEOUT; }
        status=Swd_ReadWords(ATE_FLASH_TEST_BASE+offset,s_words,64U);
        if (status!=SWD_OK) { return status; }
        if ((uint32_t)(HAL_GetTick()-s_started)>=ATE_FLASH_BUDGET_MS) { return SWD_STATE_TIMEOUT; }
        if (memcmp(bytes,s_flash_init_reference+offset,sizeof(s_words))!=0) { same=0U; }
        for (n=0U;n<sizeof(s_words);++n) { if (bytes[n]!=0xFFU) { blank=0U; } }
        crc=Crc32_IeeeExtend(crc,bytes,sizeof(s_words));
    }
    s_report.initial_crc=crc;s_report.reference_match=same;s_report.initial_blank=blank;
    LOG("[HOST_A] FLASH INIT SOURCE match=%s, bytes=%lu, CRC=0x%08lX\r\n",
        same!=0U ? "BACKUP_019" : (blank!=0U ? "BLANK" : "UNKNOWN"),
        (unsigned long)ATE_FLASH_TEST_BYTES,(unsigned long)crc);
    if (s_report.log_failed!=0U) { return SWD_FLASH_GUARD; }
    if (same!=0U && crc!=ATE_FLASH_INIT_REFERENCE_CRC32) { return SWD_FLASH_GUARD; }
    return same!=0U || blank!=0U ? SWD_OK : SWD_FLASH_GUARD;
}

static SwdStatus caches_disabled(void)
{
    uint32_t disabled=s_report.initial_acr&~(ATE_FLASH_CACHE_ENABLES|ATE_FLASH_CACHE_RESETS);
    uint32_t observed=0U;
    SwdStatus status=Swd_Write32(ATE_FLASH_ACR,disabled);
    if (status==SWD_OK) { status=Swd_Write32(ATE_FLASH_ACR,disabled|ATE_FLASH_CACHE_RESETS); }
    if (status==SWD_OK) { status=Swd_Write32(ATE_FLASH_ACR,disabled); }
    if (status==SWD_OK) { status=Swd_Read32(ATE_FLASH_ACR,&observed); }
    if (status==SWD_OK && observed!=disabled) { status=SWD_VERIFY_MISMATCH; }
    return status;
}

static SwdStatus verify_fixture_image(void)
{
    uint32_t offset=0U,bytes,count,crc=0U;
    SwdStatus status;
    s_report.stage="FLASH_IMAGE_CHECK";
    while (offset<ATE_TARGET_IMAGE_BYTES)
    {
        if ((uint32_t)(HAL_GetTick()-s_started)>=ATE_FLASH_BUDGET_MS) { return SWD_STATE_TIMEOUT; }
        bytes=ATE_TARGET_IMAGE_BYTES-offset;
        if (bytes>sizeof(s_words)) { bytes=sizeof(s_words); }
        count=(bytes+3U)/4U;
        status=Swd_ReadWords(ATE_TARGET_IMAGE_BASE+offset,s_words,count);
        if (status!=SWD_OK) { return status; }
        crc=Crc32_IeeeExtend(crc,(const uint8_t *)s_words,bytes);offset+=bytes;
        if ((offset%4096U)==0U || offset==ATE_TARGET_IMAGE_BYTES)
        {
            LOG("[HOST_A] FLASH IMAGE bytes=%lu/%lu\r\n",(unsigned long)offset,(unsigned long)ATE_TARGET_IMAGE_BYTES);
        }
    }
    LOG("[HOST_A] FLASH IMAGE CRC actual=0x%08lX, expected=0x%08lX\r\n",
        (unsigned long)crc,(unsigned long)ATE_TARGET_IMAGE_CRC32);
    return crc==ATE_TARGET_IMAGE_CRC32 ? SWD_OK : SWD_FLASH_GUARD;
}

static SwdStatus unlock(void)
{
    uint32_t cr=0U;
    SwdStatus status=wait_idle();
    if (status==SWD_OK) { status=Swd_Read32(ATE_FLASH_CR,&cr); }
    if (status==SWD_OK && (cr&ATE_FLASH_LOCK)!=0U)
    {
        status=Swd_Write32(ATE_FLASH_KEYR,0x45670123U);
        if (status==SWD_OK) { status=Swd_Write32(ATE_FLASH_KEYR,0xCDEF89ABU); }
        if (status==SWD_OK) { status=Swd_Read32(ATE_FLASH_CR,&cr); }
    }
    if (status==SWD_OK && (cr&ATE_FLASH_LOCK)!=0U) { return SWD_FLASH_GUARD; }
    if (status==SWD_OK) { status=Swd_Write32(ATE_FLASH_CR,0U); }
    if (status==SWD_OK) { status=Swd_Write32(ATE_FLASH_SR,ATE_FLASH_CLEAR_FLAGS); }
    if (status==SWD_OK) { status=Swd_Read32(ATE_FLASH_CR,&cr); }
    if (status==SWD_OK && cr!=0U) { status=SWD_FLASH_GUARD; }
    return status;
}

static SwdStatus run_cycle(FlashInvoke invoke,uint8_t initialize,const uint8_t *file,uint32_t file_bytes,uint32_t file_crc)
{
    uint32_t opt=0U,n,count;
    SwdStatus status;
    App_FlashCycleReset();s_started=HAL_GetTick();
    s_report.initialization_requested=initialize;
    s_file=file;s_file_bytes=file_bytes;s_file_crc=file_crc;
    if (file!=NULL || file_bytes!=0U)
    {
        s_report.stage="FILE_CHECK";
        if (file==NULL || file_bytes==0U || file_bytes>ATE_FLASH_TEST_BYTES || initialize!=0U) { return SWD_ARGUMENT; }
        if (Crc32_IeeeExtend(0U,file,file_bytes)!=file_crc) { return SWD_VERIFY_MISMATCH; }
        s_report.file_bytes=file_bytes;s_report.file_crc_expected=file_crc;
    }
    if (invoke==NULL || s_runs>=ATE_FLASH_MAX_RUNS) { return SWD_FLASH_GUARD; }
    status=Swd_Read32(ATE_FLASH_SR,&s_report.initial_sr);
    if (status==SWD_OK) { status=Swd_Read32(ATE_FLASH_CR,&s_report.initial_cr); }
    if (status==SWD_OK) { status=Swd_Read32(ATE_FLASH_ACR,&s_report.initial_acr); }
    if (status==SWD_OK) { status=Swd_Read32(ATE_FLASH_OPTCR,&opt); }
    if (status!=SWD_OK) { return status; }
    LOG("[HOST_A] FLASH PREFLIGHT SR=0x%08lX, CR=0x%08lX, ACR=0x%08lX, OPTCR=0x%08lX\r\n",
        (unsigned long)s_report.initial_sr,(unsigned long)s_report.initial_cr,
        (unsigned long)s_report.initial_acr,(unsigned long)opt);
    if ((s_report.initial_sr&(ATE_FLASH_BUSY|ATE_FLASH_ERRORS))!=0U ||
        (s_report.initial_cr&ATE_FLASH_LOCK)==0U || (s_report.initial_cr&0x10007U)!=0U ||
        (s_report.initial_acr&ATE_FLASH_CACHE_RESETS)!=0U ||
        ((opt>>8U)&0xFFU)!=0xAAU || (opt&(1U<<18U))==0U)
    {
        return SWD_FLASH_GUARD;
    }
    s_report.stage="FLASH_PREPARE";
    s_report.pending_controller=1U; /* 第一笔配置写之前置位，覆盖部分写成功。 */
    status=caches_disabled();
    if (status==SWD_OK) { status=verify_fixture_image(); }
    if (status!=SWD_OK) { return status; }
    if (initialize!=0U) { status=inspect_initialization_source(); }
    else
    {
        s_report.stage="FLASH_INITIAL_BLANK";
        status=scan(0U);
        if (status==SWD_OK) { s_report.initial_blank=1U; }
    }
    if (status!=SWD_OK) { return status; }
    ++s_runs;
    s_report.stage="FLASH_UNLOCK";
    status=unlock();
    if (status!=SWD_OK) { return status; }
    s_report.stage="FLASH_ERASE";
    s_report.pending_flash=1U;s_report.mutated=1U;++s_report.erase_calls;
    status=invoke(0U,ATE_FLASH_TEST_BASE,NULL,0U);
    if (status!=SWD_OK) { return status; }
    if (initialize!=0U)
    {
        s_report.stage="FLASH_INIT_BLANK_VERIFY";
        status=scan(0U);
        /* After an erase, nonblank means verification failure, not an initial-source refusal. */
        if (status!=SWD_OK) { return status==SWD_FLASH_NOT_BLANK ? SWD_VERIFY_MISMATCH : status; }
        s_report.initialization_verified=1U;
        LOG("[HOST_A] FLASH INIT blank=YES, bytes=%lu, CRC=0x%08lX\r\n",
            (unsigned long)ATE_FLASH_TEST_BYTES,(unsigned long)s_report.blank_crc);
        if (s_report.log_failed!=0U) { return SWD_FLASH_GUARD; }
    }
    else { LOG("[HOST_A] FLASH ERASE PASS, sector=2; initial_blank=YES\r\n"); }
    if (file!=NULL)
    {
        s_report.stage="FLASH_PROGRAM_FILE";
        for (n=0U;n<file_bytes;n+=count)
        {
            if ((uint32_t)(HAL_GetTick()-s_started)>=ATE_FLASH_BUDGET_MS) { return SWD_STATE_TIMEOUT; }
            count=file_bytes-n;if (count>ATE_FLASH_DATA_BYTES) { count=ATE_FLASH_DATA_BYTES; }
            ++s_report.program_calls;
            status=invoke(1U,ATE_FLASH_TEST_BASE+n,file+n,count);
            if (status!=SWD_OK) { return status; }
            LOG("[HOST_A] FLASH FILE PROGRESS bytes=%lu/%lu\r\n",(unsigned long)(n+count),(unsigned long)file_bytes);
            if (s_report.log_failed!=0U) { return SWD_FLASH_OPERATION; }
        }
    }
    else
    {
        s_report.stage="FLASH_PROGRAM_HEAD";
        for (n=0U;n<sizeof(s_program);++n) { s_program[n]=pattern_byte(n,0U); }
        ++s_report.program_calls;
        status=invoke(1U,ATE_FLASH_TEST_BASE,s_program,sizeof(s_program));
        if (status!=SWD_OK) { return status; }
        s_report.stage="FLASH_PROGRAM_TAIL";
        for (n=0U;n<sizeof(s_program);++n) { s_program[n]=pattern_byte(n,1U); }
        ++s_report.program_calls;
        status=invoke(1U,ATE_FLASH_TEST_END-sizeof(s_program),s_program,sizeof(s_program));
        if (status!=SWD_OK) { return status; }
    }
    s_report.stage="FLASH_PATTERN_VERIFY";
    status=scan(1U);
    if (status==SWD_OK)
    {
        if (file!=NULL)
        {
            LOG("[HOST_A] FLASH FILE PASS bytes=%lu, CRC actual=0x%08lX, expected=0x%08lX\r\n",
                (unsigned long)file_bytes,(unsigned long)s_report.file_crc_actual,(unsigned long)file_crc);
        }
        LOG("[HOST_A] FLASH PATTERN PASS, bytes=%lu, CRC=0x%08lX\r\n",
            (unsigned long)s_report.verified_bytes,(unsigned long)s_report.actual_crc);
    }
    return status;
}

SwdStatus App_FlashCycleRun(FlashInvoke invoke) { return run_cycle(invoke,0U,NULL,0U,0U); }
SwdStatus App_FlashCycleInitRun(FlashInvoke invoke) { return run_cycle(invoke,1U,NULL,0U,0U); }

SwdStatus App_FlashCycleFileRun(FlashInvoke invoke,const uint8_t *data,uint32_t bytes,uint32_t crc)
{ return run_cycle(invoke,0U,data,bytes,crc); }

SwdStatus App_FlashCycleRecover(FlashInvoke invoke)
{
    uint32_t value=0U;
    SwdStatus status;
    s_started=HAL_GetTick(); /* 恢复有独立预算，不因原测试超时而跳过清理。 */
    status=SwdCore_Halt();
    if (status==SWD_OK) { status=wait_idle(); }
    if (status!=SWD_OK) { return status; }
    if (s_report.pending_flash!=0U)
    {
        s_report.stage="FLASH_RESTORE_BLANK";
        status=caches_disabled();
        if (status==SWD_OK) { status=unlock(); }
        if (status==SWD_OK) { ++s_report.erase_calls;status=invoke(0U,ATE_FLASH_TEST_BASE,NULL,0U); }
        if (status==SWD_OK) { status=scan(0U); }
        if (status!=SWD_OK) { return status; }
        s_report.pending_flash=0U;s_report.flash_restored=1U;
        LOG("[HOST_A] FLASH RESTORE blank=YES, bytes=%lu, CRC=0x%08lX\r\n",
            (unsigned long)s_report.verified_bytes,(unsigned long)s_report.blank_crc);
    }
    if (s_report.pending_controller!=0U)
    {
        s_report.stage="FLASH_RESTORE_CONTROLLER";
        status=wait_idle();
        if (status==SWD_OK) { status=Swd_Write32(ATE_FLASH_SR,ATE_FLASH_CLEAR_FLAGS); }
        if (status==SWD_OK) { status=Swd_Write32(ATE_FLASH_CR,s_report.initial_cr); }
        if (status==SWD_OK) { status=caches_disabled(); }
        if (status==SWD_OK) { status=Swd_Write32(ATE_FLASH_ACR,s_report.initial_acr); }
        if (status==SWD_OK) { status=Swd_Read32(ATE_FLASH_CR,&value); }
        if (status==SWD_OK && value!=s_report.initial_cr) { status=SWD_VERIFY_MISMATCH; }
        if (status==SWD_OK) { status=Swd_Read32(ATE_FLASH_ACR,&value); }
        if (status==SWD_OK && value!=s_report.initial_acr) { status=SWD_VERIFY_MISMATCH; }
        if (status!=SWD_OK) { return status; }
        s_report.pending_controller=0U;s_report.controller_restored=1U;
        LOG("[HOST_A] FLASH CONTROLLER restored=YES, lock=YES\r\n");
    }
    return SWD_OK;
}
void App_FlashCycleGetReport(FlashCycleReport *report) { if (report!=NULL) { *report=s_report; } }
void App_FlashCycleReset(void) { memset(&s_report,0,sizeof(s_report));s_report.stage="FLASH_PREFLIGHT";s_file=NULL;s_file_bytes=s_file_crc=0U; }
void App_FlashCycleSetResult(uint32_t result,uint32_t sr,uint32_t completed)
{
    s_report.last_result=result;s_report.last_sr=sr;s_report.last_completed=completed;
}
uint8_t App_FlashCyclePending(void) { return s_report.pending_flash!=0U || s_report.pending_controller!=0U; }
