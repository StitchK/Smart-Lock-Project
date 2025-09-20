#ifndef __INCLUDES_H__
#define __INCLUDES_H__

#include <string.h>
#include <stdlib.h>
#include <stdarg.h>
#include <ctype.h>

#include "sys.h"
#include "delay.h"
#include "usart.h"
#include "led.h"
#include "FreeRTOS.h"
#include "task.h"
#include "semphr.h"
#include "queue.h"
#include "event_groups.h"
#include "dht11.h"
#include "rtc.h"
#include "adc.h"
#include "oled.h"
#include "oledfont.h"
#include "sr04.h"
#include "bmp.h"
#include "fpm383.h"
#include "beep.h"
#include "key_board.h"
#include "motor.h"

/* 消息队列句柄 */
extern QueueHandle_t 	g_queue_fpm;
extern SemaphoreHandle_t g_mutex_printf;
extern SemaphoreHandle_t g_mutex_oled;
extern QueueHandle_t g_queue;
extern SemaphoreHandle_t  g_sem_rtc;
extern QueueHandle_t g_queue_usart;

#define EVENT_TASK_DHT11_SUSPEND		0x01
#define EVENT_TASK_ADC_SUSPEND			0x02
#define EVENT_TASK_RTC_SUSPEND			0x04
#define EVENT_TASK_USART_SUSPEND		0x08
#define EVENT_TASK_SR04_SUSPEND			0x10


#define EVENT_SFM_USER_REG				0x01
#define EVENT_SFM_USER_COMPARE			0x02
#define EVENT_SFM_USER_COMPARE_OK		0x04
#define EVENT_SFM_USER_COMPARE_FAIL		0x08
#define EVENT_SFM_USER_TOTAL			0x10
#define EVENT_SFM_USER_DEL_ALL			0x20

#define g_event_keyboard_pass 	0x01	//矩阵键盘开锁
#define g_event_key_chg 	0x02   //修改密码


extern void dgb_printf_safe(const char *format, ...);

#endif


