#include "app_eeprom_test.h"
#include "ate_config.h"
#include "ate_test_fixture.h"
#include "bsp_eeprom.h"
#include "mock_eeprom_hal.h"
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

static void assert_original(void) { assert(memcmp(mock_eeprom,ate_fixture_eeprom,256U)==0); }
int main(int argc,char **argv)
{
    EepromTestResult result;EepromTestReport report;uint32_t writes,i,started;
    uint8_t bytes[8]={1U,2U,3U,4U,5U,6U,7U,8U};
    assert(argc==2);MockEeprom_Reset();
    if (strcmp(argv[1],"normal")==0)
    {
        assert(App_EepromTestRun()==EEPROM_TEST_PASS);assert_original();
        App_EepromTestGetReport(&report);
        assert(report.patterns_passed==2U && report.restored==1U && report.pending_restore==0U);
        assert(report.crc_before==0x218FA107U && report.crc_after==report.crc_before);
        assert(mock_writes==3U && mock_invalid_writes==0U);
    }
    else if (strcmp(argv[1],"write_protect")==0 || strcmp(argv[1],"partial_timeout")==0 || strcmp(argv[1],"pattern_read_fail")==0)
    {
        mock_fault=strcmp(argv[1],"write_protect")==0 ? FAULT_WRITE_PROTECT :
                   (strcmp(argv[1],"partial_timeout")==0 ? FAULT_PARTIAL_TIMEOUT : FAULT_PATTERN_READ);
        assert(App_EepromTestRun()==EEPROM_TEST_FAILED);assert_original();
        App_EepromTestGetReport(&report);assert(report.restored==1U && report.pending_restore==0U);
    }
    else if (strcmp(argv[1],"restore_retry")==0)
    {
        mock_fault=FAULT_RESTORE_ONCE;assert(App_EepromTestRun()==EEPROM_TEST_PASS_RECOVERED);
        assert_original();App_EepromTestGetReport(&report);assert(report.restore_attempts==2U);
    }
    else if (strcmp(argv[1],"restore_fail")==0)
    {
        mock_fault=FAULT_RESTORE_ALWAYS;assert(App_EepromTestRun()==EEPROM_TEST_RESTORE_FAILED);
        App_EepromTestGetReport(&report);assert(report.pending_restore==1U && report.restored==0U);
        writes=mock_writes;assert(App_EepromTestRun()==EEPROM_TEST_REFUSED && mock_writes==writes);
        mock_fault=FAULT_NONE;assert(App_EepromTestRestore()==EEPROM_TEST_RESTORED);assert_original();
    }
    else if (strcmp(argv[1],"outside_corruption")==0)
    {
        mock_fault=FAULT_OUTSIDE_CORRUPTION;assert(App_EepromTestRun()==EEPROM_TEST_RESTORE_FAILED);
        writes=mock_writes;mock_fault=FAULT_NONE;
        assert(App_EepromTestRestore()==EEPROM_TEST_REFUSED && mock_writes==writes);
    }
    else if (strcmp(argv[1],"backup_fail")==0)
    {
        mock_fault=FAULT_BACKUP_READ;assert(App_EepromTestRun()==EEPROM_TEST_FAILED && mock_writes==0U);assert_original();
    }
    else if (strcmp(argv[1],"log_fail")==0)
    {
        mock_fault=FAULT_LOG;assert(App_EepromTestRun()==EEPROM_TEST_LOG_FAILED);assert_original();
        App_EepromTestGetReport(&report);assert(report.log_failed==1U && report.restored==1U);
    }
    else if (strcmp(argv[1],"wrong_uid")==0)
    {
        mock_uid0^=1U;assert(App_EepromTestRun()==EEPROM_TEST_REFUSED && mock_writes==0U && mock_reads==0U);
    }
    else if (strcmp(argv[1],"baseline_changed")==0)
    {
        mock_eeprom[0x34]=0x0BU;assert(App_EepromTestRun()==EEPROM_TEST_REFUSED && mock_writes==0U);
    }
    else if (strcmp(argv[1],"recover_after_reset")==0)
    {
        memset(&mock_eeprom[0xE0],0x5A,8U);assert(App_EepromTestRestore()==EEPROM_TEST_RESTORED);
        assert_original();writes=mock_writes;
        assert(App_EepromTestRestore()==EEPROM_TEST_RESTORED && mock_writes==writes);
    }
    else if (strcmp(argv[1],"range_guard")==0)
    {
        assert(BSP_EepromInit()==HAL_OK);
        assert(BSP_EepromWriteTestArea(0U,bytes,1U)==HAL_ERROR);
        assert(BSP_EepromWriteTestArea(0xE7U,bytes,2U)==HAL_ERROR);
        assert(BSP_EepromWriteTestArea(0xFFFFU,bytes,1U)==HAL_ERROR);
        assert(BSP_EepromWriteTestArea(0xE0U,NULL,8U)==HAL_ERROR);
        assert(BSP_EepromWriteTestArea(0xE0U,bytes,0U)==HAL_ERROR && mock_writes==0U);
        assert(BSP_EepromWriteTestArea(0xE3U,bytes,5U)==HAL_OK && mock_invalid_writes==0U);
    }
    else if (strcmp(argv[1],"ack_timeout")==0 || strcmp(argv[1],"tick_wrap")==0)
    {
        assert(BSP_EepromInit()==HAL_OK);mock_fault=FAULT_READY_FOREVER;
        if (strcmp(argv[1],"tick_wrap")==0) { mock_tick=UINT32_MAX-10U; }
        started=mock_tick;
        assert(BSP_EepromWriteTestArea(0xE0U,bytes,8U)==HAL_TIMEOUT && mock_writes==0U);
        assert((uint32_t)(mock_tick-started)<=ATE_EEPROM_ACK_WINDOW_MS+5U);
    }
    else if (strcmp(argv[1],"run_limit")==0)
    {
        for (i=0U;i<ATE_EEPROM_MAX_TEST_RUNS;++i) { assert(App_EepromTestRun()==EEPROM_TEST_PASS); }
        writes=mock_writes;result=App_EepromTestRun();
        assert(result==EEPROM_TEST_REFUSED && mock_writes==writes);assert_original();
    }
    else { assert(0 && "Unknown testcase"); }
    printf("EEPROM testcase %s: PASS (software model)\n",argv[1]);return 0;
}
