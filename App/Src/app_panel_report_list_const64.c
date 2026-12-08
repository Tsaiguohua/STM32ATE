#include "app_panel.h"
#include "app_host_runtime.h"
#include "bsp_panel.h"
#include "bsp_touch.h"
#include "bsp_uart.h"
#include "lvgl.h"
#include "ate_config.h"
#include "app_report_list_const64_profile.h"
#include "app_tf_catalog.h"
#include "app_report_read.h"
#include "app_report_list.h"
#include "app_report.h"
#include "app_checks.h"
#include "app_report_save_ui.h"
#include <string.h>
static lv_color_t s_pixels[BSP_PANEL_WIDTH*BSP_PANEL_LINES];
static lv_disp_draw_buf_t s_draw;
static lv_disp_drv_t s_driver;
static lv_indev_drv_t s_input;
static lv_style_t s_button_style,s_pressed_style,s_disabled_style;
static lv_obj_t *s_status,*s_details,*s_bar,*s_verify,*s_tf_verify,*s_notice;
static lv_obj_t *s_deploy,*s_modal,*s_confirm,*s_cancel;
static lv_obj_t *s_help,*s_help_modal,*s_help_title,*s_help_body,*s_help_back;
static uint8_t s_confirm_open;
static uint8_t s_help_open;
static lv_obj_t *s_files_modal,*s_files_title,*s_files_info,*s_files_rows[2],*s_files_next;
static AppTfCatalogReport s_files_view;
static uint32_t s_files_job,s_files_page;
static uint8_t s_files_open,s_files_detail;
static uint8_t s_tools_open,s_history_open;
static uint32_t s_tools_id,s_history_id;
static AppReadReport s_history_view;
static AppReportList s_report_list;
static uint32_t s_reports_owner,s_reports_page;
static uint8_t s_reports_open,s_reports_return;
static AppChecksReport s_save_view;
static AppSaveReport s_saved_view;
static uint8_t s_confirm_save,s_save_open;
static uint32_t s_save_job;
static uint32_t s_confirm_id,s_confirm_revision;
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
static void guide_text(const AppUiFeedback *feedback);
static void files_text(const JobGuard *job);
static void history_text(const JobGuard *job);
static void save_text(const JobGuard *job);
static void reports_text(const JobGuard *job);
static lv_obj_t *button(lv_obj_t *parent,const char *text,int x,int y,int width,int height,uint32_t code)
{
    lv_obj_t *object=lv_btn_create(parent),*caption;
    /* Shared immediate states avoid per-button transition allocations. */
    lv_obj_remove_style_all(object);lv_obj_add_style(object,&s_button_style,0U);
    lv_obj_add_style(object,&s_pressed_style,LV_STATE_PRESSED);lv_obj_add_style(object,&s_disabled_style,LV_STATE_DISABLED);
    lv_obj_set_pos(object,(lv_coord_t)x,(lv_coord_t)y);lv_obj_set_size(object,(lv_coord_t)width,(lv_coord_t)height);
    lv_obj_add_event_cb(object,event,LV_EVENT_CLICKED,(void *)(uintptr_t)code);
    caption=lv_label_create(object);lv_label_set_text(caption,text);lv_obj_center(caption);return object;
}
static void set_enabled(lv_obj_t *object,uint8_t enabled)
{if (enabled) {lv_obj_clear_state(object,LV_STATE_DISABLED);}else {lv_obj_add_state(object,LV_STATE_DISABLED);}}
static void close_confirm(void)
{
    s_confirm_open=s_confirm_save=0U;lv_obj_add_flag(s_modal,LV_OBJ_FLAG_HIDDEN);
    set_enabled(s_confirm,0U);set_enabled(s_cancel,0U);
    s_last_render=HAL_GetTick()-200U;
}
static void close_help(void)
{
    s_help_open=0U;lv_obj_add_flag(s_help_modal,LV_OBJ_FLAG_HIDDEN);
    lv_obj_clear_flag(s_help,LV_OBJ_FLAG_HIDDEN);
    set_enabled(s_help_back,0U);s_last_render=HAL_GetTick()-200U;
}
static void close_files(void)
{
    s_files_open=0U;s_files_detail=255U;lv_obj_add_flag(s_files_modal,LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_flag(s_files_rows[0],LV_OBJ_FLAG_HIDDEN);lv_obj_add_flag(s_files_rows[1],LV_OBJ_FLAG_HIDDEN);lv_obj_add_flag(s_files_next,LV_OBJ_FLAG_HIDDEN);
    lv_obj_clear_flag(s_files_info,LV_OBJ_FLAG_HIDDEN);
    if (!s_help_open) {lv_obj_clear_flag(s_help,LV_OBJ_FLAG_HIDDEN);}
    s_last_render=HAL_GetTick()-200U;
}

static void close_tools(void) {s_tools_open=0U;close_files();}
static void close_history(void) {s_history_open=0U;close_files();}
static void close_save(void) {s_save_open=0U;close_files();}
static void open_files(void)
{
    JobGuard job;
    close_confirm();s_files_open=1U;s_files_page=0U;s_files_detail=255U;
    lv_obj_clear_flag(s_files_modal,LV_OBJ_FLAG_HIDDEN);lv_obj_add_flag(s_help,LV_OBJ_FLAG_HIDDEN);
    if (!App_RuntimeSubmit('n')) {close_files();lv_label_set_text(s_notice,"BUSY / CHECK UART");return;}
    App_RuntimeSnapshot(&job);s_files_job=job.id;s_last_render=HAL_GetTick()-200U;
    set_enabled(s_help_back,1U);files_text(&job);
    (void)BSP_UartPrintf("[HOST_A] PANEL FILES OPEN; request=CATALOG, read-only\r\n");return;

}
static void open_tools(const JobGuard *job)
{
    close_confirm();s_tools_open=1U;s_tools_id=job->id;
    lv_obj_clear_flag(s_files_modal,LV_OBJ_FLAG_HIDDEN);lv_obj_add_flag(s_help,LV_OBJ_FLAG_HIDDEN);
    lv_label_set_text(s_files_title,"TF / Reports");lv_obj_add_flag(s_files_info,LV_OBJ_FLAG_HIDDEN);
    App_ChecksSnapshot(&s_save_view);
    lv_obj_set_pos(s_files_next,4,128);lv_obj_set_height(s_files_next,40);
    lv_label_set_text(lv_obj_get_child(s_files_next,0U),s_save_view.valid ? "Save last checks" : "Run checks first");
    lv_obj_clear_flag(s_files_next,LV_OBJ_FLAG_HIDDEN);set_enabled(s_files_next,s_save_view.valid);
    lv_label_set_text(lv_obj_get_child(s_files_rows[0],0U),"BIN files");
    lv_label_set_text(lv_obj_get_child(s_files_rows[1],0U),"Reports");
    lv_obj_clear_flag(s_files_rows[0],LV_OBJ_FLAG_HIDDEN);lv_obj_clear_flag(s_files_rows[1],LV_OBJ_FLAG_HIDDEN);
    set_enabled(s_files_rows[0],1U);set_enabled(s_files_rows[1],1U);set_enabled(s_help_back,1U);
    s_last_render=HAL_GetTick()-200U;
    (void)BSP_UartPrintf("[HOST_A] PANEL TOOLS OPEN; no job submitted\r\n");
}
static void open_save_confirm(const JobGuard *job)
{
    App_ChecksSnapshot(&s_save_view);if (!s_save_view.valid) {return;}
    if (BSP_UartPrintf("[HOST_A] PANEL REPORT CONFIRM_OPEN check_id=%lu result=%s; no write yet\r\n",
        (unsigned long)s_save_view.job_id,s_save_view.result)!=HAL_OK) {return;}
    close_tools();s_confirm_id=job->id;s_confirm_open=s_confirm_save=1U;
    lv_label_set_text(lv_obj_get_child(s_modal,0U),"Save checks to TF?");
    lv_label_set_text_fmt(lv_obj_get_child(s_modal,1U),"#%lu %s\nFile: %s\nNew report / keeps old\nNo B programming",
        (unsigned long)s_save_view.job_id,s_save_view.result,s_save_view.name[0] ? s_save_view.name : "NONE");
    lv_label_set_text(lv_obj_get_child(s_confirm,0U),"SAVE");
    lv_obj_clear_flag(s_modal,LV_OBJ_FLAG_HIDDEN);set_enabled(s_confirm,1U);set_enabled(s_cancel,1U);s_last_render=HAL_GetTick()-200U;
}
static void open_reports(void)
{
    JobGuard job;
    close_tools();
    if (BSP_UartPrintf("[HOST_A] PANEL HISTORY REQUEST; request=REPORT_LIST, read-only\r\n")!=HAL_OK)
    {lv_label_set_text(s_notice,"UART ERROR / NOT STARTED");return;}
    if (!App_RuntimeSubmit('y'))
    {(void)BSP_UartPrintf("[HOST_A] PANEL HISTORY SUBMIT_REFUSED; no read started\r\n");lv_label_set_text(s_notice,"BUSY / CHECK UART");return;}
    App_RuntimeSnapshot(&job);s_reports_owner=job.id;s_reports_open=1U;s_reports_return=0U;s_reports_page=0U;
    lv_obj_clear_flag(s_files_modal,LV_OBJ_FLAG_HIDDEN);lv_obj_add_flag(s_help,LV_OBJ_FLAG_HIDDEN);
    lv_obj_clear_flag(s_files_info,LV_OBJ_FLAG_HIDDEN);set_enabled(s_help_back,1U);
    s_last_render=HAL_GetTick()-200U;reports_text(&job);
}

static void event(lv_event_t *event_data)
{
    uint32_t code=(uint32_t)(uintptr_t)lv_event_get_user_data(event_data);JobGuard job;
    if (!s_active || !s_touch_ready) {return;}
    App_RuntimeSnapshot(&job);
    if (s_save_open)
    {
        if (code==15U || code==40U)
        {close_save();(void)BSP_UartPrintf("[HOST_A] PANEL REPORT BACK; no job submitted\r\n");}
        return;
    }
    if (s_history_open)
    {
        if (code==15U || code==40U)
        {
            if (s_reports_return && job.id==s_reports_owner)
            {s_history_open=0U;s_reports_open=1U;s_last_render=HAL_GetTick()-200U;reports_text(&job);}
            else {s_reports_return=0U;close_history();}
            (void)BSP_UartPrintf("[HOST_A] PANEL HISTORY BACK; no job submitted\r\n");
        }
        return;
    }
    if (s_reports_open)
    {
        uint32_t rank,n,slot=APP_REPORT_LIST_SLOTS;
        if (code==15U || code==40U)
        {s_reports_open=s_reports_return=0U;close_files();return;}
        if (job.id!=s_reports_owner) {s_reports_open=s_reports_return=0U;close_files();return;}
        if (JobGuard_Busy(&job) || job.blocks || !s_report_list.valid || strcmp(s_report_list.result,"PASS")) {return;}
        if (code==42U && s_report_list.count>2U)
        {s_reports_page=(s_reports_page+1U)*2U<s_report_list.count ? s_reports_page+1U : 0U;s_last_render=HAL_GetTick()-200U;return;}
        if (code!=50U && code!=51U) {return;}
        rank=s_reports_page*2U+code-50U;
        for (n=APP_REPORT_LIST_SLOTS;n>0U;--n)
        {uint32_t i=n-1U;if (s_report_list.present[i/8U]&(1U<<(i%8U))) {if (!rank) {slot=i;break;}--rank;}}
        if (slot>=APP_REPORT_LIST_SLOTS) {return;}
        if (BSP_UartPrintf("[HOST_A] PANEL HISTORY SELECT slot=%lu catalog=%lu; read-only\r\n",(unsigned long)slot,(unsigned long)s_report_list.job_id)!=HAL_OK) {return;}
        if (!App_RuntimeSubmitReportRead(s_reports_owner,s_report_list.job_id,slot)) {return;}
        App_RuntimeSnapshot(&job);s_history_id=s_reports_owner=job.id;s_reports_open=0U;s_reports_return=1U;s_history_open=1U;
        lv_obj_add_flag(s_files_rows[0],LV_OBJ_FLAG_HIDDEN);lv_obj_add_flag(s_files_rows[1],LV_OBJ_FLAG_HIDDEN);lv_obj_add_flag(s_files_next,LV_OBJ_FLAG_HIDDEN);
        lv_obj_clear_flag(s_files_info,LV_OBJ_FLAG_HIDDEN);s_last_render=HAL_GetTick()-200U;history_text(&job);return;
    }
    if (s_tools_open)
    {
        if (code==15U || code==40U)
        {close_tools();(void)BSP_UartPrintf("[HOST_A] PANEL TOOLS BACK; no job submitted\r\n");return;}
        if (job.id!=s_tools_id || JobGuard_Busy(&job) || job.blocks || s_confirm_open) {close_tools();return;}
        if (code==50U) {close_tools();open_files();}
        else if (code==51U) {open_reports();}
        else if (code==42U) {open_save_confirm(&job);}
        return;
    }
    if (s_files_open)
    {
        if (code==40U || code==15U)
        {if (s_files_detail!=255U) {s_files_detail=255U;s_last_render=HAL_GetTick()-200U;}else {close_files();}(void)BSP_UartPrintf("[HOST_A] PANEL FILES BACK; no job submitted\r\n");return;}
        if (job.id!=s_files_job) {close_files();return;}
        if (JobGuard_Busy(&job) || job.blocks || !s_files_view.valid || s_files_view.job_id!=s_files_job || s_files_view.result!=CAT_RESULT_PASS || s_files_view.count>APP_CATALOG_FILES) {return;}
        if (s_files_detail!=255U)
        {
            AppTfSource source;
            if (code!=42U || s_files_detail>=s_files_view.count) {return;}
            if (BSP_UartPrintf("[HOST_A] PANEL FILE SELECT_REQUEST index=%u; no deployment\r\n",(unsigned int)s_files_detail)!=HAL_OK) {return;}
            if (!App_RuntimeSelectFile(s_files_job,s_files_detail))
            {(void)BSP_UartPrintf("[HOST_A] PANEL FILE SELECT_REFUSED; source unchanged\r\n");return;}
            App_RuntimeSelectedSnapshot(&source);close_files();
            lv_label_set_text_fmt(s_notice,"File: %s",source.name);
            (void)BSP_UartPrintf("[HOST_A] PANEL FILE SELECTED name=%s revision=%lu; no job submitted\r\n",source.name,(unsigned long)source.revision);return;
        }
        if (code==42U && s_files_view.count>2U) {s_files_page=(s_files_page+1U)*2U<s_files_view.count ? s_files_page+1U : 0U;}
        else if (code>=50U && code<=51U && s_files_page*2U+code-50U<s_files_view.count)
        {s_files_detail=(uint8_t)(s_files_page*2U+code-50U);(void)BSP_UartPrintf("[HOST_A] PANEL FILE INFO index=%u; deploy source unchanged\r\n",(unsigned int)s_files_detail);}
        s_last_render=HAL_GetTick()-200U;return;
    }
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
        AppUiFeedback feedback;
        if (s_help_open) {return;}
        App_RuntimeUiSnapshot(&feedback);guide_text(&feedback);
        close_confirm();s_help_open=1U;lv_obj_clear_flag(s_help_modal,LV_OBJ_FLAG_HIDDEN);
        set_enabled(s_help,0U);lv_obj_add_flag(s_help,LV_OBJ_FLAG_HIDDEN);set_enabled(s_help_back,1U);
        set_enabled(s_verify,0U);set_enabled(s_tf_verify,0U);set_enabled(s_deploy,0U);
        (void)BSP_UartPrintf("[HOST_A] PANEL HELP OPEN; read-only, no job submitted\r\n");
        return;
    }
    if (s_help_open) {return;}
    if (code==5U)
    {
        if (s_confirm_open) {(void)BSP_UartPrintf(s_confirm_save ? "[HOST_A] PANEL REPORT CANCEL; no save submitted\r\n" : "[HOST_A] PANEL TF CANCEL; no deployment submitted\r\n");}
        close_confirm();return;
    }
    if (code==4U && s_confirm_open && s_confirm_save)
    {
        uint32_t view_job=s_confirm_id,check_job=s_save_view.job_id;
        uint8_t valid=!JobGuard_Busy(&job) && !job.blocks && job.id==view_job;
        close_confirm();if (!valid) {return;}
        if (BSP_UartPrintf("[HOST_A] PANEL REPORT SAVE confirmed check_id=%lu; request=SAVE_REPORT\r\n",(unsigned long)check_job)!=HAL_OK)
        {lv_label_set_text(s_notice,"UART ERROR / NOT STARTED");return;}
        if (!App_RuntimeSubmitReportSave(view_job,check_job))
        {(void)BSP_UartPrintf("[HOST_A] PANEL REPORT SUBMIT_REFUSED; no save started\r\n");lv_label_set_text(s_notice,"BUSY / CHECK UART");return;}
        App_RuntimeSnapshot(&job);s_save_job=job.id;s_save_open=1U;
        lv_obj_clear_flag(s_files_modal,LV_OBJ_FLAG_HIDDEN);lv_obj_add_flag(s_help,LV_OBJ_FLAG_HIDDEN);
        lv_obj_clear_flag(s_files_info,LV_OBJ_FLAG_HIDDEN);set_enabled(s_help_back,1U);
        s_last_render=HAL_GetTick()-200U;save_text(&job);return;
    }
    if (code==4U)
    {
        AppTfSource source;uint8_t valid;App_RuntimeSelectedSnapshot(&source);
        valid=s_confirm_open && !JobGuard_Busy(&job) && job.blocks==0U && job.id==s_confirm_id && source.revision==s_confirm_revision;
        close_confirm();if (!valid) {return;}
        if (BSP_UartPrintf("[HOST_A] PANEL TF START confirmed; request=TF_DEPLOY\r\n")!=HAL_OK)
        {lv_label_set_text(s_notice,"UART ERROR / NOT STARTED");return;}
        if (!App_RuntimeSubmitSelectedDeploy(s_confirm_revision))
        {(void)BSP_UartPrintf("[HOST_A] PANEL TF SUBMIT_REFUSED; no new deployment\r\n");lv_label_set_text(s_notice,"BUSY / CHECK UART");}
        return;
    }
    if (JobGuard_Busy(&job) || job.blocks!=0U || s_confirm_open) {return;}
    if (code==2U)
    {
        AppTfSource source;App_RuntimeSelectedSnapshot(&source);
        s_confirm_save=0U;
        lv_label_set_text(lv_obj_get_child(s_modal,0U),"Program B from TF?");
        lv_label_set_text(lv_obj_get_child(s_confirm,0U),"START");
        s_confirm_revision=source.revision;
        lv_label_set_text_fmt(lv_obj_get_child(s_modal,1U),"%s 21692B\nFixed B reference only\nSectors 0 / 1",source.name);
        s_confirm_id=job.id;s_confirm_open=1U;lv_obj_clear_flag(s_modal,LV_OBJ_FLAG_HIDDEN);
        set_enabled(s_confirm,1U);set_enabled(s_cancel,1U);s_last_render=HAL_GetTick()-200U;
        (void)BSP_UartPrintf("[HOST_A] PANEL TF CONFIRM_OPEN; source=%s revision=%lu, no deployment yet\r\n",source.name,(unsigned long)source.revision);return;
    }
    if (code==7U) {open_tools(&job);return;}
    if (code!=1U) {return;}
    if (BSP_UartPrintf("[HOST_A] PANEL CHECKS REQUEST; request=AUTO_CHECKS, read-only\r\n")!=HAL_OK)
    {lv_label_set_text(s_notice,"UART ERROR / NOT STARTED");return;}
    if (!App_RuntimeSubmit('z'))
    {(void)BSP_UartPrintf("[HOST_A] PANEL CHECKS SUBMIT_REFUSED; no checks started\r\n");lv_label_set_text(s_notice,"BUSY / CHECK UART");}
}
static void create(void)
{
    lv_obj_t *screen=lv_scr_act();
    lv_style_init(&s_button_style);lv_style_init(&s_pressed_style);lv_style_init(&s_disabled_style);
    lv_style_set_bg_color(&s_button_style,lv_color_hex(0x2196F3U));lv_style_set_bg_opa(&s_button_style,LV_OPA_COVER);
    lv_style_set_text_color(&s_button_style,lv_color_hex(0xFFFFFFU));lv_style_set_radius(&s_button_style,6);
    lv_style_set_pad_all(&s_button_style,0);
    lv_style_set_bg_color(&s_pressed_style,lv_color_hex(0x1976D2U));
    lv_style_set_bg_color(&s_disabled_style,lv_color_hex(0x7FAFD1U));
    lv_obj_clear_flag(screen,LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_bg_color(screen,lv_color_hex(0x101820U),0U);
    lv_obj_set_style_text_color(screen,lv_color_hex(0xF0F3F5U),0U);
    (void)label(screen,APP_REPORT_LIST_CONST64_LABEL,0,0,240);
    s_help=button(screen,"Help / Quick guide",12,18,216,48,14U);
    s_status=label(screen,"READY\nTARGET_B 0.6.0",8,68,224);
    lv_obj_set_height(s_status,32);lv_label_set_long_mode(s_status,LV_LABEL_LONG_DOT);
    s_bar=lv_bar_create(screen);lv_obj_set_pos(s_bar,16,104);lv_obj_set_size(s_bar,208,6);lv_bar_set_range(s_bar,0,100);
    s_details=label(screen,"0 / 0",8,112,224);
    lv_obj_set_height(s_details,16);lv_label_set_long_mode(s_details,LV_LABEL_LONG_DOT);
    s_verify=button(screen,"Run checks",12,132,216,40,1U);
    s_tf_verify=button(screen,"TF / Reports",12,176,216,40,7U);
    s_deploy=button(screen,"Deploy TF -> B",12,220,216,40,2U);
    s_notice=label(screen,"Touch ready",0,264,240);
    s_modal=lv_obj_create(screen);lv_obj_set_size(s_modal,224,178);lv_obj_set_pos(s_modal,8,70);
    lv_obj_clear_flag(s_modal,LV_OBJ_FLAG_SCROLLABLE);lv_obj_set_style_pad_all(s_modal,4,0);
    lv_obj_set_style_bg_color(s_modal,lv_color_hex(0x203447U),0);
    lv_obj_set_style_text_color(s_modal,lv_color_hex(0xF0F3F5U),0);
    (void)label(s_modal,"Program B from TF?",0,8,212);
    (void)label(s_modal,"TARGET.BIN 21692B\nFixed B reference only\nSectors 0 / 1",0,43,212);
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
    /* Help and file browsing are mutually exclusive: share their window. */
    s_files_modal=s_help_modal;s_files_title=s_help_title;s_files_info=s_help_body;
    s_files_rows[0]=button(s_files_modal,"-",4,36,200,40,50U);
    s_files_rows[1]=button(s_files_modal,"-",4,82,200,40,51U);
    s_files_next=button(s_files_modal,"Next page",4,138,200,32,42U);close_files();
}
void App_PanelStart(void)
{
    uint8_t id=0U;
    if (s_flushing) {return;}
    s_static_test=0U;
    if (s_created) {close_confirm();close_help();close_files();close_tools();close_history();close_save();s_reports_open=s_reports_return=0U;}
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
            title=job->command=='y' ? "REPORT LIST OK" : job->command=='e' ? "REPORT READ OK" : job->command=='o' ? "REPORT SAVED" : job->command=='z' ? "CHECKS PASS" : job->command=='n' ? "TF FILE LIST" : job->command=='t' ? "TF FILE OK" : job->command=='v' ? "B IMAGE OK" : job->command=='q' ? "B RECOVERY OK" : "B DEPLOY OK";
            detail=job->command=='y' ? "Directory / no B test" : job->command=='e' ? "Saved history only" : job->command=='o' ? "Read-back verified" : job->command=='z' ? "TF + B verified" : job->command=='n' ? "Read-only information" : (job->command=='t' || job->command=='v') ? "Image verified" : "B boot verified";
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
        else if (feedback->source=='H') {title="REPORT READ FAILED";detail="Check TF / UART";}
        else if (feedback->source=='R') {title="REPORT SAVE FAILED";detail="Check TF / UART";}
        else if (feedback->source=='D') {title="B DEPLOY FAILED";detail="Check B / UART";}
        else if (feedback->source=='V') {title="B VERIFY FAILED";detail="Check B / UART";}
        else if (feedback->source=='C') {title="CHECKS STOPPED";detail="Check UART result";}
    }
    lv_label_set_text_fmt(s_status,"%s\n%s",title,detail);
}
static void guide_text(const AppUiFeedback *feedback)
{
    lv_obj_set_height(s_help_body,154);
    const JobGuard *job=&feedback->job;
    const char *title="Quick guide";
    const char *text="1 TF / Reports: choose tool.\n2 Use for deploy: choose.\n3 Run checks: TF then B.\n4 Deploy: confirm START.\nFixed B content only.\nRecheck file before deploy.\nChange card with power off.\nOnly A needs a TF card.";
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
    else if (job->state==JOB_DONE && feedback->source=='H' && strcmp(job->result,"LOG_FAIL"))
    {
        title=!strcmp(job->result,"PASS") ? "History read" : "History unavailable";
        text=!strcmp(job->result,"PASS") ?
            "Saved report only.\nThis did not test B.\nOld IDs belong to that run.\nUART shows saved contents.\nRun checks tests TF + B.\nBack returns to history." :
            "Check TF card and UART.\nNo report was written.\nNo B test was started.\nChange card with power off.\nBack returns to result.";
    }
    else if (job->state==JOB_DONE && !strcmp(job->result,"PASS"))
    {
        title="Check complete";
        text="PASS applies to this job.\nBIN files inspects images.\nRun checks verifies TF + B.\nDeploy replaces B firmware.\nA new job needs a new tap.\nOnly A needs a TF card.";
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
            "Check card, slot and power.\nCheck selected BIN on A.\nChange card with power off.\nBIN files inspects images.\nRun checks verifies TF + B.\nRecheck inputs before START." :
            "Check B power and wiring.\nWait until B is running.\nRetry Run checks first.\nRecheck inputs before START.\nIf blocked, keep power.\nSave the UART log if needed.";
    }
    lv_label_set_text(s_help_title,title);lv_label_set_text(s_help_body,text);
}
static void files_text(const JobGuard *job)
{
    uint32_t n,index;uint8_t list=0U,choose=0U,eligible=0U;const AppCatalogFile *entry;
    if (job->id!=s_files_job) {close_files();return;}
    App_TfCatalogSnapshot(&s_files_view);
    lv_obj_set_height(s_files_info,154);lv_obj_set_pos(s_files_next,4,138);lv_obj_set_height(s_files_next,32);
    lv_label_set_text(lv_obj_get_child(s_files_next,0U),"Next page");
    lv_label_set_text(s_files_title,"TF files / read only");
    if (job->blocks)
    {lv_label_set_text(s_files_info,"Keep A and B powered.\nBack returns to status.\nSave the UART log.\nNo new operation allowed.");}
    else if (JobGuard_Busy(job))
    {lv_label_set_text_fmt(s_files_title,"Scanning TF files");lv_label_set_text_fmt(s_files_info,"%s\n%lu / %lu\nNo target access.\nPlease wait.\nBack returns to main.",job->phase,(unsigned long)job->completed,(unsigned long)job->total);}
    else if (!s_files_view.valid || s_files_view.job_id!=s_files_job || s_files_view.result!=CAT_RESULT_PASS || s_files_view.count>APP_CATALOG_FILES)
    {lv_label_set_text_fmt(s_files_title,"TF scan failed");lv_label_set_text_fmt(s_files_info,"%s\nResult: %s\nCheck card / slot / file.\nBack returns to main.",(s_files_view.valid && s_files_view.job_id==s_files_job) ? s_files_view.stage : job->phase,job->result);}
    else if (!s_files_view.count)
    {lv_label_set_text(s_files_info,s_files_view.limited ? "Scan limit reached.\nNo BIN in scanned entries.\nUse fewer files in root.\nRead-only; card unchanged.\nFixed B reference only." : "No supported BIN files.\nUse the root directory.\nASCII 8.3 BIN names only.\nRead-only; card unchanged.\nFixed B reference only.");}
    else if (s_files_detail<s_files_view.count)
    {
        entry=&s_files_view.files[s_files_detail];lv_label_set_text(s_files_title,entry->name);
        if (entry->read_complete)
        {choose=1U;eligible=entry->fixed_match && entry->vectors_supported && entry->status==CAT_FILE_OK;
            lv_obj_set_height(s_files_info,112);lv_obj_set_pos(s_files_next,4,150);lv_obj_set_height(s_files_next,36);
            lv_label_set_text(lv_obj_get_child(s_files_next,0U),eligible ? "Use for deploy" : "Fixed reference required");
            lv_label_set_text_fmt(s_files_info,"Bytes: %lu\nCRC32: %08lX\nSP: %08lX\nReset: %08lX\nVectors: %s\nFixed B match: %s",(unsigned long)entry->bytes,(unsigned long)entry->crc,(unsigned long)entry->sp,(unsigned long)entry->reset,entry->vectors_supported ? "profile OK" : "unsupported",entry->fixed_match ? "YES" : "NO");}
        else
        {lv_label_set_text_fmt(s_files_info,"Bytes: %lu\nStatus: %s\nNot fully read / no CRC\nRead limit: 32768 bytes\nRead-only preview\nFixed B reference only",(unsigned long)entry->bytes,App_TfCatalogFileStatus(entry->status));}
    }
    else
    {list=1U;lv_label_set_text_fmt(s_files_title,"TF files: %lu%s",(unsigned long)s_files_view.count,s_files_view.limited ? " (partial)" : "");}
    for (n=0U;n<2U;++n)
    {
        index=s_files_page*2U+n;
        if (list && index<s_files_view.count)
        {lv_obj_clear_flag(s_files_rows[n],LV_OBJ_FLAG_HIDDEN);lv_label_set_text_fmt(lv_obj_get_child(s_files_rows[n],0U),"%s  %luB",s_files_view.files[index].name,(unsigned long)s_files_view.files[index].bytes);set_enabled(s_files_rows[n],1U);}
        else {lv_obj_add_flag(s_files_rows[n],LV_OBJ_FLAG_HIDDEN);set_enabled(s_files_rows[n],0U);}
    }
    if (list)
    {lv_obj_add_flag(s_files_info,LV_OBJ_FLAG_HIDDEN);lv_obj_clear_flag(s_files_next,LV_OBJ_FLAG_HIDDEN);}
    else
    {lv_obj_clear_flag(s_files_info,LV_OBJ_FLAG_HIDDEN);lv_obj_add_flag(s_files_next,LV_OBJ_FLAG_HIDDEN);}
    if (choose) {lv_obj_clear_flag(s_files_next,LV_OBJ_FLAG_HIDDEN);}
    set_enabled(s_files_next,(list && s_files_view.count>2U) || (choose && eligible));
}

