#include "app_deploy.h"
#include "app_host_progress.h"
#include "app_swd_test.h"
#include "ate_config.h"
#include "ate_swd_contract.h"
#include "ate_target_identity.h"
#include "ate_target_image.h"
#include "deploy_fixture.h"
#include "deploy_image_blob.h"
#include "deploy_algo_blob.h"
#include "bsp_uart.h"
#include "crc32_stream.h"
#include "swd_core.h"
#include <string.h>

const uint8_t *App_DeployFixedImage(uint32_t *bytes)
{if (bytes!=NULL) {*bytes=ATE_DEPLOY_IMAGE_BYTES;}return s_deploy_image;}

#if ATE_BOARD_ROLE != ATE_ROLE_HOST_A
#error "app_deploy.c is only built for HOST_A."
#endif
#if ATE_DEPLOY_IMAGE_BYTES > ATE_DEPLOY_SPAN || ATE_DEPLOY_ALGO_BYTES > ATE_FLASH_CODE_LIMIT
#error "Fixed deployment image or RAM algorithm exceeds its assigned range."
#endif

static DeployReport s_report;
static const uint8_t *s_source=s_deploy_image;
static uint32_t s_backup[ATE_FLASH_WORK_BYTES/4U],s_work[ATE_FLASH_WORK_BYTES/4U],s_readback[ATE_FLASH_WORK_BYTES/4U];
static uint32_t s_scan[64],s_neighbour[ATE_FLASH_TEST_BYTES/4U];
static uint32_t s_cr,s_acr,s_demcr,s_debug;
static uint8_t s_pending,s_cfg_dirty,s_ram_dirty,s_demcr_dirty,s_neighbour_saved,s_watch,s_neighbour_broken;
#define LOG(...) do { if (BSP_UartPrintf(__VA_ARGS__)!=HAL_OK) { s_report.log_failed=1U; } } while (0)

static SwdStatus identity(void)
{
    uint32_t dp=0U,ap=0U,chip=0U,capacity=0U,uid[3]={0U};
    SwdStatus st=Swd_Connect(&dp,&ap);
    if (st==SWD_OK) { st=Swd_Read32(ATE_SWD_DBGMCU_ADDRESS,&chip); }
    if (st==SWD_OK) { st=Swd_Read32(ATE_SWD_FLASH_WORD_ADDRESS,&capacity); }
    if (st==SWD_OK) { st=Swd_ReadWords(ATE_SWD_UID_ADDRESS,uid,3U); }
    if (st!=SWD_OK) { return st; }
    if ((chip&0xFFFU)!=0x413U || (capacity>>16U)!=1024U || uid[0]!=ATE_FIXTURE_UID0 ||
        uid[1]!=ATE_FIXTURE_UID1 || uid[2]!=ATE_FIXTURE_UID2) { return SWD_UNSUPPORTED; }
    return SWD_OK;
}

static SwdStatus idle(void)
{
    uint32_t start=HAL_GetTick(),n,sr=0U;SwdStatus st;
    for (n=0U;n<4096U;++n)
    {
        st=Swd_Read32(ATE_FLASH_SR,&sr);if (st!=SWD_OK) { return st; }
        if ((sr&ATE_FLASH_BUSY)==0U) { return SWD_OK; }
        if ((uint32_t)(HAL_GetTick()-start)>=ATE_FLASH_EXEC_MS) { break; }
        HAL_Delay(1U);
    }
    return SWD_STATE_TIMEOUT;
}

static SwdStatus protection(void)
{
    uint32_t opt=0U;SwdStatus st=Swd_Read32(ATE_FLASH_OPTCR,&opt);
    if (st==SWD_OK && (((opt>>8U)&0xFFU)!=0xAAU || (opt&0x30000U)!=0x30000U)) { st=SWD_FLASH_GUARD; }
    return st;
}

static SwdStatus caches_off(void)
{
    uint32_t value=s_acr&~(ATE_FLASH_CACHE_ENABLES|ATE_FLASH_CACHE_RESETS),read=0U;
    SwdStatus st;s_cfg_dirty=1U;
    st=Swd_Write32(ATE_FLASH_ACR,value);
    if (st==SWD_OK) { st=Swd_Write32(ATE_FLASH_ACR,value|ATE_FLASH_CACHE_RESETS); }
    if (st==SWD_OK) { st=Swd_Write32(ATE_FLASH_ACR,value); }
    if (st==SWD_OK) { st=Swd_Read32(ATE_FLASH_ACR,&read); }
    if (st==SWD_OK && read!=value) { st=SWD_VERIFY_MISMATCH; }
    return st;
}

