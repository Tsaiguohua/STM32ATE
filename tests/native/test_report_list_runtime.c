#include "app_host_runtime.h"
#include "app_baseline.h"
#include "app_panel.h"
#include "app_deploy.h"
#include "app_swd_test.h"
#include "app_image_verify.h"
#include "bsp_board.h"
#include "bsp_uart.h"
#include "FreeRTOS.h"
#include "ate_config.h"
#include "app_checks_const64_profile.h"
#include <assert.h>
#include <setjmp.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include "../../App/Src/app_host_runtime_report_list_const64.c"
static AppTfCatalogReport catalog;
#ifndef ATE_NATIVE_REAL_REPORT_IO
static AppReportList list;
static uint8_t list_race;
void App_ReportListSnapshot(AppReportList *out)
{*out=list;if (list_race) {list_race=0U;assert(JobGuard_Start(&s_job,'v',0U,0U));JobGuard_Finish(&s_job,"PASS",0U,0U);}}
const char *App_ReportListResult(void) {return "PASS";}
void App_ReportListPrintLast(void) {}
#endif
static AppChecksReport last_checks;
static uint8_t checks_snapshot_race;
void App_ChecksSnapshot(AppChecksReport *out)
{
    *out=last_checks;
    if (checks_snapshot_race) {checks_snapshot_race=0U;assert(JobGuard_Start(&s_job,'v',0U,0U));JobGuard_Finish(&s_job,"PASS",0U,0U);}
}
static uint8_t change_job_during_snapshot;
static jmp_buf start_jump;
static jmp_buf ui_jump;
static void (*ui_entry)(void *);
static uint8_t inside_ui,fail_panel,no_touch;
static uint32_t panel_starts,color_tests,panel_polls;
static char output[16384];
static uint32_t tick,depth,irq,tasks,delay_ticks;
static uint8_t enqueue_at_finish;
static uint32_t enqueue_catalog;
static uint8_t queued,queue_byte,queue_fail,file_active,deploy_pending;
static int scheduler;
static SwdTestReport old;
static ImageVerifyReport image;
static DeployReport deploy;
static const char *tf_result="PASS",*checks_result="PASS";
const char *App_ChecksResult(void) {return checks_result;}
static uint32_t check_prints,report_prints,history_prints;
#ifndef ATE_NATIVE_REAL_REPORT_IO
const char *App_ReportReadResult(void) {return checks_result;}
void App_ReportReadPrintLast(void) {++history_prints;}
#endif
void App_ChecksPrintLast(void) {++check_prints;}
#ifndef ATE_NATIVE_REAL_REPORT_IO
const char *App_ReportResult(void) {return checks_result;}
void App_ReportPrintLast(void) {++report_prints;}
#endif
uint32_t HAL_GetTick(void) {return tick;}
uint32_t __get_IPSR(void) {return irq;}
void Mock_Enter(void) {++depth;}
void Mock_Exit(void)
{
    assert(depth);--depth;
    if (!depth && enqueue_at_finish && s_job.state==JOB_DONE)
    {enqueue_at_finish=0U;assert(App_RuntimeSubmitReportRead(s_job.id,enqueue_catalog,0U));}
}
BaseType_t xTaskGetSchedulerState(void) {return scheduler;}
void vTaskDelay(TickType_t n) {delay_ticks=n;tick+=n;if (inside_ui) {longjmp(ui_jump,1);}}
TickType_t xTaskGetTickCount(void) {return tick;}
uint32_t uxTaskGetStackHighWaterMark(TaskHandle_t task) {(void)task;return 123U;}
TaskHandle_t xTaskCreateStatic(void (*entry)(void *),const char *name,uint32_t words,void *arg,uint32_t priority,StackType_t *stack,StaticTask_t *tcb)
{(void)arg;assert(words==2048U && stack && (priority==1U || priority==2U));if (!strcmp(name,"ATE_UI")) {assert(priority==2U);ui_entry=entry;}else {assert(!strcmp(name,"ATE_JOB") && priority==1U);}++tasks;return tcb;}
void vTaskStartScheduler(void) {scheduler=taskSCHEDULER_RUNNING;longjmp(start_jump,1);}
QueueHandle_t xQueueCreateStatic(uint32_t count,uint32_t item,uint8_t *data,StaticQueue_t *storage) {assert(count==1U && item==1U && data);return storage;}
BaseType_t xQueueSend(QueueHandle_t queue,const void *item,TickType_t wait) {(void)queue;assert(wait==0U);if (queued || queue_fail) {return pdFALSE;}queue_byte=*(uint8_t *)item;queued=1U;return pdTRUE;}
BaseType_t xQueueReceive(QueueHandle_t queue,void *item,TickType_t wait) {(void)queue;assert(wait==0U);if (!queued) {return pdFALSE;}*(uint8_t *)item=queue_byte;queued=0U;return pdTRUE;}
SemaphoreHandle_t xSemaphoreCreateMutexStatic(StaticSemaphore_t *storage) {return storage;}
BaseType_t xSemaphoreTake(SemaphoreHandle_t mutex,TickType_t wait) {assert(mutex && wait==1000U);return pdTRUE;}
BaseType_t xSemaphoreGive(SemaphoreHandle_t mutex) {assert(mutex);return pdTRUE;}
void BSP_BoardFatal(AteFaultCode code) {(void)code;assert(!"unexpected fatal");}
HAL_StatusTypeDef BSP_UartPrintf(const char *format,...)
{char buffer[192];int n;va_list args;va_start(args,format);n=vsnprintf(buffer,sizeof(buffer),format,args);va_end(args);assert(n>=0 && n<(int)sizeof(buffer));assert(strlen(output)+(size_t)n<sizeof(output));strcat(output,buffer);
#if defined(ATE_NATIVE_REAL_REPORT_IO)
    {extern uint8_t g_list_log_fail;
     if ((g_list_log_fail==1U && strstr(buffer,"REPORT_LIST START")) || (g_list_log_fail==2U && strstr(buffer,"REPORT_LIST summary")))
     {g_list_log_fail=0U;return HAL_ERROR;}}
    {extern uint8_t g_report_io_log_fail;if (g_report_io_log_fail && strstr(buffer,"REPORT summary")) {g_report_io_log_fail=0U;return HAL_ERROR;}}
#endif
    return HAL_OK;}