static void reports_text(const JobGuard *job)
{
    uint32_t n,rank=0U,row,slot;uint8_t listed;
    if (job->id!=s_reports_owner) {s_reports_open=s_reports_return=0U;close_files();return;}
    if (job->command=='y' && !JobGuard_Busy(job)) {App_ReportListSnapshot(&s_report_list);}
    listed=!JobGuard_Busy(job) && !job->blocks && s_report_list.valid && !strcmp(s_report_list.result,"PASS") &&
        (job->command!='y' || s_report_list.job_id==job->id) && s_report_list.count;
    lv_obj_set_height(s_files_info,154);lv_obj_set_pos(s_files_next,4,138);lv_obj_set_height(s_files_next,40);
    lv_label_set_text(lv_obj_get_child(s_files_next,0U),"Next page");
    for (row=0U;row<2U;++row) {lv_obj_add_flag(s_files_rows[row],LV_OBJ_FLAG_HIDDEN);set_enabled(s_files_rows[row],0U);}
    lv_obj_add_flag(s_files_next,LV_OBJ_FLAG_HIDDEN);lv_obj_clear_flag(s_files_info,LV_OBJ_FLAG_HIDDEN);
    if (JobGuard_Busy(job))
    {lv_label_set_text(s_files_title,"Reports / please wait");lv_label_set_text(s_files_info,"Read-only job is running.\nBack keeps it running.\nNo B test or card writes.");return;}
    if (job->blocks) {lv_label_set_text(s_files_title,"Keep power");lv_label_set_text(s_files_info,"Check UART recovery.\nBack returns to status.");return;}
    if (!s_report_list.valid || strcmp(s_report_list.result,"PASS") || (job->command=='y' && s_report_list.job_id!=job->id))
    {lv_label_set_text(s_files_title,"Report scan failed");lv_label_set_text_fmt(s_files_info,"Stage: %s\nCheck TF card / UART.\nRead only / no B test.",s_report_list.valid ? s_report_list.stage : job->phase);return;}
    if (!s_report_list.count)
    {lv_label_set_text(s_files_title,"No saved reports");lv_label_set_text(s_files_info,"RPT00000..00127.TXT\nNo file created.\nBack returns to main.");return;}
    if (!listed) {return;}
    lv_label_set_text_fmt(s_files_title,"Reports %lu/%lu (%u)",(unsigned long)(s_reports_page+1U),(unsigned long)((s_report_list.count+1U)/2U),s_report_list.count);
    lv_obj_add_flag(s_files_info,LV_OBJ_FLAG_HIDDEN);
    for (n=APP_REPORT_LIST_SLOTS;n>0U;--n)
    {
        slot=n-1U;if (!(s_report_list.present[slot/8U]&(1U<<(slot%8U)))) {continue;}
        if (rank>=s_reports_page*2U && rank<s_reports_page*2U+2U)
        {
            uint8_t directory=(s_report_list.directory[slot/8U]&(1U<<(slot%8U)))!=0U;
            row=rank-s_reports_page*2U;
            lv_label_set_text_fmt(lv_obj_get_child(s_files_rows[row],0U),"RPT%05lu.TXT\n%s",(unsigned long)slot,directory ? "Directory / unavailable" : (!s_report_list.size[slot] || s_report_list.size[slot]>=APP_REPORT_CAPACITY) ? "Size invalid" : "Tap to read");
            lv_obj_clear_flag(s_files_rows[row],LV_OBJ_FLAG_HIDDEN);set_enabled(s_files_rows[row],!directory && s_report_list.size[slot]>0U && s_report_list.size[slot]<APP_REPORT_CAPACITY);
        }
        ++rank;
    }
    if (s_report_list.count>2U) {lv_obj_clear_flag(s_files_next,LV_OBJ_FLAG_HIDDEN);set_enabled(s_files_next,1U);}
}
static void history_text(const JobGuard *job)
{
    if (job->id!=s_history_id || job->command!='e') {close_history();return;}
    lv_obj_set_height(s_files_info,154);
    if (job->blocks)
    {lv_label_set_text(s_files_title,"Keep power");lv_label_set_text(s_files_info,"Save the UART log.\nBack returns to status.\nNo new operation allowed.");}
    else if (JobGuard_Busy(job))
    {lv_label_set_text(s_files_title,"Reading saved report");lv_label_set_text_fmt(s_files_info,"%s\n%lu / %lu\nRead only / no B test.\nBack keeps the read running.",job->phase,(unsigned long)job->completed,(unsigned long)job->total);}
    else
    {
        App_ReportReadSnapshot(&s_history_view);
        if (!s_history_view.valid || s_history_view.job_id!=s_history_id)
        {lv_label_set_text(s_files_title,"Report not ready");lv_label_set_text(s_files_info,"No matching result.\nCheck UART output.\nBack returns to status.");}
        else if (!strcmp(job->result,"PASS") && !strcmp(s_history_view.result,"PASS") && s_history_view.format_ok && s_history_view.read_complete)
        {
            lv_label_set_text(s_files_title,"Saved report / history");
            lv_label_set_text_fmt(s_files_info,"File: %s\nBytes: %lu\nCRC32: %08lX\nSaved result: %s\nSave ID: %lu\nCheck ID: %lu\nHistory only / no B test",
                s_history_view.path[0] ? s_history_view.path+3U : "NONE",(unsigned long)s_history_view.bytes,
                (unsigned long)s_history_view.crc,s_history_view.saved_result,(unsigned long)s_history_view.save_id,(unsigned long)s_history_view.check_id);
        }
        else
        {lv_label_set_text(s_files_title,"Report read failed");lv_label_set_text_fmt(s_files_info,"Stage: %s\nResult: %s\nCheck TF card / UART.\nNo new B test.\nBack returns to status.",s_history_view.stage,job->result);}
    }
}

