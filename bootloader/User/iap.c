#include "stm32f10x.h"
#include "Serial.h"

/* ===== 分区表：换芯片只改这一段 ===== */
#define APP_ADDR     0x08004000UL      /* bootloader 占前 16 KB，app 从 16 KB 处开始 */
#define RAM_START    0x20000000UL      /* F103C8：SRAM 起始 */
#define RAM_SIZE     0x00005000UL      /* F103C8：20 KB = 0x5000 */

/* 从零重写验收（2026-11-22）
   要求：不翻昨天的实现、不看参考文件，按下面 5 步写出来。
   验收口径：不考默写寄存器地址，只考「每行在硬件上改了什么」+「顺序为什么不能反」。
   跳成功 → 永远不返回；拒绝跳 → 返回 -1。 */
int iap_jump_to_app(void)
{
    /* TODO 1  读 app 向量表前两项：sp（第 0 项）、pc（第 1 项） */
    uint32_t sp = *(volatile uint32_t *)APP_ADDR;
    uint32_t pc = *(volatile uint32_t *)(APP_ADDR + 4);
    /* TODO 2  判栈顶可信：落在 RAM 区间内、且 4 字节对齐；
                 不可信 → 打印一句 Serial_printf → return -1 */
    if (sp < RAM_START || sp > RAM_START + RAM_SIZE || sp % 4 != 0) {
        Serial_printf("Invalid stack pointer\r\n");
        return -1;
    }

    /* TODO 3  清场：关总闸 → 停 SysTick(CTRL/LOAD/VAL) → 清 NVIC 的 ICER 与 ICPR */
    __disable_irq();

    SysTick->CTRL = 0;  /* 停 SysTick */
    SysTick->LOAD = 0;
    SysTick->VAL = 0;

    NVIC->ICER[0] = 0xFFFFFFFF;  /* 清 NVIC 的 ICER */
    NVIC->ICER[1] = 0xFFFFFFFF; /* 清 NVIC 的 ICER */
    NVIC->ICPR[0] = 0xFFFFFFFF;  /* 清 NVIC 的 ICPR */
    NVIC->ICPR[1] = 0xFFFFFFFF; /* 清 NVIC 的 ICPR */
    /* TODO 4  把向量表搬过去：SCB->VTOR = APP_ADDR */
    SCB->VTOR = APP_ADDR;
    /* TODO 5  换栈顶 __set_MSP(sp) → 跳入口 ((void (*)(void))pc)() */
    __set_MSP(sp);
    ((void (*)(void))pc)();
    return 0;   /* 占位，写完删掉 */
}
