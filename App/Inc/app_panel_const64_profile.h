#ifndef APP_PANEL_CONST64_PROFILE_H
#define APP_PANEL_CONST64_PROFILE_H
#include "ate_config.h"
#include <stdint.h>

#if !defined(ATE_PANEL_CONST64_CONTROL) || ATE_PANEL_CONST64_CONTROL != 1
#error "PANEL CONST64 requires its isolated control target."
#endif
#if ATE_BOARD_ROLE != ATE_ROLE_HOST_A || !defined(ATE_HOST_RTOS) || !ATE_HOST_SWD_DIAGNOSTIC_ONLY
#error "PANEL CONST64 must be read-only HOST_A with RTOS."
#endif
#if !defined(ATE_LONGREAD_CONST64) || ATE_LONGREAD_CONST64 != 1 || ATE_SWD_DELAY_LOOPS != 64U
#error "PANEL CONST64 requires the fixed 64 port profile."
#endif

#define APP_PANEL_CONST64_VERSION ATE_FIRMWARE_VERSION "-PANEL-C64"

static inline uint8_t App_PanelConst64CommandAllowed(uint8_t command)
{
    return command=='h' || command=='v' || command=='j' || command=='p' || command=='i' ||
           command=='u' || command=='?' || command=='\r' || command=='\n';
}
#endif
