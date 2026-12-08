#ifndef APP_REPORT_READ_H
#define APP_REPORT_READ_H
#include <stdint.h>
typedef struct {
    uint32_t job_id,slot,bytes,crc,save_id,check_id,image_bytes,image_crc,elapsed_ms,sd_error;
    uint8_t valid,read_complete,format_ok,fatfs,close;
    char path[20],saved_result[16],saved_firmware[32],result[16],stage[24];
} AppReadReport;
uint8_t App_ReportReadRun(void);
const char *App_ReportReadResult(void);
void App_ReportReadSnapshot(AppReadReport *report);
void App_ReportReadPrintLast(void);
#endif
