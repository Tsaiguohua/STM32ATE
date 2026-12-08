#ifndef APP_STATUS_CONST64_PROFILE_H
#define APP_STATUS_CONST64_PROFILE_H
#include "ate_config.h"
#include "job_guard.h"
#include <stdint.h>

#if !defined(ATE_STATUS_CONST64_CONTROL) || ATE_STATUS_CONST64_CONTROL != 1
#error "STATUS CONST64 requires its isolated control target."
#endif
#if ATE_BOARD_ROLE != ATE_ROLE_HOST_A || !defined(ATE_HOST_RTOS) || ATE_HOST_SWD_DIAGNOSTIC_ONLY != 0
#error "STATUS CONST64 must be HOST_A with RTOS and guarded-deploy mode."
#endif
#if !defined(ATE_LONGREAD_CONST64) || ATE_LONGREAD_CONST64 != 1 || ATE_SWD_DELAY_LOOPS != 64U
#error "STATUS CONST64 requires the fixed 64 port profile."
#endif

#define APP_STATUS_CONST64_VERSION ATE_FIRMWARE_VERSION "-STATUS-C64"
#define APP_UI_STAGE_BYTES 24U
typedef struct {
    JobGuard job;
    uint8_t source; /* T: TF input, V: B image verification, D: B deployment. */
    char stage[APP_UI_STAGE_BYTES];
} AppUiFeedback;
void App_RuntimeResultHint(uint8_t source,const char *stage);
void App_RuntimeUiSnapshot(AppUiFeedback *feedback);

static inline uint8_t App_StatusConst64CommandAllowed(uint8_t command)
{
    return command=='h' || command=='v' || command=='t' || command=='f' || command=='q' ||
           command=='j' || command=='p' || command=='i' || command=='u' || command=='?' ||
           command=='\r' || command=='\n';
}
#endif
