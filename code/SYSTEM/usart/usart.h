#ifndef __USART_H
#define __USART_H
#include "stdio.h"	
#include "stm32f4xx_conf.h"
#include "sys.h" 


extern volatile uint8_t  g_usart2_rx_buf[64];
extern volatile uint32_t g_usart2_rx_cnt;
extern volatile uint32_t g_usart2_rx_end;

//如果想串口中断接收，请不要注释以下宏定义
extern void uart_init(u32 baud);

extern void usart2_init(uint32_t baud);

extern void usart3_init(uint32_t baud);
#endif


