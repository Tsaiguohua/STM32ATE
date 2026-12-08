#include "app_host_runtime.h"
#include "ate_config.h"
#include "app_report_list_const64_profile.h"
#include "app_panel.h"
#include "app_baseline.h"
#include "app_deploy.h"
#include "app_swd_test.h"
#include "app_image_verify.h"
#include "app_tf_verify.h"
#include "app_tf_catalog.h"
#include "app_checks.h"
#include "app_report.h"
#include "app_report_save_ui.h"
#include "app_report_read.h"
#include "app_report_list.h"
#include "ate_target_image.h"
#include <string.h>
#include "app_tf_prepare.h"
#include "app_flash_backup.h"
#include "app_file_transfer.h"
#include "bsp_board.h"
#include "bsp_uart.h"
#include "FreeRTOS.h"
#include "task.h"
#include "queue.h"
#include "semphr.h"

#define JOB_STACK_WORDS 2048U
#define UI_STACK_WORDS 2048U
static StaticTask_t s_job_tcb,s_ui_tcb,s_idle_tcb;
static StackType_t s_job_stack[JOB_STACK_WORDS],s_ui_stack[UI_STACK_WORDS],s_idle_stack[configMINIMAL_STACK_SIZE];
static StaticQueue_t s_request_storage;
static uint8_t s_request_data[1];
static QueueHandle_t s_requests;
static StaticSemaphore_t s_log_storage;
static SemaphoreHandle_t s_log_mutex;
static TaskHandle_t s_job_task,s_ui_task;
static JobGuard s_job;
static uint32_t s_read_job,s_read_slot,s_read_bytes;
static uint8_t s_read_bound;
static AppTfSource s_source={"TARGET.BIN",1U,0U};
static uint8_t s_hint_source;
static char s_hint_stage[APP_UI_STAGE_BYTES];
static uint8_t s_ui_claim;
static volatile uint8_t s_panel_request,s_panel_start_busy;
static volatile uint8_t s_panel_color_request,s_panel_color_busy;
static volatile uint32_t s_ui_loops,s_job_loops;
volatile uint32_t g_ate_assert_line;
const char *volatile g_ate_assert_file;

void App_RuntimeAssert(const char *file,uint32_t line)
{
    g_ate_assert_file=file;g_ate_assert_line=line;BSP_BoardFatal(ATE_FAULT_USAGE);
}
void vApplicationStackOverflowHook(TaskHandle_t task,char *name)
{(void)task;App_RuntimeAssert(name,0x53544143U);}
void vApplicationGetIdleTaskMemory(StaticTask_t **tcb,StackType_t **stack,uint32_t *words)
{*tcb=&s_idle_tcb;*stack=s_idle_stack;*words=configMINIMAL_STACK_SIZE;}

