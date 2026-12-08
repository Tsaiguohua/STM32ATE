#include "stm32f4xx_hal.h"
#include <assert.h>
#include <setjmp.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

static uint16_t g_flash_size=1024U;
#define FLASHSIZE_BASE ((uintptr_t)&g_flash_size)
uint32_t HAL_RCC_GetHCLKFreq(void) {return 168000000U;}
uint32_t HAL_RCC_GetPCLK1Freq(void) {return 42000000U;}
uint32_t HAL_RCC_GetPCLK2Freq(void) {return 84000000U;}
uint32_t HAL_GetUIDw0(void) {return 0x00420058U;}
uint32_t HAL_GetUIDw1(void) {return 0x33335110U;}
uint32_t HAL_GetUIDw2(void) {return 0x32343731U;}
uint32_t HAL_GetHalVersion(void) {return 0x01070600U;}

/* 真正入口；仅硬件和作业/运行时边界用桩替代。 */
#include "../../App/Src/app_baseline_report_list_const64.c"

static uint32_t g_tick,g_inits,g_reads,g_enters,g_leaves,g_stats,g_bad,g_refused,g_toggles,g_fatal;
static uint32_t g_catalogs,g_checks,g_reports,g_history;
uint8_t App_ReportListRun(void) {++g_history;return 1U;}
uint8_t App_ReportReadRun(void) {++g_history;return 1U;}
uint8_t App_ReportRun(void) {++g_reports;return 1U;}
uint8_t App_ChecksRun(void) {++g_checks;return 1U;}
static uint32_t g_file_polls,g_file_ends,g_panels,g_tf_reads,g_tf_deploys,g_recovers;
static uint8_t g_byte,g_has_byte,g_queued,g_queue_byte,g_tx_fail,g_file_active,g_pending;
static uint8_t g_enter_allowed=1U;
static ImageVerifyResult g_image_result=IMAGE_VERIFY_PASS;
static char g_output[16384];
static jmp_buf g_jump;
uint32_t HAL_GetTick(void) {return g_tick;}
void HAL_Delay(uint32_t ms) {g_tick+=ms;}
void BSP_LedSet(uint16_t pin,uint8_t on)
{assert((pin==BSP_LED_HEARTBEAT || pin==BSP_LED_ROLE) && on==0U);}
void BSP_LedToggleHeartbeat(void) {++g_toggles;}
void BSP_BoardFatal(AteFaultCode code) {g_fatal=code;longjmp(g_jump,1);}
void Swd_Init(void) {++g_inits;}
HAL_StatusTypeDef BSP_UartPrintf(const char *format,...)
{
    char line[ATE_LOG_BUFFER_SIZE];int n;va_list args;
    if (g_tx_fail) {return HAL_ERROR;}
    va_start(args,format);n=vsnprintf(line,sizeof(line),format,args);va_end(args);
    assert(n>=0 && (uint32_t)n<sizeof(line));
    assert(strlen(g_output)+(size_t)n<sizeof(g_output));strcat(g_output,line);
    if (strstr(line,"REPORT_LIST_CONST64 REFUSED")) {++g_refused;}
    return HAL_OK;
}
HAL_StatusTypeDef BSP_UartPollByte(uint8_t *byte)
{if (!g_has_byte) {return HAL_BUSY;}g_has_byte=0U;*byte=g_byte;return HAL_OK;}
void BSP_UartGetRxStats(BspUartRxStats *stats) {memset(stats,0,sizeof(*stats));}
uint8_t App_RuntimeTakeCommand(uint8_t *byte)
{if (!g_queued) {return 0U;}g_queued=0U;*byte=g_queue_byte;return 1U;}
uint8_t App_RuntimeCommandEnter(uint8_t byte) {(void)byte;++g_enters;return g_enter_allowed;}
void App_RuntimeCommandLeave(uint8_t byte) {(void)byte;++g_leaves;}
void App_RuntimePrintStats(void) {++g_stats;}
void App_RuntimePanelRequest(void) {++g_panels;}
uint8_t App_RuntimePanelColorRequest(void) {++g_bad;return 0U;}
void App_RuntimeFilePollEnd(void) {++g_file_ends;}
uint8_t App_DeployPending(void) {return g_pending;}
uint8_t App_FileTransferActive(void) {return g_file_active;}
void App_FileTransferPoll(void) {++g_file_polls;}
void App_FileTransferStart(void) {++g_bad;}
ImageVerifyResult App_ImageVerifyRun(void) {++g_reads;return g_image_result;}
ImageVerifyResult App_ImageVerifySlowRun(void) {++g_bad;return IMAGE_VERIFY_REFUSED;}
DeployResult App_DeployRun(void) {++g_bad;return DEPLOY_REFUSED;}
DeployResult App_DeployRecover(void) {++g_recovers;return DEPLOY_PASS;}
FlashBackupResult App_FlashBackupRun(void) {++g_bad;return FLASH_BACKUP_REFUSED;}
uint8_t App_TfCatalogRun(void) {++g_catalogs;return 1U;}
uint8_t App_TfVerifyRun(void) {++g_tf_reads;return 1U;}
uint8_t App_TfPrepareRun(void) {++g_bad;return 0U;}
uint8_t App_TfDeployRun(void) {++g_tf_deploys;return 1U;}
SwdTestResult App_SwdFlashInitRun(void) {++g_bad;return SWD_TEST_REFUSED;}
SwdTestResult App_SwdFlashRun(void) {++g_bad;return SWD_TEST_REFUSED;}
SwdTestResult App_SwdExecRun(void) {++g_bad;return SWD_TEST_REFUSED;}
SwdTestResult App_SwdTestRun(void) {++g_bad;return SWD_TEST_REFUSED;}
SwdTestResult App_SwdTestRecover(void) {++g_bad;return SWD_TEST_REFUSED;}
static void send_byte(uint8_t byte) {g_byte=byte;g_has_byte=1U;App_BaselinePoll();}

