#include "app_checks.h"
#include "app_checks_const64_profile.h"
#include "app_host_runtime.h"
#include "app_tf_verify.h"
#include "app_image_verify.h"
#include "app_deploy.h"
#include "bsp_uart.h"
#include "FreeRTOS.h"
#include "task.h"
#include <string.h>

/* The job task owns the work report; readers receive a bounded value copy. */
static AppChecksReport s_work,s_published;
static const char *s_result="NOT_RUN";
static void copy(char *out,uint32_t bytes,const char *text)
{
    uint32_t n=0U;if (text==NULL) {text="UNKNOWN";}
    while (n+1U<bytes && text[n]) {out[n]=text[n];++n;}out[n]=0;
}
static void stop(const char *result,const char *stage,uint8_t source)
{s_result=result;copy(s_work.stage,sizeof(s_work.stage),stage);App_RuntimeResultHint(source,stage);}
static uint8_t owned(uint32_t id)
{
    JobGuard job;App_RuntimeSnapshot(&job);
    return job.id==id && job.command=='z' && job.state==JOB_RUNNING && !job.blocks && !App_DeployPending();
}
uint8_t App_ChecksRun(void)
{
    static const char *const image_names[]={"NOT_RUN","PASS","TEST_FAIL","REFUSED","LOG_FAIL"};
    JobGuard job;AppTfSource source,after;ImageVerifyReport image;ImageVerifyResult result;
    uint32_t started,step;uint8_t tf_ok;const char *tf_result;
    App_RuntimeSnapshot(&job);s_result="REFUSED";
    if (job.command!='z' || !owned(job.id)) {return 0U;}
    memset(&s_work,0,sizeof(s_work));s_work.job_id=job.id;started=HAL_GetTick();
    copy(s_work.tf_result,sizeof(s_work.tf_result),"NOT_RUN");copy(s_work.image_result,sizeof(s_work.image_result),"NOT_RUN");
    App_RuntimeSelectedSnapshot(&source);s_work.revision=source.revision;s_work.manual=source.manual;
    if (!source.revision || !App_SelectedFileNameValid(source.name)) {stop("REFUSED","SOURCE_NAME",'C');goto done;}
    memcpy(s_work.name,source.name,sizeof(s_work.name));
    if (BSP_UartPrintf("[HOST_A] CHECKS START id=%lu mode=READ_ONLY source=%s revision=%lu manual=%u; TF then B, no programming\r\n",
        (unsigned long)job.id,source.name,(unsigned long)source.revision,(unsigned int)source.manual)!=HAL_OK)
    {stop("LOG_FAIL","START_LOG",'C');goto done;}
    copy(s_work.stage,sizeof(s_work.stage),"TF_CHECK");App_RuntimeResultHint('T',"TF_CHECK");App_RuntimeProgress("CHECK_TF",0U,2U);
    step=HAL_GetTick();tf_ok=App_TfVerifyRun();s_work.tf_ms=(uint32_t)(HAL_GetTick()-step);tf_result=App_TfVerifyResult();
    copy(s_work.tf_result,sizeof(s_work.tf_result),tf_result);
    if (!tf_ok || tf_result==NULL || strcmp(tf_result,"PASS"))
    {s_result=tf_result && !strcmp(tf_result,"LOG_FAIL") ? "LOG_FAIL" : "TEST_FAIL";goto done;}
    s_work.passed=1U;App_RuntimeProgress("CHECK_B",1U,2U);
    App_RuntimeSelectedSnapshot(&after);
    if (!owned(job.id)) {stop("REFUSED","OWNER_CHANGED",'C');goto done;}
    if (after.revision!=source.revision || after.manual!=source.manual || memcmp(after.name,source.name,sizeof(source.name)))
    {stop("REFUSED","SOURCE_CHANGED",'C');goto done;}
    if (BSP_UartPrintf("[HOST_A] CHECKS TF PASS; next=B_IMAGE, same job=%lu\r\n",(unsigned long)job.id)!=HAL_OK)
    {stop("LOG_FAIL","STEP_LOG",'C');goto done;}
    copy(s_work.stage,sizeof(s_work.stage),"B_CHECK");App_RuntimeResultHint('V',"B_CHECK");
    memset(&image,0,sizeof(image));step=HAL_GetTick();result=App_ImageVerifyRun();s_work.image_ms=(uint32_t)(HAL_GetTick()-step);
    App_ImageVerifyGetReport(&image);
    copy(s_work.image_result,sizeof(s_work.image_result),(unsigned int)result<=IMAGE_VERIFY_LOG_FAILED ? image_names[result] : "UNKNOWN");
    s_work.image_bytes=image.bytes_verified;s_work.image_crc=image.crc_actual;s_work.image_complete=image.crc_complete;
    s_work.counter_before=image.counter_before;s_work.counter_after=image.counter_after;
    App_RuntimeResultHint('V',image.stage ? image.stage : "B_CHECK");
    if (result!=image.result)
    {copy(s_work.image_result,sizeof(s_work.image_result),"REPORT_ERROR");stop("TEST_FAIL","B_REPORT",'V');goto done;}
    if (result!=IMAGE_VERIFY_PASS || image.result!=IMAGE_VERIFY_PASS)
    {s_result=result==IMAGE_VERIFY_LOG_FAILED || image.result==IMAGE_VERIFY_LOG_FAILED ? "LOG_FAIL" : "TEST_FAIL";goto done;}
    s_work.passed=2U;stop("PASS","CHECKS_DONE",'C');
done:
    s_work.elapsed_ms=(uint32_t)(HAL_GetTick()-started);
    if (BSP_UartPrintf("[HOST_A] CHECKS summary result=%s stage=%s passed=%lu/2 tf=%s b=%s elapsed_ms=%lu\r\n",
        s_result,s_work.stage,(unsigned long)s_work.passed,s_work.tf_result,s_work.image_result,(unsigned long)s_work.elapsed_ms)!=HAL_OK)
    {stop("LOG_FAIL","SUMMARY_LOG",'C');}
    copy(s_work.result,sizeof(s_work.result),s_result);s_work.valid=1U;
    App_RuntimeProgress(s_work.stage,s_work.passed,2U);
    taskENTER_CRITICAL();s_published=s_work;taskEXIT_CRITICAL();
    return (uint8_t)!strcmp(s_result,"PASS");
}
const char *App_ChecksResult(void) {return s_result;}
void App_ChecksSnapshot(AppChecksReport *report)
{if (report==NULL) {return;}taskENTER_CRITICAL();*report=s_published;taskEXIT_CRITICAL();}
void App_ChecksPrintLast(void)
{
    AppChecksReport report;App_ChecksSnapshot(&report);
    if (!report.valid) {(void)BSP_UartPrintf("[HOST_A] CHECKS LAST result=NOT_RUN\r\n");return;}
    (void)BSP_UartPrintf("[HOST_A] CHECKS LAST id=%lu result=%s stage=%s passed=%lu/2 tf=%s b=%s\r\n",
        (unsigned long)report.job_id,report.result,report.stage,(unsigned long)report.passed,report.tf_result,report.image_result);
    (void)BSP_UartPrintf("[HOST_A] CHECKS SOURCE name=%s revision=%lu manual=%u tf_ms=%lu b_ms=%lu image_bytes=%lu crc=%08lX complete=%lu\r\n",
        report.name,(unsigned long)report.revision,(unsigned int)report.manual,(unsigned long)report.tf_ms,(unsigned long)report.image_ms,
        (unsigned long)report.image_bytes,(unsigned long)report.image_crc,(unsigned long)report.image_complete);
}
