#include "swd_host.h"
#include "bsp_swd_port.h"
#include "ate_config.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

/* 以引脚采样序列驱动实际swd_host.c，不链接其GPIO实现。 */
static uint8_t input[100000], output[100000];
static uint32_t in_count, in_pos, out_count, tick;
static uint8_t direction, clock_pin, data_pin, input_level = 1U;

void BSP_SwdPortInit(void) { direction = 0U; clock_pin = 0U; }
void BSP_SwdPortOpen(void) { direction = 1U; clock_pin = 0U; }
void BSP_SwdPortClose(void) { direction = 0U; }
void BSP_SwdPortClock(uint8_t high)
{
    if (high != 0U)
    {
        assert(clock_pin == 0U);
        if (direction != 0U) { assert(out_count < sizeof(output)); output[out_count++] = data_pin; }
        else
        {
            /* 目标按实际时钟沿推进，不能在主机Read调用时才推进数据。 */
            assert(in_pos < in_count);
            input_level = input[in_pos++];
        }
    }
    clock_pin = high;
}
void BSP_SwdPortData(uint8_t high) { assert(direction != 0U); data_pin = high; }
uint8_t BSP_SwdPortRead(void)
{
    assert(direction == 0U);
    return input_level;
}
void BSP_SwdPortDirection(uint8_t value) { assert(clock_pin == 0U); direction = value; }
void BSP_SwdPortDelay(void) {}
void BSP_SwdPortReset(uint8_t asserted) { assert(asserted == 0U); }
uint32_t BSP_SwdPortNowMs(void) { return tick; }
void BSP_SwdPortSleepMs(uint32_t ms) { tick += ms; }

static void push(uint32_t bit) { assert(in_count < sizeof(input)); input[in_count++] = (uint8_t)(bit & 1U); }
static void queue(uint32_t ack, uint8_t read, uint32_t value, uint8_t bad_parity)
{
    uint32_t i, parity = 0U;
    for (i = 0U; i < 3U; ++i) { push(ack >> i); }
    if (ack == 1U && read != 0U)
    {
        for (i = 0U; i < 32U; ++i) { push(value >> i); parity ^= (value >> i) & 1U; }
        push(parity ^ bad_parity);
    }
    /* 首个输入上升沿已推出ACK0；尾部包含释放和换向的两个周期。 */
    if (ack == 1U || ack == 2U || ack == 4U) { push(1U); push(1U); }
    else { for (i = 0U; i < 35U; ++i) { push(1U); } }
}

static uint32_t bits(uint32_t offset, uint32_t count)
{
    uint32_t i, value = 0U;
    for (i = 0U; i < count; ++i) { value |= (uint32_t)output[offset + i] << i; }
    return value;
}
static void queue_connect(uint32_t power_polls)
{
    uint32_t n;
    queue(1U, 1U, 0x2BA01477U, 0U);
    queue(1U, 0U, 0U, 0U); /* ABORT */
    queue(1U, 0U, 0U, 0U); /* SELECT */
    queue(1U, 0U, 0U, 0U); /* power request */
    for (n = 0U; n < power_polls; ++n) { queue(1U, 1U, 0U, 0U); }
    queue(1U, 1U, 0xA0000000U, 0U);
    queue(1U, 0U, 0U, 0U); /* AP bank F */
    queue(1U, 1U, 0xDEADDEADU, 0U); /* AP posted旧值必须丢弃 */
    queue(1U, 1U, 0x24770011U, 0U); /* AP IDR实际值 */
    queue(1U, 0U, 0U, 0U); /* AP bank 0 */
    queue(1U, 0U, 0U, 0U); /* CSW */
    queue(1U, 1U, 0U, 0U); /* flush */
    queue(1U, 1U, 0xA0000000U, 0U);
}

