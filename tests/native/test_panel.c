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
void App_RuntimeUiYield(uint32_t ms) {tick+=ms;assert(tick<100000U);}
void App_RuntimeSnapshot(JobGuard *out) {*out=job;}
uint8_t App_RuntimeSubmit(uint8_t c) {if (!JobGuard_Request(&job,c,tick)) {return 0U;}++submits;return 1U;}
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
static void click(uint32_t index) {lv_event_send((lv_obj_t *)App_PanelTestObject(index),LV_EVENT_CLICKED,NULL);}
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
int main(int argc,char **argv)
{
    uint32_t first;
    assert(argc==3);mode=argv[1];JobGuard_Init(&job);
    if (!strncmp(mode,"static",6U))
    {
        uint32_t old_touch,old_flushes;
        if (!strcmp(mode,"static_after_dma")) {App_PanelStart();tick+=40U;App_PanelPoll();assert(waiting);}
        old_touch=touch_inits;old_flushes=flushes;App_PanelColorTest();
        assert(!waiting && !submits && touch_inits==old_touch && !App_PanelTouchReady());step();assert(flushes==old_flushes);
        if (!strcmp(mode,"static_init_fail")) {assert(!App_PanelReady() && !pattern_calls);}
        else if (!strcmp(mode,"static_fail")) {assert(!App_PanelReady() && pattern_calls==1U);}
        else
        {
            assert(App_PanelReady() && pattern_calls==1U);image(argv[2],"static_rgb");
            App_PanelStart();step();assert(App_PanelReady() && touch_inits==old_touch+1U && flushes>old_flushes);
        }
        puts("Actual panel static: drain old DMA, skip touch/LVGL, retain image, error and h resume scenario PASS; model only.");return 0;
    }
    App_PanelStart();assert(!submits);
    if (!strcmp(mode,"init_fail")) {assert(!App_PanelReady());puts("panel init-fail serial fallback PASS");return 0;}
    step();
    if (!strcmp(mode,"dma_timeout") || !strcmp(mode,"dma_error") || !strcmp(mode,"flush_fail"))
    {assert(!App_PanelReady() && !waiting && !submits && failure_logs==1U);puts("panel modeled flush failure releases LVGL, disables touch jobs and logs once PASS");return 0;}
    assert(App_PanelReady() && flushes>=28U);image(argv[2],"ready");
    if (!strcmp(mode,"touch_missing")) {assert(!App_PanelTouchReady());click(2U);click(4U);assert(!submits);puts("panel missing-touch prevents job submission PASS");return 0;}
    assert(App_PanelTouchReady());
#if ATE_HOST_SWD_DIAGNOSTIC_ONLY
    {
        assert(lv_obj_has_state(App_PanelTestObject(2U),LV_STATE_DISABLED));
        click(2U);click(3U);click(4U);assert(!submits && lv_obj_has_flag(App_PanelTestObject(6U),LV_OBJ_FLAG_HIDDEN));
        click(1U);assert(submits==1U && job.command=='v');assert(JobGuard_Start(&job,'v',1U,tick));JobGuard_Finish(&job,"PASS",0U,tick);step();
        click(9U);step();assert(lv_obj_has_state(App_PanelTestObject(8U),LV_STATE_DISABLED) && lv_obj_has_state(App_PanelTestObject(10U),LV_STATE_DISABLED));
        tap(64U,243U);tap(176U,243U);click(8U);click(10U);click(4U);assert(submits==1U && lv_obj_has_flag(App_PanelTestObject(6U),LV_OBJ_FLAG_HIDDEN));
        click(7U);assert(submits==2U && job.command=='t');assert(JobGuard_Start(&job,'t',1U,tick));JobGuard_Finish(&job,"PASS",0U,tick);step();image(argv[2],"diag_tf");
        job.blocks=JOB_BLOCK_DEPLOY;step();click(3U);assert(submits==2U && lv_obj_has_state(App_PanelTestObject(3U),LV_STATE_DISABLED));
        puts("Actual LVGL diagnostic UI: target/card write controls disabled and direct/pointer events refused, read verify remains usable PASS; no board.");return 0;
    }
#endif
    {
        lv_area_t area;lv_obj_get_coords(App_PanelTestObject(9U),&area);
        assert(area.x1==16 && area.y1==44 && area.x2==223 && area.y2==83);
        /* Exercise the registered LVGL pointer driver, not direct event dispatch. */
        tap(120U,64U);assert(!submits && !lv_obj_has_flag(App_PanelTestObject(7U),LV_OBJ_FLAG_HIDDEN));
        tap(30U,64U);assert(!submits && lv_obj_has_flag(App_PanelTestObject(7U),LV_OBJ_FLAG_HIDDEN));
        tap(210U,64U);assert(!submits && !lv_obj_has_flag(App_PanelTestObject(7U),LV_OBJ_FLAG_HIDDEN));
        tap(120U,64U);tap(207U,18U);assert(!submits && lv_obj_has_flag(App_PanelTestObject(7U),LV_OBJ_FLAG_HIDDEN));
    }
    click(2U);assert(!submits && !lv_obj_has_flag(App_PanelTestObject(6U),LV_OBJ_FLAG_HIDDEN));step();image(argv[2],"confirm");
    click(5U);assert(!submits && lv_obj_has_flag(App_PanelTestObject(6U),LV_OBJ_FLAG_HIDDEN));
    click(2U);click(4U);assert(submits==1U && job.command=='b' && job.state==JOB_QUEUED);
    click(4U);click(1U);assert(submits==1U);
    assert(JobGuard_Start(&job,'b',1U,tick));JobGuard_Progress(&job,"PROGRAM",4096U,21692U);step();image(argv[2],"progress");
    JobGuard_Progress(&job,"BOOT_OK",1U,1U);JobGuard_Finish(&job,"PASS",0U,tick);step();image(argv[2],"result");
    click(2U);assert(JobGuard_Start(&job,'v',0U,tick));JobGuard_Finish(&job,"PASS",0U,tick);click(4U);assert(submits==1U);
    job.blocks=JOB_BLOCK_DEPLOY;step();click(3U);assert(submits==2U && job.command=='q');
    assert(JobGuard_Start(&job,'q',1U,tick));JobGuard_Finish(&job,"PASS",0U,tick);step();
    click(1U);assert(submits==3U && job.command=='v');assert(JobGuard_Start(&job,'v',1U,tick));JobGuard_Finish(&job,"PASS",0U,tick);
    first=flushes;App_PanelStart();step();assert(flushes>first && submits==3U);
    click(9U);step();assert(!lv_obj_has_flag(App_PanelTestObject(7U),LV_OBJ_FLAG_HIDDEN));image(argv[2],"tf_page");
    click(8U);step();image(argv[2],"tf_confirm");click(5U);assert(submits==3U);
    click(4U);assert(submits==3U);click(7U);assert(submits==4U && job.command=='t');
    assert(JobGuard_Start(&job,'t',1U,tick));JobGuard_Finish(&job,"PASS",0U,tick);step();
    click(8U);click(4U);assert(submits==5U && job.command=='g');click(4U);click(7U);click(9U);assert(submits==5U);
    step();tap(120U,64U);assert(submits==5U && !lv_obj_has_flag(App_PanelTestObject(7U),LV_OBJ_FLAG_HIDDEN));
    assert(JobGuard_Start(&job,'g',1U,tick));JobGuard_Progress(&job,"TF_WRITE",4096U,65076U);step();image(argv[2],"tf_progress");
    JobGuard_Progress(&job,"TF_FINAL_READ",65076U,65076U);JobGuard_Finish(&job,"PASS",0U,tick);step();image(argv[2],"tf_result");
    click(8U);assert(JobGuard_Start(&job,'t',0U,tick));JobGuard_Finish(&job,"PASS",0U,tick);click(4U);assert(submits==5U);
    click(9U);step();assert(lv_obj_has_flag(App_PanelTestObject(7U),LV_OBJ_FLAG_HIDDEN));
    click(9U);step();job.blocks=JOB_BLOCK_DEPLOY;step();assert(lv_obj_has_flag(App_PanelTestObject(7U),LV_OBJ_FLAG_HIDDEN));
    click(3U);assert(submits==6U && job.command=='q');assert(JobGuard_Start(&job,'q',1U,tick));JobGuard_Finish(&job,"PASS",0U,tick);
    click(9U);step();tap(176U,243U);assert(submits==6U && !lv_obj_has_flag(App_PanelTestObject(6U),LV_OBJ_FLAG_HIDDEN));
    image(argv[2],"tf_deploy_confirm");click(5U);click(4U);assert(submits==6U);
    click(10U);click(4U);assert(submits==7U && job.command=='f');click(4U);click(10U);assert(submits==7U);
    assert(JobGuard_Start(&job,'f',1U,tick));JobGuard_Progress(&job,"TF_READ",4096U,21692U);step();image(argv[2],"tf_deploy_load");
    JobGuard_Finish(&job,"PASS",0U,tick);step();
    click(10U);assert(JobGuard_Start(&job,'t',0U,tick));JobGuard_Finish(&job,"PASS",0U,tick);click(4U);assert(submits==7U);
    click(10U);job.blocks=JOB_BLOCK_DEPLOY;step();click(4U);assert(submits==7U && lv_obj_has_flag(App_PanelTestObject(10U),LV_OBJ_FLAG_HIDDEN));
    puts("Actual LVGL panel: single-buffer full refresh, no auto deploy, confirm/cancel, double-click, stale confirmation, recovery, verify and restart PASS; software-rendered only.");
    puts("TF page: verify/make dispatch, cancel, repeat click, busy and stale confirmation PASS; software-rendered only.");
    puts("TF entry: 208x40 inset geometry, actual LVGL pointer taps at center/left/right, old corner exclusion and busy rejection PASS; no physical touch hardware.");
    puts("TF -> B: actual pointer hit, confirmation/cancel, f dispatch, repeated/stale START and pending exclusion PASS; no board programming.");
    return 0;
}
