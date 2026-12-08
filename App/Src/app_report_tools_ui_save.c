#include "app_report.h"
#include "app_report_tools_ui_const64_profile.h"
#include "app_checks.h"
#include "app_host_runtime.h"
#include "app_panel.h"
#include "app_deploy.h"
#include "ate_target_identity.h"
#include "bsp_tf.h"
#include "bsp_uart.h"
#include "crc32_stream.h"
#include "ff.h"
#include "FreeRTOS.h"
#include "task.h"
#include <stdio.h>
#include <string.h>

/* Only the job task owns media and work buffers. Readers get a short value copy. */
static FATFS s_fs;
static FIL s_file;
static AppChecksReport s_checks;
static AppSaveReport s_work,s_last;
static char s_body[APP_REPORT_CAPACITY];
static uint8_t s_chunk[256];
static uint32_t s_started;
static uint8_t s_open,s_media;
static const char *s_result="NOT_RUN",*s_stage="READY";

static void copy(char *out,uint32_t size,const char *text)
{uint32_t n=0U;while (n+1U<size && text[n]) {out[n]=text[n];++n;}out[n]=0;}
static void error(FRESULT fs)
{if (!s_work.fatfs && fs!=FR_OK) {s_work.fatfs=(uint8_t)fs;}}
static void release(void)
{
    if (!s_media) {return;}
    if (!s_work.sd_error) {s_work.sd_error=BSP_TfError();}
    BSP_TfAllowWrite(0U);(void)f_mount(NULL,"0:",0U);BSP_TfClose();s_media=0U;
}
static uint8_t owned(void)
{
    JobGuard job;App_RuntimeSnapshot(&job);
    return job.id==s_work.job_id && job.command=='o' && job.state==JOB_RUNNING &&
           !job.blocks && !App_DeployPending();
}
static uint8_t budget(void)
{
    if ((uint32_t)(HAL_GetTick()-s_started)>=APP_REPORT_BUDGET_MS)
    {s_stage="BUDGET";return 0U;}
    return 1U;
}
static uint8_t close_file(void)
{
    FRESULT fs;
    if (!s_open) {return 1U;}
    fs=f_close(&s_file);
    if (fs!=FR_OK) {if (!s_work.close) {s_work.close=(uint8_t)fs;}error(fs);return 0U;}
    s_open=0U;return 1U;
}
static uint8_t mount_media(void)
{
    FRESULT fs;
    if (!budget()) {return 0U;}
    s_stage="CARD_INIT";s_media=1U;
    if (BSP_TfInit()!=HAL_OK) {return 0U;}
    BSP_TfAllowWrite(0U);s_stage="MOUNT";fs=f_mount(&s_fs,"0:",1U);error(fs);
    if (fs!=FR_OK) {return 0U;}
    s_stage="FS_TYPE";return s_fs.fs_type==FS_FAT16 || s_fs.fs_type==FS_FAT32;
}
static uint8_t text_valid(const char *text,uint32_t size)
{
    uint32_t n;
    for (n=0U;n<size;++n)
    {if (!text[n]) {return 1U;}if ((uint8_t)text[n]<32U || (uint8_t)text[n]>126U) {return 0U;}}
    return 0U;
}
static uint8_t serialize(void)
{
    int count;
    if (!s_checks.valid || s_checks.passed>2U || s_checks.manual>1U ||
        !text_valid(s_checks.name,sizeof(s_checks.name)) ||
        !text_valid(s_checks.result,sizeof(s_checks.result)) ||
        !text_valid(s_checks.stage,sizeof(s_checks.stage)) ||
        !text_valid(s_checks.tf_result,sizeof(s_checks.tf_result)) ||
        !text_valid(s_checks.image_result,sizeof(s_checks.image_result))) {return 0U;}
    /* Expected fixture UID is configuration, not an invented observed identity.
     * Uptime belongs to this save request; no calendar clock is claimed. */
    count=snprintf(s_body,sizeof(s_body),
        "format=STM32ATE_REPORT_V1\r\nhost_firmware=%s\r\n"
        "save_job_id=%lu\r\ncheck_job_id=%lu\r\nsave_uptime_ms=%lu\r\n"
        "target_expected_uid=%08lX-%08lX-%08lX\r\n"
        "source_name=%s\r\nsource_revision=%lu\r\nsource_manual=%u\r\n"
        "check_result=%s\r\ncheck_stage=%s\r\npassed=%lu/2\r\n"
        "tf_result=%s\r\nb_result=%s\r\ntf_ms=%lu\r\nb_ms=%lu\r\ncheck_ms=%lu\r\n"
        "image_bytes=%lu\r\nimage_crc=%08lX\r\nimage_complete=%lu\r\n"
        "counter_before=%lu\r\ncounter_after=%lu\r\n",
        APP_REPORT_TOOLS_UI_CONST64_VERSION,(unsigned long)s_work.job_id,(unsigned long)s_checks.job_id,
        (unsigned long)s_started,(unsigned long)ATE_FIXTURE_UID0,(unsigned long)ATE_FIXTURE_UID1,
        (unsigned long)ATE_FIXTURE_UID2,s_checks.name,(unsigned long)s_checks.revision,
        (unsigned int)s_checks.manual,s_checks.result,s_checks.stage,(unsigned long)s_checks.passed,
        s_checks.tf_result,s_checks.image_result,(unsigned long)s_checks.tf_ms,
        (unsigned long)s_checks.image_ms,(unsigned long)s_checks.elapsed_ms,
        (unsigned long)s_checks.image_bytes,(unsigned long)s_checks.image_crc,
        (unsigned long)s_checks.image_complete,(unsigned long)s_checks.counter_before,
        (unsigned long)s_checks.counter_after);
    if (count<0 || (uint32_t)count>=sizeof(s_body)) {return 0U;}
    s_work.bytes=(uint32_t)count;s_work.crc=Crc32_IeeeExtend(0U,(const uint8_t *)s_body,s_work.bytes);return 1U;
}
static uint8_t free_paths(void)
{
    uint32_t slot;FRESULT fs;FILINFO info;
    s_stage="FIND_SLOT";
    for (slot=0U;slot<APP_REPORT_SLOTS;++slot)
    {
        if (!budget()) {return 0U;}
        (void)snprintf(s_work.path,sizeof(s_work.path),"0:/RPT%05lu.TXT",(unsigned long)slot);
        (void)snprintf(s_work.temp,sizeof(s_work.temp),"0:/RPT%05lu.TMP",(unsigned long)slot);
        fs=f_stat(s_work.path,&info);if (fs==FR_OK) {continue;}
        if (fs!=FR_NO_FILE) {error(fs);return 0U;}
        fs=f_stat(s_work.temp,&info);if (fs==FR_OK) {continue;}
        if (fs!=FR_NO_FILE) {error(fs);return 0U;}return 1U;
    }
    s_stage="NO_REPORT_SLOT";s_result="REFUSED";return 0U;
}
static uint8_t verify_file(const char *path,const char *phase)
{
    FRESULT fs;UINT got;uint32_t offset=0U,crc=0U;
    s_stage=phase;App_RuntimeProgress(phase,0U,s_work.bytes);
    fs=f_open(&s_file,path,FA_READ);error(fs);if (fs!=FR_OK) {return 0U;}s_open=1U;
    if (f_size(&s_file)!=s_work.bytes) {return 0U;}
    while (offset<s_work.bytes)
    {
        UINT request=(UINT)(s_work.bytes-offset>sizeof(s_chunk) ? sizeof(s_chunk) : s_work.bytes-offset);
        if (!budget()) {return 0U;}
        got=0U;fs=f_read(&s_file,s_chunk,request,&got);error(fs);
        if (fs!=FR_OK || got!=request || memcmp(s_chunk,s_body+offset,got)) {return 0U;}
        crc=Crc32_IeeeExtend(crc,s_chunk,got);offset+=got;
        App_RuntimeProgress(phase,offset,s_work.bytes);HAL_Delay(1U);
    }
    if (crc!=s_work.crc || !close_file()) {return 0U;}
    if (BSP_UartPrintf("[HOST_A] REPORT CHECK phase=%s bytes=%lu crc=%08lX byte_match=YES\r\n",
        phase,(unsigned long)offset,(unsigned long)crc)!=HAL_OK)
    {s_result="LOG_FAIL";return 0U;}
    return 1U;
}
static uint8_t print_body(void)
{
    uint32_t start=0U,end;
    if (BSP_UartPrintf("[HOST_A] REPORT CONTENT BEGIN path=%s\r\n",s_work.path)!=HAL_OK) {return 0U;}
    while (start<s_work.bytes)
    {
        end=start;while (end<s_work.bytes && s_body[end]!='\n') {++end;}
        if (end<s_work.bytes) {++end;}
        if (end-start>=ATE_LOG_BUFFER_SIZE || BSP_UartPrintf("%.*s",(int)(end-start),s_body+start)!=HAL_OK) {return 0U;}
        start=end;
    }
    return BSP_UartPrintf("[HOST_A] REPORT CONTENT END\r\n")==HAL_OK;
}
uint8_t App_ReportRun(void)
{
    FRESULT fs;UINT put;uint32_t offset=0U;JobGuard job;uint8_t pass=0U;
    App_RuntimeSnapshot(&job);s_result="REFUSED";
    if (job.command!='o' || job.state!=JOB_RUNNING || job.blocks || App_DeployPending()) {return 0U;}
    memset(&s_work,0,sizeof(s_work));s_work.job_id=job.id;s_started=HAL_GetTick();s_open=s_media=0U;
    s_stage="NO_CHECK_REPORT";App_ChecksSnapshot(&s_checks);s_work.check_job_id=s_checks.job_id;
    if (!s_checks.valid) {goto done;}
    s_stage="REPORT_FORMAT";if (!serialize()) {goto done;}
    if (BSP_UartPrintf("[HOST_A] REPORT START id=%lu check_id=%lu bytes=%lu; new file only, no B access\r\n",
        (unsigned long)job.id,(unsigned long)s_checks.job_id,(unsigned long)s_work.bytes)!=HAL_OK)
    {s_result="LOG_FAIL";s_stage="START_LOG";goto done;}
    s_result="TEST_FAIL";if (!mount_media() || !free_paths()) {goto done;}
    s_stage="BEFORE_WRITE";
    if (!owned()) {s_result="REFUSED";goto done;}
    if (BSP_UartPrintf("[HOST_A] REPORT NEW path=%s temp=%s; existing files kept\r\n",s_work.path,s_work.temp)!=HAL_OK)
    {s_result="LOG_FAIL";goto done;}
    if (!budget()) {goto done;}
    s_stage="CREATE_TEMP";BSP_TfAllowWrite(1U);
    fs=f_open(&s_file,s_work.temp,FA_WRITE|FA_CREATE_NEW);error(fs);if (fs!=FR_OK) {goto done;}
    s_open=s_work.temp_may_remain=1U;s_stage="WRITE";
    while (offset<s_work.bytes)
    {
        UINT request=(UINT)(s_work.bytes-offset>sizeof(s_chunk) ? sizeof(s_chunk) : s_work.bytes-offset);
        if (!budget()) {goto done;}
        put=0U;fs=f_write(&s_file,s_body+offset,request,&put);error(fs);offset+=put;
        if (fs!=FR_OK || put!=request) {goto done;}
        App_RuntimeProgress("REPORT_WRITE",offset,s_work.bytes);HAL_Delay(1U);
    }
    s_stage="SYNC";fs=f_sync(&s_file);error(fs);if (fs!=FR_OK) {goto done;}
    s_stage="CLOSE";if (!close_file()) {goto done;}release();
    if (!mount_media() || !verify_file(s_work.temp,"REPORT_TEMP_READ")) {goto done;}
    s_work.temp_verified=1U;
    if (!budget()) {goto done;}
    s_stage="PUBLISH";BSP_TfAllowWrite(1U);fs=f_rename(s_work.temp,s_work.path);
    BSP_TfAllowWrite(0U);error(fs);if (fs!=FR_OK) {goto done;}
    s_work.published=1U;s_work.temp_may_remain=0U;release();
    if (!mount_media() || !verify_file(s_work.path,"REPORT_FINAL_READ")) {goto done;}
    s_work.verified=1U;release();
    s_stage="PRINT_BODY";if (!print_body()) {s_result="LOG_FAIL";goto done;}
    s_result="PASS";s_stage="REPORT_DONE";pass=1U;
done:
    if (!close_file()) {pass=0U;} /* A failed first close remains a failed job, even if cleanup succeeds. */
    release();s_work.elapsed_ms=(uint32_t)(HAL_GetTick()-s_started);
    if (s_work.close || s_work.sd_error) {pass=0U;if (!strcmp(s_result,"PASS")) {s_result="TEST_FAIL";}}
    if (BSP_UartPrintf("[HOST_A] REPORT summary result=%s stage=%s path=%s bytes=%lu crc=%08lX verified=%u\r\n",
        s_result,s_stage,s_work.path[0] ? s_work.path : "NONE",(unsigned long)s_work.bytes,
        (unsigned long)s_work.crc,(unsigned int)s_work.verified)!=HAL_OK) {s_result="LOG_FAIL";pass=0U;}
    if (BSP_UartPrintf("[HOST_A] REPORT media fatfs=%u close=%u sd_error=%08lX temp_check=%u published=%u temp_may_remain=%u elapsed_ms=%lu\r\n",
        s_work.fatfs,s_work.close,(unsigned long)s_work.sd_error,s_work.temp_verified,s_work.published,
        s_work.temp_may_remain,(unsigned long)s_work.elapsed_ms)!=HAL_OK) {s_result="LOG_FAIL";pass=0U;}
    copy(s_work.result,sizeof(s_work.result),s_result);copy(s_work.stage,sizeof(s_work.stage),s_stage);s_work.valid=1U;
    taskENTER_CRITICAL();s_last=s_work;taskEXIT_CRITICAL();App_RuntimeResultHint('R',s_stage);
    return pass;
}
const char *App_ReportResult(void) {return s_result;}
void App_ReportSnapshot(AppSaveReport *report)
{if (report==NULL) {return;}taskENTER_CRITICAL();*report=s_last;taskEXIT_CRITICAL();}
void App_ReportPrintLast(void)
{
    AppSaveReport report;App_ReportSnapshot(&report);
    (void)BSP_UartPrintf("[HOST_A] REPORT LAST id=%lu check_id=%lu result=%s stage=%s path=%s bytes=%lu crc=%08lX verified=%u\r\n",
        (unsigned long)report.job_id,(unsigned long)report.check_job_id,report.valid ? report.result : "NOT_RUN",
        report.valid ? report.stage : "READY",report.path[0] ? report.path : "NONE",(unsigned long)report.bytes,
        (unsigned long)report.crc,report.verified);
}
