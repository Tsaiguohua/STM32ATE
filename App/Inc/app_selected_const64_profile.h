#ifndef APP_SELECTED_CONST64_PROFILE_H
#define APP_SELECTED_CONST64_PROFILE_H
#if !defined(ATE_SELECTED_CONST64_CONTROL) || ATE_SELECTED_CONST64_CONTROL != 1
#error "SELECTED CONST64 requires its isolated control target."
#endif
#include <stddef.h>
#include "app_catalog_const64_profile.h"
#define APP_SELECTED_CONST64_VERSION ATE_FIRMWARE_VERSION "-SELECT-C64"
#define APP_SELECTED_CONST64_LABEL "ATE " ATE_FIRMWARE_VERSION " SELECT"

typedef struct {
    char name[13];
    uint32_t revision;
    uint8_t manual;
} AppTfSource;
void App_RuntimeSelectedSnapshot(AppTfSource *source);
uint8_t App_RuntimeSelectFile(uint32_t catalog_job,uint32_t index);
uint8_t App_RuntimeSubmitSelectedDeploy(uint32_t revision);
/* Root-only ASCII SFN. The loader independently revalidates all file bytes. */
static inline uint8_t App_SelectedFileNameValid(const char *name)
{
    uint32_t n=0U,dot=0U;uint8_t c;
    if (name==NULL) {return 0U;}
    while (n<13U && name[n])
    {
        c=(uint8_t)name[n];if (c>='a' && c<='z') {c=(uint8_t)(c-'a'+'A');}
        if (c=='.') {if (dot || n==0U || n>8U) {return 0U;}dot=n;}
        else if (!((c>='A' && c<='Z') || (c>='0' && c<='9') || c=='_' || c=='-' || c=='$' || c=='~')) {return 0U;}
        ++n;
    }
    return n<13U && dot!=0U && n==dot+4U &&
        (name[dot+1U]=='B' || name[dot+1U]=='b') && (name[dot+2U]=='I' || name[dot+2U]=='i') && (name[dot+3U]=='N' || name[dot+3U]=='n');
}
#endif
