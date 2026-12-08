#ifndef SWD_CORE_H
#define SWD_CORE_H
#include "swd_host.h"

#define SWD_CORE_XPSR 16U
#define SWD_CORE_PC 15U
#define SWD_CORE_DCRSR 0xE000EDF4U
#define SWD_CORE_DCRDR 0xE000EDF8U
#define SWD_CORE_MASKINTS 8U
#define SWD_CORE_THUMB 0x01000000U
#define SWD_CORE_IPSR_MASK 0x1FFU

/* 只适配本阶段使用的R0..R15和xPSR，所有寄存器传输要求目标暂停。 */
SwdStatus SwdCore_Read(uint8_t reg, uint32_t *value);
SwdStatus SwdCore_Write(uint8_t reg, uint32_t value);
SwdStatus SwdCore_Halt(void);
SwdStatus SwdCore_SetMask(uint8_t masked);
SwdStatus SwdCore_RunToHalt(void);
SwdStatus SwdCore_RunToHaltFor(uint32_t timeout_ms);
SwdStatus SwdCore_Resume(uint32_t original_debug_enable);
/* Begin在暂停后清除旧复位指示；后续所有DHCSR观察累计锁存新复位。
 * Swd_Init不清除此状态，手动r重连仍能拒绝跨复位写回旧上下文。
 */
SwdStatus SwdCore_WatchBegin(void);
void SwdCore_WatchEnd(void);
uint8_t SwdCore_ResetSeen(void);
#endif
