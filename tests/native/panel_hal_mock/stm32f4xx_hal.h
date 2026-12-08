#ifndef PANEL_HAL_MOCK_H
#define PANEL_HAL_MOCK_H
#include <stdint.h>
#include <stddef.h>
typedef enum {HAL_OK=0,HAL_ERROR=1,HAL_BUSY=2,HAL_TIMEOUT=3} HAL_StatusTypeDef;
typedef enum {GPIO_PIN_RESET=0,GPIO_PIN_SET=1} GPIO_PinState;
typedef struct {uint32_t odr,af_mask;} GPIO_TypeDef;
typedef struct {uint32_t CR1,CR2,DR,SR;} SPI_TypeDef;
typedef struct {uint32_t NDTR;} DMA_Stream_TypeDef;
typedef struct {uint32_t Pin,Mode,Pull,Speed,Alternate;} GPIO_InitTypeDef;
typedef struct {uint32_t Channel,Direction,PeriphInc,MemInc,PeriphDataAlignment,MemDataAlignment,Mode,Priority,FIFOMode;} DMA_InitTypeDef;
typedef struct DMA_HandleTypeDef {DMA_Stream_TypeDef *Instance;DMA_InitTypeDef Init;void (*XferCpltCallback)(struct DMA_HandleTypeDef *);void (*XferErrorCallback)(struct DMA_HandleTypeDef *);} DMA_HandleTypeDef;
typedef struct {uint32_t Mode,Direction,DataSize,CLKPolarity,CLKPhase,NSS,BaudRatePrescaler,FirstBit,TIMode,CRCCalculation,CRCPolynomial;} SPI_InitTypeDef;
typedef struct {SPI_TypeDef *Instance;SPI_InitTypeDef Init;DMA_HandleTypeDef *hdmatx;} SPI_HandleTypeDef;
extern GPIO_TypeDef mock_a,mock_b,mock_c,mock_e,mock_f;
extern SPI_TypeDef mock_spi;
extern DMA_Stream_TypeDef mock_dma;
#define GPIOA (&mock_a)
#define GPIOB (&mock_b)
#define GPIOC (&mock_c)
#define GPIOE (&mock_e)
#define GPIOF (&mock_f)
#define SPI1 (&mock_spi)
#define DMA2_Stream3 (&mock_dma)
#define GPIO_PIN_1 (1U<<1)
#define GPIO_PIN_3 (1U<<3)
#define GPIO_PIN_4 (1U<<4)
#define GPIO_PIN_5 (1U<<5)
#define GPIO_PIN_7 (1U<<7)
#define GPIO_PIN_9 (1U<<9)
#define GPIO_PIN_10 (1U<<10)
#define GPIO_PIN_11 (1U<<11)
#define GPIO_PIN_14 (1U<<14)
#define GPIO_PIN_15 (1U<<15)
#define GPIO_MODE_OUTPUT_PP 1U
#define GPIO_MODE_OUTPUT_OD 2U
#define GPIO_MODE_AF_PP 3U
#define GPIO_MODE_IT_FALLING 4U
#define GPIO_NOPULL 0U
#define GPIO_PULLUP 1U
#define GPIO_SPEED_FREQ_LOW 0U
#define GPIO_SPEED_FREQ_HIGH 2U
#define GPIO_AF5_SPI1 5U
#define SPI_MODE_MASTER 1U
#define SPI_DIRECTION_1LINE 1U
#define SPI_DATASIZE_8BIT 8U
#define SPI_POLARITY_LOW 0U
#define SPI_POLARITY_HIGH 1U
#define SPI_PHASE_1EDGE 0U
#define SPI_PHASE_2EDGE 1U
#define SPI_NSS_SOFT 1U
#define SPI_CR1_BR_Pos 3U
#define SPI_BAUDRATEPRESCALER_8 (2U<<SPI_CR1_BR_Pos)
#define SPI_BAUDRATEPRESCALER_64 (5U<<SPI_CR1_BR_Pos)
#define SPI_FIRSTBIT_MSB 0U
#define SPI_TIMODE_DISABLE 0U
#define SPI_CRCCALCULATION_DISABLE 0U
#define DMA_CHANNEL_3 3U
#define DMA_MEMORY_TO_PERIPH 1U
#define DMA_PINC_DISABLE 0U
#define DMA_MINC_ENABLE 1U
#define DMA_PDATAALIGN_BYTE 0U
#define DMA_MDATAALIGN_BYTE 0U
#define DMA_NORMAL 0U
#define DMA_PRIORITY_LOW 0U
#define DMA_FIFOMODE_DISABLE 0U
#define DMA2_Stream3_IRQn 59U
#define EXTI1_IRQn 7U
#define SPI_CR1_SPE 0x40U
#define SPI_CR1_BIDIOE 0x4000U
#define SPI_CR2_TXDMAEN 2U
#define SPI_FLAG_BSY 0x80U
#define SPI_FLAG_TXE 2U
#define RESET 0U
#define SET 1U
#define SET_BIT(reg,bits) ((reg)|=(bits))
#define CLEAR_BIT(reg,bits) ((reg)&=~(bits))
#define __NOP() ((void)0)
#define __HAL_RCC_GPIOA_CLK_ENABLE() ((void)0)
#define __HAL_RCC_GPIOB_CLK_ENABLE() ((void)0)
#define __HAL_RCC_GPIOC_CLK_ENABLE() ((void)0)
#define __HAL_RCC_GPIOE_CLK_ENABLE() ((void)0)
#define __HAL_RCC_SPI1_CLK_ENABLE() ((void)0)
#define __HAL_RCC_DMA2_CLK_ENABLE() ((void)0)
#define __HAL_LINKDMA(spi,field,dma) ((spi)->field=&(dma))
#define __HAL_SPI_ENABLE(spi) SET_BIT((spi)->Instance->CR1,SPI_CR1_SPE)
#define __HAL_SPI_DISABLE(spi) CLEAR_BIT((spi)->Instance->CR1,SPI_CR1_SPE)
#define SPI_1LINE_TX(spi) SET_BIT((spi)->Instance->CR1,SPI_CR1_BIDIOE)
#define __HAL_SPI_GET_FLAG(spi,flag) (((spi)->Instance->SR&(flag))!=0U)
#define __HAL_GPIO_EXTI_CLEAR_IT(pin) ((void)(pin))
#define __HAL_GPIO_EXTI_GET_IT(pin) (pin)
uint32_t HAL_GetTick(void);
uint32_t HAL_RCC_GetPCLK2Freq(void);
void HAL_Delay(uint32_t ms);
void HAL_GPIO_Init(GPIO_TypeDef *port,GPIO_InitTypeDef *init);
void HAL_GPIO_WritePin(GPIO_TypeDef *port,uint32_t pin,GPIO_PinState state);
GPIO_PinState HAL_GPIO_ReadPin(GPIO_TypeDef *port,uint32_t pin);
HAL_StatusTypeDef HAL_SPI_Init(SPI_HandleTypeDef *spi);
HAL_StatusTypeDef HAL_SPI_Transmit(SPI_HandleTypeDef *spi,uint8_t *data,uint16_t bytes,uint32_t timeout);
HAL_StatusTypeDef HAL_DMA_Init(DMA_HandleTypeDef *dma);
HAL_StatusTypeDef HAL_DMA_Start_IT(DMA_HandleTypeDef *dma,uint32_t source,uint32_t dest,uint32_t bytes);
HAL_StatusTypeDef HAL_DMA_Abort(DMA_HandleTypeDef *dma);
void HAL_DMA_IRQHandler(DMA_HandleTypeDef *dma);
void HAL_NVIC_SetPriority(uint32_t irq,uint32_t priority,uint32_t sub);
void HAL_NVIC_ClearPendingIRQ(uint32_t irq);
void HAL_NVIC_EnableIRQ(uint32_t irq);
uint32_t __get_PRIMASK(void);
void __disable_irq(void);
void __set_PRIMASK(uint32_t value);
#endif
