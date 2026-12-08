#ifndef APP_CHECKS_CONST64_PROFILE_H
#define APP_CHECKS_CONST64_PROFILE_H
#if !defined(ATE_CHECKS_CONST64_CONTROL) || ATE_CHECKS_CONST64_CONTROL != 1
#error "CHECKS CONST64 requires its isolated control target."
#endif
#include "app_selected_const64_profile.h"
#define APP_CHECKS_CONST64_VERSION ATE_FIRMWARE_VERSION "-CHECK-C64"
#define APP_CHECKS_CONST64_LABEL "ATE " ATE_FIRMWARE_VERSION " CHECK"
static inline uint8_t App_ChecksCommandAllowed(uint8_t command)
{return command=='z' || App_CatalogConst64CommandAllowed(command);}
#endif
