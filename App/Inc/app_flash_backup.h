#ifndef APP_FLASH_BACKUP_H
#define APP_FLASH_BACKUP_H
#include "swd_host.h"

#define ATE_DUMP_BLOCK_BYTES 32U
#define ATE_DUMP_PASSES 2U
#define ATE_DUMP_BUDGET_MS 120000U

typedef enum
{
    FLASH_BACKUP_NOT_RUN = 0,
    FLASH_BACKUP_PASS,
    FLASH_BACKUP_FAILED,
    FLASH_BACKUP_REFUSED,
    FLASH_BACKUP_LOG_FAILED
} FlashBackupResult;

typedef struct
{
    FlashBackupResult result;
    SwdStatus status;
    const char *stage;
    uint32_t session;
    uint32_t bytes[ATE_DUMP_PASSES];
    uint32_t crc[ATE_DUMP_PASSES];
    uint32_t completed_passes;
    uint32_t log_failed;
    uint32_t elapsed_ms;
} FlashBackupReport;

FlashBackupResult App_FlashBackupRun(void);
void App_FlashBackupGetReport(FlashBackupReport *report);
#endif
