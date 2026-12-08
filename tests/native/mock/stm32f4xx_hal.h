#ifndef MOCK_STM32F4XX_HAL_H
#define MOCK_STM32F4XX_HAL_H

#include <stdint.h>

/* 仅用于桌面测试，不加入 Keil 目标。 */
typedef enum { HAL_OK=0, HAL_ERROR=1, HAL_BUSY=2, HAL_TIMEOUT=3 } HAL_StatusTypeDef;
typedef struct { volatile uint32_t SR, DR; } USART_TypeDef;
typedef struct
{
    uint32_t BaudRate, WordLength, StopBits, Parity, Mode, HwFlowCtl, OverSampling;
} UART_InitTypeDef;
typedef struct { USART_TypeDef *Instance; UART_InitTypeDef Init; } UART_HandleTypeDef;
typedef struct { uint32_t Pin, Mode, Pull, Speed, Alternate; } GPIO_InitTypeDef;
extern USART_TypeDef g_mock_usart1;
extern uint32_t g_mock_primask;
extern uint32_t g_mock_irq_enabled;
extern uint32_t g_mock_enabled_it;
extern uint32_t g_mock_irq_priority;

#define USART1 (&g_mock_usart1)
#define GPIOA ((void *)0)
#define USART1_IRQn 37
#define GPIO_PIN_9 (1U<<9)
#define GPIO_PIN_10 (1U<<10)
#define GPIO_MODE_AF_PP 1U
#define GPIO_PULLUP 1U
#define GPIO_SPEED_FREQ_VERY_HIGH 3U
#define GPIO_AF7_USART1 7U
#define UART_WORDLENGTH_8B 8U
#define UART_STOPBITS_1 1U
#define UART_PARITY_NONE 0U
#define UART_MODE_TX_RX 3U
#define UART_HWCONTROL_NONE 0U
#define UART_OVERSAMPLING_16 16U
#define USART_SR_PE (1U<<0)
#define USART_SR_FE (1U<<1)
#define USART_SR_NE (1U<<2)
#define USART_SR_ORE (1U<<3)
#define USART_SR_RXNE (1U<<5)
#define UART_IT_RXNE 1U
#define UART_IT_ERR 2U
#define UART_IT_PE 4U

#define __HAL_RCC_GPIOA_CLK_ENABLE() ((void)0)
#define __HAL_RCC_USART1_CLK_ENABLE() ((void)0)
uint32_t Mock_ReadRegister(volatile uint32_t *reg);
#define READ_REG(reg) Mock_ReadRegister(&(reg))
#define __HAL_UART_CLEAR_OREFLAG(handle) do { \
    (void)READ_REG((handle)->Instance->SR); \
    (void)READ_REG((handle)->Instance->DR); \
} while (0)
#define __HAL_UART_ENABLE_IT(handle, interrupt) do { \
    (void)(handle); g_mock_enabled_it |= (interrupt); \
} while (0)
#define __get_PRIMASK() (g_mock_primask)
#define __disable_irq() (g_mock_primask=1U)
#define __set_PRIMASK(value) (g_mock_primask=(value))

void HAL_GPIO_Init(void *port, GPIO_InitTypeDef *gpio);
HAL_StatusTypeDef HAL_UART_Init(UART_HandleTypeDef *uart);
HAL_StatusTypeDef HAL_UART_Transmit(UART_HandleTypeDef *uart, uint8_t *data,
                                   uint16_t length, uint32_t timeout);
void HAL_NVIC_DisableIRQ(int irq);
void HAL_NVIC_ClearPendingIRQ(int irq);
void HAL_NVIC_SetPriority(int irq, uint32_t priority, uint32_t subpriority);
void HAL_NVIC_EnableIRQ(int irq);

/* EEPROM 用例另外链接 mock_eeprom_hal.c，不与 UART 模型同时链接。 */
typedef struct { uint32_t unused; } I2C_TypeDef;
typedef struct
{
    uint32_t ClockSpeed,DutyCycle,OwnAddress1,AddressingMode,DualAddressMode;
    uint32_t OwnAddress2,GeneralCallMode,NoStretchMode;
} I2C_InitTypeDef;
typedef struct { I2C_TypeDef *Instance; I2C_InitTypeDef Init; uint32_t State; } I2C_HandleTypeDef;
extern I2C_TypeDef g_mock_i2c1;
#define I2C1 (&g_mock_i2c1)
#define GPIOB ((void *)1)
#define GPIO_PIN_8 (1U<<8)
#define GPIO_PIN_SET 1U
#define GPIO_MODE_AF_OD 2U
#define GPIO_SPEED_FREQ_HIGH 2U
#define GPIO_AF4_I2C1 4U
#define I2C_DUTYCYCLE_2 0U
#define I2C_ADDRESSINGMODE_7BIT 0U
#define I2C_DUALADDRESS_DISABLE 0U
#define I2C_GENERALCALL_DISABLE 0U
#define I2C_NOSTRETCH_DISABLE 0U
#define HAL_I2C_STATE_RESET 0U
#define I2C_MEMADD_SIZE_8BIT 1U
#define HAL_I2C_ERROR_BERR 1U
#define HAL_I2C_ERROR_ARLO 2U
#define HAL_I2C_ERROR_AF 4U
#define HAL_I2C_ERROR_OVR 8U
#define HAL_I2C_ERROR_TIMEOUT 32U
#define __HAL_RCC_GPIOB_CLK_ENABLE() ((void)0)
#define __HAL_RCC_I2C1_CLK_ENABLE() ((void)0)
#define __HAL_RCC_I2C1_FORCE_RESET() ((void)0)
#define __HAL_RCC_I2C1_RELEASE_RESET() ((void)0)
void HAL_GPIO_WritePin(void *port,uint16_t pins,uint32_t value);
HAL_StatusTypeDef HAL_I2C_Init(I2C_HandleTypeDef *i2c);
HAL_StatusTypeDef HAL_I2C_IsDeviceReady(I2C_HandleTypeDef *i2c,uint16_t addr,uint32_t trials,uint32_t timeout);
HAL_StatusTypeDef HAL_I2C_Mem_Read(I2C_HandleTypeDef *i2c,uint16_t addr,uint16_t offset,uint16_t size,uint8_t *data,uint16_t length,uint32_t timeout);
HAL_StatusTypeDef HAL_I2C_Mem_Write(I2C_HandleTypeDef *i2c,uint16_t addr,uint16_t offset,uint16_t size,uint8_t *data,uint16_t length,uint32_t timeout);
uint32_t HAL_I2C_GetError(I2C_HandleTypeDef *i2c);
uint32_t HAL_GetTick(void);
void HAL_Delay(uint32_t ms);
uint32_t HAL_GetUIDw0(void);
uint32_t HAL_GetUIDw1(void);
uint32_t HAL_GetUIDw2(void);

#endif
