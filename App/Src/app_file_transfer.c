#include "app_file_transfer.h"
#include "app_swd_test.h"
#include "ate_config.h"
#include "bsp_uart.h"
#include "crc32_stream.h"
#include <string.h>

#if ATE_BOARD_ROLE != ATE_ROLE_HOST_A
#error "app_file_transfer.c is only built for HOST_A."
#endif

typedef enum { LOAD_WAIT=0, LOAD_RECEIVE, LOAD_READY, LOAD_DONE, LOAD_FAILED } LoadState;
static uint8_t s_active,s_discard;
static LoadState s_state;
static uint8_t s_data[ATE_FILE_MAX_BYTES];
static char s_line[ATE_FILE_LINE_BYTES+1U];
static uint32_t s_length,s_received,s_crc,s_next,s_line_bytes,s_last_size,s_last_ms;
static uint32_t s_rx_errors,s_rx_drops;
static SwdTestResult s_job_result;
static uint32_t s_job_pending;
#define LOG(...) do { if (BSP_UartPrintf(__VA_ARGS__)!=HAL_OK) { s_state=LOAD_FAILED; } } while (0)

static uint8_t has_pending(void)
{
    SwdTestReport r;
    App_SwdTestGetReport(&r);
    return r.pending_restore!=0U || r.pending_control!=0U || r.pending_registers!=0U ||
           r.pending_flash!=0U || r.pending_flash_controller!=0U;
}

static void fail(const char *reason)
{
    s_state=LOAD_FAILED;s_line_bytes=0U;s_discard=0U;
    LOG("[HOST_A] LOAD ERR %s; send X line to exit\r\n",reason);
}

static uint8_t hex(const char *text,uint32_t length,uint32_t *result)
{
    uint32_t n,value=0U,digit;
    for (n=0U;n<length;++n)
    {
        if (text[n]>='0' && text[n]<='9') { digit=(uint32_t)(text[n]-'0'); }
        else if (text[n]>='A' && text[n]<='F') { digit=(uint32_t)(text[n]-'A')+10U; }
        else { return 0U; }
        value=(value<<4U)|digit;
    }
    *result=value;return 1U;
}

static void ready(void)
{
    LOG("[HOST_A] LOAD READY bytes=%lu, CRC=0x%08lX\r\n",
        (unsigned long)s_length,(unsigned long)s_crc);
}

static void job_reply(void)
{
    LOG("[HOST_A] LOAD JOB result=%s, code=%lu, pending=%lu\r\n",
        s_job_result==SWD_TEST_PASS && s_job_pending==0U ? "PASS" : "FAIL",
        (unsigned long)s_job_result,(unsigned long)s_job_pending);
}

