#include "byte_ring.h"
#include <stddef.h>

uint8_t ByteRing_Init(ByteRing *ring, uint8_t *storage, uint16_t capacity)
{
    if (ring == NULL)
    {
        return 0U;
    }
    ring->storage = storage;
    ring->capacity = capacity;
    ring->read_index = 0U;
    ring->write_index = 0U;
    ring->count = 0U;
    return (storage != NULL) && (capacity != 0U) ? 1U : 0U;
}

uint8_t ByteRing_Push(ByteRing *ring, uint8_t byte)
{
    if ((ring == NULL) || (ring->storage == NULL) ||
        (ring->capacity == 0U) || (ring->count >= ring->capacity))
    {
        return 0U;
    }
    ring->storage[ring->write_index] = byte;
    ++ring->write_index;
    if (ring->write_index >= ring->capacity)
    {
        ring->write_index = 0U;
    }
    ++ring->count;
    return 1U;
}

uint8_t ByteRing_Pop(ByteRing *ring, uint8_t *byte)
{
    if ((ring == NULL) || (ring->storage == NULL) ||
        (byte == NULL) || (ring->count == 0U))
    {
        return 0U;
    }
    *byte = ring->storage[ring->read_index];
    ++ring->read_index;
    if (ring->read_index >= ring->capacity)
    {
        ring->read_index = 0U;
    }
    --ring->count;
    return 1U;
}

uint16_t ByteRing_Count(const ByteRing *ring)
{
    return ring != NULL ? ring->count : 0U;
}
