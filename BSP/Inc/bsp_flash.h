#ifndef BSP_FLASH_H
#define BSP_FLASH_H

#include "stm32f4xx_hal.h"

typedef struct
{
    uint8_t manufacturer;
    uint8_t memory_type;
    uint8_t capacity;
} BspFlashJedecId;

HAL_StatusTypeDef BSP_FlashInit(void);
/* 仅发送 0x9F；HAL_OK 表示传输完成，器件识别由应用层判断。 */
HAL_StatusTypeDef BSP_FlashReadJedecId(BspFlashJedecId *id);
uint32_t BSP_FlashGetClockHz(void);
uint32_t BSP_FlashGetError(void);

#endif
