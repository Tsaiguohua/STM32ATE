#include "app_panel.h"
#include "app_host_runtime.h"
#include "bsp_panel.h"
#include "bsp_touch.h"
#include "lvgl.h"
#include "ate_config.h"
#include "app_checks_ui_const64_profile.h"
#include "app_tf_catalog.h"
#include "app_report_read.h"
#include "app_report_list.h"
#include "app_report.h"
#include "app_checks.h"
#include "app_report_save_ui.h"
#include <assert.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
static JobGuard job;
static AppReadReport history;
static AppReportList report_list;
static uint32_t read_slot;
void App_ReportListSnapshot(AppReportList *out) {*out=report_list;}
static uint32_t history_requests;
static AppChecksReport checks;
static AppSaveReport saved;
static uint32_t save_attempts,save_logs,save_cancels;
extern uint8_t App_PanelTestSaveOpen(void);
extern uint8_t App_PanelTestSaveConfirm(void);
void App_ChecksSnapshot(AppChecksReport *out) {*out=checks;}
void App_ReportSnapshot(AppSaveReport *out) {*out=saved;}
extern void App_PanelTestAction(uint32_t code);
extern uint8_t App_PanelTestToolsOpen(void);
extern uint8_t App_PanelTestHistoryOpen(void);
void App_ReportReadSnapshot(AppReadReport *out) {*out=history;}
static AppTfCatalogReport catalog;
static AppTfSource selected={"TARGET.BIN",1U,0U};
static uint32_t selections,checks_requests,checks_refused;
void App_TfCatalogSnapshot(AppTfCatalogReport *out) {*out=catalog;}
const char *App_TfCatalogFileStatus(uint8_t status) {(void)status;return "SIZE_LIMIT";}
static uint8_t hint_source;
static char hint_stage[APP_UI_STAGE_BYTES];
static uint32_t tick,submits,flushes,waiting,started;
static uint32_t failure_logs,open_logs,cancel_logs,start_logs,help_opens,help_backs;
static uint32_t touch_inits,pattern_calls;
static BspTouchPoint input_point;
static uint16_t framebuffer[240*280];
static const char *mode;
uint8_t App_RuntimeSubmitReportRead(uint32_t view,uint32_t catalog_id,uint32_t slot)
{
    if (!strcmp(mode,"browser_submit_fail")) {return 0U;}
    if (view!=job.id || catalog_id!=report_list.job_id || slot>=128U || !(report_list.present[slot/8U]&(1U<<(slot%8U)))) {return 0U;}
    if (!JobGuard_Request(&job,'e',0U)) {return 0U;}read_slot=slot;++submits;return 1U;
}

