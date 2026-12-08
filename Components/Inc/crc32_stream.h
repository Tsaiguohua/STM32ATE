#ifndef CRC32_STREAM_H
#define CRC32_STREAM_H
#include <stdint.h>

/* 参数crc为上一块已完成xorout的CRC；第一块传0，与zlib.crc32语义一致。
 * length>0时data必须有效；length=0允许NULL并原样返回crc。
 * 单独编译此扩展，避免改变已经建立基准的B固件。
 */
uint32_t Crc32_IeeeExtend(uint32_t crc, const uint8_t *data, uint32_t length);
#endif
