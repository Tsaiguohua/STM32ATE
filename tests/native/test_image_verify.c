#include "app_image_verify.h"
#include "app_swd_test.h"
#include "ate_config.h"
#include "ate_swd_contract.h"
#include "ate_target_identity.h"
#include "ate_target_image.h"
#include "bsp_uart.h"
#include "bsp_swd_port.h"
#include "crc32.h"
#include "crc32_stream.h"
#include <assert.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* 执行实际应用与CRC源码；只模拟目标读操作，不模拟线缆电气和SWD边沿。
 * 本测试不提供Swd_Write32/Swd_Halt/Swd_Resume桩：引入此类操作将链接失败。
 */
static const char *testcase;
static uint8_t fixture[ATE_TARGET_IMAGE_BYTES + 4U];
static uint32_t tick, inits, closes, connects, chunks, received_bytes, log_calls;
static uint32_t counter, profile_reads;
static uint32_t timing_loops=ATE_SWD_DELAY_LOOPS;
static uint8_t port_open;
static char output[8192];
static size_t output_length;
static uint8_t is_case(const char *name) { return strcmp(testcase, name) == 0; }
void Swd_Init(void) { ++inits;port_open=0U; }
void Swd_Close(void) { ++closes;port_open=0U; }
uint32_t BSP_SwdPortDelayLoops(void) {return timing_loops;}
uint8_t BSP_SwdPortSetDelayLoops(uint32_t loops)
{
    if (port_open || (loops!=ATE_SWD_DELAY_LOOPS && loops!=ATE_SWD_SLOW_DELAY_LOOPS) ||
        is_case("slow_select_fail") || (is_case("slow_restore_fail") && loops==ATE_SWD_DELAY_LOOPS)) {return 0U;}
    timing_loops=loops;return 1U;
}
void Swd_GetStats(SwdStats *stats)
{
    memset(stats, 0, sizeof(*stats));
    stats->transfers=is_case("dp_unsupported") ? 1U : (is_case("ap_unsupported") ? 9U : received_bytes);
    stats->last_ack=1U;
    if ((is_case("protocol_diag") || is_case("slow_fail")) && chunks==3U)
    {
        stats->last_ack=stats->first_ack=7U;stats->first_valid=1U;stats->first_status=SWD_PROTOCOL;stats->first_transfer=1234U;
        stats->first_ap=stats->first_read=1U;stats->first_reg=12U;stats->first_mem_valid=1U;
        stats->first_mem_addr=ATE_TARGET_IMAGE_BASE+received_bytes+12U;
    }
}
const char *Swd_StatusName(SwdStatus status)
{
    if (status==SWD_OK) { return "OK"; }
    if (status==SWD_UNSUPPORTED) { return "UNSUPPORTED"; }
    if (status==SWD_PROTOCOL) {return "PROTOCOL";}
    return "MODEL_ERROR";
}
SwdStatus Swd_Connect(uint32_t *dp, uint32_t *ap)
{
    ++connects; ++tick;port_open=1U; *dp=0x2BA01477U; *ap=0x24770011U;
    if (is_case("dp_unsupported")) { *dp=0x12345679U; *ap=0U; return SWD_UNSUPPORTED; }
    if (is_case("ap_unsupported")) { *ap=0U; return SWD_UNSUPPORTED; }
    return is_case("connect_fail") ? SWD_PROTOCOL : SWD_OK;
}
SwdStatus Swd_Read32(uint32_t address, uint32_t *value)
{
    ++tick;
    ++profile_reads;
    if ((is_case("chip_read_fail") && address==ATE_SWD_DBGMCU_ADDRESS) ||
        (is_case("capacity_read_fail") && address==ATE_SWD_FLASH_WORD_ADDRESS)) { return SWD_FAULT; }
    if (address==ATE_SWD_DBGMCU_ADDRESS) { *value=is_case("wrong_chip") ? 0x411U : 0x101F6413U; }
    else if (address==ATE_SWD_FLASH_WORD_ADDRESS) { *value=(is_case("wrong_capacity") ? 512U : 1024U)<<16U; }
    else if (address==ATE_SWD_COUNTER_ADDRESS) { *value=is_case("no_progress") ? counter : counter+123U; }
    else { assert(!"unexpected target read"); }
    return SWD_OK;
}
SwdStatus Swd_ReadWords(uint32_t address, uint32_t *values, uint32_t count)
{
    uint32_t uid[3]={ATE_FIXTURE_UID0,ATE_FIXTURE_UID1,ATE_FIXTURE_UID2};
    uint32_t contract[6]={ATE_SWD_MAGIC,~ATE_SWD_MAGIC,ATE_SWD_CONTRACT_VERSION,ATE_SWD_TEST_BASE,ATE_SWD_TEST_BYTES,0U};
    tick+=count;
    if (address==ATE_SWD_UID_ADDRESS)
    {
        ++profile_reads;
        if (is_case("uid_read_fail")) { return SWD_FAULT; }
        assert(count==3U); if (is_case("wrong_uid")) { uid[0]^=1U; }
        if (is_case("swapped_uid")) { uid[0]=0x0048003AU; uid[1]=0x31335118U; uid[2]=0x36343937U; }
        if (is_case("previous_uid")) { uid[0]=0x00420058U; uid[1]=0x33335110U; uid[2]=0x32343731U; }
        memcpy(values,uid,sizeof(uid)); return SWD_OK;
    }
    if (address==ATE_SWD_RESERVED_BASE)
    {
        ++profile_reads;
        if (is_case("contract_read_fail")) { return SWD_FAULT; }
        assert(count==6U); contract[5]=counter;
        if (is_case("old_contract")) { contract[2]=0U; }
        memcpy(values,contract,sizeof(contract)); return SWD_OK;
    }
    assert(address>=ATE_TARGET_IMAGE_BASE && count>0U && count<=ATE_IMAGE_CHUNK_WORDS);
    assert(address+count*4U<=ATE_TARGET_IMAGE_BASE+((ATE_TARGET_IMAGE_BYTES+3U)&~3U));
    memcpy(values,fixture+address-ATE_TARGET_IMAGE_BASE,count*4U);
    if (address==ATE_TARGET_IMAGE_BASE && count==2U) { return SWD_OK; }
    assert(address==ATE_TARGET_IMAGE_BASE+received_bytes);
    ++chunks;
    if ((is_case("protocol_diag") || is_case("slow_fail")) && chunks==3U) {values[0]^=1U;return SWD_PROTOCOL;}
    if ((is_case("read_fail") && chunks==3U) ||
        (is_case("last_read_fail") && address+count*4U>=ATE_TARGET_IMAGE_BASE+ATE_TARGET_IMAGE_BYTES))
    {
        values[0]^=1U; return SWD_FAULT; /* 模拟部分读缓冲已改变，整块不得提交。 */
    }
    received_bytes+=count*4U;
    if ((is_case("budget") || is_case("slow_budget")) && chunks==1U) { tick+=ATE_IMAGE_BUDGET_MS; }
    if (is_case("last_budget") && received_bytes>=ATE_TARGET_IMAGE_BYTES) { tick+=ATE_IMAGE_BUDGET_MS; }
    return SWD_OK;
}
void App_SwdTestGetReport(SwdTestReport *report)
{
    memset(report,0,sizeof(*report));
    report->pending_restore=is_case("pending_ram") || is_case("slow_pending");
    report->pending_control=is_case("pending_control");
    report->pending_registers=is_case("pending_core");
    report->pending_flash=is_case("pending_flash");
    report->pending_flash_controller=is_case("pending_flash_controller");
}
uint32_t HAL_GetTick(void) { return tick; }
HAL_StatusTypeDef BSP_UartPrintf(const char *format, ...)
{
    char line[ATE_LOG_BUFFER_SIZE];
    int length;
    va_list ap;
    ++log_calls;
    va_start(ap,format); length=vsnprintf(line,sizeof(line),format,ap); va_end(ap);
    assert(length>=0 && (size_t)length<sizeof(line));
    assert(output_length+(size_t)length<sizeof(output));
    memcpy(output+output_length,line,(size_t)length+1U);
    output_length+=(size_t)length;
    return (is_case("log_fail_start") && log_calls==1U) ||
           (is_case("log_fail_connect") && strstr(line,"IMAGE CONNECT status=")!=NULL) ||
           (is_case("log_fail_progress") && strstr(line,"IMAGE PROGRESS")!=NULL) ||
           (is_case("log_fail_summary") && strstr(line,"IMAGE summary")!=NULL) ||
           (is_case("slow_log_summary") && strstr(line,"IMAGE SLOW summary")!=NULL) ? HAL_ERROR : HAL_OK;
}
static void test_crc(void)
{
    static const uint8_t known[]="123456789";
    uint32_t split, crc;
    assert(Crc32_IeeeExtend(0U,known,9U)==0xCBF43926U);
    assert(Crc32_IeeeExtend(0x12345678U,NULL,0U)==0x12345678U);
    for (split=0U;split<=9U;++split)
    {
        crc=Crc32_IeeeExtend(0U,known,split);
        crc=Crc32_IeeeExtend(crc,known+split,9U-split);
        assert(crc==0xCBF43926U);
    }
    assert(Crc32_Ieee(fixture,ATE_TARGET_IMAGE_BYTES)==ATE_TARGET_IMAGE_CRC32);
    crc=0U;
    for (split=0U;split<ATE_TARGET_IMAGE_BYTES;++split)
    {
        crc=Crc32_IeeeExtend(crc,fixture+split,1U);
    }
    assert(crc==ATE_TARGET_IMAGE_CRC32);
}
int main(int argc, char **argv)
{
    FILE *file;
    ImageVerifyReport report;
    ImageVerifyResult result;
    assert(argc==3); testcase=argv[1];
    file=fopen(argv[2],"rb"); assert(file!=NULL);
    assert(fread(fixture,1U,ATE_TARGET_IMAGE_BYTES,file)==ATE_TARGET_IMAGE_BYTES);
    assert(fgetc(file)==EOF); fclose(file);
    if (is_case("crc_stream")) { test_crc(); puts("image crc_stream PASS"); return 0; }
    if (is_case("corrupt") || is_case("slow_corrupt")) { fixture[1000]^=1U; }
    if (is_case("bad_vectors")) { fixture[0]^=8U; }
    if (is_case("tick_wrap") || is_case("slow_wrap")) { tick=0xFFFFFFF0U; }
    counter=1234U;
    if (is_case("slow_existing")) {assert(BSP_SwdPortSetDelayLoops(ATE_SWD_SLOW_DELAY_LOOPS));}
    result=!strncmp(testcase,"slow_",5U) ? App_ImageVerifySlowRun() : App_ImageVerifyRun(); App_ImageVerifyGetReport(&report);
    assert(report.result==result);
    assert(inits==closes); /* 所有已打开的会话，即使失败也释放。 */
    assert(report.bytes_verified<=ATE_TARGET_IMAGE_BYTES);
    if (!strncmp(testcase,"slow_",5U))
    {
        assert(timing_loops==((is_case("slow_restore_fail") || is_case("slow_existing")) ? ATE_SWD_SLOW_DELAY_LOOPS : ATE_SWD_DELAY_LOOPS));
        if (is_case("slow_select_fail")) {assert(result==IMAGE_VERIFY_REFUSED && !inits && !connects && !chunks);}
        else
        {
            if (!is_case("slow_pending")) {assert(strstr(output,"IMAGE TIMING delay_loops=128"));}
            if (is_case("slow_restore_fail")) {assert(result==IMAGE_VERIFY_FAILED && !strcmp(report.stage,"TIMING_RESTORE"));}
            else if (is_case("slow_pending")) {assert(result==IMAGE_VERIFY_REFUSED && !inits);}
            else if (is_case("slow_fail")) {assert(result==IMAGE_VERIFY_FAILED && report.bytes_verified==512U && report.status==SWD_PROTOCOL);}
            else if (is_case("slow_budget")) {assert(result==IMAGE_VERIFY_FAILED && report.status==SWD_STATE_TIMEOUT);}
            else if (is_case("slow_corrupt")) {assert(result==IMAGE_VERIFY_FAILED && report.status==SWD_VERIFY_MISMATCH);}
            else if (is_case("slow_log_summary")) {assert(result==IMAGE_VERIFY_LOG_FAILED);}
            else {assert(result==IMAGE_VERIFY_PASS && report.crc_complete && report.crc_actual==ATE_TARGET_IMAGE_CRC32);}
        }
        printf("image %s PASS (profile restore paths)\n",testcase);return 0;
    }
    if (inits!=0U)
    {
        assert(strstr(output,"IMAGE CONNECT status=")!=NULL);
        assert(strstr(output,"IMAGE CONNECT_STATS transfers=")!=NULL);
    }
    if (is_case("normal") || is_case("tick_wrap") || is_case("repeat") || is_case("no_progress") || is_case("swapped_uid"))
    {
        assert(result==IMAGE_VERIFY_PASS && report.status==SWD_OK);
        assert(report.bytes_verified==ATE_TARGET_IMAGE_BYTES && report.crc_complete==1U);
        assert(report.crc_actual==ATE_TARGET_IMAGE_CRC32 && received_bytes==ATE_TARGET_IMAGE_BYTES);
        assert(report.progress_seen==(is_case("no_progress") ? 0U : 1U));
        if (is_case("swapped_uid"))
        {
            assert(strstr(output,"UID=0048003A-31335118-36343937")!=NULL);
            assert(strstr(output,"EXPECTED_UID=0048003A-31335118-36343937")!=NULL);
            assert(strstr(output,"ID_REJECT")==NULL);
        }
        if (is_case("tick_wrap")) { assert(report.elapsed_ms<ATE_IMAGE_BUDGET_MS); }
        if (is_case("repeat"))
        {
            chunks=0U; received_bytes=0U;
            assert(App_ImageVerifyRun()==IMAGE_VERIFY_PASS);
            assert(inits==2U && closes==2U);
        }
    }
    else if (is_case("pending_ram") || is_case("pending_control") || is_case("pending_core") || is_case("pending_flash") || is_case("pending_flash_controller"))
    {
        assert(result==IMAGE_VERIFY_REFUSED && inits==0U && connects==0U && chunks==0U);
    }
    else if (strncmp(testcase,"log_fail_",9U)==0)
    {
        assert(result==IMAGE_VERIFY_LOG_FAILED);
        if (is_case("log_fail_start")) { assert(inits==0U); }
        else { assert(report.crc_complete==1U); }
    }
    else
    {
        assert(result==IMAGE_VERIFY_FAILED);
        if (is_case("dp_unsupported") || is_case("ap_unsupported"))
        {
            assert(report.status==SWD_UNSUPPORTED && strcmp(report.stage,"CONNECT_PROFILE")==0);
            assert(profile_reads==0U && chunks==0U);
            assert(strstr(output,is_case("dp_unsupported") ? "DP=0x12345679, AP=0x00000000" : "DP=0x2BA01477, AP=0x00000000")!=NULL);
            assert(strstr(output,is_case("dp_unsupported") ? "transfers=1, last_ack=0x01" : "transfers=9, last_ack=0x01")!=NULL);
        }
        else if (is_case("previous_uid"))
        {
            assert(report.status==SWD_UNSUPPORTED && strcmp(report.stage,"CHECK_IDENTITY")==0);
            assert(strstr(output,"IMAGE UID=00420058-33335110-32343731")!=NULL);
            assert(strstr(output,"EXPECTED_UID=0048003A-31335118-36343937")!=NULL);
            assert(strstr(output,"chip_match=1, flash_match=1, uid_match=0")!=NULL);
            assert(chunks==0U && profile_reads==3U);
        }
        else if (is_case("chip_read_fail") || is_case("uid_read_fail") ||
                 is_case("capacity_read_fail") || is_case("contract_read_fail"))
        {
            const char *stage=is_case("chip_read_fail") ? "READ_CHIP" :
                (is_case("uid_read_fail") ? "READ_UID" : (is_case("capacity_read_fail") ? "READ_CAPACITY" : "READ_CONTRACT"));
            assert(report.status==SWD_FAULT && strcmp(report.stage,stage)==0 && chunks==0U);
        }
        else
        {
            if (is_case("corrupt")) { assert(report.crc_complete==1U && report.status==SWD_VERIFY_MISMATCH); }
            else if (is_case("bad_vectors")) { assert(report.status==SWD_VERIFY_MISMATCH && chunks==0U); }
            else if (is_case("protocol_diag"))
            {assert(report.status==SWD_PROTOCOL && report.bytes_verified==512U && strstr(output,"ACK=0x07 AP=1 READ=1 REG=0x0C") && strstr(output,"request=0x0800020C") && strstr(output,"BLOCK next=0x08000200"));}
            else if (is_case("read_fail")) { assert(report.status==SWD_FAULT && report.bytes_verified==512U); }
            else if (is_case("last_read_fail")) { assert(report.status==SWD_FAULT && report.bytes_verified<ATE_TARGET_IMAGE_BYTES); }
            else if (is_case("budget") || is_case("last_budget")) { assert(report.status==SWD_STATE_TIMEOUT && report.crc_complete==0U); }
            else { assert(chunks==0U && report.crc_complete==0U); }
        }
        if (is_case("old_contract"))
        {
            assert(strcmp(report.stage,"CHECK_CONTRACT")==0);
            assert(strstr(output,"IMAGE CONTRACT magic=")!=NULL);
        }
        if (is_case("wrong_uid") || is_case("wrong_chip") || is_case("wrong_capacity"))
        {
            assert(strcmp(report.stage,"CHECK_IDENTITY")==0 && strstr(output,"IMAGE ID_REJECT")!=NULL);
        }
    }
    printf("image %s PASS\n",testcase);
    return 0;
}
