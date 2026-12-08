#ifndef APP_REPORT_H
#define APP_REPORT_H
#include <stdint.h>
#define APP_REPORT_SLOTS 128U
#define APP_REPORT_CAPACITY 1024U
#define APP_REPORT_BUDGET_MS 15000U
typedef struct {
    uint32_t job_id,check_job_id,bytes,crc,elapsed_ms,sd_error;
    uint8_t valid,temp_verified,published,verified,temp_may_remain;
    uint8_t fatfs,close;
    char path[20],temp[20],result[16],stage[24];
} AppSaveReport;
uint8_t App_ReportRun(void);
const char *App_ReportResult(void);
void App_ReportSnapshot(AppSaveReport *report);
void App_ReportPrintLast(void);
#endif
