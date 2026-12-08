#include "bsp_tf.h"
#include <string.h>

static SD_HandleTypeDef s_sd;
static DMA_HandleTypeDef s_rx;
/* FatFs can pass an unaligned buffer; DMA only accesses this aligned SRAM. */
static uint32_t s_sector[BSP_TF_BLOCK_BYTES/sizeof(uint32_t)];
static volatile uint8_t s_done,s_data_end,s_failed;
static uint8_t s_ready,s_configured,s_write_allowed;
static uint32_t s_error;
static volatile uint32_t s_dma_irqs,s_sdio_irqs;
static volatile uint32_t s_dma_error,s_dma_irq_flags,s_dma_first_error;
static volatile uint32_t s_dma_first_cr,s_dma_first_ndtr,s_dma_first_fcr;
static BspTfRxTrace s_trace;

static void capture(void)
{
    s_trace.dma_done=s_done;s_trace.data_end=s_data_end;s_trace.failed=s_failed;
    s_trace.dma_irqs=s_dma_irqs;s_trace.sdio_irqs=s_sdio_irqs;
    s_trace.sd_sta=SDIO->STA;s_trace.sd_dctrl=SDIO->DCTRL;
    s_trace.sd_dcount=SDIO->DCOUNT;s_trace.sd_mask=SDIO->MASK;
    s_trace.dma_cr=s_rx.Instance->CR;s_trace.dma_ndtr=s_rx.Instance->NDTR;
    s_trace.dma_fcr=s_rx.Instance->FCR;s_trace.dma_hisr=DMA2->HISR;
    s_trace.dma_error=s_dma_error|s_rx.ErrorCode;s_trace.dma_irq_flags=s_dma_irq_flags;
    s_trace.dma_first_error=s_dma_first_error;s_trace.dma_first_cr=s_dma_first_cr;
    s_trace.dma_first_ndtr=s_dma_first_ndtr;s_trace.dma_first_fcr=s_dma_first_fcr;
}

