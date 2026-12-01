#ifndef __FLASH_OPS_H
#define __FLASH_OPS_H

#include <stdint.h>

/* ===== 分区与页参数：换芯片只改这一段 ===== */
#define FLASH_PAGE_SIZE   0x400UL          /* 擦除单位：F103C8 一页 1 KB */
#define APP_AREA_ADDR     0x08004000UL     /* app 起始地址 */
#define APP_AREA_SIZE     0x0000BC00UL     /* app 区大小 47 KB */

/* ---------------------------------------------------------------
 * 五个函数，实现全部写在 flash_ops.c。
 * 先记住三条硬件事实（写代码时每一条都会用上）：
 *   1) 编程单位是「半字」= 16 bit = 2 字节，没有按单字节写的接口
 *   2) 擦除单位是「页」= 1 KB，擦完整页全变 0xFF
 *   3) Flash 只能 1 → 0；要把某位改回 1，唯一办法是把整页擦掉
 * --------------------------------------------------------------- */

/* 1. 收「字节数」，返回需要几页（向上取整：多 1 字节也要多占一整页）
      例：0 → 0；1 → 1；0x400 → 1；0x401 → 2 */
uint32_t flash_pages_for(uint32_t len);

/* 2. 从 addr 起连续擦 pages 页，内部自己 Unlock / Lock。
      可用：FLASH_Unlock()、FLASH_ErasePage(addr)、FLASH_Lock()
      返回 0 = 成功；非 0 = 失败 */
int flash_erase_pages(uint32_t addr, uint32_t pages);

/* 3. 把 buf 的 len 个字节写到 addr（addr 必须已擦过、且 2 字节对齐）。
      len 是奇数时：最后一个字节放低 8 位，高 8 位补 0xFF。
      可用：FLASH_ProgramHalfWord(addr, halfword)（一次 2 字节）
      返回 0 = 成功；非 0 = 失败 */
int flash_write_buf(uint32_t addr, const uint8_t *buf, uint32_t len);

/* 4. 从 Flash 读 len 个字节到 buf。读不需要解锁，当普通内存读。 */
void flash_read_buf(uint32_t addr, uint8_t *buf, uint32_t len);

/* 5. CRC32，必须和上位机算出来一样，否则永远校验不过：
      多项式用反射写法 0xEDB88320（= 0x04C11DB7 位反转）
      初值 crc = 0xFFFFFFFF
      每个字节：crc ^= byte; 循环 8 次 { crc = (crc>>1) ^ (0xEDB88320 & (-(crc&1))); }
      最后 return crc ^ 0xFFFFFFFF;
      （Python 的 zlib.crc32 就是这个算法，别自己发明一套） */
uint32_t crc32_calc(const uint8_t *buf, uint32_t len);

/* 5b. CRC32 续累加（导师加的，配套 5 用）：
      你的 crc32_calc 是「一次性算完 + 最后取反」的封装，不能跨块接着算；
      但 47 KB 的 app 装不进 20 KB 的 SRAM，只能分块读回来算。所以拆开：
        c = 0xFFFFFFFF;                       ← 初值
        c = crc32_cont(c, buf1, n1);          ← 一块一块喂
        c = crc32_cont(c, buf2, n2);
        ... 最后 c ^ 0xFFFFFFFF               ← 才取反
      传进去的 c 必须是「还没取反」的中间值。 */
uint32_t crc32_cont(uint32_t crc, const uint8_t *buf, uint32_t len);

#endif
