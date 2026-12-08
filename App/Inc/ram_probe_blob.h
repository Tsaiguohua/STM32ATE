#ifndef RAM_PROBE_BLOB_H
#define RAM_PROBE_BLOB_H
#include <stdint.h>
/* 对应tools/ram_probe.s；由ARMASM/ARMLINK/FromELF重建并逐字节核对。
 * LDR R1,[R0]; MVNS R1,R1; STR R1,[R0,#4]; BKPT; B .; NOP。
 */
#define ATE_RAM_PROBE_BYTES 12U
#define ATE_RAM_PROBE_BKPT_OFFSET 6U
static const uint32_t s_ram_probe_words[3]={0x43C96801U,0xBE006041U,0xBF00E7FEU};
#endif