uint32_t HAL_GetTick(void) {return tick;}
void HAL_Delay(uint32_t ms) {tick+=ms;}
void App_RuntimeUiYield(uint32_t ms) {tick+=ms;assert(tick<((!strcmp(mode,"save_cycles") || !strcmp(mode,"tools_cycles")) ? 900000U : !strcmp(mode,"select_cycles") ? 400000U : 250000U));}
void App_RuntimeSnapshot(JobGuard *out) {*out=job;}
void App_RuntimeUiSnapshot(AppUiFeedback *out) {out->job=job;out->source=hint_source;memcpy(out->stage,hint_stage,sizeof(hint_stage));}
uint8_t App_RuntimeSubmit(uint8_t c) {assert(c=='v' || c=='t' || c=='f' || c=='n' || c=='z' || c=='e' || c=='y');if ((!strcmp(mode,"tools_submit_fail") && c=='e') || (!strcmp(mode,"submit_fail") && c=='f') || (!strcmp(mode,"screen_submit_fail") && c=='z')) {return 0U;}if (!JobGuard_Request(&job,c,tick)) {return 0U;}++submits;return 1U;}
void App_RuntimeSelectedSnapshot(AppTfSource *out) {*out=selected;}
uint8_t App_RuntimeSelectFile(uint32_t id,uint32_t index)
{
    if (job.id!=id || job.state!=JOB_DONE || job.command!='n' || job.blocks || strcmp(job.result,"PASS") ||
        !catalog.valid || catalog.result!=CAT_RESULT_PASS || catalog.job_id!=id || catalog.count>APP_CATALOG_FILES || index>=catalog.count ||
        !catalog.files[index].fixed_match || !catalog.files[index].vectors_supported || !catalog.files[index].read_complete || !App_SelectedFileNameValid(catalog.files[index].name)) {return 0U;}
    memcpy(selected.name,catalog.files[index].name,sizeof(selected.name));if (++selected.revision==0U) {selected.revision=1U;}selected.manual=1U;++selections;return 1U;
}
uint8_t App_RuntimeSubmitReportSave(uint32_t view_job,uint32_t check_job)
{
    ++save_attempts;
    if (!strcmp(mode,"save_submit_fail") || !checks.valid || checks.job_id!=check_job || job.id!=view_job) {return 0U;}
    if (!JobGuard_Request(&job,'o',tick)) {return 0U;}++submits;return 1U;
}
uint8_t App_RuntimeSubmitSelectedDeploy(uint32_t revision)
{return revision==selected.revision ? App_RuntimeSubmit('f') : 0U;}
HAL_StatusTypeDef BSP_UartPrintf(const char *format,...)
{
    if (strstr(format,"PANEL REPORT CONFIRM_OPEN") && !strcmp(mode,"save_confirm_log_fail")) {return HAL_ERROR;}
    if (strstr(format,"PANEL REPORT CANCEL")) {++save_cancels;}
    if (strstr(format,"PANEL REPORT SAVE confirmed"))
    {++save_logs;if (!strcmp(mode,"save_log_fail")) {return HAL_ERROR;}if (!strcmp(mode,"save_check_changed")) {++checks.job_id;}}
    if (strstr(format,"PANEL HISTORY REQUEST")) {++history_requests;if (!strcmp(mode,"tools_request_log_fail")) {return HAL_ERROR;}}
    if (strstr(format,"PANEL CHECKS REQUEST")) {++checks_requests;if (!strcmp(mode,"screen_log_fail")) {return HAL_ERROR;}}
    if (strstr(format,"PANEL CHECKS SUBMIT_REFUSED")) {++checks_refused;}
    if (strstr(format,"FILE SELECT_REQUEST") && !strcmp(mode,"select_log_fail")) {return HAL_ERROR;}
    if (strstr(format,"TF START confirmed") && !strcmp(mode,"select_submit_race")) {++selected.revision;}
    if (strstr(format,"PANEL HELP OPEN")) {++help_opens;if (!strcmp(mode,"help_log_fail")) {return HAL_ERROR;}}
    if (strstr(format,"PANEL HELP BACK")) {++help_backs;if (!strcmp(mode,"help_log_fail")) {return HAL_ERROR;}}
    if (strstr(format,"PANEL FLUSH_")) {++failure_logs;}
    if (strstr(format,"CONFIRM_OPEN")) {++open_logs;}
    if (strstr(format,"TF CANCEL")) {++cancel_logs;}
    if (strstr(format,"TF START confirmed")) {++start_logs;if (!strcmp(mode,"start_log_fail")) {return HAL_ERROR;}}
    return HAL_OK;
}
uint32_t BSP_PanelFaultCode(void) {return 77U;}
uint32_t BSP_PanelSpiClockHz(void) {return 1312500U;}
HAL_StatusTypeDef BSP_PanelInit(void) {return !strcmp(mode,"init_fail") || !strcmp(mode,"static_init_fail") ? HAL_ERROR : HAL_OK;}
uint8_t BSP_TouchInit(uint8_t *id) {++touch_inits;*id=0xB5U;return strcmp(mode,"touch_missing")!=0;}
HAL_StatusTypeDef BSP_PanelColorTest(uint32_t *rows)
{
    uint32_t x,y;assert(!waiting);++pattern_calls;*rows=280U;
    for (y=0U;y<280U;++y) {for (x=0U;x<240U;++x) {framebuffer[y*240U+x]=x<80U ? 0xF800U : (x<160U ? 0x07E0U : 0x001FU);}}
    if (!strcmp(mode,"static_fail")) {*rows=3U;return HAL_TIMEOUT;}return HAL_OK;
}
uint8_t BSP_TouchRead(BspTouchPoint *point) {*point=input_point;return 1U;}
HAL_StatusTypeDef BSP_PanelFlush(uint16_t x1,uint16_t y1,uint16_t x2,uint16_t y2,const uint16_t *pixels)
{
    uint32_t x,y,n=0U;assert(!waiting);assert(x1<=x2 && y1<=y2 && x2<240 && y2<280);
    assert((x2-x1+1U)*(y2-y1+1U)<=240U*10U);
    if (!strcmp(mode,"flush_fail")) {return HAL_ERROR;}
    for (y=y1;y<=y2;++y) {for (x=x1;x<=x2;++x) {uint16_t v=pixels[n++];framebuffer[y*240U+x]=(uint16_t)((v<<8U)|(v>>8U));}}
    ++flushes;waiting=1U;started=tick;return HAL_OK;
}
int BSP_PanelPoll(void)
{
    if (!waiting) {return 1;}
    if (!strcmp(mode,"dma_error")) {waiting=0U;return -1;}
    if (!strcmp(mode,"dma_timeout")) {if (tick-started<200U) {return 0;}waiting=0U;return -1;}
    if (tick-started<2U) {return 0;}waiting=0U;return 1;
}
static void step(void) {uint32_t n;for (n=0U;n<15U;++n) {tick+=40U;App_PanelPoll();}}
static void click(uint32_t index)
{
    extern void App_PanelTestAction(uint32_t code);
    lv_obj_t *object=App_PanelTestObject(index);
    if (object) {lv_event_send(object,LV_EVENT_CLICKED,NULL);}
    else
    {
        /* Native-only hook exercises the actual callback's unavailable-code gate. */
        App_PanelTestAction(index);
    }
}
static void tap(uint16_t x,uint16_t y)
{input_point.x=x;input_point.y=y;input_point.pressed=1U;step();input_point.pressed=0U;step();}
static void image(const char *folder,const char *name)
{
    char path[1024];uint32_t n;FILE *file;
    snprintf(path,sizeof(path),"%s/%s.ppm",folder,name);file=fopen(path,"wb");assert(file);
    fprintf(file,"P6\n240 280\n255\n");
    for (n=0U;n<240U*280U;++n) {uint16_t v=framebuffer[n];uint8_t rgb[3]={(uint8_t)(((v>>11U)&31U)*255U/31U),(uint8_t)(((v>>5U)&63U)*255U/63U),(uint8_t)((v&31U)*255U/31U)};fwrite(rgb,1,3,file);}
    fclose(file);
}
static uint8_t help_visible(void) {return !lv_obj_has_flag(App_PanelTestObject(16U),LV_OBJ_FLAG_HIDDEN);}
static uint8_t modal_visible(void) {return !lv_obj_has_flag(App_PanelTestObject(6U),LV_OBJ_FLAG_HIDDEN);}
static void tap_object_raw(uint32_t index)
{lv_area_t a;lv_obj_get_coords(App_PanelTestObject(index),&a);tap((uint16_t)((a.x1+a.x2)/2),(uint16_t)((a.y1+a.y2)/2));}
/* Legacy file scenarios take the new BIN choice explicitly; raw taps below exercise the menu itself. */
static void tap_object(uint32_t index)
{tap_object_raw(index);if (index==7U && App_PanelTestToolsOpen()) {tap_object_raw(26U);}}
static void history_ready(const char *result,const char *stage,uint8_t format_ok)
{
    memset(&history,0,sizeof(history));history.valid=1U;history.job_id=job.id;
    history.bytes=457U;history.crc=0x0B73B034U;history.save_id=2U;history.check_id=1U;
    history.read_complete=history.format_ok=format_ok;strcpy(history.path,"0:/RPT00000.TXT");
    strcpy(history.saved_result,"PASS");strcpy(history.saved_firmware,"0.12.1-REPORT-C64");
    snprintf(history.result,sizeof(history.result),"%s",result);snprintf(history.stage,sizeof(history.stage),"%s",stage);
    hint_source='H';snprintf(hint_stage,sizeof(hint_stage),"%s",stage);
}
static void checks_ready(const char *result)
{
    memset(&checks,0,sizeof(checks));checks.valid=1U;checks.job_id=job.id;checks.revision=selected.revision;checks.manual=selected.manual;
    strcpy(checks.name,"TARGET.BIN");snprintf(checks.result,sizeof(checks.result),"%s",result);
}
static void saved_ready(const char *result)
{
    memset(&saved,0,sizeof(saved));saved.valid=1U;saved.job_id=job.id;saved.check_job_id=checks.job_id;
    strcpy(saved.path,"0:/RPT00001.TXT");saved.bytes=460U;saved.crc=0x12345678U;
    strcpy(saved.stage,!strcmp(result,"PASS") ? "REPORT_DONE" : "CARD_INIT");strcpy(saved.result,result);
    saved.verified=saved.published=!strcmp(result,"PASS");hint_source='R';strcpy(hint_stage,saved.stage);
}
static void open_save_ui(void)
{tap_object_raw(7U);assert(App_PanelTestToolsOpen());tap_object_raw(23U);}
static void no_other_actions(void)
{assert(!App_PanelTestObject(3U) && !App_PanelTestObject(8U) && !App_PanelTestObject(9U) && !App_PanelTestObject(10U));}
static uint8_t files_visible(void) {return !lv_obj_has_flag(App_PanelTestObject(20U),LV_OBJ_FLAG_HIDDEN);}
static void catalog_ready(uint32_t count)
{
    uint32_t i;memset(&catalog,0,sizeof(catalog));catalog.valid=catalog.result=1U;catalog.job_id=job.id;catalog.count=count;
    for (i=0U;i<count && i<APP_CATALOG_FILES;++i)
    {AppCatalogFile *f=&catalog.files[i];snprintf(f->name,sizeof(f->name),i ? "F%lu.BIN" : "TARGET.BIN",(unsigned long)i);f->bytes=f->read_bytes=21692U;f->crc=0xEDF71F2FU;f->sp=0x20001600U;f->reset=0x0800019DU;f->read_complete=f->vectors_supported=1U;f->fixed_match=i==0U;}
}
static void finish(uint8_t command,const char *result,uint32_t flags)
{assert(JobGuard_Start(&job,command,1U,tick));if (command=='n') {catalog_ready(1U);hint_source='T';snprintf(hint_stage,sizeof(hint_stage),"CAT_READY");}if (command=='z') {hint_source='C';snprintf(hint_stage,sizeof(hint_stage),"CHECKS_DONE");JobGuard_Progress(&job,"CHECKS_DONE",2U,2U);}else {JobGuard_Progress(&job,"COMPLETE",21692U,21692U);}JobGuard_Finish(&job,result,flags,tick);step();}
static void drain(void) {uint32_t n=0U;while (waiting) {assert(++n<100U);tick+=3U;App_PanelPoll();}}
int main(int argc,char **argv)
{
    lv_area_t a;uint32_t n,before_id;
    assert(argc==3);mode=argv[1];JobGuard_Init(&job);App_PanelStart();assert(!submits);
    if (!strcmp(mode,"init_fail")) {assert(!App_PanelReady());puts("UI deploy init failure fallback PASS (model)");return 0;}
    step();
    if (!strcmp(mode,"dma_timeout") || !strcmp(mode,"dma_error") || !strcmp(mode,"flush_fail"))
    {assert(!App_PanelReady() && !waiting && !submits && failure_logs==1U);puts("UI deploy flush failure disables actions and releases wait PASS (model)");return 0;}
    assert(App_PanelReady() && flushes>=28U);no_other_actions();assert(!modal_visible());
    {lv_area_t status_area,bar_area,details_area,button_area;
        lv_obj_get_coords(App_PanelTestObject(13U),&status_area);lv_obj_get_coords(App_PanelTestObject(19U),&bar_area);
        lv_obj_get_coords(App_PanelTestObject(12U),&details_area);lv_obj_get_coords(App_PanelTestObject(1U),&button_area);
        assert(status_area.y1==68 && status_area.y2<bar_area.y1 && bar_area.y2<details_area.y1 && details_area.y2<button_area.y1);
    }
    lv_obj_get_coords(App_PanelTestObject(1U),&a);assert(a.x1==12 && a.y1==132 && a.x2==227 && a.y2==171);
    lv_obj_get_coords(App_PanelTestObject(7U),&a);assert(a.x1==12 && a.y1==176 && a.x2==227 && a.y2==215);
    lv_obj_get_coords(App_PanelTestObject(2U),&a);assert(a.x1==12 && a.y1==220 && a.x2==227 && a.y2==259);
    if (!strcmp(mode,"touch_missing"))
    {tap_object(1U);tap_object(7U);tap_object(2U);click(2U);click(4U);click(14U);click(15U);assert(!submits && !modal_visible() && !help_visible());puts("UI deploy missing touch blocks all actions PASS");return 0;}
    assert(App_PanelTouchReady());
    if (!strncmp(mode,"browser_",8U))
    {
        uint32_t count,first;lv_mem_monitor_t before_mem,after_mem;
        tap_object_raw(7U);assert(App_PanelTestToolsOpen() && !job.id && !submits);
        assert(lv_obj_has_state(App_PanelTestObject(23U),LV_STATE_DISABLED));
        tap_object_raw(27U);assert(job.command=='y' && submits==1U && job.state==JOB_QUEUED);
        if (!strcmp(mode,"browser_scan_back")) {tap_object_raw(15U);assert(job.state==JOB_QUEUED);return 0;}
        assert(JobGuard_Start(&job,'y',1U,tick));report_list.valid=1U;report_list.job_id=job.id;report_list.count=3U;
        report_list.present[0]=7U;report_list.size[0]=457U;report_list.size[1]=454U;report_list.size[2]=435U;strcpy(report_list.result,"PASS");strcpy(report_list.stage,"REPORT_LIST_DONE");
        if (!strcmp(mode,"browser_empty")) {report_list.count=0U;report_list.present[0]=0U;}
        if (!strcmp(mode,"browser_failure")) {strcpy(report_list.result,"TEST_FAIL");strcpy(report_list.stage,"CARD_INIT");}
        if (!strcmp(mode,"browser_invalid")) {report_list.size[2]=1024U;report_list.directory[0]=2U;}
        if (!strcmp(mode,"browser_max")) {report_list.count=128U;memset(report_list.present,255,sizeof(report_list.present));for(n=0U;n<128U;++n) {report_list.size[n]=457U;}}
        JobGuard_Finish(&job,report_list.result,0U,tick);step();image(argv[2],"reports_list");
        if (!strcmp(mode,"browser_empty") || !strcmp(mode,"browser_failure"))
        {assert(strstr(lv_label_get_text(App_PanelTestObject(25U)),!strcmp(mode,"browser_empty") ? "No saved reports" : "Report scan failed"));App_PanelTestAction(50U);assert(submits==1U);tap_object_raw(15U);return 0;}
        if (!strcmp(mode,"browser_invalid")) {assert(lv_obj_has_state(App_PanelTestObject(26U),LV_STATE_DISABLED) && lv_obj_has_state(App_PanelTestObject(27U),LV_STATE_DISABLED));return 0;}
        lv_obj_get_coords(App_PanelTestObject(26U),&a);assert(a.x2-a.x1+1==200U && a.y2-a.y1+1==40U);
        if (!strcmp(mode,"browser_external")) {assert(JobGuard_Start(&job,'v',0U,tick));App_PanelTestAction(50U);assert(submits==1U);return 0;}
        if (!strcmp(mode,"browser_reinit")) {drain();App_PanelStart();step();App_PanelTestAction(50U);assert(submits==1U);return 0;}
        if (!strcmp(mode,"browser_max"))
        {for(n=0U;n<64U;++n) {assert(strstr(lv_label_get_text(App_PanelTestObject(25U)),"Reports"));tap_object_raw(23U);}assert(submits==1U && strstr(lv_label_get_text(lv_obj_get_child(App_PanelTestObject(26U),0U)),"RPT00127.TXT"));return 0;}
        tap_object_raw(23U);assert(submits==1U && strstr(lv_label_get_text(lv_obj_get_child(App_PanelTestObject(26U),0U)),"RPT00000.TXT"));image(argv[2],"reports_page2");
        tap_object_raw(23U);first=2U;count=submits;
        /* Compare identical list endpoints before and after forty read/Back cycles. */
        tap_object_raw(26U);
        if (!strcmp(mode,"browser_submit_fail")) {assert(submits==count);return 0;}
        assert(submits==++count && read_slot==first && job.command=='e');
        if (!strcmp(mode,"browser_back_queued")) {tap_object_raw(15U);App_PanelTestAction(50U);assert(submits==count && job.state==JOB_QUEUED);}
        assert(JobGuard_Start(&job,'e',1U,tick));
        if (!strcmp(mode,"browser_back_running")) {tap_object_raw(15U);App_PanelTestAction(50U);assert(submits==count && job.state==JOB_RUNNING);}
        history_ready("PASS","HISTORY_DONE",1U);strcpy(history.path,"0:/RPT00002.TXT");history.bytes=435U;history.crc=0x75EECAA3U;strcpy(history.saved_result,"TEST_FAIL");
        if (!strcmp(mode,"browser_read_fail")) {strcpy(history.result,"TEST_FAIL");strcpy(history.stage,"REPORT_FORMAT");history.format_ok=0U;}
        JobGuard_Finish(&job,history.result,0U,tick);step();image(argv[2],"selected_report");
        if (strcmp(mode,"browser_back_queued") && strcmp(mode,"browser_back_running"))
        {assert(strstr(lv_label_get_text(App_PanelTestObject(24U)),!strcmp(mode,"browser_read_fail") ? "REPORT_FORMAT" : "Saved result: TEST_FAIL"));tap_object_raw(15U);}
        assert(submits==count && strstr(lv_label_get_text(App_PanelTestObject(25U)),"Reports 1/2"));
        if (!strcmp(mode,"browser_cycles"))
        {
            lv_mem_monitor(&before_mem);
            for(n=0U;n<40U;++n)
            {tap_object_raw(26U);assert(submits==++count && read_slot==2U);assert(JobGuard_Start(&job,'e',1U,tick));history_ready("PASS","HISTORY_DONE",1U);JobGuard_Finish(&job,"PASS",0U,tick);step();tap_object_raw(15U);assert(lv_mem_test()==LV_RES_OK);}
            lv_mem_monitor(&after_mem);assert(before_mem.free_size==after_mem.free_size);printf("40 selected read/Back cycles heap %lu -> %lu PASS\n",(unsigned long)before_mem.free_size,(unsigned long)after_mem.free_size);
        }
        tap_object_raw(15U);assert(submits==count && !checks.valid && !saved.valid);return 0;
    }
    if (!strcmp(mode,"submit_fail") || !strcmp(mode,"start_log_fail"))
    {
        tap_object(2U);assert(modal_visible());tap_object(4U);assert(!modal_visible() && !submits && !job.id);
        click(4U);assert(!submits && start_logs==1U);
        puts("UI deploy START log/API failure leaves no submitted job and consumes confirmation PASS");return 0;
    }
    if (!strcmp(mode,"confirm_guards"))
    {
        click(4U);assert(!submits);tap_object(2U);click(1U);click(7U);assert(!submits && modal_visible());
        tap_object(5U);click(4U);assert(!submits && !job.id && !modal_visible());
        tap_object(2U);assert(JobGuard_Start(&job,'v',0U,tick));click(4U);assert(!submits && !modal_visible());JobGuard_Finish(&job,"PASS",0U,tick);step();
        tap_object(2U);assert(JobGuard_Start(&job,'t',0U,tick));JobGuard_Finish(&job,"PASS",0U,tick);click(4U);assert(!submits && !modal_visible());step();
        tap_object(2U);job.blocks=JOB_BLOCK_FILE;click(4U);assert(!submits && !modal_visible());job.blocks=0U;step();
        tap_object(2U);tap_object(4U);click(4U);assert(submits==1U && job.command=='f' && start_logs==1U);
        puts("UI deploy hidden/repeated/stale/busy/blocked START and background read callbacks guarded PASS");return 0;
    }
    if (!strcmp(mode,"stale_poll"))
    {
        tap_object(2U);assert(modal_visible());assert(JobGuard_Start(&job,'v',0U,tick));step();assert(!modal_visible());
        JobGuard_Finish(&job,"PASS",0U,tick);step();click(4U);assert(!submits);
        puts("UI deploy external UART job invalidates open confirmation in render path PASS");return 0;
    }
    if (!strcmp(mode,"reinit"))
    {
        tap_object(2U);assert(modal_visible());drain();App_PanelStart();step();assert(!modal_visible());click(4U);assert(!submits);
        tap_object(2U);tap_object(4U);assert(submits==1U && job.command=='f');
        puts("UI deploy h reinitialization cancels stale confirmation PASS");return 0;
    }
    if (!strcmp(mode,"jobid_wrap"))
    {
        job.id=0xFFFFFFFFU;tap_object(2U);assert(JobGuard_Start(&job,'v',0U,tick));assert(job.id==0U);JobGuard_Finish(&job,"PASS",0U,tick);
        click(4U);assert(!submits && !modal_visible());step();tap_object(2U);tap_object(4U);assert(submits==1U && job.id==1U);
        puts("UI deploy confirmation expires when job id crosses zero PASS");return 0;
    }
    if (!strcmp(mode,"pending") || !strcmp(mode,"pending_notice"))
    {
        uint32_t flags[]={JOB_BLOCK_DEPLOY,JOB_BLOCK_DEPLOY|JOB_BLOCK_FILE,JOB_BLOCK_DEPLOY|JOB_BLOCK_LEGACY,JOB_BLOCK_FILE,JOB_BLOCK_LEGACY};
        for (n=0U;n<5U;++n)
        {
            job.blocks=flags[n];step();click(1U);click(7U);click(2U);click(4U);tap_object(2U);
            assert(!submits && !modal_visible() && lv_obj_has_state(App_PanelTestObject(2U),LV_STATE_DISABLED));
            assert(!strcmp(lv_label_get_text(App_PanelTestObject(11U)),n==0U ? "Keep power / open Help" : "Blocked / check UART"));
        }
        puts("UI deploy pending disables reads/deploy, refuses START and preserves UART-q-only recovery PASS");return 0;
    }
    if (!strcmp(mode,"hidden_actions"))
    {
        uint32_t codes[]={0U,3U,6U,8U,9U,10U,0xFFFFFFFFU};
        extern void App_PanelTestAction(uint32_t code);
        for (n=0U;n<sizeof(codes)/sizeof(codes[0]);++n) {App_PanelTestAction(codes[n]);}
        click(4U);assert(!submits && !modal_visible());no_other_actions();
        puts("UI deploy unsupported write/navigation/recovery actions absent and refused PASS");return 0;
    }
    if (!strcmp(mode,"modal_cycles"))
    {
        lv_mem_monitor_t before,after;uint32_t expected=0U;
        tap_object(2U);tap_object(5U);lv_mem_monitor(&before);
        for (n=0U;n<40U;++n)
        {
            before_id=job.id;tap_object(2U);assert(modal_visible() && submits==expected);
            if (!(n&1U)) {tap_object(5U);assert(job.id==before_id);}
            else {tap_object(4U);++expected;assert(submits==expected && job.command=='f');finish('f',"PASS",0U);}
            assert(!modal_visible() && lv_mem_test()==LV_RES_OK);
        }
        lv_mem_monitor(&after);assert(after.free_size+256U>=before.free_size);
        printf("UI deploy 40 modal cycles (20 cancels/20 simulated jobs): heap free %lu -> %lu, integrity PASS; no hardware.\n",(unsigned long)before.free_size,(unsigned long)after.free_size);return 0;
    }
    if (!strcmp(mode,"deploy_recovery"))
    {
        tap_object(2U);tap_object(4U);assert(submits==1U && job.command=='f');assert(JobGuard_Start(&job,'f',1U,tick));JobGuard_Progress(&job,"PROGRAM",4096U,21692U);step();image(argv[2],"program");
        JobGuard_Finish(&job,"RECOVERY_REQUIRED",JOB_BLOCK_DEPLOY,tick);step();image(argv[2],"recovery_pending");
        click(2U);click(4U);assert(submits==1U && !modal_visible());
        assert(JobGuard_Start(&job,'q',0U,tick));JobGuard_Progress(&job,"RECOVER_VERIFY",32768U,32768U);step();image(argv[2],"recover_progress");
        JobGuard_Finish(&job,"PASS",0U,tick);step();tap_object(1U);assert(submits==2U && job.command=='z');
        puts("UI deploy pending/read/deploy interlock and UART recovery display/read reuse PASS");return 0;
    }
    if (!strncmp(mode,"screen_",7U))
    {
        lv_mem_monitor_t before_mem,after_mem;
        assert(!strcmp(lv_label_get_text(lv_obj_get_child(App_PanelTestObject(1U),0U)),"Run checks"));
        image(argv[2],"screen_ready");
        if (!strcmp(mode,"screen_log_fail"))
        {click(1U);assert(checks_requests==1U && !submits && !job.id && strstr(lv_label_get_text(App_PanelTestObject(11U)),"NOT STARTED"));puts("Screen checks log failure refuses enqueue PASS");return 0;}
        if (!strcmp(mode,"screen_submit_fail"))
        {tap_object(1U);assert(checks_requests==1U && checks_refused==1U && !submits && job.state!=JOB_RUNNING);puts("Screen checks submit refusal starts no job PASS");return 0;}
        if (!strcmp(mode,"screen_modal"))
        {
            tap_object(14U);click(1U);assert(!checks_requests && !submits);tap_object(15U);
            tap_object(2U);click(1U);assert(modal_visible() && !checks_requests && !submits);tap_object(5U);
            tap_object(7U);click(1U);assert(!checks_requests && submits==1U);finish('n',"PASS",0U);click(1U);assert(!checks_requests && submits==1U);tap_object(21U);
            puts("Help, confirm and file overlays cannot trigger hidden checks PASS");return 0;
        }
        tap_object(1U);assert(checks_requests==1U && submits==1U && job.id==1U && job.command=='z' && job.state==JOB_QUEUED);
        click(1U);click(1U);assert(checks_requests==1U && submits==1U);
        assert(JobGuard_Start(&job,'z',1U,tick));JobGuard_Progress(&job,"TF_READ",4096U,21692U);step();image(argv[2],"screen_tf");
        click(1U);click(7U);click(2U);assert(checks_requests==1U && submits==1U);
        JobGuard_Progress(&job,"IMAGE_VERIFY",4096U,21692U);step();image(argv[2],"screen_B");
        hint_source='C';snprintf(hint_stage,sizeof(hint_stage),"CHECKS_DONE");JobGuard_Progress(&job,"CHECKS_DONE",2U,2U);JobGuard_Finish(&job,"PASS",0U,tick);step();
        assert(strstr(lv_label_get_text(App_PanelTestObject(13U)),"CHECKS PASS") && job.id==1U && submits==1U);image(argv[2],"screen_pass");
        if (!strcmp(mode,"screen_cycles"))
        {
            lv_mem_monitor(&before_mem);
            for(n=0U;n<40U;++n) {tap_object(1U);assert(job.command=='z');finish('z',"PASS",0U);assert(lv_mem_test()==LV_RES_OK);}
            lv_mem_monitor(&after_mem);assert(checks_requests==41U && submits==41U && job.id==41U && after_mem.free_size+256U>=before_mem.free_size);
            printf("40 screen checks cycles heap %lu -> %lu PASS\n",(unsigned long)before_mem.free_size,(unsigned long)after_mem.free_size);
        }
        assert(lv_mem_test()==LV_RES_OK);puts("Actual touch Run checks queues exactly one z, duplicates blocked, TF/B/PASS and reuse PASS");return 0;
    }
    if (!strncmp(mode,"checks_",7U))
    {
        tap_object(2U);assert(modal_visible());assert(JobGuard_Start(&job,'z',0U,tick));
        JobGuard_Progress(&job,"CHECK_TF",0U,2U);step();assert(!modal_visible());
        click(1U);click(2U);click(4U);click(7U);assert(!submits && job.command=='z');
        hint_source='C';snprintf(hint_stage,sizeof(hint_stage),"CHECKS_DONE");
        if (!strcmp(mode,"checks_tf_fail")) {hint_source='T';snprintf(hint_stage,sizeof(hint_stage),"CARD_INIT");}
        if (!strcmp(mode,"checks_b_fail")) {hint_source='V';snprintf(hint_stage,sizeof(hint_stage),"FLASH_READ");}
        if (!strcmp(mode,"checks_busy_help")) {tap_object(14U);assert(help_visible() && strstr(lv_label_get_text(App_PanelTestObject(18U)),"Working"));}
        if (!strcmp(mode,"checks_log_fail")) {snprintf(hint_stage,sizeof(hint_stage),"SUMMARY_LOG");}
        if (!strcmp(mode,"checks_stopped")) {snprintf(hint_stage,sizeof(hint_stage),"SOURCE_CHANGED");}
        JobGuard_Progress(&job,"CHECKS_DONE",!strcmp(mode,"checks_tf_fail") ? 0U : !strcmp(mode,"checks_b_fail") || !strcmp(mode,"checks_stopped") ? 1U : 2U,2U);
        JobGuard_Finish(&job,!strcmp(mode,"checks_stopped") ? "REFUSED" : !strcmp(mode,"checks_tf_fail") || !strcmp(mode,"checks_b_fail") ? "TEST_FAIL" : !strcmp(mode,"checks_log_fail") ? "LOG_FAIL" : "PASS",!strcmp(mode,"checks_pending") ? JOB_BLOCK_DEPLOY : 0U,tick);step();
        assert(strstr(lv_label_get_text(App_PanelTestObject(13U)),!strcmp(mode,"checks_tf_fail") ? "TF INIT FAILED" : !strcmp(mode,"checks_b_fail") ? "B VERIFY FAILED" : !strcmp(mode,"checks_log_fail") ? "LOG ERROR" : !strcmp(mode,"checks_pending") ? "KEEP POWER" : !strcmp(mode,"checks_stopped") ? "CHECKS STOPPED" : "CHECKS PASS"));
        if (!strcmp(mode,"checks_busy_help")) {assert(strstr(lv_label_get_text(App_PanelTestObject(18U)),"Check complete"));tap_object(15U);assert(!help_visible());}
        image(argv[2],mode);assert(lv_mem_test()==LV_RES_OK && !submits);puts("Actual LVGL combined checks outcome/owner/stale-confirm interlocks PASS");return 0;
    }
    if (!strncmp(mode,"select_",7U))
    {
        uint32_t original;lv_area_t info_area,use_area,back_area;lv_mem_monitor_t mem_before,mem_after;
        if (!strcmp(mode,"select_hidden"))
        {click(23U);tap_object(14U);click(23U);tap_object(15U);assert(!selections && !submits);puts("Hidden select action refused PASS");return 0;}
        tap_object(7U);finish('n',"PASS",0U);original=job.id;
        if (!strcmp(mode,"select_alt")) {snprintf(catalog.files[0].name,sizeof(catalog.files[0].name),"ALT.BIN");}
        if (!strcmp(mode,"select_refused")) {catalog.files[0].fixed_match=0U;}
        tap_object(26U);assert(files_visible() && job.id==original && submits==1U);
        lv_obj_get_coords(App_PanelTestObject(24U),&info_area);lv_obj_get_coords(App_PanelTestObject(23U),&use_area);lv_obj_get_coords(App_PanelTestObject(21U),&back_area);
        assert(info_area.y2<use_area.y1 && use_area.y2<back_area.y1 && use_area.x2-use_area.x1+1==200 && use_area.y2-use_area.y1+1==36);
        image(argv[2],"select_detail");
        if (!strcmp(mode,"select_pending")) {job.blocks=JOB_BLOCK_DEPLOY;step();click(23U);assert(!selections);puts("Pending cannot select source PASS");return 0;}
        if (!strcmp(mode,"select_external"))
        {assert(JobGuard_Start(&job,'v',0U,tick));click(23U);assert(!files_visible() && !selections);puts("External job invalidates source selection PASS");return 0;}
        if (!strcmp(mode,"select_refused") || !strcmp(mode,"select_log_fail"))
        {click(23U);assert(files_visible() && !selections && !selected.manual && submits==1U);puts("Non-reference/log-failed selection refused PASS");return 0;}
        tap_object(23U);assert(!files_visible() && selections==1U && job.id==original && submits==1U && selected.manual);
        assert(!strcmp(selected.name,!strcmp(mode,"select_alt") ? "ALT.BIN" : "TARGET.BIN"));
        image(argv[2],"selected_home");tap_object(2U);assert(modal_visible());
        assert(strstr(lv_label_get_text(lv_obj_get_child(App_PanelTestObject(6U),1U)),selected.name));image(argv[2],"selected_confirm");
        if (!strcmp(mode,"select_stale_revision"))
        {++selected.revision;click(4U);assert(!modal_visible() && submits==1U && !start_logs);tap_object(2U);++selected.revision;step();assert(!modal_visible());puts("Source revision invalidates START before callback and poll PASS");return 0;}
        if (!strcmp(mode,"select_submit_race"))
        {tap_object(4U);assert(submits==1U && start_logs==1U && !modal_visible());puts("Atomic submit rejects changed source after START log PASS");return 0;}
        tap_object(5U);assert(!modal_visible() && job.id==original && submits==1U);
        if (!strcmp(mode,"select_cycles"))
        {
            lv_mem_monitor(&mem_before);
            for(n=0U;n<40U;++n)
            {tap_object(7U);finish('n',"PASS",0U);original=job.id;tap_object(26U);tap_object(23U);tap_object(2U);tap_object(5U);assert(job.id==original && !modal_visible() && lv_mem_test()==LV_RES_OK);}
            lv_mem_monitor(&mem_after);assert(mem_after.free_size+256U>=mem_before.free_size);
            printf("40 select/confirm/cancel cycles heap %lu -> %lu PASS\n",(unsigned long)mem_before.free_size,(unsigned long)mem_after.free_size);return 0;
        }
        tap_object(2U);tap_object(4U);assert(submits==2U && job.command=='f' && selections==1U);click(4U);assert(submits==2U);
        puts("Actual LVGL selection, file-name confirmation, Cancel and guarded single submit PASS; no hardware.");return 0;
    }
    if (!strncmp(mode,"files_",6U))
    {
        uint32_t before;tap_object(7U);assert(files_visible() && submits==1U && job.command=='n');before=job.id;
        click(1U);click(2U);click(4U);click(7U);click(14U);assert(submits==1U && job.id==before && files_visible());
        if (!strcmp(mode,"files_busy_back"))
        {
            tap_object(21U);assert(!files_visible());finish('n',"PASS",0U);tap_object(7U);assert(submits==2U && job.id==before+1U);click(26U);assert(submits==2U);finish('n',"PASS",0U);
        }
        else {finish('n',"PASS",0U);}
        if (!strcmp(mode,"files_pages")) {catalog_ready(8U);step();tap_object(23U);tap_object(23U);tap_object(23U);assert(!App_PanelTestObject(28U));tap_object(27U);assert(strstr(lv_label_get_text(App_PanelTestObject(25U)),"F7.BIN"));image(argv[2],"page3_info");tap_object(21U);}
        else if (!strcmp(mode,"files_empty") || !strcmp(mode,"files_partial_empty"))
        {catalog_ready(0U);catalog.limited=!strcmp(mode,"files_partial_empty");step();assert(strstr(lv_label_get_text(App_PanelTestObject(24U)),catalog.limited ? "Scan limit reached" : "No supported BIN"));image(argv[2],mode);}
        else if (!strcmp(mode,"files_failure"))
        {catalog.result=2U;snprintf(catalog.stage,sizeof(catalog.stage),"CARD_INIT");snprintf(job.result,sizeof(job.result),"TEST_FAIL");step();assert(strstr(lv_label_get_text(App_PanelTestObject(25U)),"TF scan failed"));image(argv[2],mode);}
        else if (!strcmp(mode,"files_stale"))
        {assert(JobGuard_Start(&job,'v',0U,tick));step();assert(!files_visible());click(26U);assert(submits==1U);puts("Catalog closes stale view after external job, no hidden file action PASS");return 0;}
        else if (!strcmp(mode,"files_reinit"))
        {drain();App_PanelStart();step();assert(!files_visible() && !help_visible());puts("Catalog reinitialization closes file page without new job PASS");return 0;}
        else if (!strcmp(mode,"files_pending"))
        {job.blocks=JOB_BLOCK_DEPLOY;step();click(26U);click(4U);assert(submits==1U && strstr(lv_label_get_text(App_PanelTestObject(24U)),"Keep A and B"));tap_object(21U);assert(!files_visible());puts("Catalog pending blocks rows/START, Back remains read-only PASS");return 0;}
        else
        {
            image(argv[2],"file_list");tap_object(26U);assert(strstr(lv_label_get_text(App_PanelTestObject(24U)),"EDF71F2F"));
            assert(strstr(lv_label_get_text(App_PanelTestObject(24U)),"Fixed B match: YES"));image(argv[2],"file_info");click(4U);click(2U);assert(submits==(!strcmp(mode,"files_busy_back") ? 2U : 1U));tap_object(21U);
        }
        tap_object(21U);assert(!files_visible());
        if (!strcmp(mode,"files_cycles"))
        {
            lv_mem_monitor_t before_mem,after_mem;lv_mem_monitor(&before_mem);
            for (n=0U;n<20U;++n) {tap_object(7U);finish('n',"PASS",0U);before=job.id;tap_object(26U);tap_object(21U);tap_object(21U);assert(job.id==before && !files_visible() && lv_mem_test()==LV_RES_OK);}
            lv_mem_monitor(&after_mem);assert(after_mem.free_size+256U>=before_mem.free_size);printf("20 catalog scan/view/back cycles heap %lu -> %lu PASS\n",(unsigned long)before_mem.free_size,(unsigned long)after_mem.free_size);
        }
        assert(lv_mem_test()==LV_RES_OK);puts("Actual LVGL catalog list/details/Back read-only, fixed deployment scope PASS");return 0;
    }
    if (!strncmp(mode,"help_",5U))
    {
        lv_area_t body_area,back_area;
        assert(!help_visible());
        lv_obj_get_coords(App_PanelTestObject(14U),&a);assert(a.x1==12 && a.y1==18 && a.x2==227 && a.y2==65);
        lv_obj_get_coords(App_PanelTestObject(17U),&body_area);lv_obj_get_coords(App_PanelTestObject(15U),&back_area);
        assert(body_area.y2<back_area.y1 && back_area.y2<280 && back_area.x2<240);
        assert(back_area.x2-back_area.x1+1==200 && back_area.y2-back_area.y1+1==36);
        if (!strcmp(mode,"help_confirm")) {lv_area_t help_area,confirm_area;tap_object(2U);assert(modal_visible());lv_obj_get_coords(App_PanelTestObject(14U),&help_area);lv_obj_get_coords(App_PanelTestObject(6U),&confirm_area);assert(help_area.y2<confirm_area.y1);}
        if (!strcmp(mode,"help_busy")) {assert(JobGuard_Start(&job,'v',0U,tick));JobGuard_Progress(&job,"IMAGE_VERIFY",4096U,21692U);}
        if (!strcmp(mode,"help_pending")) {assert(JobGuard_Start(&job,'f',0U,tick));JobGuard_Finish(&job,"RECOVERY_REQUIRED",JOB_BLOCK_DEPLOY,tick);}
        if (!strcmp(mode,"help_results")) {assert(JobGuard_Start(&job,'t',0U,tick));hint_source='T';snprintf(hint_stage,sizeof(hint_stage),"CARD_INIT");JobGuard_Finish(&job,"TEST_FAIL",0U,tick);}
        if (!strcmp(mode,"help_log_result")) {assert(JobGuard_Start(&job,'f',0U,tick));hint_source='D';JobGuard_Finish(&job,"LOG_FAIL",0U,tick);}
        before_id=job.id;tap_object(14U);assert(help_visible() && !modal_visible() && !submits && job.id==before_id);
        assert(lv_obj_has_flag(App_PanelTestObject(14U),LV_OBJ_FLAG_HIDDEN));
        assert(lv_obj_has_state(App_PanelTestObject(1U),LV_STATE_DISABLED));
        click(1U);click(7U);click(2U);click(4U);click(5U);click(14U);assert(!submits && job.id==before_id && help_visible() && help_opens==1U);
        if (!strcmp(mode,"help_busy"))
        {
            assert(strstr(lv_label_get_text(App_PanelTestObject(18U)),"Working"));
            JobGuard_Progress(&job,"IMAGE_VERIFY",8192U,21692U);step();assert(strstr(lv_label_get_text(App_PanelTestObject(12U)),"8192"));
        }
        else if (!strcmp(mode,"help_pending"))
        {
            assert(strstr(lv_label_get_text(App_PanelTestObject(17U)),"Do not reset or reflash A"));
            assert(strstr(lv_label_get_text(App_PanelTestObject(17U)),"(q)"));
            image(argv[2],"help_tf_pending");job.blocks|=JOB_BLOCK_FILE;step();
            assert(!strstr(lv_label_get_text(App_PanelTestObject(17U)),"(q)"));
            assert(strstr(lv_label_get_text(App_PanelTestObject(18U)),"Recovery"));
        }
        else if (!strcmp(mode,"help_results")) {assert(strstr(lv_label_get_text(App_PanelTestObject(17U)),"Check card"));}
        else if (!strcmp(mode,"help_log_result")) {assert(strstr(lv_label_get_text(App_PanelTestObject(17U)),"Log output was incomplete"));assert(strstr(lv_label_get_text(App_PanelTestObject(18U)),"Check UART log"));}
        else {assert(strstr(lv_label_get_text(App_PanelTestObject(17U)),"Only A needs a TF card"));}
        image(argv[2],mode);
        if (!strcmp(mode,"help_reinit")) {drain();App_PanelStart();step();assert(!help_visible() && !modal_visible() && !submits && job.id==before_id);}
        else {tap_object(15U);assert(!help_visible() && !submits && job.id==before_id && help_backs==1U);}
        assert(!lv_obj_has_flag(App_PanelTestObject(14U),LV_OBJ_FLAG_HIDDEN));
        click(4U);assert(!submits); /* Help consumed the old deployment confirmation. */
        if (!strcmp(mode,"help_confirm")) {tap_object(2U);tap_object(4U);assert(submits==1U && job.command=='f');}
        else if (!strcmp(mode,"help_busy"))
        {
            assert(lv_obj_has_state(App_PanelTestObject(1U),LV_STATE_DISABLED));
            hint_source='V';snprintf(hint_stage,sizeof(hint_stage),"COMPLETE");JobGuard_Finish(&job,"PASS",0U,tick);step();
            assert(strstr(lv_label_get_text(App_PanelTestObject(13U)),"B IMAGE OK"));
        }
        else if (!strcmp(mode,"help_pending")) {click(1U);click(2U);assert(!submits);}
        else if (!strcmp(mode,"help_results"))
        {
            assert(JobGuard_Start(&job,'v',0U,tick));hint_source='V';snprintf(hint_stage,sizeof(hint_stage),"COMPLETE");
            JobGuard_Finish(&job,"PASS",0U,tick);step();tap_object(14U);
            assert(strstr(lv_label_get_text(App_PanelTestObject(18U)),"Check complete"));image(argv[2],"help_pass");tap_object(15U);
        }
        else if (!strcmp(mode,"help_hit_area"))
        {
            static const uint16_t points[][2]={{120U,42U},{20U,42U},{220U,42U},{120U,26U},{120U,58U}};
            for (n=0U;n<sizeof(points)/sizeof(points[0]);++n)
            {tap(points[n][0],points[n][1]);assert(help_visible() && job.id==before_id && !submits);tap_object(15U);assert(!help_visible() && job.id==before_id && !submits);}
            puts("216x48 Help center/left/right/top/bottom pointer hits, no jobs, PASS");
        }
        else if (!strcmp(mode,"help_cycles"))
        {
            lv_mem_monitor_t before,after;lv_mem_monitor(&before);
            for (n=0U;n<40U;++n) {tap_object(14U);click(4U);tap_object(15U);assert(!help_visible() && !submits && job.id==before_id && lv_mem_test()==LV_RES_OK);}
            lv_mem_monitor(&after);assert(after.free_size+256U>=before.free_size);
            printf("40 read-only help cycles heap %lu -> %lu, no jobs and integrity PASS\n",(unsigned long)before.free_size,(unsigned long)after.free_size);
        }
        else if (!strcmp(mode,"help_external"))
        {
            tap_object(14U);assert(JobGuard_Start(&job,'v',0U,tick));step();
            assert(strstr(lv_label_get_text(App_PanelTestObject(18U)),"Working"));click(4U);assert(!submits);
            JobGuard_Finish(&job,"RECOVERY_REQUIRED",JOB_BLOCK_DEPLOY,tick);step();assert(strstr(lv_label_get_text(App_PanelTestObject(18U)),"Recovery"));
            job.blocks=0U;job.state=JOB_DONE;snprintf(job.result,sizeof(job.result),"RECOVERED");step();
            assert(strstr(lv_label_get_text(App_PanelTestObject(18U)),"Read checks available"));image(argv[2],"help_recovered");tap_object(15U);
        }
        assert(lv_mem_test()==LV_RES_OK);puts("Actual LVGL read-only help, latest state and event interlocks PASS");return 0;
    }
    if (!strncmp(mode,"save_",5U))
    {
        lv_mem_monitor_t before_mem,after_mem;uint32_t count;
        if (!strcmp(mode,"save_history_only"))
        {
            tap_object_raw(7U);tap_object_raw(27U);assert(JobGuard_Start(&job,'e',1U,tick));history_ready("PASS","HISTORY_DONE",1U);JobGuard_Finish(&job,"PASS",0U,tick);step();tap_object_raw(15U);
            tap_object_raw(7U);assert(!checks.valid && lv_obj_has_state(App_PanelTestObject(23U),LV_STATE_DISABLED));
            App_PanelTestAction(42U);assert(!modal_visible() && !save_attempts && submits==1U);tap_object_raw(15U);return 0;
        }
        if (!strcmp(mode,"save_unavailable"))
        {
            tap_object_raw(7U);assert(lv_obj_has_state(App_PanelTestObject(23U),LV_STATE_DISABLED));
            image(argv[2],"save_disabled");tap_object_raw(23U);App_PanelTestAction(42U);assert(!modal_visible() && !submits && !save_logs);tap_object_raw(15U);return 0;
        }
        if (!strcmp(mode,"save_wrap")) {job.id=0xFFFFFFFEU;}
        if (!strcmp(mode,"save_cycles")) {job.id=98U;}
        tap_object(1U);finish('z',!strcmp(mode,"save_failed_checks") ? "TEST_FAIL" : "PASS",0U);checks_ready(!strcmp(mode,"save_failed_checks") ? "TEST_FAIL" : "PASS");
        if (!strcmp(mode,"save_after_history"))
        {tap_object_raw(7U);tap_object_raw(27U);assert(JobGuard_Start(&job,'e',1U,tick));history_ready("PASS","HISTORY_DONE",1U);JobGuard_Finish(&job,"PASS",0U,tick);step();tap_object_raw(15U);}
        count=submits;before_id=job.id;open_save_ui();
        if (!strcmp(mode,"save_confirm_log_fail")) {assert(!modal_visible() && !save_attempts && submits==count);return 0;}
        assert(modal_visible() && App_PanelTestSaveConfirm() && submits==count && job.id==before_id);
        assert(!strcmp(lv_label_get_text(lv_obj_get_child(App_PanelTestObject(4U),0U)),"SAVE"));
        assert(strstr(lv_label_get_text(lv_obj_get_child(App_PanelTestObject(6U),0U)),"Save checks to TF?"));
        image(argv[2],"save_confirm");
        if (!strcmp(mode,"save_cancel") || !strcmp(mode,"save_deploy_switch"))
        {
            tap_object(5U);click(4U);assert(!modal_visible() && !save_attempts && submits==count && save_cancels==1U && job.id==before_id);
            if (!strcmp(mode,"save_deploy_switch"))
            {tap_object(2U);assert(modal_visible() && !App_PanelTestSaveConfirm());assert(!strcmp(lv_label_get_text(lv_obj_get_child(App_PanelTestObject(4U),0U)),"START"));assert(strstr(lv_label_get_text(lv_obj_get_child(App_PanelTestObject(6U),0U)),"Program B"));tap_object(5U);assert(submits==count);}
            return 0;
        }
        if (!strcmp(mode,"save_help_cancel")) {tap_object(14U);tap_object(15U);click(4U);assert(!save_attempts && submits==count && !modal_visible());return 0;}
        if (!strcmp(mode,"save_stale_job")) {assert(JobGuard_Start(&job,'v',0U,tick));click(4U);assert(!save_attempts && submits==count);return 0;}
        if (!strcmp(mode,"save_pending")) {job.blocks=JOB_BLOCK_DEPLOY;click(4U);assert(!save_attempts && submits==count);return 0;}
        tap_object(4U);
        if (!strcmp(mode,"save_log_fail") || !strcmp(mode,"save_submit_fail") || !strcmp(mode,"save_check_changed"))
        {assert(!App_PanelTestSaveOpen() && !modal_visible() && submits==count);return 0;}
        ++count;assert(save_attempts==1U && save_logs==1U && submits==count && job.command=='o' && job.state==JOB_QUEUED && App_PanelTestSaveOpen());
        click(4U);click(4U);click(2U);App_PanelTestAction(42U);assert(save_attempts==1U && submits==count);
        if (!strcmp(mode,"save_back_queued")) {tap_object_raw(15U);assert(!App_PanelTestSaveOpen() && job.state==JOB_QUEUED);}
        assert(JobGuard_Start(&job,'o',1U,tick));JobGuard_Progress(&job,"REPORT_WRITE",128U,460U);step();
        if (App_PanelTestSaveOpen()) {image(argv[2],"save_busy");}
        if (!strcmp(mode,"save_back_running")) {tap_object_raw(15U);assert(!App_PanelTestSaveOpen() && job.state==JOB_RUNNING);}
        saved_ready("PASS");
        if (!strcmp(mode,"save_failure")) {saved_ready("TEST_FAIL");saved.path[0]=0;}
        if (!strcmp(mode,"save_log_result")) {saved_ready("LOG_FAIL");saved.published=saved.verified=1U;strcpy(saved.stage,"PRINT_BODY");}
        if (!strcmp(mode,"save_stale_report")) {++saved.job_id;}
        if (!strcmp(mode,"save_wrong_check")) {++saved.check_job_id;}
        JobGuard_Progress(&job,"REPORT_FINAL_READ",460U,460U);JobGuard_Finish(&job,saved.result,0U,tick);step();
        if (!strcmp(mode,"save_reinit")) {drain();App_PanelStart();step();assert(!App_PanelTestSaveOpen() && !App_PanelTestSaveConfirm() && submits==count);return 0;}
        if (!strcmp(mode,"save_external")) {assert(JobGuard_Start(&job,'v',0U,tick));step();assert(!App_PanelTestSaveOpen() && submits==count);return 0;}
        if (!strcmp(mode,"save_failure") || !strcmp(mode,"save_log_result"))
        {assert(strstr(lv_label_get_text(App_PanelTestObject(25U)),"Report save failed"));assert(!strstr(lv_label_get_text(App_PanelTestObject(24U)),"Read-back verified"));image(argv[2],"save_failure");tap_object_raw(15U);return 0;}
        if (!strcmp(mode,"save_stale_report") || !strcmp(mode,"save_wrong_check")) {assert(strstr(lv_label_get_text(App_PanelTestObject(25U)),"Save result not ready"));return 0;}
        if (!strcmp(mode,"save_back_queued") || !strcmp(mode,"save_back_running")) {assert(!App_PanelTestSaveOpen() && strstr(lv_label_get_text(App_PanelTestObject(13U)),"REPORT SAVED"));return 0;}
        assert(strstr(lv_label_get_text(App_PanelTestObject(25U)),"Report saved / verified"));
        assert(strstr(lv_label_get_text(App_PanelTestObject(24U)),"RPT00001.TXT") && strstr(lv_label_get_text(App_PanelTestObject(24U)),"12345678"));
        assert(strstr(lv_label_get_text(App_PanelTestObject(24U)),!strcmp(mode,"save_failed_checks") ? "Check result: TEST_FAIL" : "Check result: PASS"));
        image(argv[2],"save_summary");tap_object_raw(15U);assert(!App_PanelTestSaveOpen() && !App_PanelTestSaveConfirm() && submits==count);
        assert(selected.revision==1U && !selected.manual);
        if (!strcmp(mode,"save_cycles"))
        {
            /* Compare identical endpoints and digit widths, including the restored deploy prompt. */
            tap_object(2U);tap_object(5U);
            lv_mem_monitor(&before_mem);
            for (n=0U;n<40U;++n)
            {
                open_save_ui();tap_object(5U);assert(submits==count);
                open_save_ui();tap_object(4U);++count;assert(submits==count && JobGuard_Start(&job,'o',1U,tick));
                saved_ready("PASS");JobGuard_Progress(&job,"REPORT_FINAL_READ",460U,460U);JobGuard_Finish(&job,"PASS",0U,tick);step();tap_object_raw(15U);assert(lv_mem_test()==LV_RES_OK);
                tap_object(2U);assert(!strcmp(lv_label_get_text(lv_obj_get_child(App_PanelTestObject(4U),0U)),"START"));tap_object(5U);
            }
            lv_mem_monitor(&after_mem);printf("save cycle endpoints: %lu -> %lu\n",(unsigned long)before_mem.free_size,(unsigned long)after_mem.free_size);fflush(stdout);assert(after_mem.free_size==before_mem.free_size);
            printf("40 save Cancel/SAVE/result/Back/deploy-Cancel cycles heap %lu -> %lu PASS\n",(unsigned long)before_mem.free_size,(unsigned long)after_mem.free_size);
        }
        puts("Screen SAVE explicit confirmation, bound ids, duplicate guard, result and source preservation PASS");return 0;
    }
    if (!strncmp(mode,"tools_",6U))
    {
        lv_mem_monitor_t before_mem,after_mem;uint32_t count;
        tap_object_raw(7U);assert(App_PanelTestToolsOpen() && !job.id && !submits && !history_requests);
        lv_obj_get_coords(App_PanelTestObject(26U),&a);assert(a.x2-a.x1+1==200 && a.y2-a.y1+1==40);
        lv_obj_get_coords(App_PanelTestObject(27U),&a);assert(a.x2-a.x1+1==200 && a.y2-a.y1+1==40 && a.x1>=0 && a.x2<240 && a.y1>60 && a.y2<200);
        image(argv[2],"tools_menu");
        if (!strcmp(mode,"tools_back"))
        {click(1U);click(2U);click(4U);click(14U);assert(!submits);tap_object_raw(15U);assert(!App_PanelTestToolsOpen() && !job.id && !submits);puts("Tools open/Back zero job, unchanged large touch areas PASS");return 0;}
        if (!strcmp(mode,"tools_stale"))
        {assert(JobGuard_Start(&job,'v',0U,tick));click(27U);assert(!App_PanelTestToolsOpen() && !submits && !history_requests);return 0;}
        if (!strcmp(mode,"tools_pending"))
        {job.blocks=JOB_BLOCK_DEPLOY;click(27U);assert(!App_PanelTestToolsOpen() && !submits && !history_requests);return 0;}
        if (!strcmp(mode,"tools_hidden"))
        {
            tap_object_raw(15U);App_PanelTestAction(51U);assert(!submits && !history_requests);
            tap_object_raw(14U);App_PanelTestAction(51U);assert(!submits);tap_object_raw(15U);
            tap_object_raw(2U);App_PanelTestAction(51U);assert(!submits && modal_visible());tap_object_raw(5U);return 0;
        }
        if (!strcmp(mode,"tools_file_path"))
        {tap_object_raw(26U);assert(!App_PanelTestToolsOpen() && files_visible() && submits==1U && job.command=='n' && !history_requests);finish('n',"PASS",0U);return 0;}
        if (!strcmp(mode,"tools_hit_area"))
        {
            uint16_t x;for (n=0U;n<3U;++n)
            {
                lv_obj_get_coords(App_PanelTestObject(27U),&a);x=(uint16_t)(n==0U ? a.x1+5 : n==1U ? (a.x1+a.x2)/2 : a.x2-5);
                tap(x,(uint16_t)((a.y1+a.y2)/2));assert(submits==n+1U && job.command=='e' && App_PanelTestHistoryOpen());
                assert(JobGuard_Start(&job,'e',1U,tick));history_ready("PASS","HISTORY_DONE",1U);JobGuard_Finish(&job,"PASS",0U,tick);step();
                tap_object_raw(15U);if (n<2U) {tap_object_raw(7U);}
            }puts("200x40 read history left/center/right pointer hits PASS");return 0;
        }
        tap_object_raw(27U);
        if (!strcmp(mode,"tools_request_log_fail") || !strcmp(mode,"tools_submit_fail"))
        {assert(history_requests==1U && !submits && !job.id && !App_PanelTestHistoryOpen() && !App_PanelTestToolsOpen());return 0;}
        assert(submits==1U && history_requests==1U && job.command=='e' && job.state==JOB_QUEUED && App_PanelTestHistoryOpen());
        App_PanelTestAction(51U);click(4U);click(1U);assert(submits==1U && history_requests==1U);
        if (!strcmp(mode,"tools_back_queued"))
        {tap_object_raw(15U);assert(!App_PanelTestHistoryOpen() && job.state==JOB_QUEUED && submits==1U);}
        assert(JobGuard_Start(&job,'e',1U,tick));JobGuard_Progress(&job,"REPORT_READ",128U,457U);step();
        if (App_PanelTestHistoryOpen()) {assert(strstr(lv_label_get_text(App_PanelTestObject(25U)),"Reading saved report"));image(argv[2],"history_busy");}
        if (!strcmp(mode,"tools_back_running")) {tap_object_raw(15U);assert(!App_PanelTestHistoryOpen() && job.state==JOB_RUNNING);}
        history_ready("PASS","HISTORY_DONE",1U);
        if (!strcmp(mode,"tools_failure")) {history_ready("TEST_FAIL","CARD_INIT",0U);history.bytes=history.crc=0U;history.path[0]=0;}
        if (!strcmp(mode,"tools_log_result")) {history_ready("LOG_FAIL","PRINT_HISTORY",1U);}
        if (!strcmp(mode,"tools_saved_failure")) {strcpy(history.saved_result,"TEST_FAIL");}
        if (!strcmp(mode,"tools_stale_report")) {++history.job_id;}
        JobGuard_Progress(&job,"REPORT_READ",457U,457U);JobGuard_Finish(&job,history.result,0U,tick);step();
        if (!strcmp(mode,"tools_external"))
        {assert(JobGuard_Start(&job,'v',0U,tick));step();assert(!App_PanelTestHistoryOpen() && submits==1U);return 0;}
        if (!strcmp(mode,"tools_reinit"))
        {drain();App_PanelStart();step();assert(!App_PanelTestHistoryOpen() && !App_PanelTestToolsOpen() && submits==1U);return 0;}
        if (!strcmp(mode,"tools_failure") || !strcmp(mode,"tools_log_result"))
        {assert(strstr(lv_label_get_text(App_PanelTestObject(25U)),"Report read failed"));assert(!strstr(lv_label_get_text(App_PanelTestObject(24U)),"Saved result: PASS"));image(argv[2],"history_failure");tap_object_raw(15U);return 0;}
        if (!strcmp(mode,"tools_stale_report"))
        {assert(strstr(lv_label_get_text(App_PanelTestObject(25U)),"Report not ready"));tap_object_raw(15U);return 0;}
        if (!strcmp(mode,"tools_back_queued") || !strcmp(mode,"tools_back_running"))
        {assert(!App_PanelTestHistoryOpen() && strstr(lv_label_get_text(App_PanelTestObject(13U)),"REPORT READ OK"));return 0;}
        assert(strstr(lv_label_get_text(App_PanelTestObject(25U)),"Saved report / history"));
        assert(strstr(lv_label_get_text(App_PanelTestObject(24U)),"RPT00000.TXT") && strstr(lv_label_get_text(App_PanelTestObject(24U)),"0B73B034"));
        assert(strstr(lv_label_get_text(App_PanelTestObject(24U)),!strcmp(mode,"tools_saved_failure") ? "Saved result: TEST_FAIL" : "Saved result: PASS"));
        assert(strstr(lv_label_get_text(App_PanelTestObject(24U)),"Save ID: 2") && strstr(lv_label_get_text(App_PanelTestObject(24U)),"History only / no B test"));
        image(argv[2],"history_summary");before_id=job.id;tap_object_raw(15U);assert(!App_PanelTestHistoryOpen() && job.id==before_id && submits==1U);
        assert(selected.revision==1U && !selected.manual && !strcmp(selected.name,"TARGET.BIN"));
        if (!strcmp(mode,"tools_cycles"))
        {
            lv_mem_monitor(&before_mem);count=submits;
            for (n=0U;n<40U;++n)
            {
                tap_object_raw(7U);tap_object_raw(15U);assert(submits==count);
                tap_object_raw(7U);tap_object_raw(27U);++count;assert(submits==count && job.command=='e');
                assert(JobGuard_Start(&job,'e',1U,tick));history_ready("PASS","HISTORY_DONE",1U);JobGuard_Progress(&job,"REPORT_READ",457U,457U);JobGuard_Finish(&job,"PASS",0U,tick);step();
                tap_object_raw(15U);assert(lv_mem_test()==LV_RES_OK && selected.revision==1U && !selected.manual);
            }
            lv_mem_monitor(&after_mem);assert(after_mem.free_size==before_mem.free_size);
            printf("40 tool open/Back + history read/summary/Back cycles heap %lu -> %lu PASS\n",(unsigned long)before_mem.free_size,(unsigned long)after_mem.free_size);
        }
        puts("Screen history single queue, job-bound snapshot, summary, Back and source unchanged PASS");return 0;
    }
    if (!strcmp(mode,"history_help"))
    {
        assert(JobGuard_Start(&job,'e',0U,tick));hint_source='H';snprintf(hint_stage,sizeof(hint_stage),"HISTORY_DONE");
        JobGuard_Progress(&job,"REPORT_READ",457U,457U);JobGuard_Finish(&job,"PASS",0U,tick);step();
        assert(strstr(lv_label_get_text(App_PanelTestObject(13U)),"REPORT READ OK"));image(argv[2],"history_ok");
        before_id=job.id;tap_object(14U);assert(help_visible());
        assert(strstr(lv_label_get_text(App_PanelTestObject(18U)),"History read"));
        assert(strstr(lv_label_get_text(App_PanelTestObject(17U)),"This did not test B."));image(argv[2],"history_help");
        tap_object(15U);assert(!help_visible() && job.id==before_id && !submits && lv_mem_test()==LV_RES_OK);
        puts("History Help distinguishes saved results from a current B check; Back preserves job PASS");return 0;
    }
    if (!strcmp(mode,"results"))
    {
        struct Scenario {uint8_t command,source;const char *stage,*result,*title;uint32_t blocks;} cases[]={
            {'e','H',"HISTORY_DONE","PASS","REPORT READ OK",0U},
            {'e','H',"NO_REPORT_FILE","REFUSED","REPORT READ FAILED",0U},
            {'e','H',"PRINT_HISTORY","LOG_FAIL","LOG ERROR",0U},
            {'e','H',"REPORT_READ","TEST_FAIL","BLOCKED",JOB_BLOCK_FILE},
            {'o','R',"REPORT_DONE","PASS","REPORT SAVED",0U},
            {'o','R',"CARD_INIT","TEST_FAIL","REPORT SAVE FAILED",0U},
            {'o','R',"PRINT_BODY","LOG_FAIL","LOG ERROR",0U},
            {'o','R',"WRITE","TEST_FAIL","BLOCKED",JOB_BLOCK_FILE},
            {'t','T',"CARD_INIT","TEST_FAIL","TF INIT FAILED",0U},
            {'f','T',"CARD_INIT","TEST_FAIL","TF INIT FAILED",0U},
            {'f','T',"OPEN","TEST_FAIL","TF FILE ERROR",0U},
            {'f','T',"LENGTH","TEST_FAIL","TF IMAGE INVALID",0U},
            {'f','T',"CHECK_IMAGE","TEST_FAIL","TF IMAGE INVALID",0U},
            {'t','T',"MOUNT","TEST_FAIL","TF READ FAILED",0U},
            {'t','T',"FS_TYPE","TEST_FAIL","TF READ FAILED",0U},
            {'t','T',"READ","TEST_FAIL","TF READ FAILED",0U},
            {'t','T',"CLOSE","TEST_FAIL","TF READ FAILED",0U},
            {'f','D',"PROFILE","TEST_FAIL","B DEPLOY FAILED",0U},
            {'v','V',"CONNECT_PROFILE","TEST_FAIL","B VERIFY FAILED",0U},
            {'f','T',"COMPLETE","LOG_FAIL","LOG ERROR",0U},
            {'f','D',"COMPLETE","LOG_FAIL","LOG ERROR",0U},
            {'f','D',"PROGRAM","RECOVERY_REQUIRED","KEEP POWER",JOB_BLOCK_DEPLOY},
            {'f','D',"PROGRAM","PASS","BLOCKED",JOB_BLOCK_DEPLOY|JOB_BLOCK_FILE},
            {'q','D',"RESTORED","RECOVERED","STATE RESTORED",0U},
            {'q','D',"COMPLETE","PASS","B RECOVERY OK",0U},
            {'f','D',"COMPLETE","PASS","B DEPLOY OK",0U},
            {'t','T',"COMPLETE","PASS","TF FILE OK",0U},
            {'v','V',"COMPLETE","PASS","B IMAGE OK",0U},
            {'f',0U,"","NOT_STARTED","NOT STARTED",0U},
            {'f','D',"NEIGHBOUR_BACKUP_TOO_LONG","TEST_FAIL","B DEPLOY FAILED",0U}};
        char name[32];
        for (n=0U;n<sizeof(cases)/sizeof(cases[0]);++n)
        {
            struct Scenario *c=&cases[n];JobGuard_Init(&job);if (c->command=='q') {job.blocks=JOB_BLOCK_DEPLOY;}
            assert(JobGuard_Start(&job,c->command,0U,tick));
            JobGuard_Progress(&job,c->stage,!strcmp(c->result,"PASS") ? (c->command=='e' ? 457U : c->command=='o' ? 449U : 21692U) : 0U,c->command=='e' ? 457U : c->command=='o' ? 449U : 21692U);hint_source=c->source;snprintf(hint_stage,sizeof(hint_stage),"%s",c->stage);
            JobGuard_Finish(&job,c->result,c->blocks,tick);step();
            assert(strstr(lv_label_get_text(App_PanelTestObject(13U)),c->title));
            lv_obj_get_coords(App_PanelTestObject(13U),&a);assert(a.y2<104);
            lv_obj_get_coords(App_PanelTestObject(12U),&a);assert(a.y2<132);
            assert(lv_mem_test()==LV_RES_OK && !submits);
            snprintf(name,sizeof(name),"result_%02lu",(unsigned long)n);image(argv[2],name);
        }
        puts("30 real LVGL result layouts, source separation, pending precedence, recovered-not-deployed and long-stage bounds PASS");return 0;
    }
    image(argv[2],"ready");tap_object(2U);assert(modal_visible() && !submits && !job.id);image(argv[2],"confirm");
    tap_object(5U);assert(!modal_visible() && !submits && !job.id && cancel_logs==1U);image(argv[2],"cancelled");
    tap_object(1U);assert(submits==1U && job.command=='z');finish('z',"PASS",0U);
    tap_object(7U);assert(submits==2U && job.command=='n');finish('n',"PASS",0U);assert(files_visible());tap_object(21U);assert(!files_visible());
    tap_object(2U);tap_object(4U);assert(submits==3U && job.command=='f' && !modal_visible());click(4U);click(4U);click(2U);click(1U);click(7U);assert(submits==3U);
    assert(JobGuard_Start(&job,'f',1U,tick));JobGuard_Progress(&job,"PROGRAM",4096U,21692U);step();image(argv[2],"program");
    tap_object(1U);tap_object(7U);tap_object(2U);assert(submits==3U);
    JobGuard_Progress(&job,"BOOT_OK",1U,1U);JobGuard_Finish(&job,"PASS",0U,tick);step();image(argv[2],"result");
    tap_object(1U);assert(submits==4U && job.command=='z');finish('z',"PASS",0U);assert(job.id==4U && !job.blocks && !strcmp(job.result,"PASS"));
    puts("Actual LVGL UI deploy: 3x216x40 pointer buttons, cancel unchanged id, confirm single f, duplicate/busy exclusion, progress/PASS and post-read PASS; model only.");return 0;
}
