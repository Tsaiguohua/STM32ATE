#include "app_report_read.h"
#include "app_report_list.h"
#include "app_report_list_const64_profile.h"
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
static AppReportList s_list_work,s_list_last;
static const char *s_list_result="NOT_RUN";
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
    JobGuard job;FRESULT fs;UINT got;uint32_t offset=0U,selected_slot=0U,expected_bytes=0U;uint8_t pass=0U,selected;
    App_RuntimeSnapshot(&job);s_result="REFUSED";
    if (job.command!='e' || job.state!=JOB_RUNNING || job.blocks || App_DeployPending()) {return 0U;}
    memset(&s_work,0,sizeof(s_work));s_work.job_id=job.id;s_started=HAL_GetTick();s_open=s_media=0U;
    selected=App_RuntimeReportSelection(&selected_slot,&expected_bytes);
    s_stage="START_LOG";
    if (BSP_UartPrintf("[HOST_A] HISTORY START id=%lu mode=READ_ONLY selection=%s; no card writes or B access\r\n",(unsigned long)job.id,selected ? "BOUND_SLOT" : "HIGHEST_SLOT")!=HAL_OK)
    {s_result="LOG_FAIL";goto done;}
    s_result="TEST_FAIL";s_stage="CARD_INIT";s_media=1U;
    if (BSP_TfInit()!=HAL_OK) {goto done;}BSP_TfAllowWrite(0U);
    s_stage="MOUNT";fs=f_mount(&s_fs,"0:",1U);error(fs);if (fs!=FR_OK) {goto done;}
    s_stage="FS_TYPE";if (s_fs.fs_type!=FS_FAT16 && s_fs.fs_type!=FS_FAT32) {goto done;}
    if (selected)
    {
        FILINFO info;s_stage="SELECTED_STAT";
        if (selected_slot>=APP_REPORT_LIST_SLOTS) {s_result="REFUSED";goto done;}
        s_work.slot=selected_slot;
        (void)snprintf(s_work.path,sizeof(s_work.path),"0:/RPT%05lu.TXT",(unsigned long)selected_slot);
        fs=f_stat(s_work.path,&info);error(fs);if (fs!=FR_OK) {goto done;}
        if (info.fattrib&AM_DIR) {s_stage="REPORT_IS_DIR";s_result="REFUSED";goto done;}
        if ((uint32_t)info.fsize!=expected_bytes) {s_stage="REPORT_CHANGED";s_result="REFUSED";goto done;}
    }
    else if (!find_highest()) {goto done;}
    s_stage="OWNER";if (!owned()) {s_result="REFUSED";goto done;}
    s_stage="OPEN";fs=f_open(&s_file,s_work.path,FA_READ);error(fs);if (fs!=FR_OK) {goto done;}s_open=1U;
    s_stage="LENGTH";s_work.bytes=(uint32_t)f_size(&s_file);
    if (!s_work.bytes || s_work.bytes>=sizeof(s_body)) {goto done;}
    if (selected && s_work.bytes!=expected_bytes) {s_stage="REPORT_CHANGED";s_result="REFUSED";goto done;}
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

