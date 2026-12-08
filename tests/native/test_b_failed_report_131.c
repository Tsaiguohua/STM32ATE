#include "app_report.h"
#include "app_report_read.h"
#include "bsp_tf.h"
#include "ff.h"
#include <stdlib.h>
uint8_t g_report_io_log_fail;
#define ATE_NATIVE_REAL_REPORT_IO 1
#define main legacy_runtime_main
#include "test_screen_report_save_runtime.c"
#undef main

static FILE *media;
static uint32_t media_blocks,io_writes,io_inits,io_error;
static uint8_t media_ready,write_allowed,write_failed,read_failed;
static const char *io_mode;
HAL_StatusTypeDef BSP_TfInit(void)
{
    assert(!depth);++io_inits;write_allowed=media_ready=0U;io_error=0U;
    if (!strcmp(io_mode,"no_card")) {io_error=4U;return HAL_ERROR;}media_ready=1U;return HAL_OK;
}
void BSP_TfClose(void) {assert(!depth);media_ready=write_allowed=0U;}
void BSP_TfAllowWrite(uint8_t yes) {assert(!depth);write_allowed=media_ready && yes;}
uint8_t BSP_TfReady(void) {return media_ready;}
uint8_t BSP_TfWriteAllowed(void) {return write_allowed;}
uint32_t BSP_TfBlocks(void) {return media_blocks;}
uint32_t BSP_TfError(void) {return io_error;}
HAL_StatusTypeDef BSP_TfRead(uint8_t *out,uint32_t sector,uint32_t count)
{
    assert(!depth && media_ready && sector<media_blocks && count<=media_blocks-sector);
    assert(!fseek(media,(long)(sector*512U),SEEK_SET));return fread(out,512U,count,media)==count ? HAL_OK : HAL_ERROR;
}
HAL_StatusTypeDef BSP_TfWrite(const uint8_t *in,uint32_t sector,uint32_t count)
{
    assert(!depth && media_ready && write_allowed && sector<media_blocks && count<=media_blocks-sector);
    if (!strcmp(io_mode,"write_once") && !write_failed) {write_failed=1U;io_error=8U;return HAL_ERROR;}
    assert(!fseek(media,(long)(sector*512U),SEEK_SET));assert(fwrite(in,512U,count,media)==count);assert(!fflush(media));++io_writes;return HAL_OK;
}
FRESULT __real_f_read(FIL *file,void *out,UINT count,UINT *got);
FRESULT __wrap_f_read(FIL *file,void *out,UINT count,UINT *got)
{if (read_failed==1U) {read_failed=2U;return FR_DISK_ERR;}return __real_f_read(file,out,count,got);}
static void consume(uint8_t expected)
{uint8_t byte;assert(App_RuntimeTakeCommand(&byte) && byte==expected && App_RuntimeCommandEnter(byte));}
static void save_once(void)
{
    assert(App_RuntimeSubmitReportSave(s_job.id,last_checks.job_id));
    assert(!App_RuntimeSubmitReportSave(s_job.id,last_checks.job_id) && !App_RuntimeSubmit('o') && !App_RuntimeCommandEnter('o'));
    consume('o');(void)App_ReportRun();App_RuntimeCommandLeave('o');assert(!media_ready && !write_allowed && !s_job.blocks);
}
int main(int argc,char **argv)
{
    AppSaveReport report;AppReadReport history;AppChecksReport before;uint32_t writes_before;long size;
    assert(argc==3);io_mode=argv[2];media=fopen(argv[1],"r+b");assert(media && !fseek(media,0,SEEK_END));size=ftell(media);assert(size>0 && size%512==0);media_blocks=(uint32_t)(size/512);
    if (!setjmp(start_jump)) {App_RuntimeStart();}run_ui_once();assert(!s_job.id && !queued && !last_checks.valid);
    if (strcmp(io_mode,"fresh"))
    {
        assert(App_RuntimeCommandEnter('z'));memset(&last_checks,0,sizeof(last_checks));last_checks.valid=1U;last_checks.job_id=s_job.id;
        last_checks.revision=2U;last_checks.manual=1U;last_checks.passed=2U;last_checks.tf_ms=237U;last_checks.image_ms=12359U;last_checks.elapsed_ms=12612U;
        last_checks.image_bytes=21692U;last_checks.image_crc=0xEDF71F2FU;last_checks.image_complete=1U;
        last_checks.counter_before=1023754850U;last_checks.counter_after=1041186977U;
        strcpy(last_checks.name,"TARGET.BIN");strcpy(last_checks.result,"PASS");strcpy(last_checks.stage,"CHECKS_DONE");strcpy(last_checks.tf_result,"PASS");strcpy(last_checks.image_result,"PASS");
        if (!strcmp(io_mode,"failed_check"))
        {checks_result="TEST_FAIL";strcpy(last_checks.result,"TEST_FAIL");strcpy(last_checks.stage,"TF_CHECK");last_checks.passed=0U;
         strcpy(last_checks.tf_result,"TEST_FAIL");strcpy(last_checks.image_result,"NOT_RUN");
         last_checks.tf_ms=last_checks.elapsed_ms=11U;last_checks.image_ms=last_checks.image_bytes=last_checks.image_crc=last_checks.image_complete=0U;
         last_checks.counter_before=last_checks.counter_after=0U;}
        if (!strcmp(io_mode,"b_failed_check"))
        {
            s_source.revision=2U;s_source.manual=1U;checks_result="TEST_FAIL";
            strcpy(last_checks.result,"TEST_FAIL");strcpy(last_checks.stage,"B_CHECK");last_checks.passed=1U;
            strcpy(last_checks.tf_result,"PASS");strcpy(last_checks.image_result,"TEST_FAIL");
            last_checks.tf_ms=352U;last_checks.image_ms=30U;last_checks.elapsed_ms=382U;
            last_checks.image_bytes=last_checks.image_crc=last_checks.image_complete=0U;
            last_checks.counter_before=last_checks.counter_after=0U;
            App_RuntimeResultHint('V',"CONNECT_PROFILE");
        }
        App_RuntimeCommandLeave('z');before=last_checks;
        if (!strcmp(io_mode,"queue_fail")) {queue_fail=1U;assert(!App_RuntimeSubmitReportSave(s_job.id,last_checks.job_id));assert(!io_inits && !io_writes && !queued);queue_fail=0U;}
        if (!strcmp(io_mode,"stale")) {uint32_t view=s_job.id;checks_snapshot_race=1U;assert(!App_RuntimeSubmitReportSave(view,last_checks.job_id));assert(!io_inits && !io_writes && !queued);}
        if (!strcmp(io_mode,"log_fail")) {g_report_io_log_fail=1U;}
        save_once();App_ReportSnapshot(&report);
        if (!strcmp(io_mode,"no_card") || !strcmp(io_mode,"write_once"))
        {assert(strcmp(s_job.result,"PASS") && report.valid && !report.verified);io_mode="normal";save_once();App_ReportSnapshot(&report);}
        else if (!strcmp(io_mode,"log_fail")) {assert(!strcmp(s_job.result,"LOG_FAIL") && report.verified && report.published);}
        else {assert(!strcmp(s_job.result,"PASS"));}
        assert(report.verified && report.published && report.check_job_id==1U && report.job_id==s_job.id && !memcmp(&last_checks,&before,sizeof(before)));
        App_RuntimePrintStats();
    }
    else
    {assert(!App_RuntimeSubmitReportSave(0U,0U));App_ReportSnapshot(&report);assert(!report.valid && !last_checks.valid && !io_inits && !io_writes);}
    writes_before=io_writes;
    assert(App_RuntimeSubmit('e'));consume('e');
    if (!strcmp(io_mode,"reader_error")) {read_failed=1U;}
    (void)App_ReportReadRun();App_RuntimeCommandLeave('e');
    if (read_failed==2U)
    {assert(!strcmp(s_job.result,"TEST_FAIL") && !s_job.blocks && !media_ready && !write_allowed);assert(App_RuntimeSubmit('e'));consume('e');assert(App_ReportReadRun());App_RuntimeCommandLeave('e');}
    App_ReportReadSnapshot(&history);assert(!strcmp(s_job.result,"PASS") && history.format_ok && history.read_complete && !s_job.blocks);
    assert(history.check_id==1U && !strcmp(history.saved_firmware,"0.12.1-RSAVE-C64") && io_writes==writes_before);
    if (strcmp(argv[2],"fresh")) {assert(history.bytes==report.bytes && history.crc==report.crc && history.save_id==report.job_id && !memcmp(&last_checks,&before,sizeof(before)));}
    else {assert(!last_checks.valid && !report.valid && !io_writes && s_job.id==1U);}
    assert(!strcmp(history.saved_result,"TEST_FAIL"));
    assert(strstr(output,"passed=1/2\r\n") && strstr(output,"tf_result=PASS\r\n") && strstr(output,"b_result=TEST_FAIL\r\n"));
    if (!strcmp(argv[2],"fresh"))
    {
        uint32_t crc=history.crc,bytes=history.bytes;char path[20];strcpy(path,history.path);
        assert(!last_checks.valid && !report.valid && !io_writes);
        assert(App_RuntimeCommandEnter('z'));memset(&last_checks,0,sizeof(last_checks));last_checks.valid=1U;last_checks.job_id=s_job.id;
        last_checks.revision=s_source.revision;last_checks.manual=s_source.manual;last_checks.passed=2U;
        strcpy(last_checks.name,"TARGET.BIN");strcpy(last_checks.result,"PASS");strcpy(last_checks.stage,"CHECKS_DONE");
        strcpy(last_checks.tf_result,"PASS");strcpy(last_checks.image_result,"PASS");
        last_checks.image_bytes=21692U;last_checks.image_crc=0xEDF71F2FU;last_checks.image_complete=1U;
        checks_result="PASS";App_RuntimeResultHint('C',"CHECKS_DONE");App_RuntimeCommandLeave('z');
        assert(last_checks.job_id==2U && !strcmp(s_job.result,"PASS") && !io_writes);
        assert(App_RuntimeSubmit('e'));consume('e');assert(App_ReportReadRun());App_RuntimeCommandLeave('e');
        App_ReportReadSnapshot(&history);
        assert(!strcmp(history.saved_result,"TEST_FAIL") && history.crc==crc && history.bytes==bytes && !strcmp(history.path,path));
        assert(!strcmp(last_checks.result,"PASS") && last_checks.job_id==2U && !io_writes && s_job.id==3U);
    }
    App_RuntimePrintStats();assert(!media_ready && !write_allowed && !depth);assert(!fclose(media));
    printf("{\"bytes\":%lu,\"crc\":\"%08lX\",\"file\":\"%s\",\"save_id\":%lu,\"check_id\":%lu,\"stored_result\":\"%s\",\"current_job\":%lu,\"checks_ram_valid\":%u,\"save_ram_valid\":%u}\n",
        (unsigned long)history.bytes,(unsigned long)history.crc,history.path,(unsigned long)history.save_id,(unsigned long)history.check_id,history.saved_result,
        (unsigned long)s_job.id,last_checks.valid,report.valid);return 0;
}
