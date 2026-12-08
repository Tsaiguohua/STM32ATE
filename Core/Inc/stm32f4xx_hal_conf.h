#ifndef STM32F4XX_HAL_CONF_H
#define STM32F4XX_HAL_CONF_H

#include "ate_config.h"

/* 主机保留基础外设；目标板启用板载存储器使用的 SPI/I2C。 */
#define HAL_MODULE_ENABLED
#define HAL_RCC_MODULE_ENABLED
#define HAL_GPIO_MODULE_ENABLED
#define HAL_CORTEX_MODULE_ENABLED
#define HAL_FLASH_MODULE_ENABLED
#define HAL_PWR_MODULE_ENABLED
#define HAL_UART_MODULE_ENABLED
#define HAL_DMA_MODULE_ENABLED
#if ATE_BOARD_ROLE == ATE_ROLE_HOST_A
#define HAL_SD_MODULE_ENABLED
#endif
#if ATE_BOARD_ROLE == ATE_ROLE_TARGET_B || defined(ATE_HOST_RTOS)
#define HAL_SPI_MODULE_ENABLED
#endif
#if ATE_BOARD_ROLE == ATE_ROLE_TARGET_B
#define HAL_I2C_MODULE_ENABLED
#endif

#ifndef HSE_VALUE
#define HSE_VALUE                  8000000U
#endif
#define HSE_STARTUP_TIMEOUT        100U
#define HSI_VALUE                  16000000U
#define LSI_VALUE                  32000U
#define LSE_VALUE                  32768U
#define LSE_STARTUP_TIMEOUT        5000U
#define EXTERNAL_CLOCK_VALUE       12288000U
#define VDD_VALUE                  3300U
#define TICK_INT_PRIORITY          15U
#define USE_RTOS                   0U
#define PREFETCH_ENABLE            1U
#define INSTRUCTION_CACHE_ENABLE   1U
#define DATA_CACHE_ENABLE          1U
#define USE_SPI_CRC                0U

#include "stm32f4xx_hal_rcc.h"
#include "stm32f4xx_hal_gpio.h"
#include "stm32f4xx_hal_cortex.h"
#include "stm32f4xx_hal_flash.h"
#include "stm32f4xx_hal_pwr.h"
#include "stm32f4xx_hal_dma.h"
#include "stm32f4xx_hal_uart.h"
#ifdef HAL_SD_MODULE_ENABLED
#include "stm32f4xx_hal_sd.h"
#endif
#ifdef HAL_SPI_MODULE_ENABLED
#include "stm32f4xx_hal_spi.h"
#endif
#ifdef HAL_I2C_MODULE_ENABLED
#include "stm32f4xx_hal_i2c.h"
#endif

#define assert_param(expr) ((void)0U)

#endif
