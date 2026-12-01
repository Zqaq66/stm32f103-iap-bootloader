#include "stm32f10x.h"
#include "Serial.h"

/* ===== 分区表：换芯片只改这一段 ===== */
#define APP_ADDR     0x08004000UL      /* bootloader 占前 16 KB，app 从 16 KB 处开始 */
#define RAM_START    0x20000000UL      /* F103C8：SRAM 起始 */
#define RAM_SIZE     0x00005000UL      /* F103C8：20 KB = 0x5000 */

/* 从 bootloader 跳到 app —— 成功不返回；栈顶不可信时返回 -1。
   五步顺序固定：取向量表 → 判栈顶 → 清中断 → 重定位 VTOR → 设 MSP 跳转。
   顺序不能反：中断必须先关，否则换栈那一刻任何中断都会经旧向量进 app。 */
int iap_jump_to_app(void)
{
    /* 1) app 向量表前两项：第 0 项是初始栈顶 sp，第 1 项是复位入口 pc */
    uint32_t sp = *(volatile uint32_t *)APP_ADDR;
    uint32_t pc = *(volatile uint32_t *)(APP_ADDR + 4);
    /* 2) 先判栈顶可信：落在 SRAM 区间内且 4 字节对齐。
     * 没烧或写坏的向量表通常给出 0x00000000 / 0xFFFFFFFF，跳进去必死 */
    if (sp < RAM_START || sp > RAM_START + RAM_SIZE || sp % 4 != 0) {
        Serial_printf("Invalid stack pointer\r\n");
        return -1;
    }

    /* 3) 清场：关总中断 → 停 SysTick → 清 NVIC 的使能与挂起位，
     * 交给 app 一个干净的中断环境 */
    __disable_irq();

    SysTick->CTRL = 0;  /* 停 SysTick */
    SysTick->LOAD = 0;
    SysTick->VAL = 0;

    NVIC->ICER[0] = 0xFFFFFFFF;  /* 清 NVIC 的 ICER */
    NVIC->ICER[1] = 0xFFFFFFFF; /* 清 NVIC 的 ICER */
    NVIC->ICPR[0] = 0xFFFFFFFF;  /* 清 NVIC 的 ICPR */
    NVIC->ICPR[1] = 0xFFFFFFFF; /* 清 NVIC 的 ICPR */
    /* 4) 向量表搬到自己身上，此后所有中断都查 app 的表 */
    SCB->VTOR = APP_ADDR;
    /* 5) 换栈顶并跳复位入口：跳成功不返回 */
    __set_MSP(sp);
    ((void (*)(void))pc)();
    return 0;   /* 不可达：跳成功即不返回 */
}
