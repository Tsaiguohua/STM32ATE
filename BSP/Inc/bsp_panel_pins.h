#ifndef BSP_PANEL_PINS_H
#define BSP_PANEL_PINS_H
#include "stm32f4xx_hal.h"
/* Original watch drivers/board.c HAL_SPI_MspInit, drivers/board.h i2c2.
 * These are NOT the core board's PB3/PB5 NOR wiring. */
#define BSP_LCD_SPI_GPIO GPIOA
#define BSP_LCD_SPI_PINS (GPIO_PIN_5|GPIO_PIN_7)
#define BSP_LCD_SPI_POLARITY SPI_POLARITY_HIGH
#define BSP_LCD_SPI_PHASE SPI_PHASE_2EDGE
#define BSP_TOUCH_SCL_PIN GPIO_PIN_1
#define BSP_TOUCH_SDA_PIN GPIO_PIN_4
#endif