/* blank=0 compares every byte to the archived image and all-FF sector tail. */
static SwdStatus span(uint8_t blank,const char *label)
{
    uint32_t offset,n,crc=0U,start=HAL_GetTick();uint8_t expected;
    const uint8_t *bytes=(const uint8_t *)s_scan;SwdStatus st;
    for (offset=0U;offset<ATE_DEPLOY_SPAN;offset+=sizeof(s_scan))
    {
        if ((uint32_t)(HAL_GetTick()-start)>=ATE_DEPLOY_SCAN_MS) { return SWD_STATE_TIMEOUT; }
        st=Swd_ReadWords(ATE_DEPLOY_BASE+offset,s_scan,64U);if (st!=SWD_OK) { return st; }
        for (n=0U;n<sizeof(s_scan);++n)
        {
            expected=blank==0U && offset+n<ATE_DEPLOY_IMAGE_BYTES ? s_source[offset+n] : 0xFFU;
            if (bytes[n]!=expected)
            {
                LOG("[HOST_A] DEPLOY MISMATCH address=0x%08lX, actual=0x%02X, expected=0x%02X\r\n",
                    (unsigned long)(ATE_DEPLOY_BASE+offset+n),(unsigned int)bytes[n],(unsigned int)expected);
                return SWD_VERIFY_MISMATCH;
            }
        }
        crc=Crc32_IeeeExtend(crc,bytes,sizeof(s_scan));
        APP_HOST_PROGRESS(label,offset+sizeof(s_scan),ATE_DEPLOY_SPAN);
        if (((offset+sizeof(s_scan))%4096U)==0U) { LOG("[HOST_A] DEPLOY %s bytes=%lu/%lu\r\n",label,(unsigned long)(offset+sizeof(s_scan)),(unsigned long)ATE_DEPLOY_SPAN); }
    }
    if (blank==0U && crc!=ATE_DEPLOY_SPAN_CRC32) { return SWD_VERIFY_MISMATCH; }
    if (strcmp(label,"SOURCE")==0) { s_report.source_crc=crc; }
    if (strcmp(label,"VERIFY")==0) { s_report.final_crc=crc; }
    LOG("[HOST_A] DEPLOY %s PASS bytes=%lu, CRC=0x%08lX\r\n",label,(unsigned long)ATE_DEPLOY_SPAN,(unsigned long)crc);
    return s_report.log_failed==0U ? SWD_OK : SWD_FLASH_GUARD;
}

static SwdStatus neighbour(uint8_t save)
{
    uint32_t offset,crc=0U,start=HAL_GetTick();SwdStatus st;
    for (offset=0U;offset<ATE_FLASH_TEST_BYTES;offset+=sizeof(s_scan))
    {
        if ((uint32_t)(HAL_GetTick()-start)>=ATE_DEPLOY_SCAN_MS) { return SWD_STATE_TIMEOUT; }
        st=Swd_ReadWords(ATE_FLASH_TEST_BASE+offset,s_scan,64U);if (st!=SWD_OK) { return st; }
        if (save!=0U) { memcpy(s_neighbour+offset/4U,s_scan,sizeof(s_scan)); }
        else if (memcmp(s_neighbour+offset/4U,s_scan,sizeof(s_scan))!=0)
        { s_neighbour_broken=1U;return SWD_VERIFY_MISMATCH; }
        crc=Crc32_IeeeExtend(crc,(const uint8_t *)s_scan,sizeof(s_scan));
    }
    if (save!=0U) { s_neighbour_saved=1U;s_report.neighbour_crc_before=crc; }
    else { s_report.neighbour_crc_after=crc;s_report.neighbour_verified=1U; }
    LOG("[HOST_A] DEPLOY NEIGHBOUR %s bytes=16384, CRC=0x%08lX\r\n",save!=0U ? "SAVED" : "MATCH",(unsigned long)crc);
    return s_report.log_failed==0U ? SWD_OK : SWD_FLASH_GUARD;
}

