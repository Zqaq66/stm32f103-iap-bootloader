#include "stm32f10x.h"
#include "Delay.h"
#include "Serial.h"

#define APP_ADDR  0x08004000UL

/* 便签：必须和 bootloader 里一模一样（16 位） */
#define BOOT_REQ_MAGIC   0xA5A5

int main(void)
{
	uint32_t cnt = 0;

	/* app 自己也要把向量表搬到自己身上：
	   bootloader 跳过来之前已经设过一次，但 app 也可能被仿真/单独复位起来，
	   这一句才是“中断永远走我自己的表”的唯一保证 */
	SCB->VTOR = APP_ADDR;

	Serial_Init();
	Serial_printf("\r\n[APP] app started (link addr = 0x%08X)\r\n", (uint32_t)APP_ADDR);

	while (1)
	{
		Serial_printf("[APP] alive %lu\r\n", (unsigned long)cnt);
		cnt++;
		Delay_ms(500);

		/* 每轮扫一眼串口：上位机敲了 'U' / 'u' 吗？（轮询，不用中断）
		 *   USART1->SR 的 bit5 = RXNE："收到一个字节、还没被读走"
		 *   读 DR 就自动清 RXNE（硬件规定：先读 SR 再读 DR）
		 *   一个字节不会因为 500 ms 才来扫一次而丢 —— RXNE 会一直举着 */
		if (USART1->SR & (1 << 5))
		{
			char c = (char)USART1->DR;

			if (c == 'U' || c == 'u')
			{
				/* 举手：写便签 → 软复位，下次上电 bootloader 读到 0xA5A5 就进升级模式
				 * 顺序：开 PWR / BKP 时钟 → 解锁备份域 → 写 DR1 → 先打印再复位
				 * 打印必须在复位之前 —— 一复位，串口里没发完的字节就没了 */
				RCC_APB1PeriphClockCmd(RCC_APB1Periph_PWR | RCC_APB1Periph_BKP, ENABLE);
				PWR_BackupAccessCmd(ENABLE);
				BKP_WriteBackupRegister(BKP_DR1, BOOT_REQ_MAGIC);
				Serial_printf("[APP] upgrade requested, reset...\r\n");
				NVIC_SystemReset();
			}
		}
	}
}
