#include "crc32_stream.h"

#define CRC32_POLYNOMIAL 0xEDB88320U
#define CRC32_XOROUT 0xFFFFFFFFU

uint32_t Crc32_IeeeExtend(uint32_t crc, const uint8_t *data, uint32_t length)
{
    uint32_t n, bit;
    crc ^= CRC32_XOROUT;
    for (n = 0U; n < length; ++n)
    {
        crc ^= data[n];
        for (bit = 0U; bit < 8U; ++bit)
        {
            crc = (crc & 1U) != 0U ? (crc >> 1U) ^ CRC32_POLYNOMIAL : crc >> 1U;
        }
    }
    return crc ^ CRC32_XOROUT;
}
