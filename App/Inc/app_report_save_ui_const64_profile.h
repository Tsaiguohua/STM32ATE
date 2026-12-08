#ifndef APP_REPORT_SAVE_UI_CONST64_PROFILE_H
#define APP_REPORT_SAVE_UI_CONST64_PROFILE_H
#if !defined(ATE_REPORT_SAVE_UI_CONST64_CONTROL) || ATE_REPORT_SAVE_UI_CONST64_CONTROL != 1
#error "REPORT SAVE UI CONST64 requires its isolated control target."
#endif
#include "app_report_tools_ui_const64_profile.h"
#define APP_REPORT_SAVE_UI_CONST64_VERSION ATE_FIRMWARE_VERSION "-RSAVE-C64"
#define APP_REPORT_SAVE_UI_CONST64_LABEL "ATE " ATE_FIRMWARE_VERSION " RSAVE"
static inline uint8_t App_ReportSaveUiCommandAllowed(uint8_t command)
{return App_ReportToolsUiCommandAllowed(command);}
#endif
