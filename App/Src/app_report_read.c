#include "app_report_read.h"
#include "app_report_view_const64_profile.h"
#include "app_report.h"
#include "app_host_runtime.h"
#include "app_panel.h"
#include "app_deploy.h"
#include "bsp_tf.h"
#include "bsp_uart.h"
#include "crc32_stream.h"
#include "ff.h"
#include "FreeRTOS.h"
#include "task.h"
#include <stdio.h>
#include <string.h>

/* A history read is independent of this boot's checks/save snapshots. */
static FATFS s_fs;
static FIL s_file;
static AppReadReport s_work,s_last;
static char s_body[APP_REPORT_CAPACITY];
static uint32_t s_started;
static uint8_t s_open,s_media;
static const char *s_result="NOT_RUN",*s_stage="READY";
static void copy(char *out,uint32_t size,const char *text)
{uint32_t n=0U;while (n+1U<size && text[n]) {out[n]=text[n];++n;}out[n]=0;}
static void error(FRESULT fs)
{if (!s_work.fatfs && fs!=FR_OK) {s_work.fatfs=(uint8_t)fs;}}
static uint8_t owned(void)
{
    JobGuard job;App_RuntimeSnapshot(&job);
    return job.id==s_work.job_id && job.command=='e' && job.state==JOB_RUNNING && !job.blocks && !App_DeployPending();
}
static uint8_t budget(void)
{
    if ((uint32_t)(HAL_GetTick()-s_started)>=APP_REPORT_BUDGET_MS) {s_stage="BUDGET";return 0U;}
    return 1U;
}
static uint8_t close_file(void)
{
    FRESULT fs;if (!s_open) {return 1U;}fs=f_close(&s_file);error(fs);
    if (fs!=FR_OK) {if (!s_work.close) {s_work.close=(uint8_t)fs;}return 0U;}s_open=0U;return 1U;
}
static void release(void)
{
    if (!s_media) {return;}
    if (!s_work.sd_error) {s_work.sd_error=BSP_TfError();}
    BSP_TfAllowWrite(0U);(void)f_mount(NULL,"0:",0U);BSP_TfClose();s_media=0U;
}
static uint8_t find_highest(void)
{
    FRESULT fs;FILINFO info;uint32_t n;
    s_stage="FIND_REPORT";
    for (n=APP_REPORT_SLOTS;n>0U;--n)
    {
        if (!budget()) {return 0U;}
        (void)snprintf(s_work.path,sizeof(s_work.path),"0:/RPT%05lu.TXT",(unsigned long)(n-1U));
        fs=f_stat(s_work.path,&info);
        if (fs==FR_OK)
        {
            s_work.slot=n-1U;
            if (info.fattrib&AM_DIR) {s_stage="REPORT_IS_DIR";s_result="REFUSED";return 0U;}
            return 1U;
        }
        if (fs!=FR_NO_FILE) {error(fs);return 0U;}
        App_RuntimeProgress("REPORT_SCAN",APP_REPORT_SLOTS-n+1U,APP_REPORT_SLOTS);HAL_Delay(1U);
    }
    s_work.path[0]=0;s_stage="NO_REPORT_FILE";s_result="REFUSED";return 0U;
}
static uint8_t decimal(const char *text,uint32_t *out)
{
    uint32_t value=0U,n=0U,digit;
    if (!text[0]) {return 0U;}
    while (text[n])
    {
        if (text[n]<'0' || text[n]>'9') {return 0U;}
        digit=(uint32_t)(text[n]-'0');if (value>(0xFFFFFFFFU-digit)/10U) {return 0U;}
        value=value*10U+digit;++n;
    }
    *out=value;return 1U;
}
static uint8_t hex8(const char *text,uint32_t *out)
{
    uint32_t n,value=0U,digit;
    if (strlen(text)!=8U) {return 0U;}
    for (n=0U;n<8U;++n)
    {
        char c=text[n];
        if (c>='0' && c<='9') {digit=(uint32_t)(c-'0');}
        else if (c>='A' && c<='F') {digit=(uint32_t)(c-'A'+10);}
        else if (c>='a' && c<='f') {digit=(uint32_t)(c-'a'+10);}
        else {return 0U;}
        value=(value<<4U)|digit;
    }
    *out=value;return 1U;
}
static uint8_t line_value(const char *key,char *out,uint32_t size,uint32_t *position)
{
    uint32_t k=(uint32_t)strlen(key),p=*position,n=0U;
    if (p>s_work.bytes || s_work.bytes-p<k+3U || memcmp(s_body+p,key,k) || s_body[p+k]!='=') {return 0U;}
    p+=k+1U;
    while (p<s_work.bytes && s_body[p]!='\r')
    {
        uint8_t c=(uint8_t)s_body[p];
        if (c<32U || c>126U || n+1U>=size) {return 0U;}
        out[n++]=(char)c;++p;
    }
    if (p+1U>=s_work.bytes || s_body[p]!='\r' || s_body[p+1U]!='\n') {return 0U;}
    out[n]=0;*position=p+2U;return 1U;
}
static uint8_t result_name(const char *text)
{return !strcmp(text,"PASS") || !strcmp(text,"TEST_FAIL") || !strcmp(text,"REFUSED") || !strcmp(text,"LOG_FAIL") || !strcmp(text,"NOT_RUN") || !strcmp(text,"REPORT_ERROR") || !strcmp(text,"UNKNOWN");}
static uint8_t format_valid(void)
{
    static const char *const keys[]={"format","host_firmware","save_job_id","check_job_id","save_uptime_ms",
        "target_expected_uid","source_name","source_revision","source_manual","check_result","check_stage","passed",
        "tf_result","b_result","tf_ms","b_ms","check_ms","image_bytes","image_crc","image_complete","counter_before","counter_after"};
    char value[64],part[9];uint32_t p=0U,n,num=0U,k;uint8_t passed=0U,tf_ok=0U,b_ok=0U,complete=0U;
    for (n=0U;n<sizeof(keys)/sizeof(keys[0]);++n)
    {
        if (!line_value(keys[n],value,sizeof(value),&p)) {return 0U;}
        if (n==0U) {if (strcmp(value,"STM32ATE_REPORT_V1")) {return 0U;}}
        else if (n==1U) {if (!value[0] || strlen(value)>=sizeof(s_work.saved_firmware)) {return 0U;}copy(s_work.saved_firmware,sizeof(s_work.saved_firmware),value);}
        else if (n==5U)
        {
            if (strlen(value)!=26U || value[8]!='-' || value[17]!='-') {return 0U;}
            for (k=0U;k<3U;++k) {memcpy(part,value+k*9U,8U);part[8]=0;if (!hex8(part,&num)) {return 0U;}}
        }
        else if (n==6U) {if (value[0] && !App_SelectedFileNameValid(value)) {return 0U;}}
        else if (n==9U)
        {if (!result_name(value) || strlen(value)>=sizeof(s_work.saved_result)) {return 0U;}copy(s_work.saved_result,sizeof(s_work.saved_result),value);}
        else if (n==10U) {if (!value[0] || strlen(value)>=24U) {return 0U;}}
        else if (n==11U)
        {if (strlen(value)!=3U || value[0]<'0' || value[0]>'2' || strcmp(value+1U,"/2")) {return 0U;}passed=(uint8_t)(value[0]-'0');}
        else if (n==12U || n==13U)
        {if (!result_name(value)) {return 0U;}if (n==12U) {tf_ok=!strcmp(value,"PASS");}else {b_ok=!strcmp(value,"PASS");}}
        else if (n==18U) {if (!hex8(value,&s_work.image_crc)) {return 0U;}}
        else
        {
            if (!decimal(value,&num)) {return 0U;}
            if ((n==8U || n==19U) && num>1U) {return 0U;}
            if (n==2U) {s_work.save_id=num;}else if (n==3U) {s_work.check_id=num;}
            else if (n==17U) {s_work.image_bytes=num;}else if (n==19U) {complete=(uint8_t)num;}
        }
    }
    if (p!=s_work.bytes) {return 0U;}
    if (!strcmp(s_work.saved_result,"PASS") && (passed!=2U || !tf_ok || !b_ok || !complete)) {return 0U;}
    return 1U;
}
static uint8_t print_body(void)
{
    uint32_t start=0U,end;
    if (BSP_UartPrintf("[HOST_A] HISTORY CONTENT BEGIN path=%s; saved history, no current B test\r\n",s_work.path)!=HAL_OK) {return 0U;}
    while (start<s_work.bytes)
    {
        end=start;while (end<s_work.bytes && s_body[end]!='\n') {++end;}if (end<s_work.bytes) {++end;}
        if (end-start>=ATE_LOG_BUFFER_SIZE || BSP_UartPrintf("%.*s",(int)(end-start),s_body+start)!=HAL_OK) {return 0U;}start=end;
    }
    return BSP_UartPrintf("[HOST_A] HISTORY CONTENT END\r\n")==HAL_OK;
}
uint8_t App_ReportReadRun(void)
{
    JobGuard job;FRESULT fs;UINT got;uint32_t offset=0U;uint8_t pass=0U;
    App_RuntimeSnapshot(&job);s_result="REFUSED";
    if (job.command!='e' || job.state!=JOB_RUNNING || job.blocks || App_DeployPending()) {return 0U;}
    memset(&s_work,0,sizeof(s_work));s_work.job_id=job.id;s_started=HAL_GetTick();s_open=s_media=0U;
    s_stage="START_LOG";
    if (BSP_UartPrintf("[HOST_A] HISTORY START id=%lu mode=READ_ONLY selection=HIGHEST_SLOT; no card writes or B access\r\n",(unsigned long)job.id)!=HAL_OK)
    {s_result="LOG_FAIL";goto done;}
    s_result="TEST_FAIL";s_stage="CARD_INIT";s_media=1U;
    if (BSP_TfInit()!=HAL_OK) {goto done;}BSP_TfAllowWrite(0U);
    s_stage="MOUNT";fs=f_mount(&s_fs,"0:",1U);error(fs);if (fs!=FR_OK) {goto done;}
    s_stage="FS_TYPE";if (s_fs.fs_type!=FS_FAT16 && s_fs.fs_type!=FS_FAT32) {goto done;}
    if (!find_highest()) {goto done;}
    s_stage="OWNER";if (!owned()) {s_result="REFUSED";goto done;}
    s_stage="OPEN";fs=f_open(&s_file,s_work.path,FA_READ);error(fs);if (fs!=FR_OK) {goto done;}s_open=1U;
    s_stage="LENGTH";s_work.bytes=(uint32_t)f_size(&s_file);
    if (!s_work.bytes || s_work.bytes>=sizeof(s_body)) {goto done;}
    s_stage="REPORT_READ";
    while (offset<s_work.bytes)
    {
        UINT request=(UINT)(s_work.bytes-offset>128U ? 128U : s_work.bytes-offset);
        if (!budget()) {goto done;}
        got=0U;fs=f_read(&s_file,s_body+offset,request,&got);error(fs);
        if (fs!=FR_OK || got!=request) {goto done;}
        s_work.crc=Crc32_IeeeExtend(s_work.crc,(const uint8_t *)s_body+offset,got);offset+=got;
        App_RuntimeProgress("REPORT_READ",offset,s_work.bytes);HAL_Delay(1U);
    }
    s_work.read_complete=1U;s_body[s_work.bytes]=0;s_stage="CLOSE";
    if (!close_file()) {goto done;}release();
    s_stage="REPORT_FORMAT";if (!format_valid()) {goto done;}s_work.format_ok=1U;
    s_stage="PRINT_HISTORY";if (!print_body()) {s_result="LOG_FAIL";goto done;}
    s_result="PASS";s_stage="HISTORY_DONE";pass=1U;
done:
    if (!close_file()) {pass=0U;}release();s_work.elapsed_ms=(uint32_t)(HAL_GetTick()-s_started);
    if (s_work.close || s_work.sd_error) {pass=0U;if (!strcmp(s_result,"PASS")) {s_result="TEST_FAIL";}}
    if (BSP_UartPrintf("[HOST_A] HISTORY summary result=%s stage=%s path=%s bytes=%lu crc=%08lX complete=%u format=%u\r\n",
        s_result,s_stage,s_work.path[0] ? s_work.path : "NONE",(unsigned long)s_work.bytes,(unsigned long)s_work.crc,
        s_work.read_complete,s_work.format_ok)!=HAL_OK) {s_result="LOG_FAIL";pass=0U;}
    if (BSP_UartPrintf("[HOST_A] HISTORY media fatfs=%u close=%u sd_error=%08lX elapsed_ms=%lu; no current B test\r\n",
        s_work.fatfs,s_work.close,(unsigned long)s_work.sd_error,(unsigned long)s_work.elapsed_ms)!=HAL_OK) {s_result="LOG_FAIL";pass=0U;}
    copy(s_work.result,sizeof(s_work.result),s_result);copy(s_work.stage,sizeof(s_work.stage),s_stage);s_work.valid=1U;
    taskENTER_CRITICAL();s_last=s_work;taskEXIT_CRITICAL();App_RuntimeResultHint('H',s_stage);return pass;
}
const char *App_ReportReadResult(void) {return s_result;}
void App_ReportReadSnapshot(AppReadReport *report)
{if (report==NULL) {return;}taskENTER_CRITICAL();*report=s_last;taskEXIT_CRITICAL();}
void App_ReportReadPrintLast(void)
{
    AppReadReport report;App_ReportReadSnapshot(&report);
    (void)BSP_UartPrintf("[HOST_A] HISTORY LAST id=%lu result=%s stage=%s path=%s bytes=%lu crc=%08lX complete=%u\r\n",
        (unsigned long)report.job_id,report.valid ? report.result : "NOT_RUN",report.valid ? report.stage : "READY",
        report.path[0] ? report.path : "NONE",(unsigned long)report.bytes,(unsigned long)report.crc,report.read_complete);
    (void)BSP_UartPrintf("[HOST_A] HISTORY STORED save_id=%lu check_id=%lu result=%s firmware=%s; historical only\r\n",
        (unsigned long)report.save_id,(unsigned long)report.check_id,report.format_ok ? report.saved_result : "UNKNOWN",
        report.format_ok ? report.saved_firmware : "UNKNOWN");
}
