#ifndef APP_CATALOG_CONST64_PROFILE_H
#define APP_CATALOG_CONST64_PROFILE_H
#if !defined(ATE_CATALOG_CONST64_CONTROL) || ATE_CATALOG_CONST64_CONTROL != 1
#error "CATALOG CONST64 requires its isolated control target."
#endif
#include "app_big_help_const64_profile.h"
#define APP_CATALOG_CONST64_VERSION ATE_FIRMWARE_VERSION "-FILES-C64"
#define APP_CATALOG_CONST64_LABEL "ATE " ATE_FIRMWARE_VERSION " FILES"
static inline uint8_t App_CatalogConst64CommandAllowed(uint8_t command)
{return command=='n' || App_StatusConst64CommandAllowed(command);}
#endif
