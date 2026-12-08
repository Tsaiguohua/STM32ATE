#include "app_file_transfer.h"
#include "app_swd_test.h"
#include "ate_config.h"
#include "bsp_uart.h"
#include "crc32_stream.h"
#include <assert.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static uint8_t queue[128],payload[ATE_FILE_MAX_BYTES];
static uint32_t head,tail,tick,jobs,total=67U,rx_error,rx_drop;
static uint8_t pending,job_fail,log_fail,inject_g_rx;
static char output[65536];static uint32_t output_bytes;
static const char *testcase;
static int is_case(const char *name) { return strcmp(testcase,name)==0; }
uint32_t HAL_GetTick(void) { return tick; }
void App_SwdTestGetReport(SwdTestReport *report) { memset(report,0,sizeof(*report));report->pending_restore=pending; }
SwdTestResult App_SwdFileRun(const uint8_t *data,uint32_t bytes,uint32_t crc)
{
    assert(bytes==total && memcmp(data,payload,total)==0);
    assert(crc==Crc32_IeeeExtend(0U,payload,total));++jobs;
    if (job_fail!=0U) { pending=1U;return SWD_TEST_RECOVERY_REQUIRED; }
    return SWD_TEST_PASS;
}
void BSP_UartGetRxStats(BspUartRxStats *stats) { memset(stats,0,sizeof(*stats));stats->error_events=rx_error;stats->buffer_overflow=rx_drop; }
HAL_StatusTypeDef BSP_UartPollByte(uint8_t *byte)
{
    if (tail==head) { return HAL_BUSY; }++tick;*byte=queue[tail++];if (*byte=='\n' && inject_g_rx!=0U) {++rx_error;inject_g_rx=0U;}return HAL_OK;
}
HAL_StatusTypeDef BSP_UartPrintf(const char *fmt,...)
{
    char line[ATE_LOG_BUFFER_SIZE];int length;va_list ap;
    va_start(ap,fmt);length=vsnprintf(line,sizeof(line),fmt,ap);va_end(ap);
    assert(length>0 && (size_t)length<sizeof(line));
    assert(output_bytes+(uint32_t)length<sizeof(output));
    memcpy(output+output_bytes,line,(size_t)length);output_bytes+=(uint32_t)length;output[output_bytes]='\0';
    return log_fail!=0U ? HAL_ERROR : HAL_OK;
}
static void feed_bytes(const uint8_t *data,uint32_t bytes)
{
    assert(bytes<=128U && head==tail);head=bytes;tail=0U;memcpy(queue,data,bytes);App_FileTransferPoll();assert(tail==head);
}
static void line(const char *s)
{
    uint8_t buf[128];size_t n=strlen(s);assert(n+2U<=sizeof(buf));memcpy(buf,s,n);buf[n]='\r';buf[n+1U]='\n';feed_bytes(buf,(uint32_t)n+2U);
}
static void begin(uint32_t bytes,uint32_t crc)
{
    char frame[32];snprintf(frame,sizeof(frame),"B %08lX %08lX",(unsigned long)bytes,(unsigned long)crc);line(frame);
}
static void data(uint32_t seq,uint32_t offset,uint32_t bytes,uint8_t bad_crc)
{
    static const char h[]="0123456789ABCDEF";char frame[81];uint32_t i;int at;
    at=snprintf(frame,sizeof(frame),"D %04lX ",(unsigned long)seq);
    for (i=0U;i<bytes;++i) { frame[at++]=h[payload[offset+i]>>4U];frame[at++]=h[payload[offset+i]&15U]; }
    assert(snprintf(frame+at,sizeof(frame)-(size_t)at," %08lX",(unsigned long)(Crc32_IeeeExtend(0U,payload+offset,bytes)^bad_crc))==9);
    line(frame);
}
static void upload(void)
{
    uint32_t offset,n,seq=0U;begin(total,Crc32_IeeeExtend(0U,payload,total));
    for (offset=0U;offset<total;offset+=n)
    {
        n=total-offset;if (n>32U) { n=32U; }data(seq++,offset,n,0U);
    }
    line("E");
}
int main(int argc,char **argv)
{
    uint32_t n;FILE *f;char frame[128];assert(argc>=2);testcase=argv[1];
    for (n=0U;n<sizeof(payload);++n) { payload[n]=(uint8_t)(n*37U+(n>>8U)); }
    if (is_case("maximum")) { total=16384U; }
    if (is_case("one_byte")) { total=1U; }
    if (is_case("pending")) { pending=1U; }
    if (is_case("tick_wrap")) { tick=0xFFFFFFF0U; }
    App_FileTransferStart();
    if (is_case("pending")) { assert(App_FileTransferActive()==0U && jobs==0U);goto finish; }
    assert(App_FileTransferActive()!=0U);
    if (is_case("pc_frames"))
    {
        assert(argc==3);total=4099U;f=fopen(argv[2],"r");assert(f!=NULL);
        while (fgets(frame,sizeof(frame),f)!=NULL) { frame[strcspn(frame,"\r\n")]='\0';line(frame); }
        fclose(f);assert(jobs==1U);goto finish;
    }
    if (is_case("zero_length")) { begin(0U,0U); }
    else if (is_case("too_large")) { begin(16385U,0U); }
    else if (is_case("begin_conflict")) { begin(total,0U);begin(total+1U,0U); }
    else if (is_case("legacy_command_shield")) { line("c"); }
    else if (is_case("early_execute")) { line("G"); }
    else if (is_case("incomplete")) { begin(total,0U);line("E"); }
    else if (is_case("packet_crc")) { begin(total,0U);data(0U,0U,32U,1U); }
    else if (is_case("out_of_order")) { begin(total,0U);data(1U,0U,32U,0U); }
    else if (is_case("file_crc"))
    { begin(32U,0U);data(0U,0U,32U,0U);line("E"); }
    else if (is_case("overrun_length")) { begin(1U,0U);data(0U,0U,32U,0U); }
    else if (is_case("oversized_line")) { memset(frame,'A',81U);frame[81]='\0';line(frame); }
    else if (is_case("non_ascii")) { const uint8_t x[]={0U,'\n'};feed_bytes(x,2U); }
    else if (is_case("timeout")) { tick+=ATE_FILE_SESSION_TIMEOUT_MS;App_FileTransferPoll(); }
    else if (is_case("byte_timeout")) { const uint8_t x[]={'B',' '};feed_bytes(x,2U);tick+=ATE_FILE_BYTE_TIMEOUT_MS;App_FileTransferPoll(); }
    else if (is_case("uart_error")) { ++rx_error;App_FileTransferPoll(); }
    else if (is_case("uart_drop")) { ++rx_drop;App_FileTransferPoll(); }
    else if (is_case("log_failure")) { log_fail=1U;begin(total,0U);log_fail=0U; }
    else if (is_case("sealed")) { upload();data(3U,64U,3U,0U); }
    else if (is_case("duplicate_changed"))
    { begin(total,0U);data(0U,0U,32U,0U);payload[0]^=1U;data(0U,0U,32U,0U); }
    else
    {
        if (is_case("duplicate_begin")) { begin(total,Crc32_IeeeExtend(0U,payload,total)); }
        if (is_case("duplicate_data"))
        {
            begin(total,Crc32_IeeeExtend(0U,payload,total));data(0U,0U,32U,0U);data(0U,0U,32U,0U);data(1U,32U,32U,0U);data(2U,64U,3U,0U);line("E");
        }
        else { upload(); }
        assert(strstr(output,"LOAD READY bytes=")!=NULL && jobs==0U);
        if (is_case("duplicate_end")) { line("E"); }
        if (is_case("job_failure")) { job_fail=1U; }
        if (is_case("job_log_failure")) { log_fail=1U; }
        if (is_case("commit_uart_error")) { inject_g_rx=1U; }
        line("G");
        if (is_case("commit_uart_error")) { assert(jobs==0U && strstr(output,"LOAD ERR UART_RX")!=NULL);goto finish; }
        assert(jobs==1U);
        if (is_case("job_log_failure"))
        { log_fail=0U;line("G");assert(jobs==1U && strstr(output,"LOAD ERR LOCKED")!=NULL);goto finish; }
        if (is_case("duplicate_execute") || is_case("job_failure")) { line("G");assert(jobs==1U); }
        if (is_case("job_failure")) { assert(strstr(output,"result=FAIL, code=4, pending=1")!=NULL); }
        else { assert(strstr(output,"result=PASS, code=1, pending=0")!=NULL); }
        goto finish;
    }
    line("G");assert(jobs==0U && strstr(output,"LOAD ERR")!=NULL);
finish:
    if (is_case("tick_wrap")) { assert(tick<0xFFFFFFF0U); }
    if (App_FileTransferActive()!=0U) { line("X"); }
    assert(App_FileTransferActive()==0U);
    printf("file_transfer %s PASS\n",testcase);return 0;
}
