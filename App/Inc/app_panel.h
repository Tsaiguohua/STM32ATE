#ifndef APP_PANEL_H
#define APP_PANEL_H
#include <stdint.h>
void App_PanelStart(void);
void App_PanelColorTest(void);
void App_PanelPoll(void);
uint8_t App_PanelReady(void);
uint8_t App_PanelTouchReady(void);
#if defined(ATE_NATIVE_PANEL_TEST)
void *App_PanelTestObject(uint32_t index);
#endif
#endif
