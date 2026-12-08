#include "swd_host.h"
#include "bsp_swd_port.h"
#include "ate_config.h"
#include <stddef.h>
#include <string.h>

/* 协议顺序参考Arm官方CMSIS-DAP的SW_DP.c（Apache-2.0）。
 * 本实现为本工程独立的有限同步访问层，来源/核对项见docs/swd-references.md。
 * SWD v1，1周期换向；WAIT/FAULT不带数据阶段，不修改DLCR。 */
#define DP_ID_ABORT 0x00U
#define DP_CTRL_STAT 0x04U
#define DP_SELECT 0x08U
#define DP_RDBUFF 0x0CU
#define AP_CSW 0x00U
#define AP_TAR 0x04U
#define AP_DRW 0x0CU
#define ACK_OK 1U
#define ACK_WAIT 2U
#define ACK_FAULT 4U
#define POWER_REQUEST 0x50000000U
#define POWER_ACK 0xA0000000U
#define STICKY_FLAGS 0x000000B2U
#define DHCSR_KEY 0xA05F0000U

static SwdStats s_stats;
static uint8_t s_connected;
static uint8_t s_mem_valid,s_mem_write;
static uint32_t s_mem_addr;

static void record_error(uint8_t ap,uint8_t read,uint8_t reg,SwdStatus status)
{
    if (s_stats.first_valid!=0U) {return;}
    s_stats.first_status=(uint32_t)status;s_stats.first_transfer=s_stats.transfers;
    s_stats.first_ack=s_stats.last_ack;s_stats.first_ap=ap;s_stats.first_read=read;s_stats.first_reg=reg;
    s_stats.first_mem_valid=s_mem_valid;s_stats.first_mem_write=s_mem_valid ? s_mem_write : 0U;s_stats.first_mem_addr=s_mem_valid ? s_mem_addr : 0U;
    s_stats.first_valid=1U;
}

static void write_bit(uint32_t bit)
{
    BSP_SwdPortData((uint8_t)(bit & 1U));
    BSP_SwdPortDelay();
    BSP_SwdPortClock(1U);
    BSP_SwdPortDelay();
    BSP_SwdPortClock(0U);
}

static uint32_t read_bit(void)
{
    uint32_t bit;
    /* 目标在SWCLK上升沿推进输出，必须先采样稳定的当前位，再产生下一沿。
     * 旧版在升高后延时读取，会跳过ACK第0位，把OK误读成FAULT。 */
    BSP_SwdPortDelay();
    bit = BSP_SwdPortRead();
    BSP_SwdPortClock(1U);
    BSP_SwdPortDelay();
    BSP_SwdPortClock(0U);
    return bit;
}

static void input_cycles(uint32_t count)
{
    while (count-- != 0U) { (void)read_bit(); }
}

static void idle_cycles(void)
{
    uint32_t n;
    for (n = 0U; n < 8U; ++n) { write_bit(0U); }
    BSP_SwdPortData(1U);
}

