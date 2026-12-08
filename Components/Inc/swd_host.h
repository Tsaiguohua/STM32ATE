#ifndef SWD_HOST_H
#define SWD_HOST_H

#include <stdint.h>

typedef enum
{
    SWD_OK = 0,
    SWD_ARGUMENT,
    SWD_WAIT_TIMEOUT,
    SWD_FAULT,
    SWD_PROTOCOL,
    SWD_PARITY,
    SWD_POWER_TIMEOUT,
    SWD_UNSUPPORTED,
    SWD_NOT_CONNECTED,
    SWD_STATE_TIMEOUT,
    SWD_STICKY_ERROR,
    SWD_VERIFY_MISMATCH,
    SWD_CORE_RESET,
    SWD_CORE_CONTEXT,
    SWD_FLASH_GUARD,
    SWD_FLASH_NOT_BLANK,
    SWD_FLASH_OPERATION
} SwdStatus;

typedef struct
{
    uint32_t transfers;
    uint32_t waits;
    uint32_t faults;
    uint32_t parity_errors;
    uint32_t protocol_errors;
    uint32_t last_ack;
    uint32_t first_valid,first_status,first_transfer,first_ack,first_ap,first_read,first_reg;
    uint32_t first_mem_valid,first_mem_write,first_mem_addr;
} SwdStats;

#define SWD_DHCSR_ADDRESS 0xE000EDF0U
#define SWD_DHCSR_HALT_STATUS (1U << 17U)
#define SWD_DHCSR_DEBUG_ENABLE 1U

void Swd_Init(void);
/* 原始DP/AP事务，address只能是0/4/8/C；仅WAIT可自动重试。 */
SwdStatus Swd_Transfer(uint8_t ap, uint8_t read, uint8_t address, uint32_t *value);
SwdStatus Swd_Connect(uint32_t *dp_id, uint32_t *ap_id);
void Swd_Close(void);
/* Pending core recovery: release pins without dropping DP power requests. */
void Swd_CloseRetainDebug(void);
SwdStatus Swd_Read32(uint32_t address, uint32_t *value);
SwdStatus Swd_Write32(uint32_t address, uint32_t value);
SwdStatus Swd_ReadWords(uint32_t address, uint32_t *values, uint32_t count);
SwdStatus Swd_WriteWords(uint32_t address, const uint32_t *values, uint32_t count);
SwdStatus Swd_Halt(void);
SwdStatus Swd_Resume(uint32_t original_debug_enable);
void Swd_GetStats(SwdStats *stats);
const char *Swd_StatusName(SwdStatus status);

#endif
