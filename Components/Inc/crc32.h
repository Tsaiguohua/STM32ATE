#ifndef CRC32_H
#define CRC32_H

#include <stdint.h>

/* CRC-32/ISO-HDLC：poly=0x04C11DB7，refin/refout=true，init/xorout=FFFFFFFF。
 * length>0 时 data 必须指向有效数据；length=0 时允许 data=NULL。
 */
uint32_t Crc32_Ieee(const uint8_t *data, uint32_t length);

#endif
