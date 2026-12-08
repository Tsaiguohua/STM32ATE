#ifndef APP_EEPROM_TEST_H
#define APP_EEPROM_TEST_H

#include <stdint.h>

typedef enum
{
    EEPROM_TEST_NOT_RUN = 0,
    EEPROM_TEST_PASS,
    EEPROM_TEST_PASS_RECOVERED,
    EEPROM_TEST_FAILED,
    EEPROM_TEST_RESTORE_FAILED,
    EEPROM_TEST_RESTORED,
    EEPROM_TEST_REFUSED,
    EEPROM_TEST_LOG_FAILED
} EepromTestResult;

typedef struct
{
    EepromTestResult result;
    uint32_t crc_before;
    uint32_t crc_after;
    uint32_t patterns_passed;
    uint32_t restore_attempts;
    uint32_t restored;
    uint32_t pending_restore;
    uint32_t log_failed;
    uint32_t elapsed_ms;
    const char *failure_stage;
    uint32_t hal_status;
    uint32_t hal_error;
} EepromTestReport;

EepromTestResult App_EepromTestRun(void);
EepromTestResult App_EepromTestRestore(void);
void App_EepromTestGetReport(EepromTestReport *report);

#endif
