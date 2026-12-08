#ifndef UI_TEST_HAL_H
#define UI_TEST_HAL_H
#include <stdint.h>
#include <stddef.h>
typedef enum {HAL_OK=0,HAL_ERROR=1,HAL_BUSY=2,HAL_TIMEOUT=3} HAL_StatusTypeDef;
uint32_t HAL_GetTick(void);
void HAL_Delay(uint32_t ms);
#define HAL_MAX_DELAY 0xFFFFFFFFU
#define HAL_DMA_ERROR_TE 1U
#define HAL_DMA_ERROR_FE 2U
#define HAL_DMA_ERROR_DME 4U
#endif
