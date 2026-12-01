#include "stm32f10x.h"
#include "flash_ops.h"

/* Flash 操作层：页擦除 / 半字编程 / 缓冲读 / CRC32。
   三条硬件约束决定了这里的写法：
     1) 编程单位是半字（16 bit），没有按字节写的接口
     2) 擦除单位是 1 KB 页，擦完整页变 0xFF
     3) Flash 只能 1→0，想改回 1 只能整页擦
   CRC32 必须和上位机的 zlib.crc32 逐位一致，否则升级永远对不上账。 */

uint32_t flash_pages_for(uint32_t len)
{
    /* 向上取整：多 1 字节也要多占一整页 */
    return len/FLASH_PAGE_SIZE + (len % FLASH_PAGE_SIZE != 0);
}

int flash_erase_pages(uint32_t addr, uint32_t pages)
{
    /* 逐页擦除；unlock / lock 在函数内部做，调用者不用管 */
    FLASH_Unlock();
    uint32_t i=0;
    for(i=0;i<pages;i++)
        FLASH_ErasePage(addr+i*FLASH_PAGE_SIZE);
    FLASH_Lock();    
    if(FLASH_GetStatus() != FLASH_COMPLETE)
        return -1;
    return 0;
}

int flash_write_buf(uint32_t addr, const uint8_t *buf, uint32_t len)
{
    /* 半字编程：两个字节拼一个 halfword；len 为奇数时高 8 位补 0xFF */
    uint16_t halfword;
    FLASH_Unlock();
    for(uint32_t i=0;i<len;i+=2)
    {
        if(i+1<len)
            halfword = buf[i] | (buf[i+1]<<8);
        else
            halfword = buf[i] | (0xFF<<8);
        FLASH_ProgramHalfWord(addr+i,halfword);
    }
    FLASH_Lock();
    if(FLASH_GetStatus() != FLASH_COMPLETE)
        return -1;
    return 0;
}

void flash_read_buf(uint32_t addr, uint8_t *buf, uint32_t len)
{
    /* 直接按字节指针读 Flash；读操作不需要解锁 */
    uint32_t i=0;
    for(i=0;i<len;i++)
        buf[i] = *(volatile uint8_t *)(addr+i);
}

uint32_t crc32_calc(const uint8_t *buf, uint32_t len)
{
    uint32_t crc = 0xFFFFFFFF;          /* ① 初值，标准规定 */
    uint32_t i, bit;

    for (i = 0; i < len; i++)           /* ② 逐字节 */
    {
        crc ^= buf[i];                  /* ③ 把字节混进低 8 位 */

        for (bit = 0; bit < 8; bit++)   /* ④ 转 8 圈 */
        {
            if (crc & 1)                /* ⑤ 看最低位 */
                crc = (crc >> 1) ^ 0xEDB88320;   /* ⑥ 是 1：移位 + 异或多项式 */
            else
                crc = crc >> 1;                  /* ⑦ 是 0：只移位 */
        }
    }

    return crc ^ 0xFFFFFFFF;            /* ⑧ 结果再取反，标准规定 */
}

/* CRC32 续累加：算法与 crc32_calc 相同，只是把初值和最后取反交给调用者，
   这样 Flash 里的数据可以一块一块接着算。传入的 crc 必须是「还没取反」的中间值。 */
uint32_t crc32_cont(uint32_t crc, const uint8_t *buf, uint32_t len)
{
    uint32_t i, bit;

    for (i = 0; i < len; i++)
    {
        crc ^= buf[i];
        for (bit = 0; bit < 8; bit++)
        {
            if (crc & 1)
                crc = (crc >> 1) ^ 0xEDB88320;
            else
                crc = crc >> 1;
        }
    }
    return crc;
}

