#ifndef APP_REPORT_LIST_H
#define APP_REPORT_LIST_H
#include <stdint.h>
#define APP_REPORT_LIST_SLOTS 128U
/* Size 1024 means too large; directories have a separate bitmap. */
typedef struct {
    uint32_t job_id,elapsed_ms,sd_error;
    uint16_t count,size[APP_REPORT_LIST_SLOTS];
    uint8_t present[16],directory[16],valid,fatfs;
    char result[16],stage[24];
} AppReportList;
uint8_t App_ReportListRun(void);
const char *App_ReportListResult(void);
void App_ReportListSnapshot(AppReportList *report);
void App_ReportListPrintLast(void);
uint8_t App_RuntimeSubmitReportRead(uint32_t view_job,uint32_t catalog_job,uint32_t slot);
uint8_t App_RuntimeReportSelection(uint32_t *slot,uint32_t *bytes);
#endif