/* The single job task owns the same FATFS/FIL/body storage for scan and read. */
uint8_t App_ReportListRun(void)
{
    JobGuard job;FILINFO info;FRESULT fs;uint32_t n;uint8_t pass=0U;
    char path[20];const char *stage="START_LOG";
    App_RuntimeSnapshot(&job);s_list_result="REFUSED";
    if (job.command!='y' || job.state!=JOB_RUNNING || job.blocks || App_DeployPending()) {return 0U;}
    memset(&s_list_work,0,sizeof(s_list_work));s_list_work.job_id=job.id;s_started=HAL_GetTick();s_media=0U;
    if (BSP_UartPrintf("[HOST_A] REPORT_LIST START id=%lu slots=128 order=DESC mode=READ_ONLY; no B access\r\n",(unsigned long)job.id)!=HAL_OK)
    {s_list_result="LOG_FAIL";goto done;}
    s_list_result="TEST_FAIL";stage="CARD_INIT";s_media=1U;
    if (BSP_TfInit()!=HAL_OK) {goto done;}BSP_TfAllowWrite(0U);
    stage="MOUNT";fs=f_mount(&s_fs,"0:",1U);s_list_work.fatfs=(uint8_t)fs;if (fs!=FR_OK) {goto done;}
    stage="FS_TYPE";if (s_fs.fs_type!=FS_FAT16 && s_fs.fs_type!=FS_FAT32) {goto done;}
    stage="REPORT_SCAN";
    for (n=APP_REPORT_LIST_SLOTS;n>0U;--n)
    {
        uint32_t slot=n-1U;
        if ((uint32_t)(HAL_GetTick()-s_started)>=APP_REPORT_BUDGET_MS) {stage="BUDGET";goto done;}
        App_RuntimeSnapshot(&job);
        if (job.id!=s_list_work.job_id || job.command!='y' || job.state!=JOB_RUNNING || job.blocks || App_DeployPending())
        {stage="OWNER";s_list_result="REFUSED";goto done;}
        (void)snprintf(path,sizeof(path),"0:/RPT%05lu.TXT",(unsigned long)slot);
        fs=f_stat(path,&info);
        if (fs!=FR_OK && fs!=FR_NO_FILE) {s_list_work.fatfs=(uint8_t)fs;goto done;}
        if (fs==FR_OK)
        {
            s_list_work.present[slot/8U]|=(uint8_t)(1U<<(slot%8U));++s_list_work.count;
            if (info.fattrib&AM_DIR) {s_list_work.directory[slot/8U]|=(uint8_t)(1U<<(slot%8U));}
            s_list_work.size[slot]=(uint16_t)(info.fsize>=APP_REPORT_CAPACITY ? APP_REPORT_CAPACITY : info.fsize);
            if (BSP_UartPrintf("[HOST_A] REPORT_LIST FILE slot=%lu bytes=%lu directory=%u; content not checked\r\n",
                (unsigned long)slot,(unsigned long)info.fsize,(info.fattrib&AM_DIR)!=0U)!=HAL_OK)
            {s_list_result="LOG_FAIL";goto done;}
        }
        App_RuntimeProgress("REPORT_SCAN",APP_REPORT_LIST_SLOTS-n+1U,APP_REPORT_LIST_SLOTS);HAL_Delay(1U);
    }
    pass=1U;s_list_result="PASS";stage="REPORT_LIST_DONE";
done:
    if (s_media)
    {
        s_list_work.sd_error=BSP_TfError();BSP_TfAllowWrite(0U);(void)f_mount(NULL,"0:",0U);BSP_TfClose();s_media=0U;
    }
    if (s_list_work.sd_error) {pass=0U;if (!strcmp(s_list_result,"PASS")) {s_list_result="TEST_FAIL";}}
    s_list_work.elapsed_ms=(uint32_t)(HAL_GetTick()-s_started);
    if (BSP_UartPrintf("[HOST_A] REPORT_LIST summary result=%s stage=%s count=%u fatfs=%u sd_error=%08lX elapsed_ms=%lu; no writes or B access\r\n",
        s_list_result,stage,s_list_work.count,s_list_work.fatfs,(unsigned long)s_list_work.sd_error,(unsigned long)s_list_work.elapsed_ms)!=HAL_OK)
    {s_list_result="LOG_FAIL";pass=0U;}
    copy(s_list_work.result,sizeof(s_list_work.result),s_list_result);copy(s_list_work.stage,sizeof(s_list_work.stage),stage);s_list_work.valid=1U;
    taskENTER_CRITICAL();s_list_last=s_list_work;taskEXIT_CRITICAL();App_RuntimeResultHint('H',stage);return pass;
}
const char *App_ReportListResult(void) {return s_list_result;}
void App_ReportListSnapshot(AppReportList *report)
{if (!report) {return;}taskENTER_CRITICAL();*report=s_list_last;taskEXIT_CRITICAL();}
void App_ReportListPrintLast(void)
{
    AppReportList report;App_ReportListSnapshot(&report);
    (void)BSP_UartPrintf("[HOST_A] REPORT_LIST LAST id=%lu result=%s stage=%s count=%u; directory only, no current B test\r\n",
        (unsigned long)report.job_id,report.valid ? report.result : "NOT_RUN",report.valid ? report.stage : "READY",report.count);
}
