#ifndef APP_DEPLOY_H
#define APP_DEPLOY_H
#include "swd_host.h"
typedef enum { DEPLOY_NOT_RUN=0,DEPLOY_PASS,DEPLOY_FAILED,DEPLOY_REFUSED,
               DEPLOY_RECOVERY_REQUIRED,DEPLOY_RECOVERED,DEPLOY_LOG_FAILED } DeployResult;
typedef struct
{
    DeployResult result;
    SwdStatus status;
    const char *stage;
    uint32_t pending,committed,image_verified,neighbour_verified,ram_restored,controller_restored;
    uint32_t reset_seen,boot_ready,source_crc,final_crc,neighbour_crc_before,neighbour_crc_after;
    uint32_t bytes_programmed,erase_calls,program_calls,attempts;
    uint32_t ram_crc_before,ram_crc_after,counter_before,counter_after,elapsed_ms,log_failed;
    uint32_t source_tf,image_crc;
} DeployReport;
DeployResult App_DeployRun(void);
/* Caller owns the validated, immutable RAM snapshot until pending recovery ends. */
DeployResult App_DeployRunTf(const uint8_t *image,uint32_t bytes);
DeployResult App_DeployRecover(void);
uint8_t App_DeployPending(void);
void App_DeployGetReport(DeployReport *report);
/* Immutable built-in payload; does not connect to or modify TARGET_B. */
const uint8_t *App_DeployFixedImage(uint32_t *bytes);
#endif