static SwdStatus restore_resources(void)
{
    uint32_t value=0U;SwdStatus st=idle();
    if (st!=SWD_OK) { return st; }
    if (s_cfg_dirty!=0U)
    {
        st=Swd_Write32(ATE_FLASH_SR,ATE_FLASH_CLEAR_FLAGS);
        if (st==SWD_OK) { st=Swd_Write32(ATE_FLASH_CR,s_cr); }
        if (st==SWD_OK) { st=caches_off(); }
        if (st==SWD_OK) { st=Swd_Write32(ATE_FLASH_ACR,s_acr); }
        if (st==SWD_OK) { st=Swd_Read32(ATE_FLASH_CR,&value); }
        if (st==SWD_OK && value!=s_cr) { st=SWD_VERIFY_MISMATCH; }
        if (st==SWD_OK) { st=Swd_Read32(ATE_FLASH_ACR,&value); }
        if (st==SWD_OK && value!=s_acr) { st=SWD_VERIFY_MISMATCH; }
        if (st!=SWD_OK) { return st; }
        s_cfg_dirty=0U;s_report.controller_restored=1U;
    }
    if (s_ram_dirty!=0U)
    {
        st=Swd_WriteWords(ATE_FLASH_WORK_BASE,s_backup,ATE_FLASH_WORK_BYTES/4U);
        if (st==SWD_OK) { st=Swd_ReadWords(ATE_FLASH_WORK_BASE,s_readback,ATE_FLASH_WORK_BYTES/4U); }
        if (st==SWD_OK && memcmp(s_backup,s_readback,sizeof(s_backup))!=0) { st=SWD_VERIFY_MISMATCH; }
        if (st!=SWD_OK) { return st; }
        s_report.ram_crc_after=Crc32_IeeeExtend(0U,(const uint8_t *)s_readback,sizeof(s_readback));
        s_ram_dirty=0U;s_report.ram_restored=1U;
    }
    return SWD_OK;
}

static SwdStatus prepare(void)
{
    uint32_t dhcsr=0U,sr=0U,xpsr=0U;SwdStatus st;
    s_report.stage="PROFILE";st=identity();if (st!=SWD_OK) { return st; }
    st=Swd_Read32(SWD_DHCSR_ADDRESS,&dhcsr);if (st!=SWD_OK) { return st; }
    if ((dhcsr&(SWD_DHCSR_HALT_STATUS|SWD_DHCSR_DEBUG_ENABLE))!=0U) { return SWD_CORE_CONTEXT; }
    s_debug=dhcsr&SWD_DHCSR_DEBUG_ENABLE;
    st=Swd_Read32(ATE_FLASH_SR,&sr);
    if (st==SWD_OK) { st=Swd_Read32(ATE_FLASH_CR,&s_cr); }
    if (st==SWD_OK) { st=Swd_Read32(ATE_FLASH_ACR,&s_acr); }
    if (st==SWD_OK) { st=Swd_Read32(ATE_DEPLOY_DEMCR,&s_demcr); }
    if (st!=SWD_OK) { return st; }
    if ((sr&(ATE_FLASH_BUSY|ATE_FLASH_ERRORS))!=0U || (s_cr&ATE_FLASH_LOCK)==0U ||
        (s_cr&0x10007U)!=0U || (s_acr&ATE_FLASH_CACHE_RESETS)!=0U || (s_demcr&ATE_DEPLOY_RESET_CATCH)!=0U)
    { return SWD_FLASH_GUARD; }
    st=protection();if (st!=SWD_OK) { return st; }
    s_report.stage="HALT";s_pending=1U;
    st=SwdCore_Halt();if (st!=SWD_OK) { return st; }
    st=SwdCore_WatchBegin();if (st!=SWD_OK) { return st; }s_watch=1U;
    st=SwdCore_Read(SWD_CORE_XPSR,&xpsr);if (st!=SWD_OK) { return st; }
    if ((xpsr&SWD_CORE_IPSR_MASK)!=0U || (xpsr&SWD_CORE_THUMB)==0U) { return SWD_CORE_CONTEXT; }
    s_report.stage="SOURCE_CHECK";st=caches_off();
    if (st==SWD_OK) { st=span(0U,"SOURCE"); }
    if (st!=SWD_OK) { return st; }
    s_report.stage="NEIGHBOUR_BACKUP";st=neighbour(1U);if (st!=SWD_OK) { return st; }
    s_report.stage="RAM_BACKUP";st=Swd_ReadWords(ATE_FLASH_WORK_BASE,s_backup,ATE_FLASH_WORK_BYTES/4U);
    if (st==SWD_OK) { s_report.ram_crc_before=Crc32_IeeeExtend(0U,(const uint8_t *)s_backup,sizeof(s_backup)); }
    if (st==SWD_OK && s_report.log_failed!=0U) { st=SWD_FLASH_GUARD; }
    return st;
}

