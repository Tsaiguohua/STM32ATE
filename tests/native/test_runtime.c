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
static uint8_t inside_ui;
static uint32_t panel_starts,color_tests;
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
{(void)arg;assert(words==2048U && stack && (priority==1U || priority==2U));if (!strcmp(name,"ATE_UI")) {ui_entry=entry;}++tasks;return tcb;}
void vTaskStartScheduler(void) {scheduler=taskSCHEDULER_RUNNING;longjmp(start_jump,1);}
QueueHandle_t xQueueCreateStatic(uint32_t count,uint32_t item,uint8_t *data,StaticQueue_t *storage) {assert(count==1U && item==1U && data);return storage;}
BaseType_t xQueueSend(QueueHandle_t queue,const void *item,TickType_t wait) {(void)queue;assert(wait==0U);if (queued || queue_fail) {return pdFALSE;}queue_byte=*(uint8_t *)item;queued=1U;return pdTRUE;}
BaseType_t xQueueReceive(QueueHandle_t queue,void *item,TickType_t wait) {(void)queue;assert(wait==0U);if (!queued) {return pdFALSE;}*(uint8_t *)item=queue_byte;queued=0U;return pdTRUE;}
SemaphoreHandle_t xSemaphoreCreateMutexStatic(StaticSemaphore_t *storage) {return storage;}
BaseType_t xSemaphoreTake(SemaphoreHandle_t mutex,TickType_t wait) {assert(mutex && wait==1000U);return pdTRUE;}
BaseType_t xSemaphoreGive(SemaphoreHandle_t mutex) {assert(mutex);return pdTRUE;}
void BSP_BoardFatal(AteFaultCode code) {(void)code;assert(!"unexpected fatal");}
HAL_StatusTypeDef BSP_UartPrintf(const char *format,...)
{char buffer[192];int n;va_list args;va_start(args,format);n=vsnprintf(buffer,sizeof(buffer),format,args);va_end(args);assert(n>=0 && n<(int)sizeof(buffer));return HAL_OK;}
void App_BaselinePoll(void) {}
void App_PanelStart(void) {++panel_starts;}
void App_PanelColorTest(void)
{++color_tests;assert(!App_RuntimeCommandEnter('v') && !App_RuntimeSubmit('v') && !App_RuntimePanelColorRequest());}
void App_PanelPoll(void) {}
uint8_t App_PanelReady(void) {return 0U;}
uint8_t App_PanelTouchReady(void) {return 0U;}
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
int main(void)
{
    JobGuard snapshot;uint8_t command;
    if (!setjmp(start_jump)) {App_RuntimeStart();}
    assert(tasks==2U && !depth);
#if ATE_HOST_SWD_DIAGNOSTIC_ONLY
    {
        const char *c="bfsgxwcdlrq";uint32_t id;
        App_RuntimeSnapshot(&snapshot);id=snapshot.id;
        for (;*c;++c) {assert(!App_RuntimeSubmit((uint8_t)*c) && !App_RuntimeCommandEnter((uint8_t)*c));}
        App_RuntimeSnapshot(&snapshot);assert(snapshot.id==id && !queued);
        assert(App_RuntimeSubmit('a') && !App_RuntimeSubmit('v'));assert(App_RuntimeTakeCommand(&command) && command=='a');
        assert(App_RuntimeCommandEnter(command));image.result=IMAGE_VERIFY_FAILED;App_RuntimeCommandLeave('a');
        App_RuntimeSnapshot(&snapshot);assert(!strcmp(snapshot.result,"TEST_FAIL") && !snapshot.blocks);
        assert(App_RuntimeCommandEnter('v'));image.result=IMAGE_VERIFY_PASS;App_RuntimeCommandLeave('v');
        assert(App_RuntimeCommandEnter('t'));App_RuntimeCommandLeave('t');
        /* Publish injected module state on job completion, as the owner does on target. */
        assert(App_RuntimeCommandEnter('t'));file_active=1U;App_RuntimeCommandLeave('t');
        App_RuntimeSnapshot(&snapshot);assert(snapshot.blocks==JOB_BLOCK_FILE);id=snapshot.id;
        assert(!App_RuntimeSubmit('a') && !App_RuntimeCommandEnter('a'));
        App_RuntimeSnapshot(&snapshot);assert(snapshot.id==id && !queued);file_active=0U;
        assert(App_RuntimeCommandEnter('t'));deploy_pending=1U;App_RuntimeCommandLeave('t');
        App_RuntimeSnapshot(&snapshot);assert(snapshot.blocks==JOB_BLOCK_DEPLOY);id=snapshot.id;
        assert(!App_RuntimeSubmit('a') && !App_RuntimeCommandEnter('a'));
        App_RuntimeSnapshot(&snapshot);assert(snapshot.id==id && !queued);deploy_pending=0U;
        assert(App_RuntimeCommandEnter('t'));old.pending_restore=1U;App_RuntimeCommandLeave('t');
        App_RuntimeSnapshot(&snapshot);assert(snapshot.blocks==JOB_BLOCK_LEGACY);id=snapshot.id;
        assert(!App_RuntimeSubmit('a') && !App_RuntimeCommandEnter('a'));
        App_RuntimeSnapshot(&snapshot);assert(snapshot.id==id && !queued);old.pending_restore=0U;
        assert(App_RuntimeCommandEnter('a'));App_RuntimeCommandLeave('a');
        App_RuntimeSnapshot(&snapshot);assert(!snapshot.blocks && !queued);
        puts("Read-only diagnostic runtime: all write jobs refused before queue/start, a/v/t dispatch and busy/file/pending gates PASS (fake kernel).");return 0;
    }
#endif
    assert(App_RuntimeSubmit('v') && !App_RuntimeSubmit('b'));
    assert(!App_RuntimeCommandEnter('v')); /* Console cannot steal queued UI request. */
    assert(App_RuntimeTakeCommand(&command) && command=='v');assert(App_RuntimeCommandEnter(command));
    tick=123U;App_RuntimeProgress("VERIFY",256U,512U);App_RuntimeSnapshot(&snapshot);
    assert(snapshot.state==JOB_RUNNING && snapshot.elapsed_ms==123U && snapshot.completed==256U);
    image.result=IMAGE_VERIFY_PASS;App_RuntimeCommandLeave('v');App_RuntimeSnapshot(&snapshot);assert(!strcmp(snapshot.result,"PASS"));
    assert(!App_RuntimeSubmit('q'));
    assert(App_RuntimeCommandEnter('l'));file_active=1U;App_RuntimeCommandLeave('l');assert(!App_RuntimeSubmit('b'));
    file_active=0U;App_RuntimeFilePollEnd();App_RuntimeSnapshot(&snapshot);assert(snapshot.state==JOB_DONE && !snapshot.blocks);
    assert(App_RuntimeCommandEnter('b'));deploy_pending=1U;deploy.result=DEPLOY_RECOVERY_REQUIRED;App_RuntimeCommandLeave('b');
    assert(!App_RuntimeSubmit('v') && App_RuntimeSubmit('q'));assert(App_RuntimeTakeCommand(&command) && command=='q');assert(App_RuntimeCommandEnter(command));
    deploy_pending=0U;deploy.result=DEPLOY_PASS;App_RuntimeCommandLeave('q');App_RuntimeSnapshot(&snapshot);assert(!strcmp(snapshot.result,"PASS") && !snapshot.blocks);
    assert(App_RuntimeCommandEnter('s'));old.pending_restore=1U;App_RuntimeCommandLeave('s');assert(!App_RuntimeSubmit('b') && App_RuntimeSubmit('r'));
    assert(App_RuntimeTakeCommand(&command));assert(App_RuntimeCommandEnter(command));old.pending_restore=0U;App_RuntimeCommandLeave('r');
    queue_fail=1U;assert(!App_RuntimeSubmit('v'));App_RuntimeSnapshot(&snapshot);assert(snapshot.state==JOB_DONE && !strcmp(snapshot.result,"NOT_STARTED"));queue_fail=0U;
    assert(App_RuntimeLogLock());App_RuntimeLogUnlock();irq=1U;assert(!App_RuntimeLogLock());irq=0U;
    HAL_Delay(5U);assert(delay_ticks==6U);App_RuntimeUiYield(1U);assert(delay_ticks==1U);
    App_RuntimePrintStats();assert(!depth);
    file_active=1U;assert(!App_RuntimePanelColorRequest());file_active=0U;
    old.pending_restore=1U;assert(!App_RuntimePanelColorRequest());old.pending_restore=0U;
    deploy_pending=1U;assert(!App_RuntimePanelColorRequest());deploy_pending=0U;
    assert(App_RuntimeSubmit('v') && !App_RuntimePanelColorRequest());assert(App_RuntimeTakeCommand(&command) && App_RuntimeCommandEnter(command));
    assert(!App_RuntimePanelColorRequest());App_RuntimeCommandLeave('v');
    App_RuntimePanelRequest();assert(!App_RuntimePanelColorRequest());run_ui_once();assert(panel_starts==1U);
    assert(App_RuntimePanelColorRequest() && !App_RuntimePanelColorRequest());assert(!App_RuntimeSubmit('v') && !App_RuntimeCommandEnter('v'));
    run_ui_once();assert(color_tests==1U && !depth);assert(App_RuntimeCommandEnter('v'));App_RuntimeCommandLeave('v');
    puts("Actual runtime static request dispatch, pending/active exclusion and target/file/recovery refusal PASS (fake kernel).");
    assert(App_RuntimeCommandEnter('t') && !App_RuntimeSubmit('v'));
    App_RuntimeProgress("TF_READ",512U,21692U);App_RuntimeCommandLeave('t');
    App_RuntimeSnapshot(&snapshot);assert(!strcmp(snapshot.result,"PASS") && snapshot.command=='t');
    deploy_pending=1U;assert(!App_RuntimeCommandEnter('t') && !App_RuntimeSubmit('t'));deploy_pending=0U;
    /* Refresh/finish after changing the fake pending source, like a real recovery does. */
    assert(App_RuntimeCommandEnter('t'));App_RuntimeCommandLeave('t');
    tf_result="TEST_FAIL";assert(App_RuntimeSubmit('t'));assert(App_RuntimeTakeCommand(&command) && command=='t');
    assert(App_RuntimeCommandEnter(command));App_RuntimeCommandLeave(command);App_RuntimeSnapshot(&snapshot);
    assert(!strcmp(snapshot.result,"TEST_FAIL") && !snapshot.blocks);
    file_active=1U;assert(!App_RuntimeCommandEnter('t') && !App_RuntimeSubmit('t'));file_active=0U;
    old.pending_restore=1U;assert(!App_RuntimeCommandEnter('t') && !App_RuntimeSubmit('t'));old.pending_restore=0U;
    assert(App_RuntimeCommandEnter('g'));tf_result="PASS";App_RuntimeCommandLeave('g');
    assert(App_RuntimeSubmit('g') && !App_RuntimeSubmit('g'));assert(App_RuntimeTakeCommand(&command) && command=='g');
    assert(App_RuntimeCommandEnter(command));tf_result="REFUSED";App_RuntimeCommandLeave(command);App_RuntimeSnapshot(&snapshot);
    assert(!strcmp(snapshot.result,"REFUSED"));
    file_active=1U;assert(!App_RuntimeCommandEnter('g') && !App_RuntimeSubmit('g'));file_active=0U;
    deploy_pending=1U;assert(!App_RuntimeCommandEnter('g') && !App_RuntimeSubmit('g'));deploy_pending=0U;
    assert(App_RuntimeCommandEnter('f'));tf_result="PASS";App_RuntimeCommandLeave('f');
    assert(App_RuntimeSubmit('f') && !App_RuntimeSubmit('f'));assert(App_RuntimeTakeCommand(&command) && command=='f');
    assert(App_RuntimeCommandEnter(command));tf_result="RECOVERY_REQUIRED";deploy_pending=1U;App_RuntimeCommandLeave(command);
    App_RuntimeSnapshot(&snapshot);assert(snapshot.blocks==JOB_BLOCK_DEPLOY && !strcmp(snapshot.result,"RECOVERY_REQUIRED"));
    assert(!App_RuntimeSubmit('f') && !App_RuntimeCommandEnter('f') && App_RuntimeSubmit('q'));
    assert(App_RuntimeTakeCommand(&command) && App_RuntimeCommandEnter(command));deploy_pending=0U;deploy.result=DEPLOY_PASS;App_RuntimeCommandLeave('q');
    file_active=1U;assert(!App_RuntimeCommandEnter('f') && !App_RuntimeSubmit('f'));file_active=0U;
    old.pending_restore=1U;assert(!App_RuntimeCommandEnter('f') && !App_RuntimeSubmit('f'));old.pending_restore=0U;
    puts("Actual runtime with fake kernel: static resources, single-owner queue, serial race, live progress, file exclusion, both pending recoveries, enqueue failure, log ISR guard and yielding delay PASS. No scheduler/board execution.");
    return 0;
}
