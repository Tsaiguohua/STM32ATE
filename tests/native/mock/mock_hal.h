#ifndef MOCK_HAL_CONTROL_H
#define MOCK_HAL_CONTROL_H

#include "stm32f4xx_hal.h"

void Mock_InjectRx(uint32_t status, uint8_t byte);
void Mock_InjectCrLfDuringNextTx(void);

#endif
