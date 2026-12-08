#ifndef APP_FLASH_CYCLE_H
#define APP_FLASH_CYCLE_H
#include "swd_host.h"
#include <stdint.h>
typedef SwdStatus (*FlashInvoke)(uint32_t operation,uint32_t address,const uint8_t *data,uint32_t bytes);
typedef struct
{
    const char *stage;
    uint32_t pending_flash,pending_controller,flash_restored,controller_restored;
    uint32_t initial_sr,initial_cr,initial_acr,last_sr,last_result,last_completed;
    uint32_t actual_crc,expected_crc,blank_crc,verified_bytes,first_nonblank;
    uint32_t erase_calls,program_calls,initial_blank,mutated;
    uint32_t log_failed;
    uint32_t initialization_requested,reference_match,initial_crc,initialization_verified;
    uint32_t file_bytes,file_crc_expected,file_crc_actual;
} FlashCycleReport;
SwdStatus App_FlashCycleRun(FlashInvoke invoke);
SwdStatus App_FlashCycleInitRun(FlashInvoke invoke);
SwdStatus App_FlashCycleFileRun(FlashInvoke invoke,const uint8_t *data,uint32_t bytes,uint32_t crc);
void App_FlashCycleReset(void);
SwdStatus App_FlashCycleRecover(FlashInvoke invoke);
void App_FlashCycleGetReport(FlashCycleReport *report);
void App_FlashCycleSetResult(uint32_t result,uint32_t sr,uint32_t completed);
uint8_t App_FlashCyclePending(void);
#endif
