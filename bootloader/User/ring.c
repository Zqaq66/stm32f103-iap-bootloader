#include "stm32f10x.h"
#include "ring.h"

/* 接收环形缓冲：中断里写、主循环里读，单生产者 / 单消费者，因此不用关中断。
   1) head 只由写方改，tail 只由读方改
   2) 两个下标必须是 volatile，否则会被编译器缓存进寄存器
   3) 牺牲一格区分「满」和「空」：容量 RING_SIZE，实际最多装 RING_SIZE-1 字节 */

static volatile uint16_t head = 0;   /* 写位置：中断改 */
static volatile uint16_t tail = 0;   /* 读位置：main 改 */
static uint8_t buf[RING_SIZE];

void ring_init(void)
{
    /* 上电清空：两个下标归零 */
    head = 0;
    tail = 0;
}

int ring_put(uint8_t b)
{
    /* 先算下一个写位置；若它会追上 tail 说明满了 —— 丢字节并返回 -1 */
    uint16_t next_head = (head + 1) % RING_SIZE;
    if (next_head == tail)
        return -1;
    buf[head] = b;
    head = next_head;
    return 0;
}

int ring_get(uint8_t *b)
{
    /* head == tail 即空；否则取字节、tail 前进一格 */
    if (head == tail)
        return -1;
    *b = buf[tail];
    tail = (tail + 1) % RING_SIZE;
    return 0;
}

uint16_t ring_count(void)
{
    /* 可读字节数：两个下标可能已经绕过一圈，用取模算差值 */
    return (head - tail) % RING_SIZE;
}
