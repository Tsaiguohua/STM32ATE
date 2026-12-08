#ifndef APP_TF_VERIFY_H
#define APP_TF_VERIFY_H
#include <stdint.h>
#define APP_TF_IMAGE_PATH "0:/TARGET.BIN"
uint8_t App_TfVerifyRun(void);
uint8_t App_TfDeployRun(void);
const char *App_TfDeployResult(void);
void App_TfPrintTrace(void);
const char *App_TfVerifyResult(void);
#endif
