#include "stm32f10x.h"
#include "flash_ops.h"

/* 2026-11-22 第二段：Flash 操作层。
   验收：0 Error 0 Warning；crc32 必须和上位机（Python zlib.crc32）逐位一致。 */

uint32_t flash_pages_for(uint32_t len)
{
    /* TODO 1：向上取整到页 */
    return len/FLASH_PAGE_SIZE + (len % FLASH_PAGE_SIZE != 0);
}

int flash_erase_pages(uint32_t addr, uint32_t pages)
{
    /* TODO 2 */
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
    /* TODO 3 */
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
    /* TODO 4 */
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

/* 5b) CRC32 续累加（导师加的，给 updater.c 分块校验用）
       算法和 crc32_calc 完全一样，只是把「初值」和「最后取反」交给调用者，
       这样就能一块一块接着算。传入的 crc 必须是「还没取反」的中间值。 */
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

