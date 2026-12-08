#ifndef APP_REPORT_CONST64_PROFILE_H
#define APP_REPORT_CONST64_PROFILE_H
#if !defined(ATE_REPORT_CONST64_CONTROL) || ATE_REPORT_CONST64_CONTROL != 1
#error "REPORT CONST64 requires its isolated control target."
#endif
#include "app_checks_ui_const64_profile.h"
#define APP_REPORT_CONST64_VERSION ATE_FIRMWARE_VERSION "-REPORT-C64"
#define APP_REPORT_CONST64_LABEL "ATE " ATE_FIRMWARE_VERSION " REPORT"
static inline uint8_t App_ReportCommandAllowed(uint8_t command)
{return command=='o' || App_ChecksCommandAllowed(command);}
#endif