static SwdStatus transfer_once(uint8_t ap, uint8_t read, uint8_t address, uint32_t *value)
{
    uint32_t parity = 0U;
    uint32_t data = 0U;
    uint32_t ack = 0U;
    uint32_t bit;
    uint32_t n;
    uint32_t fields = (uint32_t)ap | ((uint32_t)read << 1U) |
                      ((uint32_t)address & 0x0CU);
    ++s_stats.transfers;
    write_bit(1U);
    for (n = 0U; n < 4U; ++n)
    {
        bit = (fields >> n) & 1U;
        parity ^= bit;
        write_bit(bit);
    }
    write_bit(parity);
    write_bit(0U);
    write_bit(1U);
    BSP_SwdPortDirection(0U);
    input_cycles(1U);
    for (n = 0U; n < 3U; ++n) { ack |= read_bit() << n; }
    s_stats.last_ack = ack;
    if (ack == ACK_OK)
    {
        parity = 0U;
        if (read != 0U)
        {
            for (n = 0U; n < 32U; ++n)
            {
                bit = read_bit();
                data |= bit << n;
                parity ^= bit;
            }
            bit = read_bit();
            input_cycles(1U);
            BSP_SwdPortDirection(1U);
            idle_cycles();
            if (bit != parity)
            {
                ++s_stats.parity_errors;
                return SWD_PARITY;
            }
            *value = data;
        }
        else
        {
            input_cycles(1U);
            BSP_SwdPortDirection(1U);
            data = *value;
            for (n = 0U; n < 32U; ++n)
            {
                bit = (data >> n) & 1U;
                write_bit(bit);
                parity ^= bit;
            }
            write_bit(parity);
            idle_cycles();
        }
        return SWD_OK;
    }
    /* 未知ACK时保持输入，避让可能仍由目标输出的数据阶段。 */
    input_cycles((ack == ACK_WAIT || ack == ACK_FAULT) ? 1U : 34U);
    BSP_SwdPortDirection(1U);
    idle_cycles();
    if (ack == ACK_WAIT)
    {
        ++s_stats.waits;
        return SWD_WAIT_TIMEOUT;
    }
    if (ack == ACK_FAULT)
    {
        ++s_stats.faults;
        return SWD_FAULT;
    }
    ++s_stats.protocol_errors;
    return SWD_PROTOCOL;
}

SwdStatus Swd_Transfer(uint8_t ap, uint8_t read, uint8_t address, uint32_t *value)
{
    SwdStatus status;
    uint32_t attempt;
    if (value == NULL || ap > 1U || read > 1U || (address & ~0x0CU) != 0U)
    {
        return SWD_ARGUMENT;
    }
    for (attempt = 0U; attempt < ATE_SWD_WAIT_ATTEMPTS; ++attempt)
    {
        status = transfer_once(ap, read, address, value);
        if (status != SWD_WAIT_TIMEOUT)
        {if (status!=SWD_OK) {record_error(ap,read,address,status);}return status;}
    }
    record_error(ap,read,address,SWD_WAIT_TIMEOUT);
    return SWD_WAIT_TIMEOUT;
}

static SwdStatus dp_write(uint8_t address, uint32_t value)
{
    return Swd_Transfer(0U, 0U, address, &value);
}

static SwdStatus flush_ap(void)
{
    uint32_t value;
    SwdStatus status = Swd_Transfer(0U, 1U, DP_RDBUFF, &value);
    if (status == SWD_OK) { status = Swd_Transfer(0U, 1U, DP_CTRL_STAT, &value); }
    if (status == SWD_OK && (value & STICKY_FLAGS) != 0U) { return SWD_STICKY_ERROR; }
    return status;
}

static void select_swd(void)
{
    uint32_t n;
    for (n = 0U; n < 64U; ++n) { write_bit(1U); }
    for (n = 0U; n < 16U; ++n) { write_bit(0xE79EU >> n); }
    for (n = 0U; n < 64U; ++n) { write_bit(1U); }
    idle_cycles();
}

void Swd_Init(void)
{
    s_connected = 0U;
    memset(&s_stats, 0, sizeof(s_stats));
    s_mem_valid=s_mem_write=0U;s_mem_addr=0U;
    BSP_SwdPortInit();
}

