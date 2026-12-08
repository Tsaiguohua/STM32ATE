#include "app_tf_prepare.h"
#include "app_tf_verify.h"
#include "app_deploy.h"
#include "app_host_runtime.h"
#include "ate_target_image.h"
#include "bsp_tf.h"
#include "bsp_uart.h"
#include "crc32_stream.h"
#include "ff.h"
#include <string.h>
#include <stdio.h>

typedef struct
{
    FRESULT fs,close;
    uint32_t bytes,crc;
    uint8_t different;
} TfCheck;
static FATFS s_fs;
static FIL s_file;
static uint8_t s_data[1024];
static char s_temp[20];
static uint8_t s_log_ok;
static FRESULT s_mount_result;
static const char *s_result="NOT_RUN",*s_stage;
static const uint8_t *s_source;

static void release_media(void)
{BSP_TfAllowWrite(0U);(void)f_mount(NULL,"0:",0U);BSP_TfClose();}
static uint8_t mount_media(const char *purpose,uint32_t progress,uint32_t total)
{
    FRESULT fs;s_mount_result=FR_OK;
    App_RuntimeProgress(purpose,progress,total);s_stage="CARD_INIT";
    if (BSP_TfInit()!=HAL_OK) {return 0U;}
    s_stage="MOUNT";fs=f_mount(&s_fs,"0:",1U);s_mount_result=fs;
    if (fs!=FR_OK)
    {
        if (BSP_UartPrintf("[HOST_A] TF MAKE mount=%s fatfs=%u\r\n",purpose,(unsigned int)fs)!=HAL_OK) {s_log_ok=0U;}
        return 0U;
    }
    s_stage="FS_TYPE";if (s_fs.fs_type!=FS_FAT16 && s_fs.fs_type!=FS_FAT32) {return 0U;}
    if (BSP_UartPrintf("[HOST_A] TF MAKE MOUNT PASS purpose=%s fs_type=%u write_gate=LOCKED\r\n",purpose,(unsigned int)s_fs.fs_type)!=HAL_OK) {s_log_ok=0U;}
    return 1U;
}
static uint8_t check_file(const char *path,const char *purpose,uint32_t base,uint32_t total,TfCheck *report)
{
    UINT got;uint8_t opened=0U,pass=0U,exact=1U;
    uint32_t sp=0U,reset=0U;
    memset(report,0,sizeof(*report));memset(&s_file,0,sizeof(s_file));s_stage="OPEN";
    report->fs=f_open(&s_file,path,FA_READ);if (report->fs!=FR_OK) {return 0U;}opened=1U;
    s_stage="LENGTH";
    if (f_size(&s_file)!=ATE_TARGET_IMAGE_BYTES) {report->different=1U;goto done;}
    s_stage="READ";
    while (report->bytes<ATE_TARGET_IMAGE_BYTES)
    {
        uint32_t remaining=ATE_TARGET_IMAGE_BYTES-report->bytes;
        UINT request=(UINT)(remaining>sizeof(s_data) ? sizeof(s_data) : remaining);
        got=0U;report->fs=f_read(&s_file,s_data,request,&got);
        if (report->fs!=FR_OK || got!=request) {goto done;}
        if (report->bytes==0U)
        {
            sp=(uint32_t)s_data[0]|((uint32_t)s_data[1]<<8U)|((uint32_t)s_data[2]<<16U)|((uint32_t)s_data[3]<<24U);
            reset=(uint32_t)s_data[4]|((uint32_t)s_data[5]<<8U)|((uint32_t)s_data[6]<<16U)|((uint32_t)s_data[7]<<24U);
        }
        if (memcmp(s_data,s_source+report->bytes,got)!=0) {exact=0U;}
        report->crc=Crc32_IeeeExtend(report->crc,s_data,got);report->bytes+=got;
        App_RuntimeProgress(purpose,base+report->bytes,total);HAL_Delay(1U);
    }
    s_stage="CHECK_IMAGE";
    report->different=(uint8_t)(!exact || report->crc!=ATE_TARGET_IMAGE_CRC32 || sp!=ATE_TARGET_IMAGE_SP || reset!=ATE_TARGET_IMAGE_RESET);
    if (BSP_UartPrintf("[HOST_A] TF MAKE CHECK purpose=%s bytes=%lu crc=%08lX byte_match=%s\r\n",purpose,
        (unsigned long)report->bytes,(unsigned long)report->crc,exact ? "YES" : "NO")!=HAL_OK) {s_log_ok=0U;}
    pass=(uint8_t)!report->different;
done:
    if (opened)
    {
        report->close=f_close(&s_file);
        if (report->close!=FR_OK) {pass=0U;s_stage="CLOSE";}
    }
    return pass;
}
uint8_t App_TfPrepareRun(void)
{
    FRESULT fs=FR_OK,close_result=FR_OK;TfCheck check;FILINFO info;
    uint32_t start=HAL_GetTick(),source_bytes=0U,written=0U,slot;
    uint8_t pass=0U,opened=0U,created=0U,media_started=0U,temp_checked=0U,final_checked=0U;
    const char *action="NONE";
    s_result="TEST_FAIL";s_stage="SOURCE";s_log_ok=1U;s_temp[0]=0U;memset(&check,0,sizeof(check));
    s_source=App_DeployFixedImage(&source_bytes);
    if (BSP_UartPrintf("[HOST_A] TF MAKE START path=%s; tx=POLLING rx=DMA; create-new only, no B programming\r\n",APP_TF_IMAGE_PATH)!=HAL_OK) {s_log_ok=0U;}
    if (s_source==NULL || source_bytes!=ATE_TARGET_IMAGE_BYTES || Crc32_IeeeExtend(0U,s_source,source_bytes)!=ATE_TARGET_IMAGE_CRC32) {goto done;}
    media_started=1U;
    if (!mount_media("TF_INIT",0U,ATE_TARGET_IMAGE_BYTES)) {fs=s_mount_result;goto done;}
    s_stage="TARGET_STAT";fs=f_stat(APP_TF_IMAGE_PATH,&info);
    if (fs==FR_OK)
    {
        if ((info.fattrib&AM_DIR)!=0U) {s_result="REFUSED";s_stage="TARGET_IS_DIR";goto done;}
        if (check_file(APP_TF_IMAGE_PATH,"TF_EXISTING",0U,ATE_TARGET_IMAGE_BYTES,&check))
        {pass=final_checked=1U;action="EXISTING_MATCH";s_stage="COMPLETE";goto done;}
        fs=check.fs;close_result=check.close;
        if (check.different && check.close==FR_OK) {s_result="REFUSED";s_stage="EXISTS_DIFFERENT";}
        goto done;
    }
    if (fs!=FR_NO_FILE) {goto done;}
    if (!s_log_ok) {s_result="LOG_FAIL";s_stage="LOG_BEFORE_WRITE";goto done;}
    s_stage="CREATE_TEMP";BSP_TfAllowWrite(1U);
    for (slot=0U;slot<APP_TF_TEMP_SLOTS;++slot)
    {
        (void)snprintf(s_temp,sizeof(s_temp),"0:/AT%06lu.TMP",(unsigned long)slot);
        fs=f_open(&s_file,s_temp,FA_WRITE|FA_CREATE_NEW);
        if (fs==FR_EXIST || (fs==FR_DENIED && f_stat(s_temp,&info)==FR_OK)) {continue;}
        break;
    }
    if (slot==APP_TF_TEMP_SLOTS) {s_result="REFUSED";s_stage="NO_TEMP_SLOT";goto done;}
    if (fs!=FR_OK)
    {if (fs==FR_EXIST) {s_result="REFUSED";s_stage="NO_TEMP_SLOT";}goto done;}
    created=opened=1U;action="CREATED";
    if (BSP_UartPrintf("[HOST_A] TF MAKE TEMP path=%s; existing files kept\r\n",s_temp)!=HAL_OK) {s_log_ok=0U;}
    s_stage="WRITE";
    while (written<ATE_TARGET_IMAGE_BYTES)
    {
        UINT put=0U;uint32_t remain=ATE_TARGET_IMAGE_BYTES-written;
        UINT request=(UINT)(remain>sizeof(s_data) ? sizeof(s_data) : remain);
        fs=f_write(&s_file,s_source+written,request,&put);written+=put;
        if (fs!=FR_OK || put!=request) {if (fs==FR_OK) {s_stage="WRITE_SHORT";}goto done;}
        App_RuntimeProgress("TF_WRITE",written,3U*ATE_TARGET_IMAGE_BYTES);HAL_Delay(1U);
        if (written%4096U==0U || written==ATE_TARGET_IMAGE_BYTES)
        {if (BSP_UartPrintf("[HOST_A] TF MAKE WRITE bytes=%lu/%lu\r\n",(unsigned long)written,(unsigned long)ATE_TARGET_IMAGE_BYTES)!=HAL_OK) {s_log_ok=0U;}}
    }
    s_stage="SYNC";fs=f_sync(&s_file);if (fs!=FR_OK) {goto done;}
    s_stage="CLOSE";close_result=f_close(&s_file);opened=0U;if (close_result!=FR_OK) {goto done;}
    release_media();
    if (!mount_media("TF_STAGE_MOUNT",written,3U*ATE_TARGET_IMAGE_BYTES)) {fs=s_mount_result;goto done;}
    if (!check_file(s_temp,"TF_STAGE_READ",written,3U*ATE_TARGET_IMAGE_BYTES,&check)) {fs=check.fs;close_result=check.close;goto done;}
    temp_checked=1U;
    s_stage="PUBLISH";BSP_TfAllowWrite(1U);fs=f_rename(s_temp,APP_TF_IMAGE_PATH);BSP_TfAllowWrite(0U);
    if (fs!=FR_OK) {if (fs==FR_EXIST) {s_result="REFUSED";s_stage="PUBLISH_EXISTS";}goto done;}
    created=0U;release_media();
    if (!mount_media("TF_FINAL_MOUNT",2U*ATE_TARGET_IMAGE_BYTES,3U*ATE_TARGET_IMAGE_BYTES)) {fs=s_mount_result;goto done;}
    if (!check_file(APP_TF_IMAGE_PATH,"TF_FINAL_READ",2U*ATE_TARGET_IMAGE_BYTES,3U*ATE_TARGET_IMAGE_BYTES,&check))
    {fs=check.fs;close_result=check.close;goto done;}
    pass=final_checked=1U;s_stage="COMPLETE";fs=FR_OK;close_result=FR_OK;
done:
    /* Close/sync the file we created even after a print failure. Never delete
     * retained temp files or overwrite an existing target as a recovery trick. */
    if (opened) {close_result=f_close(&s_file);}
    release_media();
    if (media_started && BSP_TfError()!=0U) {App_TfPrintTrace();}
    if (pass) {s_result=s_log_ok ? "PASS" : "LOG_FAIL";}
    if (BSP_UartPrintf("[HOST_A] TF MAKE counts written=%lu temp_check=%u final_check=%u temp_may_remain=%s path=%s\r\n",
        (unsigned long)written,(unsigned int)temp_checked,(unsigned int)final_checked,created ? "YES" : "NO",s_temp[0]!=0 ? s_temp : "NONE")!=HAL_OK) {s_log_ok=0U;}
    if (!s_log_ok && pass) {s_result="LOG_FAIL";}
    if (BSP_UartPrintf("[HOST_A] TF MAKE result=%s stage=%s action=%s fatfs=%u close=%u sd_error=%08lX elapsed_ms=%lu\r\n",
        s_result,s_stage,action,(unsigned int)fs,(unsigned int)close_result,
        (unsigned long)(media_started ? BSP_TfError() : 0U),(unsigned long)(HAL_GetTick()-start))!=HAL_OK) {s_log_ok=0U;}
    if (!s_log_ok && pass) {s_result="LOG_FAIL";}
    return (uint8_t)(pass && !strcmp(s_result,"PASS"));
}
const char *App_TfPrepareResult(void) {return s_result;}
