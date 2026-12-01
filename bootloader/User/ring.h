#ifndef __RING_H
#define __RING_H

#include <stdint.h>

/* 接收环形缓冲：串口中断往里塞，main 往外取。容量取 2 的幂方便算下标。 */
#define RING_SIZE   128

void     ring_init(void);
int      ring_put(uint8_t b);      /* 中断里调：满了返回 -1，成功返回 0 */
int      ring_get(uint8_t *b);     /* main 里调：空了返回 -1，成功返回 0 */
uint16_t ring_count(void);         /* 现在有多少字节可读 */

#endif