SwdStatus Swd_Connect(uint32_t *dp_id, uint32_t *ap_id)
{
    SwdStatus status = SWD_PROTOCOL;
    uint32_t attempt;
    uint32_t n;
    uint32_t value;
    uint32_t started;
    if (dp_id == NULL || ap_id == NULL) { return SWD_ARGUMENT; }
    s_connected = 0U;
    BSP_SwdPortOpen();
    for (attempt = 0U; attempt < ATE_SWD_CONNECT_ATTEMPTS; ++attempt)
    {
        select_swd();
        status = Swd_Transfer(0U, 1U, DP_ID_ABORT, dp_id);
        if (status == SWD_OK) { break; }
    }
    if (status != SWD_OK) { return status; }
    /* 本阶段只适配已确定的Cortex-M4 SW-DP，不猜测其他目标配置。 */
    if ((*dp_id & 0x0FFFFFFFU) != 0x0BA01477U) { return SWD_UNSUPPORTED; }
    status = dp_write(DP_ID_ABORT, 0x1EU);
    if (status == SWD_OK) { status = dp_write(DP_SELECT, 0U); }
    if (status == SWD_OK) { status = dp_write(DP_CTRL_STAT, POWER_REQUEST); }
    if (status != SWD_OK) { return status; }
    started = BSP_SwdPortNowMs();
    for (n = 0U; n < ATE_SWD_POLL_ATTEMPTS; ++n)
    {
        status = Swd_Transfer(0U, 1U, DP_CTRL_STAT, &value);
        if (status != SWD_OK) { return status; }
        if ((value & POWER_ACK) == POWER_ACK) { break; }
        if ((uint32_t)(BSP_SwdPortNowMs() - started) >= ATE_SWD_POLL_MS)
        {
            return SWD_POWER_TIMEOUT;
        }
        BSP_SwdPortSleepMs(1U);
    }
    if (n == ATE_SWD_POLL_ATTEMPTS) { return SWD_POWER_TIMEOUT; }
    status = dp_write(DP_SELECT, 0xF0U);
    if (status == SWD_OK) { status = Swd_Transfer(1U, 1U, AP_DRW, &value); }
    /* AP读取为posted read：第一笔返回旧值，RDBUFF才是本次数据。 */
    if (status == SWD_OK) { status = Swd_Transfer(0U, 1U, DP_RDBUFF, ap_id); }
    if (status == SWD_OK && (*ap_id == 0U || *ap_id == 0xFFFFFFFFU))
    {
        status = SWD_UNSUPPORTED;
    }
    if (status == SWD_OK) { status = dp_write(DP_SELECT, 0U); }
    value = 0x23000052U; /* AHB-AP：32位，单次地址自增，调试访问属性。 */
    if (status == SWD_OK) { status = Swd_Transfer(1U, 0U, AP_CSW, &value); }
    if (status == SWD_OK) { status = flush_ap(); }
    if (status == SWD_OK) { s_connected = 1U; }
    return status;
}

void Swd_Close(void)
{
    if (s_connected != 0U) { (void)dp_write(DP_CTRL_STAT, 0U); }
    s_connected = 0U;
    BSP_SwdPortClose();
}

void Swd_CloseRetainDebug(void)
{
    s_connected = 0U;
    BSP_SwdPortClose();
}

SwdStatus Swd_Read32(uint32_t address, uint32_t *value)
{
    uint32_t unused;
    uint32_t result;
    uint32_t ctrl_stat;
    SwdStatus status;
    if (value == NULL || (address & 3U) != 0U) { return SWD_ARGUMENT; }
    if (s_connected == 0U) { return SWD_NOT_CONNECTED; }
    s_mem_valid=1U;s_mem_write=0U;s_mem_addr=address;
    status = Swd_Transfer(1U, 0U, AP_TAR, &address);
    if (status == SWD_OK) { status = Swd_Transfer(1U, 1U, AP_DRW, &unused); }
    if (status == SWD_OK) { status = Swd_Transfer(0U, 1U, DP_RDBUFF, &result); }
    if (status == SWD_OK) { status = Swd_Transfer(0U, 1U, DP_CTRL_STAT, &ctrl_stat); }
    if (status == SWD_OK && (ctrl_stat & STICKY_FLAGS) != 0U) { status = SWD_STICKY_ERROR; }
    /* 数据与总线状态都成功才向上层提交，避免使用失败事务的旧值。 */
    if (status == SWD_OK) { *value = result; }
    if (status==SWD_STICKY_ERROR) {record_error(0U,1U,DP_CTRL_STAT,status);}
    s_mem_valid=0U;
    return status;
}