void App_BaselinePoll(void) {}
void App_PanelStart(void)
{
    uint32_t count=panel_starts;
    assert(!depth);++panel_starts;
    assert(!App_RuntimeCommandEnter('e') && !App_RuntimeSubmit('e') && !App_RuntimeCommandEnter('o') && !App_RuntimeSubmit('z') && !App_RuntimeCommandEnter('z') && !App_RuntimeSubmit('n') && !App_RuntimeCommandEnter('n') && !App_RuntimeSubmit('v') && !App_RuntimeCommandEnter('v') && !App_RuntimeSubmit('t') && !App_RuntimeCommandEnter('t') && !App_RuntimeCommandEnter('f') && !App_RuntimeSubmit('f') && !App_RuntimeCommandEnter('q'));
    App_RuntimePanelRequest();assert(panel_starts==count+1U);
}
void App_PanelColorTest(void)
{++color_tests;assert(!App_RuntimeCommandEnter('v') && !App_RuntimeSubmit('v') && !App_RuntimePanelColorRequest());}
void App_PanelPoll(void) {++panel_polls;}
uint8_t App_PanelReady(void) {return panel_starts!=0U && !fail_panel;}
uint8_t App_PanelTouchReady(void) {return App_PanelReady() && !no_touch;}
void App_SwdTestGetReport(SwdTestReport *report) {*report=old;}
uint8_t App_DeployPending(void) {return deploy_pending;}
uint8_t App_FileTransferActive(void) {return file_active;}
void App_DeployGetReport(DeployReport *report) {*report=deploy;}
void App_ImageVerifyGetReport(ImageVerifyReport *report) {*report=image;}
void App_TfCatalogSnapshot(AppTfCatalogReport *report)
{
    assert(!depth);*report=catalog;
    if (change_job_during_snapshot) {change_job_during_snapshot=0U;assert(JobGuard_Start(&s_job,'v',0U,tick));}
}
const char *App_TfCatalogResult(void) {return tf_result;}
const char *App_TfVerifyResult(void) {return tf_result;}
const char *App_TfPrepareResult(void) {return tf_result;}
const char *App_TfDeployResult(void) {return tf_result;}
static void run_ui_once(void)
{assert(ui_entry);if (!setjmp(ui_jump)) {inside_ui=1U;ui_entry(NULL);}inside_ui=0U;}
int main(int argc,char **argv)
{
    AppUiFeedback feedback;JobGuard snapshot;uint8_t command;uint32_t id;
    const char *volatile mode=argc>1 ? argv[1] : "normal";
    if (!strcmp(mode,"tick_wrap")) {tick=0xFFFFFFF0U;}
    fail_panel=!strcmp(mode,"auto_init_fail");no_touch=!strcmp(mode,"no_touch");
    if (!setjmp(start_jump)) {App_RuntimeStart();}
    assert(tasks==2U && !depth && strstr(output,"profile=REPORT_LIST_CONST64; panel=AUTO"));
    App_RuntimeSnapshot(&snapshot);assert(!snapshot.id && snapshot.state==JOB_IDLE && !queued && !panel_starts);
    assert(!App_RuntimeSubmit('v') && !App_RuntimeSubmit('t') && !App_RuntimeSubmit('f') && !App_RuntimeSubmit('q'));
    assert(!App_RuntimeCommandEnter('v') && !App_RuntimeCommandEnter('t') && !App_RuntimeCommandEnter('f') && !App_RuntimeCommandEnter('q'));
    if (!strcmp(mode,"duplicate_h")) {App_RuntimePanelRequest();App_RuntimePanelRequest();}
    run_ui_once();assert(panel_starts==1U && panel_polls==1U && !queued && !depth);
    App_RuntimeSnapshot(&snapshot);assert(!snapshot.id && snapshot.state==JOB_IDLE && !strcmp(snapshot.result,"NOT_RUN"));
    run_ui_once();assert(panel_starts==1U && !queued); /* No repeated automatic initialization. */
#ifndef ATE_NATIVE_REAL_REPORT_IO
    if (!strncmp(mode,"list_",5U))
    {
        uint32_t slot=0U,bytes=0U,view,cat;
        if (!strcmp(mode,"list_wrap")) {s_job.id=0xFFFFFFFEU;}
        assert(JobGuard_ReadOnlyCommand('y') && App_RuntimeSubmit('y'));
        assert(!App_RuntimeSubmit('y') && !App_RuntimeCommandEnter('y'));
        assert(App_RuntimeTakeCommand(&command) && command=='y' && App_RuntimeCommandEnter(command));
        list.valid=1U;list.job_id=s_job.id;list.count=1U;list.present[0]=1U;list.size[0]=457U;strcpy(list.result,"PASS");
        App_RuntimeResultHint('H',"REPORT_LIST_DONE");App_RuntimeCommandLeave('y');view=cat=s_job.id;
        assert(!App_RuntimeSubmitReportRead(view,cat,128U) && !App_RuntimeSubmitReportRead(view,cat+1U,0U));
        assert(!App_RuntimeSubmitReportRead(view-1U,cat,0U));
        if (!strcmp(mode,"list_directory")) {list.directory[0]=1U;assert(!App_RuntimeSubmitReportRead(view,cat,0U));return 0;}
        if (!strcmp(mode,"list_size")) {list.size[0]=1024U;assert(!App_RuntimeSubmitReportRead(view,cat,0U));return 0;}
        if (!strcmp(mode,"list_invalid")) {strcpy(list.result,"TEST_FAIL");assert(!App_RuntimeSubmitReportRead(view,cat,0U));return 0;}
        if (!strcmp(mode,"list_race")) {list_race=1U;assert(!App_RuntimeSubmitReportRead(view,cat,0U) && !queued);return 0;}
        if (!strcmp(mode,"list_pending") || !strcmp(mode,"list_file") || !strcmp(mode,"list_legacy"))
        {s_job.blocks=!strcmp(mode,"list_file") ? JOB_BLOCK_FILE : !strcmp(mode,"list_legacy") ? JOB_BLOCK_LEGACY : JOB_BLOCK_DEPLOY;assert(!App_RuntimeSubmitReportRead(view,cat,0U));return 0;}
        if (!strcmp(mode,"list_init")) {App_RuntimePanelRequest();assert(!App_RuntimeSubmitReportRead(view,cat,0U));run_ui_once();}
        if (!strcmp(mode,"list_queue_fail")) {queue_fail=1U;assert(!App_RuntimeSubmitReportRead(view,cat,0U) && !s_read_bound && !queued);queue_fail=0U;view=s_job.id;}
        assert(App_RuntimeSubmitReportRead(view,cat,0U) && s_read_bound);
        assert(!App_RuntimeCommandEnter('e') && s_read_bound); /* rejected serial e preserves binding */
        assert(!App_RuntimeSubmitReportRead(s_job.id,cat,0U) && s_read_bound);
        assert(App_RuntimeTakeCommand(&command) && App_RuntimeCommandEnter(command));
        assert(App_RuntimeReportSelection(&slot,&bytes) && slot==0U && bytes==457U);
        if (!strcmp(mode,"list_finish_race"))
        {
            enqueue_catalog=cat;enqueue_at_finish=1U;App_RuntimeCommandLeave('e');
            assert(queued && s_read_bound && s_read_job==s_job.id);
            assert(App_RuntimeTakeCommand(&command) && App_RuntimeCommandEnter(command));
            assert(App_RuntimeReportSelection(&slot,&bytes));App_RuntimeCommandLeave('e');assert(!s_read_bound && !depth);return 0;
        }
        App_RuntimeCommandLeave('e');assert(!s_read_bound);
        assert(App_RuntimeSubmitReportRead(s_job.id,cat,0U));
        assert(App_RuntimeTakeCommand(&command) && App_RuntimeCommandEnter(command));App_RuntimeCommandLeave('e');
        assert(App_RuntimeCommandEnter('e'));assert(!App_RuntimeReportSelection(&slot,&bytes));App_RuntimeCommandLeave('e');
        assert(!s_read_bound && !queued && !depth);puts("Catalog/selection owner, stale, duplicate, serial, cleanup PASS");return 0;
    }
#endif
    if (!strncmp(mode,"bound_",6U))
    {
        assert(!App_RuntimeSubmit('o'));
        if (!strcmp(mode,"bound_no_report")) {assert(!App_RuntimeSubmitReportSave(s_job.id,0U) && !queued && !s_job.id);return 0;}
        if (!strcmp(mode,"bound_wrap")) {s_job.id=0xFFFFFFFEU;}
        assert(App_RuntimeCommandEnter('z'));last_checks.valid=1U;last_checks.job_id=s_job.id;
        strcpy(last_checks.name,"TARGET.BIN");strcpy(last_checks.result,"PASS");checks_result="PASS";
        App_RuntimeCommandLeave('z');id=s_job.id;
        if (!strcmp(mode,"bound_stale_check")) {assert(!App_RuntimeSubmitReportSave(id,last_checks.job_id+1U));return 0;}
        if (!strcmp(mode,"bound_stale_view")) {assert(!App_RuntimeSubmitReportSave(id-1U,last_checks.job_id));return 0;}
        if (!strcmp(mode,"bound_race")) {checks_snapshot_race=1U;assert(!App_RuntimeSubmitReportSave(id,last_checks.job_id) && !queued);return 0;}
        if (!strcmp(mode,"bound_busy")) {assert(App_RuntimeCommandEnter('v'));assert(!App_RuntimeSubmitReportSave(s_job.id,last_checks.job_id));return 0;}
        if (!strcmp(mode,"bound_pending") || !strcmp(mode,"bound_legacy") || !strcmp(mode,"bound_file"))
        {s_job.blocks=!strcmp(mode,"bound_pending") ? JOB_BLOCK_DEPLOY : !strcmp(mode,"bound_legacy") ? JOB_BLOCK_LEGACY : JOB_BLOCK_FILE;assert(!App_RuntimeSubmitReportSave(id,last_checks.job_id));return 0;}
        if (!strcmp(mode,"bound_init")) {App_RuntimePanelRequest();assert(!App_RuntimeSubmitReportSave(id,last_checks.job_id));run_ui_once();}
        if (!strcmp(mode,"bound_failed_checks")) {strcpy(last_checks.result,"TEST_FAIL");}
        if (!strcmp(mode,"bound_queue_fail"))
        {queue_fail=1U;assert(!App_RuntimeSubmitReportSave(id,last_checks.job_id));assert(!queued && !strcmp(s_job.result,"NOT_STARTED"));queue_fail=0U;id=s_job.id;}
        assert(App_RuntimeSubmitReportSave(id,last_checks.job_id));assert(s_job.command=='o' && s_job.state==JOB_QUEUED);
        assert(!App_RuntimeSubmitReportSave(id,last_checks.job_id) && !App_RuntimeCommandEnter('o') && !App_RuntimeSubmit('o') && !App_RuntimeSubmit('e'));
        assert(App_RuntimeTakeCommand(&command) && command=='o' && App_RuntimeCommandEnter(command));
        App_RuntimeResultHint('R',"REPORT_DONE");App_RuntimeCommandLeave('o');App_RuntimeUiSnapshot(&feedback);
        assert(feedback.source=='R' && !feedback.job.blocks && !strcmp(feedback.job.result,"PASS"));
        assert(last_checks.job_id==(!strcmp(mode,"bound_wrap") ? 0xFFFFFFFFU : 1U));
        assert(!depth);puts("Bound report save: ids, owner, stale/race, pending, queue, duplicate and wrap PASS");return 0;
    }
    if (!strncmp(mode,"ui_read_",8U))
    {
        if (!strcmp(mode,"ui_read_pending")) {deploy_pending=1U;assert(App_RuntimeCommandEnter('j'));s_job.blocks=JOB_BLOCK_DEPLOY;assert(!App_RuntimeSubmit('e'));}
        else if (!strcmp(mode,"ui_read_queue_fail")) {queue_fail=1U;assert(!App_RuntimeSubmit('e'));assert(s_job.state==JOB_DONE && !strcmp(s_job.result,"NOT_STARTED"));}
        else
        {
            assert(App_RuntimeSubmit('e'));assert(!App_RuntimeSubmit('e') && !App_RuntimeSubmit('f') && !App_RuntimeCommandEnter('e'));
            assert(App_RuntimeTakeCommand(&command) && command=='e' && App_RuntimeCommandEnter(command));
            assert(!App_RuntimeSubmit('e') && !App_RuntimeSubmit('z'));
            App_RuntimeResultHint('H',"HISTORY_DONE");checks_result="PASS";App_RuntimeCommandLeave('e');
            App_RuntimeSnapshot(&snapshot);assert(snapshot.id==1U && snapshot.state==JOB_DONE && !snapshot.blocks && !strcmp(snapshot.result,"PASS"));
            assert(!App_RuntimeSubmit('o'));App_RuntimePrintStats();assert(history_prints==1U);
        }
        assert(!depth);puts("UI e single queue / claim / owner / pending / failure cleanup PASS");return 0;
    }
    if (!strncmp(mode,"history_",8U))
    {
        assert(JobGuard_ReadOnlyCommand('e'));
        if (!strcmp(mode,"history_pending") || !strcmp(mode,"history_legacy") || !strcmp(mode,"history_file"))
        {
            if (!strcmp(mode,"history_pending")) {deploy_pending=1U;}
            if (!strcmp(mode,"history_legacy")) {old.pending_restore=1U;}
            if (!strcmp(mode,"history_file")) {file_active=1U;}
            assert(!App_RuntimeCommandEnter('e'));assert(!s_job.id);
        }
        else if (!strcmp(mode,"history_busy"))
        {assert(App_RuntimeCommandEnter('z'));assert(!App_RuntimeCommandEnter('e'));assert(s_job.id==1U && s_job.command=='z');}
        else if (!strcmp(mode,"history_queued"))
        {assert(App_RuntimeSubmit('z'));assert(!App_RuntimeCommandEnter('e'));assert(s_job.id==1U && s_job.state==JOB_QUEUED);}
        else
        {
            assert(App_RuntimeCommandEnter('e'));assert(!App_RuntimeSubmit('z') && !App_RuntimeCommandEnter('e'));
            App_RuntimeResultHint('C',"WRONG_CHECK");App_RuntimeResultHint('D',"WRONG_DEPLOY");
            App_RuntimeUiSnapshot(&feedback);assert(!feedback.source);
            App_RuntimeResultHint('H',"REPORT_DONE");
            checks_result=!strcmp(mode,"history_fail") ? "TEST_FAIL" : "PASS";
            App_RuntimeCommandLeave('e');App_RuntimeUiSnapshot(&feedback);
            assert(feedback.job.command=='e' && feedback.job.state==JOB_DONE && !feedback.job.blocks);
            assert(!strcmp(feedback.job.result,checks_result) && feedback.source=='H');
            App_RuntimePrintStats();assert(check_prints==1U && history_prints==1U);
            assert(App_RuntimeCommandEnter('v'));App_RuntimeResultHint('H',"WRONG_REPORT");
            App_RuntimeUiSnapshot(&feedback);assert(!feedback.source);
        }
        assert(!depth);puts("Report UART ownership, non-read-only classification and last-result separation PASS");return 0;
    }
    if (!strncmp(mode,"report_",7U))
    {
        assert(!JobGuard_ReadOnlyCommand('o') && !App_RuntimeSubmit('o'));
        if (!strcmp(mode,"report_pending") || !strcmp(mode,"report_legacy") || !strcmp(mode,"report_file"))
        {
            if (!strcmp(mode,"report_pending")) {deploy_pending=1U;}
            if (!strcmp(mode,"report_legacy")) {old.pending_restore=1U;}
            if (!strcmp(mode,"report_file")) {file_active=1U;}
            assert(!App_RuntimeCommandEnter('o'));assert(!s_job.id);
        }
        else if (!strcmp(mode,"report_busy"))
        {assert(App_RuntimeCommandEnter('z'));assert(!App_RuntimeCommandEnter('o'));assert(s_job.id==1U && s_job.command=='z');}
        else if (!strcmp(mode,"report_queued"))
        {assert(App_RuntimeSubmit('z'));assert(!App_RuntimeCommandEnter('o'));assert(s_job.id==1U && s_job.state==JOB_QUEUED);}
        else
        {
            assert(App_RuntimeCommandEnter('o'));assert(!App_RuntimeSubmit('z') && !App_RuntimeCommandEnter('o'));
            App_RuntimeResultHint('C',"WRONG_CHECK");App_RuntimeResultHint('D',"WRONG_DEPLOY");
            App_RuntimeUiSnapshot(&feedback);assert(!feedback.source);
            App_RuntimeResultHint('R',"REPORT_DONE");
            checks_result=!strcmp(mode,"report_fail") ? "TEST_FAIL" : "PASS";
            App_RuntimeCommandLeave('o');App_RuntimeUiSnapshot(&feedback);
            assert(feedback.job.command=='o' && feedback.job.state==JOB_DONE && !feedback.job.blocks);
            assert(!strcmp(feedback.job.result,checks_result) && feedback.source=='R');
            App_RuntimePrintStats();assert(check_prints==1U && report_prints==1U);
            assert(App_RuntimeCommandEnter('v'));App_RuntimeResultHint('R',"WRONG_REPORT");
            App_RuntimeUiSnapshot(&feedback);assert(!feedback.source);
        }
        assert(!depth);puts("Report UART ownership, non-read-only classification and last-result separation PASS");return 0;
    }
    if (!strncmp(mode,"checks_",7U))
    {
        if (!strcmp(mode,"checks_pending"))
        {assert(App_RuntimeCommandEnter('f'));deploy_pending=1U;deploy.pending=deploy.source_tf=1U;tf_result="RECOVERY_REQUIRED";App_RuntimeCommandLeave('f');assert(!App_RuntimeSubmit('z') && !App_RuntimeCommandEnter('z'));}
        else if (!strcmp(mode,"checks_queue_fail"))
        {queue_fail=1U;assert(!App_RuntimeSubmit('z'));App_RuntimeSnapshot(&snapshot);assert(!strcmp(snapshot.result,"NOT_STARTED") && !queued);}
        else
        {
            assert(JobGuard_ReadOnlyCommand('z') && App_RuntimeSubmit('z'));assert(!App_RuntimeCommandEnter('z'));
            assert(App_RuntimeTakeCommand(&command) && command=='z' && App_RuntimeCommandEnter(command));
            assert(!App_RuntimeSubmit('z') && !App_RuntimeSubmit('f') && !App_RuntimeSelectFile(0U,0U));
            App_RuntimeResultHint('D',"WRONG_DEPLOY");App_RuntimeUiSnapshot(&feedback);assert(!feedback.source);
            App_RuntimeResultHint('T',"CARD_INIT");App_RuntimeUiSnapshot(&feedback);assert(feedback.source=='T');
            App_RuntimeResultHint('V',"FLASH_READ");App_RuntimeUiSnapshot(&feedback);assert(feedback.source=='V');
            App_RuntimeResultHint('C',"CHECKS_DONE");checks_result="PASS";
            if (!strcmp(mode,"checks_tf_fail")) {checks_result="TEST_FAIL";App_RuntimeResultHint('T',"CARD_INIT");}
            if (!strcmp(mode,"checks_b_fail")) {checks_result="TEST_FAIL";App_RuntimeResultHint('V',"FLASH_READ");}
            App_RuntimeCommandLeave('z');App_RuntimeUiSnapshot(&feedback);
            assert(feedback.job.id==1U && feedback.job.command=='z' && feedback.job.state==JOB_DONE && !feedback.job.blocks && !strcmp(feedback.job.result,checks_result));
            if (!strcmp(mode,"checks_owner_hint"))
            {assert(App_RuntimeCommandEnter('t'));App_RuntimeResultHint('C',"WRONG_COMBINED");App_RuntimeUiSnapshot(&feedback);assert(!feedback.source);App_RuntimeCommandLeave('t');}
        }
        assert(!depth);printf("CHECKS actual runtime %s PASS (fake kernel).\n",mode);return 0;
    }
    if (!strncmp(mode,"select_",7U))
    {
        AppTfSource before,after;AppCatalogFile *file=&catalog.files[0];uint32_t current;
        App_RuntimeSelectedSnapshot(&before);assert(!strcmp(before.name,"TARGET.BIN") && before.revision==1U && !before.manual);
        assert(!App_RuntimeSelectFile(0U,0U));
        assert(App_RuntimeCommandEnter('n'));App_RuntimeSnapshot(&snapshot);current=snapshot.id;
        memset(&catalog,0,sizeof(catalog));catalog.valid=1U;catalog.result=CAT_RESULT_PASS;catalog.job_id=current;catalog.count=1U;
        snprintf(file->name,sizeof(file->name),"ALT.BIN");file->bytes=file->read_bytes=ATE_TARGET_IMAGE_BYTES;
        file->crc=ATE_TARGET_IMAGE_CRC32;file->sp=ATE_TARGET_IMAGE_SP;file->reset=ATE_TARGET_IMAGE_RESET;
        file->read_complete=file->vectors_supported=file->fixed_match=1U;
        assert(!App_RuntimeSelectFile(current,0U)); /* Still running. */
        App_RuntimeCommandLeave('n');
        if (!strcmp(mode,"select_rejects"))
        {
            AppTfCatalogReport good=catalog;uint32_t k;
            for (k=0U;k<14U;++k)
            {
                catalog=good;
                switch(k) {
                case 0:catalog.valid=0U;break;case 1:catalog.result=CAT_RESULT_LOG_FAIL;break;
                case 2:catalog.job_id++;break;case 3:catalog.count=APP_CATALOG_FILES+1U;break;
                case 4:file->fixed_match=0U;break;case 5:file->read_complete=0U;break;
                case 6:file->bytes++;break;case 7:file->read_bytes--;break;case 8:file->crc^=1U;break;
                case 9:file->sp=0U;break;case 10:file->reset=0U;break;case 11:file->status=CAT_FILE_LIMIT;break;
                case 12:memcpy(file->name,"../B.BIN",9U);break;default:memset(file->name,'A',sizeof(file->name));break;}
                assert(!App_RuntimeSelectFile(current,0U));App_RuntimeSelectedSnapshot(&after);assert(!memcmp(&before,&after,sizeof(after)));
            }
            catalog=good;assert(!App_RuntimeSelectFile(current,1U) && !App_RuntimeSelectFile(current+1U,0U));
        }
        else if (!strcmp(mode,"select_blocks"))
        {
            uint32_t masks[]={JOB_BLOCK_DEPLOY,JOB_BLOCK_FILE,JOB_BLOCK_LEGACY};uint32_t k;
            for(k=0U;k<3U;++k) {s_job.blocks=masks[k];assert(!App_RuntimeSelectFile(current,0U));}s_job.blocks=0U;
            s_panel_request=1U;assert(!App_RuntimeSelectFile(current,0U));s_panel_request=0U;
            s_panel_start_busy=1U;assert(!App_RuntimeSelectFile(current,0U));s_panel_start_busy=0U;
            s_panel_color_busy=1U;assert(!App_RuntimeSelectFile(current,0U));s_panel_color_busy=0U;
        }
        else if (!strcmp(mode,"select_race"))
        {change_job_during_snapshot=1U;assert(!App_RuntimeSelectFile(current,0U));}
        else if (!strcmp(mode,"select_failed_job"))
        {snprintf(s_job.result,sizeof(s_job.result),"TEST_FAIL");assert(!App_RuntimeSelectFile(current,0U));}
        else
        {
            if (!strcmp(mode,"select_wrap")) {s_source.revision=0xFFFFFFFFU;}
            assert(App_RuntimeSelectFile(current,0U));App_RuntimeSelectedSnapshot(&after);
            assert(!strcmp(after.name,"ALT.BIN") && after.manual && after.revision==(!strcmp(mode,"select_wrap") ? 1U : 2U));
            App_RuntimeSnapshot(&snapshot);assert(snapshot.id==current && !queued && snapshot.state==JOB_DONE);
            App_RuntimePrintStats();assert(strstr(output,"TF_SOURCE name=ALT.BIN"));
            assert(!App_RuntimeSubmitSelectedDeploy(after.revision+1U));App_RuntimeSnapshot(&snapshot);assert(snapshot.id==current && !queued);
            if (!strcmp(mode,"select_queue_fail"))
            {
                queue_fail=1U;assert(!App_RuntimeSubmitSelectedDeploy(after.revision));App_RuntimeSelectedSnapshot(&before);
                assert(before.revision==after.revision && !strcmp(before.name,"ALT.BIN") && !queued);
                App_RuntimeSnapshot(&snapshot);assert(!strcmp(snapshot.result,"NOT_STARTED"));
            }
            else
            {
                assert(App_RuntimeSubmitSelectedDeploy(after.revision));assert(!App_RuntimeSelectFile(current,0U));
                assert(App_RuntimeTakeCommand(&command) && command=='f' && App_RuntimeCommandEnter(command));
                assert(!App_RuntimeSelectFile(current,0U));
                if (!strcmp(mode,"select_pending"))
                {deploy_pending=1U;deploy.pending=deploy.source_tf=1U;tf_result="RECOVERY_REQUIRED";}
                App_RuntimeCommandLeave('f');
                if (deploy_pending) {assert(!App_RuntimeSelectFile(current,0U) && !App_RuntimeSubmitSelectedDeploy(after.revision));}
                App_RuntimeSelectedSnapshot(&before);assert(before.revision==after.revision && !strcmp(before.name,"ALT.BIN"));
            }
        }
        assert(!depth);printf("SELECTED runtime %s PASS; config never programs or reads media.\n",mode);return 0;
    }
    if (!strcmp(mode,"normal") || !strcmp(mode,"duplicate_h") || !strcmp(mode,"no_touch"))
    {
        App_RuntimePrintStats();assert(!queued && !snapshot.blocks && !snapshot.id);
        assert(strstr(output,no_touch ? "panel=1, touch=0" : "panel=1, touch=1"));
    }
    else if (!strcmp(mode,"read_v") || !strcmp(mode,"read_t") || !strcmp(mode,"explicit_deploy"))
    {
        command=!strcmp(mode,"read_v") ? 'v' : !strcmp(mode,"read_t") ? 't' : 'f';
        assert(App_RuntimeSubmit(command));assert(!App_RuntimeCommandEnter(command));
        assert(App_RuntimeTakeCommand(&command) && App_RuntimeCommandEnter(command));
        image.result=IMAGE_VERIFY_PASS;tf_result="PASS";App_RuntimeCommandLeave(command);
        App_RuntimeSnapshot(&snapshot);assert(snapshot.id==1U && snapshot.state==JOB_DONE && !snapshot.blocks && !strcmp(snapshot.result,"PASS"));
        run_ui_once();assert(panel_starts==1U);
    }
    else if (!strcmp(mode,"auto_init_fail"))
    {
        assert(!App_PanelReady());run_ui_once();assert(panel_starts==1U && !queued);
        assert(App_RuntimeCommandEnter('v'));image.result=IMAGE_VERIFY_FAILED;App_RuntimeCommandLeave('v');
        fail_panel=0U;App_RuntimePanelRequest();assert(!App_RuntimeSubmit('v') && !App_RuntimeCommandEnter('f'));
        run_ui_once();assert(panel_starts==2U && App_PanelReady());run_ui_once();assert(panel_starts==2U);
    }
    else if (!strcmp(mode,"manual_retry"))
    {
        App_RuntimePanelRequest();assert(!App_RuntimeCommandEnter('f') && !App_RuntimeSubmit('v'));
        run_ui_once();assert(panel_starts==2U);run_ui_once();assert(panel_starts==2U);
        App_RuntimeSnapshot(&snapshot);assert(!snapshot.id && !queued);
    }
    else if (!strcmp(mode,"queue_fail"))
    {
        queue_fail=1U;assert(!App_RuntimeSubmit('f'));App_RuntimeSnapshot(&snapshot);
        assert(snapshot.state==JOB_DONE && !strcmp(snapshot.result,"NOT_STARTED") && !queued);
        run_ui_once();assert(panel_starts==1U);queue_fail=0U;
        assert(App_RuntimeSubmit('v') && App_RuntimeTakeCommand(&command) && App_RuntimeCommandEnter(command));
        image.result=IMAGE_VERIFY_PASS;App_RuntimeCommandLeave(command);
    }
    else if (!strcmp(mode,"pending_recovery"))
    {
        assert(App_RuntimeCommandEnter('f'));deploy_pending=1U;deploy.pending=deploy.source_tf=1U;tf_result="RECOVERY_REQUIRED";App_RuntimeCommandLeave('f');
        assert(!App_RuntimeSubmit('v') && !App_RuntimeSubmit('t') && !App_RuntimeSubmit('f'));
        App_RuntimePanelRequest();run_ui_once();assert(panel_starts==1U);
        assert(App_RuntimeCommandEnter('q'));deploy_pending=0U;deploy.pending=0U;deploy.result=DEPLOY_PASS;App_RuntimeCommandLeave('q');
        App_RuntimeSnapshot(&snapshot);assert(!snapshot.blocks && !strcmp(snapshot.result,"PASS"));
    }
    else if (!strcmp(mode,"tick_wrap"))
    {
        assert(App_RuntimeCommandEnter('v'));tick+=123U;App_RuntimeProgress("FLASH_READ",256U,21692U);
        App_RuntimeSnapshot(&snapshot);assert(snapshot.elapsed_ms==123U);image.result=IMAGE_VERIFY_PASS;App_RuntimeCommandLeave('v');
    }
    else if (!strcmp(mode,"refuse_other_commands"))
    {
        const char *p="bsgxwcdlrakXZ09V";App_RuntimeSnapshot(&snapshot);id=snapshot.id;
        for (;*p;++p) {assert(!App_RuntimeSubmit((uint8_t)*p) && !App_RuntimeCommandEnter((uint8_t)*p));}
        assert(!App_RuntimeSubmit('q') && !App_RuntimeCommandEnter('q'));
        App_RuntimeSnapshot(&snapshot);assert(snapshot.id==id && !queued);
    }
    else if (!strncmp(mode,"hint_",5U))
    {
        command=!strcmp(mode,"hint_image") ? 'v' : !strcmp(mode,"hint_t_failure") ? 't' : 'f';
        App_RuntimeResultHint('T',"IGNORED_IDLE");App_RuntimeUiSnapshot(&feedback);assert(!feedback.source);
        assert(App_RuntimeCommandEnter(command));
        App_RuntimeResultHint(command=='v' ? 'D' : 'V',"WRONG_OWNER");
        App_RuntimeUiSnapshot(&feedback);assert(!feedback.source);
        if (command=='v') {image.result=IMAGE_VERIFY_FAILED;image.stage="CONNECT_PROFILE";}
        else {App_RuntimeResultHint('T',"CARD_INIT");tf_result="TEST_FAIL";}
        if (!strcmp(mode,"hint_f_target") || !strcmp(mode,"hint_pending")) {App_RuntimeResultHint('D',"START");}
        if (!strcmp(mode,"hint_long_stage")) {App_RuntimeResultHint('T',"ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789");}
        if (!strcmp(mode,"hint_pending")) {deploy_pending=1U;deploy.pending=deploy.source_tf=1U;tf_result="RECOVERY_REQUIRED";}
        App_RuntimeCommandLeave(command);App_RuntimeUiSnapshot(&feedback);
        assert(feedback.job.state==JOB_DONE && feedback.job.command==command);
        if (command=='v') {assert(feedback.source=='V' && !strcmp(feedback.stage,"CONNECT_PROFILE"));}
        else if (!strcmp(mode,"hint_f_target") || !strcmp(mode,"hint_pending")) {assert(feedback.source=='D' && !strcmp(feedback.stage,"START"));}
        else if (!strcmp(mode,"hint_long_stage")) {assert(strlen(feedback.stage)==23U && feedback.stage[23]==0);}
        else {assert(feedback.source=='T' && !strcmp(feedback.stage,"CARD_INIT"));}
        App_RuntimeResultHint('T',"IGNORED_DONE");App_RuntimeUiSnapshot(&feedback);assert(strcmp(feedback.stage,"IGNORED_DONE"));
        if (!strcmp(mode,"hint_queue_clear"))
        {
            queue_fail=1U;assert(!App_RuntimeSubmit('v'));App_RuntimeUiSnapshot(&feedback);
            assert(!feedback.source && !feedback.stage[0] && !strcmp(feedback.job.result,"NOT_STARTED"));
            queue_fail=0U;assert(App_RuntimeSubmit('v'));assert(App_RuntimeTakeCommand(&command) && App_RuntimeCommandEnter(command));
            image.result=IMAGE_VERIFY_PASS;image.stage="COMPLETE";App_RuntimeCommandLeave(command);
            App_RuntimeUiSnapshot(&feedback);assert(feedback.source=='V' && !strcmp(feedback.stage,"COMPLETE") && !strcmp(feedback.job.result,"PASS"));
        }
        if (!strcmp(mode,"hint_pending"))
        {
            assert(feedback.job.blocks==JOB_BLOCK_DEPLOY && !App_RuntimeSubmit('v'));
            assert(App_RuntimeCommandEnter('q'));App_RuntimeUiSnapshot(&feedback);assert(!feedback.source);
            deploy_pending=0U;deploy.pending=0U;deploy.result=DEPLOY_RECOVERED;deploy.stage="PRECOMMIT_RESTORED";
            App_RuntimeCommandLeave('q');App_RuntimeUiSnapshot(&feedback);
            assert(!feedback.job.blocks && !strcmp(feedback.job.result,"RECOVERED") && feedback.source=='D');
        }
        App_RuntimePrintStats();assert(strstr(output,"UI_RESULT id="));
    }
    else if (!strncmp(mode,"catalog_",8U))
    {
        if (!strcmp(mode,"catalog_pending"))
        {
            assert(App_RuntimeCommandEnter('f'));deploy_pending=1U;deploy.pending=deploy.source_tf=1U;tf_result="RECOVERY_REQUIRED";App_RuntimeCommandLeave('f');
            assert(!App_RuntimeSubmit('n') && !App_RuntimeCommandEnter('n'));
            deploy_pending=0U;deploy.pending=0U;assert(App_RuntimeCommandEnter('q')==0U);
        }
        else if (!strcmp(mode,"catalog_queue_fail"))
        {
            queue_fail=1U;assert(!App_RuntimeSubmit('n'));App_RuntimeSnapshot(&snapshot);assert(snapshot.state==JOB_DONE && !strcmp(snapshot.result,"NOT_STARTED"));
            queue_fail=0U;assert(App_RuntimeSubmit('n') && App_RuntimeTakeCommand(&command) && command=='n' && App_RuntimeCommandEnter(command));
            App_RuntimeResultHint('T',"CAT_READY");tf_result="PASS";App_RuntimeCommandLeave('n');App_RuntimeUiSnapshot(&feedback);
            assert(!feedback.job.blocks && feedback.source=='T' && !strcmp(feedback.stage,"CAT_READY"));
        }
        else
        {
            assert(JobGuard_ReadOnlyCommand('n') && App_RuntimeSubmit('n') && App_RuntimeTakeCommand(&command) && command=='n' && App_RuntimeCommandEnter(command));
            assert(!App_RuntimeSubmit('f') && !App_RuntimeSubmit('n'));App_RuntimeResultHint('D',"WRONG_OWNER");App_RuntimeUiSnapshot(&feedback);assert(!feedback.source);
            App_RuntimeResultHint('T',"CAT_READY");tf_result=!strcmp(mode,"catalog_failure") ? "TEST_FAIL" : "PASS";App_RuntimeCommandLeave('n');
            App_RuntimeUiSnapshot(&feedback);assert(feedback.job.command=='n' && feedback.job.state==JOB_DONE && feedback.source=='T' && !feedback.job.blocks);
            assert(App_RuntimeCommandEnter('v'));image.result=IMAGE_VERIFY_PASS;image.stage="COMPLETE";App_RuntimeCommandLeave('v');
        }
    }
    else {assert(!"unknown case");}
    assert(!depth && !color_tests);
    printf("AUTO PANEL actual runtime %s PASS: startup gate, one UI request, no automatic target/card jobs (fake kernel).\n",mode);return 0;
}