void BSP_TfClose(void)
{
    s_ready=0U;s_write_allowed=0U;
    if (!s_configured) {return;}
    HAL_NVIC_DisableIRQ(SDIO_IRQn);HAL_NVIC_DisableIRQ(DMA2_Stream6_IRQn);
    SDIO->MASK=0U;SDIO->DCTRL=0U;
    if (s_rx.State==HAL_DMA_STATE_BUSY) {(void)HAL_DMA_Abort(&s_rx);}
    (void)HAL_DMA_DeInit(&s_rx);
    SDIO_PowerState_OFF(SDIO);
    __HAL_RCC_SDIO_FORCE_RESET();__HAL_RCC_SDIO_RELEASE_RESET();__HAL_RCC_SDIO_CLK_DISABLE();
    HAL_NVIC_ClearPendingIRQ(SDIO_IRQn);HAL_NVIC_ClearPendingIRQ(DMA2_Stream6_IRQn);
    HAL_GPIO_DeInit(GPIOC,GPIO_PIN_8|GPIO_PIN_9|GPIO_PIN_10|GPIO_PIN_11|GPIO_PIN_12);
    HAL_GPIO_DeInit(GPIOD,GPIO_PIN_2);
    s_configured=0U;
    /* DMA2 is shared with LCD Stream3; never reset/disable the whole DMA2. */
}
HAL_StatusTypeDef BSP_TfInit(void)
{
    GPIO_InitTypeDef gpio={0};HAL_StatusTypeDef status;
    BSP_TfClose();s_error=0U;s_done=s_data_end=s_failed=0U;
    memset(&s_trace,0,sizeof(s_trace));s_dma_irqs=s_sdio_irqs=0U;
    memset(&s_sd,0,sizeof(s_sd));memset(&s_rx,0,sizeof(s_rx));
    __HAL_RCC_GPIOC_CLK_ENABLE();__HAL_RCC_GPIOD_CLK_ENABLE();
    __HAL_RCC_DMA2_CLK_ENABLE();__HAL_RCC_SDIO_CLK_ENABLE();
    __HAL_RCC_SDIO_FORCE_RESET();__HAL_RCC_SDIO_RELEASE_RESET();s_configured=1U;
    gpio.Pin=GPIO_PIN_8|GPIO_PIN_12;gpio.Mode=GPIO_MODE_AF_PP;gpio.Pull=GPIO_PULLUP;
    gpio.Speed=GPIO_SPEED_FREQ_VERY_HIGH;gpio.Alternate=GPIO_AF12_SDIO;HAL_GPIO_Init(GPIOC,&gpio);
    gpio.Pin=GPIO_PIN_2;HAL_GPIO_Init(GPIOD,&gpio);
    /* Board D1..D3 remain inputs with pull-ups for this one-bit test. */
    gpio.Pin=GPIO_PIN_9|GPIO_PIN_10|GPIO_PIN_11;gpio.Mode=GPIO_MODE_INPUT;HAL_GPIO_Init(GPIOC,&gpio);
    s_rx.Instance=DMA2_Stream6;s_rx.Init.Channel=DMA_CHANNEL_4;
    s_rx.Init.Direction=DMA_PERIPH_TO_MEMORY;s_rx.Init.PeriphInc=DMA_PINC_DISABLE;s_rx.Init.MemInc=DMA_MINC_ENABLE;
    s_rx.Init.PeriphDataAlignment=DMA_PDATAALIGN_WORD;s_rx.Init.MemDataAlignment=DMA_MDATAALIGN_WORD;
    s_rx.Init.Mode=DMA_PFCTRL;s_rx.Init.Priority=DMA_PRIORITY_VERY_HIGH;
    s_rx.Init.FIFOMode=DMA_FIFOMODE_ENABLE;s_rx.Init.FIFOThreshold=DMA_FIFO_THRESHOLD_FULL;
    s_rx.Init.MemBurst=DMA_MBURST_INC4;s_rx.Init.PeriphBurst=DMA_PBURST_INC4;
    status=HAL_DMA_Init(&s_rx);
    if (status!=HAL_OK) {s_error=HAL_SD_ERROR_DMA;BSP_TfClose();return status;}
    s_sd.Instance=SDIO;s_sd.Init.ClockEdge=SDIO_CLOCK_EDGE_RISING;
    s_sd.Init.ClockBypass=SDIO_CLOCK_BYPASS_DISABLE;s_sd.Init.ClockPowerSave=SDIO_CLOCK_POWER_SAVE_DISABLE;
    s_sd.Init.BusWide=SDIO_BUS_WIDE_1B;s_sd.Init.HardwareFlowControl=SDIO_HARDWARE_FLOW_CONTROL_DISABLE;
    s_sd.Init.ClockDiv=BSP_TF_DATA_CLK_DIV;s_sd.Lock=HAL_UNLOCKED;s_sd.State=HAL_SD_STATE_BUSY;
    __HAL_LINKDMA(&s_sd,hdmarx,s_rx);
    /* HAL1.7.6 HAL_SD_Init discards InitCard's return and clears its error.
     * Hardware is ready above; check the real card-initialization result. */
    status=HAL_SD_InitCard(&s_sd);
    if (status!=HAL_OK || s_sd.SdCard.LogBlockNbr==0U || s_sd.SdCard.LogBlockSize!=BSP_TF_BLOCK_BYTES)
    {
        s_error=s_sd.ErrorCode!=0U ? s_sd.ErrorCode : HAL_SD_ERROR_PARAM;
        BSP_TfClose();return HAL_ERROR;
    }
    s_sd.Context=SD_CONTEXT_NONE;s_sd.State=HAL_SD_STATE_READY;
    HAL_NVIC_SetPriority(SDIO_IRQn,7U,0U);HAL_NVIC_ClearPendingIRQ(SDIO_IRQn);HAL_NVIC_EnableIRQ(SDIO_IRQn);
    HAL_NVIC_SetPriority(DMA2_Stream6_IRQn,7U,0U);HAL_NVIC_ClearPendingIRQ(DMA2_Stream6_IRQn);HAL_NVIC_EnableIRQ(DMA2_Stream6_IRQn);
    s_ready=1U;return HAL_OK;
}
static void rx_complete(DMA_HandleTypeDef *dma) {(void)dma;s_done=1U;}
static void rx_error(DMA_HandleTypeDef *dma)
{s_dma_error|=dma->ErrorCode;s_sd.ErrorCode|=HAL_SD_ERROR_DMA;s_failed=1U;}
static HAL_StatusTypeDef read_sector(uint32_t sector)
{
    SDIO_DataInitTypeDef data={0};uint32_t address=sector,err;
    /* Single-block IO, with task-owned command handling and lightweight IRQs. */
    s_sd.ErrorCode=HAL_SD_ERROR_NONE;s_trace.stage=BSP_TF_VALIDATE;
    if (s_sd.SdCard.CardType!=CARD_SDHC_SDXC)
    {
        if (sector>0xFFFFFFFFU/BSP_TF_BLOCK_BYTES) {s_sd.ErrorCode=HAL_SD_ERROR_ADDR_OUT_OF_RANGE;return HAL_ERROR;}
        address*=BSP_TF_BLOCK_BYTES;
    }
    SDIO->DCTRL=0U;__HAL_SD_CLEAR_FLAG(&s_sd,SDIO_STATIC_FLAGS);
    s_trace.stage=BSP_TF_RX_CMD16;err=SDMMC_CmdBlockLength(SDIO,BSP_TF_BLOCK_BYTES);
    if (err!=HAL_SD_ERROR_NONE) {s_sd.ErrorCode=err;return HAL_ERROR;}
    s_rx.XferCpltCallback=rx_complete;s_rx.XferErrorCallback=rx_error;s_rx.XferAbortCallback=NULL;
    s_trace.stage=BSP_TF_RX_DMA_START;
    if (HAL_DMA_Start_IT(&s_rx,(uint32_t)&SDIO->FIFO,(uint32_t)s_sector,BSP_TF_BLOCK_BYTES/4U)!=HAL_OK)
    {s_sd.ErrorCode=HAL_SD_ERROR_DMA;return HAL_ERROR;}
    __HAL_SD_ENABLE_IT(&s_sd,SDIO_IT_DCRCFAIL|SDIO_IT_DTIMEOUT|SDIO_IT_DATAEND|SDIO_IT_STBITERR|
        SDIO_IT_RXOVERR);
    __HAL_SD_DMA_ENABLE(&s_sd);
    data.DataTimeOut=SDMMC_DATATIMEOUT;data.DataLength=BSP_TF_BLOCK_BYTES;
    data.DataBlockSize=SDIO_DATABLOCK_SIZE_512B;data.TransferDir=SDIO_TRANSFER_DIR_TO_SDIO;
    data.TransferMode=SDIO_TRANSFER_MODE_BLOCK;data.DPSM=SDIO_DPSM_ENABLE;
    (void)SDIO_ConfigData(SDIO,&data);
    s_trace.stage=BSP_TF_RX_CMD17;err=SDMMC_CmdReadSingleBlock(SDIO,address);
    if (err!=HAL_SD_ERROR_NONE) {s_sd.ErrorCode=err;return HAL_ERROR;}
    return HAL_OK;
}
static HAL_StatusTypeDef write_sector(uint32_t sector)
{
    SDIO_DataInitTypeDef data={0};uint32_t address=sector,err,flags,start,n,burst;
    const uint32_t errors=SDIO_FLAG_DCRCFAIL|SDIO_FLAG_DTIMEOUT|SDIO_FLAG_TXUNDERR|SDIO_FLAG_STBITERR;
    s_sd.ErrorCode=HAL_SD_ERROR_NONE;s_trace.stage=BSP_TF_VALIDATE;
    if (s_rx.State!=HAL_DMA_STATE_READY || (s_rx.Instance->CR&DMA_SxCR_EN)!=0U)
    {s_sd.ErrorCode=HAL_SD_ERROR_DMA;return HAL_ERROR;}
    if (s_sd.SdCard.CardType!=CARD_SDHC_SDXC)
    {
        if (sector>0xFFFFFFFFU/BSP_TF_BLOCK_BYTES) {s_sd.ErrorCode=HAL_SD_ERROR_ADDR_OUT_OF_RANGE;return HAL_ERROR;}
        address*=BSP_TF_BLOCK_BYTES;
    }
    /* Task-owned single-block polling TX. RX alone uses DMA2 Stream6. */
    SDIO->MASK=0U;SDIO->DCTRL=0U;__HAL_SD_CLEAR_FLAG(&s_sd,SDIO_STATIC_FLAGS);
    s_trace.stage=BSP_TF_RX_CMD16;err=SDMMC_CmdBlockLength(SDIO,BSP_TF_BLOCK_BYTES);
    if (err!=HAL_SD_ERROR_NONE) {s_sd.ErrorCode=err;return HAL_ERROR;}
    s_trace.stage=BSP_TF_TX_CMD24;err=SDMMC_CmdWriteSingleBlock(SDIO,address);
    if (err!=HAL_SD_ERROR_NONE) {s_sd.ErrorCode=err;return HAL_ERROR;}
    data.DataTimeOut=SDMMC_DATATIMEOUT;data.DataLength=BSP_TF_BLOCK_BYTES;
    data.DataBlockSize=SDIO_DATABLOCK_SIZE_512B;data.TransferDir=SDIO_TRANSFER_DIR_TO_CARD;
    data.TransferMode=SDIO_TRANSFER_MODE_BLOCK;data.DPSM=SDIO_DPSM_ENABLE;
    (void)SDIO_ConfigData(SDIO,&data);start=HAL_GetTick();s_trace.stage=BSP_TF_TX_POLL;
    for (;;)
    {
        flags=SDIO->STA;
        if ((flags&errors)!=0U || s_failed)
        {
            if ((flags&SDIO_FLAG_DCRCFAIL)!=0U) {s_sd.ErrorCode|=HAL_SD_ERROR_DATA_CRC_FAIL;}
            if ((flags&SDIO_FLAG_DTIMEOUT)!=0U) {s_sd.ErrorCode|=HAL_SD_ERROR_DATA_TIMEOUT;}
            if ((flags&SDIO_FLAG_TXUNDERR)!=0U) {s_sd.ErrorCode|=HAL_SD_ERROR_TX_UNDERRUN;}
            if ((flags&SDIO_FLAG_STBITERR)!=0U) {s_sd.ErrorCode|=HAL_SD_ERROR_GENERAL_UNKNOWN_ERR;}
            s_failed=1U;return HAL_ERROR;
        }
        if ((flags&SDIO_FLAG_DATAEND)!=0U) {s_data_end=1U;break;}
        if (s_trace.tx_words<BSP_TF_BLOCK_BYTES/4U && (flags&SDIO_FLAG_TXFIFOHE)!=0U)
        {
            burst=BSP_TF_BLOCK_BYTES/4U-s_trace.tx_words;if (burst>8U) {burst=8U;}
            for (n=0U;n<burst;++n) {(void)SDIO_WriteFIFO(SDIO,&s_sector[s_trace.tx_words++]);}
        }
        if ((uint32_t)(HAL_GetTick()-start)>=BSP_TF_WRITE_TIMEOUT_MS)
        {s_sd.ErrorCode=HAL_SD_ERROR_TIMEOUT;s_failed=1U;return HAL_TIMEOUT;}
        /* Never yield while FIFO still needs data; interrupts remain enabled. */
        if (s_trace.tx_words==BSP_TF_BLOCK_BYTES/4U) {HAL_Delay(1U);}
    }
    s_trace.stage=BSP_TF_TX_BYTE_COUNT;
    if (s_trace.tx_words!=BSP_TF_BLOCK_BYTES/4U || SDIO->DCOUNT!=0U)
    {s_sd.ErrorCode=HAL_SD_ERROR_BLOCK_LEN_ERR;s_failed=1U;return HAL_ERROR;}
    __HAL_SD_CLEAR_FLAG(&s_sd,SDIO_STATIC_FLAGS);
    return HAL_OK;
}
static HAL_StatusTypeDef transfer(uint8_t *read_buffer,const uint8_t *write_buffer,uint32_t sector,uint32_t count,uint8_t write)
{
    uint32_t n,start,timeout=write ? BSP_TF_WRITE_TIMEOUT_MS : BSP_TF_READ_TIMEOUT_MS;HAL_StatusTypeDef status;
    memset(&s_trace,0,sizeof(s_trace));s_trace.stage=BSP_TF_VALIDATE;s_trace.lba=sector;s_trace.write=write;
    if (write && !s_write_allowed) {s_error=HAL_SD_ERROR_WRITE_PROT_VIOLATION;return HAL_ERROR;}
    if (!s_ready || (write ? write_buffer==NULL : read_buffer==NULL) || count==0U || count>0xFFFFFFFFU/BSP_TF_BLOCK_BYTES || sector>=s_sd.SdCard.LogBlockNbr || count>s_sd.SdCard.LogBlockNbr-sector)
    {s_error=HAL_SD_ERROR_PARAM;return HAL_ERROR;}
    s_error=0U;
    for (n=0U;n<count;++n)
    {
        s_done=s_data_end=s_failed=0U;start=HAL_GetTick();
        s_dma_irqs=s_sdio_irqs=0U;s_trace.lba=sector+n;s_trace.write=write;s_trace.tx_words=0U;
        s_dma_error=s_dma_irq_flags=s_dma_first_error=0U;
        s_dma_first_cr=s_dma_first_ndtr=s_dma_first_fcr=0U;
        if (write) {memcpy(s_sector,write_buffer+n*BSP_TF_BLOCK_BYTES,BSP_TF_BLOCK_BYTES);}
        status=write ? write_sector(sector+n) : read_sector(sector+n);
        if (status!=HAL_OK) {s_error=s_sd.ErrorCode;capture();BSP_TfClose();return status;}
        if (!write)
        {
            s_trace.stage=BSP_TF_RX_WAIT_DATA;
            while ((!s_done || !s_data_end) && !s_failed && (uint32_t)(HAL_GetTick()-start)<timeout) {HAL_Delay(1U);}
            if (!s_done || !s_data_end || s_failed || s_sd.ErrorCode!=HAL_SD_ERROR_NONE)
            {
                s_error=s_sd.ErrorCode!=0U ? s_sd.ErrorCode : HAL_SD_ERROR_TIMEOUT;
                capture();BSP_TfClose();return HAL_ERROR;
            }
            s_trace.stage=BSP_TF_RX_BYTE_COUNT;
            if (s_rx.Instance->NDTR!=BSP_TF_DMA_INITIAL_COUNT-BSP_TF_BLOCK_BYTES/4U)
            {s_error=HAL_SD_ERROR_DMA;capture();BSP_TfClose();return HAL_ERROR;}
        }
        SDIO->DCTRL=0U;
        s_trace.stage=BSP_TF_RX_WAIT_CARD;start=HAL_GetTick();
        for (;;)
        {
            uint32_t state=HAL_SD_GetCardState(&s_sd);
            if (s_sd.ErrorCode!=HAL_SD_ERROR_NONE)
            {s_error=s_sd.ErrorCode;capture();BSP_TfClose();return HAL_ERROR;}
            if (state==HAL_SD_CARD_TRANSFER) {break;}
            if ((uint32_t)(HAL_GetTick()-start)>=timeout)
            {s_error=HAL_SD_ERROR_TIMEOUT;capture();BSP_TfClose();return HAL_ERROR;}
            HAL_Delay(1U);
        }
        if (!write) {memcpy(read_buffer+n*BSP_TF_BLOCK_BYTES,s_sector,BSP_TF_BLOCK_BYTES);}
        s_trace.stage=BSP_TF_RX_COMPLETE;capture();
    }
    return HAL_OK;
}
HAL_StatusTypeDef BSP_TfRead(uint8_t *buffer,uint32_t sector,uint32_t count) {return transfer(buffer,NULL,sector,count,0U);}
HAL_StatusTypeDef BSP_TfWrite(const uint8_t *buffer,uint32_t sector,uint32_t count) {return transfer(NULL,buffer,sector,count,1U);}
void BSP_TfAllowWrite(uint8_t allow) {s_write_allowed=(uint8_t)(s_ready && allow!=0U);}
uint8_t BSP_TfWriteAllowed(void) {return s_write_allowed;}
uint8_t BSP_TfReady(void) {return s_ready;}
uint32_t BSP_TfBlocks(void) {return s_sd.SdCard.LogBlockNbr;}
uint32_t BSP_TfError(void) {return s_error;}
uint32_t BSP_TfCardType(void) {return s_sd.SdCard.CardType;}
void BSP_TfGetTrace(BspTfRxTrace *trace) {if (trace!=NULL) {*trace=s_trace;}}
void BSP_TfDmaIRQ(void)
{
    uint32_t flags=DMA2->HISR&(DMA_FLAG_FEIF2_6|DMA_FLAG_DMEIF2_6|DMA_FLAG_TEIF2_6|DMA_FLAG_HTIF2_6|DMA_FLAG_TCIF2_6);
    ++s_dma_irqs;s_dma_irq_flags|=flags;
    /* HAL clears HISR flags. Preserve the first failing Stream6 IRQ before it does. */
    if ((flags&(DMA_FLAG_FEIF2_6|DMA_FLAG_DMEIF2_6|DMA_FLAG_TEIF2_6))!=0U && s_dma_first_error==0U)
    {
        s_dma_first_cr=s_rx.Instance->CR;s_dma_first_ndtr=s_rx.Instance->NDTR;
        s_dma_first_fcr=s_rx.Instance->FCR;s_dma_first_error=flags;
    }
    HAL_DMA_IRQHandler(&s_rx);s_dma_error|=s_rx.ErrorCode;
}
void BSP_TfSdioIRQ(void)
{
    uint32_t flags=SDIO->STA&SDIO->MASK;
    ++s_sdio_irqs;
    if (flags==0U) {return;} /* An empty/late IRQ must not disable a new transfer. */
    if ((flags&SDIO_FLAG_DCRCFAIL)!=0U) {s_sd.ErrorCode|=HAL_SD_ERROR_DATA_CRC_FAIL;}
    if ((flags&SDIO_FLAG_DTIMEOUT)!=0U) {s_sd.ErrorCode|=HAL_SD_ERROR_DATA_TIMEOUT;}
    if ((flags&SDIO_FLAG_RXOVERR)!=0U) {s_sd.ErrorCode|=HAL_SD_ERROR_RX_OVERRUN;}
    if ((flags&SDIO_FLAG_TXUNDERR)!=0U) {s_sd.ErrorCode|=HAL_SD_ERROR_TX_UNDERRUN;}
    if ((flags&SDIO_FLAG_STBITERR)!=0U) {s_sd.ErrorCode|=HAL_SD_ERROR_GENERAL_UNKNOWN_ERR;}
    if (s_sd.ErrorCode!=HAL_SD_ERROR_NONE) {s_failed=1U;}
    if ((flags&SDIO_FLAG_DATAEND)!=0U) {s_data_end=1U;}
    SDIO->MASK=0U;
    /* Do not clear CMDREND while the task is still receiving CMD17's response. */
    __HAL_SD_CLEAR_FLAG(&s_sd,SDIO_FLAG_DCRCFAIL|SDIO_FLAG_DTIMEOUT|SDIO_FLAG_RXOVERR|SDIO_FLAG_TXUNDERR|SDIO_FLAG_DATAEND|SDIO_FLAG_STBITERR|SDIO_FLAG_DBCKEND);
}
