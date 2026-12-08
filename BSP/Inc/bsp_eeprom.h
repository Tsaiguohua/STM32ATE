#ifndef BSP_EEPROM_H
#define BSP_EEPROM_H

#include "stm32f4xx_hal.h"

/* 板载 24C02：A0/A1/A2 接地，7 位地址 0x50，256 字节空间。 */
#define BSP_EEPROM_ADDRESS_7BIT     0x50U
#define BSP_EEPROM_CAPACITY_BYTES   256U
#define BSP_EEPROM_PAGE_BYTES       8U
#define BSP_EEPROM_TEST_ADDRESS     0xE0U
#define BSP_EEPROM_TEST_BYTES       8U

HAL_StatusTypeDef BSP_EepromInit(void);
HAL_StatusTypeDef BSP_EepromCheckReady(void);
HAL_StatusTypeDef BSP_EepromRead(uint16_t address, uint8_t *data, uint16_t length);
/* 本轮唯一写接口：拒绝 E0～E7 之外的地址，不提供全片写入入口。 */
HAL_StatusTypeDef BSP_EepromWriteTestArea(uint16_t address, const uint8_t *data, uint16_t length);
uint32_t BSP_EepromGetError(void);

#endif