int main(int argc, char **argv)
{
    uint32_t value = 0xCAFEBABEU, dp = 0U, ap = 0U, n;
    SwdStats stats;
    assert(argc == 2);
    Swd_Init();
    BSP_SwdPortOpen();
    if (strcmp(argv[1], "read_frame") == 0)
    {
        queue(1U, 1U, 0x2BA01477U, 0U);
        assert(Swd_Transfer(0U, 1U, 0U, &value) == SWD_OK);
        assert(value == 0x2BA01477U && bits(0U, 8U) == 0xA5U && out_count == 16U);
    }
    else if (strcmp(argv[1], "write_frame") == 0)
    {
        value = 0x12345678U;
        queue(1U, 0U, 0U, 0U);
        assert(Swd_Transfer(1U, 0U, 4U, &value) == SWD_OK);
        assert(bits(0U, 8U) == 0x8BU && bits(8U, 32U) == value);
        assert(output[40] == 1U && out_count == 49U);
    }
    else if (strcmp(argv[1], "parity") == 0)
    {
        queue(1U, 1U, 0x12345678U, 1U);
        assert(Swd_Transfer(0U, 1U, 0U, &value) == SWD_PARITY);
        assert(value == 0xCAFEBABEU);
        Swd_GetStats(&stats); assert(stats.parity_errors == 1U);
        assert(stats.first_valid && stats.first_status==SWD_PARITY && stats.first_ack==1U && !stats.first_mem_valid);
    }
    else if (strcmp(argv[1], "wait_then_ok") == 0)
    {
        queue(2U, 1U, 0U, 0U); queue(2U, 1U, 0U, 0U); queue(1U, 1U, 0x55U, 0U);
        assert(Swd_Transfer(0U, 1U, 0U, &value) == SWD_OK && value == 0x55U);
        Swd_GetStats(&stats); assert(stats.waits == 2U && stats.transfers == 3U);
        assert(!stats.first_valid);
    }
    else if (strcmp(argv[1], "wait_limit") == 0)
    {
        for (n = 0U; n < ATE_SWD_WAIT_ATTEMPTS; ++n) { queue(2U, 0U, 0U, 0U); }
        assert(Swd_Transfer(1U, 0U, 0U, &value) == SWD_WAIT_TIMEOUT);
        Swd_GetStats(&stats); assert(stats.transfers == ATE_SWD_WAIT_ATTEMPTS);
        assert(stats.first_valid && stats.first_ack==2U && stats.first_status==SWD_WAIT_TIMEOUT);
    }
    else if (strcmp(argv[1], "fault") == 0)
    {
        queue(4U, 0U, 0U, 0U);
        assert(Swd_Transfer(1U, 0U, 0U, &value) == SWD_FAULT);
        Swd_GetStats(&stats); assert(stats.transfers == 1U && stats.faults == 1U);
    }
    else if (strncmp(argv[1], "protocol",8U) == 0)
    {
        uint32_t ack=argv[1][8]!=0 ? (uint32_t)(argv[1][8]-'0') : 7U;
        assert(ack==0U || ack==3U || ack==5U || ack==6U || ack==7U);queue(ack, 1U, 0U, 0U);
        assert(Swd_Transfer(0U, 1U, 0U, &value) == SWD_PROTOCOL);
        Swd_GetStats(&stats); assert(stats.protocol_errors == 1U && direction == 1U);
        assert(stats.first_valid && stats.first_ack==ack && stats.first_status==SWD_PROTOCOL && !stats.first_mem_valid);
    }
    else if (strcmp(argv[1], "ap_posted_read") == 0)
    {
        queue_connect(0U);
        assert(Swd_Connect(&dp, &ap) == SWD_OK && ap == 0x24770011U);
        assert(bits(64U, 16U) == 0xE79EU);
        queue(1U, 0U, 0U, 0U);
        queue(1U, 1U, 0x11111111U, 0U);
        queue(1U, 1U, 0x89ABCDEFU, 0U);
        queue(1U, 1U, 0xA0000000U, 0U);
        assert(Swd_Read32(0x2001FF40U, &value) == SWD_OK && value == 0x89ABCDEFU);
        queue(1U, 0U, 0U, 0U); /* close的power release */
        Swd_Close(); assert(direction == 0U);
    }
    else if (strcmp(argv[1], "sticky_write") == 0)
    {
        queue_connect(0U); assert(Swd_Connect(&dp, &ap) == SWD_OK);
        queue(1U, 0U, 0U, 0U); queue(1U, 0U, 0U, 0U);
        queue(1U, 1U, 0U, 0U); queue(1U, 1U, 0xA0000020U, 0U);
        assert(Swd_Write32(0x2001FF40U, value) == SWD_STICKY_ERROR);
    }
    else if (strcmp(argv[1], "sticky_read") == 0)
    {
        queue_connect(0U); assert(Swd_Connect(&dp, &ap) == SWD_OK);
        queue(1U, 0U, 0U, 0U); queue(1U, 1U, 0U, 0U);
        queue(1U, 1U, 0xBAD0BAD0U, 0U); queue(1U, 1U, 0xA0000020U, 0U);
        assert(Swd_Read32(0x2001FF40U, &value) == SWD_STICKY_ERROR && value == 0xCAFEBABEU);
    }
    else if (strcmp(argv[1], "power_timeout") == 0)
    {
        queue(1U, 1U, 0x2BA01477U, 0U);
        for (n = 0U; n < 3U; ++n) { queue(1U, 0U, 0U, 0U); }
        for (n = 0U; n < ATE_SWD_POLL_ATTEMPTS; ++n) { queue(1U, 1U, 0U, 0U); }
        assert(Swd_Connect(&dp, &ap) == SWD_POWER_TIMEOUT);
    }
    else if (strcmp(argv[1], "halt_timeout") == 0)
    {
        queue_connect(0U); assert(Swd_Connect(&dp, &ap) == SWD_OK);
        queue(1U, 0U, 0U, 0U); queue(1U, 0U, 0U, 0U);
        queue(1U, 1U, 0U, 0U); queue(1U, 1U, 0xA0000000U, 0U);
        for (n = 0U; n < ATE_SWD_POLL_ATTEMPTS; ++n)
        {
            queue(1U, 0U, 0U, 0U); queue(1U, 1U, 0U, 0U);
            queue(1U, 1U, 0U, 0U); queue(1U, 1U, 0xA0000000U, 0U);
        }
        assert(Swd_Halt() == SWD_STATE_TIMEOUT);
    }
    else if (strcmp(argv[1], "tick_wrap") == 0)
    {
        tick = 0xFFFFFFF0U;
        queue_connect(32U);
        assert(Swd_Connect(&dp, &ap) == SWD_OK && tick == 16U);
    }
    else if (strcmp(argv[1], "disconnected") == 0)
    {
        for (n = 0U; n < ATE_SWD_CONNECT_ATTEMPTS; ++n) { queue(7U, 1U, 0U, 0U); }
        assert(Swd_Connect(&dp, &ap) == SWD_PROTOCOL);
        Swd_Close(); assert(direction == 0U);
        Swd_GetStats(&stats); assert(stats.transfers == ATE_SWD_CONNECT_ATTEMPTS);
    }
    else if (strcmp(argv[1], "retain_debug") == 0)
    {
        uint32_t before_transfers;
        queue_connect(0U); assert(Swd_Connect(&dp, &ap) == SWD_OK);
        Swd_GetStats(&stats); before_transfers=stats.transfers;
        Swd_CloseRetainDebug();
        Swd_GetStats(&stats);
        assert(direction==0U && stats.transfers==before_transfers);
        assert(Swd_Read32(0x20000000U,&value)==SWD_NOT_CONNECTED);
        Swd_Close(); /* 已断开，不得再发DP掉电事务。 */
        Swd_GetStats(&stats); assert(stats.transfers==before_transfers);
    }
    else if (strcmp(argv[1],"first_mem_error")==0)
    {
        uint32_t values[3]={0xAAAAAAAAU,0xBBBBBBBBU,0xCCCCCCCCU},before;
        queue_connect(0U);assert(Swd_Connect(&dp,&ap)==SWD_OK);Swd_GetStats(&stats);before=stats.transfers;
        for (n=0U;n<2U;++n)
        {queue(1U,0U,0U,0U);queue(1U,1U,0U,0U);queue(1U,1U,0x12340000U+n,0U);queue(1U,1U,0xA0000000U,0U);}
        queue(1U,0U,0U,0U);queue(7U,1U,0U,0U);
        assert(Swd_ReadWords(0x08000740U,values,3U)==SWD_PROTOCOL && values[2]==0xCCCCCCCCU);
        Swd_GetStats(&stats);assert(stats.first_transfer==before+10U && stats.first_ack==7U && stats.first_ap==1U && stats.first_read==1U && stats.first_reg==12U);
        assert(stats.first_mem_valid && !stats.first_mem_write && stats.first_mem_addr==0x08000748U);
        queue(1U,0U,0U,0U);Swd_Close();Swd_GetStats(&stats);
        assert(stats.last_ack==1U && stats.first_ack==7U && stats.first_mem_addr==0x08000748U);
        BSP_SwdPortOpen();queue(4U,0U,0U,0U);assert(Swd_Transfer(0U,0U,4U,&value)==SWD_FAULT);
        Swd_GetStats(&stats);assert(stats.first_ack==7U && stats.first_transfer==before+10U);
        Swd_Init();Swd_GetStats(&stats);assert(!stats.first_valid && !stats.transfers);
    }
    else if (strcmp(argv[1],"mem_write_error")==0 || strcmp(argv[1],"mem_wait_error")==0)
    {
        queue_connect(0U);assert(Swd_Connect(&dp,&ap)==SWD_OK);
        if (!strcmp(argv[1],"mem_write_error"))
        {queue(3U,0U,0U,0U);assert(Swd_Write32(0x2001FF40U,value)==SWD_PROTOCOL);}
        else
        {for (n=0U;n<ATE_SWD_WAIT_ATTEMPTS;++n) {queue(2U,0U,0U,0U);}assert(Swd_Read32(0x2001FF40U,&value)==SWD_WAIT_TIMEOUT);}
        Swd_GetStats(&stats);assert(stats.first_mem_valid && stats.first_mem_addr==0x2001FF40U && stats.first_ap==1U && stats.first_read==0U && stats.first_reg==4U);
        assert(stats.first_mem_write==(!strcmp(argv[1],"mem_write_error") ? 1U : 0U));
    }
    else if (strcmp(argv[1], "arguments") == 0)
    {
        assert(Swd_Transfer(2U, 0U, 0U, &value) == SWD_ARGUMENT);
        assert(Swd_Transfer(0U, 0U, 1U, &value) == SWD_ARGUMENT);
        assert(Swd_Read32(0U, &value) == SWD_NOT_CONNECTED);
        assert(Swd_WriteWords(0xFFFFFFFCU, &value, 2U) == SWD_ARGUMENT);
        assert(Swd_ReadWords(1U, &value, 1U) == SWD_ARGUMENT);
        assert(Swd_Connect(NULL, &ap) == SWD_ARGUMENT && out_count == 0U);
    }
    else { assert(!"unknown case"); }
    assert(in_pos == in_count);
    printf("PASS swd_protocol/%s\n", argv[1]);
    return 0;
}