int main(int argc,char **argv)
{
    const char *volatile mode=argc>1 ? argv[1] : "normal";
    if (!strcmp(mode,"tick_wrap")) {g_tick=0xFFFFFF00U;}
    App_BaselineInit(0x14000000U);
    assert(g_inits==1U && !g_reads && !g_bad);
    assert(strstr(g_output,"version=0.12.2-RLIST-C64") && strstr(g_output,"REPORT_LIST_CONST64 READY"));
    if (!strcmp(mode,"normal"))
    {send_byte('v');send_byte('j');assert(g_reads==1U && g_enters==2U && g_leaves==2U && g_stats==1U);}
    else if (!strcmp(mode,"vtv_sequence"))
    {send_byte('v');send_byte('t');send_byte('v');send_byte('j');assert(g_reads==2U && g_tf_reads==1U && g_stats==1U && g_enters==4U && g_leaves==4U);}
    else if (!strcmp(mode,"queued_t"))
    {g_queued=1U;g_queue_byte='t';App_BaselinePoll();assert(g_tf_reads==1U && !g_reads && g_leaves==1U);}
    else if (!strcmp(mode,"tf_refused"))
    {g_enter_allowed=0U;send_byte('t');assert(g_enters==1U && !g_tf_reads && !g_leaves);}
    else if (!strcmp(mode,"deploy_dispatch"))
    {send_byte('f');send_byte('j');assert(g_tf_deploys==1U && !g_recovers && !g_tf_reads && g_enters==2U && g_leaves==2U);}
    else if (!strcmp(mode,"recover_dispatch"))
    {g_pending=1U;send_byte('q');assert(g_recovers==1U && !g_tf_deploys && !g_tf_reads && g_leaves==1U);}
    else if (!strcmp(mode,"pending_deploy_refuse"))
    {g_pending=1U;send_byte('f');send_byte('v');send_byte('t');assert(!g_tf_deploys && !g_reads && !g_tf_reads && !g_enters);}
    else if (!strcmp(mode,"deploy_runtime_refuse"))
    {g_enter_allowed=0U;send_byte('f');send_byte('q');assert(g_enters==2U && !g_leaves && !g_tf_deploys && !g_recovers);}
    else if (!strcmp(mode,"queued_f"))
    {g_queued=1U;g_queue_byte='f';App_BaselinePoll();assert(g_tf_deploys==1U && !g_reads && !g_recovers && g_leaves==1U);}
    else if (!strcmp(mode,"refuse_operations"))
    {
        const char *p="abksgrxwcdlXZ09V";uint32_t length=(uint32_t)strlen(p);
        for (;*p;++p) {send_byte((uint8_t)*p);}send_byte(0U);send_byte(255U);
        assert(g_refused==length+2U && !g_enters && !g_reads && !g_bad);
    }
    else if (!strcmp(mode,"panel_request"))
    {send_byte('h');assert(g_panels==1U && g_enters==1U && g_leaves==1U && !g_reads);}
    else if (!strcmp(mode,"basic_info"))
    {
        const char *p="piu?j\r\n";for (;*p;++p) {send_byte((uint8_t)*p);}
        assert(!g_bad && !g_reads && g_stats==1U && strstr(g_output,"PONG") && strstr(g_output,"REPORT_LIST_CONST64:"));
    }
    else if (!strcmp(mode,"runtime_refuse"))
    {g_enter_allowed=0U;send_byte('v');assert(g_enters==1U && !g_reads && !g_leaves);}
    else if (!strcmp(mode,"pending_refuse"))
    {g_pending=1U;send_byte('v');send_byte('t');assert(!g_tf_reads && !g_enters && !g_reads && strstr(g_output,"REFUSED_PENDING"));}
    else if (!strcmp(mode,"read_fail"))
    {g_image_result=IMAGE_VERIFY_FAILED;send_byte('v');send_byte('j');assert(g_reads==1U && g_leaves==2U && g_stats==1U);}
    else if (!strcmp(mode,"queued_v"))
    {
        g_queued=1U;g_queue_byte='v';g_byte='p';g_has_byte=1U;App_BaselinePoll();
        assert(g_reads==1U && g_has_byte && !g_queued);App_BaselinePoll();assert(strstr(g_output,"PONG"));
    }
    else if (!strcmp(mode,"file_priority"))
    {
        g_file_active=1U;send_byte('v');assert(g_file_polls==1U && g_file_ends==1U && !g_reads && g_has_byte);
        g_file_active=0U;App_BaselinePoll();assert(g_reads==1U && !g_has_byte);
    }
    else if (!strcmp(mode,"tick_wrap"))
    {g_tick+=1001U;App_BaselinePoll();assert(g_toggles==1U && strstr(g_output,"heartbeat=1"));}
    else if (!strcmp(mode,"tx_fail"))
    {g_tx_fail=1U;if (!setjmp(g_jump)) {send_byte('p');assert(!"TX failure ignored");}assert(g_fatal==ATE_FAULT_UART_TX);}
    else if (!strcmp(mode,"checks_dispatch")) {send_byte('z');assert(g_checks==1U && !g_reads && g_enters==1U && g_leaves==1U);}
    else if (!strcmp(mode,"checks_queued")) {g_queued=1U;g_queue_byte='z';App_BaselinePoll();assert(g_checks==1U && !g_reads && !g_queued);}
    else if (!strcmp(mode,"checks_pending")) {g_pending=1U;send_byte('z');assert(!g_checks && !g_reads && !g_enters);}
    else if (!strcmp(mode,"catalog_dispatch")) {send_byte('n');assert(g_catalogs==1U && g_enters==1U && g_leaves==1U && !g_reads);}
    else if (!strcmp(mode,"catalog_queued")) {g_queued=1U;g_queue_byte='n';App_BaselinePoll();assert(g_catalogs==1U && !g_queued && g_leaves==1U);}
    else if (!strcmp(mode,"catalog_pending")) {g_pending=1U;send_byte('n');assert(!g_catalogs && !g_enters && !g_reads);}
    else if (!strcmp(mode,"report_dispatch")) {send_byte('o');assert(g_reports==1U && !g_reads && g_enters==1U && g_leaves==1U);}
    else if (!strcmp(mode,"report_pending")) {g_pending=1U;send_byte('o');assert(!g_reports && !g_enters);}
    else if (!strcmp(mode,"report_runtime_refuse")) {g_enter_allowed=0U;send_byte('o');assert(!g_reports && g_enters==1U && !g_leaves);}
    else if (!strcmp(mode,"history_dispatch")) {send_byte('e');assert(g_history==1U && !g_reports && !g_checks && !g_reads && g_enters==1U && g_leaves==1U);}
    else if (!strcmp(mode,"history_pending")) {g_pending=1U;send_byte('e');assert(!g_history && !g_enters);}
    else if (!strcmp(mode,"history_runtime_refuse")) {g_enter_allowed=0U;send_byte('e');assert(!g_history && g_enters==1U && !g_leaves);}
    else {assert(!"unknown case");}
    assert(!g_bad);printf("BIG HELP CONST64 real entry %s PASS (mock runtime/jobs).\n",mode);return 0;
}
