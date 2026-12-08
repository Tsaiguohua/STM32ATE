#include "crc32.h"

#define CRC32_REFLECTED_POLYNOMIAL   0xEDB88320U
#define CRC32_INITIAL_VALUE         0xFFFFFFFFU

uint32_t Crc32_Ieee(const uint8_t *data, uint32_t length)
{
    uint32_t crc = CRC32_INITIAL_VALUE;
    uint32_t index;
    uint32_t bit;

    for (index = 0U; index < length; ++index)
    {
        crc ^= data[index];
        for (bit = 0U; bit < 8U; ++bit)
        {
            crc = (crc & 1U) != 0U ?
                  (crc >> 1U) ^ CRC32_REFLECTED_POLYNOMIAL : crc >> 1U;
        }
    }
    return crc ^ CRC32_INITIAL_VALUE;
}
