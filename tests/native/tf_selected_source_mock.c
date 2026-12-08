#include "app_selected_const64_profile.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Configuration boundary only. FatFs, loader, deployment and SWD core are real. */
void App_RuntimeSelectedSnapshot(AppTfSource *source)
{
    const char *name=getenv("ATE_SELECTED_NAME");assert(name && strlen(name)<sizeof(source->name));
    memset(source,0,sizeof(*source));snprintf(source->name,sizeof(source->name),"%s",name);
    source->revision=2U;source->manual=1U;
}
void App_RuntimeResultHint(uint8_t source,const char *stage)
{assert((source=='T' || source=='D') && stage);}