static SwdStatus unlock(void)
{
    uint32_t cr=0U;SwdStatus st=idle();
    if (st==SWD_OK) { st=protection(); }
    if (st==SWD_OK) { st=Swd_Read32(ATE_FLASH_CR,&cr); }
    if (st==SWD_OK && (cr&ATE_FLASH_LOCK)!=0U)
    {
        st=Swd_Write32(ATE_FLASH_KEYR,0x45670123U);
        if (st==SWD_OK) { st=Swd_Write32(ATE_FLASH_KEYR,0xCDEF89ABU); }
        if (st==SWD_OK) { st=Swd_Read32(ATE_FLASH_CR,&cr); }
    }
    if (st==SWD_OK && (cr&ATE_FLASH_LOCK)!=0U) { st=SWD_FLASH_GUARD; }
    if (st==SWD_OK) { st=Swd_Write32(ATE_FLASH_CR,0U); }
    if (st==SWD_OK) { st=Swd_Write32(ATE_FLASH_SR,ATE_FLASH_CLEAR_FLAGS); }
    return st;
}

static SwdStatus invoke(uint32_t op,uint32_t address,const uint8_t *data,uint32_t bytes)
{
    uint32_t params[8]={0U},result[4]={0U},value=0U;SwdStatus st;
    if ((op==0U && (bytes!=0U || (address!=ATE_DEPLOY_BASE && address!=ATE_DEPLOY_BASE+0x4000U))) ||
        (op==1U && (data==NULL || bytes==0U || bytes>256U || address<ATE_DEPLOY_BASE ||
         address>=ATE_DEPLOY_END || bytes>ATE_DEPLOY_END-address)) || op>1U) { return SWD_ARGUMENT; }
    if (op==1U && (address-ATE_DEPLOY_BASE>=ATE_DEPLOY_IMAGE_BYTES ||
        bytes>ATE_DEPLOY_IMAGE_BYTES-(address-ATE_DEPLOY_BASE) || data!=s_source+(address-ATE_DEPLOY_BASE)))
    {return SWD_ARGUMENT;}
    st=SwdCore_Halt();
    if (st==SWD_OK) { st=SwdCore_Read(SWD_CORE_XPSR,&value); }
    if (st==SWD_OK && (value&SWD_CORE_IPSR_MASK)!=0U) { st=SWD_CORE_CONTEXT; }
    if (st==SWD_OK) { st=idle(); }
    if (st==SWD_OK) { st=Swd_Write32(ATE_FLASH_SR,ATE_FLASH_CLEAR_FLAGS); }
    if (st!=SWD_OK) { return st; }
    memcpy(s_work,s_backup,sizeof(s_work));memcpy(s_work,s_deploy_algo_words,ATE_DEPLOY_ALGO_BYTES);
    params[0]=op;params[1]=address;params[2]=bytes;params[3]=ATE_FLASH_POLL_LOOPS;params[4]=0xFFFFFFFFU;
    memcpy((uint8_t *)s_work+ATE_FLASH_PARAMS_OFFSET,params,sizeof(params));
    if (bytes!=0U) { memcpy((uint8_t *)s_work+ATE_FLASH_DATA_OFFSET,data,bytes); }
    s_ram_dirty=1U;
    st=Swd_WriteWords(ATE_FLASH_WORK_BASE,s_work,ATE_FLASH_WORK_BYTES/4U);
    if (st==SWD_OK) { st=Swd_ReadWords(ATE_FLASH_WORK_BASE,s_readback,ATE_FLASH_WORK_BYTES/4U); }
    if (st==SWD_OK && memcmp(s_work,s_readback,sizeof(s_work))!=0) { st=SWD_VERIFY_MISMATCH; }
    if (st==SWD_OK) { st=SwdCore_SetMask(1U); }
    if (st==SWD_OK) { st=SwdCore_Write(0U,ATE_FLASH_WORK_BASE+ATE_FLASH_PARAMS_OFFSET); }
    if (st==SWD_OK) { st=SwdCore_Write(SWD_CORE_PC,ATE_FLASH_WORK_BASE|1U); }
    if (st==SWD_OK) { st=SwdCore_Write(SWD_CORE_XPSR,SWD_CORE_THUMB); }
    if (st==SWD_OK) { st=SwdCore_RunToHaltFor(ATE_FLASH_EXEC_MS); }
    if (st==SWD_OK) { st=SwdCore_Read(SWD_CORE_PC,&value); }
    if (st==SWD_OK && value!=ATE_FLASH_WORK_BASE+ATE_DEPLOY_ALGO_BKPT_OFFSET &&
        value!=ATE_FLASH_WORK_BASE+ATE_DEPLOY_ALGO_BKPT_OFFSET+2U) { st=SWD_VERIFY_MISMATCH; }
    if (st==SWD_OK) { st=SwdCore_Read(SWD_CORE_XPSR,&value); }
    if (st==SWD_OK && (value&SWD_CORE_IPSR_MASK)!=0U) { st=SWD_CORE_CONTEXT; }
    if (st==SWD_OK) { st=Swd_ReadWords(ATE_FLASH_WORK_BASE+ATE_FLASH_PARAMS_OFFSET+16U,result,4U); }
    if (st==SWD_OK && (result[0]!=0U || (result[1]&(ATE_FLASH_BUSY|ATE_FLASH_ERRORS))!=0U ||
        result[2]!=bytes || result[3]!=ATE_FLASH_RETURN_MAGIC)) { st=SWD_FLASH_OPERATION; }
    LOG("[HOST_A] DEPLOY ALGO op=%lu, address=0x%08lX, bytes=%lu, result=%lu, completed=%lu, status=%s\r\n",
        (unsigned long)op,(unsigned long)address,(unsigned long)bytes,(unsigned long)result[0],(unsigned long)result[2],Swd_StatusName(st));
    return st;
}

