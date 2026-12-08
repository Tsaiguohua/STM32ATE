#include "app_report.h"
#include "app_checks.h"
#include "app_host_runtime.h"
#include "bsp_tf.h"
#include "bsp_uart.h"
#include "crc32_stream.h"
#include "ff.h"
#include <assert.h>
#include <stdio.h>
#include <stdarg.h>
#include <string.h>

static FILE *disk;
static const char *mode,*phase="INIT";
static uint32_t tick,blocks,sd_error,writes,reads,inits,depth,job_id=2U;
static uint8_t ready,allow,faulted,log_failed;
static AppChecksReport checks,original;
static char output[24000];
uint32_t HAL_GetTick(void) {return tick;}
void HAL_Delay(uint32_t n) {assert(!depth);tick+=n;}
void Mock_Enter(void) {++depth;}
void Mock_Exit(void) {assert(depth);--depth;}
void App_ChecksSnapshot(AppChecksReport *out) {*out=checks;}
void App_RuntimeSnapshot(JobGuard *out)
{
    memset(out,0,sizeof(*out));out->command='o';out->id=job_id;out->state=JOB_RUNNING;
    if (!strcmp(mode,"wrong_owner")) {out->command='v';}
    if (!strcmp(mode,"blocked")) {out->blocks=JOB_BLOCK_FILE;}
    if (!strcmp(mode,"owner_change") && inits) {out->id=99U;}
}
uint8_t App_DeployPending(void) {return !strcmp(mode,"pending");}
void App_RuntimeResultHint(uint8_t source,const char *stage) {assert(source=='R' && stage && !depth);}
void App_RuntimeProgress(const char *p,uint32_t n,uint32_t total)
{assert(!depth && n<=total);phase=p;if (!strcmp(mode,"budget") && !strcmp(p,"REPORT_WRITE")) {tick+=APP_REPORT_BUDGET_MS;}}
HAL_StatusTypeDef BSP_UartPrintf(const char *format,...)
{
    char row[192];int n;va_list args;assert(!depth);
    va_start(args,format);n=vsnprintf(row,sizeof(row),format,args);va_end(args);
    assert(n>=0 && n<(int)sizeof(row));assert(strlen(output)+(size_t)n<sizeof(output));strcat(output,row);
    if (!log_failed &&
        ((!strcmp(mode,"log_start") && strstr(row,"REPORT START")) ||
         (!strcmp(mode,"log_before") && strstr(row,"REPORT NEW")) ||
         (!strcmp(mode,"log_temp") && strstr(row,"phase=REPORT_TEMP_READ")) ||
         (!strcmp(mode,"log_body") && strstr(row,"check_result=")) ||
         (!strcmp(mode,"log_summary") && strstr(row,"REPORT summary"))))
    {log_failed=1U;return HAL_ERROR;}
    return HAL_OK;
}
HAL_StatusTypeDef BSP_TfInit(void)
{
    assert(!depth);++inits;sd_error=0U;ready=allow=0U;
    if (!strcmp(mode,"no_card") || (!strcmp(mode,"remount_fail") && inits==2U)) {sd_error=4U;return HAL_ERROR;}
    ready=1U;return HAL_OK;
}
void BSP_TfClose(void) {assert(!depth);ready=allow=0U;}
void BSP_TfAllowWrite(uint8_t yes) {assert(!depth);allow=ready && yes;}
uint8_t BSP_TfReady(void) {return ready;}
uint8_t BSP_TfWriteAllowed(void) {return allow;}
uint32_t BSP_TfBlocks(void) {return blocks;}
uint32_t BSP_TfError(void) {return sd_error;}
HAL_StatusTypeDef BSP_TfRead(uint8_t *out,uint32_t sector,uint32_t count)
{
    assert(!depth && ready && sector<blocks && count<=blocks-sector);++reads;
    assert(!fseek(disk,(long)(sector*512U),SEEK_SET));return fread(out,512U,count,disk)==count ? HAL_OK : HAL_ERROR;
}
HAL_StatusTypeDef BSP_TfWrite(const uint8_t *in,uint32_t sector,uint32_t count)
{
    assert(!depth && ready && allow && sector<blocks && count<=blocks-sector);
    if (!strcmp(mode,"write_fail")) {sd_error=8U;return HAL_ERROR;}
    assert(!fseek(disk,(long)(sector*512U),SEEK_SET));assert(fwrite(in,512U,count,disk)==count);assert(!fflush(disk));++writes;return HAL_OK;
}
FRESULT __real_f_sync(FIL *file);
FRESULT __real_f_close(FIL *file);
FRESULT __real_f_read(FIL *file,void *out,UINT n,UINT *got);
FRESULT __real_f_write(FIL *file,const void *in,UINT n,UINT *put);
FRESULT __real_f_rename(const char *old,const char *name);
FRESULT __wrap_f_sync(FIL *file)
{if (!strcmp(mode,"sync_fail") && !faulted) {faulted=1U;return FR_DISK_ERR;}return __real_f_sync(file);}
FRESULT __wrap_f_close(FIL *file)
{
    if (!strcmp(mode,"close_fail") && !faulted && (file->flag&FA_WRITE)) {faulted=1U;return FR_DISK_ERR;}
    return __real_f_close(file);
}
FRESULT __wrap_f_write(FIL *file,const void *in,UINT n,UINT *put)
{
    if (!strcmp(mode,"short_write") && !faulted) {faulted=1U;return __real_f_write(file,in,n-1U,put);}
    return __real_f_write(file,in,n,put);
}
FRESULT __wrap_f_read(FIL *file,void *out,UINT n,UINT *got)
{
    FRESULT fs=__real_f_read(file,out,n,got);
    if (!faulted && fs==FR_OK && *got &&
        ((!strcmp(mode,"temp_corrupt") && !strcmp(phase,"REPORT_TEMP_READ")) ||
         (!strcmp(mode,"final_corrupt") && !strcmp(phase,"REPORT_FINAL_READ"))))
    {((uint8_t *)out)[0]^=1U;faulted=1U;}
    if (!strcmp(mode,"short_read") && !faulted && *got) {--*got;faulted=1U;}
    return fs;
}
FRESULT __wrap_f_rename(const char *old,const char *name)
{
    if (!strcmp(mode,"rename_fail")) {return FR_DISK_ERR;}
    if (!strcmp(mode,"publish_race"))
    {
        FIL file;UINT n;assert(f_open(&file,name,FA_WRITE|FA_CREATE_NEW)==FR_OK);
        assert(f_write(&file,"OTHER OWNER",11U,&n)==FR_OK && n==11U);assert(__real_f_close(&file)==FR_OK);
    }
    return __real_f_rename(old,name);
}
static void observe(const AppSaveReport *report)
{
    FATFS fs;FIL file;UINT got;char text[APP_REPORT_CAPACITY];uint32_t before=writes;
    mode="observe";assert(BSP_TfInit()==HAL_OK);assert(f_mount(&fs,"0:",1U)==FR_OK);
    assert(f_open(&file,report->path,FA_READ)==FR_OK);assert(f_size(&file)==report->bytes);
    assert(f_read(&file,text,sizeof(text)-1U,&got)==FR_OK && got==report->bytes);text[got]=0;
    assert(Crc32_IeeeExtend(0U,(const uint8_t *)text,got)==report->crc);
    assert(strstr(text,"check_job_id=1\r\n") && strstr(text,"source_name=TARGET.BIN\r\n"));
    assert(strstr(text,"target_expected_uid=0048003A-31335118-36343937\r\n"));
    assert(strstr(text,"host_firmware=0.12.1-RVIEW-C64\r\n"));
    assert(strstr(text,"save_job_id=2\r\n") && strstr(text,"format=STM32ATE_REPORT_V1\r\n"));
    assert(f_close(&file)==FR_OK);(void)f_mount(NULL,"0:",0U);BSP_TfClose();assert(writes==before);
}
int main(int argc,char **argv)
{
    AppSaveReport report,first;long size;uint8_t pass;const char *requested;
    assert(argc==5);mode=requested=argv[2];disk=fopen(argv[1],"r+b");assert(disk);
    assert(!fseek(disk,0,SEEK_END));size=ftell(disk);assert(size>0 && size%512==0);blocks=(uint32_t)(size/512);
    checks.valid=1U;checks.job_id=1U;checks.revision=1U;checks.passed=2U;checks.tf_ms=361U;checks.image_ms=12353U;
    checks.elapsed_ms=12729U;checks.image_bytes=21692U;checks.image_crc=0xEDF71F2FU;checks.image_complete=1U;
    checks.counter_before=65746622U;checks.counter_after=83171128U;
    strcpy(checks.name,"TARGET.BIN");strcpy(checks.result,"PASS");strcpy(checks.stage,"CHECKS_DONE");
    strcpy(checks.tf_result,"PASS");strcpy(checks.image_result,"PASS");
    if (!strcmp(mode,"no_report")) {checks.valid=0U;}
    if (!strcmp(mode,"bad_string")) {memset(checks.name,'X',sizeof(checks.name));}
    if (!strcmp(mode,"injection")) {strcpy(checks.stage,"x\r\npass=2/2");}
    if (!strcmp(mode,"failed_checks"))
    {checks.passed=0U;strcpy(checks.result,"TEST_FAIL");strcpy(checks.stage,"TF_CHECK");strcpy(checks.tf_result,"TEST_FAIL");strcpy(checks.image_result,"NOT_RUN");}
    if (!strcmp(mode,"tick_wrap")) {tick=0xFFFFFFFCU;}
    original=checks;App_ReportSnapshot(NULL);pass=App_ReportRun();App_ReportSnapshot(&report);
    if (!strcmp(mode,"tick_wrap")) {assert(tick<100U);}
    assert(!ready && !allow && !depth && !memcmp(&checks,&original,sizeof(checks)));
    if (!strcmp(argv[3],"PASS"))
    {assert(pass && report.valid && report.verified && report.temp_verified && report.published && !report.temp_may_remain && !strcmp(report.result,"PASS"));observe(&report);}
    else {assert(!pass);if (report.valid) {if (!strstr(output,argv[3])) {fputs(output,stderr);}assert(strstr(output,argv[3]));assert(strcmp(report.result,"PASS"));}}
    if (!strcmp(argv[4],"ZERO")) {assert(writes==0U);}
    if (!strcmp(argv[4],"WRITE")) {assert(writes>0U);}
    if (pass)
    {
        first=report;mode="normal";++job_id;assert(App_ReportRun());App_ReportSnapshot(&report);
        assert(strcmp(first.path,report.path));job_id=2U;observe(&first);
    }
    else if (report.valid && writes && strcmp(requested,"publish_race") && strcmp(requested,"no_fs") && strcmp(requested,"full") && strcmp(requested,"slots_full"))
    {mode="normal";++job_id;assert(App_ReportRun());App_ReportSnapshot(&report);assert(report.verified && !ready && !allow);}
    App_ReportPrintLast();assert(!fclose(disk));printf("report %s PASS; writes=%lu reads=%lu; no board access\n",requested,(unsigned long)writes,(unsigned long)reads);return 0;
}
