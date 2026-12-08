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

/* Exercise the actual isolated entry, with only hardware/read-job APIs mocked. */
#include "../../App/Src/app_longread_const64.c"

static uint32_t g_tick,g_inits,g_reads,g_slow,g_toggles,g_refused,g_fatal;
static uint8_t g_rx,g_has_rx,g_tx_fail;
static char g_output[16384];
static jmp_buf g_jump;
static ImageVerifyReport g_image;
static ImageVerifyResult g_result=IMAGE_VERIFY_PASS;
uint32_t HAL_GetTick(void) {return g_tick;}
void HAL_Delay(uint32_t ms) {g_tick+=ms;}
void Swd_Init(void) {++g_inits;}
void BSP_LedSet(uint16_t pin,uint8_t on)
{assert((pin==BSP_LED_HEARTBEAT || pin==BSP_LED_ROLE) && on==0U);}
void BSP_LedToggleHeartbeat(void) {++g_toggles;}
void BSP_BoardFatal(AteFaultCode code) {g_fatal=code;longjmp(g_jump,1);}
HAL_StatusTypeDef BSP_UartPrintf(const char *fmt,...)
{
    char line[ATE_LOG_BUFFER_SIZE];int n;va_list args;
    if (g_tx_fail) {return HAL_ERROR;}
    va_start(args,fmt);n=vsnprintf(line,sizeof(line),fmt,args);va_end(args);
    assert(n>=0 && (uint32_t)n<sizeof(line));
    assert(strlen(g_output)+(size_t)n<sizeof(g_output));strcat(g_output,line);
    if (strstr(line,"CONTROL REFUSED")) {++g_refused;}
    return HAL_OK;
}
HAL_StatusTypeDef BSP_UartPollByte(uint8_t *byte)
{if (!g_has_rx) {return HAL_BUSY;}g_has_rx=0U;*byte=g_rx;return HAL_OK;}
void BSP_UartGetRxStats(BspUartRxStats *stats) {memset(stats,0,sizeof(*stats));}
ImageVerifyResult App_ImageVerifyRun(void)
{
    ++g_reads;g_image.result=g_result;g_image.stage=g_result==IMAGE_VERIFY_PASS ? "COMPLETE" : "FLASH_READ";
    g_image.bytes_verified=g_result==IMAGE_VERIFY_PASS ? ATE_TARGET_IMAGE_BYTES : 1536U;return g_result;
}
ImageVerifyResult App_ImageVerifySlowRun(void) {++g_slow;return App_ImageVerifyRun();}
void App_ImageVerifyGetReport(ImageVerifyReport *report) {*report=g_image;}
static void send_byte(uint8_t byte) {g_rx=byte;g_has_rx=1U;App_BaselinePoll();}

int main(int argc,char **argv)
{
    const char *mode=argc>1 ? argv[1] : "normal";
    if (!strcmp(mode,"tick_wrap")) {g_tick=0xFFFFFF00U;}
    App_BaselineInit(0x04000000U);
    assert(g_inits==1U && !g_reads && strstr(g_output,"version=0.12.1-BM-C64") && strstr(g_output,"BAREMETAL READ_ONLY"));
    if (!strcmp(mode,"normal"))
    {send_byte('v');send_byte('j');assert(g_reads==1U && !g_slow && strstr(g_output,"phase=COMPLETE bytes=21692/21692"));}
    else if (!strcmp(mode,"slow"))
    {send_byte('a');send_byte('j');assert(!g_reads && !g_slow && g_refused==1U && !s_command && strstr(g_output,"CONST64 has no slow mode"));}
    else if (!strcmp(mode,"read_fail"))
    {g_result=IMAGE_VERIFY_FAILED;send_byte('v');send_byte('j');assert(strstr(g_output,"result=2 phase=FLASH_READ bytes=1536/21692"));}
    else if (!strcmp(mode,"refuse_writes"))
    {const char *p="bfsgxwcdlrqht";for (;*p;++p) {send_byte((uint8_t)*p);}assert(g_refused==13U && !g_reads && !s_command);}
    else if (!strcmp(mode,"info"))
    {send_byte('p');send_byte('i');send_byte('u');send_byte('?');send_byte('j');send_byte('\r');send_byte('\n');assert(!g_reads && !g_refused && strstr(g_output,"PONG") && strstr(g_output,"UART rx_errors=0") && strstr(g_output,"phase=READY"));}
    else if (!strcmp(mode,"tick_wrap"))
    {g_tick+=1001U;App_BaselinePoll();assert(g_toggles==1U && strstr(g_output,"heartbeat=1"));}
    else if (!strcmp(mode,"pending_report"))
    {SwdTestReport report;uint32_t i;memset(&report,255,sizeof(report));App_SwdTestGetReport(&report);for (i=0U;i<sizeof(report);++i) {assert(((uint8_t *)&report)[i]==0U);}App_SwdTestGetReport(NULL);}
    else if (!strcmp(mode,"tx_fail"))
    {g_tx_fail=1U;if (!setjmp(g_jump)) {send_byte('p');assert(!"TX failure not reported");}assert(g_fatal==ATE_FAULT_UART_TX && !g_reads);}
    else {assert(!"unknown case");}
    printf("Long-read bare entry %s PASS (mock UART/read dispatch; no board).\n",mode);return 0;
}
