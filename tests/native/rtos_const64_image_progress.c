#include "app_host_runtime.h"
#include <assert.h>
#include <string.h>

/* 镜像模型启用真实RTOS编译分支，仅进度发布边界用桩；内核另有模型。 */
void App_RuntimeProgress(const char *phase,uint32_t completed,uint32_t total)
{
    assert(phase!=NULL && !strcmp(phase,"IMAGE_VERIFY"));
    assert(total==21692U && completed>0U && completed<=total);
    assert(completed%256U==0U || completed==total);
}
