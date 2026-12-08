#ifndef APP_TF_PREPARE_H
#define APP_TF_PREPARE_H
#include <stdint.h>
#define APP_TF_TEMP_SLOTS 32U
uint8_t App_TfPrepareRun(void);
const char *App_TfPrepareResult(void);
#endif
