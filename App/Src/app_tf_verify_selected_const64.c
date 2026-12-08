#include "app_tf_verify.h"
#include "app_selected_const64_profile.h"
#include "app_deploy.h"
#include "ate_target_image.h"
#include "app_host_runtime.h"
#include "bsp_tf.h"
#include "bsp_uart.h"
#include "crc32_stream.h"
#include "ff.h"
#include <string.h>

static FATFS s_fs;
static FIL s_file;
static uint8_t s_data[1024];
static uint32_t s_snapshot[(ATE_TARGET_IMAGE_BYTES+sizeof(uint32_t)-1U)/sizeof(uint32_t)];
static const char *s_result="NOT_RUN";
static const char *s_deploy_result="NOT_RUN";
void App_TfPrintTrace(void)
{
    static const char *const names[]={"NONE","CMD16","DMA_START","CMD17","WAIT_DATA","BYTE_COUNT","WAIT_CARD","COMPLETE","CMD24","DMA_CONFIG","VALIDATE","TX_POLL","TX_BYTE_COUNT"};
    BspTfRxTrace t;
    BSP_TfGetTrace(&t);if (t.stage==BSP_TF_RX_NONE) {return;}
    (void)BSP_UartPrintf("[HOST_A] TF %s stage=%s lba=%lu done=%lu end=%lu fail=%lu irq_dma=%lu irq_sd=%lu\r\n",
        t.write ? "TX" : "RX",t.stage<=BSP_TF_TX_BYTE_COUNT ? names[t.stage] : "UNKNOWN",(unsigned long)t.lba,
        (unsigned long)t.dma_done,(unsigned long)t.data_end,(unsigned long)t.failed,
        (unsigned long)t.dma_irqs,(unsigned long)t.sdio_irqs);
    (void)BSP_UartPrintf("[HOST_A] TF SDIO STA=%08lX DCTRL=%08lX DCOUNT=%lu MASK=%08lX\r\n",
        (unsigned long)t.sd_sta,(unsigned long)t.sd_dctrl,(unsigned long)t.sd_dcount,(unsigned long)t.sd_mask);
    if (t.write)
    {
        (void)BSP_UartPrintf("[HOST_A] TF TX mode=POLLING words=%lu/128; RX remains DMA2_Stream6\r\n",(unsigned long)t.tx_words);
        return;
    }
    (void)BSP_UartPrintf("[HOST_A] TF DMA CR=%08lX NDTR=%lu FCR=%08lX HISR=%08lX; PFCTRL expects NDTR=65407 after 512B\r\n",
        (unsigned long)t.dma_cr,(unsigned long)t.dma_ndtr,(unsigned long)t.dma_fcr,(unsigned long)t.dma_hisr);
    (void)BSP_UartPrintf("[HOST_A] TF DMA_ERROR code=%08lX TE=%lu FE=%lu DME=%lu IRQ6=%08lX first=%08lX\r\n",
        (unsigned long)t.dma_error,(unsigned long)((t.dma_error&HAL_DMA_ERROR_TE)!=0U),
        (unsigned long)((t.dma_error&HAL_DMA_ERROR_FE)!=0U),(unsigned long)((t.dma_error&HAL_DMA_ERROR_DME)!=0U),
        (unsigned long)t.dma_irq_flags,(unsigned long)t.dma_first_error);
    (void)BSP_UartPrintf("[HOST_A] TF DMA_FIRST CR=%08lX NDTR=%lu FCR=%08lX; before HAL clears IRQ flags\r\n",
        (unsigned long)t.dma_first_cr,(unsigned long)t.dma_first_ndtr,(unsigned long)t.dma_first_fcr);
}

