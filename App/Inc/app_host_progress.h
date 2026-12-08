#ifndef APP_HOST_PROGRESS_H
#define APP_HOST_PROGRESS_H
#if defined(ATE_HOST_RTOS)
#include "app_host_runtime.h"
#define APP_HOST_PROGRESS(phase,done,total) App_RuntimeProgress(phase,done,total)
#else
#define APP_HOST_PROGRESS(phase,done,total) ((void)0U)
#endif
#endif
