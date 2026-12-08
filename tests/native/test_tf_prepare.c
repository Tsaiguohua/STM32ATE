#include "app_tf_prepare.h"
#include "app_tf_verify.h"
#include "app_deploy.h"
#include "app_host_runtime.h"
#include "bsp_tf.h"
#include "bsp_uart.h"
#include "deploy_image_blob.h"
#include "ff.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <stdarg.h>

static FILE *disk;
static const char *mode,*last_phase;
static uint32_t tick,blocks,error,writes,attempts,progress;
static uint8_t ready,allow,faulted,log_fault;
static char log_text[20000];
static const char keep[]="KEEP THIS FILE - USER DATA";
uint32_t HAL_GetTick(void) {return tick;}
void HAL_Delay(uint32_t ms) {tick+=ms;}
HAL_StatusTypeDef BSP_UartPrintf(const char *fmt,...)
{
    char row[192];int n;va_list ap;va_start(ap,fmt);n=vsnprintf(row,sizeof(row),fmt,ap);va_end(ap);
    assert(n>=0 && n<(int)sizeof(row));assert(strlen(log_text)+(size_t)n<sizeof(log_text));strcat(log_text,row);
    if ((!strcmp(mode,"log_prewrite") && !log_fault) ||
        (!strcmp(mode,"log_midwrite") && !log_fault && strstr(row,"TF MAKE WRITE bytes=4096")))
    {log_fault=1U;return HAL_ERROR;}return HAL_OK;
}
void App_RuntimeProgress(const char *phase,uint32_t completed,uint32_t total)
{assert(phase && completed<=total);last_phase=phase;progress=completed;}
const uint8_t *App_DeployFixedImage(uint32_t *bytes)
{*bytes=!strcmp(mode,"source_bad") ? 1U : ATE_DEPLOY_IMAGE_BYTES;return s_deploy_image;}
uint8_t App_DeployPending(void) {return 0U;}
DeployResult App_DeployRunTf(const uint8_t *image,uint32_t bytes)
{(void)image;(void)bytes;assert(!"TF make/verify must not deploy B");return DEPLOY_REFUSED;}
HAL_StatusTypeDef BSP_TfInit(void)
{allow=0U;error=0U;if (!strcmp(mode,"no_card")) {error=4U;return HAL_ERROR;}ready=1U;return HAL_OK;}
void BSP_TfClose(void) {ready=allow=0U;}
void BSP_TfAllowWrite(uint8_t yes) {allow=(uint8_t)(ready && yes);}
uint8_t BSP_TfWriteAllowed(void) {return allow;}
uint8_t BSP_TfReady(void) {return ready;}
uint32_t BSP_TfBlocks(void) {return blocks;}
uint32_t BSP_TfCardType(void) {return 1U;}
uint32_t BSP_TfError(void) {return error;}
void BSP_TfGetTrace(BspTfRxTrace *t) {memset(t,0,sizeof(*t));}
HAL_StatusTypeDef BSP_TfRead(uint8_t *out,uint32_t sector,uint32_t count)
{
    if (!ready || !out || sector>=blocks || count>blocks-sector) {return HAL_ERROR;}
    assert(fseek(disk,(long)(sector*512U),SEEK_SET)==0);return fread(out,512U,count,disk)==count ? HAL_OK : HAL_ERROR;
}
HAL_StatusTypeDef BSP_TfWrite(const uint8_t *in,uint32_t sector,uint32_t count)
{
    assert(ready && allow && in && count && sector<blocks && count<=blocks-sector);++attempts;
    if (!strcmp(mode,"write_fail") || (!strcmp(mode,"mid_write_fail") && attempts>8U))
    {faulted=1U;error=8U;ready=allow=0U;return HAL_ERROR;}
    assert(fseek(disk,(long)(sector*512U),SEEK_SET)==0);assert(fwrite(in,512U,count,disk)==count);assert(!fflush(disk));++writes;return HAL_OK;
}
FRESULT __real_f_sync(FIL *file);
FRESULT __real_f_close(FIL *file);
FRESULT __real_f_rename(const TCHAR *old,const TCHAR *new_name);
FRESULT __real_f_read(FIL *file,void *out,UINT count,UINT *got);
FRESULT __wrap_f_sync(FIL *file)
{
    if (!strcmp(mode,"sync_fail") && !faulted) {faulted=1U;return FR_DISK_ERR;}
    return __real_f_sync(file);
}
FRESULT __wrap_f_close(FIL *file)
{
    uint8_t fail=(uint8_t)(!strcmp(mode,"close_fail") && !faulted && (file->flag&FA_WRITE)!=0U);
    FRESULT result=__real_f_close(file);if (fail) {faulted=1U;return FR_DISK_ERR;}return result;
}
FRESULT __wrap_f_read(FIL *file,void *out,UINT count,UINT *got)
{
    FRESULT result=__real_f_read(file,out,count,got);
    if (!faulted && result==FR_OK && *got &&
        ((!strcmp(mode,"stage_corrupt") && !strcmp(last_phase,"TF_STAGE_MOUNT")) ||
         (!strcmp(mode,"final_corrupt") && !strcmp(last_phase,"TF_FINAL_MOUNT"))))
    {((uint8_t *)out)[0]^=1U;faulted=1U;}
    return result;
}
FRESULT __wrap_f_rename(const TCHAR *old,const TCHAR *new_name)
{
    if (!strcmp(mode,"rename_fail")) {faulted=1U;return FR_DISK_ERR;}
    if (!strcmp(mode,"publish_race"))
    {
        FIL file;UINT got;static const char external[]="OTHER OWNER";
        assert(f_open(&file,new_name,FA_WRITE|FA_CREATE_NEW)==FR_OK);
        assert(f_write(&file,external,sizeof(external)-1U,&got)==FR_OK && got==sizeof(external)-1U);
        assert(__real_f_close(&file)==FR_OK);
    }
    return __real_f_rename(old,new_name);
}
static void open_disk(const char *path,const char *kind)
{
    long size;disk=fopen(path,"r+b");assert(disk);assert(!fseek(disk,0,SEEK_END));size=ftell(disk);
    assert(size>0 && size%512==0);blocks=(uint32_t)(size/512);mode=kind;last_phase="INIT";progress=0U;
    error=writes=attempts=0U;ready=allow=faulted=log_fault=0U;log_text[0]=0;
}
static void observe_keep(void)
{
    FATFS fs;FIL file;UINT got;char data[80];uint32_t before=writes;
    mode="observe";assert(BSP_TfInit()==HAL_OK);assert(f_mount(&fs,"0:",1U)==FR_OK);
    assert(f_open(&file,"0:/KEEP.TXT",FA_READ)==FR_OK);assert(f_read(&file,data,sizeof(data),&got)==FR_OK);
    assert(got==sizeof(keep)-1U && !memcmp(data,keep,got));assert(f_close(&file)==FR_OK);
    assert(!allow && writes==before);(void)f_mount(NULL,"0:",0U);BSP_TfClose();
}
int main(int argc,char **argv)
{
    uint8_t pass;uint32_t before;assert(argc==6);open_disk(argv[1],argv[2]);
    pass=App_TfPrepareRun();assert(!ready && !allow);
    if (!strcmp(argv[3],"PASS")) {assert(pass && !strcmp(App_TfPrepareResult(),"PASS"));}
    else {assert(!pass && strstr(log_text,argv[3]));}
    if (!strcmp(argv[4],"ZERO")) {assert(writes==0U);}
    if (!strcmp(argv[4],"WRITE")) {assert(writes>0U);}
    if (strcmp(argv[2],"no_fs")) {observe_keep();}
    if (!strcmp(argv[2],"collision")) {before=writes;assert(!App_TfVerifyRun());assert(writes==before && strstr(log_text,"byte_match=NO"));}
    if (pass)
    {
        mode="observe";before=writes;assert(App_TfVerifyRun());assert(writes==before && !allow && !ready);
        assert(App_TfPrepareRun());assert(strstr(log_text,"action=EXISTING_MATCH"));assert(writes==before);
    }
    if (!pass && (!strcmp(argv[2],"write_fail") || !strcmp(argv[2],"mid_write_fail") ||
        !strcmp(argv[2],"sync_fail") || !strcmp(argv[2],"close_fail") || !strcmp(argv[2],"stage_corrupt") ||
        !strcmp(argv[2],"rename_fail") || !strcmp(argv[2],"final_corrupt") || !strcmp(argv[2],"log_midwrite")))
    {
        mode="observe";assert(App_TfPrepareRun());before=writes;assert(App_TfVerifyRun());assert(writes==before);observe_keep();
    }
    if (!strcmp(argv[2],"publish_race"))
    {mode="observe";before=writes;assert(!App_TfPrepareRun() && !strcmp(App_TfPrepareResult(),"REFUSED"));assert(writes==before);}
    fclose(disk);
    /* Independent clean media after any prior failure must still work. */
    open_disk(argv[5],"observe");assert(App_TfPrepareRun());assert(App_TfVerifyRun());observe_keep();fclose(disk);
    printf("TF MAKE %s -> protected user file, locked cleanup and clean retry PASS (actual FatFs, fake card IO).\n",argv[2]);
    return 0;
}
