#ifndef APP_HOST_RUNTIME_H
#define APP_HOST_RUNTIME_H
#include "job_guard.h"
void App_RuntimeStart(void);
void App_RuntimeSnapshot(JobGuard *job);
uint8_t App_RuntimeSubmit(uint8_t command);
uint8_t App_RuntimeTakeCommand(uint8_t *command);
uint8_t App_RuntimeCommandEnter(uint8_t command);
void App_RuntimeCommandLeave(uint8_t command);
void App_RuntimeFilePollEnd(void);
void App_RuntimeProgress(const char *phase,uint32_t completed,uint32_t total);
void App_RuntimePanelRequest(void);
uint8_t App_RuntimePanelColorRequest(void);
void App_RuntimePrintStats(void);
void App_RuntimeUiYield(uint32_t ms);
uint8_t App_RuntimeLogLock(void);
void App_RuntimeLogUnlock(void);
void App_RuntimeAssert(const char *file,uint32_t line);
#endif