static SwdStatus burn(void)
{
    uint32_t offset,count,start;SwdStatus st;
    if (s_neighbour_saved==0U || s_neighbour_broken!=0U || s_report.attempts>=ATE_DEPLOY_ATTEMPTS) { return SWD_FLASH_GUARD; }
    ++s_report.attempts;s_report.bytes_programmed=0U;s_report.committed=1U;
    s_report.stage="ERASE";st=caches_off();if (st==SWD_OK) { st=unlock(); }
    if (st!=SWD_OK) { return st; }
    APP_HOST_PROGRESS("ERASE",0U,2U);
    ++s_report.erase_calls;st=invoke(0U,ATE_DEPLOY_BASE,NULL,0U);
    if (st==SWD_OK) { ++s_report.erase_calls;st=invoke(0U,ATE_DEPLOY_BASE+0x4000U,NULL,0U); }
    if (st!=SWD_OK) { return st; }
    s_report.stage="ERASE_VERIFY";st=span(1U,"BLANK");if (st!=SWD_OK) { return st; }
    s_report.stage="PROGRAM";start=HAL_GetTick();
    for (offset=0U;offset<ATE_DEPLOY_IMAGE_BYTES;offset+=count)
    {
        if ((uint32_t)(HAL_GetTick()-start)>=ATE_DEPLOY_PROGRAM_MS) { return SWD_STATE_TIMEOUT; }
        count=ATE_DEPLOY_IMAGE_BYTES-offset;if (count>256U) { count=256U; }
        ++s_report.program_calls;st=invoke(1U,ATE_DEPLOY_BASE+offset,s_source+offset,count);
        if (st!=SWD_OK) { return st; }
        s_report.bytes_programmed+=count;
        APP_HOST_PROGRESS("PROGRAM",s_report.bytes_programmed,ATE_DEPLOY_IMAGE_BYTES);
        LOG("[HOST_A] DEPLOY PROGRAM bytes=%lu/%lu\r\n",(unsigned long)s_report.bytes_programmed,(unsigned long)ATE_DEPLOY_IMAGE_BYTES);
        if (s_report.log_failed!=0U) { return SWD_FLASH_OPERATION; }
    }
    s_report.stage="IMAGE_VERIFY";st=span(0U,"VERIFY");if (st!=SWD_OK) { return st; }
    s_report.stage="NEIGHBOUR_VERIFY";st=neighbour(0U);
    if (st==SWD_OK) { s_report.image_verified=1U; }
    return st;
}

