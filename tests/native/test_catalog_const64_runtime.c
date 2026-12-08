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
#include "app_catalog_const64_profile.h"
#include <assert.h>
#include <setjmp.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
static jmp_buf start_jump;
static jmp_buf ui_jump;
static void (*ui_entry)(void *);
static uint8_t inside_ui,fail_panel,no_touch;
static uint32_t panel_starts,color_tests,panel_polls;
static char output[16384];
static uint32_t tick,depth,irq,tasks,delay_ticks;
static uint8_t queued,queue_byte,queue_fail,file_active,deploy_pending;
static int scheduler;
static SwdTestReport old;
static ImageVerifyReport image;
static DeployReport deploy;
static const char *tf_result="PASS";
uint32_t HAL_GetTick(void) {return tick;}
uint32_t __get_IPSR(void) {return irq;}
void Mock_Enter(void) {++depth;}
void Mock_Exit(void) {assert(depth);--depth;}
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
{char buffer[192];int n;va_list args;va_start(args,format);n=vsnprintf(buffer,sizeof(buffer),format,args);va_end(args);assert(n>=0 && n<(int)sizeof(buffer));assert(strlen(output)+(size_t)n<sizeof(output));strcat(output,buffer);return HAL_OK;}
void App_BaselinePoll(void) {}
void App_PanelStart(void)
{
    uint32_t count=panel_starts;
    assert(!depth);++panel_starts;
    assert(!App_RuntimeSubmit('n') && !App_RuntimeCommandEnter('n') && !App_RuntimeSubmit('v') && !App_RuntimeCommandEnter('v') && !App_RuntimeSubmit('t') && !App_RuntimeCommandEnter('t') && !App_RuntimeCommandEnter('f') && !App_RuntimeSubmit('f') && !App_RuntimeCommandEnter('q'));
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
const char *App_TfCatalogResult(void) {return tf_result;}
const char *App_TfVerifyResult(void) {return tf_result;}
const char *App_TfPrepareResult(void) {return tf_result;}
const char *App_TfDeployResult(void) {return tf_result;}
static void run_ui_once(void)
{assert(ui_entry);if (!setjmp(ui_jump)) {inside_ui=1U;ui_entry(NULL);}inside_ui=0U;}
int main(int argc,char **argv)
{
    AppUiFeedback feedback;JobGuard snapshot;uint8_t command;uint32_t id;
    const char *mode=argc>1 ? argv[1] : "normal";
    if (!strcmp(mode,"tick_wrap")) {tick=0xFFFFFFF0U;}
    fail_panel=!strcmp(mode,"auto_init_fail");no_touch=!strcmp(mode,"no_touch");
    if (!setjmp(start_jump)) {App_RuntimeStart();}
    assert(tasks==2U && !depth && strstr(output,"profile=CATALOG_CONST64; panel=AUTO"));
    App_RuntimeSnapshot(&snapshot);assert(!snapshot.id && snapshot.state==JOB_IDLE && !queued && !panel_starts);
    assert(!App_RuntimeSubmit('v') && !App_RuntimeSubmit('t') && !App_RuntimeSubmit('f') && !App_RuntimeSubmit('q'));
    assert(!App_RuntimeCommandEnter('v') && !App_RuntimeCommandEnter('t') && !App_RuntimeCommandEnter('f') && !App_RuntimeCommandEnter('q'));
    if (!strcmp(mode,"duplicate_h")) {App_RuntimePanelRequest();App_RuntimePanelRequest();}
    run_ui_once();assert(panel_starts==1U && panel_polls==1U && !queued && !depth);
    App_RuntimeSnapshot(&snapshot);assert(!snapshot.id && snapshot.state==JOB_IDLE && !strcmp(snapshot.result,"NOT_RUN"));
    run_ui_once();assert(panel_starts==1U && !queued); /* No repeated automatic initialization. */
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
        const char *p="bsgxwcdlrakXz09V";App_RuntimeSnapshot(&snapshot);id=snapshot.id;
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
