#include "app_panel.h"
#include "app_host_runtime.h"
#include "bsp_panel.h"
#include "bsp_touch.h"
#include "lvgl.h"
#include "ate_config.h"
#include <assert.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
static JobGuard job;
static uint32_t tick,submits,flushes,waiting,started;
static uint32_t failure_logs;
static uint32_t touch_inits,pattern_calls;
static BspTouchPoint input_point;
static uint16_t framebuffer[240*280];
static const char *mode;
uint32_t HAL_GetTick(void) {return tick;}
void HAL_Delay(uint32_t ms) {tick+=ms;}
void App_RuntimeUiYield(uint32_t ms) {tick+=ms;assert(tick<250000U);}
void App_RuntimeSnapshot(JobGuard *out) {*out=job;}
uint8_t App_RuntimeSubmit(uint8_t c) {assert(c=='v' || c=='t');if (!JobGuard_Request(&job,c,tick)) {return 0U;}++submits;return 1U;}
HAL_StatusTypeDef BSP_UartPrintf(const char *format,...) {if (strstr(format,"PANEL FLUSH_")) {++failure_logs;}return HAL_OK;}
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
static void assert_no_other_actions(void)
{
    uint32_t n;
    for (n=2U;n<=10U;++n) {if (n!=7U) {assert(App_PanelTestObject(n)==NULL);}}
}
int main(int argc,char **argv)
{
    lv_area_t area;uint32_t first,n;
    assert(argc==3);mode=argv[1];JobGuard_Init(&job);
    App_PanelStart();assert(!submits);
    if (!strcmp(mode,"init_fail")) {assert(!App_PanelReady());puts("DEPLOY CONST64 init failure fallback PASS (model)");return 0;}
    step();
    if (!strcmp(mode,"dma_timeout") || !strcmp(mode,"dma_error") || !strcmp(mode,"flush_fail"))
    {assert(!App_PanelReady() && !waiting && !submits && failure_logs==1U);puts("DEPLOY CONST64 flush failure releases wait and disables touch PASS (model)");return 0;}
    assert(App_PanelReady() && flushes>=28U);assert_no_other_actions();
    lv_obj_get_coords(App_PanelTestObject(1U),&area);assert(area.x1==12 && area.y1==176 && area.x2==227 && area.y2==215);
    lv_obj_get_coords(App_PanelTestObject(7U),&area);assert(area.x1==12 && area.y1==220 && area.x2==227 && area.y2==259);
    if (!strcmp(mode,"touch_missing"))
    {assert(!App_PanelTouchReady());tap(120U,196U);tap(120U,240U);click(1U);click(7U);assert(!submits);puts("DEPLOY CONST64 missing touch blocks both actions PASS (model)");return 0;}
    assert(App_PanelTouchReady());
    if (!strcmp(mode,"deploy_progress"))
    {
        assert(JobGuard_Start(&job,'f',0U,tick));JobGuard_Progress(&job,"PROGRAM",4096U,21692U);step();image(argv[2],"deploy_program");
        assert(strstr(lv_label_get_text(App_PanelTestObject(12U)),"TF->B"));
        tap(120U,196U);tap(120U,240U);click(1U);click(7U);assert(!submits);
        JobGuard_Finish(&job,"RECOVERY_REQUIRED",JOB_BLOCK_DEPLOY,tick);step();image(argv[2],"recovery_pending");
        assert(!strcmp(lv_label_get_text(App_PanelTestObject(11U)),"Recovery pending: UART q"));
        click(1U);click(7U);assert(!submits);
        assert(JobGuard_Start(&job,'q',0U,tick));JobGuard_Progress(&job,"RECOVER_VERIFY",32768U,32768U);step();image(argv[2],"recover_progress");
        assert(strstr(lv_label_get_text(App_PanelTestObject(12U)),"RECOVER"));
        JobGuard_Finish(&job,"PASS",0U,tick);step();image(argv[2],"deploy_result");
        tap(120U,240U);assert(submits==1U && job.command=='t');
        puts("DEPLOY CONST64 actual LVGL: UART deployment progress/pending/recovery labels, no automatic f/q, read buttons blocked then reusable PASS (software only)");return 0;
    }
    if (!strcmp(mode,"pending_notice"))
    {
        uint32_t flags[]={JOB_BLOCK_DEPLOY,JOB_BLOCK_DEPLOY|JOB_BLOCK_FILE,JOB_BLOCK_DEPLOY|JOB_BLOCK_LEGACY,JOB_BLOCK_FILE,JOB_BLOCK_LEGACY};
        for (n=0U;n<5U;++n)
        {
            job.blocks=flags[n];step();
            assert(!strcmp(lv_label_get_text(App_PanelTestObject(11U)),n==0U ? "Recovery pending: UART q" : "Blocked / check UART"));
            tap(120U,196U);tap(120U,240U);click(1U);click(7U);assert(!submits);assert_no_other_actions();
        }
        puts("DEPLOY CONST64 mixed pending gives UART-check notice and blocks reads PASS (software only)");return 0;
    }
    if (!strcmp(mode,"repeat_cycles"))
    {
        lv_mem_monitor_t before,after;lv_mem_monitor(&before);
        for (n=0U;n<40U;++n)
        {
            uint8_t command=(n&1U) ? 't' : 'v';tap(120U,(n&1U) ? 240U : 196U);
            assert(submits==n+1U && job.command==command && JobGuard_Start(&job,command,1U,tick));
            JobGuard_Progress(&job,command=='t' ? "TF_READ" : "FLASH_READ",4096U,21692U);step();
            JobGuard_Progress(&job,"COMPLETE",21692U,21692U);JobGuard_Finish(&job,"PASS",0U,tick);step();
            assert(lv_mem_test()==LV_RES_OK);assert_no_other_actions();
        }
        lv_mem_monitor(&after);assert(after.free_size+256U>=before.free_size);
        printf("DEPLOY CONST64 40 alternating UI cycles: heap free %lu -> %lu, integrity/controls PASS (model).\n",(unsigned long)before.free_size,(unsigned long)after.free_size);return 0;
    }
    if (!strcmp(mode,"hidden_actions"))
    {
        for (n=2U;n<=10U;++n) {if (n!=7U) {click(n);step();assert_no_other_actions();}}
        tap(120U,64U);tap(120U,217U);tap(120U,274U);assert(!submits);
        tap(120U,240U);assert(submits==1U && job.command=='t');
        puts("DEPLOY CONST64 absent write/navigation controls and forced action codes refused PASS (actual LVGL)");return 0;
    }
    if (!strcmp(mode,"pending"))
    {
        uint32_t blocks[]={JOB_BLOCK_FILE,JOB_BLOCK_DEPLOY,JOB_BLOCK_LEGACY};
        for (n=0U;n<3U;++n)
        {job.blocks=blocks[n];step();tap(120U,196U);tap(120U,240U);click(1U);click(7U);assert(!submits && lv_obj_has_state(App_PanelTestObject(1U),LV_STATE_DISABLED) && lv_obj_has_state(App_PanelTestObject(7U),LV_STATE_DISABLED));assert_no_other_actions();}
        job.blocks=0U;step();tap(120U,240U);assert(submits==1U && job.command=='t');
        puts("DEPLOY CONST64 file/recovery pending blocks both actions and clears safely PASS (actual LVGL)");return 0;
    }
    image(argv[2],"ready");tap(120U,196U);assert(submits==1U && job.command=='v');
    click(7U);tap(120U,240U);assert(submits==1U);
    assert(JobGuard_Start(&job,'v',1U,tick));JobGuard_Progress(&job,"FLASH_READ",8192U,21692U);step();image(argv[2],"b_progress");
    click(1U);click(7U);assert(submits==1U);
    JobGuard_Progress(&job,"COMPLETE",21692U,21692U);JobGuard_Finish(&job,"PASS",0U,tick);step();image(argv[2],"b_result");
    tap(120U,240U);assert(submits==2U && job.command=='t');click(1U);click(7U);assert(submits==2U);
    assert(JobGuard_Start(&job,'t',1U,tick));JobGuard_Progress(&job,"TF_READ",4096U,21692U);step();image(argv[2],"tf_progress");
    JobGuard_Progress(&job,"COMPLETE",21692U,21692U);JobGuard_Finish(&job,"PASS",0U,tick);step();image(argv[2],"tf_result");
    assert(!lv_obj_has_state(App_PanelTestObject(1U),LV_STATE_DISABLED) && !lv_obj_has_state(App_PanelTestObject(7U),LV_STATE_DISABLED));
    tap(24U,196U);assert(submits==3U && job.command=='v');assert(JobGuard_Start(&job,'v',1U,tick));JobGuard_Finish(&job,"PASS",0U,tick);step();
    tap(215U,240U);assert(submits==4U && job.command=='t');assert(JobGuard_Start(&job,'t',1U,tick));JobGuard_Finish(&job,"TEST_FAIL",0U,tick);step();image(argv[2],"tf_failure");
    tap(24U,240U);assert(submits==5U && job.command=='t');assert(JobGuard_Start(&job,'t',1U,tick));JobGuard_Finish(&job,"PASS",0U,tick);step();
    tap(215U,196U);assert(submits==6U && job.command=='v');assert(JobGuard_Start(&job,'v',1U,tick));JobGuard_Finish(&job,"PASS",0U,tick);step();
    first=flushes;App_PanelStart();step();assert(flushes>first && submits==6U);assert_no_other_actions();assert(!pattern_calls);
    puts("DEPLOY CONST64 actual LVGL: two 216x40 buttons, center/left/right pointers, v/t/v, busy exclusion, source labels, PASS/failure reuse and restart PASS; software only.");return 0;
}
