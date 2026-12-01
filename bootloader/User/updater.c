#include "stm32f10x.h"
#include "Serial.h"
#include "Delay.h"
#include "ring.h"
#include "flash_ops.h"
#include "iap.h"
#include "updater.h"

/* =========================================================
 * updater.c —— 串口升级（task-023b 第二段的最后一块）
 *
 * 上位机：C:\Users\zhou\AI-Study\练习\iap_boot\host_uploader.py
 * 硬件  ：USART1  PA9(TX) / PA10(RX)，9600 8N1
 * 协议  ：见 updater.h
 *
 * 七步（顺序不能换）：
 *   1 同步 + 收包头
 *   2 清 magic            ← 必须在擦 app 之前
 *   3 按页擦 app 区
 *   4 收数据：攒满一页写一页
 *   5 整片 CRC（从 Flash 读回来算）
 *   6 写参数页：先写 len/crc，最后写 magic
 *   7 跳转
 *
 * 返回值： 0 = 升级成功（正常会跳走，不返回）
 *         -1 = 升级失败（停在 bootloader）
 *         -2 = 没人要升级（main 去跳 app）
 * ========================================================= */

static uint8_t s_page[FLASH_PAGE_SIZE];    /* 一页收包缓冲：1 KB */

/* ------------------------------------------------------------------
 * 1) 带超时读一个字节：拿到返回 0，超时返回 -1
 * ------------------------------------------------------------------ */
static int upd_wait_byte(uint8_t *b, uint32_t timeout_ms)
{
    uint32_t t;
    uint8_t c;
    for (t = 0; t < timeout_ms; t++)
    {
        /* TODO 1：缓冲里有字节就取走、返回 0（一行；ring_get 成功返回 0，
                   注意别把返回值丢了） */

        if(ring_get(&c) == 0)
        {
            *b = c;
            return 0;
        }
        Delay_ms(1);
    }
    return -1;
}

/* ------------------------------------------------------------------
 * 2) 参数页：读 / 清 / 存
 * ------------------------------------------------------------------ */
int param_load(param_t *p)
{
    /* TODO 2：把参数页 20 个字节读进 *p（读不用解锁，用 flash_read_buf），
               magic 等于 PARAM_MAGIC 返回 0，否则返回 -1 */

    flash_read_buf(PARAM_PAGE_ADDR, (uint8_t *)p, sizeof(param_t));
    if(p->magic == PARAM_MAGIC)
    {
        return 0;
    }
    else
    {
        return -1;
    }
    
}

int param_clear(void)
{
    /* TODO 3：把参数页整页擦掉 → magic 自动变 0xFFFFFFFF
               （Flash 只能 1→0，想把 magic 从有效改回无效，只有擦这一条路）
               一行：直接 return flash_erase_pages(...) 的结果 */
    return flash_erase_pages(PARAM_PAGE_ADDR, 1);
}

int param_save(uint32_t len, uint32_t crc, uint32_t version)
{
    uint8_t buf[sizeof(param_t)];
    param_t *p = (param_t *)buf;

    p->magic   = PARAM_MAGIC;   /* 先在 RAM 里摆好，写的时候要分开写 */
    p->app_len = len;
    p->app_crc = crc;
    p->version = version;
    p->flags   = 0;

    /* TODO 4：分两次写，顺序不能反：
               ① 从 (PARAM_PAGE_ADDR + 4) 开始写 16 字节 —— 也就是 buf + 4，
                  跳过 magic 那 4 字节
               ② 最后单独把 magic 4 字节写到 PARAM_PAGE_ADDR
               两次都要判返回值。为什么不能 20 字节一次写完？（课上问过） */
    if(flash_write_buf(PARAM_PAGE_ADDR + 4, buf + 4, sizeof(param_t) - 4) != 0)
    {
        return -1;
    }
    if(flash_write_buf(PARAM_PAGE_ADDR, buf, 4) != 0)
    {
        return -1;
    }
    return 0;
}

/* ------------------------------------------------------------------
 * 3) 整片 CRC：从 Flash 读回来算（不信 RAM 里的副本）
 *    SRAM 只有 20 KB，装不下 47 KB 的 app → 分块读，续累加
 * ------------------------------------------------------------------ */
uint32_t app_crc_check(uint32_t len)
{
    uint32_t off = 0;
    uint32_t c   = 0xFFFFFFFFUL;    /* 初始值，第一块就从这个值开始累加 */
    uint32_t n;

    while (off < len)
    {
        n = len - off;
        if (n > 256) n = 256;       /* 每次读 256 字节进 s_page */

        /* TODO 5：① 从 (APP_AREA_ADDR + off) 读 n 个字节进 s_page
                   ② 把这 256 字节续累加到 c 上（flash_ops.h 里的 crc32_cont） */
        flash_read_buf(APP_AREA_ADDR + off, s_page, n);
        c = crc32_cont(c, s_page, n);
        off += n;                   /* 这行留着：没写实现时也别死循环 */
    }

    return c ^ 0xFFFFFFFFUL;        /* 最后取反，才对得上 Python 的 zlib.crc32 */
}