static void save_text(const JobGuard *job)
{
    if (job->id!=s_save_job || job->command!='o') {close_save();return;}
    lv_obj_set_height(s_files_info,154);
    if (job->blocks)
    {lv_label_set_text(s_files_title,"Keep power");lv_label_set_text(s_files_info,"Save the UART log.\nBack returns to status.\nNo new operation allowed.");}
    else if (JobGuard_Busy(job))
    {lv_label_set_text(s_files_title,"Saving checks report");lv_label_set_text_fmt(s_files_info,"%s\n%lu / %lu\nOne new file on A TF.\nNo B programming.\nBack keeps save running.",job->phase,(unsigned long)job->completed,(unsigned long)job->total);}
    else
    {
        App_ReportSnapshot(&s_saved_view);
        if (!s_saved_view.valid || s_saved_view.job_id!=s_save_job || s_saved_view.check_job_id!=s_save_view.job_id)
        {lv_label_set_text(s_files_title,"Save result not ready");lv_label_set_text(s_files_info,"No matching result.\nCheck UART output.\nBack returns to status.");}
        else if (!strcmp(job->result,"PASS") && !strcmp(s_saved_view.result,"PASS") && s_saved_view.verified && s_saved_view.published)
        {
            lv_label_set_text(s_files_title,"Report saved / verified");
            lv_label_set_text_fmt(s_files_info,"File: %s\nBytes: %lu\nCRC32: %08lX\nSave ID: %lu\nCheck ID: %lu\nCheck result: %s\nRead-back verified\nNo B programming",
                s_saved_view.path[0] ? s_saved_view.path+3U : "NONE",(unsigned long)s_saved_view.bytes,(unsigned long)s_saved_view.crc,
                (unsigned long)s_saved_view.job_id,(unsigned long)s_saved_view.check_job_id,s_save_view.result);
        }
        else
        {lv_label_set_text(s_files_title,"Report save failed");lv_label_set_text_fmt(s_files_info,"Stage: %s\nResult: %s\n%s\nCheck UART before retry.\nNo B programming.\nBack returns to status.",
            s_saved_view.stage,job->result,s_saved_view.published ? "Final file may exist." : s_saved_view.temp_may_remain ? "Temp file may remain." : "No report published.");}
    }
}
void App_PanelPoll(void)
{
    AppUiFeedback feedback;JobGuard job;AppTfSource source;uint32_t percent;const char *stage;
    if (s_static_test) {return;}
    if (!s_created) {return;}
    complete_flush(&s_driver);
    if (!s_active) {return;}
    if ((uint32_t)(HAL_GetTick()-s_last_render)>=200U)
    {
        s_last_render=HAL_GetTick();App_RuntimeUiSnapshot(&feedback);App_RuntimeSelectedSnapshot(&source);job=feedback.job;
        if (s_tools_open && (job.id!=s_tools_id || JobGuard_Busy(&job) || job.blocks)) {close_tools();}
        if (s_reports_open) {reports_text(&job);}
        if (s_history_open) {history_text(&job);}
        if (s_save_open) {save_text(&job);}
        if (s_files_open) {files_text(&job);}
        result_text(&feedback);
        stage=job.state==JOB_DONE && feedback.stage[0] ? feedback.stage : job.phase;
        lv_label_set_text_fmt(s_details,"%s %lu/%lu",stage,(unsigned long)job.completed,(unsigned long)job.total);
        percent=job.total!=0U ? (uint32_t)(((uint64_t)job.completed*100U)/job.total) : 0U;
        lv_bar_set_value(s_bar,(int32_t)percent,LV_ANIM_OFF);
        if (s_confirm_open && (JobGuard_Busy(&job) || job.blocks!=0U || job.id!=s_confirm_id || (!s_confirm_save && source.revision!=s_confirm_revision))) {close_confirm();}
        set_enabled(s_verify,s_touch_ready && !JobGuard_Busy(&job) && job.blocks==0U && !s_confirm_open && !s_help_open && !s_files_open && !s_tools_open && !s_history_open && !s_save_open && !s_reports_open);
        set_enabled(s_tf_verify,s_touch_ready && !JobGuard_Busy(&job) && job.blocks==0U && !s_confirm_open && !s_help_open && !s_files_open && !s_tools_open && !s_history_open && !s_save_open && !s_reports_open);
        set_enabled(s_deploy,s_touch_ready && !JobGuard_Busy(&job) && job.blocks==0U && !s_confirm_open && !s_help_open && !s_files_open && !s_tools_open && !s_history_open && !s_save_open && !s_reports_open);
        set_enabled(s_confirm,s_touch_ready && s_confirm_open && !JobGuard_Busy(&job) && job.blocks==0U && job.id==s_confirm_id);
        set_enabled(s_cancel,s_touch_ready && s_confirm_open);
        set_enabled(s_help,s_touch_ready && !s_help_open && !s_files_open && !s_tools_open && !s_history_open && !s_save_open && !s_reports_open);set_enabled(s_help_back,s_touch_ready && (s_help_open || s_files_open || s_tools_open || s_history_open || s_save_open || s_reports_open));
        if (s_help_open) {guide_text(&feedback);}
        if (source.manual && !JobGuard_Busy(&job) && !job.blocks && !s_confirm_open)
        {lv_label_set_text_fmt(s_notice,"File: %s",source.name);}
        else {lv_label_set_text(s_notice,job.blocks==JOB_BLOCK_DEPLOY ? "Keep power / open Help" : job.blocks!=0U ? "Blocked / check UART" : s_confirm_open ? "Confirm or Cancel" : !s_touch_ready ? "Touch unavailable / UART" : JobGuard_Busy(&job) ? "Working / please wait" : job.state==JOB_DONE && feedback.source=='T' && strcmp(job.result,"PASS") ? "Check card / slot / power" : job.state==JOB_DONE && strcmp(job.result,"PASS") ? "Read checks available" : "Help: steps and recovery");}
    }
    (void)lv_timer_handler();
}
uint8_t App_PanelReady(void) {return s_active;}
uint8_t App_PanelTouchReady(void) {return s_touch_ready;}
#if defined(ATE_NATIVE_PANEL_TEST)
void *App_PanelTestObject(uint32_t index)
{
    return index==1U ? s_verify : index==2U ? s_deploy : index==4U ? s_confirm : index==5U ? s_cancel : index==6U ? s_modal : index==7U ? s_tf_verify : index==11U ? s_notice : index==12U ? s_details : index==13U ? s_status : index==14U ? s_help : index==15U ? s_help_back : index==16U ? s_help_modal : index==17U ? s_help_body : index==18U ? s_help_title : index==19U ? s_bar : index==20U ? s_files_modal : index==21U ? s_help_back : index==23U ? s_files_next : index==24U ? s_files_info : index==25U ? s_files_title : index>=26U && index<=27U ? s_files_rows[index-26U] : NULL;
}
uint8_t App_PanelTestSaveOpen(void) {return s_save_open;}
uint8_t App_PanelTestSaveConfirm(void) {return s_confirm_save;}
uint8_t App_PanelTestToolsOpen(void) {return s_tools_open;}
uint8_t App_PanelTestHistoryOpen(void) {return s_history_open;}
void App_PanelTestAction(uint32_t code)
{
    lv_event_t data={0};data.user_data=(void *)(uintptr_t)code;event(&data);
}
#endif
