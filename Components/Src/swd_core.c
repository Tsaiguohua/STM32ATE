#include "swd_core.h"
#include "bsp_swd_port.h"
#include "ate_config.h"
#include <stddef.h>

#define DEBUG_KEY 0xA05F0000U
#define HALT_REQUEST 2U
#define REG_READY (1U << 16U)
#define RESET_STICKY (1U << 25U)
#define REG_WRITE (1U << 16U)
static uint8_t s_watching;
static uint8_t s_reset_seen;

static SwdStatus read_state(uint32_t *state)
{
    SwdStatus status=Swd_Read32(SWD_DHCSR_ADDRESS,state);
    if (status==SWD_OK && s_watching!=0U && (*state & RESET_STICKY)!=0U)
    {
        s_reset_seen=1U;
    }
    return status;
}

static SwdStatus require_halt(void)
{
    uint32_t state=0U;
    SwdStatus status=read_state(&state);
    if (status!=SWD_OK) { return status; }
    if (s_watching!=0U && s_reset_seen!=0U) { return SWD_CORE_RESET; }
    return (state & (SWD_DHCSR_HALT_STATUS|SWD_DHCSR_DEBUG_ENABLE))==
        (SWD_DHCSR_HALT_STATUS|SWD_DHCSR_DEBUG_ENABLE) ? SWD_OK : SWD_CORE_CONTEXT;
}

static SwdStatus wait_state(uint32_t mask,uint32_t expected,uint8_t must_halt)
{
    uint32_t n,state=0U,started=BSP_SwdPortNowMs();
    SwdStatus status;
    for (n=0U;n<ATE_SWD_POLL_ATTEMPTS;++n)
    {
        status=read_state(&state);
        if (status!=SWD_OK) { return status; }
        if (s_watching!=0U && s_reset_seen!=0U) { return SWD_CORE_RESET; }
        if (must_halt!=0U && (state & SWD_DHCSR_HALT_STATUS)==0U) { return SWD_CORE_CONTEXT; }
        if ((state & mask)==expected) { return SWD_OK; }
        if ((uint32_t)(BSP_SwdPortNowMs()-started)>=ATE_SWD_POLL_MS) { break; }
        BSP_SwdPortSleepMs(1U);
    }
    return SWD_STATE_TIMEOUT;
}

SwdStatus SwdCore_Read(uint8_t reg,uint32_t *value)
{
    SwdStatus status;
    if (reg>SWD_CORE_XPSR || value==NULL) { return SWD_ARGUMENT; }
    status=require_halt();
    if (status==SWD_OK) { status=Swd_Write32(SWD_CORE_DCRSR,reg); }
    if (status==SWD_OK) { status=wait_state(REG_READY,REG_READY,1U); }
    if (status==SWD_OK) { status=Swd_Read32(SWD_CORE_DCRDR,value); }
    return status;
}

SwdStatus SwdCore_Write(uint8_t reg,uint32_t value)
{
    SwdStatus status;
    if (reg>SWD_CORE_XPSR) { return SWD_ARGUMENT; }
    status=require_halt();
    if (status==SWD_OK) { status=Swd_Write32(SWD_CORE_DCRDR,value); }
    if (status==SWD_OK) { status=Swd_Write32(SWD_CORE_DCRSR,(uint32_t)reg|REG_WRITE); }
    if (status==SWD_OK) { status=wait_state(REG_READY,REG_READY,1U); }
    return status;
}

SwdStatus SwdCore_Halt(void)
{
    uint32_t state=0U,mask;
    SwdStatus status=read_state(&state);
    if (status!=SWD_OK) { return status; }
    if (s_watching!=0U && s_reset_seen!=0U) { return SWD_CORE_RESET; }
    /* 未启用调试时控制位读值不可依赖；有调试时原样保留MASKINTS。 */
    mask=(state & SWD_DHCSR_DEBUG_ENABLE)!=0U ? state & SWD_CORE_MASKINTS : 0U;
    status=Swd_Write32(SWD_DHCSR_ADDRESS,DEBUG_KEY|SWD_DHCSR_DEBUG_ENABLE|HALT_REQUEST|mask);
    return status==SWD_OK ? wait_state(SWD_DHCSR_HALT_STATUS,SWD_DHCSR_HALT_STATUS,0U) : status;
}