static SwdStatus boot(void)
{
    uint32_t value=0U,aircr=0U,n,start,pc=0U,sp=0U,xpsr=0U,contract[6]={0U};
    uint8_t seen_contract=0U;SwdStatus st;
    s_report.stage="RESTORE_RESOURCES";st=restore_resources();if (st!=SWD_OK) { return st; }
    if (s_watch!=0U) { SwdCore_WatchEnd();s_watch=0U; }
    APP_HOST_PROGRESS("RESET_BOOT",0U,1U);
    s_report.stage="RESET_CATCH";s_demcr_dirty=1U;
    st=Swd_Write32(ATE_DEPLOY_DEMCR,s_demcr|ATE_DEPLOY_RESET_CATCH);
    if (st==SWD_OK) { st=Swd_Read32(ATE_DEPLOY_DEMCR,&value); }
    if (st==SWD_OK && value!=(s_demcr|ATE_DEPLOY_RESET_CATCH)) { st=SWD_VERIFY_MISMATCH; }
    if (st==SWD_OK) { st=Swd_Read32(ATE_DEPLOY_AIRCR,&aircr); }
    if (st==SWD_OK) { st=Swd_Read32(SWD_DHCSR_ADDRESS,&value); } /* 清旧复位粘滞标志。 */
    if (st!=SWD_OK) { return st; }
    s_report.reset_seen=0U;
    st=Swd_Write32(ATE_DEPLOY_AIRCR,0x05FA0004U|(aircr&0x700U));
    if (st!=SWD_OK) { return st; }
    HAL_Delay(20U);st=identity();if (st!=SWD_OK) { return st; }
    start=HAL_GetTick();
    for (n=0U;n<512U;++n)
    {
        st=Swd_Read32(SWD_DHCSR_ADDRESS,&value);if (st!=SWD_OK) { return st; }
        if ((value&ATE_DEPLOY_RESET_STATUS)!=0U) { s_report.reset_seen=1U; }
        else if (s_report.reset_seen!=0U && (value&SWD_DHCSR_HALT_STATUS)!=0U) { break; }
        if ((uint32_t)(HAL_GetTick()-start)>=ATE_DEPLOY_RESET_MS) { break; }HAL_Delay(2U);
    }
    if (n==512U || s_report.reset_seen==0U || (value&SWD_DHCSR_HALT_STATUS)==0U || (value&ATE_DEPLOY_RESET_STATUS)!=0U) { return SWD_STATE_TIMEOUT; }
    st=SwdCore_Read(SWD_CORE_PC,&pc);if (st==SWD_OK) { st=SwdCore_Read(13U,&sp); }
    if (st==SWD_OK) { st=SwdCore_Read(SWD_CORE_XPSR,&xpsr); }
    if (st==SWD_OK && (pc!=(ATE_TARGET_IMAGE_RESET&~1U) || sp!=ATE_TARGET_IMAGE_SP ||
        (xpsr&SWD_CORE_THUMB)==0U || (xpsr&SWD_CORE_IPSR_MASK)!=0U)) { st=SWD_VERIFY_MISMATCH; }
    if (st!=SWD_OK) { return st; }
    LOG("[HOST_A] DEPLOY RESET_CAUGHT PC=0x%08lX, SP=0x%08lX, XPSR=0x%08lX\r\n",(unsigned long)pc,(unsigned long)sp,(unsigned long)xpsr);
    st=Swd_Write32(ATE_DEPLOY_DEMCR,s_demcr);if (st==SWD_OK) { st=Swd_Read32(ATE_DEPLOY_DEMCR,&value); }
    if (st==SWD_OK && value!=s_demcr) { st=SWD_VERIFY_MISMATCH; }
    if (st!=SWD_OK) { return st; }s_demcr_dirty=0U;
    st=Swd_Write32(ATE_SWD_RESERVED_BASE,0U); /* 启动后必须由B重新发布描述区。 */
    if (st==SWD_OK) { st=Swd_Read32(ATE_SWD_RESERVED_BASE,&value); }
    if (st==SWD_OK && value!=0U) { st=SWD_VERIFY_MISMATCH; }
    if (st==SWD_OK) { st=SwdCore_Resume(s_debug); }
    if (st!=SWD_OK) { return st; }
    s_report.stage="BOOT_PROOF";start=HAL_GetTick();
    for (n=0U;n<256U;++n)
    {
        st=Swd_ReadWords(ATE_SWD_RESERVED_BASE,contract,6U);if (st!=SWD_OK) { return st; }
        if (contract[0]==ATE_SWD_MAGIC && contract[1]==~ATE_SWD_MAGIC && contract[2]==ATE_SWD_CONTRACT_VERSION &&
            contract[3]==ATE_SWD_TEST_BASE && contract[4]==ATE_SWD_TEST_BYTES)
        {
            if (seen_contract==0U) { s_report.counter_before=contract[5];seen_contract=1U; }
            else if (contract[5]!=s_report.counter_before) { s_report.counter_after=contract[5];s_report.boot_ready=1U;break; }
        }
        if ((uint32_t)(HAL_GetTick()-start)>=ATE_DEPLOY_BOOT_MS) { break; }HAL_Delay(20U);
    }
    if (s_report.boot_ready==0U) { return SWD_STATE_TIMEOUT; }
    APP_HOST_PROGRESS("BOOT_OK",1U,1U);
    LOG("[HOST_A] DEPLOY BOOT ready=YES, counter=%lu->%lu\r\n",(unsigned long)s_report.counter_before,(unsigned long)s_report.counter_after);
    return SWD_OK;
}

