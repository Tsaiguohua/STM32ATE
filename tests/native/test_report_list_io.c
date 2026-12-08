/* Actual runtime/queue, catalog/read engines and FatFs; modeled kernel/media. */
#define ATE_NATIVE_LIST_IO 1
#include "test_report_list_save_io.c"
#undef main
FRESULT __real_f_stat(const TCHAR *path,FILINFO *info);
FRESULT __wrap_f_stat(const TCHAR *path,FILINFO *info)
{
    static uint32_t calls;
    ++calls;
    if (!strcmp(io_mode,"stat_fail") && calls==128U) {return FR_DISK_ERR;}
    if (!strcmp(io_mode,"budget")) {tick+=15000U;}
    return __real_f_stat(path,info);
}
static void scan(void)
{assert(App_RuntimeSubmit('y'));consume('y');(void)App_ReportListRun();App_RuntimeCommandLeave('y');assert(!media_ready && !write_allowed && !io_writes);}
int main(int argc,char **argv)
{
    AppReportList list;AppReadReport read;uint32_t catalog_id,slot,words[128];long size;
    assert(argc==3);io_mode=argv[2];media=fopen(argv[1],"r+b");assert(media && !fseek(media,0,SEEK_END));size=ftell(media);assert(size>0 && size%512==0);media_blocks=(uint32_t)(size/512);
    memset(words,0xA5,sizeof(words)); /* unrelated state marker */
    if (!setjmp(start_jump)) {App_RuntimeStart();}run_ui_once();
    if (!strcmp(io_mode,"log_start")) {g_list_log_fail=1U;}
    if (!strcmp(io_mode,"log_summary")) {g_list_log_fail=2U;}
    if (!strcmp(io_mode,"tick_wrap")) {tick=0xFFFFFFF0U;}
    scan();App_ReportListSnapshot(&list);catalog_id=list.job_id;
    if (!strcmp(io_mode,"stat_fail") || !strcmp(io_mode,"budget") || !strcmp(io_mode,"log_start") || !strcmp(io_mode,"log_summary"))
    {
        assert(strcmp(list.result,"PASS") && !App_RuntimeSubmitReportRead(s_job.id,catalog_id,0U));
        if (!strcmp(io_mode,"stat_fail")) {assert(list.count==2U && list.fatfs==FR_DISK_ERR);}
        if (!strcmp(io_mode,"budget")) {assert(!strcmp(list.stage,"BUDGET"));}
        if (!strcmp(io_mode,"log_start")) {assert(!io_inits && !strcmp(list.result,"LOG_FAIL"));}
        if (!strcmp(io_mode,"log_summary")) {assert(list.count==3U && !strcmp(list.result,"LOG_FAIL"));}
        io_mode="normal";scan();App_ReportListSnapshot(&list);assert(!strcmp(list.result,"PASS") && list.count==3U);goto done;
    }
    if (!strcmp(io_mode,"no_card"))
    {assert(!strcmp(list.result,"TEST_FAIL") && !strcmp(list.stage,"CARD_INIT") && !s_job.blocks);io_mode="normal";scan();App_ReportListSnapshot(&list);assert(!strcmp(list.result,"PASS"));goto done;}
    assert(!strcmp(list.result,"PASS") && list.valid && !s_job.blocks);
    if (!strcmp(io_mode,"empty")) {assert(!list.count && !App_RuntimeSubmitReportRead(s_job.id,catalog_id,0U));goto done;}
    if (!strcmp(io_mode,"max")) {assert(list.count==128U && list.present[15]==255U);goto done;}
    assert(list.count==3U);
    if (!strcmp(io_mode,"invalid_size") || !strcmp(io_mode,"directory"))
    {assert(!App_RuntimeSubmitReportRead(s_job.id,catalog_id,2U));goto done;}
    if (!strcmp(io_mode,"changed") || !strcmp(io_mode,"removed"))
    {
        uint8_t boot[512];uint32_t reserved,fat,root;uint8_t changed[4]={1U,0U,0U,0U};
        assert(!fseek(media,0,SEEK_SET) && fread(boot,1,512,media)==512U);
        reserved=(uint32_t)boot[14]|((uint32_t)boot[15]<<8U);
        fat=(uint32_t)boot[36]|((uint32_t)boot[37]<<8U)|((uint32_t)boot[38]<<16U)|((uint32_t)boot[39]<<24U);root=(reserved+2U*fat)*512U;
        assert(!fseek(media,(long)(root+4U*32U+(!strcmp(io_mode,"changed") ? 28U : 0U)),SEEK_SET));
        if (!strcmp(io_mode,"changed")) {assert(fwrite(changed,1,4,media)==4U);}else {assert(fputc(0xE5,media)!=EOF);}assert(!fflush(media));
    }
    for (slot=0U;slot<3U;slot+=2U)
    {
        assert(App_RuntimeSubmitReportRead(s_job.id,catalog_id,slot));consume('e');
        if (!strcmp(io_mode,"read_fail") && slot==0U) {read_failed=1U;}
        (void)App_ReportReadRun();App_RuntimeCommandLeave('e');App_ReportReadSnapshot(&read);
        assert(!media_ready && !write_allowed && !io_writes && !s_job.blocks && read.slot==slot);
        if ((!strcmp(io_mode,"changed") || !strcmp(io_mode,"removed")) && slot==2U)
        {assert(strcmp(read.result,"PASS") && !read.read_complete);assert(!strcmp(read.stage,!strcmp(io_mode,"changed") ? "REPORT_CHANGED" : "SELECTED_STAT"));goto done;}
        if (!strcmp(io_mode,"bad_format") && slot==2U)
        {assert(!strcmp(read.result,"TEST_FAIL") && !strcmp(read.stage,"REPORT_FORMAT"));goto done;}
        if (read_failed==2U && slot==0U)
        {assert(!strcmp(read.result,"TEST_FAIL"));assert(App_RuntimeSubmitReportRead(s_job.id,catalog_id,slot));consume('e');assert(App_ReportReadRun());App_RuntimeCommandLeave('e');App_ReportReadSnapshot(&read);}
        assert(!strcmp(read.result,"PASS") && read.read_complete && read.format_ok);
        assert(!strcmp(read.saved_result,slot==2U ? "TEST_FAIL" : "PASS"));
        assert(!last_checks.valid); /* Viewing historical PASS never creates current checks. */
    }
    assert(App_RuntimeSubmit('e'));consume('e');assert(App_ReportReadRun());App_RuntimeCommandLeave('e');App_ReportReadSnapshot(&read);assert(read.slot==2U);
done:
    assert(!io_writes && !depth && !s_job.blocks && !media_ready && !write_allowed && !last_checks.valid);
    App_RuntimePrintStats();assert(words[0]==0xA5A5A5A5U && !fclose(media));puts("Catalog/selected/history real FatFs integration PASS; zero target/media writes.");return 0;
}
