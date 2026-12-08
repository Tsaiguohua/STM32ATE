#include "app_checks.h"
#include "app_checks_const64_profile.h"
#include "app_host_runtime.h"
#include "app_image_verify.h"
#include "bsp_uart.h"
#include <assert.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

static JobGuard job;
static AppTfSource source;
static ImageVerifyReport image;
static const char *mode;
static char output[16000],hint_stage[24];
static uint8_t hint,pending;
static uint32_t tick,depth,tf_calls,image_calls,progress_calls;
uint32_t HAL_GetTick(void) {return tick;}
void Mock_Enter(void) {++depth;}
void Mock_Exit(void) {assert(depth);--depth;}
void App_RuntimeSnapshot(JobGuard *out) {*out=job;}
void App_RuntimeSelectedSnapshot(AppTfSource *out) {*out=source;}
uint8_t App_DeployPending(void) {return pending;}
void App_RuntimeResultHint(uint8_t owner,const char *stage)
{assert(!depth && stage);hint=owner;snprintf(hint_stage,sizeof(hint_stage),"%s",stage);}
void App_RuntimeProgress(const char *stage,uint32_t done,uint32_t total)
{assert(!depth && stage && total==2U && done<=total);++progress_calls;}
HAL_StatusTypeDef BSP_UartPrintf(const char *format,...)
{
    char line[192];int count;va_list ap;assert(!depth);
    va_start(ap,format);count=vsnprintf(line,sizeof(line),format,ap);va_end(ap);
    assert(count>=0 && count<(int)sizeof(line) && strlen(output)+(size_t)count<sizeof(output));strcat(output,line);
    if ((!strcmp(mode,"start_log") && strstr(line,"CHECKS START")) ||
        (!strcmp(mode,"step_log") && strstr(line,"CHECKS TF PASS")) ||
        (!strcmp(mode,"summary_log") && strstr(line,"CHECKS summary"))) {return HAL_ERROR;}
    return HAL_OK;
}
uint8_t App_TfVerifyRun(void)
{
    assert(!depth && !image_calls);++tf_calls;tick+=221U;
    App_RuntimeResultHint('T',!strcmp(mode,"tf_fail") || !strcmp(mode,"retry") ? "CARD_INIT" : "COMPLETE");
    if (!strcmp(mode,"source_revision")) {++source.revision;}
    if (!strcmp(mode,"source_name")) {snprintf(source.name,sizeof(source.name),"OTHER.BIN");}
    if (!strcmp(mode,"source_manual")) {source.manual^=1U;}
    if (!strcmp(mode,"owner_changed")) {++job.id;}
    if (!strcmp(mode,"pending_after_tf")) {pending=1U;}
    return strcmp(mode,"tf_fail") && strcmp(mode,"tf_log") && strcmp(mode,"tf_null") && strcmp(mode,"retry");
}
const char *App_TfVerifyResult(void)
{
    if (!strcmp(mode,"tf_null")) {return NULL;}
    return !strcmp(mode,"tf_log") ? "LOG_FAIL" : !strcmp(mode,"tf_fail") || !strcmp(mode,"retry") || !strcmp(mode,"tf_inconsistent") ? "TEST_FAIL" : "PASS";
}
ImageVerifyResult App_ImageVerifyRun(void)
{
    ImageVerifyResult result;assert(!depth && tf_calls && !pending);++image_calls;tick+=12310U;
    result=!strcmp(mode,"b_fail") ? IMAGE_VERIFY_FAILED : !strcmp(mode,"b_log") ? IMAGE_VERIFY_LOG_FAILED : !strcmp(mode,"b_unknown") ? (ImageVerifyResult)99 : IMAGE_VERIFY_PASS;
    memset(&image,0,sizeof(image));image.result=!strcmp(mode,"b_mismatch") ? IMAGE_VERIFY_FAILED : result;
    image.stage=result==IMAGE_VERIFY_PASS ? "COMPLETE" : "FLASH_READ";
    image.bytes_verified=result==IMAGE_VERIFY_PASS ? 21692U : 512U;image.crc_actual=0xEDF71F2FU;
    image.crc_complete=result==IMAGE_VERIFY_PASS;image.counter_before=10U;image.counter_after=20U;return result;
}
void App_ImageVerifyGetReport(ImageVerifyReport *report) {*report=image;}
int main(int argc,char **argv)
{
    AppChecksReport report,again;uint8_t pass;const char *expected="PASS";uint32_t expected_tf=1U,expected_b=1U;
    assert(argc==2);mode=argv[1];memset(&job,0,sizeof(job));job.id=7U;job.command='z';job.state=JOB_RUNNING;
    memset(&source,0,sizeof(source));snprintf(source.name,sizeof(source.name),"ALT.BIN");source.revision=2U;source.manual=1U;
    App_ChecksSnapshot(NULL);App_ChecksPrintLast();assert(strstr(output,"LAST result=NOT_RUN"));
    if (!strcmp(mode,"idle")) {job.state=JOB_IDLE;}
    if (!strcmp(mode,"wrong_owner")) {job.command='v';}
    if (!strcmp(mode,"blocked")) {job.blocks=JOB_BLOCK_FILE;}
    if (!strcmp(mode,"pending")) {pending=1U;}
    if (!strcmp(mode,"bad_name")) {snprintf(source.name,sizeof(source.name),"../B.BIN");}
    if (!strcmp(mode,"zero_revision")) {source.revision=0U;}
    if (!strcmp(mode,"tick_wrap")) {tick=0xFFFFFFF0U;}
    pass=App_ChecksRun();App_ChecksSnapshot(&report);
    if (!strcmp(mode,"idle") || !strcmp(mode,"wrong_owner") || !strcmp(mode,"blocked") || !strcmp(mode,"pending"))
    {assert(!pass && !report.valid && !tf_calls && !image_calls && !depth && !strcmp(App_ChecksResult(),"REFUSED"));puts("CHECKS owner refusal has zero submodule calls PASS");return 0;}
    if (!strcmp(mode,"bad_name") || !strcmp(mode,"zero_revision")) {expected="REFUSED";expected_tf=expected_b=0U;}
    else if (!strcmp(mode,"start_log")) {expected="LOG_FAIL";expected_tf=expected_b=0U;}
    else if (!strcmp(mode,"tf_fail") || !strcmp(mode,"tf_null") || !strcmp(mode,"tf_inconsistent") || !strcmp(mode,"retry")) {expected="TEST_FAIL";expected_b=0U;}
    else if (!strcmp(mode,"tf_log") || !strcmp(mode,"step_log")) {expected="LOG_FAIL";expected_b=0U;}
    else if (!strncmp(mode,"source_",7U) || !strcmp(mode,"owner_changed") || !strcmp(mode,"pending_after_tf")) {expected="REFUSED";expected_b=0U;}
    else if (!strcmp(mode,"b_fail") || !strcmp(mode,"b_unknown") || !strcmp(mode,"b_mismatch")) {expected="TEST_FAIL";}
    else if (!strcmp(mode,"b_log") || !strcmp(mode,"summary_log")) {expected="LOG_FAIL";}
    assert(report.valid && report.job_id==7U && !strcmp(report.result,expected) && !strcmp(App_ChecksResult(),expected));
    assert(pass==!strcmp(expected,"PASS") && tf_calls==expected_tf && image_calls==expected_b && !depth);
    assert(report.passed==(!strcmp(expected,"PASS") || !strcmp(mode,"summary_log") ? 2U : expected_b || !strcmp(mode,"step_log") || !strncmp(mode,"source_",7U) || !strcmp(mode,"owner_changed") || !strcmp(mode,"pending_after_tf") ? 1U : 0U));
    if (!strcmp(mode,"b_mismatch")) {assert(!strcmp(report.image_result,"REPORT_ERROR") && !strcmp(report.stage,"B_REPORT"));}
    if (!expected_b) {assert(!strcmp(report.image_result,"NOT_RUN"));}
    if (pass) {assert(hint=='C' && !strcmp(hint_stage,"CHECKS_DONE") && report.elapsed_ms==12531U && report.tf_ms==221U && report.image_ms==12310U);}
    App_ChecksPrintLast();assert(strstr(output,"CHECKS LAST id=7"));
    report.name[0]='X';App_ChecksSnapshot(&again);assert(again.name[0]!='X');
    if (!strcmp(mode,"repeat") || !strcmp(mode,"retry"))
    {
        mode="normal";image_calls=0U;job.id=8U;job.state=JOB_RUNNING;pending=0U;
        assert(App_ChecksRun());App_ChecksSnapshot(&report);assert(report.job_id==8U && report.passed==2U && !strcmp(report.result,"PASS"));
    }
    assert(progress_calls && !depth);printf("Actual CHECKS workflow %s PASS; bounded snapshot, no target-write linkage.\n",argv[1]);return 0;
}
