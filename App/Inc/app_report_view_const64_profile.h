#ifndef APP_REPORT_VIEW_CONST64_PROFILE_H
#define APP_REPORT_VIEW_CONST64_PROFILE_H
#if !defined(ATE_REPORT_VIEW_CONST64_CONTROL) || ATE_REPORT_VIEW_CONST64_CONTROL != 1
#error "REPORT VIEW CONST64 requires its isolated control target."
#endif
#include "app_report_const64_profile.h"
#define APP_REPORT_VIEW_CONST64_VERSION ATE_FIRMWARE_VERSION "-RVIEW-C64"
#define APP_REPORT_VIEW_CONST64_LABEL "ATE " ATE_FIRMWARE_VERSION " RVIEW"
static inline uint8_t App_ReportViewCommandAllowed(uint8_t command)
{return command=='e' || App_ReportCommandAllowed(command);}
#endif
