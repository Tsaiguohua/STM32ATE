#ifndef BYTE_RING_H
#define BYTE_RING_H

#include <stdint.h>

/* 无动态内存；调用者负责串行化 Push/Pop/Count，不是无锁队列。
 * UART 的 Push 在 ISR，主循环 Pop/Count 在保存 PRIMASK 的短临界区内。
 */
typedef struct
{
    uint8_t *storage;
    uint16_t capacity;
    uint16_t read_index;
    uint16_t write_index;
    uint16_t count;
} ByteRing;

uint8_t ByteRing_Init(ByteRing *ring, uint8_t *storage, uint16_t capacity);
uint8_t ByteRing_Push(ByteRing *ring, uint8_t byte);
uint8_t ByteRing_Pop(ByteRing *ring, uint8_t *byte);
uint16_t ByteRing_Count(const ByteRing *ring);

#endif
