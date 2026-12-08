#ifndef APP_RTOS_CONST64_PROFILE_H
#define APP_RTOS_CONST64_PROFILE_H
#include "ate_config.h"
#include <stdint.h>

#if !defined(ATE_RTOS_CONST64_CONTROL) || ATE_RTOS_CONST64_CONTROL != 1
#error "RTOS CONST64 requires its isolated control target."
#endif
#if ATE_BOARD_ROLE != ATE_ROLE_HOST_A || !defined(ATE_HOST_RTOS) || !ATE_HOST_SWD_DIAGNOSTIC_ONLY
#error "RTOS CONST64 must be read-only HOST_A with RTOS."
#endif
#if !defined(ATE_LONGREAD_CONST64) || ATE_LONGREAD_CONST64 != 1 || ATE_SWD_DELAY_LOOPS != 64U
#error "RTOS CONST64 requires the fixed 64 port profile."
#endif

static uint8_t App_RtosConst64CommandAllowed(uint8_t command)
{
    return command=='v' || command=='j' || command=='p' || command=='i' ||
           command=='u' || command=='?' || command=='\r' || command=='\n';
}
#endif
