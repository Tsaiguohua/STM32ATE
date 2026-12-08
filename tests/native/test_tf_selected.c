#include "app_tf_verify.h"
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

static FILE *s_disk;
static const char *s_case;
static uint32_t s_tick,s_blocks,s_error,s_closed,s_bytes;
static uint8_t s_ready,s_log_fail;
static char s_log[16000];
static uint8_t write_allowed;
static uint32_t deploy_calls;
static const char *selected_name="TARGET.BIN";
static uint32_t source_snapshots;
static uint8_t deploy_pending;
static const uint8_t *last_snapshot;
void App_RuntimeSelectedSnapshot(AppTfSource *source)
{
    memset(source,0,sizeof(*source));snprintf(source->name,sizeof(source->name),"%s",selected_name);source->revision=!strcmp(s_case,"zero_revision") ? 0U : 7U;source->manual=1U;++source_snapshots;
    if (!strcmp(s_case,"unterminated")) {memset(source->name,'A',sizeof(source->name));}
}
void App_RuntimeResultHint(uint8_t source,const char *stage) {assert((source=='T' || source=='D') && stage);}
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
    va_start(ap,format);n=vsnprintf(row,sizeof(row),format,ap);va_end(ap);
    assert(n>=0 && n<(int)sizeof(row));assert(strlen(s_log)+(size_t)n<sizeof(s_log));strcat(s_log,row);
    if (s_log_fail) {s_log_fail=0U;return HAL_ERROR;}
    if (!strcmp(s_case,"selected_log_fail") && strstr(row,"TF SELECTED")) {return HAL_ERROR;}
    if (!strcmp(s_case,"source_log_fail") && strstr(row,"TF DEPLOY SOURCE_READY")) {return HAL_ERROR;}
    return HAL_OK;
}
void App_RuntimeProgress(const char *phase,uint32_t bytes,uint32_t total)
{assert(phase && total==21692U && bytes<=total);s_bytes=bytes;}
HAL_StatusTypeDef BSP_TfInit(void)
{
    if (!strcmp(s_case,"no_card")) {s_error=4U;return HAL_ERROR;}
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
    if (!s_ready || !out || sector>=s_blocks || count>s_blocks-sector) {return HAL_ERROR;}
    if (!strcmp(s_case,"io_fail") && sector>=109U) {s_error=8U;s_ready=0U;return HAL_ERROR;}
    if (fseek(s_disk,(long)(sector*512U),SEEK_SET)!=0 || fread(out,512U,count,s_disk)!=count) {return HAL_ERROR;}
    return HAL_OK;
}
static void select_disk(const char *path,const char *kind)
{
    long bytes;s_disk=fopen(path,"rb");assert(s_disk);assert(!fseek(s_disk,0,SEEK_END));bytes=ftell(s_disk);
    assert(bytes>0 && bytes%512==0);s_blocks=(uint32_t)(bytes/512);s_case=kind;s_error=0U;s_bytes=0U;s_log[0]=0;
}
int main(int argc,char **argv)
{
    uint8_t pass,skip;const char *want;
    assert(argc==6);selected_name=argv[5];select_disk(argv[1],argv[2]);want=argv[3];s_log_fail=(uint8_t)!strcmp(s_case,"log_fail");
    skip=(uint8_t)(!strcmp(s_case,"zero_revision") || !strcmp(s_case,"unterminated") || !strcmp(s_case,"selected_log_fail") || !strcmp(s_case,"log_fail") || !App_SelectedFileNameValid(selected_name));
    assert(disk_status(1U)==STA_NOINIT && disk_initialize(1U)==STA_NOINIT);
    assert(disk_read(1U,NULL,0U,1U)==RES_PARERR && disk_read(0U,NULL,0U,0U)==RES_PARERR);
#if defined(ATE_TF_LOAD_TEST)
    pass=App_TfDeployRun();assert(!BSP_TfReady() && s_closed==(!strcmp(s_case,"pending") || skip ? 0U : 1U));
    if (!strcmp(want,"PASS")) {assert(pass && !strcmp(App_TfDeployResult(),"PASS") && deploy_calls==1U);}
    else {assert(!pass && (strstr(s_log,want) || !strcmp(App_TfDeployResult(),want)));}
    if (!strcmp(s_case,"deploy_pending"))
    {
        uint32_t closed=s_closed;assert(deploy_calls==1U && deploy_pending);
        assert(!App_TfDeployRun() && !strcmp(App_TfDeployResult(),"REFUSED") && s_closed==closed);
        assert(memcmp(last_snapshot,s_deploy_image,ATE_DEPLOY_IMAGE_BYTES)==0);deploy_pending=0U;
    }
    else if (strcmp(want,"PASS")) {assert(deploy_calls==0U);}
#else
    pass=App_TfVerifyRun();assert(!BSP_TfReady() && s_closed==(skip ? 0U : 1U));
    if (!strcmp(want,"PASS")) {assert(pass && !strcmp(App_TfVerifyResult(),"PASS"));}
    else {assert(!pass && (strstr(s_log,want) || !strcmp(App_TfVerifyResult(),want)));}
#endif
    if (!strcmp(s_case,"io_fail")) {assert(strstr(s_log,"TF RX stage=WAIT_DATA") && strstr(s_log,"NDTR=65535"));}
    fclose(s_disk);
    /* Every prior failure must permit a clean subsequent mount/read. */
    selected_name="TARGET.BIN";select_disk(argv[4],"normal");
#if defined(ATE_TF_LOAD_TEST)
    {uint32_t calls=deploy_calls,closed=s_closed;assert(App_TfDeployRun() && !strcmp(App_TfDeployResult(),"PASS"));assert(deploy_calls==calls+1U && s_closed==closed+1U);}
#else
    assert(App_TfVerifyRun() && !strcmp(App_TfVerifyResult(),"PASS"));assert(s_closed==(skip ? 1U : 2U));
#endif
    assert(!s_ready && source_snapshots);fclose(s_disk);
    printf("Actual FatFs + application %s -> clean retry PASS (memory/file disk; no SDIO hardware).\n",argv[2]);
    return 0;
}
