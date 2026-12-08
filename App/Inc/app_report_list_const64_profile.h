#ifndef APP_REPORT_LIST_CONST64_PROFILE_H
#define APP_REPORT_LIST_CONST64_PROFILE_H
#if !defined(ATE_REPORT_LIST_CONST64_CONTROL) || ATE_REPORT_LIST_CONST64_CONTROL != 1
#error "REPORT LIST CONST64 requires its isolated control target."
#endif
#include "app_report_save_ui_const64_profile.h"
#define APP_REPORT_LIST_CONST64_VERSION "0.12.2-RLIST-C64"
#define APP_REPORT_LIST_CONST64_LABEL "ATE 0.12.2 RLIST"
static inline uint8_t App_ReportListCommandAllowed(uint8_t command)
{return command=='y' || App_ReportSaveUiCommandAllowed(command);}
#endif