SwdStatus SwdCore_SetMask(uint8_t masked)
{
    SwdStatus status;
    if (masked>1U) { return SWD_ARGUMENT; }
    status=require_halt();
    if (status==SWD_OK)
    {
        status=Swd_Write32(SWD_DHCSR_ADDRESS,DEBUG_KEY|3U|(masked!=0U ? SWD_CORE_MASKINTS : 0U));
    }
    return status==SWD_OK ? wait_state(SWD_DHCSR_HALT_STATUS|SWD_CORE_MASKINTS,
        SWD_DHCSR_HALT_STATUS|(masked!=0U ? SWD_CORE_MASKINTS : 0U),1U) : status;
}

SwdStatus SwdCore_RunToHaltFor(uint32_t timeout_ms)
{
    uint32_t state=0U,n,started;
    if (timeout_ms==0U || timeout_ms>10000U) { return SWD_ARGUMENT; }
    SwdStatus status=read_state(&state);
    if (status!=SWD_OK) { return status; }
    if (s_watching!=0U && s_reset_seen!=0U) { return SWD_CORE_RESET; }
    if ((state & (SWD_DHCSR_HALT_STATUS|SWD_CORE_MASKINTS|SWD_DHCSR_DEBUG_ENABLE))!=
        (SWD_DHCSR_HALT_STATUS|SWD_CORE_MASKINTS|SWD_DHCSR_DEBUG_ENABLE)) { return SWD_CORE_CONTEXT; }
    /* MASKINTS已在暂停时单独设置；本次只释放HALT。不能先等待运行态，
     * 极短载荷可能在第一笔DHCSR回读前就已执行BKPT。结果/PC由应用核验。 */
    status=Swd_Write32(SWD_DHCSR_ADDRESS,DEBUG_KEY|SWD_DHCSR_DEBUG_ENABLE|SWD_CORE_MASKINTS);
    if (status!=SWD_OK) { return status; }
    started=BSP_SwdPortNowMs();
    for (n=0U;n<4096U;++n)
    {
        status=read_state(&state);
        if (status!=SWD_OK) { return status; }
        if (s_watching!=0U && s_reset_seen!=0U) { return SWD_CORE_RESET; }
        if ((state&SWD_DHCSR_HALT_STATUS)!=0U) { return SWD_OK; }
        if ((uint32_t)(BSP_SwdPortNowMs()-started)>=timeout_ms) { break; }
        BSP_SwdPortSleepMs(1U);
    }
    return SWD_STATE_TIMEOUT;
}
SwdStatus SwdCore_RunToHalt(void) { return SwdCore_RunToHaltFor(ATE_SWD_POLL_MS); }

SwdStatus SwdCore_Resume(uint32_t original_debug_enable)
{
    uint32_t state=0U;
    SwdStatus status=read_state(&state);
    if (status!=SWD_OK) { return status; }
    if (s_watching!=0U && s_reset_seen!=0U) { return SWD_CORE_RESET; }
    if ((state & (SWD_DHCSR_DEBUG_ENABLE|SWD_CORE_MASKINTS))==
        (SWD_DHCSR_DEBUG_ENABLE|SWD_CORE_MASKINTS))
    {
        if ((state & SWD_DHCSR_HALT_STATUS)==0U) { status=SwdCore_Halt(); }
        if (status==SWD_OK) { status=SwdCore_SetMask(0U); }
    }
    if (status==SWD_OK)
    {
        status=Swd_Write32(SWD_DHCSR_ADDRESS,DEBUG_KEY|(original_debug_enable & SWD_DHCSR_DEBUG_ENABLE));
    }
    return status==SWD_OK ? wait_state(SWD_DHCSR_HALT_STATUS,0U,0U) : status;
}

SwdStatus SwdCore_WatchBegin(void)
{
    uint32_t state=0U;
    SwdStatus status;
    if (s_watching!=0U) { return SWD_CORE_CONTEXT; }
    status=require_halt(); /* 第一次读取清理此前旧复位指示。 */
    if (status==SWD_OK) { status=read_state(&state); }
    if (status!=SWD_OK) { return status; }
    if ((state & RESET_STICKY)!=0U) { return SWD_CORE_RESET; }
    s_reset_seen=0U;
    s_watching=1U;
    return SWD_OK;
}
void SwdCore_WatchEnd(void) { s_watching=0U; }
uint8_t SwdCore_ResetSeen(void) { return s_reset_seen; }
