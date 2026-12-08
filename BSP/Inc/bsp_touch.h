#ifndef BSP_TOUCH_H
#define BSP_TOUCH_H
#include <stdint.h>
typedef struct {uint16_t x,y;uint8_t pressed;} BspTouchPoint;
uint8_t BSP_TouchInit(uint8_t *chip_id);
uint8_t BSP_TouchRead(BspTouchPoint *point);
void BSP_TouchIRQ(void);
#endif
