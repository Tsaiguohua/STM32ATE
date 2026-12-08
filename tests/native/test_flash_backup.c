#include "app_flash_backup.h"
#include "app_swd_test.h"
#include "ate_config.h"
#include "ate_swd_contract.h"
#include "ate_target_identity.h"
#include "ate_target_image.h"
#include "flash_fixture.h"
#include "bsp_uart.h"
#include <assert.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* 链接实际备份/镜像/CRC源码；不提供目标写、HALT、Resume桩。
 * 若新导出功能引入目标内存或Flash配置写入，链接将失败。
 */
static const char *testcase;
static FILE *capture;
static uint8_t fixture[ATE_TARGET_IMAGE_BYTES+4U];
static uint8_t sector[ATE_FLASH_TEST_BYTES];
static uint32_t tick, inits, closes, connects, reads, sector_reads, sector_bytes, image_bytes, counter, max_line;
static uint8_t log_injected;
static uint8_t is_case(const char *name) { return strcmp(testcase,name)==0; }
void Swd_Init(void) { ++inits; reads=0U; }
void Swd_Close(void) { ++closes; }
void Swd_GetStats(SwdStats *stats) { memset(stats,0,sizeof(*stats));stats->transfers=reads; }
const char *Swd_StatusName(SwdStatus status) { return status==SWD_OK ? "OK" : "MODEL_ERROR"; }
SwdStatus Swd_Connect(uint32_t *dp,uint32_t *ap)
{
    ++connects;++tick;*dp=0x2BA01477U;*ap=0x24770011U;
    return is_case("dump_connect_fail") && inits==2U ? SWD_PROTOCOL : SWD_OK;
}
SwdStatus Swd_Read32(uint32_t address,uint32_t *value)
{
    ++tick;++reads;
    if (address==ATE_SWD_DBGMCU_ADDRESS) { *value=is_case("dump_wrong_chip") && inits==2U ? 0x411U : 0x101F6413U; }
    else if (address==ATE_SWD_FLASH_WORD_ADDRESS) { *value=(is_case("dump_wrong_capacity") && inits==2U ? 512U : 1024U)<<16U; }
    else if (address==ATE_SWD_COUNTER_ADDRESS) { *value=++counter; }
    else if (address==SWD_DHCSR_ADDRESS) { *value=is_case("target_halted") ? SWD_DHCSR_HALT_STATUS : 0U; }
    else if (address==ATE_FLASH_SR)
    {
        if (is_case("sr_read_fail")) { return SWD_FAULT; }
        *value=is_case("flash_busy") ? ATE_FLASH_BUSY : (is_case("flash_error") ? 0x10U : 0U);
    }
    else { assert(!"unexpected target read32"); }
    return SWD_OK;
}
SwdStatus Swd_ReadWords(uint32_t address,uint32_t *values,uint32_t count)
{
    uint32_t uid[3]={ATE_FIXTURE_UID0,ATE_FIXTURE_UID1,ATE_FIXTURE_UID2};
    uint32_t contract[6]={ATE_SWD_MAGIC,~ATE_SWD_MAGIC,ATE_SWD_CONTRACT_VERSION,ATE_SWD_TEST_BASE,ATE_SWD_TEST_BYTES,0U};
    tick+=count;reads+=count;
    if (address==ATE_SWD_UID_ADDRESS)
    {
        assert(count==3U);
        if ((is_case("dump_wrong_uid") && inits==2U) || (is_case("swapped_after_pass1") && connects>=3U)) { uid[0]^=1U; }
        memcpy(values,uid,sizeof(uid));return SWD_OK;
    }
    if (address==ATE_SWD_RESERVED_BASE)
    {
        assert(count==6U);contract[5]=counter;memcpy(values,contract,sizeof(contract));return SWD_OK;
    }
    if (address>=ATE_TARGET_IMAGE_BASE && address<ATE_TARGET_IMAGE_BASE+ATE_TARGET_IMAGE_BYTES)
    {
        assert(inits==1U || inits==3U || is_case("repeat"));
        assert(count<=ATE_IMAGE_CHUNK_WORDS);
        assert(address+count*4U<=ATE_TARGET_IMAGE_BASE+((ATE_TARGET_IMAGE_BYTES+3U)&~3U));
        memcpy(values,fixture+address-ATE_TARGET_IMAGE_BASE,count*4U);image_bytes+=count*4U;
        if ((is_case("preflight_bad_image") && inits==1U) || (is_case("postcheck_bad_image") && inits==3U))
        {
            if (address==ATE_TARGET_IMAGE_BASE+1024U) { values[0]^=1U; }
        }
        return SWD_OK;
    }
    assert(address>=ATE_FLASH_TEST_BASE && address+count*4U<=ATE_FLASH_TEST_END);
    assert(count==ATE_DUMP_BLOCK_BYTES/4U);
    assert(address==ATE_FLASH_TEST_BASE+(sector_reads%512U)*ATE_DUMP_BLOCK_BYTES);
    ++sector_reads;
    memcpy(values,sector+address-ATE_FLASH_TEST_BASE,count*4U);
    if ((is_case("read_fail") && sector_reads==3U) || (is_case("last_read_fail") && sector_reads==1024U))
    {
        values[0]^=1U;return SWD_FAULT;
    }
    if (is_case("pass2_changed") && sector_reads==513U) { values[0]^=1U; }
    sector_bytes+=count*4U;
    if ((is_case("read_budget") && sector_reads==1U) || (is_case("last_read_budget") && sector_reads==1024U)) { tick+=ATE_DUMP_BUDGET_MS; }
    return SWD_OK;
}
void App_SwdTestGetReport(SwdTestReport *report)
{
    memset(report,0,sizeof(*report));
    report->pending_restore=is_case("pending_ram");report->pending_control=is_case("pending_control");
    report->pending_registers=is_case("pending_core");report->pending_flash=is_case("pending_flash");
    report->pending_flash_controller=is_case("pending_controller");
}
uint32_t HAL_GetTick(void) { return tick; }
HAL_StatusTypeDef BSP_UartPrintf(const char *format,...)
{
    char line[ATE_LOG_BUFFER_SIZE];int length;va_list args;
    va_start(args,format);length=vsnprintf(line,sizeof(line),format,args);va_end(args);
    assert(length>1 && (size_t)length<sizeof(line));
    assert(line[length-2]=='\r' && line[length-1]=='\n');
    if ((uint32_t)length>max_line) { max_line=(uint32_t)length; }
    if (is_case("preflight_budget") && strstr(line,"DUMP PREFLIGHT")!=NULL) { tick+=ATE_DUMP_BUDGET_MS; }
    if (is_case("last_log_budget") && strstr(line,"DUMP DATA")!=NULL && sector_reads==1024U) { tick+=ATE_DUMP_BUDGET_MS; }
    if (log_injected==0U &&
        ((is_case("log_begin") && strstr(line,"DUMP BEGIN")!=NULL) ||
         (is_case("log_preflight") && strstr(line,"DUMP PREFLIGHT")!=NULL) ||
         (is_case("log_uid") && strstr(line,"DUMP UID")!=NULL) ||
         (is_case("log_data") && strstr(line,"DUMP DATA")!=NULL) ||
         (is_case("log_pass_end") && strstr(line,"DUMP PASS_END")!=NULL) ||
         (is_case("log_crc") && strstr(line,"DUMP CRC")!=NULL) ||
         (is_case("log_postcheck") && strstr(line,"DUMP POSTCHECK")!=NULL) ||
         (is_case("log_stats") && strstr(line,"DUMP STATS")!=NULL) ||
         (is_case("log_end") && strstr(line,"DUMP END")!=NULL)))
    {
        log_injected=1U;return HAL_ERROR;
    }
    if (capture!=NULL) { assert(fwrite(line,1U,(size_t)length,capture)==(size_t)length); }
    return HAL_OK;
}
int main(int argc,char **argv)
{
    FILE *file;uint32_t i;FlashBackupResult result;FlashBackupReport report;
    assert(argc==3 || argc==4);testcase=argv[1];
    file=fopen(argv[2],"rb");assert(file!=NULL);
    assert(fread(fixture,1U,ATE_TARGET_IMAGE_BYTES,file)==ATE_TARGET_IMAGE_BYTES);assert(fgetc(file)==EOF);fclose(file);
    for (i=0U;i<ATE_FLASH_TEST_BYTES;++i) { sector[i]=(uint8_t)(i*37U+(i>>8U)); }
    sector[0]=0xBDU;
    if (is_case("blank")) { memset(sector,0xFF,sizeof(sector)); }
    if (argc==4) { capture=fopen(argv[3],"wb");assert(capture!=NULL); }
    if (is_case("tick_wrap")) { tick=0xFFFFFFF0U; }
    result=App_FlashBackupRun();App_FlashBackupGetReport(&report);
    assert(report.result==result && inits==closes);
    assert(report.bytes[0]<=ATE_FLASH_TEST_BYTES && report.bytes[1]<=ATE_FLASH_TEST_BYTES);
    if (is_case("normal") || is_case("blank") || is_case("repeat") || is_case("tick_wrap"))
    {
        assert(result==FLASH_BACKUP_PASS && report.status==SWD_OK);
        assert(inits==3U && sector_reads==1024U && report.completed_passes==2U);
        assert(report.bytes[0]==ATE_FLASH_TEST_BYTES && report.bytes[1]==ATE_FLASH_TEST_BYTES);
        assert(report.crc[0]==report.crc[1] && report.elapsed_ms<ATE_DUMP_BUDGET_MS);
        /* 会话号增长至10位时，最长数据行也必须容纳于现有192字节缓冲。 */
        assert(max_line+9U<ATE_LOG_BUFFER_SIZE);
        if (is_case("repeat"))
        {
            inits=closes=connects=reads=sector_reads=sector_bytes=image_bytes=0U;
            assert(App_FlashBackupRun()==FLASH_BACKUP_PASS);App_FlashBackupGetReport(&report);assert(report.session==2U);
        }
    }
    else if (strncmp(testcase,"pending_",8U)==0)
    {
        assert(result==FLASH_BACKUP_REFUSED && inits==0U && sector_reads==0U);
    }
    else if (strncmp(testcase,"log_",4U)==0)
    {
        assert(result==FLASH_BACKUP_LOG_FAILED && log_injected!=0U);
    }
    else
    {
        assert(result==FLASH_BACKUP_FAILED);
        if (is_case("preflight_bad_image") || is_case("preflight_budget")) { assert(inits==1U && sector_reads==0U); }
        else if (is_case("postcheck_bad_image")) { assert(inits==3U && sector_reads==1024U); }
        else if (is_case("pass2_changed")) { assert(report.status==SWD_VERIFY_MISMATCH && sector_reads==1024U); }
        else if (is_case("read_fail")) { assert(report.bytes[0]==64U && report.status==SWD_FAULT); }
        else if (is_case("last_read_fail")) { assert(report.bytes[1]==ATE_FLASH_TEST_BYTES-ATE_DUMP_BLOCK_BYTES); }
        else if (is_case("read_budget") || is_case("last_read_budget") || is_case("last_log_budget")) { assert(report.status==SWD_STATE_TIMEOUT); }
    }
    if (capture!=NULL) { fclose(capture); }
    printf("flash_backup %s PASS (max_line=%lu)\n",testcase,(unsigned long)max_line);
    return 0;
}
