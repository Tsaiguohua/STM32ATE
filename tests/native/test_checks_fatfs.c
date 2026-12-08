#include "app_tf_verify.h"
#include "app_checks.h"
#include "app_image_verify.h"
#include "app_selected_const64_profile.h"
#include "app_deploy.h"
#include "app_host_runtime.h"
#include "bsp_tf.h"
#include "bsp_uart.h"
#include "ff.h"
#include "diskio.h"
#include "crc32.h"
#include "crc32_stream.h"
#include "deploy_image_blob.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <stdarg.h>
#include <stdlib.h>

static FILE *s_disk;
static const char *s_case;
static uint32_t s_tick,s_blocks,s_error,s_closed,s_bytes;
static uint8_t s_ready,s_log_fail;
static char s_log[16000];
static uint8_t write_allowed;
static uint32_t deploy_calls;
static uint32_t critical_depth;
void Mock_Enter(void) {++critical_depth;}
void Mock_Exit(void) {assert(critical_depth);--critical_depth;}
static const char *selected_name="TARGET.BIN";
static uint32_t source_snapshots;
static uint8_t deploy_pending;
static const uint8_t *last_snapshot;
void App_RuntimeSelectedSnapshot(AppTfSource *source)
{
    memset(source,0,sizeof(*source));snprintf(source->name,sizeof(source->name),"%s",selected_name);source->revision=!strcmp(s_case,"zero_revision") ? 0U : 7U;source->manual=1U;++source_snapshots;
    if (!strcmp(s_case,"unterminated")) {memset(source->name,'A',sizeof(source->name));}
}
void App_RuntimeResultHint(uint8_t source,const char *stage) {assert((source=='T' || source=='V' || source=='C' || source=='D') && stage);}
void App_DeployGetReport(DeployReport *report) {memset(report,0,sizeof(*report));report->stage="COMPLETE";report->source_tf=1U;report->pending=deploy_pending;}
uint8_t App_DeployPending(void) {return (uint8_t)(deploy_pending || !strcmp(s_case,"pending"));}
DeployResult App_DeployRunTf(const uint8_t *image,uint32_t bytes)
{
    assert(!s_ready && !write_allowed && image!=s_deploy_image && bytes==ATE_DEPLOY_IMAGE_BYTES);
    assert(memcmp(image,s_deploy_image,bytes)==0);last_snapshot=image;++deploy_calls;
    if (!strcmp(s_case,"deploy_pending")) {deploy_pending=1U;return DEPLOY_RECOVERY_REQUIRED;}
    return DEPLOY_PASS;
}
const uint8_t *App_DeployFixedImage(uint32_t *bytes) {*bytes=ATE_DEPLOY_IMAGE_BYTES;return s_deploy_image;}
void BSP_TfAllowWrite(uint8_t allow) {write_allowed=(uint8_t)(s_ready && allow);}
uint8_t BSP_TfWriteAllowed(void) {return write_allowed;}
HAL_StatusTypeDef BSP_TfWrite(const uint8_t *p,uint32_t lba,uint32_t count)
{(void)p;(void)lba;(void)count;assert(!"read-only t must never reach a media write");return HAL_ERROR;}
uint32_t HAL_GetTick(void) {return s_tick;}
void HAL_Delay(uint32_t ms)
{s_tick+=ms;if (!strcmp(s_case,"close_fail") && s_bytes==21692U) {s_ready=0U;}}
HAL_StatusTypeDef BSP_UartPrintf(const char *format,...)
{
    va_list ap;char row[192];int n;
    assert(!critical_depth);va_start(ap,format);n=vsnprintf(row,sizeof(row),format,ap);va_end(ap);
    assert(n>=0 && n<(int)sizeof(row));assert(strlen(s_log)+(size_t)n<sizeof(s_log));strcat(s_log,row);
    if (s_log_fail) {s_log_fail=0U;return HAL_ERROR;}
    if ((!strcmp(s_case,"checks_step_log") && strstr(row,"CHECKS TF PASS")) || (!strcmp(s_case,"checks_summary_log") && strstr(row,"CHECKS summary"))) {return HAL_ERROR;}
    if (!strcmp(s_case,"selected_log_fail") && strstr(row,"TF SELECTED")) {return HAL_ERROR;}
    if (!strcmp(s_case,"source_log_fail") && strstr(row,"TF DEPLOY SOURCE_READY")) {return HAL_ERROR;}
    return HAL_OK;
}
void App_RuntimeProgress(const char *phase,uint32_t bytes,uint32_t total)
{assert(phase && (total==21692U || total==2U) && bytes<=total);if (total==21692U) {s_bytes=bytes;}}
HAL_StatusTypeDef BSP_TfInit(void)
{
    assert(!critical_depth);if (!strcmp(s_case,"no_card")) {s_error=4U;return HAL_ERROR;}
    s_ready=1U;write_allowed=0U;return HAL_OK;
}
void BSP_TfClose(void) {s_ready=write_allowed=0U;++s_closed;}
uint8_t BSP_TfReady(void) {return s_ready;}
uint32_t BSP_TfBlocks(void) {return s_blocks;}
uint32_t BSP_TfError(void) {return s_error;}
uint32_t BSP_TfCardType(void) {return 1U;}
void BSP_TfGetTrace(BspTfRxTrace *trace)
{memset(trace,0,sizeof(*trace));if (!strcmp(s_case,"io_fail")) {trace->stage=BSP_TF_RX_WAIT_DATA;trace->dma_done=1U;trace->dma_ndtr=65535U;trace->dma_cr=32U;}}
HAL_StatusTypeDef BSP_TfRead(uint8_t *out,uint32_t sector,uint32_t count)
{
    assert(!critical_depth);if (!s_ready || !out || sector>=s_blocks || count>s_blocks-sector) {return HAL_ERROR;}
    if (!strcmp(s_case,"io_fail") && sector>=109U) {s_error=8U;s_ready=0U;return HAL_ERROR;}
    if (fseek(s_disk,(long)(sector*512U),SEEK_SET)!=0 || fread(out,512U,count,s_disk)!=count) {return HAL_ERROR;}
    return HAL_OK;
}
static void select_disk(const char *path,const char *kind)
{
    long bytes;s_disk=fopen(path,"rb");assert(s_disk);assert(!fseek(s_disk,0,SEEK_END));bytes=ftell(s_disk);
    assert(bytes>0 && bytes%512==0);s_blocks=(uint32_t)(bytes/512);s_case=kind;s_error=0U;s_bytes=0U;s_log[0]=0;
}