/* ------------------------------------------------------------------
 * 3b) app 区那份固件能不能跑 —— 三道校验（本节新加，也是你要写的部分）
 *
 * 为什么不能只看栈顶（iap_jump_to_app 现在做的）：
 *   栈顶合法只说明「第 1 个字看着像 SRAM 地址」；固件传了一半、Flash 写坏、
 *   或者参数页是旧的，栈顶都可能碰巧合法 —— 然后你跳进一个跑不动的固件。
 *
 * 三道闸（顺序不能换）：
 *   ① magic  → 这份参数是不是我们写的（0x5AA5C33C）
 *   ② len    → 长度合理吗（0 < len <= APP_AREA_SIZE）
 *   ③ CRC    → 从 Flash 读回来算，和参数页里记的比
 * 返回 0 才允许跳；非 0 直接把人赶回去等升级。
 * ------------------------------------------------------------------ */
int app_image_valid(void)
{
    /* TODO A：写这三道校验，全部通过返回 0，否则返回 -1 / -2 / -3
     *   步骤提示（照顺序写，别换）：
     *     1) param_t p;  → if (param_load(&p) != 0) { 打印 magic 不对; return -1; }
     *     2) if (p.app_len == 0 || p.app_len > APP_AREA_SIZE) { 打印长度; return -2; }
     *     3) uint32_t crc = app_crc_check(p.app_len);
     *        if (crc != p.app_crc) { 打印两个值; return -3; }
     *     4) return 0;
     *   打印示例：Serial_printf("[BL] app bad: magic=0x%08X\r\n", (unsigned int)p.magic);
     */
    param_t  p;
    uint32_t crc;

    if (param_load(&p) != 0)
    {
        Serial_printf("[BL] app bad: magic=0x%08X\r\n", (unsigned int)p.magic);
        return -1;
    }

    if (p.app_len == 0 || p.app_len > APP_AREA_SIZE)
    {
        Serial_printf("[BL] app bad: len=%u\r\n", (unsigned int)p.app_len);
        return -2;
    }

    crc = app_crc_check(p.app_len);
    if (crc != p.app_crc)
    {
        Serial_printf("[BL] app bad: crc=0x%08X vs 0x%08X\r\n",
                      (unsigned int)crc, (unsigned int)p.app_crc);
        return -3;
    }

    return 0;
}

/* ------------------------------------------------------------------
 * 4) 主流程
 * ------------------------------------------------------------------ */
