#include "app_panel.h"
#include "app_host_runtime.h"
#include "bsp_panel.h"
#include "bsp_touch.h"
#include "bsp_uart.h"
#include "lvgl.h"
#include "ate_config.h"
#include "app_guide_const64_profile.h"
#include <string.h>
static lv_color_t s_pixels[BSP_PANEL_WIDTH*BSP_PANEL_LINES];
static lv_disp_draw_buf_t s_draw;
static lv_disp_drv_t s_driver;
static lv_indev_drv_t s_input;
static lv_obj_t *s_status,*s_details,*s_bar,*s_verify,*s_tf_verify,*s_notice;
static lv_obj_t *s_deploy,*s_modal,*s_confirm,*s_cancel;
static lv_obj_t *s_help,*s_help_modal,*s_help_title,*s_help_body,*s_help_back;
static uint8_t s_confirm_open;
static uint8_t s_help_open;
static uint32_t s_confirm_id;
static volatile uint8_t s_active,s_touch_ready;
static uint8_t s_created,s_flushing,s_fault;
static uint8_t s_static_test;
static uint32_t s_last_render;
static BspTouchPoint s_point;
static void complete_flush(lv_disp_drv_t *driver)
{
    int result;
    if (!s_flushing) {return;}
    result=BSP_PanelPoll();
    if (result==0) {return;}
    if (result<0)
    {
        s_fault=1U;s_active=0U;s_touch_ready=0U;
        (void)BSP_UartPrintf("[HOST_A] PANEL FLUSH_POLL_FAIL fault=%lu; serial remains available\r\n",(unsigned long)BSP_PanelFaultCode());
    }
    s_flushing=0U;lv_disp_flush_ready(driver);
}
static void flush(lv_disp_drv_t *driver,const lv_area_t *area,lv_color_t *color)
{
    if (s_fault || !s_active) {lv_disp_flush_ready(driver);return;}
    if (BSP_PanelFlush((uint16_t)area->x1,(uint16_t)area->y1,(uint16_t)area->x2,(uint16_t)area->y2,(const uint16_t *)color)!=HAL_OK)
    {
        s_fault=1U;s_active=0U;s_touch_ready=0U;
        (void)BSP_UartPrintf("[HOST_A] PANEL FLUSH_START_FAIL fault=%lu; serial remains available\r\n",(unsigned long)BSP_PanelFaultCode());
        lv_disp_flush_ready(driver);return;
    }
    s_flushing=1U;
}
static void wait_flush(lv_disp_drv_t *driver)
{
    complete_flush(driver);
    if (s_flushing) {App_RuntimeUiYield(1U);}
}
static void touch(lv_indev_drv_t *driver,lv_indev_data_t *data)
{
    BspTouchPoint point;uint8_t result;(void)driver;
    if (!s_active || !s_touch_ready) {data->state=LV_INDEV_STATE_REL;return;}
    result=BSP_TouchRead(&point);
    if (result==1U) {s_point=point;}
    else if (result==0U) {s_point.pressed=0U;}
    data->point.x=(lv_coord_t)s_point.x;data->point.y=(lv_coord_t)s_point.y;
    data->state=s_point.pressed ? LV_INDEV_STATE_PR : LV_INDEV_STATE_REL;
}
static lv_obj_t *label(lv_obj_t *parent,const char *text,int x,int y,int width)
{
    lv_obj_t *object=lv_label_create(parent);lv_label_set_text(object,text);lv_obj_set_pos(object,(lv_coord_t)x,(lv_coord_t)y);
    lv_obj_set_width(object,(lv_coord_t)width);lv_obj_set_style_text_align(object,LV_TEXT_ALIGN_CENTER,0U);return object;
}
static void event(lv_event_t *event);
static lv_obj_t *button(lv_obj_t *parent,const char *text,int x,int y,int width,int height,uint32_t code)
{
    lv_obj_t *object=lv_btn_create(parent),*caption;
    lv_obj_set_pos(object,(lv_coord_t)x,(lv_coord_t)y);lv_obj_set_size(object,(lv_coord_t)width,(lv_coord_t)height);
    lv_obj_add_event_cb(object,event,LV_EVENT_CLICKED,(void *)(uintptr_t)code);
    caption=lv_label_create(object);lv_label_set_text(caption,text);lv_obj_center(caption);return object;
}
static void set_enabled(lv_obj_t *object,uint8_t enabled)
{if (enabled) {lv_obj_clear_state(object,LV_STATE_DISABLED);}else {lv_obj_add_state(object,LV_STATE_DISABLED);}}
static void close_confirm(void)
{
    s_confirm_open=0U;lv_obj_add_flag(s_modal,LV_OBJ_FLAG_HIDDEN);
    set_enabled(s_confirm,0U);set_enabled(s_cancel,0U);
    s_last_render=HAL_GetTick()-200U;
}
static void close_help(void)
{
    s_help_open=0U;lv_obj_add_flag(s_help_modal,LV_OBJ_FLAG_HIDDEN);
    lv_obj_clear_flag(s_help,LV_OBJ_FLAG_HIDDEN);
    set_enabled(s_help_back,0U);s_last_render=HAL_GetTick()-200U;
}
static void event(lv_event_t *event_data)
{
    uint32_t code=(uint32_t)(uintptr_t)lv_event_get_user_data(event_data);JobGuard job;
    if (!s_active || !s_touch_ready) {return;}
    App_RuntimeSnapshot(&job);
    if (code==15U)
    {
        if (s_help_open)
        {
            close_help();
            (void)BSP_UartPrintf("[HOST_A] PANEL HELP BACK; no job submitted\r\n");
        }
        return;
    }
    if (code==14U)
    {
        if (s_help_open) {return;}
        close_confirm();s_help_open=1U;lv_obj_clear_flag(s_help_modal,LV_OBJ_FLAG_HIDDEN);
        set_enabled(s_help,0U);lv_obj_add_flag(s_help,LV_OBJ_FLAG_HIDDEN);set_enabled(s_help_back,1U);
        set_enabled(s_verify,0U);set_enabled(s_tf_verify,0U);set_enabled(s_deploy,0U);
        (void)BSP_UartPrintf("[HOST_A] PANEL HELP OPEN; read-only, no job submitted\r\n");
        return;
    }
    if (s_help_open) {return;}
    if (code==5U)
    {
        if (s_confirm_open) {(void)BSP_UartPrintf("[HOST_A] PANEL TF CANCEL; no deployment submitted\r\n");}
        close_confirm();return;
    }
    if (code==4U)
    {
        uint8_t valid=s_confirm_open && !JobGuard_Busy(&job) && job.blocks==0U && job.id==s_confirm_id;
        close_confirm();if (!valid) {return;}
        if (BSP_UartPrintf("[HOST_A] PANEL TF START confirmed; request=TF_DEPLOY\r\n")!=HAL_OK)
        {lv_label_set_text(s_notice,"UART ERROR / NOT STARTED");return;}
        if (!App_RuntimeSubmit('f'))
        {(void)BSP_UartPrintf("[HOST_A] PANEL TF SUBMIT_REFUSED; no new deployment\r\n");lv_label_set_text(s_notice,"BUSY / CHECK UART");}
        return;
    }
    if (JobGuard_Busy(&job) || job.blocks!=0U || s_confirm_open) {return;}
    if (code==2U)
    {
        s_confirm_id=job.id;s_confirm_open=1U;lv_obj_clear_flag(s_modal,LV_OBJ_FLAG_HIDDEN);
        set_enabled(s_confirm,1U);set_enabled(s_cancel,1U);s_last_render=HAL_GetTick()-200U;
        (void)BSP_UartPrintf("[HOST_A] PANEL TF CONFIRM_OPEN; source=TARGET.BIN, no deployment yet\r\n");return;
    }
    if (code!=1U && code!=7U) {return;}
    if (!App_RuntimeSubmit(code==1U ? 'v' : 't')) {lv_label_set_text(s_notice,"BUSY / CHECK UART");}
}
static void create(void)
{
    lv_obj_t *screen=lv_scr_act();
    lv_obj_clear_flag(screen,LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_bg_color(screen,lv_color_hex(0x101820U),0U);
    lv_obj_set_style_text_color(screen,lv_color_hex(0xF0F3F5U),0U);
    (void)label(screen,"STM32 ATE",8,4,132);
    (void)label(screen,APP_GUIDE_CONST64_LABEL,8,22,132);
    s_help=button(screen,"Help",148,0,80,36,14U);
    s_status=label(screen,"READY\nTARGET_B 0.6.0",8,44,224);
    lv_obj_set_height(s_status,32);lv_label_set_long_mode(s_status,LV_LABEL_LONG_DOT);
    s_bar=lv_bar_create(screen);lv_obj_set_pos(s_bar,16,82);lv_obj_set_size(s_bar,208,8);lv_bar_set_range(s_bar,0,100);
    s_details=label(screen,"0 / 0",8,96,224);
    lv_obj_set_height(s_details,32);lv_label_set_long_mode(s_details,LV_LABEL_LONG_DOT);
    s_verify=button(screen,"Verify image",12,132,216,40,1U);
    s_tf_verify=button(screen,"TF verify",12,176,216,40,7U);
    s_deploy=button(screen,"Deploy TF -> B",12,220,216,40,2U);
    s_notice=label(screen,"Touch ready",0,264,240);
    s_modal=lv_obj_create(screen);lv_obj_set_size(s_modal,224,178);lv_obj_center(s_modal);
    lv_obj_clear_flag(s_modal,LV_OBJ_FLAG_SCROLLABLE);lv_obj_set_style_pad_all(s_modal,4,0);
    lv_obj_set_style_bg_color(s_modal,lv_color_hex(0x203447U),0);
    lv_obj_set_style_text_color(s_modal,lv_color_hex(0xF0F3F5U),0);
    (void)label(s_modal,"Program B from TF?",0,8,212);
    (void)label(s_modal,"TARGET.BIN 21692B\nReplace B application\nSectors 0 / 1",0,43,212);
    s_cancel=button(s_modal,"Cancel",4,112,94,34,5U);
    s_confirm=button(s_modal,"START",110,112,94,34,4U);
    close_confirm();
    s_help_modal=lv_obj_create(screen);lv_obj_set_size(s_help_modal,224,244);lv_obj_center(s_help_modal);
    lv_obj_clear_flag(s_help_modal,LV_OBJ_FLAG_SCROLLABLE);lv_obj_set_style_pad_all(s_help_modal,4,0);
    lv_obj_set_style_bg_color(s_help_modal,lv_color_hex(0x203447U),0);
    lv_obj_set_style_text_color(s_help_modal,lv_color_hex(0xF0F3F5U),0);
    s_help_title=label(s_help_modal,"Quick guide",0,4,208);
    lv_obj_set_height(s_help_title,28);lv_label_set_long_mode(s_help_title,LV_LABEL_LONG_DOT);
    s_help_body=label(s_help_modal,"Read-only help",0,36,208);
    lv_obj_set_height(s_help_body,154);lv_label_set_long_mode(s_help_body,LV_LABEL_LONG_DOT);
    lv_obj_set_style_text_align(s_help_body,LV_TEXT_ALIGN_LEFT,0U);
    s_help_back=button(s_help_modal,"Back",4,194,200,36,15U);close_help();
}
void App_PanelStart(void)
{
    uint8_t id=0U;
    if (s_flushing) {return;}
    s_static_test=0U;
    if (s_created) {close_confirm();close_help();}
    s_active=s_touch_ready=0U;s_fault=0U;s_point.pressed=0U;
    if (BSP_PanelInit()!=HAL_OK) {(void)BSP_UartPrintf("[HOST_A] PANEL LCD_INIT_FAILED fault=%lu; serial jobs remain available\r\n",(unsigned long)BSP_PanelFaultCode());return;}
    s_touch_ready=BSP_TouchInit(&id);
    if (!s_created)
    {
        lv_init();lv_disp_draw_buf_init(&s_draw,s_pixels,NULL,BSP_PANEL_WIDTH*BSP_PANEL_LINES);
        lv_disp_drv_init(&s_driver);s_driver.hor_res=BSP_PANEL_WIDTH;s_driver.ver_res=BSP_PANEL_HEIGHT;
        s_driver.draw_buf=&s_draw;s_driver.flush_cb=flush;s_driver.wait_cb=wait_flush;
        (void)lv_disp_drv_register(&s_driver);
        lv_indev_drv_init(&s_input);s_input.type=LV_INDEV_TYPE_POINTER;s_input.read_cb=touch;
        (void)lv_indev_drv_register(&s_input);create();s_created=1U;
    }
    s_active=1U;s_last_render=HAL_GetTick()-200U;lv_obj_invalidate(lv_scr_act());
    (void)BSP_UartPrintf("[HOST_A] PANEL WIRING Mode3, SCK=PA5, MOSI=PA7; touch SCL=PA1, SDA=PA4\r\n");
    (void)BSP_UartPrintf("[HOST_A] PANEL LCD_INIT_SENT 240x280, SPI1=%lu Hz; touch_ack=%s, ID=0x%02X\r\n",(unsigned long)BSP_PanelSpiClockHz(),s_touch_ready ? "YES" : "NO",(unsigned int)id);
}
void App_PanelColorTest(void)
{
    uint32_t rows=0U;HAL_StatusTypeDef st;
    while (s_flushing) {complete_flush(&s_driver);if (s_flushing) {App_RuntimeUiYield(1U);}}
    s_static_test=1U;s_active=s_touch_ready=0U;s_fault=0U;s_point.pressed=0U;
    st=BSP_PanelInit();
    if (st==HAL_OK)
    {
        (void)BSP_UartPrintf("[HOST_A] PANEL STATIC_BEGIN mode=POLLING, SPI1=%lu Hz; LVGL/DMA bypassed, touch init skipped\r\n",(unsigned long)BSP_PanelSpiClockHz());
        st=BSP_PanelColorTest(&rows);
    }
    s_active=st==HAL_OK;
    (void)BSP_UartPrintf("[HOST_A] PANEL STATIC_SENT status=%u, rows=%lu/280, bytes=%lu, fault=%lu; observe RGB, h=UI\r\n",(unsigned int)st,(unsigned long)rows,(unsigned long)(rows*BSP_PANEL_WIDTH*2U),(unsigned long)BSP_PanelFaultCode());
}
static void result_text(const AppUiFeedback *feedback)
{
    const JobGuard *job=&feedback->job;
    const char *title=job->phase,*detail=job->result;
    if (job->blocks!=0U)
    {title=job->blocks==JOB_BLOCK_DEPLOY ? "KEEP POWER" : "BLOCKED";detail="Check UART recovery";}
    else if (job->state==JOB_IDLE) {title="READY";detail="Select a test";}
    else if (job->state==JOB_DONE)
    {
        if (!strcmp(job->result,"PASS"))
        {
            title=job->command=='t' ? "TF FILE OK" : job->command=='v' ? "B IMAGE OK" : job->command=='q' ? "B RECOVERY OK" : "B DEPLOY OK";
            detail=(job->command=='t' || job->command=='v') ? "Image verified" : "B boot verified";
        }
        else if (!strcmp(job->result,"RECOVERED")) {title="STATE RESTORED";detail="Deploy not completed";}
        else if (!strcmp(job->result,"NOT_STARTED")) {title="NOT STARTED";detail="Retry when idle";}
        else if (!strcmp(job->result,"LOG_FAIL")) {title="LOG ERROR";detail="Check UART result";}
        else if (feedback->source=='T')
        {
            if (!strcmp(feedback->stage,"CARD_INIT")) {title="TF INIT FAILED";detail="Check card / slot";}
            else if (!strcmp(feedback->stage,"OPEN")) {title="TF FILE ERROR";detail="Check TARGET.BIN";}
            else if (!strcmp(feedback->stage,"LENGTH") || !strcmp(feedback->stage,"CHECK_IMAGE"))
            {title="TF IMAGE INVALID";detail="Use fixed TARGET.BIN";}
            else {title="TF READ FAILED";detail="Check card / file";}
        }
        else if (feedback->source=='D') {title="B DEPLOY FAILED";detail="Check B / UART";}
        else if (feedback->source=='V') {title="B VERIFY FAILED";detail="Check B / UART";}
    }
    lv_label_set_text_fmt(s_status,"%s\n%s",title,detail);
}
static void guide_text(const AppUiFeedback *feedback)
{
    const JobGuard *job=&feedback->job;
    const char *title="Quick guide";
    const char *text="1 TF verify: check file.\n2 Verify image: check B.\n3 Deploy: confirm START.\nUse fixed TARGET.BIN only.\nChange card with power off.\nCancel closes confirmation.\nOnly A needs a TF card.";
    if (job->blocks!=0U)
    {
        title="Recovery: keep power";
        text=job->blocks==JOB_BLOCK_DEPLOY ?
            "Keep A and B powered.\nDo not reset or reflash A.\nKeep wires and TF card.\nSave the UART log.\nUse the documented TF\nrecovery procedure (q)." :
            "Keep A and B powered.\nDo not reset or reflash A.\nKeep the current wiring.\nDo not start another job.\nSave the UART log for\nrecovery instructions.";
    }
    else if (JobGuard_Busy(job))
    {
        title="Working: please wait";
        text="Please wait for completion.\nProgress keeps updating.\nTests and deploy are locked.\nDo not disconnect B.\nBack returns to progress.";
    }
    else if (job->state==JOB_DONE && !strcmp(job->result,"PASS"))
    {
        title="Check complete";
        text="PASS applies to this job.\nTF verify checks the file.\nVerify image checks B Flash.\nDeploy replaces B firmware.\nA new job needs a new tap.\nOnly A needs a TF card.";
    }
    else if (job->state==JOB_DONE && !strcmp(job->result,"LOG_FAIL"))
    {
        title="Check UART log";
        text="Log output was incomplete.\nSave any received messages.\nDo not assume deployment\npassed from a partial log.\nIf blocked, keep power.\nUse read checks when idle.";
    }
    else if (job->state==JOB_DONE)
    {
        title="Read checks available";
        text=feedback->source=='T' ?
            "Check card, slot and power.\nFile: TARGET.BIN on A.\nChange card with power off.\nTF verify checks the file.\nVerify image checks B.\nRecheck inputs before START." :
            "Check B power and wiring.\nWait until B is running.\nRetry Verify image first.\nRecheck inputs before START.\nIf blocked, keep power.\nSave the UART log if needed.";
    }
    lv_label_set_text(s_help_title,title);lv_label_set_text(s_help_body,text);
}
void App_PanelPoll(void)
{
    AppUiFeedback feedback;JobGuard job;uint32_t percent;const char *stage;
    if (s_static_test) {return;}
    if (!s_created) {return;}
    complete_flush(&s_driver);
    if (!s_active) {return;}
    if ((uint32_t)(HAL_GetTick()-s_last_render)>=200U)
    {
        s_last_render=HAL_GetTick();App_RuntimeUiSnapshot(&feedback);job=feedback.job;
        result_text(&feedback);
        stage=job.state==JOB_DONE && feedback.stage[0] ? feedback.stage : job.phase;
        lv_label_set_text_fmt(s_details,"%s %lu/%lu\nJob %lu  %lu ms",stage,(unsigned long)job.completed,(unsigned long)job.total,(unsigned long)job.id,(unsigned long)job.elapsed_ms);
        percent=job.total!=0U ? (uint32_t)(((uint64_t)job.completed*100U)/job.total) : 0U;
        lv_bar_set_value(s_bar,(int32_t)percent,LV_ANIM_OFF);
        if (s_confirm_open && (JobGuard_Busy(&job) || job.blocks!=0U || job.id!=s_confirm_id)) {close_confirm();}
        set_enabled(s_verify,s_touch_ready && !JobGuard_Busy(&job) && job.blocks==0U && !s_confirm_open && !s_help_open);
        set_enabled(s_tf_verify,s_touch_ready && !JobGuard_Busy(&job) && job.blocks==0U && !s_confirm_open && !s_help_open);
        set_enabled(s_deploy,s_touch_ready && !JobGuard_Busy(&job) && job.blocks==0U && !s_confirm_open && !s_help_open);
        set_enabled(s_confirm,s_touch_ready && s_confirm_open && !JobGuard_Busy(&job) && job.blocks==0U && job.id==s_confirm_id);
        set_enabled(s_cancel,s_touch_ready && s_confirm_open);
        set_enabled(s_help,s_touch_ready && !s_help_open);set_enabled(s_help_back,s_touch_ready && s_help_open);
        if (s_help_open) {guide_text(&feedback);}
        lv_label_set_text(s_notice,job.blocks==JOB_BLOCK_DEPLOY ? "Keep power / open Help" : job.blocks!=0U ? "Blocked / check UART" : s_confirm_open ? "Confirm or Cancel" : !s_touch_ready ? "Touch unavailable / UART" : JobGuard_Busy(&job) ? "Working / please wait" : job.state==JOB_DONE && feedback.source=='T' && strcmp(job.result,"PASS") ? "Check card / slot / power" : job.state==JOB_DONE && strcmp(job.result,"PASS") ? "Read checks available" : "Help: steps and recovery");
    }
    (void)lv_timer_handler();
}
uint8_t App_PanelReady(void) {return s_active;}
uint8_t App_PanelTouchReady(void) {return s_touch_ready;}
#if defined(ATE_NATIVE_PANEL_TEST)
void *App_PanelTestObject(uint32_t index)
{
    return index==1U ? s_verify : index==2U ? s_deploy : index==4U ? s_confirm : index==5U ? s_cancel : index==6U ? s_modal : index==7U ? s_tf_verify : index==11U ? s_notice : index==12U ? s_details : index==13U ? s_status : index==14U ? s_help : index==15U ? s_help_back : index==16U ? s_help_modal : index==17U ? s_help_body : index==18U ? s_help_title : NULL;
}
void App_PanelTestAction(uint32_t code)
{
    lv_event_t data={0};data.user_data=(void *)(uintptr_t)code;event(&data);
}
#endif
