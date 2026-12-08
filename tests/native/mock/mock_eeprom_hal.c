#include "mock_eeprom_hal.h"
#include "ate_test_fixture.h"
#include "bsp_eeprom.h"
#include "bsp_uart.h"
#include <assert.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

I2C_TypeDef g_mock_i2c1;
uint8_t mock_eeprom[256];
uint32_t mock_tick,mock_uid0,mock_writes,mock_reads,mock_restore_writes,mock_invalid_writes;
MockEepromFault mock_fault;
static uint32_t s_error,s_busy_polls;
void MockEeprom_Reset(void)
{
    memcpy(mock_eeprom,ate_fixture_eeprom,sizeof(mock_eeprom));
    mock_tick=0U; mock_uid0=ATE_FIXTURE_UID0;
    mock_writes=mock_reads=mock_restore_writes=mock_invalid_writes=0U;
    s_error=s_busy_polls=0U; mock_fault=FAULT_NONE;
}
void HAL_GPIO_Init(void *port,GPIO_InitTypeDef *gpio) { (void)port;(void)gpio; }
void HAL_GPIO_WritePin(void *port,uint16_t pins,uint32_t value) { (void)port;(void)pins;(void)value; }
HAL_StatusTypeDef HAL_I2C_Init(I2C_HandleTypeDef *i2c) { (void)i2c;s_error=0U;return HAL_OK; }
uint32_t HAL_GetTick(void) { return mock_tick; }
void HAL_Delay(uint32_t ms) { mock_tick+=ms; }
uint32_t HAL_GetUIDw0(void) { return mock_uid0; }
uint32_t HAL_GetUIDw1(void) { return ATE_FIXTURE_UID1; }
uint32_t HAL_GetUIDw2(void) { return ATE_FIXTURE_UID2; }
uint32_t HAL_I2C_GetError(I2C_HandleTypeDef *i2c) { (void)i2c;return s_error; }
HAL_StatusTypeDef HAL_I2C_IsDeviceReady(I2C_HandleTypeDef *i2c,uint16_t addr,uint32_t trials,uint32_t timeout)
{
    (void)i2c;(void)timeout; assert(addr==0xA0U && trials>0U); ++mock_tick;
    if (mock_fault==FAULT_READY_FOREVER || s_busy_polls>0U)
    {
        if (s_busy_polls>0U) { --s_busy_polls; }
        s_error=HAL_I2C_ERROR_AF; return HAL_ERROR;
    }
    s_error=0U;return HAL_OK;
}
HAL_StatusTypeDef HAL_I2C_Mem_Read(I2C_HandleTypeDef *i2c,uint16_t addr,uint16_t offset,uint16_t size,uint8_t *data,uint16_t length,uint32_t timeout)
{
    (void)i2c;(void)timeout;assert(addr==0xA0U && size==I2C_MEMADD_SIZE_8BIT);
    assert((uint32_t)offset+length<=256U);++mock_reads;++mock_tick;
    if ((mock_fault==FAULT_BACKUP_READ && mock_reads==1U) ||
        (mock_fault==FAULT_PATTERN_READ && mock_reads==2U))
    { s_error=HAL_I2C_ERROR_TIMEOUT;return HAL_TIMEOUT; }
    memcpy(data,&mock_eeprom[offset],length);s_error=0U;return HAL_OK;
}
HAL_StatusTypeDef HAL_I2C_Mem_Write(I2C_HandleTypeDef *i2c,uint16_t addr,uint16_t offset,uint16_t size,uint8_t *data,uint16_t length,uint32_t timeout)
{
    uint8_t restoring;
    (void)i2c;(void)timeout;assert(addr==0xA0U && size==I2C_MEMADD_SIZE_8BIT);
    if (offset<0xE0U || (uint32_t)offset+length>0xE8U || length==0U ||
        offset/8U!=(offset+length-1U)/8U) { ++mock_invalid_writes;return HAL_ERROR; }
    ++mock_writes;++mock_tick;
    restoring=offset==0xE0U && length==8U && memcmp(data,&ate_fixture_eeprom[0xE0],8U)==0;
    if (restoring)
    {
        ++mock_restore_writes;
        if (mock_fault==FAULT_RESTORE_ALWAYS || (mock_fault==FAULT_RESTORE_ONCE && mock_restore_writes==1U))
        { s_error=HAL_I2C_ERROR_BERR;return HAL_ERROR; }
    }
    if (mock_fault==FAULT_PARTIAL_TIMEOUT && mock_writes==1U)
    { memcpy(&mock_eeprom[offset],data,3U);s_error=HAL_I2C_ERROR_TIMEOUT;return HAL_TIMEOUT; }
    if (mock_fault!=FAULT_WRITE_PROTECT) { memcpy(&mock_eeprom[offset],data,length); }
    if (mock_fault==FAULT_OUTSIDE_CORRUPTION && restoring) { mock_eeprom[0x34]=0x0BU; }
    s_busy_polls=2U;s_error=0U;return HAL_OK;
}
HAL_StatusTypeDef BSP_UartPrintf(const char *format,...)
{
    char line[192];int length;va_list args;
    va_start(args,format);length=vsnprintf(line,sizeof(line),format,args);va_end(args);
    assert(length>=0 && (unsigned int)length<sizeof(line));
    if (mock_fault==FAULT_LOG && strstr(line,"PATTERN_1 PASS")!=NULL) { return HAL_ERROR; }
    return HAL_OK;
}
