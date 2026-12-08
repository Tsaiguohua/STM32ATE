#ifndef SWD_PORT_TEST_HAL_H
#define SWD_PORT_TEST_HAL_H
#include <stdint.h>
typedef struct {uint32_t odr;} GPIO_TypeDef;
extern GPIO_TypeDef mock_gpioc;
#define GPIOC (&mock_gpioc)
#define GPIO_PIN_0 1U
#define GPIO_PIN_1 2U
#define GPIO_PIN_2 4U
#define GPIO_MODE_INPUT 0U
#define GPIO_MODE_OUTPUT_PP 1U
#define GPIO_MODE_OUTPUT_OD 2U
#define GPIO_PULLUP 1U
#define GPIO_NOPULL 0U
#define GPIO_SPEED_FREQ_LOW 0U
typedef enum {GPIO_PIN_RESET=0,GPIO_PIN_SET=1} GPIO_PinState;
typedef struct {uint32_t Pin,Mode,Pull,Speed,Alternate;} GPIO_InitTypeDef;
void HAL_GPIO_Init(GPIO_TypeDef *port,GPIO_InitTypeDef *init);
void HAL_GPIO_WritePin(GPIO_TypeDef *port,uint32_t pin,GPIO_PinState state);
GPIO_PinState HAL_GPIO_ReadPin(GPIO_TypeDef *port,uint32_t pin);
void MockNop(void);
void MockClock(void);
uint32_t HAL_GetTick(void);
void HAL_Delay(uint32_t ms);
#define __HAL_RCC_GPIOC_CLK_ENABLE() MockClock()
#define __NOP() MockNop()
#endif
