#include "stm32f10x.h"                  // Device header
#include <stdio.h>
#include <stdarg.h>

void Serial_Init(void)
{
	RCC_APB2PeriphClockCmd(RCC_APB2Periph_USART1,ENABLE);
	RCC_APB2PeriphClockCmd(RCC_APB2Periph_GPIOA,ENABLE);
	
	GPIO_InitTypeDef GPIOA_Initstructer;

	/* TX：PA9 —— 发送脚，复用推挽输出 */
	GPIOA_Initstructer.GPIO_Mode = GPIO_Mode_AF_PP;
	GPIOA_Initstructer.GPIO_Pin = GPIO_Pin_9;
	GPIOA_Initstructer.GPIO_Speed = GPIO_Speed_50MHz;
	GPIO_Init(GPIOA,&GPIOA_Initstructer);

	/* RX：PA10 —— 接收脚，上拉输入
	   app 原来只配了 TX（那时候它只会喊话，不听），
	   现在 app 要听见上位机敲的 'U'，所以补这一路 */
	GPIOA_Initstructer.GPIO_Mode = GPIO_Mode_IPU;
	GPIOA_Initstructer.GPIO_Pin = GPIO_Pin_10;
	GPIO_Init(GPIOA,&GPIOA_Initstructer);
	
	USART_InitTypeDef USART_Initstructer;
	USART_Initstructer.USART_BaudRate = 9600;
	USART_Initstructer.USART_HardwareFlowControl =USART_HardwareFlowControl_None ;
	USART_Initstructer.USART_Mode = USART_Mode_Tx|USART_Mode_Rx;
	USART_Initstructer.USART_Parity = USART_Parity_No;
	USART_Initstructer.USART_StopBits =USART_StopBits_1 ;
	USART_Initstructer.USART_WordLength = USART_WordLength_8b;
	USART_Init(USART1,&USART_Initstructer);
	
	USART_Cmd(USART1,ENABLE);
}

void Serial_SendByte(uint8_t Byte)
{
	USART_SendData(USART1,Byte);
	while(USART_GetFlagStatus(USART1,USART_FLAG_TXE)==RESET);
}

void Serial_SendArray(uint8_t *Array,uint16_t Length)
{
	uint16_t i;
	for(i=0;i<Length;i++)
	{
		Serial_SendByte(Array[i]);
	}
}

void Serial_SendString(char *String)
{
	uint8_t i;
	for(i=0;String[i]!='\0';i++)
	{
		Serial_SendByte(String[i]);
	}
}

uint32_t Serial_Pow(uint32_t X,uint32_t Y)
{
	uint32_t  Result=1;
	while(Y--)
	{
		Result*=X;
	}
	return Result;
}

void Srrial_SendNumber(uint32_t Number,uint8_t Length)
{
	uint8_t i;
	for(i=0;i<Length;i++)
	{
		Serial_SendByte(Number/Serial_Pow(10,Length-i-1)%10+'0');
	}
}

int fputc(int ch,FILE *f)
{
	Serial_SendByte(ch);
	return 0;
}

void Serial_printf(char *format,...)
{
	char String[100];
	va_list arg;
	va_start (arg,format);
	vsprintf(String,format,arg);
	va_end(arg);
	Serial_SendString(String);
}
