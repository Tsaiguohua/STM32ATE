#include "bsp_eeprom.h"
#include "ate_config.h"
#include <string.h>

#if ATE_BOARD_ROLE != ATE_ROLE_TARGET_B
#error "bsp_eeprom.c is only built for TARGET_B."
#endif

static I2C_HandleTypeDef s_i2c;
static uint8_t s_initialized;

HAL_StatusTypeDef BSP_EepromInit(void)
{
    GPIO_InitTypeDef gpio = {0};
    HAL_StatusTypeDef status;

    s_initialized = 0U;
    __HAL_RCC_GPIOB_CLK_ENABLE();
    __HAL_RCC_I2C1_CLK_ENABLE();

    /* 开漏配合板载 4.7 kOhm 上拉，保持 PA13/PA14 调试口不变。 */
    HAL_GPIO_WritePin(GPIOB, GPIO_PIN_8 | GPIO_PIN_9, GPIO_PIN_SET);
    gpio.Pin = GPIO_PIN_8 | GPIO_PIN_9;
    gpio.Mode = GPIO_MODE_AF_OD;
    gpio.Pull = GPIO_PULLUP;
    gpio.Speed = GPIO_SPEED_FREQ_HIGH;
    gpio.Alternate = GPIO_AF4_I2C1;
    HAL_GPIO_Init(GPIOB, &gpio);

    __HAL_RCC_I2C1_FORCE_RESET();
    __HAL_RCC_I2C1_RELEASE_RESET();
    s_i2c.Instance = I2C1;
    s_i2c.Init.ClockSpeed = ATE_EEPROM_CLOCK_HZ;
    s_i2c.Init.DutyCycle = I2C_DUTYCYCLE_2;
    s_i2c.Init.OwnAddress1 = 0U;
    s_i2c.Init.AddressingMode = I2C_ADDRESSINGMODE_7BIT;
    s_i2c.Init.DualAddressMode = I2C_DUALADDRESS_DISABLE;
    s_i2c.Init.OwnAddress2 = 0U;
    s_i2c.Init.GeneralCallMode = I2C_GENERALCALL_DISABLE;
    s_i2c.Init.NoStretchMode = I2C_NOSTRETCH_DISABLE;
    /* 当前只有同步调用，重建控制器状态以便错误后人工重试。 */
    s_i2c.State = HAL_I2C_STATE_RESET;
    status = HAL_I2C_Init(&s_i2c);
    if (status == HAL_OK)
    {
        s_initialized = 1U;
    }
    return status;
}

HAL_StatusTypeDef BSP_EepromCheckReady(void)
{
    if (s_initialized == 0U)
    {
        return HAL_ERROR;
    }
    /* STM32 HAL 的 DevAddress 参数使用左移一位的地址。 */
    return HAL_I2C_IsDeviceReady(&s_i2c, BSP_EEPROM_ADDRESS_7BIT << 1U,
                                 ATE_EEPROM_READY_TRIALS, ATE_EEPROM_READY_MS);
}

HAL_StatusTypeDef BSP_EepromRead(uint16_t address, uint8_t *data, uint16_t length)
{
    if ((s_initialized == 0U) || (data == NULL) || (length == 0U) ||
        (address >= BSP_EEPROM_CAPACITY_BYTES) ||
        ((uint32_t)address + length > BSP_EEPROM_CAPACITY_BYTES))
    {
        return HAL_ERROR;
    }
    /* 8 位字地址 + repeated START + 顺序读；没有写入数据字节。 */
    return HAL_I2C_Mem_Read(&s_i2c, BSP_EEPROM_ADDRESS_7BIT << 1U,
                            address, I2C_MEMADD_SIZE_8BIT, data, length,
                            ATE_EEPROM_READ_MS);
}

uint32_t BSP_EepromGetError(void)
{
    return HAL_I2C_GetError(&s_i2c);
}

static HAL_StatusTypeDef wait_write_ready(void)
{
    uint32_t started = HAL_GetTick();
    HAL_StatusTypeDef status;

    do
    {
        status = HAL_I2C_IsDeviceReady(&s_i2c, BSP_EEPROM_ADDRESS_7BIT << 1U,
                                       1U, ATE_EEPROM_ACK_PROBE_MS);
        if (status == HAL_OK)
        {
            return HAL_OK;
        }
        if ((HAL_I2C_GetError(&s_i2c) &
             (HAL_I2C_ERROR_BERR | HAL_I2C_ERROR_ARLO | HAL_I2C_ERROR_OVR)) != 0U)
        {
            return HAL_ERROR;
        }
        if ((uint32_t)(HAL_GetTick() - started) >= ATE_EEPROM_ACK_WINDOW_MS)
        {
            return HAL_TIMEOUT;
        }
        HAL_Delay(ATE_EEPROM_ACK_DELAY_MS);
    } while (1);
}

HAL_StatusTypeDef BSP_EepromWriteTestArea(uint16_t address, const uint8_t *data, uint16_t length)
{
    uint8_t page[BSP_EEPROM_PAGE_BYTES];
    uint16_t chunk;
    uint16_t remaining = length;
    HAL_StatusTypeDef status;

    if ((s_initialized == 0U) || (data == NULL) || (length == 0U) ||
        (address < BSP_EEPROM_TEST_ADDRESS) ||
        ((uint32_t)address + length > BSP_EEPROM_TEST_ADDRESS + BSP_EEPROM_TEST_BYTES))
    {
        return HAL_ERROR;
    }
    while (remaining != 0U)
    {
        chunk = BSP_EEPROM_PAGE_BYTES - (address % BSP_EEPROM_PAGE_BYTES);
        if (chunk > remaining) { chunk = remaining; }
        status = wait_write_ready();
        if (status != HAL_OK) { return status; }
        memcpy(page, data, chunk);
        status = HAL_I2C_Mem_Write(&s_i2c, BSP_EEPROM_ADDRESS_7BIT << 1U,
                                   address, I2C_MEMADD_SIZE_8BIT, page, chunk,
                                   ATE_EEPROM_WRITE_MS);
        if (status != HAL_OK) { return status; }
        status = wait_write_ready();
        if (status != HAL_OK) { return status; }
        address += chunk;
        data += chunk;
        remaining -= chunk;
    }
    return HAL_OK;
}
