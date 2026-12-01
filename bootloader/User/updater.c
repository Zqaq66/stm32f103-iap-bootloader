#include "stm32f10x.h"
#include "Serial.h"
#include "Delay.h"
#include "ring.h"
#include "flash_ops.h"
#include "iap.h"
#include "updater.h"

/* =========================================================
 * updater.c —— 串口升级主流程
 *
 * 上位机：host_uploader.py（本仓库根目录）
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
        /* 带超时读一个字节：缓冲里有就取走并返回 0；超时返回 -1，
         * 由调用者决定是重试还是放弃 */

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
    /* 读参数页 20 字节（读不需要解锁）；magic 对得上才算这份参数可信 */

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
    /* 擦掉整页 → magic 自动变 0xFFFFFFFF。
     * Flash 只能 1→0，把 magic 从有效改回无效只有擦这一条路 */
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

    /* 分两次写，顺序不能反：
     *   ① 先写 PARAM_PAGE_ADDR + 4 起的 16 字节（跳过 magic）
     *   ② 最后单独写 magic 4 字节
     * 20 字节一次写完的话，magic 可能先落盘，中途掉电就成了
     * 『长度 / CRC 是旧值、magic 却有效』的假固件 */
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

        /* 从 Flash 读回来算：每次读 256 字节续累加，
         * 不把整片 app 读进 RAM —— SRAM 只有 20 KB，装不下 47 KB */
        flash_read_buf(APP_AREA_ADDR + off, s_page, n);
        c = crc32_cont(c, s_page, n);
        off += n;                   /* off 必须推进，否则死循环 */
    }

    return c ^ 0xFFFFFFFFUL;        /* 最后取反，才对得上 Python 的 zlib.crc32 */
}

/* ------------------------------------------------------------------
 * app 区那份固件能不能跑 —— 三道校验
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
    /* 三道闸，顺序不能换（全过返回 0，否则返回 -1 / -2 / -3）：
     *   ① magic —— 这份参数是不是我们写的
     *   ② len   —— 0 < len <= APP_AREA_SIZE
     *   ③ CRC   —— 从 Flash 读回来算，和参数页里记的比
     * 只判栈顶为什么不够：栈顶合法只说明第 1 个字像 SRAM 地址，
     * 固件传了一半或参数页是旧的，它都可能碰巧合法 */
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

    /* 小端拼成 32 位 */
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
    /* 清 magic 必须排在擦 app 之前：擦到一半掉电也不会被误判成有效固件 */
    if(param_clear() != 0)
    {
        Serial_printf("[UPD] FAIL: clear magic\r\n");
        return -1;
    }
    /* ===== 第 3 步：按页擦 app 区 ===== */
    /* 擦 flash_pages_for(len) 页（页数不要自己算）；失败就直接退出 */
    if(flash_erase_pages(APP_AREA_ADDR, flash_pages_for(len)) != 0)
    {
        Serial_printf("[UPD] FAIL: erase\r\n");
        return -1;
    }
    /* 擦完才回 SEND：上位机一看到 SEND 就发数据，早了会丢在擦除里 */

    Serial_printf("[UPD] erased %u pages\r\n", flash_pages_for(len));
    Serial_printf("SEND\r\n");
    /* ===== 第 4 步：收数据 —— 攒满一页写一页 ===== */
    off = 0;
    while (off < len)
    {
        n = len - off;
        if (n > FLASH_PAGE_SIZE) n = FLASH_PAGE_SIZE;   /* 本页要收多少字节 */

        /* 收满一页写一页：每个字节 1000 ms 超时（上位机断了就退出）；
         * 每页打一个点，能看出进度 */

        for (uint32_t k = 0; k < n; k++)
        {
            if (upd_wait_byte(&s_page[k], 1000) != 0)
            {
                Serial_printf("[UPD] FAIL: data timeout\r\n");
                return -1;
            }
        }
        flash_write_buf(APP_AREA_ADDR + off, s_page, n);
        Serial_printf(".");          /* 每页一个点 */
        off += n;                    /* 占位：没写实现时也别死循环 */
    }
    Serial_printf("\r\n");

    /* ===== 第 5 步：整片 CRC ===== */
    /* 从 Flash 读回来整片重算 CRC，和包头里的比；不等就是传输出错 */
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
    /* 写参数页（magic 最后落盘）；失败就停在 bootloader，不跳 */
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
 * 升级请求便签：BKP->DR1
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

	/* 三步闸门 + 判 + 清，顺序不能换：
	 *   ① 开 PWR / BKP 时钟
	 *   ② 解锁备份域（DBP 位不清，写进去也白写且不报错）
	 *   ③ 读 DR1；等于 BOOT_REQ_MAGIC 就清零并返回 0
	 * 便签必须取走并清零：不清的话每次开机都读到 0xA5A5，板子再也进不了 app */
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