/* HAL仍使用1kHz SysTick。任务态让出CPU；启动前保留HAL原等待语义。 */
void HAL_Delay(uint32_t ms)
{
    uint32_t wait=ms<HAL_MAX_DELAY ? ms+1U : ms;
    uint32_t start=HAL_GetTick();
    if (__get_IPSR()==0U && xTaskGetSchedulerState()==taskSCHEDULER_RUNNING)
    {vTaskDelay((TickType_t)wait);return;}
    while ((uint32_t)(HAL_GetTick()-start)<wait) {__NOP();}
}
void App_RuntimeUiYield(uint32_t ms) {vTaskDelay(pdMS_TO_TICKS(ms));}
uint8_t App_RuntimeLogLock(void)
{
    if (__get_IPSR()!=0U) {return 0U;}
    if (xTaskGetSchedulerState()!=taskSCHEDULER_RUNNING) {return 1U;}
    return xSemaphoreTake(s_log_mutex,pdMS_TO_TICKS(1000U))==pdTRUE;
}
void App_RuntimeLogUnlock(void)
{if (xTaskGetSchedulerState()==taskSCHEDULER_RUNNING) {(void)xSemaphoreGive(s_log_mutex);}}
static uint32_t blocks(void)
{
    SwdTestReport report;uint32_t flags=0U;
    App_SwdTestGetReport(&report);
    if (App_DeployPending()!=0U) {flags|=JOB_BLOCK_DEPLOY;}
    if (report.pending_restore || report.pending_control || report.pending_registers || report.pending_flash || report.pending_flash_controller) {flags|=JOB_BLOCK_LEGACY;}
    if (App_FileTransferActive()!=0U) {flags|=JOB_BLOCK_FILE;}
    return flags;
}
void App_RuntimeSnapshot(JobGuard *job)
{taskENTER_CRITICAL();*job=s_job;if (JobGuard_Busy(job)) {job->elapsed_ms=HAL_GetTick()-job->started_ms;}taskEXIT_CRITICAL();}
/* The job task publishes bounded diagnostics; UI never reads module reports. */
void App_RuntimeResultHint(uint8_t source,const char *stage)
{
    uint32_t n=0U;uint8_t allowed;
    taskENTER_CRITICAL();
    allowed=s_job.state==JOB_RUNNING &&
        ((source=='T' && (s_job.command=='t' || s_job.command=='f' || s_job.command=='n' || s_job.command=='z')) ||
         (source=='V' && (s_job.command=='v' || s_job.command=='z')) ||
         (source=='C' && s_job.command=='z') ||
         (source=='R' && s_job.command=='o') ||
         (source=='H' && (s_job.command=='e' || s_job.command=='y')) ||
         (source=='D' && (s_job.command=='f' || s_job.command=='q')));
    if (allowed)
    {
        s_hint_source=source;if (stage==NULL) {stage="?";}
        while (n+1U<sizeof(s_hint_stage) && stage[n]!=0) {s_hint_stage[n]=stage[n];++n;}
        s_hint_stage[n]=0;
    }
    taskEXIT_CRITICAL();
}
void App_RuntimeUiSnapshot(AppUiFeedback *feedback)
{
    uint32_t n;taskENTER_CRITICAL();feedback->job=s_job;feedback->source=s_hint_source;
    if (JobGuard_Busy(&feedback->job)) {feedback->job.elapsed_ms=HAL_GetTick()-feedback->job.started_ms;}
    for (n=0U;n<sizeof(feedback->stage);++n) {feedback->stage[n]=s_hint_stage[n];}
    taskEXIT_CRITICAL();
}
static uint8_t submit(uint8_t command,uint32_t revision,uint8_t bind_source)
{
    uint8_t ok;
    if (command!='v' && command!='t' && command!='f' && command!='n' && command!='z' && command!='e' && command!='y') {return 0U;}
    if (ATE_HOST_SWD_DIAGNOSTIC_ONLY && !JobGuard_ReadOnlyCommand(command)) {return 0U;}
    taskENTER_CRITICAL();
    ok=(!bind_source || revision==s_source.revision) && !s_panel_request && !s_panel_start_busy && !s_panel_color_request && !s_panel_color_busy && JobGuard_Request(&s_job,command,HAL_GetTick());
    if (ok!=0U) {s_hint_source=0U;s_hint_stage[0]=0;if (command=='e') {s_read_bound=0U;}}
    if (ok!=0U && xQueueSend(s_requests,&command,0U)!=pdTRUE) {JobGuard_CancelQueue(&s_job);ok=0U;}
    taskEXIT_CRITICAL();return ok;
}
uint8_t App_RuntimeSubmitReportSave(uint32_t view_job,uint32_t check_job)
{
    AppChecksReport report;uint8_t ok;
    App_ChecksSnapshot(&report);
    if (!report.valid || report.job_id!=check_job || ATE_HOST_SWD_DIAGNOSTIC_ONLY) {return 0U;}
    /* Only an owned z job can publish checks. An unchanged, non-busy current
     * job makes this value copy stable until this o job finishes. */
    taskENTER_CRITICAL();
    ok=s_job.id==view_job && !s_panel_request && !s_panel_start_busy && !s_panel_color_request && !s_panel_color_busy && JobGuard_Request(&s_job,'o',HAL_GetTick());
    if (ok!=0U) {s_hint_source=0U;s_hint_stage[0]=0;}
    if (ok!=0U && xQueueSend(s_requests,"o",0U)!=pdTRUE) {JobGuard_CancelQueue(&s_job);ok=0U;}
    taskEXIT_CRITICAL();return ok;
}
uint8_t App_RuntimeSubmitReportRead(uint32_t view_job,uint32_t catalog_job,uint32_t slot)
{
    AppReportList list;uint8_t ok,command='e';
    App_ReportListSnapshot(&list);
    if (!list.valid || strcmp(list.result,"PASS") || list.job_id!=catalog_job || slot>=APP_REPORT_LIST_SLOTS ||
        !(list.present[slot/8U]&(1U<<(slot%8U))) || (list.directory[slot/8U]&(1U<<(slot%8U))) ||
        !list.size[slot] || list.size[slot]>=APP_REPORT_CAPACITY) {return 0U;}
    taskENTER_CRITICAL();
    ok=s_job.id==view_job && !s_panel_request && !s_panel_start_busy && !s_panel_color_request && !s_panel_color_busy && JobGuard_Request(&s_job,command,HAL_GetTick());
    if (ok)
    {
        s_read_bound=1U;s_read_job=s_job.id;s_read_slot=slot;s_read_bytes=list.size[slot];s_hint_source=0U;s_hint_stage[0]=0;
        if (xQueueSend(s_requests,&command,0U)!=pdTRUE) {s_read_bound=0U;JobGuard_CancelQueue(&s_job);ok=0U;}
    }
    taskEXIT_CRITICAL();return ok;
}
uint8_t App_RuntimeReportSelection(uint32_t *slot,uint32_t *bytes)
{
    uint8_t bound;taskENTER_CRITICAL();
    bound=s_read_bound && s_read_job==s_job.id && s_job.command=='e' && s_job.state==JOB_RUNNING;
    if (bound) {*slot=s_read_slot;*bytes=s_read_bytes;}
    taskEXIT_CRITICAL();return bound;
}
uint8_t App_RuntimeSubmit(uint8_t command) {return submit(command,0U,0U);}
uint8_t App_RuntimeSubmitSelectedDeploy(uint32_t revision) {return submit('f',revision,1U);}
void App_RuntimeSelectedSnapshot(AppTfSource *source)
{if (source==NULL) {return;}taskENTER_CRITICAL();*source=s_source;taskEXIT_CRITICAL();}
uint8_t App_RuntimeSelectFile(uint32_t catalog_job,uint32_t index)
{
    AppTfCatalogReport report;const AppCatalogFile *file;uint8_t ok;uint32_t n;
    App_TfCatalogSnapshot(&report);
    if (!report.valid || report.result!=CAT_RESULT_PASS || report.job_id!=catalog_job ||
        report.count>APP_CATALOG_FILES || index>=report.count) {return 0U;}
    file=&report.files[index];
    if (!file->read_complete || !file->vectors_supported || !file->fixed_match ||
        file->status!=CAT_FILE_OK || file->bytes!=ATE_TARGET_IMAGE_BYTES || file->read_bytes!=file->bytes ||
        file->crc!=ATE_TARGET_IMAGE_CRC32 || file->sp!=ATE_TARGET_IMAGE_SP || file->reset!=ATE_TARGET_IMAGE_RESET ||
        !App_SelectedFileNameValid(file->name)) {return 0U;}
    taskENTER_CRITICAL();
    ok=s_job.id==catalog_job && s_job.command=='n' && s_job.state==JOB_DONE &&
       !strcmp(s_job.result,"PASS") && !s_job.blocks && !s_panel_request && !s_panel_start_busy && !s_panel_color_request && !s_panel_color_busy;
    if (ok)
    {
        for (n=0U;n<sizeof(s_source.name);++n) {s_source.name[n]=file->name[n];}
        if (++s_source.revision==0U) {s_source.revision=1U;}s_source.manual=1U;
    }
    taskEXIT_CRITICAL();return ok;
}
uint8_t App_RuntimeTakeCommand(uint8_t *command)
{
    if (xQueueReceive(s_requests,command,0U)!=pdTRUE) {return 0U;}
    s_ui_claim=1U;return 1U;
}
static uint8_t is_job(uint8_t c)
{return c=='b'||c=='q'||c=='v'||c=='s'||c=='x'||c=='w'||c=='c'||c=='d'||c=='r'||c=='l'||c=='t'||c=='g'||c=='f'||c=='a'||c=='n'||c=='z'||c=='o'||c=='e'||c=='y';}
uint8_t App_RuntimeCommandEnter(uint8_t command)
{
    uint8_t ok,claimed;uint32_t flags;
    if (!App_ReportListCommandAllowed(command))
    {(void)BSP_UartPrintf("[HOST_A] REPORT_LIST_CONST64 REFUSED cmd=0x%02X; h/v/t/n/z/o/e/y/f/q/j/basic info only\r\n",(unsigned int)command);return 0U;}
    if (!is_job(command)) {return 1U;}
    if (ATE_HOST_SWD_DIAGNOSTIC_ONLY && !JobGuard_ReadOnlyCommand(command))
    {(void)BSP_UartPrintf("[HOST_A] DIAG REFUSED cmd=%c; read-only diagnostic firmware\r\n",command);return 0U;}
    flags=blocks();
    if (command=='q')
    {
        DeployReport report;App_DeployGetReport(&report);
        if (flags!=JOB_BLOCK_DEPLOY || report.pending==0U || report.source_tf==0U)
        {(void)BSP_UartPrintf("[HOST_A] TF RECOVER REFUSED; requires pending TF deployment only\r\n");return 0U;}
    }
    taskENTER_CRITICAL();s_job.blocks=flags;claimed=s_ui_claim;
    ok=!s_panel_request && !s_panel_start_busy && !s_panel_color_request && !s_panel_color_busy && JobGuard_Start(&s_job,command,s_ui_claim,HAL_GetTick());s_ui_claim=0U;
    if (ok!=0U) {s_hint_source=0U;s_hint_stage[0]=0;if (command=='e' && !claimed) {s_read_bound=0U;}}
    taskEXIT_CRITICAL();
    if (!ok) {(void)BSP_UartPrintf("[HOST_A] JOB REFUSED cmd=%c; busy, file session or pending recovery\r\n",command);}
    return ok;
}
void App_RuntimeProgress(const char *phase,uint32_t completed,uint32_t total)
{taskENTER_CRITICAL();JobGuard_Progress(&s_job,phase,completed,total);taskEXIT_CRITICAL();}
static void finish(const char *result)
{
    uint32_t flags=blocks();taskENTER_CRITICAL();JobGuard_Finish(&s_job,result,flags,HAL_GetTick());taskEXIT_CRITICAL();
}
void App_RuntimeCommandLeave(uint8_t command)
{
    static const char *const deploy[]={"NOT_RUN","PASS","TEST_FAIL","REFUSED","RECOVERY_REQUIRED","RECOVERED","LOG_FAIL"};
    static const char *const image[]={"NOT_RUN","PASS","TEST_FAIL","REFUSED","LOG_FAIL"};
    DeployReport d;ImageVerifyReport i;JobGuard job;
    if (!is_job(command)) {return;}
    if (command=='l' && App_FileTransferActive()!=0U)
    {taskENTER_CRITICAL();s_job.blocks|=JOB_BLOCK_FILE;JobGuard_Progress(&s_job,"FILE_SESSION",0U,0U);taskEXIT_CRITICAL();return;}
    App_RuntimeSnapshot(&job);
    if (job.state!=JOB_RUNNING || job.command!=command) {return;}
    if (command=='b'||command=='q') {App_DeployGetReport(&d);App_RuntimeResultHint('D',d.stage);finish(d.result<=DEPLOY_LOG_FAILED ? deploy[d.result] : "UNKNOWN");}
    else if (command=='v'||command=='a') {App_ImageVerifyGetReport(&i);App_RuntimeResultHint('V',i.stage);finish(i.result<=IMAGE_VERIFY_LOG_FAILED ? image[i.result] : "UNKNOWN");}
    else if (command=='e')
    {
        /* Clear before finish publishes idle: UI may immediately enqueue e. */
        taskENTER_CRITICAL();s_read_bound=0U;taskEXIT_CRITICAL();finish(App_ReportReadResult());
    }
    else if (command=='y') {finish(App_ReportListResult());}
    else if (command=='o') {finish(App_ReportResult());}
    else if (command=='z') {finish(App_ChecksResult());}
    else if (command=='n') {finish(App_TfCatalogResult());}
    else if (command=='t') {finish(App_TfVerifyResult());}
    else if (command=='g') {finish(App_TfPrepareResult());}
    else if (command=='f') {finish(App_TfDeployResult());}
    else {finish("SEE_UART_RESULT");}
}
void App_RuntimeFilePollEnd(void)
{
    JobGuard job;App_RuntimeSnapshot(&job);
    if (job.state==JOB_RUNNING && job.command=='l' && App_FileTransferActive()==0U) {finish("FILE_SESSION_CLOSED");}
}
void App_RuntimePanelRequest(void)
{
    uint8_t accepted;uint32_t flags=blocks();
    taskENTER_CRITICAL();
    accepted=!s_panel_request && !s_panel_start_busy && !JobGuard_Busy(&s_job) && flags==0U;
    if (accepted) {s_panel_request=1U;}
    taskEXIT_CRITICAL();
    if (!accepted) {(void)BSP_UartPrintf("[HOST_A] PANEL START REFUSED; busy or pending recovery\r\n");}
}
uint8_t App_RuntimePanelColorRequest(void)
{
    return 0U; /* Static color jobs remain disabled in this profile. */
}
void App_RuntimePrintStats(void)
{
    AppTfSource selected;App_RuntimeSelectedSnapshot(&selected);
    AppUiFeedback feedback;JobGuard job;App_RuntimeSnapshot(&job);
    (void)BSP_UartPrintf("[HOST_A] RTOS tick=%lu, job_loops=%lu, ui_loops=%lu, panel=%u, touch=%u\r\n",
        (unsigned long)xTaskGetTickCount(),(unsigned long)s_job_loops,(unsigned long)s_ui_loops,
        (unsigned int)App_PanelReady(),(unsigned int)App_PanelTouchReady());
    (void)BSP_UartPrintf("[HOST_A] RTOS stack_free_words job=%lu/%u, ui=%lu/%u\r\n",
        (unsigned long)uxTaskGetStackHighWaterMark(s_job_task),(unsigned int)JOB_STACK_WORDS,
        (unsigned long)uxTaskGetStackHighWaterMark(s_ui_task),(unsigned int)UI_STACK_WORDS);
    (void)BSP_UartPrintf("[HOST_A] JOB id=%lu, cmd=0x%02X, state=%u, phase=%s, result=%s, pending=0x%lX\r\n",
        (unsigned long)job.id,(unsigned int)job.command,(unsigned int)job.state,job.phase,job.result,(unsigned long)job.blocks);
    App_RuntimeUiSnapshot(&feedback);
    (void)BSP_UartPrintf("[HOST_A] UI_RESULT id=%lu source=%c stage=%s\r\n",
        (unsigned long)feedback.job.id,feedback.source ? feedback.source : '-',feedback.stage[0] ? feedback.stage : feedback.job.phase);
    (void)BSP_UartPrintf("[HOST_A] TF_SOURCE name=%s revision=%lu manual=%u; revalidated before target access\r\n",
        selected.name,(unsigned long)selected.revision,(unsigned int)selected.manual);
    App_ChecksPrintLast();
    App_ReportPrintLast();
    App_ReportReadPrintLast();
    App_ReportListPrintLast();
}
static void job_task(void *arg)
{
    (void)arg;
    for (;;) {++s_job_loops;App_BaselinePoll();vTaskDelay(1U);}
}
static void ui_task(void *arg)
{
    uint8_t start_panel;
    (void)arg;
    for (;;)
    {
        ++s_ui_loops;
        if (s_panel_color_request!=0U)
        {s_panel_color_busy=1U;s_panel_color_request=0U;App_PanelColorTest();s_panel_color_busy=0U;}
        else
        {
            /* Hand off the request atomically before initialization may yield. */
            taskENTER_CRITICAL();start_panel=s_panel_request;
            if (start_panel) {s_panel_request=0U;s_panel_start_busy=1U;}
            taskEXIT_CRITICAL();
            if (start_panel)
            {
                App_PanelStart();
                taskENTER_CRITICAL();s_panel_start_busy=0U;taskEXIT_CRITICAL();
            }
        }
        App_PanelPoll();vTaskDelay(pdMS_TO_TICKS(5U));
    }
}
void App_RuntimeStart(void)
{
    JobGuard_Init(&s_job);s_hint_source=0U;s_hint_stage[0]=0;
    s_panel_request=1U; /* UI task consumes this once; no target/card job is queued. */
    s_log_mutex=xSemaphoreCreateMutexStatic(&s_log_storage);
    s_requests=xQueueCreateStatic(1U,1U,s_request_data,&s_request_storage);
    configASSERT(s_log_mutex!=NULL && s_requests!=NULL);
    s_job_task=xTaskCreateStatic(job_task,"ATE_JOB",JOB_STACK_WORDS,NULL,1U,s_job_stack,&s_job_tcb);
    s_ui_task=xTaskCreateStatic(ui_task,"ATE_UI",UI_STACK_WORDS,NULL,2U,s_ui_stack,&s_ui_tcb);
    configASSERT(s_job_task!=NULL && s_ui_task!=NULL);
    (void)BSP_UartPrintf("[HOST_A] RTOS START FreeRTOS9 static; profile=REPORT_LIST_CONST64; panel=AUTO; START required; UART h=RETRY v/t/n/z/o/e/y/f/q/j\r\n");
    vTaskStartScheduler();App_RuntimeAssert(__FILE__,__LINE__);
}
