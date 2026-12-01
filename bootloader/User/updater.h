#ifndef __UPDATER_H
#define __UPDATER_H

#include <stdint.h>

/* =========================================================
 * 参数页：Flash 的最后一页（F103C8 = 第 63 页，1 KB）
 * 只占前 20 字节，其余空着（擦除单位是页，不能只擦这 20 字节）
 * ========================================================= */
#define PARAM_PAGE_ADDR   0x0800FC00UL       /* FLASH_BASE + FLASH_SIZE - PAGE_SIZE */
#define PARAM_MAGIC       0x5AA5C33CUL       /* 这 4 字节等于它，参数才算数 */

typedef struct
{
    uint32_t magic;      /* 0x5AA5C33C = 这份参数可信（必须最后写） */
    uint32_t app_len;    /* app 一共多少字节 */
    uint32_t app_crc;    /* app 区整片 CRC32（和上位机对账） */
    uint32_t version;    /* 版本号，只用来打印 */
    uint32_t flags;      /* 预留 */
} param_t;               /* sizeof = 20 字节，没有空洞 */

/* =========================================================
 * 串口升级协议（和 host_uploader.py 必须一字不差）
 *
 *   上位机                       bootloader
 *   发 'U'   ------------------>  回 "SYNC"，2 秒内等下文
 *   发 'P' + len(4) + crc(4) -->  收 10 字节包头（小端）
 *                                回 "SEND"（擦完页才回，别提前发数据）
 *   发 len 个字节 -------------->  攒满一页写一页
 *                                回 "[UPD] OK" / "FAIL"
 *
 *   全程 9600 8N1
 * ========================================================= */
#define UPD_HDR_LEN       10

/* 串口升级主流程：成功升级并跳转（正常不返回）
 * 返回  -1 = 升级失败（停在 bootloader）
 *       -2 = 没人要升级（main 去跳 app）  */
int updater_run(void);

/* 参数页三个操作（updater.c 里实现） */
int param_load(param_t *p);                        /* magic 对得上 → 0 */
int param_clear(void);                             /* 擦整页 → magic 变 0xFF.. */
int param_save(uint32_t len, uint32_t crc, uint32_t version);   /* magic 最后写 */

/* 整片 CRC：从 Flash 读回来分块续算（要跨块，所以单独开放出来） */
uint32_t app_crc_check(uint32_t len);

/* 升级请求便签：备份寄存器 BKP->DR1（16 位；复位不丢，VDD 断电才丢）
 *   放这里的理由：不碰 Flash、不占参数页、能跨一次软复位活下来 */
#define BOOT_REQ_MAGIC   0xA5A5

/* 读走便签：DR1 == 0xA5A5 → 清零并返回 0；否则返回 -1
 *   名字里的 take = 读走并清零（不清 → 每次开机都被当成"有人要升级"） */
int boot_req_take(void);

/* app 区里那份固件到底能不能跑：三道校验
 *   返回  0 = 可信（magic + len + CRC 全过）
 *        -1 = magic 不对（没升过 / 被擦过 / 写坏）
 *        -2 = 长度不合理
 *        -3 = CRC 不符（传输坏 / Flash 写坏） */
int app_image_valid(void);

#endif
