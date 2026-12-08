#ifndef APP_CHECKS_H
#define APP_CHECKS_H
#include <stdint.h>
typedef struct {
    uint32_t job_id,revision,passed,tf_ms,image_ms,elapsed_ms;
    uint32_t image_bytes,image_crc,image_complete,counter_before,counter_after;
    uint8_t valid,manual;
    char name[13],result[16],tf_result[16],image_result[16],stage[24];
} AppChecksReport;
uint8_t App_ChecksRun(void);
const char *App_ChecksResult(void);
void App_ChecksSnapshot(AppChecksReport *report);
void App_ChecksPrintLast(void);
#endif