static void process_line(void)
{
    uint32_t length=0U,crc=0U,seq=0U,n,byte=0U,count;
    uint8_t packet[ATE_FILE_PACKET_BYTES];
    BspUartRxStats stats;
    if (s_line_bytes==0U) { return; }
    s_line[s_line_bytes]='\0';
    if (s_line_bytes==1U && s_line[0]=='X')
    {
        LOG("[HOST_A] LOAD BYE\r\n");s_active=0U;s_state=LOAD_WAIT;s_length=s_received=0U;return;
    }
    if (s_state==LOAD_FAILED) { LOG("[HOST_A] LOAD ERR LOCKED; send X line to exit\r\n");return; }
    if (s_line[0]=='B' && s_line_bytes==19U && s_line[1]==' ' && s_line[10]==' ' &&
        hex(s_line+2U,8U,&length)!=0U && hex(s_line+11U,8U,&crc)!=0U)
    {
        if (length==0U || length>ATE_FILE_MAX_BYTES) { fail("LENGTH");return; }
        if (s_state!=LOAD_WAIT && !(s_state==LOAD_RECEIVE && s_received==0U && s_length==length && s_crc==crc))
        { fail("STATE");return; }
        s_length=length;s_crc=crc;s_received=s_next=s_last_size=0U;s_state=LOAD_RECEIVE;
        LOG("[HOST_A] LOAD ACK BEGIN bytes=%lu\r\n",(unsigned long)length);return;
    }
    if (s_line[0]=='D' && s_line_bytes>=18U && s_line_bytes<=ATE_FILE_LINE_BYTES &&
        (s_line_bytes&1U)==0U && s_line[1]==' ' && s_line[6]==' ' && s_line[s_line_bytes-9U]==' ')
    {
        count=(s_line_bytes-16U)/2U;
        if (s_state!=LOAD_RECEIVE || hex(s_line+2U,4U,&seq)==0U || hex(s_line+s_line_bytes-8U,8U,&crc)==0U)
        { fail("FRAME");return; }
        for (n=0U;n<count;++n)
        {
            if (hex(s_line+7U+2U*n,2U,&byte)==0U) { fail("HEX");return; }
            packet[n]=(uint8_t)byte;
        }
        if (Crc32_IeeeExtend(0U,packet,count)!=crc) { fail("PACKET_CRC");return; }
        if (seq==s_next && count<=s_length-s_received)
        {
            memcpy(s_data+s_received,packet,count);s_received+=count;++s_next;s_last_size=count;
        }
        else if (!(s_next>0U && seq==s_next-1U && count==s_last_size &&
                   memcmp(s_data+s_received-count,packet,count)==0))
        { fail("SEQUENCE");return; }
        LOG("[HOST_A] LOAD ACK DATA next=%04lX, bytes=%lu\r\n",(unsigned long)s_next,(unsigned long)s_received);return;
    }
    if (s_line_bytes==1U && s_line[0]=='E')
    {
        if (s_state==LOAD_READY) { ready();return; }
        if (s_state!=LOAD_RECEIVE || s_received!=s_length) { fail("INCOMPLETE");return; }
        if (Crc32_IeeeExtend(0U,s_data,s_length)!=s_crc) { fail("FILE_CRC");return; }
        s_state=LOAD_READY;ready();return;
    }
    if (s_line_bytes==1U && s_line[0]=='G')
    {
        if (s_state==LOAD_DONE) { job_reply();return; } /* ACK重发不得再次擦写。 */
        if (s_state!=LOAD_READY || has_pending()!=0U) { fail("NOT_READY");return; }
        /* 本次G帧接收期间也可能发生IRQ错误，执行前再次核对。 */
        BSP_UartGetRxStats(&stats);
        if (stats.error_events!=s_rx_errors || stats.buffer_overflow!=s_rx_drops) { fail("UART_RX");return; }
        /* 缓冲已封存，执行期间不消费新帧；所有恢复由原SWD事务引擎负责。 */
        s_job_result=App_SwdFileRun(s_data,s_length,s_crc);
        s_job_pending=has_pending();s_state=LOAD_DONE;job_reply();return;
    }
    fail("FORMAT");
}

uint8_t App_FileTransferActive(void) { return s_active; }

void App_FileTransferStart(void)
{
    BspUartRxStats stats;
    if (has_pending()!=0U) { LOG("[HOST_A] LOAD REFUSED_PENDING: use r first\r\n");return; }
    BSP_UartGetRxStats(&stats);s_rx_errors=stats.error_events;s_rx_drops=stats.buffer_overflow;
    s_active=1U;s_state=LOAD_WAIT;s_discard=0U;s_length=s_received=s_line_bytes=s_next=s_last_size=0U;
    s_last_ms=HAL_GetTick();
    LOG("[HOST_A] LOAD ENTER v=1, max_bytes=16384, packet=32; B/D/E/G/X lines\r\n");
}

void App_FileTransferPoll(void)
{
    BspUartRxStats stats;
    uint32_t n,now=HAL_GetTick();
    uint8_t byte;
    if (s_active==0U) { return; }
    BSP_UartGetRxStats(&stats);
    if (s_state!=LOAD_FAILED && (stats.error_events!=s_rx_errors || stats.buffer_overflow!=s_rx_drops)) { fail("UART_RX"); }
    if (s_state!=LOAD_DONE && s_state!=LOAD_FAILED &&
        ((s_line_bytes!=0U && (uint32_t)(now-s_last_ms)>=ATE_FILE_BYTE_TIMEOUT_MS) ||
         (uint32_t)(now-s_last_ms)>=ATE_FILE_SESSION_TIMEOUT_MS)) { fail("TIMEOUT"); }
    for (n=0U;n<ATE_UART_RX_CAPACITY && s_active!=0U;++n)
    {
        if (BSP_UartPollByte(&byte)!=HAL_OK) { break; }
        s_last_ms=HAL_GetTick();
        if (byte=='\r') { continue; }
        if (byte=='\n')
        {
            if (s_discard!=0U) { fail("LINE"); }
            else { process_line(); }
            s_line_bytes=0U;s_discard=0U;
            continue;
        }
        if (s_discard!=0U) { continue; }
        if (byte<32U || byte>126U || s_line_bytes>=ATE_FILE_LINE_BYTES) { s_discard=1U;continue; }
        s_line[s_line_bytes++]=(char)byte;
    }
}
