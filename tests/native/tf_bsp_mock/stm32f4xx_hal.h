#ifndef TF_BSP_TEST_HAL_H
#define TF_BSP_TEST_HAL_H
#include <stdint.h>
#include <stddef.h>
typedef enum {HAL_OK,HAL_ERROR,HAL_BUSY,HAL_TIMEOUT} HAL_StatusTypeDef;
typedef struct {volatile uint32_t MASK,DCTRL,STA,FIFO,DCOUNT;} SDIO_TypeDef;
typedef struct {uint32_t CR,NDTR,FCR;} DMA_Stream_TypeDef;
typedef struct {uint32_t HISR;} DMA_TypeDef;
extern DMA_Stream_TypeDef mock_dma_stream6;
extern DMA_TypeDef mock_dma2;
#define DMA2 (&mock_dma2)
extern SDIO_TypeDef mock_sdio;
#define SDIO (&mock_sdio)
#define GPIOC ((void *)3)
#define GPIOD ((void *)4)
#define DMA2_Stream6 (&mock_dma_stream6)
enum {GPIO_PIN_2=4,GPIO_PIN_8=256,GPIO_PIN_9=512,GPIO_PIN_10=1024,GPIO_PIN_11=2048,GPIO_PIN_12=4096};
enum {GPIO_MODE_AF_PP=1,GPIO_PULLUP,GPIO_SPEED_FREQ_VERY_HIGH,GPIO_AF12_SDIO,GPIO_MODE_INPUT};
typedef struct {uint32_t Pin,Mode,Pull,Speed,Alternate;} GPIO_InitTypeDef;
enum {DMA_CHANNEL_4=4,DMA_PERIPH_TO_MEMORY,DMA_PINC_DISABLE,DMA_MINC_ENABLE,DMA_PDATAALIGN_WORD,DMA_MDATAALIGN_WORD,DMA_NORMAL,DMA_PRIORITY_VERY_HIGH,DMA_FIFOMODE_ENABLE,DMA_FIFO_THRESHOLD_FULL,DMA_MBURST_INC4,DMA_PBURST_INC4};
#define DMA_PFCTRL 32U
#define DMA_MEMORY_TO_PERIPH 64U
#define DMA_SxCR_EN 1U
#define HAL_DMA_ERROR_TE 1U
#define HAL_DMA_ERROR_FE 2U
#define HAL_DMA_ERROR_DME 4U
#define DMA_FLAG_FEIF2_6 0x00010000U
#define DMA_FLAG_DMEIF2_6 0x00040000U
#define DMA_FLAG_TEIF2_6 0x00080000U
#define DMA_FLAG_HTIF2_6 0x00100000U
#define DMA_FLAG_TCIF2_6 0x00200000U
enum {HAL_DMA_STATE_RESET,HAL_DMA_STATE_READY,HAL_DMA_STATE_BUSY};
typedef struct DMA_HandleTypeDef DMA_HandleTypeDef;
struct DMA_HandleTypeDef {
    DMA_Stream_TypeDef *Instance;
    void *Parent;
    struct {uint32_t Channel,Direction,PeriphInc,MemInc,PeriphDataAlignment,MemDataAlignment,Mode,Priority,FIFOMode,FIFOThreshold,MemBurst,PeriphBurst;} Init;
    uint32_t State,ErrorCode;
    void (*XferCpltCallback)(DMA_HandleTypeDef *);
    void (*XferErrorCallback)(DMA_HandleTypeDef *);
    void (*XferAbortCallback)(DMA_HandleTypeDef *);
};
enum {SDIO_CLOCK_EDGE_RISING=1,SDIO_CLOCK_BYPASS_DISABLE,SDIO_CLOCK_POWER_SAVE_DISABLE,SDIO_BUS_WIDE_1B,SDIO_HARDWARE_FLOW_CONTROL_DISABLE,HAL_UNLOCKED,HAL_SD_STATE_BUSY,HAL_SD_STATE_READY,SD_CONTEXT_NONE,CARD_SDHC_SDXC,HAL_SD_CARD_TRANSFER,SDIO_IRQn,DMA2_Stream6_IRQn};
typedef struct {
    SDIO_TypeDef *Instance;
    struct {uint32_t ClockEdge,ClockBypass,ClockPowerSave,BusWide,HardwareFlowControl,ClockDiv;} Init;
    uint32_t Lock,State,Context;
    volatile uint32_t ErrorCode;
    DMA_HandleTypeDef *hdmarx;
    struct {uint32_t LogBlockNbr,LogBlockSize,CardType;} SdCard;
} SD_HandleTypeDef;
#define HAL_SD_ERROR_NONE 0U
#define HAL_SD_ERROR_DMA 1U
#define HAL_SD_ERROR_PARAM 2U
#define HAL_SD_ERROR_TIMEOUT 4U
#define HAL_SD_ERROR_ADDR_OUT_OF_RANGE 8U
#define HAL_SD_ERROR_DATA_CRC_FAIL 16U
#define HAL_SD_ERROR_DATA_TIMEOUT 32U
#define HAL_SD_ERROR_RX_OVERRUN 64U
#define HAL_SD_ERROR_GENERAL_UNKNOWN_ERR 128U
#define HAL_SD_ERROR_WRITE_PROT_VIOLATION 256U
#define HAL_SD_ERROR_TX_UNDERRUN 512U
#define HAL_SD_ERROR_BLOCK_LEN_ERR 1024U
#define SDIO_FLAG_DCRCFAIL 1U
#define SDIO_FLAG_DTIMEOUT 2U
#define SDIO_FLAG_RXOVERR 4U
#define SDIO_FLAG_DATAEND 8U
#define SDIO_FLAG_STBITERR 16U
#define SDIO_FLAG_DBCKEND 32U
#define SDIO_FLAG_CMDREND 64U
#define SDIO_FLAG_TXUNDERR 128U
#define SDIO_FLAG_TXFIFOHE 256U
#define SDIO_STATIC_FLAGS 255U
#define SDIO_IT_DCRCFAIL SDIO_FLAG_DCRCFAIL
#define SDIO_IT_DTIMEOUT SDIO_FLAG_DTIMEOUT
#define SDIO_IT_RXOVERR SDIO_FLAG_RXOVERR
#define SDIO_IT_DATAEND SDIO_FLAG_DATAEND
#define SDIO_IT_STBITERR SDIO_FLAG_STBITERR
#define SDIO_IT_TXUNDERR SDIO_FLAG_TXUNDERR
#define SDMMC_DATATIMEOUT 0xffffffffU
#define SDIO_DATABLOCK_SIZE_512B 9U
#define SDIO_TRANSFER_DIR_TO_SDIO 1U
#define SDIO_TRANSFER_DIR_TO_CARD 0U
#define SDIO_TRANSFER_MODE_BLOCK 1U
#define SDIO_DPSM_ENABLE 1U
typedef struct {uint32_t DataTimeOut,DataLength,DataBlockSize,TransferDir,TransferMode,DPSM;} SDIO_DataInitTypeDef;
#define __HAL_RCC_GPIOC_CLK_ENABLE() ((void)0)
#define __HAL_RCC_GPIOD_CLK_ENABLE() ((void)0)
#define __HAL_RCC_DMA2_CLK_ENABLE() ((void)0)
#define __HAL_RCC_SDIO_CLK_ENABLE() ((void)0)
#define __HAL_RCC_SDIO_CLK_DISABLE() ((void)0)
#define __HAL_RCC_SDIO_FORCE_RESET() ((void)0)
#define __HAL_RCC_SDIO_RELEASE_RESET() ((void)0)
#define __HAL_LINKDMA(h,field,d) do {(h)->field=&(d);(d).Parent=(h);} while (0)
#define __HAL_SD_CLEAR_FLAG(h,f) ((h)->Instance->STA&=~(uint32_t)(f))
#define __HAL_SD_ENABLE_IT(h,f) ((h)->Instance->MASK|=(f))
#define __HAL_SD_DMA_ENABLE(h) ((h)->Instance->DCTRL|=1U)
uint32_t HAL_GetTick(void);
void HAL_Delay(uint32_t ms);
void HAL_NVIC_DisableIRQ(int irq);
void HAL_NVIC_EnableIRQ(int irq);
void HAL_NVIC_ClearPendingIRQ(int irq);
void HAL_NVIC_SetPriority(int irq,uint32_t preempt,uint32_t sub);
void HAL_GPIO_Init(void *port,GPIO_InitTypeDef *gpio);
void HAL_GPIO_DeInit(void *port,uint32_t pins);
HAL_StatusTypeDef HAL_DMA_Init(DMA_HandleTypeDef *dma);
HAL_StatusTypeDef HAL_DMA_DeInit(DMA_HandleTypeDef *dma);
HAL_StatusTypeDef HAL_DMA_Abort(DMA_HandleTypeDef *dma);
HAL_StatusTypeDef HAL_DMA_Start_IT(DMA_HandleTypeDef *dma,uint32_t src,uint32_t dst,uint32_t words);
void HAL_DMA_IRQHandler(DMA_HandleTypeDef *dma);
HAL_StatusTypeDef HAL_SD_InitCard(SD_HandleTypeDef *sd);
uint32_t HAL_SD_GetCardState(SD_HandleTypeDef *sd);
void SDIO_PowerState_OFF(SDIO_TypeDef *sd);
uint32_t SDMMC_CmdBlockLength(SDIO_TypeDef *sd,uint32_t bytes);
uint32_t SDMMC_CmdReadSingleBlock(SDIO_TypeDef *sd,uint32_t address);
uint32_t SDMMC_CmdWriteSingleBlock(SDIO_TypeDef *sd,uint32_t address);
HAL_StatusTypeDef SDIO_ConfigData(SDIO_TypeDef *sd,SDIO_DataInitTypeDef *data);
uint32_t SDIO_WriteFIFO(SDIO_TypeDef *sd,uint32_t *data);
#endif
