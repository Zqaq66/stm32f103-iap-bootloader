#include "stm32f10x.h"
#include "Delay.h"
#include "Serial.h"
#include "iap.h"
#include "ring.h"
#include "updater.h"

/* app 区起始地址：必须与 app 工程里 IROM1 的 Start 一致 */
#define APP_ADDR  0x08004000UL

static void dump_app_vector(void)
{
	uint32_t sp = *(volatile uint32_t *)APP_ADDR;
	uint32_t pc = *(volatile uint32_t *)(APP_ADDR + 4);
	Serial_printf("[BL] APP vec[0](SP)=0x%08X  vec[1](PC)=0x%08X\r\n", sp, pc);
}

/* =========================================================
 * 上电流程（0 秒开机版，本节重写）
 *
 *   1) 串口 + 环形缓冲初始化，打 banner，把 app 向量表前两项打出来
 *   2) 看便签：app 举过手（BKP->DR1 == 0xA5A5）→ 直接进升级模式，不进 app
 *   3) 没人举手 → 立刻问 app 能不能跑，能跑就跳（★ 这里一句 Delay 都不许有）
 *   4) app 跑不了（没烧 / 被擦 / CRC 坏）→ 落在升级模式兜底
 *   5) 升级模式是个死循环：升级没成但 app 有效 → 跳 app；app 无效 → 接着等
 * ========================================================= */
int main(void)
{
	Serial_Init();
	ring_init();

	Serial_printf("\r\n[BL] bootloader running\r\n");
	dump_app_vector();

	/* ===== 0 秒开机：只看便签，不等待 ===== */
	if (boot_req_take() == 0)
	{
		/* TODO 1：app 举过手（boot_req_take 已经读走并清零）
		 *   这里只打一句 "[BL] upgrade requested by app\r\n"，
		 *   然后什么都不做 —— 让流程自然落到下面的升级模式 */
		Serial_printf("[BL] upgrade requested by app\r\n");
	}
	else
	{
		/* TODO 2：没人举手 → 正常开机，0 秒
		 *   a) int r = app_image_valid();
		 *      r == 0 → 打印 "[BL] app ok, jump...\r\n"，再调 iap_jump_to_app()
		 *               跳成功不会返回；返回了说明栈顶不可信 → 打印 "[BL] jump refused\r\n"
		 *      r != 0 → 打印 "[BL] app not valid (r=%d), stay in bootloader\r\n"
		 *   b) 整段不许出现 Delay_ / while / for 等待：这就是"0 秒"的全部含义
		 */
		int r = app_image_valid();
		if (r == 0)
		{
			Serial_printf("[BL] app ok, jump...\r\n");
			if (iap_jump_to_app() != 0)
			{
				Serial_printf("[BL] jump refused\r\n");
			}
		}
		else
		{
			Serial_printf("[BL] app not valid (r=%d), stay in bootloader\r\n", r);
		}
	}

	/* ===== 升级模式：一直循环，永不退出 ===== */
	for (;;)
	{
		int rc = updater_run();

		if (rc == -2)
		{
			Serial_printf("[BL] no upload request, try app...\r\n");
		}
		else
		{
			Serial_printf("[BL] upload failed (r=%d), stay in bootloader\r\n", rc);
		}

		if (app_image_valid() == 0)
		{
			Serial_printf("[BL] app ok (magic+len+crc), jump...\r\n");
			if (iap_jump_to_app() != 0)
			{
				Serial_printf("[BL] jump refused: stack pointer bad\r\n");
			}
		}
		else
		{
			Serial_printf("[BL] app not valid, stay in bootloader, waiting for host again\r\n");
		}
	}
}
