#ifndef APP_SWD_TEST_H
#define APP_SWD_TEST_H
#include "swd_host.h"

typedef enum
{
    SWD_TEST_NOT_RUN = 0,
    SWD_TEST_PASS,
    SWD_TEST_FAILED,
    SWD_TEST_REFUSED,
    SWD_TEST_RECOVERY_REQUIRED,
    SWD_TEST_RECOVERED,
    SWD_TEST_LOG_FAILED
} SwdTestResult;

typedef struct
{
    SwdTestResult result;
    SwdStatus status;
    const char *stage;
    uint32_t dp_id;
    uint32_t ap_id;
    uint32_t chip_id;
    uint32_t uid[3];
    uint32_t flash_kb;
    uint32_t patterns_passed;
    uint32_t crc_before;
    uint32_t crc_after;
    uint32_t ram_touched;
    uint32_t restored;
    uint32_t resumed;
    uint32_t progress_seen;
    uint32_t pending_restore;
    uint32_t pending_control;
    uint32_t restore_attempts;
    uint32_t log_failed;
    uint32_t counter_before;
    uint32_t counter_after;
    uint32_t elapsed_ms;
    uint32_t exec_mode;
    uint32_t pending_registers;
    uint32_t registers_restored;
    uint32_t exec_passed;
    uint32_t exec_input;
    uint32_t exec_output;
    uint32_t exec_pc;
    uint32_t reset_seen;
    uint32_t pending_flash;
    uint32_t pending_flash_controller;
} SwdTestReport;

SwdTestResult App_SwdTestRun(void);
SwdTestResult App_SwdExecRun(void);
SwdTestResult App_SwdFlashRun(void);
/* c: authorize only the exact archived sector-2 content or an already blank sector. */
SwdTestResult App_SwdFlashInitRun(void);
SwdTestResult App_SwdFileRun(const uint8_t *data,uint32_t bytes,uint32_t crc);
SwdTestResult App_SwdTestRecover(void);
void App_SwdTestGetReport(SwdTestReport *report);
#endif
