#include "bsp_panel.h"
#include "bsp_touch.h"
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#define CHECK(expr) do {if (!(expr)) {printf("FAIL line=%u: %s\n",(unsigned int)__LINE__,#expr);return 1;}}while(0)
#if defined(BSP_PANEL_FAULT_API)
#define FAULT_EXPECT(value) CHECK(BSP_PanelFaultCode()==(value))
#else
#define FAULT_EXPECT(value) ((void)0)
#endif
GPIO_TypeDef mock_a,mock_b,mock_c,mock_e,mock_f;
SPI_TypeDef mock_spi;
DMA_Stream_TypeDef mock_dma;
static uint32_t tick,primask,commands,aborts,dma_bytes;
static uint32_t pclk2=84000000U;
static uint32_t color_rows,color_attempts,color_bad,color_windows;
static uint8_t last_command;
static SPI_InitTypeDef actual_spi;
static DMA_HandleTypeDef *active_dma;
static uint8_t first_tx_prepared;
static const char *test;
/* Virtual CST816 is physically wired SCL=PA1, SDA=PA4, independent of driver macros. */
enum {WRITE_BITS,WRITE_ACK,READ_BITS,READ_ACK};
static uint8_t scl=1U,sda=1U,active,phase,bits,byte,expect_address,expect_register;
static uint8_t is_read,ack_clock,ack_good,slave_level=1U,reg,read_index;
static uint32_t address_writes,address_reads;
static uint8_t device_byte(void)
{
    static const uint8_t point[6]={0U,1U,0U,120U,0U,140U};
    if (reg==0xA7U) {return 0xB5U;}
    if (reg>=1U && reg<=6U) {return point[reg-1U];}
    return 0U;
}
static void process_byte(void)
{
    if (expect_address)
    {
        is_read=byte&1U;ack_good=(byte>>1U)==0x15U && strcmp(test,"touch_nack");expect_address=0U;
        if (is_read) {++address_reads;}else {++address_writes;expect_register=1U;}
    }
    else {ack_good=strcmp(test,"touch_nack")!=0;if (expect_register) {reg=byte;expect_register=0U;}}
}
static void clock_edge(uint8_t high)
{
    if (!active) {scl=high;return;}
    if (high && !scl)
    {
        if (phase==WRITE_BITS) {byte=(uint8_t)((byte<<1U)|sda);if (++bits==8U) {process_byte();phase=WRITE_ACK;ack_clock=0U;}}
        else if (phase==WRITE_ACK) {slave_level=!ack_good;ack_clock=1U;}
        else if (phase==READ_BITS) {slave_level=(uint8_t)((device_byte()>>(7U-read_index))&1U);}
        else {ack_good=!sda;ack_clock=1U;}
    }
    else if (!high && scl)
    {
        if (phase==WRITE_ACK && ack_clock)
        {phase=is_read ? READ_BITS : WRITE_BITS;bits=byte=read_index=ack_clock=0U;}
        else if (phase==READ_BITS) {if (++read_index==8U) {phase=READ_ACK;ack_clock=0U;}}
        else if (phase==READ_ACK && ack_clock) {++reg;read_index=0U;phase=ack_good ? READ_BITS : WRITE_BITS;ack_clock=0U;}
    }
    scl=high;
}
uint32_t HAL_GetTick(void) {return tick;}
uint32_t HAL_RCC_GetPCLK2Freq(void) {return pclk2;}
void HAL_Delay(uint32_t ms) {tick+=ms;}
uint32_t __get_PRIMASK(void) {return primask;}
void __disable_irq(void) {primask=1U;}
void __set_PRIMASK(uint32_t value) {primask=value;}
void HAL_GPIO_Init(GPIO_TypeDef *port,GPIO_InitTypeDef *init)
{if (init->Mode==GPIO_MODE_AF_PP) {port->af_mask|=init->Pin;}}
void HAL_GPIO_WritePin(GPIO_TypeDef *port,uint32_t pin,GPIO_PinState state)
{
    uint8_t high=state==GPIO_PIN_SET;
    if (port==GPIOA && pin==GPIO_PIN_1) {clock_edge(high);}
    if (port==GPIOA && pin==GPIO_PIN_4)
    {
        if (scl && sda!=high)
        {
            if (!high) {active=1U;phase=WRITE_BITS;bits=byte=ack_clock=0U;expect_address=1U;is_read=0U;}
            else {active=0U;}
        }
        sda=high;
    }
    if (high) {port->odr|=pin;}else {port->odr&=~pin;}
}
GPIO_PinState HAL_GPIO_ReadPin(GPIO_TypeDef *port,uint32_t pin)
{
    if (port==GPIOA && pin==GPIO_PIN_1) {return scl ? GPIO_PIN_SET : GPIO_PIN_RESET;}
    if (port==GPIOA && pin==GPIO_PIN_4) {return slave_level ? GPIO_PIN_SET : GPIO_PIN_RESET;}
    return GPIO_PIN_SET;
}
HAL_StatusTypeDef HAL_SPI_Init(SPI_HandleTypeDef *spi)
{actual_spi=spi->Init;mock_spi.SR=SPI_FLAG_TXE;return HAL_OK;}
HAL_StatusTypeDef HAL_SPI_Transmit(SPI_HandleTypeDef *spi,uint8_t *data,uint16_t bytes,uint32_t timeout)
{
    (void)timeout;
    if (commands++==0U) {first_tx_prepared=(spi->Instance->CR1&SPI_CR1_SPE)!=0U;}
    SET_BIT(spi->Instance->CR1,SPI_CR1_SPE|SPI_CR1_BIDIOE);
    if (bytes==1U && !(mock_b.odr&GPIO_PIN_10)) {last_command=data[0];}
    if (!strcmp(test,"static_rgb") || !strcmp(test,"static_error"))
    {
        if (bytes==4U && (mock_b.odr&GPIO_PIN_10) && (last_command==0x2AU || last_command==0x2BU))
        {
            static const uint8_t x[4]={0U,0U,0U,239U},y[4]={0U,20U,1U,43U};
            if (memcmp(data,last_command==0x2AU ? x : y,4U)) {++color_bad;}++color_windows;
        }
        if (bytes==480U)
        {
            uint32_t x;uint16_t color;++color_attempts;
            if (!(mock_b.odr&GPIO_PIN_10) || (mock_b.odr&GPIO_PIN_11) || last_command!=0x2CU) {++color_bad;}
            for (x=0U;x<240U;++x)
            {color=x<80U ? 0xF800U : (x<160U ? 0x07E0U : 0x001FU);if (data[x*2U]!=(uint8_t)(color>>8U) || data[x*2U+1U]!=(uint8_t)color) {++color_bad;}}
            if (!strcmp(test,"static_error") && color_rows==3U) {return HAL_TIMEOUT;}
            ++color_rows;
        }
    }
    return !strcmp(test,"command_fail") ? HAL_TIMEOUT : HAL_OK;
}
HAL_StatusTypeDef HAL_DMA_Init(DMA_HandleTypeDef *dma) {active_dma=dma;return HAL_OK;}
HAL_StatusTypeDef HAL_DMA_Start_IT(DMA_HandleTypeDef *dma,uint32_t source,uint32_t dest,uint32_t bytes)
{(void)source;(void)dest;dma->Instance->NDTR=bytes;dma_bytes=bytes;return !strcmp(test,"dma_start_fail") ? HAL_ERROR : HAL_OK;}
HAL_StatusTypeDef HAL_DMA_Abort(DMA_HandleTypeDef *dma) {(void)dma;++aborts;return HAL_OK;}
void HAL_DMA_IRQHandler(DMA_HandleTypeDef *dma)
{dma->Instance->NDTR=0U;if (!strcmp(test,"dma_error")) {dma->XferErrorCallback(dma);}else {dma->XferCpltCallback(dma);}}
void HAL_NVIC_SetPriority(uint32_t irq,uint32_t priority,uint32_t sub) {(void)irq;(void)priority;(void)sub;}
void HAL_NVIC_ClearPendingIRQ(uint32_t irq) {(void)irq;}
void HAL_NVIC_EnableIRQ(uint32_t irq) {(void)irq;}
int main(int argc,char **argv)
{
    uint8_t id=0U;uint16_t pixels[4]={0U};BspTouchPoint point;
    CHECK(argc==2);test=argv[1];
    if (!strncmp(test,"touch_",6U))
    {
        uint8_t ok=BSP_TouchInit(&id);
        if (!strcmp(test,"touch_nack")) {CHECK(!ok);}
        else {CHECK(ok && id==0xB5U && address_writes>=2U && address_reads==1U);tick+=200U;CHECK(BSP_TouchRead(&point)==1U);CHECK(point.pressed && point.x==120U && point.y==140U);}
        printf("Actual touch BSP %s PASS (virtual I2C device on PA1/PA4)\n",test);return 0;
    }
    if (!strcmp(test,"command_fail")) {CHECK(BSP_PanelInit()==HAL_TIMEOUT);FAULT_EXPECT(BSP_PANEL_FAULT_COMMAND);puts("Actual panel BSP command-fail PASS");return 0;}
    CHECK(BSP_PanelInit()==HAL_OK);
#if defined(BSP_PANEL_STATIC_API)
    if (!strncmp(test,"static_",7U))
    {
        uint32_t rows=99U;HAL_StatusTypeDef status;
        if (!strcmp(test,"static_busy"))
        {CHECK(BSP_PanelFlush(0U,0U,1U,1U,pixels)==HAL_OK);CHECK(BSP_PanelColorTest(&rows)==HAL_BUSY && rows==0U);}
        else
        {
            status=BSP_PanelColorTest(&rows);CHECK(!color_bad && color_windows==2U && !dma_bytes && (mock_b.odr&GPIO_PIN_11));
            if (!strcmp(test,"static_error")) {CHECK(status==HAL_TIMEOUT && rows==3U && color_rows==3U && color_attempts==4U);FAULT_EXPECT(BSP_PANEL_FAULT_COMMAND);}
            else {CHECK(status==HAL_OK && rows==280U && color_rows==280U && color_attempts==280U);CHECK(rows*480U==134400U);}
        }
        printf("Actual panel static %s PASS (polling wire bytes/window/ownership, not board)\n",test);return 0;
    }
#endif
    if (!strcmp(test,"pin_contract")) {CHECK((mock_a.af_mask&(GPIO_PIN_5|GPIO_PIN_7))==(GPIO_PIN_5|GPIO_PIN_7));CHECK((mock_b.af_mask&(GPIO_PIN_3|GPIO_PIN_5))==0U);CHECK(mock_b.odr&GPIO_PIN_14);}
    else if (!strcmp(test,"mode_contract")) {CHECK(actual_spi.CLKPolarity==SPI_POLARITY_HIGH && actual_spi.CLKPhase==SPI_PHASE_2EDGE);}
    else if (!strcmp(test,"clock_prepared"))
    {
        CHECK(first_tx_prepared);
#if defined(BSP_PANEL_CLOCK_API)
        CHECK(actual_spi.BaudRatePrescaler==SPI_BAUDRATEPRESCALER_64);
        CHECK(BSP_PanelSpiClockHz()==1312500U);
        pclk2=42000000U;CHECK(BSP_PanelSpiClockHz()==656250U);
#endif
    }
    else if (!strcmp(test,"bounds")) {CHECK(BSP_PanelFlush(0,0,240,0,pixels)==HAL_ERROR);CHECK(dma_bytes==0U);FAULT_EXPECT(BSP_PANEL_FAULT_AREA);}
    else
    {
        HAL_StatusTypeDef status=BSP_PanelFlush(0,0,1,1,pixels);
        if (!strcmp(test,"dma_start_fail")) {CHECK(status==HAL_ERROR && (mock_b.odr&GPIO_PIN_11));FAULT_EXPECT(BSP_PANEL_FAULT_DMA_START);}
        else
        {
            CHECK(status==HAL_OK && dma_bytes==8U && !(mock_b.odr&GPIO_PIN_11));
            if (!strcmp(test,"dma_timeout")) {tick+=200U;CHECK(BSP_PanelPoll()==-1 && aborts==1U && !(mock_b.odr&GPIO_PIN_15));FAULT_EXPECT(BSP_PANEL_FAULT_DMA_TIMEOUT);}
            else
            {
                CHECK(active_dma!=NULL);BSP_PanelDmaIRQ();
                if (!strcmp(test,"dma_error")) {CHECK(BSP_PanelPoll()==-1 && aborts==1U);FAULT_EXPECT(BSP_PANEL_FAULT_DMA_ERROR);}
                else {mock_spi.SR|=SPI_FLAG_BSY;CHECK(BSP_PanelPoll()==0);mock_spi.SR&=~SPI_FLAG_BSY;CHECK(BSP_PanelPoll()==1 && (mock_b.odr&GPIO_PIN_11));}
            }
        }
    }
    printf("Actual panel BSP %s PASS (HAL/register model, not board)\n",test);return 0;
}
