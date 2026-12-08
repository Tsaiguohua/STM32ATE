#ifndef BSP_TF_H
#define BSP_TF_H
#include "stm32f4xx_hal.h"

#define BSP_TF_BLOCK_BYTES 512U
#define BSP_TF_DATA_CLK_DIV 10U
#define BSP_TF_READ_TIMEOUT_MS 1000U
#define BSP_TF_WRITE_TIMEOUT_MS 3000U
/* PFCTRL hardware reloads NDTR to FFFF when the stream is enabled (RM0090). */
#define BSP_TF_DMA_INITIAL_COUNT 0xFFFFU
typedef enum
{
    BSP_TF_RX_NONE,BSP_TF_RX_CMD16,BSP_TF_RX_DMA_START,BSP_TF_RX_CMD17,
    BSP_TF_RX_WAIT_DATA,BSP_TF_RX_BYTE_COUNT,BSP_TF_RX_WAIT_CARD,BSP_TF_RX_COMPLETE,
    BSP_TF_TX_CMD24,BSP_TF_DMA_CONFIG,BSP_TF_VALIDATE,BSP_TF_TX_POLL,BSP_TF_TX_BYTE_COUNT
} BspTfRxStage;
typedef struct
{
    uint32_t stage,lba,dma_done,data_end,failed,dma_irqs,sdio_irqs;
    uint32_t sd_sta,sd_dctrl,sd_dcount,sd_mask;
    uint32_t dma_cr,dma_ndtr,dma_fcr,dma_hisr,write;
    uint32_t dma_error,dma_irq_flags,dma_first_error,dma_first_cr,dma_first_ndtr,dma_first_fcr;
    uint32_t tx_words;
} BspTfRxTrace;
HAL_StatusTypeDef BSP_TfInit(void);
void BSP_TfClose(void);
HAL_StatusTypeDef BSP_TfRead(uint8_t *buffer,uint32_t sector,uint32_t count);
HAL_StatusTypeDef BSP_TfWrite(const uint8_t *buffer,uint32_t sector,uint32_t count);
void BSP_TfAllowWrite(uint8_t allow);
uint8_t BSP_TfWriteAllowed(void);
uint8_t BSP_TfReady(void);
uint32_t BSP_TfBlocks(void);
uint32_t BSP_TfError(void);
uint32_t BSP_TfCardType(void);
void BSP_TfGetTrace(BspTfRxTrace *trace);
void BSP_TfDmaIRQ(void);
void BSP_TfSdioIRQ(void);
#endif
