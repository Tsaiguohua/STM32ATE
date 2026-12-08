#include "app_tf_verify.h"
#include "app_checks.h"
#include "app_swd_test.h"
#include "ate_swd_contract.h"
#include "ate_target_identity.h"
#include "ate_target_image.h"
#include "app_image_verify.h"
#include "app_selected_const64_profile.h"
#include "app_deploy.h"
#include "app_host_runtime.h"
#include "bsp_tf.h"
#include "bsp_uart.h"
#include "ff.h"
#include "diskio.h"
#include "crc32.h"
#include "crc32_stream.h"
#include "deploy_image_blob.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <stdarg.h>
#include <stdlib.h>

static FILE *s_disk;
static const char *s_case;
static uint32_t s_tick,s_blocks,s_error,s_closed,s_bytes;
static uint8_t s_ready,s_log_fail;
static char s_log[16000];
static uint8_t write_allowed;
static uint32_t deploy_calls;
static uint32_t critical_depth;
void Mock_Enter(void) {++critical_depth;}
void Mock_Exit(void) {assert(critical_depth);--critical_depth;}
static const char *selected_name="TARGET.BIN";
static uint32_t source_snapshots;
static uint8_t deploy_pending;
static const uint8_t *last_snapshot;
void App_RuntimeSelectedSnapshot(AppTfSource *source)
{
    memset(source,0,sizeof(*source));snprintf(source->name,sizeof(source->name),"%s",selected_name);source->revision=!strcmp(s_case,"zero_revision") ? 0U : 7U;source->manual=1U;++source_snapshots;
    if (!strcmp(s_case,"unterminated")) {memset(source->name,'A',sizeof(source->name));}
}
void App_RuntimeResultHint(uint8_t source,const char *stage) {assert((source=='T' || source=='V' || source=='C' || source=='D') && stage);}
void App_DeployGetReport(DeployReport *report) {memset(report,0,sizeof(*report));report->stage="COMPLETE";report->source_tf=1U;report->pending=deploy_pending;}
uint8_t App_DeployPending(void) {return (uint8_t)(deploy_pending || !strcmp(s_case,"pending"));}
DeployResult App_DeployRunTf(const uint8_t *image,uint32_t bytes)
{
    assert(!s_ready && !write_allowed && image!=s_deploy_image && bytes==ATE_DEPLOY_IMAGE_BYTES);
    assert(memcmp(image,s_deploy_image,bytes)==0);last_snapshot=image;++deploy_calls;
    if (!strcmp(s_case,"deploy_pending")) {deploy_pending=1U;return DEPLOY_RECOVERY_REQUIRED;}
    return DEPLOY_PASS;
}
const uint8_t *App_DeployFixedImage(uint32_t *bytes) {*bytes=ATE_DEPLOY_IMAGE_BYTES;return s_deploy_image;}
void BSP_TfAllowWrite(uint8_t allow) {write_allowed=(uint8_t)(s_ready && allow);}
uint8_t BSP_TfWriteAllowed(void) {return write_allowed;}
HAL_StatusTypeDef BSP_TfWrite(const uint8_t *p,uint32_t lba,uint32_t count)
{(void)p;(void)lba;(void)count;assert(!"read-only t must never reach a media write");return HAL_ERROR;}
uint32_t HAL_GetTick(void) {return s_tick;}
void HAL_Delay(uint32_t ms)
{s_tick+=ms;if (!strcmp(s_case,"close_fail") && s_bytes==21692U) {s_ready=0U;}}
HAL_StatusTypeDef BSP_UartPrintf(const char *format,...)
{
    va_list ap;char row[192];int n;
    assert(!critical_depth);va_start(ap,format);n=vsnprintf(row,sizeof(row),format,ap);va_end(ap);
    assert(n>=0 && n<(int)sizeof(row));assert(strlen(s_log)+(size_t)n<sizeof(s_log));strcat(s_log,row);
    if (s_log_fail) {s_log_fail=0U;return HAL_ERROR;}
    if ((!strcmp(s_case,"checks_step_log") && strstr(row,"CHECKS TF PASS")) || (!strcmp(s_case,"checks_summary_log") && strstr(row,"CHECKS summary"))) {return HAL_ERROR;}
    if (!strcmp(s_case,"selected_log_fail") && strstr(row,"TF SELECTED")) {return HAL_ERROR;}
    if (!strcmp(s_case,"source_log_fail") && strstr(row,"TF DEPLOY SOURCE_READY")) {return HAL_ERROR;}
    return HAL_OK;
}
void App_RuntimeProgress(const char *phase,uint32_t bytes,uint32_t total)
{assert(phase && (total==21692U || total==2U) && bytes<=total);if (total==21692U) {s_bytes=bytes;}}
HAL_StatusTypeDef BSP_TfInit(void)
{
    assert(!critical_depth);if (!strcmp(s_case,"no_card")) {s_error=4U;return HAL_ERROR;}
    s_ready=1U;write_allowed=0U;return HAL_OK;
}
void BSP_TfClose(void) {s_ready=write_allowed=0U;++s_closed;}
uint8_t BSP_TfReady(void) {return s_ready;}
uint32_t BSP_TfBlocks(void) {return s_blocks;}
uint32_t BSP_TfError(void) {return s_error;}
uint32_t BSP_TfCardType(void) {return 1U;}
void BSP_TfGetTrace(BspTfRxTrace *trace)
{memset(trace,0,sizeof(*trace));if (!strcmp(s_case,"io_fail")) {trace->stage=BSP_TF_RX_WAIT_DATA;trace->dma_done=1U;trace->dma_ndtr=65535U;trace->dma_cr=32U;}}
HAL_StatusTypeDef BSP_TfRead(uint8_t *out,uint32_t sector,uint32_t count)
{
    assert(!critical_depth);if (!s_ready || !out || sector>=s_blocks || count>s_blocks-sector) {return HAL_ERROR;}
    if (!strcmp(s_case,"io_fail") && sector>=109U) {s_error=8U;s_ready=0U;return HAL_ERROR;}
    if (fseek(s_disk,(long)(sector*512U),SEEK_SET)!=0 || fread(out,512U,count,s_disk)!=count) {return HAL_ERROR;}
    return HAL_OK;
}
static void select_disk(const char *path,const char *kind)
{
    long bytes;s_disk=fopen(path,"rb");assert(s_disk);assert(!fseek(s_disk,0,SEEK_END));bytes=ftell(s_disk);
    assert(bytes>0 && bytes%512==0);s_blocks=(uint32_t)(bytes/512);s_case=kind;s_error=0U;s_bytes=0U;s_log[0]=0;
}


