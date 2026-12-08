#include "app_host_runtime.h"
#include "app_baseline.h"
#include "app_deploy.h"
#include "app_swd_test.h"
#include "app_image_verify.h"
#include "bsp_board.h"
#include "bsp_uart.h"
#include "FreeRTOS.h"
#include "ate_config.h"
#include <assert.h>
#include <setjmp.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
static jmp_buf start_jump;
static jmp_buf ui_jump;
static void (*ui_entry)(void *);
static uint8_t inside_ui,fail_panel;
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
    assert(!App_RuntimeSubmit('v') && !App_RuntimeCommandEnter('v') && !App_RuntimeSubmit('t') && !App_RuntimeCommandEnter('t') && !App_RuntimeCommandEnter('f') && !App_RuntimeSubmit('f') && !App_RuntimeCommandEnter('q'));
    App_RuntimePanelRequest();assert(panel_starts==count+1U);
}
void App_PanelColorTest(void)
{++color_tests;assert(!App_RuntimeCommandEnter('v') && !App_RuntimeSubmit('v') && !App_RuntimePanelColorRequest());}
void App_PanelPoll(void) {++panel_polls;}
uint8_t App_PanelReady(void) {return panel_starts!=0U && !fail_panel;}
uint8_t App_PanelTouchReady(void) {return App_PanelReady();}
void App_SwdTestGetReport(SwdTestReport *report) {*report=old;}
uint8_t App_DeployPending(void) {return deploy_pending;}
uint8_t App_FileTransferActive(void) {return file_active;}
void App_DeployGetReport(DeployReport *report) {*report=deploy;}
void App_ImageVerifyGetReport(ImageVerifyReport *report) {*report=image;}
const char *App_TfVerifyResult(void) {return tf_result;}
const char *App_TfPrepareResult(void) {return tf_result;}
const char *App_TfDeployResult(void) {return tf_result;}
static void run_ui_once(void)
{assert(ui_entry);if (!setjmp(ui_jump)) {inside_ui=1U;ui_entry(NULL);}inside_ui=0U;}
int main(int argc,char **argv)
{
    JobGuard snapshot;uint8_t command;uint32_t id;
    const char *mode=argc>1 ? argv[1] : "normal";
    if (!strcmp(mode,"tick_wrap")) {tick=0xFFFFFFF0U;}
    if (!setjmp(start_jump)) {App_RuntimeStart();}
    assert(tasks==2U && !depth && strstr(output,"profile=UI_DEPLOY_CONST64"));
    if (!strcmp(mode,"normal"))
    {
        assert(App_RuntimeSubmit('v') && !App_RuntimeSubmit('v'));
        assert(!App_RuntimeCommandEnter('v'));
        assert(App_RuntimeTakeCommand(&command) && command=='v' && App_RuntimeCommandEnter(command));
        tick=123U;App_RuntimeProgress("IMAGE_VERIFY",256U,21692U);App_RuntimeSnapshot(&snapshot);
        assert(snapshot.state==JOB_RUNNING && snapshot.elapsed_ms==123U && snapshot.completed==256U);
        image.result=IMAGE_VERIFY_PASS;App_RuntimeCommandLeave('v');App_RuntimeSnapshot(&snapshot);
        assert(snapshot.state==JOB_DONE && !strcmp(snapshot.result,"PASS") && !snapshot.blocks);
    }
    else if (!strcmp(mode,"vtv_queue"))
    {
        assert(App_RuntimeSubmit('v') && !App_RuntimeSubmit('t'));
        assert(App_RuntimeTakeCommand(&command) && command=='v' && App_RuntimeCommandEnter(command));
        assert(!App_RuntimeSubmit('t'));image.result=IMAGE_VERIFY_PASS;App_RuntimeCommandLeave(command);
        assert(App_RuntimeSubmit('t') && !App_RuntimeSubmit('v') && !App_RuntimeCommandEnter('v'));
        assert(App_RuntimeTakeCommand(&command) && command=='t' && App_RuntimeCommandEnter(command));
        App_RuntimeProgress("TF_READ",21692U,21692U);tf_result="PASS";App_RuntimeCommandLeave(command);
        App_RuntimeSnapshot(&snapshot);assert(snapshot.command=='t' && snapshot.id==2U && !snapshot.blocks && !strcmp(snapshot.result,"PASS"));
        assert(App_RuntimeCommandEnter('v'));App_RuntimeCommandLeave('v');App_RuntimeSnapshot(&snapshot);assert(snapshot.id==3U);
    }
    else if (!strcmp(mode,"tf_results"))
    {
        const char *results[]={"PASS","TEST_FAIL","LOG_FAIL"};uint32_t n;
        for (n=0U;n<3U;++n)
        {
            assert(App_RuntimeSubmit('t') && App_RuntimeTakeCommand(&command) && command=='t' && App_RuntimeCommandEnter(command));
            tf_result=results[n];App_RuntimeCommandLeave(command);App_RuntimeSnapshot(&snapshot);
            assert(snapshot.state==JOB_DONE && !snapshot.blocks && !strcmp(snapshot.result,results[n]));
            assert(App_RuntimeCommandEnter('v'));image.result=IMAGE_VERIFY_PASS;App_RuntimeCommandLeave('v');
        }
    }
    else if (!strcmp(mode,"deploy_recovery"))
    {
        assert(!App_RuntimeSubmit('q'));
        assert(!App_RuntimeCommandEnter('q'));App_RuntimeSnapshot(&snapshot);assert(snapshot.id==0U);
        assert(App_RuntimeCommandEnter('f'));App_RuntimeProgress("PROGRAM",256U,21692U);
        assert(!App_RuntimeSubmit('v') && !App_RuntimeSubmit('t') && !App_RuntimeCommandEnter('f'));
        deploy_pending=1U;deploy.pending=1U;deploy.source_tf=1U;tf_result="RECOVERY_REQUIRED";
        App_RuntimeCommandLeave('f');App_RuntimeSnapshot(&snapshot);
        assert(snapshot.blocks==JOB_BLOCK_DEPLOY && snapshot.command=='f' && !strcmp(snapshot.result,"RECOVERY_REQUIRED"));id=snapshot.id;
        assert(!App_RuntimeCommandEnter('f') && !App_RuntimeCommandEnter('v') && !App_RuntimeCommandEnter('t'));
        assert(!App_RuntimeSubmit('q') && !App_RuntimeSubmit('f'));
        assert(App_RuntimeCommandEnter('q'));deploy_pending=0U;deploy.pending=0U;deploy.result=DEPLOY_PASS;
        App_RuntimeCommandLeave('q');App_RuntimeSnapshot(&snapshot);
        assert(snapshot.id==id+1U && !snapshot.blocks && !strcmp(snapshot.result,"PASS"));
        assert(!App_RuntimeCommandEnter('q'));assert(App_RuntimeSubmit('v') && App_RuntimeTakeCommand(&command) && App_RuntimeCommandEnter(command));
        image.result=IMAGE_VERIFY_PASS;App_RuntimeCommandLeave('v');
    }
    else if (!strcmp(mode,"recover_gates"))
    {
        uint32_t n;
        for (n=0U;n<5U;++n)
        {
            deploy_pending=1U;deploy.pending=1U;deploy.source_tf=1U;
            if (n==0U) {deploy.source_tf=0U;}
            if (n==1U) {deploy.pending=0U;}
            if (n==2U) {file_active=1U;}
            if (n==3U) {old.pending_restore=1U;}
            if (n==4U) {old.pending_flash_controller=1U;}
            assert(!App_RuntimeCommandEnter('q'));App_RuntimeSnapshot(&snapshot);assert(!snapshot.id && !queued);
            file_active=0U;memset(&old,0,sizeof(old));
        }
        deploy.source_tf=deploy.pending=1U;assert(App_RuntimeCommandEnter('q'));deploy_pending=0U;deploy.pending=0U;deploy.result=DEPLOY_RECOVERED;
        App_RuntimeCommandLeave('q');App_RuntimeSnapshot(&snapshot);assert(!snapshot.blocks && !strcmp(snapshot.result,"RECOVERED"));
    }
    else if (!strcmp(mode,"deploy_results"))
    {
        const char *results[]={"PASS","TEST_FAIL","REFUSED","LOG_FAIL"};uint32_t n;
        for (n=0U;n<4U;++n)
        {
            assert(App_RuntimeCommandEnter('f'));tf_result=results[n];App_RuntimeCommandLeave('f');App_RuntimeSnapshot(&snapshot);
            assert(snapshot.state==JOB_DONE && !strcmp(snapshot.result,results[n]) && !snapshot.blocks);
            assert(!App_RuntimeCommandEnter('q'));
        }
    }
    else if (!strcmp(mode,"recover_still_pending"))
    {
        assert(App_RuntimeCommandEnter('f'));deploy_pending=1U;deploy.pending=deploy.source_tf=1U;tf_result="RECOVERY_REQUIRED";App_RuntimeCommandLeave('f');
        assert(App_RuntimeCommandEnter('q'));deploy.result=DEPLOY_RECOVERY_REQUIRED;App_RuntimeCommandLeave('q');
        App_RuntimeSnapshot(&snapshot);assert(snapshot.blocks==JOB_BLOCK_DEPLOY && !strcmp(snapshot.result,"RECOVERY_REQUIRED"));
        assert(!App_RuntimeCommandEnter('f') && !App_RuntimeSubmit('v') && !App_RuntimeSubmit('t'));
    }
    else if (!strcmp(mode,"deploy_panel_gate"))
    {
        App_RuntimePanelRequest();assert(!App_RuntimeCommandEnter('f'));run_ui_once();
        assert(App_RuntimeCommandEnter('f'));App_RuntimePanelRequest();run_ui_once();assert(panel_starts==1U);
        tf_result="PASS";App_RuntimeCommandLeave('f');
    }
    else if (!strcmp(mode,"queued_deploy") || !strcmp(mode,"queued_deploy_pending") || !strcmp(mode,"queued_deploy_fail"))
    {
        if (!strcmp(mode,"queued_deploy_fail"))
        {queue_fail=1U;assert(!App_RuntimeSubmit('f'));App_RuntimeSnapshot(&snapshot);assert(!strcmp(snapshot.result,"NOT_STARTED") && !queued);queue_fail=0U;}
        assert(App_RuntimeSubmit('f'));
        assert(!App_RuntimeSubmit('f') && !App_RuntimeSubmit('v') && !App_RuntimeSubmit('t') && !App_RuntimeSubmit('q'));
        assert(!App_RuntimeCommandEnter('f'));
        assert(App_RuntimeTakeCommand(&command) && command=='f' && App_RuntimeCommandEnter(command));
        if (!strcmp(mode,"queued_deploy_pending")) {deploy_pending=1U;deploy.pending=deploy.source_tf=1U;tf_result="RECOVERY_REQUIRED";}
        else {tf_result=!strcmp(mode,"queued_deploy_fail") ? "TEST_FAIL" : "PASS";}
        App_RuntimeCommandLeave('f');App_RuntimeSnapshot(&snapshot);assert(snapshot.command=='f' && !strcmp(snapshot.result,tf_result));
        if (deploy_pending) {assert(snapshot.blocks==JOB_BLOCK_DEPLOY && !App_RuntimeSubmit('f') && !App_RuntimeSubmit('v'));}
        else {assert(!snapshot.blocks && App_RuntimeSubmit('v'));}
    }
    else if (!strcmp(mode,"refuse_operations"))
    {
        const char *c="bsgxwcdlrakXz";
        App_RuntimeSnapshot(&snapshot);id=snapshot.id;
        for (;*c;++c) {assert(!App_RuntimeSubmit((uint8_t)*c) && !App_RuntimeCommandEnter((uint8_t)*c));}
        assert(!App_RuntimeSubmit('j') && App_RuntimeCommandEnter('j'));
        App_RuntimeSnapshot(&snapshot);assert(snapshot.id==id && !queued);
    }
    else if (!strcmp(mode,"panel_start") || !strcmp(mode,"panel_init_fail"))
    {
        fail_panel=!strcmp(mode,"panel_init_fail");
        assert(App_RuntimeCommandEnter('h'));App_RuntimePanelRequest();
        assert(!App_RuntimeSubmit('v') && !App_RuntimeCommandEnter('v') && !App_RuntimeSubmit('t') && !App_RuntimeCommandEnter('t'));
        App_RuntimePanelRequest();assert(!App_RuntimePanelColorRequest());
        App_RuntimeSnapshot(&snapshot);assert(!snapshot.id && !queued);
        run_ui_once();run_ui_once();
        assert(panel_starts==1U && panel_polls==2U && !color_tests);
        assert(App_RuntimeSubmit('v') && App_RuntimeTakeCommand(&command) && App_RuntimeCommandEnter(command));
        image.result=IMAGE_VERIFY_PASS;App_RuntimeCommandLeave('v');
        assert(App_RuntimeCommandEnter('v'));App_RuntimeCommandLeave('v');
    }
    else if (!strcmp(mode,"panel_queued_gate") || !strcmp(mode,"panel_running_gate") || !strcmp(mode,"tf_panel_queued_gate") || !strcmp(mode,"tf_panel_running_gate"))
    {
        if (!strcmp(mode,"panel_queued_gate") || !strcmp(mode,"tf_panel_queued_gate")) {assert(App_RuntimeSubmit(mode[0]=='t' ? 't' : 'v'));}
        else {assert(App_RuntimeCommandEnter(mode[0]=='t' ? 't' : 'v'));}
        App_RuntimePanelRequest();run_ui_once();assert(!panel_starts);
        if (queued) {assert(App_RuntimeTakeCommand(&command) && App_RuntimeCommandEnter(command));}
        image.result=IMAGE_VERIFY_PASS;App_RuntimeCommandLeave(mode[0]=='t' ? 't' : 'v');
        App_RuntimePanelRequest();run_ui_once();assert(panel_starts==1U);
    }
    else if (!strcmp(mode,"pending_gates") || !strcmp(mode,"tf_pending_gates"))
    {
        uint32_t i;
        for (i=0U;i<7U;++i)
        {
            assert(App_RuntimeCommandEnter(mode[0]=='t' ? 't' : 'v'));
            if (i==0U) {file_active=1U;}
            if (i==1U) {deploy_pending=1U;}
            if (i==2U) {old.pending_restore=1U;}
            if (i==3U) {old.pending_control=1U;}
            if (i==4U) {old.pending_registers=1U;}
            if (i==5U) {old.pending_flash=1U;}
            if (i==6U) {old.pending_flash_controller=1U;}
            image.result=IMAGE_VERIFY_FAILED;tf_result="TEST_FAIL";App_RuntimeCommandLeave(mode[0]=='t' ? 't' : 'v');App_RuntimeSnapshot(&snapshot);
            assert(snapshot.blocks);id=snapshot.id;
            assert(!App_RuntimeSubmit('v') && !App_RuntimeCommandEnter('v') && !App_RuntimeSubmit('t') && !App_RuntimeCommandEnter('t'));
            App_RuntimePanelRequest();run_ui_once();assert(!panel_starts);
            App_RuntimeSnapshot(&snapshot);assert(snapshot.id==id && !queued);
            file_active=deploy_pending=0U;memset(&old,0,sizeof(old));
        }
        assert(App_RuntimeCommandEnter('v'));image.result=IMAGE_VERIFY_PASS;App_RuntimeCommandLeave('v');
        App_RuntimeSnapshot(&snapshot);assert(!snapshot.blocks && !strcmp(snapshot.result,"PASS"));
    }
    else if (!strcmp(mode,"queue_fail") || !strcmp(mode,"tf_queue_fail"))
    {
        queue_fail=1U;assert(!App_RuntimeSubmit(mode[0]=='t' ? 't' : 'v'));App_RuntimeSnapshot(&snapshot);
        assert(snapshot.state==JOB_DONE && !strcmp(snapshot.result,"NOT_STARTED") && !queued);
        queue_fail=0U;assert(App_RuntimeSubmit(mode[0]=='t' ? 't' : 'v'));assert(App_RuntimeTakeCommand(&command) && App_RuntimeCommandEnter(command));
        image.result=IMAGE_VERIFY_PASS;App_RuntimeCommandLeave(command);
    }
    else if (!strcmp(mode,"read_fail"))
    {
        assert(App_RuntimeCommandEnter('v'));App_RuntimeProgress("FLASH_READ",512U,21692U);
        image.result=IMAGE_VERIFY_FAILED;App_RuntimeCommandLeave('v');App_RuntimeSnapshot(&snapshot);
        assert(!strcmp(snapshot.result,"TEST_FAIL") && !snapshot.blocks && snapshot.completed==512U);
        assert(App_RuntimeSubmit('v') && App_RuntimeTakeCommand(&command) && App_RuntimeCommandEnter(command));
        image.result=IMAGE_VERIFY_PASS;App_RuntimeCommandLeave('v');
    }
    else if (!strcmp(mode,"log_and_delay"))
    {
        assert(App_RuntimeLogLock());App_RuntimeLogUnlock();irq=1U;assert(!App_RuntimeLogLock());irq=0U;
        HAL_Delay(5U);assert(delay_ticks==6U);App_RuntimeUiYield(1U);assert(delay_ticks==1U);
        App_RuntimePrintStats();assert(strstr(output,"panel=0, touch=0") && strstr(output,"stack_free_words job=123/2048"));
    }
    else if (!strcmp(mode,"tick_wrap"))
    {
        assert(App_RuntimeCommandEnter('v'));tick+=123U;App_RuntimeProgress("IMAGE_VERIFY",256U,21692U);
        App_RuntimeSnapshot(&snapshot);assert(snapshot.elapsed_ms==123U);
        image.result=IMAGE_VERIFY_PASS;App_RuntimeCommandLeave('v');App_RuntimeSnapshot(&snapshot);
        assert(snapshot.elapsed_ms==123U && !strcmp(snapshot.result,"PASS"));
    }
    else {assert(!"unknown case");}
    assert(!depth && !color_tests);
    printf("UI DEPLOY CONST64 real runtime %s PASS (fake kernel; no scheduling/waveform proof).\n",mode);return 0;
}
