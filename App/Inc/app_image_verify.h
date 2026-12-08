#ifndef APP_IMAGE_VERIFY_H
#define APP_IMAGE_VERIFY_H
#include "swd_host.h"

typedef enum
{
    IMAGE_VERIFY_NOT_RUN = 0,
    IMAGE_VERIFY_PASS,
    IMAGE_VERIFY_FAILED,
    IMAGE_VERIFY_REFUSED,
    IMAGE_VERIFY_LOG_FAILED
} ImageVerifyResult;

typedef struct
{
    ImageVerifyResult result;
    SwdStatus status;
    const char *stage;
    uint32_t bytes_verified;
    uint32_t crc_actual;
    uint32_t crc_complete;
    uint32_t initial_sp;
    uint32_t reset_vector;
    uint32_t counter_before;
    uint32_t counter_after;
    uint32_t progress_seen;
    uint32_t log_failed;
    uint32_t elapsed_ms;
} ImageVerifyReport;

ImageVerifyResult App_ImageVerifyRun(void);
ImageVerifyResult App_ImageVerifySlowRun(void);
void App_ImageVerifyGetReport(ImageVerifyReport *report);
#endif
