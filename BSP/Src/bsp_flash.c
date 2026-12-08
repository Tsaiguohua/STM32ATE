#include "bsp_flash.h"
#include "bsp_board.h"
#include "ate_config.h"

#if ATE_BOARD_ROLE != ATE_ROLE_TARGET_B
#error "bsp_flash.c is only built for TARGET_B."
#endif

#define FLASH_JEDEC_ID_COMMAND   0x9FU
#define FLASH_DUMMY_BYTE         0xFFU
#define FLASH_ID_FRAME_BYTES     4U

static SPI_HandleTypeDef s_spi;
static uint8_t s_initialized;

HAL_StatusTypeDef BSP_FlashInit(void)
{
    GPIO_InitTypeDef gpio = {0};
    HAL_StatusTypeDef status;

    s_initialized = 0U;
    __HAL_RCC_GPIOB_CLK_ENABLE();
    __HAL_RCC_SPI1_CLK_ENABLE();

    /* CS 默认拉高；PB3/PB4 改为 SPI AF5，PA13/PA14 继续用于 SWD。 */
    HAL_GPIO_WritePin(BSP_FLASH_CS_PORT, BSP_FLASH_CS_PIN, GPIO_PIN_SET);
    gpio.Pin = BSP_FLASH_CS_PIN;
    gpio.Mode = GPIO_MODE_OUTPUT_PP;
    gpio.Pull = GPIO_NOPULL;
    gpio.Speed = GPIO_SPEED_FREQ_LOW;
    HAL_GPIO_Init(BSP_FLASH_CS_PORT, &gpio);

    gpio.Pin = GPIO_PIN_3 | GPIO_PIN_4 | GPIO_PIN_5;
    gpio.Mode = GPIO_MODE_AF_PP;
    gpio.Speed = GPIO_SPEED_FREQ_HIGH;
    gpio.Alternate = GPIO_AF5_SPI1;
    HAL_GPIO_Init(GPIOB, &gpio);

    s_spi.Instance = SPI1;
    s_spi.Init.Mode = SPI_MODE_MASTER;
    s_spi.Init.Direction = SPI_DIRECTION_2LINES;
    s_spi.Init.DataSize = SPI_DATASIZE_8BIT;
    s_spi.Init.CLKPolarity = SPI_POLARITY_LOW;
    s_spi.Init.CLKPhase = SPI_PHASE_1EDGE;
    s_spi.Init.NSS = SPI_NSS_SOFT;
    /* PCLK2=84 MHz，分频 128 后约 656 kHz，先用低速验证。 */
    s_spi.Init.BaudRatePrescaler = SPI_BAUDRATEPRESCALER_128;
    s_spi.Init.FirstBit = SPI_FIRSTBIT_MSB;
    s_spi.Init.TIMode = SPI_TIMODE_DISABLE;
    s_spi.Init.CRCCalculation = SPI_CRCCALCULATION_DISABLE;
    s_spi.Init.CRCPolynomial = 7U;
    status = HAL_SPI_Init(&s_spi);
    if (status == HAL_OK)
    {
        s_initialized = 1U;
    }
    return status;
}

HAL_StatusTypeDef BSP_FlashReadJedecId(BspFlashJedecId *id)
{
    uint8_t tx[FLASH_ID_FRAME_BYTES] = {
        FLASH_JEDEC_ID_COMMAND, FLASH_DUMMY_BYTE, FLASH_DUMMY_BYTE, FLASH_DUMMY_BYTE
    };
    uint8_t rx[FLASH_ID_FRAME_BYTES] = {0};
    HAL_StatusTypeDef status;

    if ((id == NULL) || (s_initialized == 0U))
    {
        return HAL_ERROR;
    }

    HAL_GPIO_WritePin(BSP_FLASH_CS_PORT, BSP_FLASH_CS_PIN, GPIO_PIN_RESET);
    status = HAL_SPI_TransmitReceive(&s_spi, tx, rx,
                                     FLASH_ID_FRAME_BYTES, ATE_FLASH_TRANSFER_MS);
    /* 正常、错误和超时都结束同一次事务，避免片选一直有效。 */
    HAL_GPIO_WritePin(BSP_FLASH_CS_PORT, BSP_FLASH_CS_PIN, GPIO_PIN_SET);
    if (status == HAL_OK)
    {
        /* 第一个字节对应命令阶段，后续三个字节才是 JEDEC ID。 */
        id->manufacturer = rx[1];
        id->memory_type = rx[2];
        id->capacity = rx[3];
    }
    return status;
}

uint32_t BSP_FlashGetClockHz(void)
{
    uint32_t encoding = (s_spi.Init.BaudRatePrescaler & SPI_CR1_BR) >> SPI_CR1_BR_Pos;
    return HAL_RCC_GetPCLK2Freq() / (2U << encoding);
}

uint32_t BSP_FlashGetError(void)
{
    return HAL_SPI_GetError(&s_spi);
}
