#ifndef MOCK_EEPROM_CONTROL_H
#define MOCK_EEPROM_CONTROL_H
#include "stm32f4xx_hal.h"

typedef enum {
    FAULT_NONE, FAULT_WRITE_PROTECT, FAULT_PARTIAL_TIMEOUT,
    FAULT_RESTORE_ONCE, FAULT_RESTORE_ALWAYS, FAULT_OUTSIDE_CORRUPTION,
    FAULT_BACKUP_READ, FAULT_PATTERN_READ, FAULT_LOG,
    FAULT_READY_FOREVER
} MockEepromFault;
extern uint8_t mock_eeprom[256];
extern uint32_t mock_tick,mock_uid0,mock_writes,mock_reads,mock_restore_writes;
extern uint32_t mock_invalid_writes;
extern MockEepromFault mock_fault;
void MockEeprom_Reset(void);
#endif