int updater_run(void)
{
    uint8_t  b;
    uint8_t  hdr[8];
    uint32_t len = 0;
    uint32_t crc_sent = 0;
    uint32_t crc_got  = 0;
    uint32_t off, n, i;

    /* ===== 第 1 步：同步 + 收包头 ===== */
    Serial_printf("[UPD] waiting for host (send 'U')...\r\n");

    /* 上位机会反复敲 'U' 直到听见 SYNC；这里也容错重试：
       收到 'U' → 回 SYNC → 3 秒内要看到 'P'，看不到就回去继续等 'U'
       窗口 = 6 轮 × 500 ms ≈ 3 秒（原来 40 轮 = 20 秒，开机等太久） */
    for (i = 0; i < 6; i++)
    {
        if (upd_wait_byte(&b, 500) != 0)
        {
            continue;                       /* 这半秒没数据 */
        }
        if (b != 'U' && b != 'u')
        {
            continue;                       /* 不是 'U'，丢掉 */
        }
        Serial_printf("SYNC\r\n");
        if (upd_wait_byte(&b, 3000) == 0 && b == 'P')
        {
            break;                          /* 同步成功，接下来收 8 字节 */
        }
    }
    if (i >= 6)
    {
        return -2;                          /* 一直没人要升级 → main 去跳 app */
    }

    /* 8 字节：len(4) + crc(4)，小端 */
    for (i = 0; i < 8; i++)
    {
        if (upd_wait_byte(&hdr[i], 2000) != 0)
        {
            Serial_printf("[UPD] FAIL: header timeout\r\n");
            return -1;
        }
    }

    /* 小端拼成 32 位（工具代码，不是本节考点） */
    len      = (uint32_t)hdr[0] | ((uint32_t)hdr[1] << 8) |
               ((uint32_t)hdr[2] << 16) | ((uint32_t)hdr[3] << 24);
    crc_sent = (uint32_t)hdr[4] | ((uint32_t)hdr[5] << 8) |
               ((uint32_t)hdr[6] << 16) | ((uint32_t)hdr[7] << 24);

    Serial_printf("[UPD] len=%u crc=0x%08X\r\n",
                  (unsigned int)len, (unsigned int)crc_sent);

    if (len == 0 || len > APP_AREA_SIZE)     /* 长度荒谬就别往下走 */
    {
        Serial_printf("[UPD] FAIL: bad len\r\n");
        return -1;
    }

    /* ===== 第 2 步：清 magic（掉电保护的第一步） ===== */
    /* TODO 6：调 param_clear()，失败就打印 "[UPD] FAIL: clear magic" 并 return -1 */
    if(param_clear() != 0)
    {
        Serial_printf("[UPD] FAIL: clear magic\r\n");
        return -1;
    }
    /* ===== 第 3 步：按页擦 app 区 ===== */
    /* TODO 7：擦 flash_pages_for(len) 页，起点 APP_AREA_ADDR；失败打印并 return -1
               （页数别自己算，直接用 flash_pages_for —— 你 11-22 写过） */
    if(flash_erase_pages(APP_AREA_ADDR, flash_pages_for(len)) != 0)
    {
        Serial_printf("[UPD] FAIL: erase\r\n");
        return -1;
    }
    /* TODO 8：擦完打印 "[UPD] erased %u pages"，再打印 "SEND" 通知上位机发数据
               （为什么必须等擦完才让上位机发？课上问过） */

    Serial_printf("[UPD] erased %u pages\r\n", flash_pages_for(len));
    Serial_printf("SEND\r\n");
    /* ===== 第 4 步：收数据 —— 攒满一页写一页 ===== */
    off = 0;
    while (off < len)
    {
        n = len - off;
        if (n > FLASH_PAGE_SIZE) n = FLASH_PAGE_SIZE;   /* 本页要收多少字节 */

        /* TODO 9：① 收 n 个字节进 s_page（每个字节 upd_wait_byte(…, 1000)，
                     超时 = 上位机断了 → 打印并 return -1）
                   ② 写下去：flash_write_buf(APP_AREA_ADDR + off, s_page, n)
                   ③ 每页打一个 '.' 让人看见进度 */

        for (uint32_t k = 0; k < n; k++)
        {
            if (upd_wait_byte(&s_page[k], 1000) != 0)
            {
                Serial_printf("[UPD] FAIL: data timeout\r\n");
                return -1;
            }
        }
        flash_write_buf(APP_AREA_ADDR + off, s_page, n);
        Serial_printf(".");          /* 占位：每页一个点 */
        off += n;                    /* 占位：没写实现时也别死循环 */
    }
    Serial_printf("\r\n");

    /* ===== 第 5 步：整片 CRC ===== */
    /* TODO 10：crc_got = app_crc_check(len);
                和 crc_sent 比 —— 不等 → 打印 "[UPD] FAIL: crc" 并 return -1
                相等 → 打印 "[UPD] crc ok (0x...)" */
    crc_got = app_crc_check(len);
    if(crc_got != crc_sent)
    {
        Serial_printf("[UPD] FAIL: crc\r\n");
        return -1;
    }
    else
    {
        Serial_printf("[UPD] crc ok (0x%08X)\r\n", (unsigned int)crc_got);
    }
    /* ===== 第 6 步：写参数页（最后写 magic） ===== */
    /* TODO 11：param_save(len, crc_got, 1)；失败打印 "[UPD] FAIL: param" 并 return -1 */
    if(param_save(len, crc_got, 1) != 0)
    {
        Serial_printf("[UPD] FAIL: param\r\n");
        return -1;
    }
    /* ===== 第 7 步：跳转到新 app ===== */
    Serial_printf("[UPD] OK, jumping to app...\r\n");
    if (iap_jump_to_app() != 0)
    {
        Serial_printf("[UPD] FAIL: jump refused\r\n");
        return -1;
    }
    return 0;
}

/* ------------------------------------------------------------------
 * 3d) 升级请求便签：BKP->DR1（本节新加）
 *
 * 为什么是它：app 要"举手"说下次开机请进升级模式，然后软复位；
 *   RAM 一复位就没了，Flash 又要擦整页，只有备份域能跨复位记住一个 16 位数。
 *
 * 为什么必须"取走 + 清零"（名字里的 take）：
 *   便签不清 → 每次开机都读到 0xA5A5 → 永远进不了 app，板子成砖。
 * ------------------------------------------------------------------ */
int boot_req_take(void)
{
	uint16_t v;

	/* TODO B：三步闸门 + 判 + 清（顺序不能换）
	 *   ① RCC_APB1PeriphClockCmd(RCC_APB1Periph_PWR | RCC_APB1Periph_BKP, ENABLE);
	 *   ② PWR_BackupAccessCmd(ENABLE);        ← DBP 位，不清它写进去也白写、还不报错
	 *   ③ v = BKP_ReadBackupRegister(BKP_DR1);
	 *   ④ v == BOOT_REQ_MAGIC → 先 BKP_WriteBackupRegister(BKP_DR1, 0x0000); 再 return 0;
	 *      否则 → return -1;
	 *   写完后不用再把 DBP 关掉（保持开着最简单，也不会掉电漏电）
	 */
	RCC_APB1PeriphClockCmd(RCC_APB1Periph_PWR | RCC_APB1Periph_BKP, ENABLE);
	PWR_BackupAccessCmd(ENABLE);
	v = BKP_ReadBackupRegister(BKP_DR1);
	if (v == BOOT_REQ_MAGIC)
	{
		BKP_WriteBackupRegister(BKP_DR1, 0x0000);
		return 0;
	}
    else
    {
        BKP_WriteBackupRegister(BKP_DR1, 0x0000);
        return -1;
    }

}
