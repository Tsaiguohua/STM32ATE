#include "app_report_read.h"
#include "app_report.h"
#include "app_host_runtime.h"
#include "bsp_tf.h"
#include "bsp_uart.h"
#include "ff.h"
#include <assert.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static FILE *disk;
static const char *mode;
static uint32_t tick,depth,blocks,sd_error,reads,inits;
static uint8_t ready,faulted,log_failed;
static char output[20000];
uint32_t HAL_GetTick(void) {return tick;}
void HAL_Delay(uint32_t n) {assert(!depth);tick+=n;}
void Mock_Enter(void) {++depth;}
void Mock_Exit(void) {assert(depth);--depth;}
void App_RuntimeSnapshot(JobGuard *out)
{
    memset(out,0,sizeof(*out));out->id=1U;out->command='e';out->state=JOB_RUNNING;
    if (!strcmp(mode,"wrong_owner")) {out->command='o';}
    if (!strcmp(mode,"blocked")) {out->blocks=JOB_BLOCK_FILE;}
    if (!strcmp(mode,"owner_change") && inits) {out->id=7U;}
}
uint8_t App_DeployPending(void) {return !strcmp(mode,"pending");}
void App_RuntimeResultHint(uint8_t source,const char *stage) {assert(!depth && source=='H' && stage);}
void App_RuntimeProgress(const char *phase,uint32_t n,uint32_t total)
{
    assert(!depth && n<=total);
    if (!strcmp(mode,"budget") && !strcmp(phase,"REPORT_SCAN")) {tick+=APP_REPORT_BUDGET_MS;}
}
HAL_StatusTypeDef BSP_UartPrintf(const char *format,...)
{
    char row[192];int n;va_list ap;assert(!depth);va_start(ap,format);n=vsnprintf(row,sizeof(row),format,ap);va_end(ap);
    assert(n>=0 && n<(int)sizeof(row));assert(strlen(output)+(size_t)n<sizeof(output));strcat(output,row);
    if (!log_failed && ((!strcmp(mode,"log_start") && strstr(row,"HISTORY START")) ||
        (!strcmp(mode,"log_body") && strstr(row,"check_result=")) ||
        (!strcmp(mode,"log_summary") && strstr(row,"HISTORY summary")))) {log_failed=1U;return HAL_ERROR;}
    return HAL_OK;
}
HAL_StatusTypeDef BSP_TfInit(void)
{assert(!depth);++inits;ready=0U;sd_error=0U;if (!strcmp(mode,"no_card")) {sd_error=4U;return HAL_ERROR;}ready=1U;return HAL_OK;}
void BSP_TfClose(void) {assert(!depth);ready=0U;}
void BSP_TfAllowWrite(uint8_t yes) {assert(!depth && !yes);}
uint8_t BSP_TfReady(void) {return ready;}
uint8_t BSP_TfWriteAllowed(void) {return 0U;}
uint32_t BSP_TfBlocks(void) {return blocks;}
uint32_t BSP_TfError(void) {return sd_error;}
HAL_StatusTypeDef BSP_TfRead(uint8_t *out,uint32_t sector,uint32_t count)
{
    assert(!depth && ready && sector<blocks && count<=blocks-sector);++reads;
    assert(!fseek(disk,(long)(sector*512U),SEEK_SET));return fread(out,512U,count,disk)==count ? HAL_OK : HAL_ERROR;
}
HAL_StatusTypeDef BSP_TfWrite(const uint8_t *in,uint32_t sector,uint32_t count)
{(void)in;(void)sector;(void)count;assert(!"history must never write media");return HAL_ERROR;}
FRESULT __real_f_read(FIL *file,void *out,UINT request,UINT *got);
FRESULT __real_f_close(FIL *file);
FRESULT __real_f_stat(const char *path,FILINFO *info);
FRESULT __real_f_open(FIL *file,const char *path,BYTE flags);
FRESULT __wrap_f_read(FIL *file,void *out,UINT request,UINT *got)
{
    FRESULT fs;
    if (!strcmp(mode,"read_fail") && !faulted) {faulted=1U;return FR_DISK_ERR;}
    fs=__real_f_read(file,out,request,got);
    if (!strcmp(mode,"short_read") && !faulted && *got) {faulted=1U;--*got;}
    return fs;
}
FRESULT __wrap_f_close(FIL *file)
{if (!strcmp(mode,"close_fail") && !faulted) {faulted=1U;return FR_DISK_ERR;}return __real_f_close(file);}
FRESULT __wrap_f_stat(const char *path,FILINFO *info)
{if (!strcmp(mode,"stat_fail") && !faulted) {faulted=1U;return FR_DISK_ERR;}return __real_f_stat(path,info);}
FRESULT __wrap_f_open(FIL *file,const char *path,BYTE flags)
{
    assert(flags==FA_READ);
    if (!strcmp(mode,"open_fail") && !faulted) {faulted=1U;return FR_NO_FILE;}
    return __real_f_open(file,path,flags);
}
int main(int argc,char **argv)
{
    AppReadReport report;uint8_t pass;long size;uint32_t expected_crc,expected_slot;const char *requested;
    assert(argc==6);mode=requested=argv[2];expected_crc=(uint32_t)strtoul(argv[4],NULL,16);expected_slot=(uint32_t)strtoul(argv[5],NULL,10);
    disk=fopen(argv[1],"rb");assert(disk && !fseek(disk,0,SEEK_END));size=ftell(disk);assert(size>0 && size%512==0);blocks=(uint32_t)(size/512);
    if (!strcmp(mode,"tick_wrap")) {tick=0xFFFFFFF0U;}
    App_ReportReadSnapshot(NULL);App_ReportReadPrintLast();assert(strstr(output,"NOT_RUN"));output[0]=0;
    pass=App_ReportReadRun();App_ReportReadSnapshot(&report);assert(!ready && !depth);
    if (!strcmp(argv[3],"PASS"))
    {
        assert(pass && report.valid && report.read_complete && report.format_ok && !strcmp(report.result,"PASS"));
        assert(report.job_id==1U && report.slot==expected_slot && report.crc==expected_crc && !report.fatfs && !report.close && !report.sd_error);
        assert(strstr(output,"saved history, no current B test") && strstr(output,"HISTORY CONTENT END"));
        if (!strcmp(mode,"tick_wrap")) {assert(tick<1000U);}
        assert(App_ReportReadRun()); /* Repeated explicit read, no new save/check state. */
    }
    else
    {
        assert(!pass && strcmp(App_ReportReadResult(),"PASS"));
        if (report.valid && !strstr(output,argv[3])) {fputs(output,stderr);assert(!"missing failure stage");}
        if (!report.valid) {assert(!reads && !inits);}
        if (!strcmp(mode,"log_start")) {assert(!inits && !reads);}
        if (!strcmp(requested,"read_fail") || !strcmp(requested,"short_read") || !strcmp(requested,"close_fail") ||
            !strcmp(requested,"stat_fail") || !strcmp(requested,"open_fail") || !strcmp(requested,"log_body") ||
            !strcmp(requested,"log_summary") || !strcmp(requested,"budget") || !strcmp(requested,"owner_change"))
        {mode="normal";assert(App_ReportReadRun());}
    }
    App_ReportReadPrintLast();assert(!ready && !depth);assert(!fclose(disk));
    printf("history %s PASS; reads=%lu, no writer/SWD/check/save symbols linked\n",requested,(unsigned long)reads);return 0;
}
