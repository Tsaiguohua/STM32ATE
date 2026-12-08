#include "app_tf_catalog.h"
#include "app_catalog_const64_profile.h"
#include "app_host_runtime.h"
#include "app_deploy.h"
#include "ate_target_image.h"
#include "bsp_tf.h"
#include "bsp_uart.h"
#include "crc32_stream.h"
#include "ff.h"
#include "FreeRTOS.h"
#include "task.h"
#include <string.h>

/* Only the job task accesses work/IO. UI receives a published value copy. */
static FATFS s_fs;
static DIR s_dir;
static FIL s_file;
static uint8_t s_data[512];
static AppTfCatalogReport s_work,s_published;
static const char *s_result="NOT_RUN";
static uint32_t s_started;
static uint8_t expired(void) {return (uint32_t)(HAL_GetTick()-s_started)>=APP_CATALOG_BUDGET_MS;}
static void stage(const char *text)
{
    uint32_t n=0U;
    while (n+1U<sizeof(s_work.stage) && text[n]) {s_work.stage[n]=text[n];++n;}
    s_work.stage[n]=0;
}
static uint32_t little32(const uint8_t *p)
{return (uint32_t)p[0]|((uint32_t)p[1]<<8U)|((uint32_t)p[2]<<16U)|((uint32_t)p[3]<<24U);}
static uint8_t upper(uint8_t c) {return c>='a' && c<='z' ? (uint8_t)(c-'a'+'A') : c;}
static uint8_t bin_name(const char *name)
{
    uint32_t n=0U,dot=0U;uint8_t c;
    while (n<13U && name[n])
    {
        c=upper((uint8_t)name[n]);
        if (c=='.') {if (dot || n==0U || n>8U) {return 0U;}dot=n;}
        else if (!((c>='A' && c<='Z') || (c>='0' && c<='9') || c=='_' || c=='-' || c=='$' || c=='~')) {return 0U;}
        ++n;
    }
    return n<13U && dot!=0U && n==dot+4U && upper((uint8_t)name[dot+1U])=='B' &&
        upper((uint8_t)name[dot+2U])=='I' && upper((uint8_t)name[dot+3U])=='N';
}
const char *App_TfCatalogFileStatus(uint8_t status)
{
    static const char *const names[]={"READ_OK","TOO_SMALL","SIZE_LIMIT","VECTOR_PROFILE","FILE_CHANGED","READ_ERROR"};
    return status<=CAT_FILE_IO ? names[status] : "UNKNOWN";
}
static FRESULT inspect(AppCatalogFile *entry)
{
    FRESULT fs,closed;UINT got;uint32_t reference_bytes=0U;uint8_t exact;
    const uint8_t *reference=App_DeployFixedImage(&reference_bytes);
    char path[17];
    if (entry->bytes<8U) {entry->status=CAT_FILE_SMALL;return FR_OK;}
    if (entry->bytes>APP_CATALOG_FILE_LIMIT) {entry->status=CAT_FILE_LIMIT;return FR_OK;}
    memcpy(path,"0:/",3U);memcpy(path+3U,entry->name,13U);path[16]=0;
    stage("OPEN_FILE");fs=f_open(&s_file,path,FA_READ);if (fs!=FR_OK) {entry->status=CAT_FILE_IO;return fs;}
    exact=reference!=NULL && reference_bytes==entry->bytes;
    if (f_size(&s_file)!=entry->bytes) {entry->status=CAT_FILE_CHANGED;fs=FR_INVALID_OBJECT;goto done;}
    stage("READ_FILE");
    while (entry->read_bytes<entry->bytes)
    {
        uint32_t left=entry->bytes-entry->read_bytes;UINT request=(UINT)(left>sizeof(s_data) ? sizeof(s_data) : left);
        if (expired()) {stage("BUDGET");fs=FR_TIMEOUT;entry->status=CAT_FILE_IO;goto done;}
        got=0U;fs=f_read(&s_file,s_data,request,&got);
        if (fs!=FR_OK || got!=request) {if (fs==FR_OK) {fs=FR_DISK_ERR;}entry->status=CAT_FILE_IO;goto done;}
        if (!entry->read_bytes) {entry->sp=little32(s_data);entry->reset=little32(s_data+4U);}
        if (exact && memcmp(s_data,reference+entry->read_bytes,got)) {exact=0U;}
        entry->crc=Crc32_IeeeExtend(entry->crc,s_data,got);entry->read_bytes+=got;
        App_RuntimeProgress("CAT_READ",entry->read_bytes,entry->bytes);HAL_Delay(1U);
    }
    if (expired()) {stage("BUDGET");fs=FR_TIMEOUT;entry->status=CAT_FILE_IO;goto done;}
    entry->read_complete=1U;
    entry->vectors_supported=(uint8_t)(!(entry->sp&7U) && entry->sp>0x20000000U && entry->sp<=0x20020000U &&
        (entry->reset&1U) && (entry->reset&~1U)>=0x08000008U && (entry->reset&~1U)<0x08000000U+entry->bytes);
    entry->fixed_match=(uint8_t)(exact && entry->vectors_supported && entry->bytes==ATE_TARGET_IMAGE_BYTES &&
        entry->sp==ATE_TARGET_IMAGE_SP && entry->reset==ATE_TARGET_IMAGE_RESET && entry->crc==ATE_TARGET_IMAGE_CRC32);
    entry->status=entry->vectors_supported ? CAT_FILE_OK : CAT_FILE_VECTOR;
done:
    closed=f_close(&s_file);
    if (closed!=FR_OK) {s_work.file_close=(uint8_t)closed;if (fs==FR_OK) {stage("CLOSE_FILE");fs=closed;entry->status=CAT_FILE_IO;}}
    return fs;
}
uint8_t App_TfCatalogRun(void)
{
    JobGuard owner;FILINFO info;FRESULT fs=FR_OK,closed=FR_OK;uint8_t opened=0U,pass=0U,log_ok=1U;
    App_RuntimeSnapshot(&owner);
    if (owner.state!=JOB_RUNNING || owner.command!='n' || owner.blocks || App_DeployPending()) {s_result="REFUSED";return 0U;}
    memset(&s_work,0,sizeof(s_work));memset(&s_dir,0,sizeof(s_dir));memset(&s_file,0,sizeof(s_file));
    s_work.job_id=owner.id;s_started=HAL_GetTick();s_result="TEST_FAIL";stage("CARD_INIT");
    if (BSP_UartPrintf("[HOST_A] CATALOG START mode=READ_ONLY root=0:/ max_files=8 max_bytes=32768; no target access\r\n")!=HAL_OK) {log_ok=0U;}
    App_RuntimeProgress("CAT_INIT",0U,0U);
    if (BSP_TfInit()!=HAL_OK) {goto done;}
    stage("MOUNT");fs=f_mount(&s_fs,"0:",1U);if (fs!=FR_OK) {goto done;}
    stage("FS_TYPE");if (s_fs.fs_type!=FS_FAT16 && s_fs.fs_type!=FS_FAT32) {fs=FR_NO_FILESYSTEM;goto done;}
    stage("OPEN_DIR");fs=f_opendir(&s_dir,"0:/");if (fs!=FR_OK) {goto done;}opened=1U;
    for (;;)
    {
        AppCatalogFile *entry;
        if (expired()) {stage("BUDGET");fs=FR_TIMEOUT;goto done;}
        if (s_work.scanned>=APP_CATALOG_DIR_ITEMS) {s_work.limited=1U;break;}
        stage("READ_DIR");fs=f_readdir(&s_dir,&info);if (fs!=FR_OK) {goto done;}
        if (!info.fname[0]) {break;}++s_work.scanned;
        if ((info.fattrib&(AM_DIR|AM_HID|AM_SYS)) || !bin_name(info.fname)) {continue;}
        if (s_work.count==APP_CATALOG_FILES) {s_work.limited=1U;break;}
        entry=&s_work.files[s_work.count++];memcpy(entry->name,info.fname,sizeof(entry->name));entry->name[12]=0;entry->bytes=info.fsize;
        fs=inspect(entry);if (fs!=FR_OK) {goto done;}
        if (BSP_UartPrintf("[HOST_A] CATALOG FILE index=%lu name=%s bytes=%lu crc=%08lX complete=%u vector=%u fixed=%u status=%s\r\n",
            (unsigned long)(s_work.count-1U),entry->name,(unsigned long)entry->bytes,(unsigned long)entry->crc,
            (unsigned int)entry->read_complete,(unsigned int)entry->vectors_supported,(unsigned int)entry->fixed_match,App_TfCatalogFileStatus(entry->status))!=HAL_OK) {log_ok=0U;}
    }
    pass=1U;stage(s_work.limited ? "CAT_LIMIT" : "CAT_READY");
done:
    if (opened) {closed=f_closedir(&s_dir);s_work.dir_close=(uint8_t)closed;if (closed!=FR_OK && pass) {pass=0U;stage("CLOSE_DIR");fs=closed;}}
    (void)f_mount(NULL,"0:",0U);BSP_TfClose();s_work.sd_error=BSP_TfError();s_work.fatfs=(uint8_t)fs;
    if (s_work.sd_error) {pass=0U;}
    s_result=pass ? (log_ok ? "PASS" : "LOG_FAIL") : "TEST_FAIL";s_work.elapsed_ms=(uint32_t)(HAL_GetTick()-s_started);
    if (BSP_UartPrintf("[HOST_A] CATALOG summary result=%s stage=%s files=%lu scanned=%lu limited=%u fatfs=%u close=%u/%u sd=%08lX ms=%lu\r\n",
        s_result,s_work.stage,(unsigned long)s_work.count,(unsigned long)s_work.scanned,(unsigned int)s_work.limited,(unsigned int)s_work.fatfs,
        (unsigned int)s_work.file_close,(unsigned int)s_work.dir_close,(unsigned long)s_work.sd_error,(unsigned long)s_work.elapsed_ms)!=HAL_OK) {s_result="LOG_FAIL";}
    s_work.result=(uint8_t)(!strcmp(s_result,"PASS") ? CAT_RESULT_PASS : !strcmp(s_result,"LOG_FAIL") ? CAT_RESULT_LOG_FAIL : CAT_RESULT_FAILED);
    s_work.valid=1U;App_RuntimeResultHint('T',s_work.stage);
    App_RuntimeProgress(s_work.stage,s_work.count,s_work.count);
    taskENTER_CRITICAL();s_published=s_work;taskEXIT_CRITICAL();
    return (uint8_t)(s_work.result==CAT_RESULT_PASS);
}
const char *App_TfCatalogResult(void) {return s_result;}
void App_TfCatalogSnapshot(AppTfCatalogReport *report)
{taskENTER_CRITICAL();*report=s_published;taskEXIT_CRITICAL();}