static SwdStatus undo_precommit(void)
{
    SwdStatus st=identity();if (st==SWD_OK) { st=SwdCore_Halt(); }
    if (st==SWD_OK) { st=restore_resources(); }
    if (st==SWD_OK) { if (s_watch!=0U) { SwdCore_WatchEnd();s_watch=0U; }st=SwdCore_Resume(s_debug); }
    if (st==SWD_OK) { s_pending=0U; }
    return st;
}

static DeployResult process(uint8_t recover,const uint8_t *image,uint32_t bytes,uint8_t tf_source)
{
    uint32_t started=HAL_GetTick();SwdStatus st;SwdTestReport old;SwdStats stats;
    static const char *const names[]={"NOT_RUN","PASS","TEST_FAIL","REFUSED","RECOVERY_REQUIRED","RECOVERED","LOG_FAIL"};
    if ((recover==0U && s_pending!=0U) || (recover!=0U && s_pending==0U))
    { LOG("[HOST_A] DEPLOY REFUSED_PENDING: use q only for an existing deployment; no target access\r\n");return DEPLOY_REFUSED; }
    App_SwdTestGetReport(&old);
    if (old.pending_restore || old.pending_control || old.pending_registers || old.pending_flash || old.pending_flash_controller)
    { LOG("[HOST_A] DEPLOY REFUSED_PENDING: old test requires r first\r\n");return DEPLOY_REFUSED; }
    if (recover==0U)
    {
        memset(&s_report,0,sizeof(s_report));s_cfg_dirty=s_ram_dirty=s_demcr_dirty=s_neighbour_saved=s_watch=s_neighbour_broken=0U;
        s_source=image;s_report.source_tf=tf_source;
    }
    s_report.log_failed=0U;s_report.result=DEPLOY_FAILED;s_report.stage=recover!=0U ? "RECOVER" : "START";
    /* Validate again before any target access; q retains the original snapshot. */
    s_report.image_crc=s_source!=NULL && (recover!=0U || bytes==ATE_DEPLOY_IMAGE_BYTES) ? Crc32_IeeeExtend(0U,s_source,ATE_DEPLOY_IMAGE_BYTES) : 0U;
    if (s_source==NULL || (recover==0U && bytes!=ATE_DEPLOY_IMAGE_BYTES) ||
        s_report.image_crc!=ATE_TARGET_IMAGE_CRC32 || memcmp(s_source,s_deploy_image,ATE_DEPLOY_IMAGE_BYTES)!=0)
    {
        s_report.stage="IMAGE_INPUT";s_report.status=SWD_UNSUPPORTED;s_report.pending=s_pending;
        s_report.result=s_pending!=0U ? DEPLOY_RECOVERY_REQUIRED : DEPLOY_REFUSED;
        LOG("[HOST_A] DEPLOY REFUSED_SOURCE source=%s; snapshot invalid, no target access\r\n",s_report.source_tf ? "TF" : "BUILTIN");
        return s_report.result;
    }
    LOG("[HOST_A] DEPLOY SOURCE=%s bytes=%lu image_crc=0x%08lX\r\n",s_report.source_tf ? "TF" : "BUILTIN",
        (unsigned long)ATE_DEPLOY_IMAGE_BYTES,(unsigned long)s_report.image_crc);
    if (recover==0U && s_report.log_failed!=0U)
    {s_report.result=DEPLOY_LOG_FAILED;s_report.stage="SOURCE_LOG";return s_report.result;}
    Swd_Init();LOG("[HOST_A] DEPLOY START image=TARGET_B0.6.0, bytes=21692, sectors=0/1; reset boots the image\r\n");
    if (recover!=0U)
    {
        st=identity();if (st==SWD_OK) { st=SwdCore_Halt(); }
        if (st==SWD_OK && s_neighbour_broken!=0U) { st=SWD_VERIFY_MISMATCH; }
        if (st==SWD_OK && s_report.committed==0U)
        {
            st=undo_precommit();s_report.result=st==SWD_OK ? DEPLOY_RECOVERED : DEPLOY_RECOVERY_REQUIRED;goto finish;
        }
    }
    else { st=prepare(); }
    if (st!=SWD_OK)
    {
        s_report.result=(st==SWD_VERIFY_MISMATCH || st==SWD_CORE_CONTEXT || st==SWD_FLASH_GUARD || st==SWD_UNSUPPORTED) ? DEPLOY_REFUSED : DEPLOY_FAILED;
        if (s_pending!=0U && s_report.committed==0U) { SwdStatus clean=undo_precommit();if (clean!=SWD_OK) { st=clean; } }
        goto finish;
    }
    if (s_report.image_verified==0U) { st=burn(); }
    else
    {
        s_report.stage="RECOVER_VERIFY";s_report.image_verified=0U;s_report.neighbour_verified=0U;
        st=caches_off();if (st==SWD_OK) { st=span(0U,"VERIFY"); }
        if (st==SWD_OK) { st=neighbour(0U); }
        if (st==SWD_OK) { s_report.image_verified=1U; }
    }
    if (st==SWD_OK) { st=boot(); }
    if (st==SWD_OK) { s_pending=0U;s_report.stage="COMPLETE";s_report.result=DEPLOY_PASS; }
finish:
    s_report.status=st;s_report.pending=s_pending;
    if (s_pending!=0U) { s_report.result=DEPLOY_RECOVERY_REQUIRED;Swd_CloseRetainDebug(); }
    else { if (s_watch!=0U) { SwdCore_WatchEnd();s_watch=0U; }Swd_Close(); }
    s_report.elapsed_ms=(uint32_t)(HAL_GetTick()-started);Swd_GetStats(&stats);
    LOG("[HOST_A] DEPLOY IMAGE verified=%s, span_crc=0x%08lX, neighbour_match=%s\r\n",s_report.image_verified ? "YES" : "NO",(unsigned long)s_report.final_crc,s_report.neighbour_verified ? "YES" : "NO");
    LOG("[HOST_A] DEPLOY RESOURCES controller=%s, RAM=%s, CRC=0x%08lX->0x%08lX\r\n",s_report.controller_restored ? "YES" : "NO",s_report.ram_restored ? "YES" : "NO",(unsigned long)s_report.ram_crc_before,(unsigned long)s_report.ram_crc_after);
    LOG("[HOST_A] DEPLOY COUNTS attempts=%lu, erases=%lu, programs=%lu, programmed=%lu\r\n",(unsigned long)s_report.attempts,(unsigned long)s_report.erase_calls,(unsigned long)s_report.program_calls,(unsigned long)s_report.bytes_programmed);
    LOG("[HOST_A] DEPLOY TRANSFERS total=%lu, wait=%lu, fault=%lu, parity=%lu, protocol=%lu\r\n",(unsigned long)stats.transfers,(unsigned long)stats.waits,(unsigned long)stats.faults,(unsigned long)stats.parity_errors,(unsigned long)stats.protocol_errors);
    LOG("[HOST_A] DEPLOY DEBUG catch_pending=%lu, unexpected_reset=%s\r\n",(unsigned long)s_demcr_dirty,(s_watch!=0U && SwdCore_ResetSeen()!=0U) ? "YES" : "NO");
    if (s_report.log_failed!=0U && s_pending==0U) { s_report.result=DEPLOY_LOG_FAILED; }
    LOG("[HOST_A] DEPLOY summary result=%s, stage=%s, status=%s, pending=%lu, boot=%s, elapsed_ms=%lu\r\n",names[s_report.result],s_report.stage,Swd_StatusName(st),(unsigned long)s_pending,s_report.boot_ready ? "YES" : "NO",(unsigned long)s_report.elapsed_ms);
    if (s_report.log_failed!=0U && s_pending==0U) { s_report.result=DEPLOY_LOG_FAILED; }
    return s_report.result;
}
DeployResult App_DeployRun(void) { return process(0U,s_deploy_image,ATE_DEPLOY_IMAGE_BYTES,0U); }
DeployResult App_DeployRunTf(const uint8_t *image,uint32_t bytes) {return process(0U,image,bytes,1U);}
DeployResult App_DeployRecover(void) { return process(1U,NULL,0U,0U); }
uint8_t App_DeployPending(void) { return s_pending; }
void App_DeployGetReport(DeployReport *report) { if (report!=NULL) { *report=s_report; } }
