#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "bsp_tf.h"
SDIO_TypeDef mock_sdio;
DMA_Stream_TypeDef mock_dma_stream6;
DMA_TypeDef mock_dma2;
#ifndef ATE_TF_BSP_SOURCE
#define ATE_TF_BSP_SOURCE "../../BSP/Src/bsp_tf.c"
#endif
#include ATE_TF_BSP_SOURCE

static uint32_t tick,phase,reads,mode,card_type= CARD_SDHC_SDXC;
static uint8_t enabled[64];
static uint32_t writes,card_polls,expected_write_sector=3U;
static uint8_t last_tx[512];
static uint32_t poll_active,fifo_words,dma_starts,poll_yields;
uint32_t HAL_GetTick(void) {if (poll_active) {++tick;}return tick;}
void HAL_NVIC_DisableIRQ(int n) {enabled[n]=0U;}
void HAL_NVIC_EnableIRQ(int n) {enabled[n]=1U;}
void HAL_NVIC_ClearPendingIRQ(int n) {(void)n;}
void HAL_NVIC_SetPriority(int n,uint32_t p,uint32_t s) {(void)n;assert(p==7U && s==0U);}
void HAL_GPIO_Init(void *p,GPIO_InitTypeDef *g)
{assert(p==GPIOC || p==GPIOD);assert((p==GPIOC && !(g->Pin&255U)) || (p==GPIOD && g->Pin==GPIO_PIN_2));}
void HAL_GPIO_DeInit(void *p,uint32_t pins)
{assert((p==GPIOC && pins==(GPIO_PIN_8|GPIO_PIN_9|GPIO_PIN_10|GPIO_PIN_11|GPIO_PIN_12)) || (p==GPIOD && pins==GPIO_PIN_2));}
HAL_StatusTypeDef HAL_DMA_Init(DMA_HandleTypeDef *d)
{assert(d->Instance==DMA2_Stream6 && d->Init.Channel==DMA_CHANNEL_4);poll_active=0U;d->State=HAL_DMA_STATE_READY;d->Instance->CR=d->Init.Mode;return mode==10U ? HAL_ERROR : HAL_OK;}
HAL_StatusTypeDef HAL_DMA_DeInit(DMA_HandleTypeDef *d) {assert(d->Instance==DMA2_Stream6);d->State=0U;memset(d->Instance,0,sizeof(*d->Instance));return HAL_OK;}
HAL_StatusTypeDef HAL_DMA_Abort(DMA_HandleTypeDef *d) {d->State=HAL_DMA_STATE_READY;return HAL_OK;}
HAL_StatusTypeDef HAL_DMA_Start_IT(DMA_HandleTypeDef *d,uint32_t src,uint32_t dst,uint32_t words)
{
    assert(d->Init.Direction==DMA_PERIPH_TO_MEMORY);assert(src==(uint32_t)(uintptr_t)&SDIO->FIFO);assert(dst==(uint32_t)(uintptr_t)s_sector);
    poll_active=0U;++dma_starts;
    assert(words==128U && d->XferCpltCallback && d->XferErrorCallback);d->State=HAL_DMA_STATE_BUSY;
    d->ErrorCode=0U;d->Instance->NDTR=d->Init.Mode==DMA_PFCTRL ? 0xffffU : words;phase=0U;card_polls=0U;
    return mode==11U ? HAL_ERROR : HAL_OK;
}
void HAL_DMA_IRQHandler(DMA_HandleTypeDef *d)
{
    uint32_t flags=DMA2->HISR;DMA2->HISR=0U; /* Model HAL consuming flags before its callback. */
    if ((flags&DMA_FLAG_HTIF2_6)!=0U && !(flags&(DMA_FLAG_FEIF2_6|DMA_FLAG_DMEIF2_6|DMA_FLAG_TEIF2_6|DMA_FLAG_TCIF2_6))) {return;}
    if ((flags&DMA_FLAG_FEIF2_6)!=0U) {d->ErrorCode|=HAL_DMA_ERROR_FE;}
    if ((flags&DMA_FLAG_DMEIF2_6)!=0U) {d->ErrorCode|=HAL_DMA_ERROR_DME;}
    if ((flags&DMA_FLAG_TEIF2_6)!=0U) {d->ErrorCode|=HAL_DMA_ERROR_TE;}
    if (d->ErrorCode)
    {if ((flags&DMA_FLAG_TCIF2_6)!=0U) {d->XferCpltCallback(d);}d->XferErrorCallback(d);return;}
    d->State=HAL_DMA_STATE_READY;d->Instance->NDTR=mode==18U ? 0xffffU-64U : 0xffffU-128U;
    d->XferCpltCallback(d);
}
HAL_StatusTypeDef HAL_SD_InitCard(SD_HandleTypeDef *sd)
{
    assert(sd->Init.BusWide==SDIO_BUS_WIDE_1B && sd->Init.ClockDiv==10U);
    sd->SdCard.CardType=card_type;sd->SdCard.LogBlockNbr=mode==13U ? 0U : 1024U;
    sd->SdCard.LogBlockSize=mode==14U ? 1024U : 512U;
    if (mode==9U) {sd->ErrorCode=4U;return HAL_ERROR;}return HAL_OK;
}
uint32_t HAL_SD_GetCardState(SD_HandleTypeDef *sd)
{
    ++card_polls;
    if (mode==54U || mode==59U) {sd->ErrorCode=HAL_SD_ERROR_DATA_TIMEOUT;return mode==59U ? HAL_SD_CARD_TRANSFER : 0U;}
    return mode==12U || mode==53U || (mode==52U && card_polls<3U) ? 0U : HAL_SD_CARD_TRANSFER;
}
void SDIO_PowerState_OFF(SDIO_TypeDef *sd) {(void)sd;}
uint32_t SDMMC_CmdBlockLength(SDIO_TypeDef *sd,uint32_t bytes)
{(void)sd;assert(bytes==512U);return mode==15U || mode==41U ? 32U : 0U;}
uint32_t SDMMC_CmdReadSingleBlock(SDIO_TypeDef *sd,uint32_t address)
{
    uint32_t lba=card_type==CARD_SDHC_SDXC ? address : address/512U;
    (void)sd;++reads;memset(s_sector,(int)(lba&255U),512U);return mode==7U ? 32U : 0U;
}
HAL_StatusTypeDef SDIO_ConfigData(SDIO_TypeDef *sd,SDIO_DataInitTypeDef *d)
{
    assert(d->DataLength==512U);
    if (d->TransferDir==SDIO_TRANSFER_DIR_TO_CARD)
    {
        assert(sd->MASK==0U && s_rx.State==HAL_DMA_STATE_READY && s_rx.Init.Direction==DMA_PERIPH_TO_MEMORY);
        poll_active=1U;fifo_words=0U;card_polls=0U;sd->DCOUNT=512U;sd->STA=SDIO_FLAG_TXFIFOHE;
        if (mode==43U) {sd->STA|=SDIO_FLAG_DCRCFAIL;}
        if (mode==44U) {sd->STA|=SDIO_FLAG_DTIMEOUT;}
        if (mode==45U) {sd->STA|=SDIO_FLAG_TXUNDERR;}
        if (mode==46U) {sd->STA|=SDIO_FLAG_STBITERR;}
        if (mode==47U) {sd->STA=0U;}
        if (mode==58U) {sd->STA=SDIO_FLAG_DATAEND;sd->DCOUNT=0U;}
    }
    else {assert(d->TransferDir==SDIO_TRANSFER_DIR_TO_SDIO);}
    return HAL_OK;
}
uint32_t SDIO_WriteFIFO(SDIO_TypeDef *sd,uint32_t *data)
{
    assert(poll_active && fifo_words<128U && data==s_sector+fifo_words);
    memcpy(last_tx+fifo_words*4U,data,4U);++fifo_words;sd->DCOUNT=512U-fifo_words*4U;
    if ((mode==49U && fifo_words==64U) || (fifo_words==128U && mode!=48U)) {sd->STA|=SDIO_FLAG_DATAEND;}
    if (mode==50U && fifo_words==128U) {sd->DCOUNT=4U;}
    if (mode==51U && fifo_words==128U) {sd->STA|=SDIO_FLAG_DCRCFAIL;}
    return 0U;
}
uint32_t SDMMC_CmdWriteSingleBlock(SDIO_TypeDef *sd,uint32_t address)
{assert(sd->MASK==0U && sd->DCTRL==0U && s_rx.Init.Direction==DMA_PERIPH_TO_MEMORY);assert(address==(card_type==CARD_SDHC_SDXC ? expected_write_sector : expected_write_sector*512U));++writes;++expected_write_sector;return mode==42U || (mode==55U && expected_write_sector==5U) ? 32U : 0U;}
static void data_irq(uint32_t flags)
{
    SDIO->STA|=flags|SDIO_FLAG_CMDREND;BSP_TfSdioIRQ();
    assert((SDIO->STA&SDIO_FLAG_CMDREND)!=0U); /* Never consume the task's command response. */
}
void HAL_Delay(uint32_t ms)
{
    tick+=ms;if (poll_active) {++poll_yields;return;}++phase;
    if (mode==1U) {if (phase==1U) {data_irq(SDIO_FLAG_DATAEND);}if (phase==2U) {BSP_TfDmaIRQ();}}
    else if (mode==2U) {if (phase==1U) {BSP_TfDmaIRQ();}}
    else if (mode==3U) {if (phase==1U) {data_irq(SDIO_FLAG_DATAEND);}}
    else if (mode==4U) {if (phase==1U) {BSP_TfDmaIRQ();}if (phase==2U) {data_irq(SDIO_FLAG_DCRCFAIL);}}
    else if (mode==5U) {if (phase==1U) {data_irq(SDIO_FLAG_RXOVERR);}}
    else if (mode==6U) {if (phase==1U) {DMA2->HISR=DMA_FLAG_TEIF2_6;BSP_TfDmaIRQ();}}
    else if (mode>=25U && mode<=28U)
    {
        if (phase==1U) {DMA2->HISR=DMA_FLAG_HTIF2_6;BSP_TfDmaIRQ();}
        if (phase==2U)
        {
            s_rx.Instance->NDTR=65503U;s_rx.Instance->FCR=0xafU;
            DMA2->HISR=mode==25U ? DMA_FLAG_FEIF2_6 : mode==26U ? DMA_FLAG_DMEIF2_6 : DMA_FLAG_FEIF2_6|DMA_FLAG_TEIF2_6;
            if (mode==28U) {DMA2->HISR|=DMA_FLAG_TCIF2_6;}
            BSP_TfDmaIRQ();
            /* A subsequent error IRQ must not overwrite the first fault's registers. */
            s_rx.Instance->NDTR=123U;s_rx.Instance->FCR=0U;DMA2->HISR=DMA_FLAG_TEIF2_6;BSP_TfDmaIRQ();
        }
    }
    else if (mode==29U)
    {if (phase==1U) {DMA2->HISR=DMA_FLAG_TCIF2_6|(s_trace.lba==0U ? DMA_FLAG_HTIF2_6 : 0U);BSP_TfDmaIRQ();}if (phase==2U) {data_irq(SDIO_FLAG_DATAEND);}}
    else if (mode==8U) {if (phase==1U) {data_irq(SDIO_FLAG_STBITERR);}}
    else if (mode==16U) {if (phase==1U) {data_irq(SDIO_FLAG_DTIMEOUT);}}
    else if (mode==17U)
    {if (phase==1U) {uint32_t saved=SDIO->MASK;BSP_TfSdioIRQ();assert(SDIO->MASK==saved);}if (phase==2U) {BSP_TfDmaIRQ();}if (phase==3U) {data_irq(SDIO_FLAG_DATAEND);}}
    else if (mode==19U) {if (phase==1U) {BSP_TfDmaIRQ();}if (phase==2U) {data_irq(SDIO_FLAG_DATAEND|SDIO_FLAG_DCRCFAIL);}}
    else if (mode==21U) {if (phase==1U) {data_irq(SDIO_FLAG_TXUNDERR);}}
    else {if (phase==1U) {BSP_TfDmaIRQ();}if (phase==2U) {data_irq(SDIO_FLAG_DATAEND);}}
}
int main(int argc,char **argv)
{
    uint8_t buffer[1025];uint32_t i,before;
    if (argc>1 && !strcmp(argv[1],"flow-contract"))
    {mode=0U;if (BSP_TfInit()!=HAL_OK) {return 2;}return s_rx.Init.Mode==DMA_PFCTRL ? 0 : 7;}
    if (argc>1 && !strcmp(argv[1],"empty-contract"))
    {mode=0U;if (BSP_TfInit()!=HAL_OK) {return 2;}SDIO->STA=0U;SDIO->MASK=SDIO_FLAG_DATAEND;BSP_TfSdioIRQ();return SDIO->MASK==SDIO_FLAG_DATAEND ? 0 : 8;}
    if (argc>1 && !strcmp(argv[1],"short-contract"))
    {mode=18U;if (BSP_TfInit()!=HAL_OK) {return 2;}return BSP_TfRead(buffer,0U,1U)==HAL_OK ? 9 : 0;}
    for (mode=0U;mode<=19U;++mode)
    {
        memset(buffer,0xee,sizeof(buffer));
        if (mode==9U || mode==10U || mode==13U || mode==14U)
        {assert(BSP_TfInit()!=HAL_OK && !BSP_TfReady() && BSP_TfError());continue;}
        assert(BSP_TfInit()==HAL_OK);tick=0xfffffff0U;
        if (mode<=1U || mode==17U)
        {
            assert(BSP_TfRead(buffer+1U,10U,2U)==HAL_OK && phase>=2U);
            for (i=1U;i<=1024U;++i) {assert(buffer[i]==(i<=512U ? 10U : 11U));}
        }
        else
        {assert(BSP_TfRead(buffer+1U,10U,1U)!=HAL_OK && BSP_TfError() && !BSP_TfReady());assert(buffer[1]==0xee);}
#ifndef ATE_TF_OLD
        {BspTfRxTrace trace;BSP_TfGetTrace(&trace);
         if (mode<=1U || mode==17U) {assert(trace.stage==BSP_TF_RX_COMPLETE && trace.dma_ndtr==65407U);}
         if (mode==18U) {assert(trace.stage==BSP_TF_RX_BYTE_COUNT && trace.dma_ndtr==65471U);}
         if (mode==2U) {assert(trace.stage==BSP_TF_RX_WAIT_DATA && trace.dma_done && !trace.data_end);}}
#endif
        BSP_TfClose();assert(!enabled[SDIO_IRQn] && !enabled[DMA2_Stream6_IRQn]);
    }
    for (i=25U;i<=28U;++i)
    {
        BspTfRxTrace trace;uint32_t first_flags;
        mode=i;
        card_type=CARD_SDHC_SDXC;assert(BSP_TfInit()==HAL_OK);
        assert(BSP_TfRead(buffer,3U,1U)!=HAL_OK && BSP_TfError() && !BSP_TfReady() && !BSP_TfWriteAllowed());
        BSP_TfGetTrace(&trace);
        first_flags=mode==25U ? DMA_FLAG_FEIF2_6 : mode==26U ? DMA_FLAG_DMEIF2_6 : DMA_FLAG_FEIF2_6|DMA_FLAG_TEIF2_6;
        if (mode==28U) {first_flags|=DMA_FLAG_TCIF2_6;}
        assert(trace.dma_first_error==first_flags && trace.dma_first_ndtr==65503U && trace.dma_first_fcr==0xafU);
        assert(trace.dma_hisr==0U && trace.dma_irqs==3U && (trace.dma_irq_flags&DMA_FLAG_HTIF2_6));
        assert(trace.dma_error==(mode==25U || mode>=27U ? HAL_DMA_ERROR_TE|HAL_DMA_ERROR_FE : HAL_DMA_ERROR_TE|HAL_DMA_ERROR_DME));
        mode=0U;assert(BSP_TfInit()==HAL_OK);assert(BSP_TfRead(buffer,0U,2U)==HAL_OK);BSP_TfGetTrace(&trace);
        assert(!trace.write && !trace.dma_error && !trace.dma_first_error && !trace.dma_irq_flags);
        BSP_TfClose();
    }
    {
        BspTfRxTrace trace;mode=29U;assert(BSP_TfInit()==HAL_OK);assert(BSP_TfRead(buffer,0U,2U)==HAL_OK);
        BSP_TfGetTrace(&trace);assert(trace.lba==1U && trace.dma_irq_flags==DMA_FLAG_TCIF2_6 && !trace.dma_first_error && !trace.dma_error);
        BSP_TfClose();
    }
    mode=0U;card_type=0U;assert(BSP_TfInit()==HAL_OK);assert(BSP_TfRead(buffer,3U,1U)==HAL_OK && buffer[0]==3U);
    before=reads;assert(BSP_TfRead(buffer,1023U,2U)!=HAL_OK && reads==before);
    assert(BSP_TfRead(buffer,0U,0U)!=HAL_OK && BSP_TfRead(NULL,0U,1U)!=HAL_OK);
    assert(BSP_TfRead(buffer,0U,0x10000000U)!=HAL_OK);BSP_TfClose();
    {
        uint32_t j;
        for (j=40U;j<=59U;++j)
        {
            BspTfRxTrace trace;uint32_t old_dma=dma_starts;mode=j;card_type=CARD_SDHC_SDXC;expected_write_sector=3U;assert(BSP_TfInit()==HAL_OK);
            assert(!BSP_TfWriteAllowed());before=writes;
            assert(BSP_TfWrite(buffer+1U,3U,1U)!=HAL_OK && writes==before);
            BSP_TfAllowWrite(1U);memset(buffer+1U,0x5a,512U);tick=0xfffffff0U;
            if (mode==56U) {s_rx.State=HAL_DMA_STATE_BUSY;}
            if (mode==57U) {s_rx.Instance->CR|=DMA_SxCR_EN;}
            if (mode==40U || mode==52U)
            {assert(BSP_TfWrite(buffer+1U,3U,1U)==HAL_OK && BSP_TfWriteAllowed());for (i=0U;i<512U;++i) {assert(last_tx[i]==0x5a);}}
            else {assert(BSP_TfWrite(buffer+1U,3U,mode==55U ? 2U : 1U)!=HAL_OK && !BSP_TfWriteAllowed());}
            BSP_TfGetTrace(&trace);assert(trace.write && trace.lba==(mode==55U ? 4U : 3U));
            assert(dma_starts==old_dma && trace.dma_irqs==0U && !trace.dma_done);
            if (mode==40U || mode==52U) {assert(trace.tx_words==128U && trace.data_end && trace.sd_dcount==0U);}
            if (mode==49U || mode==50U || mode==58U) {assert(trace.stage==BSP_TF_TX_BYTE_COUNT);}
            if (mode==47U || mode==48U) {assert(BSP_TfError()==HAL_SD_ERROR_TIMEOUT);}
            if (mode==52U) {assert(card_polls==3U);}
            BSP_TfClose();assert(!BSP_TfWriteAllowed());
            mode=0U;assert(BSP_TfInit()==HAL_OK);assert(BSP_TfRead(buffer,3U,1U)==HAL_OK);BSP_TfClose();
        }
        mode=0U;card_type=0U;expected_write_sector=3U;assert(BSP_TfInit()==HAL_OK);BSP_TfAllowWrite(1U);
        memset(buffer+1U,0x5a,512U);memset(buffer+513U,0xa5,512U);
        assert(BSP_TfWrite(buffer+1U,3U,2U)==HAL_OK);for (i=0U;i<512U;++i) {assert(last_tx[i]==0xa5);}
        before=writes;assert(BSP_TfWrite(buffer,1023U,2U)!=HAL_OK && writes==before);
        assert(BSP_TfWrite(NULL,3U,1U)!=HAL_OK && BSP_TfWrite(buffer,3U,0U)!=HAL_OK && writes==before);
        assert(BSP_TfRead(buffer,3U,1U)==HAL_OK);
        assert(s_rx.Init.Direction==DMA_PERIPH_TO_MEMORY);BSP_TfClose();
    }
    puts("Actual TF BSP: 20 IRQ/DMA/init/error scenarios incl PFCTRL counter, empty IRQ and short DMA + addressing/bounds/cleanup/tick wrap PASS (fake registers; no board).");
    puts("Actual TF BSP: 20 polling TX scenarios, bounded FIFO writes, DATAEND/error/DCOUNT/card-state gates, wrap timeout, locked-write rejection, SDSC address, unaligned/multi-sector/bounds and DMA RX retry PASS (fake registers; no board).");
    puts("DMA diagnostics: FE/DME/combined/TC+error, pre-HAL first-fault retention, IRQ accumulation and clean multi-sector retry PASS (fake registers; no board).");
    return 0;
}
