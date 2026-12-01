#include "stm32f10x.h"
#include "ring.h"

/* 2026-11-22 接收环形缓冲。
   规矩（三条，写的时候对照）：
     1) head 只由「写的那个」改，tail 只由「读的那个」改 —— 所以不需要关中断
     2) 两个下标都必须是 volatile，否则编译器会把它们缓存在寄存器里
     3) 环形缓冲通常牺牲一格来区分「满」和「空」：容量 RING_SIZE，
        实际最多装 RING_SIZE-1 个字节 */

static volatile uint16_t head = 0;   /* 写位置：中断改 */
static volatile uint16_t tail = 0;   /* 读位置：main 改 */
static uint8_t buf[RING_SIZE];

void ring_init(void)
{
    /* TODO 1：把 head / tail 归零 */
    head = 0;
    tail = 0;
}

int ring_put(uint8_t b)
{
    /* TODO 2：算「下一个写位置」，如果它会等于 tail 就说明满了（返回 -1）；
               否则把 b 存进 buf[head]，再让 head 前进一格 */
    uint16_t next_head = (head + 1) % RING_SIZE;
    if (next_head == tail)
        return -1;
    buf[head] = b;
    head = next_head;
    return 0;
}

int ring_get(uint8_t *b)
{
    /* TODO 3：如果 head == tail 说明空了（返回 -1）；
               否则把 buf[tail] 取出来给 *b，tail 前进一格 */
    if (head == tail)
        return -1;
    *b = buf[tail];
    tail = (tail + 1) % RING_SIZE;
    return 0;
}

uint16_t ring_count(void)
{
    /* TODO 4：返回当前可读字节数（注意 head 可能已经绕回去了，想想怎么算才对） */
    return (head - tail) % RING_SIZE;
}
