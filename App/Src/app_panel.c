#include "app_panel.h"
#include "app_host_runtime.h"
#include "bsp_panel.h"
#include "bsp_touch.h"
#include "bsp_uart.h"
#include "lvgl.h"
#include "ate_config.h"
static lv_color_t s_pixels[BSP_PANEL_WIDTH*BSP_PANEL_LINES];
static lv_disp_draw_buf_t s_draw;
static lv_disp_drv_t s_driver;
static lv_indev_drv_t s_input;
static lv_obj_t *s_title,*s_status,*s_details,*s_bar,*s_verify,*s_deploy,*s_recover,*s_notice,*s_modal,*s_confirm,*s_cancel;
static lv_obj_t *s_tf_verify,*s_tf_make,*s_tf_deploy,*s_page,*s_page_caption,*s_modal_title,*s_modal_body;
static uint8_t s_tf_page,s_confirm_command;
static volatile uint8_t s_active,s_touch_ready;
static uint8_t s_created,s_flushing,s_fault;
static uint8_t s_static_test;
static uint32_t s_confirm_id,s_last_render;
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
static void event(lv_event_t *event_data)
{
    uint32_t code=(uint32_t)(uintptr_t)lv_event_get_user_data(event_data);JobGuard job;uint8_t command=0U;
    if (!s_active || !s_touch_ready) {return;}
    App_RuntimeSnapshot(&job);
    if (code==5U) {s_confirm_command=0U;lv_obj_add_flag(s_modal,LV_OBJ_FLAG_HIDDEN);return;}
    if (ATE_HOST_SWD_DIAGNOSTIC_ONLY && (code==2U||code==3U||code==4U||code==8U||code==9U)) {return;}
    if (JobGuard_Busy(&job)) {return;}
    if (code==6U && job.blocks==0U)
    {s_tf_page^=1U;s_confirm_command=0U;lv_obj_add_flag(s_modal,LV_OBJ_FLAG_HIDDEN);s_last_render=HAL_GetTick()-200U;return;}
    if (code==1U && !s_tf_page) {command='v';}
    if (((code==2U && !s_tf_page)||((code==8U || code==9U) && s_tf_page)) && job.blocks==0U)
    {
        s_confirm_id=job.id;s_confirm_command=code==2U ? 'b' : code==8U ? 'g' : 'f';
        lv_label_set_text(s_modal_title,code==2U ? "Overwrite B app?" : code==8U ? "Create TF file?" : "Program B from TF?");
        lv_label_set_text(s_modal_body,code==2U ? "FIXED 21692B\nSectors 0 / 1" : code==8U ? "TARGET.BIN 21692B\nExisting files kept\nNo B programming" : "TARGET.BIN 21692B\nReplace B application\nSectors 0 / 1");
        lv_obj_clear_flag(s_modal,LV_OBJ_FLAG_HIDDEN);return;
    }
    if (code==7U && s_tf_page) {command='t';}
    if (code==3U && !s_tf_page) {command=(job.blocks&JOB_BLOCK_DEPLOY)!=0U ? 'q' : 'r';}
    if (code==4U)
    {
        lv_obj_add_flag(s_modal,LV_OBJ_FLAG_HIDDEN);
        if (job.id==s_confirm_id && job.blocks==0U && (s_confirm_command=='b'||s_confirm_command=='g'||s_confirm_command=='f')) {command=s_confirm_command;}
        s_confirm_command=0U;
    }
    if (command!=0U && !App_RuntimeSubmit(command)) {lv_label_set_text(s_notice,"BUSY / CHECK UART");}
}
static void create(void)
{
    lv_obj_t *screen=lv_scr_act();
    lv_obj_clear_flag(screen,LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_bg_color(screen,lv_color_hex(0x101820U),0U);
    lv_obj_set_style_text_color(screen,lv_color_hex(0xF0F3F5U),0U);
    s_title=label(screen,"STM32 ATE",0,4,240);
    (void)label(screen,"F407  |  A" ATE_FIRMWARE_VERSION,0,22,240);
    /* An inset full-width entry is easier to touch than a corner icon. */
    s_page=button(screen,"TF tools",16,44,208,40,6U);s_page_caption=lv_obj_get_child(s_page,0);
    s_status=label(screen,"READY\nTARGET_B 0.6.0",8,92,224);
    s_bar=lv_bar_create(screen);lv_obj_set_pos(s_bar,16,131);lv_obj_set_size(s_bar,208,10);lv_bar_set_range(s_bar,0,100);
    s_details=label(screen,"0 / 0",8,148,224);
    s_verify=button(screen,"Verify image",12,184,216,34,1U);
    s_deploy=button(screen,"Deploy",12,226,104,34,2U);
    s_recover=button(screen,"Recover",124,226,104,34,3U);
    s_tf_verify=button(screen,"TF verify",12,184,216,34,7U);
    s_tf_make=button(screen,"Make TF",12,226,104,34,8U);
    s_tf_deploy=button(screen,"TF -> B",124,226,104,34,9U);
    s_notice=label(screen,"Touch ready",0,264,240);
    s_modal=lv_obj_create(screen);lv_obj_set_size(s_modal,224,178);lv_obj_center(s_modal);
    lv_obj_clear_flag(s_modal,LV_OBJ_FLAG_SCROLLABLE);lv_obj_set_style_pad_all(s_modal,4,0);
    lv_obj_set_style_bg_color(s_modal,lv_color_hex(0x203447U),0);
    lv_obj_set_style_text_color(s_modal,lv_color_hex(0xF0F3F5U),0);
    s_modal_title=label(s_modal,"Overwrite B app?",0,8,212);
    s_modal_body=label(s_modal,"FIXED 21692B\nSectors 0 / 1",0,43,212);
    s_cancel=button(s_modal,"Cancel",4,112,94,34,5U);(void)s_cancel;
    s_confirm=button(s_modal,"START",110,112,94,34,4U);
    lv_obj_add_flag(s_modal,LV_OBJ_FLAG_HIDDEN);
}
void App_PanelStart(void)
{
    uint8_t id=0U;
    if (s_flushing) {return;}
    s_static_test=0U;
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
void App_PanelPoll(void)
{
    JobGuard job;uint32_t percent;
    if (s_static_test) {return;}
    if (!s_created) {return;}
    complete_flush(&s_driver);
    if (!s_active) {return;}
    if ((uint32_t)(HAL_GetTick()-s_last_render)>=200U)
    {
        s_last_render=HAL_GetTick();App_RuntimeSnapshot(&job);
        lv_label_set_text_fmt(s_status,"%s\n%s",job.phase,job.result);
        lv_label_set_text_fmt(s_details,"%lu / %lu\nJob %lu  %lu ms",(unsigned long)job.completed,(unsigned long)job.total,(unsigned long)job.id,(unsigned long)job.elapsed_ms);
        percent=job.total!=0U ? (uint32_t)(((uint64_t)job.completed*100U)/job.total) : 0U;
        lv_bar_set_value(s_bar,(int32_t)percent,LV_ANIM_OFF);
        if (job.blocks!=0U) {s_tf_page=0U;}
        if (s_tf_page)
        {lv_obj_add_flag(s_verify,LV_OBJ_FLAG_HIDDEN);lv_obj_add_flag(s_deploy,LV_OBJ_FLAG_HIDDEN);lv_obj_add_flag(s_recover,LV_OBJ_FLAG_HIDDEN);lv_obj_clear_flag(s_tf_verify,LV_OBJ_FLAG_HIDDEN);lv_obj_clear_flag(s_tf_make,LV_OBJ_FLAG_HIDDEN);lv_obj_clear_flag(s_tf_deploy,LV_OBJ_FLAG_HIDDEN);}
        else
        {lv_obj_clear_flag(s_verify,LV_OBJ_FLAG_HIDDEN);lv_obj_clear_flag(s_deploy,LV_OBJ_FLAG_HIDDEN);lv_obj_clear_flag(s_recover,LV_OBJ_FLAG_HIDDEN);lv_obj_add_flag(s_tf_verify,LV_OBJ_FLAG_HIDDEN);lv_obj_add_flag(s_tf_make,LV_OBJ_FLAG_HIDDEN);lv_obj_add_flag(s_tf_deploy,LV_OBJ_FLAG_HIDDEN);}
        lv_label_set_text(s_title,s_tf_page ? "TF tools" : "STM32 ATE");lv_label_set_text(s_page_caption,s_tf_page ? "Back to B" : "TF tools");
        set_enabled(s_page,s_touch_ready && !JobGuard_Busy(&job) && job.blocks==0U);
        set_enabled(s_tf_verify,s_touch_ready && !JobGuard_Busy(&job) && job.blocks==0U);
        set_enabled(s_tf_make,!ATE_HOST_SWD_DIAGNOSTIC_ONLY && s_touch_ready && !JobGuard_Busy(&job) && job.blocks==0U);
        set_enabled(s_tf_deploy,!ATE_HOST_SWD_DIAGNOSTIC_ONLY && s_touch_ready && !JobGuard_Busy(&job) && job.blocks==0U);
        set_enabled(s_verify,s_touch_ready && !JobGuard_Busy(&job) && job.blocks==0U);
        set_enabled(s_deploy,!ATE_HOST_SWD_DIAGNOSTIC_ONLY && s_touch_ready && !JobGuard_Busy(&job) && job.blocks==0U);
        set_enabled(s_recover,!ATE_HOST_SWD_DIAGNOSTIC_ONLY && s_touch_ready && !JobGuard_Busy(&job) && (job.blocks&(JOB_BLOCK_DEPLOY|JOB_BLOCK_LEGACY))!=0U);
        set_enabled(s_confirm,!ATE_HOST_SWD_DIAGNOSTIC_ONLY && !JobGuard_Busy(&job) && job.id==s_confirm_id && job.blocks==0U);
        lv_label_set_text(s_notice,s_touch_ready ? (ATE_HOST_SWD_DIAGNOSTIC_ONLY ? "SWD read-only diag" : s_tf_page ? "A TF: TARGET.BIN" : "Touch ready") : "Touch unavailable / UART");
    }
    (void)lv_timer_handler();
}
uint8_t App_PanelReady(void) {return s_active;}
uint8_t App_PanelTouchReady(void) {return s_touch_ready;}
#if defined(ATE_NATIVE_PANEL_TEST)
void *App_PanelTestObject(uint32_t index)
{
    switch (index) {case 1U:return s_verify;case 2U:return s_deploy;case 3U:return s_recover;case 4U:return s_confirm;case 5U:return s_cancel;case 6U:return s_modal;case 7U:return s_tf_verify;case 8U:return s_tf_make;case 9U:return s_page;case 10U:return s_tf_deploy;default:return NULL;}
}
#endif
