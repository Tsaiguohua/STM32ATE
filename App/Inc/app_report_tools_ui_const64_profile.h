#ifndef APP_REPORT_TOOLS_UI_CONST64_PROFILE_H
#define APP_REPORT_TOOLS_UI_CONST64_PROFILE_H
#if !defined(ATE_REPORT_TOOLS_UI_CONST64_CONTROL) || ATE_REPORT_TOOLS_UI_CONST64_CONTROL != 1
#error "REPORT TOOLS UI CONST64 requires its isolated control target."
#endif
#include "app_report_view_const64_profile.h"
#define APP_REPORT_TOOLS_UI_CONST64_VERSION ATE_FIRMWARE_VERSION "-RUI-C64"
#define APP_REPORT_TOOLS_UI_CONST64_LABEL "ATE " ATE_FIRMWARE_VERSION " RUI"
static inline uint8_t App_ReportToolsUiCommandAllowed(uint8_t command)
{return App_ReportViewCommandAllowed(command);}
#endif
