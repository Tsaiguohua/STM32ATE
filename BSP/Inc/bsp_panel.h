#ifndef BSP_PANEL_H
#define BSP_PANEL_H
#include "stm32f4xx_hal.h"
#define BSP_PANEL_WIDTH 240U
#define BSP_PANEL_HEIGHT 280U
#define BSP_PANEL_Y_OFFSET 20U
#define BSP_PANEL_LINES 10U
#define BSP_PANEL_DMA_TIMEOUT_MS 200U
#define BSP_PANEL_FAULT_API 1
#define BSP_PANEL_CLOCK_API 1
#define BSP_PANEL_STATIC_API 1
typedef enum {
    BSP_PANEL_FAULT_NONE=0, BSP_PANEL_FAULT_COMMAND=1,
    BSP_PANEL_FAULT_DMA_START=2, BSP_PANEL_FAULT_DMA_ERROR=3,
    BSP_PANEL_FAULT_DMA_TIMEOUT=4, BSP_PANEL_FAULT_AREA=5
} BspPanelFault;
uint32_t BSP_PanelFaultCode(void);
/* Configured SPI clock, not a measurement at the display connector. */
uint32_t BSP_PanelSpiClockHz(void);
HAL_StatusTypeDef BSP_PanelColorTest(uint32_t *rows_sent);
HAL_StatusTypeDef BSP_PanelInit(void);
HAL_StatusTypeDef BSP_PanelFlush(uint16_t x1,uint16_t y1,uint16_t x2,uint16_t y2,const uint16_t *pixels);
/* 0=DMA pending, 1=completed, -1=error/timeout; task context only. */
int BSP_PanelPoll(void);
void BSP_PanelDmaIRQ(void);
#endif