SwdStatus Swd_Write32(uint32_t address, uint32_t value)
{
    SwdStatus status;
    if ((address & 3U) != 0U) { return SWD_ARGUMENT; }
    if (s_connected == 0U) { return SWD_NOT_CONNECTED; }
    s_mem_valid=1U;s_mem_write=1U;s_mem_addr=address;
    status = Swd_Transfer(1U, 0U, AP_TAR, &address);
    if (status == SWD_OK) { status = Swd_Transfer(1U, 0U, AP_DRW, &value); }
    if (status == SWD_OK) { status = flush_ap(); }
    if (status==SWD_STICKY_ERROR) {record_error(0U,1U,DP_CTRL_STAT,status);}
    s_mem_valid=0U;
    return status;
}

static uint8_t valid_range(uint32_t address, const void *buffer, uint32_t count)
{
    return buffer != NULL && count != 0U && (address & 3U) == 0U &&
           count <= (0xFFFFFFFFU - address) / 4U + 1U;
}

SwdStatus Swd_ReadWords(uint32_t address, uint32_t *values, uint32_t count)
{
    SwdStatus status;
    uint32_t n;
    if (valid_range(address, values, count) == 0U) { return SWD_ARGUMENT; }
    for (n = 0U; n < count; ++n)
    {
        status = Swd_Read32(address + n * 4U, &values[n]);
        if (status != SWD_OK) { return status; }
    }
    return SWD_OK;
}

SwdStatus Swd_WriteWords(uint32_t address, const uint32_t *values, uint32_t count)
{
    SwdStatus status;
    uint32_t n;
    if (valid_range(address, values, count) == 0U) { return SWD_ARGUMENT; }
    for (n = 0U; n < count; ++n)
    {
        status = Swd_Write32(address + n * 4U, values[n]);
        if (status != SWD_OK) { return status; }
    }
    return SWD_OK;
}

static SwdStatus wait_halt(uint8_t halted)
{
    uint32_t value;
    uint32_t n;
    uint32_t started = BSP_SwdPortNowMs();
    SwdStatus status;
    for (n = 0U; n < ATE_SWD_POLL_ATTEMPTS; ++n)
    {
        status = Swd_Read32(SWD_DHCSR_ADDRESS, &value);
        if (status != SWD_OK) { return status; }
        if (((value & SWD_DHCSR_HALT_STATUS) != 0U) == (halted != 0U)) { return SWD_OK; }
        if ((uint32_t)(BSP_SwdPortNowMs() - started) >= ATE_SWD_POLL_MS) { break; }
        BSP_SwdPortSleepMs(1U);
    }
    return SWD_STATE_TIMEOUT;
}

SwdStatus Swd_Halt(void)
{
    SwdStatus status = Swd_Write32(SWD_DHCSR_ADDRESS, DHCSR_KEY | 3U);
    return status == SWD_OK ? wait_halt(1U) : status;
}

SwdStatus Swd_Resume(uint32_t original_debug_enable)
{
    SwdStatus status = Swd_Write32(SWD_DHCSR_ADDRESS,
        DHCSR_KEY | (original_debug_enable & SWD_DHCSR_DEBUG_ENABLE));
    return status == SWD_OK ? wait_halt(0U) : status;
}

void Swd_GetStats(SwdStats *stats)
{
    if (stats != NULL) { *stats = s_stats; }
}

const char *Swd_StatusName(SwdStatus status)
{
    static const char *const names[] = {"OK", "ARGUMENT", "WAIT_TIMEOUT", "FAULT",
        "PROTOCOL", "PARITY", "POWER_TIMEOUT", "UNSUPPORTED", "NOT_CONNECTED",
        "STATE_TIMEOUT", "STICKY_ERROR", "VERIFY_MISMATCH", "CORE_RESET", "CORE_CONTEXT", "FLASH_GUARD", "FLASH_NOT_BLANK", "FLASH_OPERATION"};
    return (uint32_t)status < sizeof(names) / sizeof(names[0]) ? names[status] : "UNKNOWN";
}