static const char *testcase;
static uint8_t fixture[ATE_TARGET_IMAGE_BYTES+4U],port_open;
static uint32_t inits,closes,connects,chunks,received_bytes,counter,profile_reads;
static uint32_t timing_loops=ATE_SWD_DELAY_LOOPS;
void App_RuntimeSnapshot(JobGuard *job) {memset(job,0,sizeof(*job));job->id=1U;job->state=JOB_RUNNING;job->command='z';}
static uint8_t is_case(const char *name) { return strcmp(testcase, name) == 0; }
void Swd_Init(void) { ++inits;port_open=0U;chunks=received_bytes=0U; }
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
    assert(!critical_depth && !s_ready && !write_allowed);++connects; ++s_tick;port_open=1U; *dp=0x2BA01477U; *ap=0x24770011U;
    if (is_case("dp_unsupported")) { *dp=0x12345679U; *ap=0U; return SWD_UNSUPPORTED; }
    if (is_case("ap_unsupported")) { *ap=0U; return SWD_UNSUPPORTED; }
    return is_case("connect_fail") ? SWD_PROTOCOL : SWD_OK;
}
SwdStatus Swd_Read32(uint32_t address, uint32_t *value)
{
    ++s_tick;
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
    s_tick+=count;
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
    if ((is_case("budget") || is_case("slow_budget")) && chunks==1U) { s_tick+=ATE_IMAGE_BUDGET_MS; }
    if (is_case("last_budget") && received_bytes>=ATE_TARGET_IMAGE_BYTES) { s_tick+=ATE_IMAGE_BUDGET_MS; }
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

int main(int argc,char **argv)
{
    AppChecksReport report;uint32_t first_connects;uint8_t pass;
    assert(argc==8);selected_name=argv[5];testcase=argv[7];select_disk(argv[1],argv[2]);
    memset(fixture,0,sizeof(fixture));memcpy(fixture,s_deploy_image,ATE_TARGET_IMAGE_BYTES);
    if (is_case("corrupt")) {fixture[100]^=1U;}
    pass=App_ChecksRun();App_ChecksSnapshot(&report);first_connects=(uint32_t)atoi(argv[6]);
    assert(pass==!strcmp(argv[3],"PASS") && !strcmp(report.result,argv[3]) && connects==first_connects && !deploy_calls && !s_ready && !port_open && !critical_depth);
    if (!connects) {assert(!strcmp(report.image_result,"NOT_RUN"));}
    if (pass) {assert(report.passed==2U && report.image_bytes==ATE_TARGET_IMAGE_BYTES && report.image_crc==ATE_TARGET_IMAGE_CRC32 && report.image_complete);}
    fclose(s_disk);selected_name="TARGET.BIN";testcase="normal";memcpy(fixture,s_deploy_image,ATE_TARGET_IMAGE_BYTES);select_disk(argv[4],"normal");
    assert(App_ChecksRun());App_ChecksSnapshot(&report);assert(report.passed==2U && connects==first_connects+1U && !deploy_calls && !s_ready && !port_open && inits==closes && !critical_depth);
    fclose(s_disk);printf("Actual CHECKS/selected-loader/FatFs/IMAGE integration %s PASS, first connects=%lu, clean retry PASS; read-only target memory model.\n",argv[7],(unsigned long)first_connects);return 0;
}
