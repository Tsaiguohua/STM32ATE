#include "app_tf_catalog.h"
#include "app_host_runtime.h"
#include "app_deploy.h"
#include "bsp_tf.h"
#include "bsp_uart.h"
#include "ff.h"
#include "deploy_image_blob.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <stdarg.h>

static FILE *disk;
static const char *mode;
static uint32_t tick,depth,blocks,reads,inits,closes,error;
static uint8_t ready,log_once;
static JobGuard owner;
void Mock_Enter(void) {++depth;}
void Mock_Exit(void) {assert(depth);--depth;}
uint32_t HAL_GetTick(void) {return tick;}
void HAL_Delay(uint32_t ms) {tick+=!strcmp(mode,"budget") ? 5000U : ms;}
void App_RuntimeSnapshot(JobGuard *out) {*out=owner;}
void App_RuntimeProgress(const char *phase,uint32_t done,uint32_t total) {assert(!depth && phase && done<=total);}
void App_RuntimeResultHint(uint8_t source,const char *stage) {assert(!depth && source=='T' && stage);}
uint8_t App_DeployPending(void) {return !strcmp(mode,"pending");}
const uint8_t *App_DeployFixedImage(uint32_t *bytes) {*bytes=sizeof(s_deploy_image);return s_deploy_image;}
HAL_StatusTypeDef BSP_UartPrintf(const char *format,...)
{
    char line[192];int n;va_list args;assert(!depth);va_start(args,format);n=vsnprintf(line,sizeof(line),format,args);va_end(args);
    assert(n>0 && n<(int)sizeof(line));
    if (log_once) {log_once=0U;return HAL_ERROR;}return HAL_OK;
}
HAL_StatusTypeDef BSP_TfInit(void) {assert(!depth);++inits;error=0U;ready=0U;if (!strcmp(mode,"no_card")) {error=4U;return HAL_ERROR;}ready=1U;return HAL_OK;}
void BSP_TfClose(void) {assert(!depth);ready=0U;++closes;}
uint8_t BSP_TfReady(void) {return ready;}
uint32_t BSP_TfBlocks(void) {return blocks;}
uint32_t BSP_TfCardType(void) {return 1U;}
uint32_t BSP_TfError(void) {return error;}
uint8_t BSP_TfWriteAllowed(void) {return 0U;}
void BSP_TfAllowWrite(uint8_t allow) {assert(!allow);}
HAL_StatusTypeDef BSP_TfRead(uint8_t *out,uint32_t lba,uint32_t count)
{
    assert(!depth && ready && out && count && lba<blocks && count<=blocks-lba);++reads;
    if (!strcmp(mode,"io_fail") && lba>=105U) {error=8U;return HAL_ERROR;}
    assert(!fseek(disk,(long)(lba*512U),SEEK_SET));assert(fread(out,512U,count,disk)==count);return HAL_OK;
}
HAL_StatusTypeDef BSP_TfWrite(const uint8_t *in,uint32_t lba,uint32_t count)
{(void)in;(void)lba;(void)count;assert(!"catalog must never write card");return HAL_ERROR;}
FRESULT Mock_f_open(FIL *file,const TCHAR *name,BYTE flags)
{
    FRESULT result;assert(flags==FA_READ && !depth);result=f_open(file,name,flags);
    if (result==FR_OK && !strcmp(mode,"changed")) {++file->obj.objsize;}return result;
}
FRESULT Mock_f_close(FIL *file)
{FRESULT result=f_close(file);return !strcmp(mode,"close_fail") ? FR_DISK_ERR : result;}
FRESULT Mock_f_closedir(DIR *directory)
{FRESULT result=f_closedir(directory);return !strcmp(mode,"dir_close_fail") ? FR_DISK_ERR : result;}
static void select_disk(const char *path)
{
    long bytes;disk=fopen(path,"rb");assert(disk);assert(!fseek(disk,0,SEEK_END));bytes=ftell(disk);assert(bytes>0 && bytes%512==0);blocks=(uint32_t)(bytes/512);
}
int main(int argc,char **argv)
{
    AppTfCatalogReport report,copy;uint32_t old_reads,old_closes;uint8_t pass;
    assert(argc==5);mode=argv[2];select_disk(argv[1]);owner.state=JOB_RUNNING;owner.command=!strcmp(mode,"owner") ? 'v' : 'n';owner.id=7U;
    if (!strcmp(mode,"tick_wrap")) {tick=0xFFFFFFF0U;}log_once=!strcmp(mode,"log_fail");
    pass=App_TfCatalogRun();App_TfCatalogSnapshot(&report);
    if (!strcmp(mode,"owner") || !strcmp(mode,"pending")) {assert(!pass && !inits && !closes && !report.valid && !strcmp(App_TfCatalogResult(),"REFUSED"));}
    else
    {
        assert(!ready && inits==1U && closes==1U && report.valid && report.job_id==7U && !depth);
        assert(!strcmp(App_TfCatalogResult(),argv[3]));assert(pass==(!strcmp(argv[3],"PASS")));
        if (!strcmp(mode,"normal") || !strcmp(mode,"tick_wrap"))
        {assert(report.count==1U && report.files[0].fixed_match && report.files[0].read_complete && report.files[0].crc==0xEDF71F2FU && report.files[0].bytes==21692U);}
        if (!strcmp(mode,"empty")) {assert(!report.count && !report.limited);}
        if (!strcmp(mode,"vectors")) {assert(report.count==1U && report.files[0].read_complete && !report.files[0].vectors_supported && !report.files[0].fixed_match);}
        if (!strcmp(mode,"different")) {assert(report.files[0].read_complete && report.files[0].vectors_supported && !report.files[0].fixed_match);}
        if (!strcmp(mode,"size")) {assert(report.files[0].status==CAT_FILE_LIMIT && !report.files[0].read_complete && !report.files[0].crc);}
        if (!strcmp(mode,"small")) {assert(report.files[0].status==CAT_FILE_SMALL && !report.files[0].read_complete);}
        if (!strcmp(mode,"multiple")) {assert(report.count==3U && !report.limited);}
        if (!strcmp(mode,"limit")) {assert(report.count==8U && report.limited);}
        if (!strcmp(mode,"many")) {assert(!report.count && report.limited && report.scanned==256U);}
        if (!strcmp(mode,"changed")) {assert(report.files[0].status==CAT_FILE_CHANGED);}
        if (!strcmp(mode,"budget")) {assert(!strcmp(report.stage,"BUDGET"));}
        old_reads=reads;copy=report;copy.files[0].name[0]='!';App_TfCatalogSnapshot(&copy);assert(copy.files[0].name[0]==report.files[0].name[0] && reads==old_reads);
    }
    fclose(disk);old_closes=closes;mode="normal";owner.command='n';++owner.id;select_disk(argv[4]);
    assert(App_TfCatalogRun());App_TfCatalogSnapshot(&report);assert(!ready && closes==old_closes+1U && report.job_id==8U && report.count==1U && report.files[0].fixed_match && !depth);
    fclose(disk);printf("Actual FatFs catalog %s -> clean retry PASS; modeled card, zero target linkage.\n",argv[2]);return 0;
}