static uint32_t little32(const uint8_t *p)
{return (uint32_t)p[0]|((uint32_t)p[1]<<8U)|((uint32_t)p[2]<<16U)|((uint32_t)p[3]<<24U);}
static uint8_t verify(uint8_t snapshot,const char *path)
{
    FRESULT fs=FR_OK,close_result=FR_OK;UINT got;uint8_t opened=0U,pass=0U,log_ok=1U;
    uint32_t start=HAL_GetTick(),bytes=0U,crc=0U,sp=0U,reset=0U,source_bytes=0U;
    const uint8_t *source=App_DeployFixedImage(&source_bytes);uint8_t exact=1U;
    const char *stage="CARD_INIT";
    s_result="TEST_FAIL";memset(&s_file,0,sizeof(s_file));
    if (BSP_UartPrintf("[HOST_A] TF START mode=READ_ONLY path=%s; no card/target writes\r\n",path)!=HAL_OK) {log_ok=0U;}
    App_RuntimeProgress("TF_INIT",0U,ATE_TARGET_IMAGE_BYTES);
    if (BSP_TfInit()!=HAL_OK) {goto done;}
    stage="SOURCE";if (source==NULL || source_bytes!=ATE_TARGET_IMAGE_BYTES) {goto done;}
    if (BSP_UartPrintf("[HOST_A] TF CARD PASS type=%lu blocks=%lu block_bytes=512 bus=1bit data_hz=4000000 DMA2_Stream6\r\n",
        (unsigned long)BSP_TfCardType(),(unsigned long)BSP_TfBlocks())!=HAL_OK) {log_ok=0U;}
    stage="MOUNT";App_RuntimeProgress("TF_MOUNT",0U,ATE_TARGET_IMAGE_BYTES);
    fs=f_mount(&s_fs,"0:",1U);if (fs!=FR_OK) {goto done;}
    stage="FS_TYPE";if (s_fs.fs_type!=FS_FAT16 && s_fs.fs_type!=FS_FAT32) {goto done;}
    if (BSP_UartPrintf("[HOST_A] TF MOUNT PASS fs_type=%u; FAT16/32, SFN, read-only\r\n",(unsigned int)s_fs.fs_type)!=HAL_OK) {log_ok=0U;}
    stage="OPEN";fs=f_open(&s_file,path,FA_READ);if (fs!=FR_OK) {goto done;}opened=1U;
    stage="LENGTH";
    if (BSP_UartPrintf("[HOST_A] TF FILE bytes=%lu expected=%lu\r\n",(unsigned long)f_size(&s_file),(unsigned long)ATE_TARGET_IMAGE_BYTES)!=HAL_OK) {log_ok=0U;}
    if (f_size(&s_file)!=ATE_TARGET_IMAGE_BYTES) {goto done;}
    stage="READ";
    while (bytes<ATE_TARGET_IMAGE_BYTES)
    {
        uint32_t remaining=ATE_TARGET_IMAGE_BYTES-bytes;
        UINT request=(UINT)(remaining>sizeof(s_data) ? sizeof(s_data) : remaining);
        got=0U;fs=f_read(&s_file,s_data,request,&got);if (fs!=FR_OK || got!=request) {goto done;}
        if (bytes==0U) {sp=little32(s_data);reset=little32(s_data+4U);}
        if (memcmp(s_data,source+bytes,got)!=0) {exact=0U;}
        if (snapshot) {memcpy((uint8_t *)s_snapshot+bytes,s_data,got);}
        crc=Crc32_IeeeExtend(crc,s_data,got);bytes+=got;
        App_RuntimeProgress("TF_READ",bytes,ATE_TARGET_IMAGE_BYTES);
        if (bytes%4096U==0U || bytes==ATE_TARGET_IMAGE_BYTES)
        {if (BSP_UartPrintf("[HOST_A] TF READ bytes=%lu/%lu\r\n",(unsigned long)bytes,(unsigned long)ATE_TARGET_IMAGE_BYTES)!=HAL_OK) {log_ok=0U;}}
        HAL_Delay(1U);
    }
    stage="CHECK_IMAGE";
    if (BSP_UartPrintf("[HOST_A] TF CRC actual=0x%08lX expected=0x%08lX SP=0x%08lX RESET=0x%08lX byte_match=%s\r\n",
        (unsigned long)crc,(unsigned long)ATE_TARGET_IMAGE_CRC32,(unsigned long)sp,(unsigned long)reset,exact ? "YES" : "NO")!=HAL_OK) {log_ok=0U;}
    if (!exact || crc!=ATE_TARGET_IMAGE_CRC32 || sp!=ATE_TARGET_IMAGE_SP || reset!=ATE_TARGET_IMAGE_RESET) {goto done;}
    pass=1U;stage="COMPLETE";
done:
    /* Cleanup runs even when an earlier print/read failed. */
    if (opened) {close_result=f_close(&s_file);if (close_result!=FR_OK && pass) {pass=0U;stage="CLOSE";fs=close_result;}}
    (void)f_mount(NULL,"0:",0U);BSP_TfClose();
    if (BSP_TfError()!=0U) {App_TfPrintTrace();}
    App_RuntimeResultHint('T',stage);
    if (pass) {s_result=log_ok ? "PASS" : "LOG_FAIL";}
    if (BSP_UartPrintf("[HOST_A] TF summary result=%s stage=%s fatfs=%u close=%u sd_error=0x%08lX bytes=%lu/%lu elapsed_ms=%lu\r\n",
        s_result,stage,(unsigned int)fs,(unsigned int)close_result,(unsigned long)BSP_TfError(),
        (unsigned long)bytes,(unsigned long)ATE_TARGET_IMAGE_BYTES,(unsigned long)(HAL_GetTick()-start))!=HAL_OK)
    {s_result="LOG_FAIL";}
    return (uint8_t)(pass && !strcmp(s_result,"PASS"));
}
static uint8_t source_path(char path[17])
{
    AppTfSource source;App_RuntimeSelectedSnapshot(&source);
    if (!source.revision || !App_SelectedFileNameValid(source.name))
    {s_result="REFUSED";App_RuntimeResultHint('T',"SOURCE_NAME");return 0U;}
    memcpy(path,"0:/",3U);memcpy(path+3U,source.name,sizeof(source.name));path[16]=0;
    if (BSP_UartPrintf("[HOST_A] TF SELECTED path=%s revision=%lu manual=%u; full reference check required\r\n",
        path,(unsigned long)source.revision,(unsigned int)source.manual)!=HAL_OK)
    {s_result="LOG_FAIL";App_RuntimeResultHint('T',"SOURCE_LOG");return 0U;}
    return 1U;
}
uint8_t App_TfVerifyRun(void) {char path[17];return source_path(path) ? verify(0U,path) : 0U;}
const char *App_TfVerifyResult(void) {return s_result;}
uint8_t App_TfDeployRun(void)
{
    static const char *const names[]={"NOT_RUN","PASS","TEST_FAIL","REFUSED","RECOVERY_REQUIRED","RECOVERED","LOG_FAIL"};
    DeployResult result;DeployReport report;char path[17];
    s_deploy_result="REFUSED";
    if (App_DeployPending()!=0U)
    {(void)BSP_UartPrintf("[HOST_A] TF DEPLOY REFUSED_PENDING; snapshot retained, use q\r\n");return 0U;}
    if (!source_path(path)) {s_deploy_result=s_result;return 0U;}
    if (!verify(1U,path))
    {s_deploy_result=s_result;(void)BSP_UartPrintf("[HOST_A] TF DEPLOY result=%s stage=LOAD; no target access\r\n",s_deploy_result);return 0U;}
    /* All file IO, close and unmount precede any SWD operation. */
    if (BSP_UartPrintf("[HOST_A] TF DEPLOY SOURCE_READY path=%s bytes=%lu crc=0x%08lX; card closed, RAM snapshot\r\n",
        path,(unsigned long)ATE_TARGET_IMAGE_BYTES,(unsigned long)ATE_TARGET_IMAGE_CRC32)!=HAL_OK)
    {s_deploy_result="LOG_FAIL";return 0U;}
    App_RuntimeResultHint('D',"START");
    App_RuntimeProgress("TARGET_START",0U,ATE_TARGET_IMAGE_BYTES);
    result=App_DeployRunTf((const uint8_t *)s_snapshot,ATE_TARGET_IMAGE_BYTES);
    App_DeployGetReport(&report);App_RuntimeResultHint('D',report.stage);
    s_deploy_result=result<=DEPLOY_LOG_FAILED ? names[result] : "UNKNOWN";
    return (uint8_t)(result==DEPLOY_PASS);
}
const char *App_TfDeployResult(void) {return s_deploy_result;}
