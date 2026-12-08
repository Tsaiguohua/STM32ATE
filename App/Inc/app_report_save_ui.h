#ifndef APP_REPORT_SAVE_UI_H
#define APP_REPORT_SAVE_UI_H
#include <stdint.h>
/* Bind the confirmation's current job and last completed checks before enqueue. */
uint8_t App_RuntimeSubmitReportSave(uint32_t view_job,uint32_t check_job);
#endif