static uint32_t b_calls;
static ImageVerifyReport image_report;
void App_RuntimeSnapshot(JobGuard *job) {memset(job,0,sizeof(*job));job->id=1U;job->state=JOB_RUNNING;job->command='z';}
ImageVerifyResult App_ImageVerifyRun(void)
{
    assert(!critical_depth && !s_ready && !write_allowed);++b_calls;s_tick+=12310U;memset(&image_report,0,sizeof(image_report));
    image_report.result=!strcmp(s_case,"b_fail") ? IMAGE_VERIFY_FAILED : IMAGE_VERIFY_PASS;
    image_report.stage=image_report.result==IMAGE_VERIFY_PASS ? "COMPLETE" : "CONNECT_PROFILE";
    image_report.bytes_verified=image_report.result==IMAGE_VERIFY_PASS ? 21692U : 0U;
    image_report.crc_actual=0xEDF71F2FU;image_report.crc_complete=image_report.result==IMAGE_VERIFY_PASS;
    image_report.counter_before=10U;image_report.counter_after=20U;return image_report.result;
}
void App_ImageVerifyGetReport(ImageVerifyReport *out) {*out=image_report;}
int main(int argc,char **argv)
{
    AppChecksReport report;uint8_t pass;uint32_t expected_b;assert(argc==7);
    selected_name=argv[5];select_disk(argv[1],argv[2]);s_log_fail=!strcmp(s_case,"log_fail");expected_b=(uint32_t)atoi(argv[6]);
    pass=App_ChecksRun();App_ChecksSnapshot(&report);
    assert(pass==!strcmp(argv[3],"PASS") && !strcmp(App_ChecksResult(),argv[3]) && !strcmp(report.result,argv[3]));
    assert(report.valid && report.job_id==1U && b_calls==expected_b && !deploy_calls && !s_ready && !write_allowed);
    if (!b_calls) {assert(!strcmp(report.image_result,"NOT_RUN"));}
    if (pass) {assert(report.passed==2U && report.image_complete && report.image_bytes==21692U);}
    fclose(s_disk);selected_name="TARGET.BIN";select_disk(argv[4],"normal");
    assert(App_ChecksRun());App_ChecksSnapshot(&report);assert(report.passed==2U && b_calls==expected_b+1U && !strcmp(report.result,"PASS") && !deploy_calls && !s_ready && !write_allowed);
    fclose(s_disk);printf("Actual workflow + FatFs case %s -> clean retry PASS; B mock calls=%lu, deploy calls=0.\n",argv[2],(unsigned long)expected_b);return 0;
}
