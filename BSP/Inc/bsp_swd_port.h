#ifndef BSP_SWD_PORT_H
#define BSP_SWD_PORT_H

#include <stdint.h>

/* GPIO只归本层管理；SWDIO换向必须在SWCLK低电平时完成。 */
void BSP_SwdPortInit(void);
void BSP_SwdPortOpen(void);
void BSP_SwdPortClose(void);
void BSP_SwdPortClock(uint8_t high);
void BSP_SwdPortData(uint8_t high);
uint8_t BSP_SwdPortRead(void);
void BSP_SwdPortDirection(uint8_t output);
void BSP_SwdPortDelay(void);
uint32_t BSP_SwdPortDelayLoops(void);
uint8_t BSP_SwdPortSetDelayLoops(uint32_t loops);
void BSP_SwdPortReset(uint8_t asserted);
uint32_t BSP_SwdPortNowMs(void);
void BSP_SwdPortSleepMs(uint32_t ms);

#endif
