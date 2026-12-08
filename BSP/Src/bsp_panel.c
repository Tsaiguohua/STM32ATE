#include "bsp_panel.h"
#include "bsp_board.h"
#include "bsp_panel_pins.h"
static SPI_HandleTypeDef s_spi;
static DMA_HandleTypeDef s_dma;
static volatile uint8_t s_irq_done,s_irq_error;
static uint8_t s_busy,s_ready;
static uint32_t s_started;
static BspPanelFault s_fault;
#define CS(v) HAL_GPIO_WritePin(GPIOB,GPIO_PIN_11,(v))
#define DC(v) HAL_GPIO_WritePin(GPIOB,GPIO_PIN_10,(v))
static void dma_done(DMA_HandleTypeDef *dma) {(void)dma;s_irq_done=1U;}
static void dma_error(DMA_HandleTypeDef *dma) {(void)dma;s_irq_error=1U;}
static HAL_StatusTypeDef command(uint8_t cmd,const uint8_t *data,uint16_t count)
{
    HAL_StatusTypeDef st;CS(GPIO_PIN_RESET);DC(GPIO_PIN_RESET);
    st=HAL_SPI_Transmit(&s_spi,&cmd,1U,20U);
    if (st==HAL_OK && count!=0U) {DC(GPIO_PIN_SET);st=HAL_SPI_Transmit(&s_spi,(uint8_t *)data,count,20U);}
    CS(GPIO_PIN_SET);if (st!=HAL_OK) {s_fault=BSP_PANEL_FAULT_COMMAND;}return st;
}
HAL_StatusTypeDef BSP_PanelInit(void)
{
    GPIO_InitTypeDef gpio={0};uint32_t n;HAL_StatusTypeDef st;
    static const uint8_t sequence[][7]={
        {0x36,1,0x00},{0x3A,1,0x05},{0xB2,5,0x0C,0x0C,0x00,0x33,0x33},
        {0xB7,1,0x35},{0xBB,1,0x19},{0xC0,1,0x2C},{0xC2,1,0x01},
        {0xC3,1,0x12},{0xC4,1,0x20},{0xC6,1,0x0F},{0xD0,2,0xA4,0xA1},
        {0x21,0},{0x13,0},{0x29,0}
    };
    if (s_busy!=0U) {return HAL_BUSY;}s_ready=0U;s_fault=BSP_PANEL_FAULT_NONE;
    __HAL_RCC_GPIOA_CLK_ENABLE();__HAL_RCC_GPIOB_CLK_ENABLE();__HAL_RCC_GPIOC_CLK_ENABLE();__HAL_RCC_SPI1_CLK_ENABLE();__HAL_RCC_DMA2_CLK_ENABLE();
    /* LCD沿用原手表PA5/PA7。板载NOR的PB14全程保持未选中。 */
    HAL_GPIO_WritePin(GPIOB,GPIO_PIN_10|GPIO_PIN_11|BSP_FLASH_CS_PIN,GPIO_PIN_SET);
    HAL_GPIO_WritePin(GPIOB,GPIO_PIN_15,GPIO_PIN_RESET);
    gpio.Pin=GPIO_PIN_10|GPIO_PIN_11|GPIO_PIN_15|BSP_FLASH_CS_PIN;
    gpio.Mode=GPIO_MODE_OUTPUT_PP;gpio.Pull=GPIO_NOPULL;gpio.Speed=GPIO_SPEED_FREQ_LOW;HAL_GPIO_Init(GPIOB,&gpio);
    HAL_GPIO_WritePin(GPIOC,GPIO_PIN_3,GPIO_PIN_SET);gpio.Pin=GPIO_PIN_3;HAL_GPIO_Init(GPIOC,&gpio);
    gpio.Pin=BSP_LCD_SPI_PINS;gpio.Mode=GPIO_MODE_AF_PP;gpio.Alternate=GPIO_AF5_SPI1;
    gpio.Speed=GPIO_SPEED_FREQ_HIGH;HAL_GPIO_Init(BSP_LCD_SPI_GPIO,&gpio);
    s_spi.Instance=SPI1;s_spi.Init.Mode=SPI_MODE_MASTER;s_spi.Init.Direction=SPI_DIRECTION_1LINE;
    s_spi.Init.DataSize=SPI_DATASIZE_8BIT;s_spi.Init.CLKPolarity=BSP_LCD_SPI_POLARITY;s_spi.Init.CLKPhase=BSP_LCD_SPI_PHASE;
    s_spi.Init.NSS=SPI_NSS_SOFT;s_spi.Init.BaudRatePrescaler=SPI_BAUDRATEPRESCALER_64;
    s_spi.Init.FirstBit=SPI_FIRSTBIT_MSB;s_spi.Init.TIMode=SPI_TIMODE_DISABLE;s_spi.Init.CRCCalculation=SPI_CRCCALCULATION_DISABLE;
    s_spi.Init.CRCPolynomial=7U;st=HAL_SPI_Init(&s_spi);if (st!=HAL_OK) {return st;}
    /* CS高时先准备Mode3空闲高电平，第一条命令不承担首次使能的时钟转换。 */
    SPI_1LINE_TX(&s_spi);__HAL_SPI_ENABLE(&s_spi);
    s_dma.Instance=DMA2_Stream3;s_dma.Init.Channel=DMA_CHANNEL_3;s_dma.Init.Direction=DMA_MEMORY_TO_PERIPH;
    s_dma.Init.PeriphInc=DMA_PINC_DISABLE;s_dma.Init.MemInc=DMA_MINC_ENABLE;
    s_dma.Init.PeriphDataAlignment=DMA_PDATAALIGN_BYTE;s_dma.Init.MemDataAlignment=DMA_MDATAALIGN_BYTE;
    s_dma.Init.Mode=DMA_NORMAL;s_dma.Init.Priority=DMA_PRIORITY_LOW;s_dma.Init.FIFOMode=DMA_FIFOMODE_DISABLE;
    st=HAL_DMA_Init(&s_dma);if (st!=HAL_OK) {return st;}
    __HAL_LINKDMA(&s_spi,hdmatx,s_dma);
    /* DMA IRQ只通知；SPI尾部BSY在任务中检查，避免IRQ内等待低优先级SysTick。 */
    s_dma.XferCpltCallback=dma_done;s_dma.XferErrorCallback=dma_error;
    HAL_NVIC_SetPriority(DMA2_Stream3_IRQn,7U,0U);HAL_NVIC_ClearPendingIRQ(DMA2_Stream3_IRQn);HAL_NVIC_EnableIRQ(DMA2_Stream3_IRQn);
    HAL_Delay(500U);HAL_GPIO_WritePin(GPIOC,GPIO_PIN_3,GPIO_PIN_RESET);HAL_Delay(250U);
    HAL_GPIO_WritePin(GPIOC,GPIO_PIN_3,GPIO_PIN_SET);HAL_Delay(250U);
    st=command(0x01U,NULL,0U);if (st!=HAL_OK) {return st;}HAL_Delay(150U);
    st=command(0x11U,NULL,0U);if (st!=HAL_OK) {return st;}HAL_Delay(150U);
    for (n=0U;n<sizeof(sequence)/sizeof(sequence[0]);++n)
    {st=command(sequence[n][0],&sequence[n][2],sequence[n][1]);if (st!=HAL_OK) {return st;}}
    HAL_Delay(100U);s_ready=1U;HAL_GPIO_WritePin(GPIOB,GPIO_PIN_15,GPIO_PIN_SET);return HAL_OK;
}
HAL_StatusTypeDef BSP_PanelFlush(uint16_t x1,uint16_t y1,uint16_t x2,uint16_t y2,const uint16_t *pixels)
{
    uint8_t window[4],cmd=0x2CU;uint32_t bytes;HAL_StatusTypeDef st;
    if (!s_ready || s_busy) {return HAL_BUSY;}
    if (pixels==NULL || x1>x2 || y1>y2 || x2>=BSP_PANEL_WIDTH || y2>=BSP_PANEL_HEIGHT) {s_fault=BSP_PANEL_FAULT_AREA;return HAL_ERROR;}
    bytes=(uint32_t)(x2-x1+1U)*(y2-y1+1U)*2U;
    if (bytes>BSP_PANEL_WIDTH*BSP_PANEL_LINES*2U) {s_fault=BSP_PANEL_FAULT_AREA;return HAL_ERROR;}
    window[0]=(uint8_t)(x1>>8U);window[1]=(uint8_t)x1;window[2]=(uint8_t)(x2>>8U);window[3]=(uint8_t)x2;
    st=command(0x2AU,window,4U);if (st!=HAL_OK) {return st;}
    y1+=BSP_PANEL_Y_OFFSET;y2+=BSP_PANEL_Y_OFFSET;window[0]=(uint8_t)(y1>>8U);window[1]=(uint8_t)y1;window[2]=(uint8_t)(y2>>8U);window[3]=(uint8_t)y2;
    st=command(0x2BU,window,4U);if (st!=HAL_OK) {return st;}
    CS(GPIO_PIN_RESET);DC(GPIO_PIN_RESET);st=HAL_SPI_Transmit(&s_spi,&cmd,1U,20U);
    if (st!=HAL_OK) {s_fault=BSP_PANEL_FAULT_COMMAND;CS(GPIO_PIN_SET);return st;}
    DC(GPIO_PIN_SET);s_irq_done=s_irq_error=0U;s_started=HAL_GetTick();s_busy=1U;
    st=HAL_DMA_Start_IT(&s_dma,(uint32_t)pixels,(uint32_t)&SPI1->DR,bytes);
    if (st==HAL_OK) {__HAL_SPI_ENABLE(&s_spi);SET_BIT(SPI1->CR2,SPI_CR2_TXDMAEN);}
    if (st!=HAL_OK) {s_fault=BSP_PANEL_FAULT_DMA_START;s_busy=0U;CS(GPIO_PIN_SET);}return st;
}
int BSP_PanelPoll(void)
{
    if (!s_busy) {return 1;}
    if (s_irq_error || (uint32_t)(HAL_GetTick()-s_started)>=BSP_PANEL_DMA_TIMEOUT_MS)
    {
        s_fault=s_irq_error ? BSP_PANEL_FAULT_DMA_ERROR : BSP_PANEL_FAULT_DMA_TIMEOUT;
        CLEAR_BIT(SPI1->CR2,SPI_CR2_TXDMAEN);(void)HAL_DMA_Abort(&s_dma);__HAL_SPI_DISABLE(&s_spi);
        s_busy=0U;s_ready=0U;CS(GPIO_PIN_SET);
        HAL_GPIO_WritePin(GPIOB,GPIO_PIN_15,GPIO_PIN_RESET);return -1;
    }
    if (!s_irq_done || __HAL_SPI_GET_FLAG(&s_spi,SPI_FLAG_BSY)!=RESET || __HAL_SPI_GET_FLAG(&s_spi,SPI_FLAG_TXE)==RESET) {return 0;}
    CLEAR_BIT(SPI1->CR2,SPI_CR2_TXDMAEN);s_busy=0U;CS(GPIO_PIN_SET);return 1;
}
void BSP_PanelDmaIRQ(void) {HAL_DMA_IRQHandler(&s_dma);}
uint32_t BSP_PanelFaultCode(void) {return (uint32_t)s_fault;}
uint32_t BSP_PanelSpiClockHz(void)
{
    uint32_t shift=(s_spi.Init.BaudRatePrescaler>>SPI_CR1_BR_Pos)+1U;
    return HAL_RCC_GetPCLK2Freq()>>shift;
}
HAL_StatusTypeDef BSP_PanelColorTest(uint32_t *rows_sent)
{
    static uint8_t line[BSP_PANEL_WIDTH*2U];
    uint8_t window[4],cmd=0x2CU;uint32_t x,y;uint16_t color;
    uint16_t y2=BSP_PANEL_Y_OFFSET+BSP_PANEL_HEIGHT-1U;HAL_StatusTypeDef st;
    if (rows_sent!=NULL) {*rows_sent=0U;}
    if (!s_ready || s_busy) {return HAL_BUSY;}
    for (x=0U;x<BSP_PANEL_WIDTH;++x)
    {
        color=x<BSP_PANEL_WIDTH/3U ? 0xF800U : (x<BSP_PANEL_WIDTH*2U/3U ? 0x07E0U : 0x001FU);
        line[x*2U]=(uint8_t)(color>>8U);line[x*2U+1U]=(uint8_t)color;
    }
    window[0]=0U;window[1]=0U;window[2]=(uint8_t)((BSP_PANEL_WIDTH-1U)>>8U);window[3]=(uint8_t)(BSP_PANEL_WIDTH-1U);
    st=command(0x2AU,window,4U);if (st!=HAL_OK) {return st;}
    window[0]=(uint8_t)(BSP_PANEL_Y_OFFSET>>8U);window[1]=(uint8_t)BSP_PANEL_Y_OFFSET;
    window[2]=(uint8_t)(y2>>8U);window[3]=(uint8_t)y2;
    st=command(0x2BU,window,4U);if (st!=HAL_OK) {return st;}
    CS(GPIO_PIN_RESET);DC(GPIO_PIN_RESET);st=HAL_SPI_Transmit(&s_spi,&cmd,1U,20U);DC(GPIO_PIN_SET);
    for (y=0U;st==HAL_OK && y<BSP_PANEL_HEIGHT;++y)
    {
        st=HAL_SPI_Transmit(&s_spi,line,sizeof(line),20U);
        if (st==HAL_OK && rows_sent!=NULL) {++*rows_sent;}
    }
    CS(GPIO_PIN_SET);if (st!=HAL_OK) {s_fault=BSP_PANEL_FAULT_COMMAND;}return st;
}
