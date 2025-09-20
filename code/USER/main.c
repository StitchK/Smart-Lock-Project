#include "includes.h"

static TaskHandle_t app_task_init_handle = NULL;
static TaskHandle_t app_task_usart_handle = NULL;
static TaskHandle_t app_task_sr04_handle = NULL;
static TaskHandle_t app_task_fpm_handle = NULL;

static TaskHandle_t app_task_key_board_handle = NULL;

static TaskHandle_t app_task_pwd_chg_handle = NULL;

SemaphoreHandle_t g_mutex_printf;

SemaphoreHandle_t g_mutex_oled;

QueueHandle_t g_queue_usart;
QueueHandle_t g_queue_fpm;

SemaphoreHandle_t g_sem_rtc;

EventGroupHandle_t g_event_task_sta;
EventGroupHandle_t g_event_fpm;
EventGroupHandle_t g_event_group_Authentication;

/* 任务状态结构体：标识任务的状态 */
struct task_status
{
	uint32_t task_usart : 1;
	uint32_t task_sr04 : 1;
};

/* 任务:app_task_init */
static void app_task_init(void *pvParameters);

/* 任务:app_task_usart */
static void app_task_usart(void *pvParameters);

/* 任务:app_task_sr04 */
static void app_task_sr04(void *pvParameters);

/* 任务:电容指纹模块指纹管理任务 */
static void app_task_fpm(void *pvParameters);

//任务:矩阵键盘模块
static void app_task_key_board(void *pvParameters);

//任务:修改密码
static void app_task_pwd_chg(void *pvParameters);

struct task_status g_task_sta;


char password[64] = {0};

void dgb_printf_safe(const char *format, ...)
{

	va_list args;
	va_start(args, format);

	/* 获取互斥信号量 */
	xSemaphoreTake(g_mutex_printf, portMAX_DELAY);

	vprintf(format, args);

	/* 释放互斥信号量 */
	xSemaphoreGive(g_mutex_printf);

	va_end(args);
}

/* OLED互斥锁高度封装 */
#define OLED_SAFE(__CODE)                                \
	{                                                    \
                                                         \
		do                                               \
		{                                                \
			xSemaphoreTake(g_mutex_oled, portMAX_DELAY); \
			__CODE;                                      \
			xSemaphoreGive(g_mutex_oled);                \
		} while (0);                                     \
	}

int main(void)
{
	/* 设置系统中断优先级分组4 */
	NVIC_PriorityGroupConfig(NVIC_PriorityGroup_4);

	/* 系统定时器中断频率为configTICK_RATE_HZ */
	SysTick_Config(SystemCoreClock / configTICK_RATE_HZ);

	/* 初始化串口1 */
	uart_init(9600);
	usart3_init(9600);

	/* 创建app_task_init任务 */
	xTaskCreate((TaskFunction_t)app_task_init,			/* 任务入口函数 */
				(const char *)"app_task_init",			/* 任务名字 */
				(uint16_t)512,							/* 任务栈大小 */
				(void *)NULL,							/* 任务入口函数参数 */
				(UBaseType_t)5,							/* 任务的优先级 */
				(TaskHandle_t *)&app_task_init_handle); /* 任务控制块指针 */

	/* 开启任务调度 */
	vTaskStartScheduler();

	dgb_printf_safe("no run here\r\n");

	while (1)
		;
}

static void app_task_init(void *pvParameters)
{
	printf("[app_task_init][info]: create success\r\n");

	g_task_sta.task_usart = 1;
	g_task_sta.task_sr04 = 1;

	// 创建互斥锁
	g_mutex_printf = xSemaphoreCreateMutex();

	g_mutex_oled = xSemaphoreCreateMutex();

	// 创建二值信号量
	g_sem_rtc = xSemaphoreCreateBinary();

	// 创建消息队列，队列长度为5，元素大小为32字节
	g_queue_usart = xQueueCreate(5, 32);

	// 创建事件标志组
	g_event_task_sta = xEventGroupCreate();
	g_event_fpm = xEventGroupCreate();
	g_event_group_Authentication=xEventGroupCreate();//密码比对、蓝牙比对

	/* 创建消息队列 */
	g_queue_fpm = xQueueCreate(5, sizeof(g_usart2_rx_buf));

	// led初始化
	led_init();

	/* 蜂鸣器初始化 */
	beep_init();

	// oled初始化
	OLED_Init();

	OLED_Clear();

	//OLED_DrawBMP(0, 0, 128, 8, pic_author_128x64);
	OLED_ShowString(40,2,"Stitch's",16);
	OLED_ShowString(48,4,"Lock",16);

	delay_ms(1000);

	OLED_Clear();

	/* 进入临界区，实际上会停止内核调度还有关闭中断 */
	taskENTER_CRITICAL();

	/* SR04初始化 */
	sr04_init();
	
	//步进电机初始化
	motor_init();

	/* 创建多个任务 */
	xTaskCreate(app_task_usart, "app_task_usart", 512, NULL, 5, &app_task_usart_handle);
	xTaskCreate(app_task_sr04, "app_task_sr04", 512, NULL, 5, &app_task_sr04_handle);
	xTaskCreate(app_task_fpm, "app_task_fpm", 512, NULL, 6, &app_task_fpm_handle);
	xTaskCreate(app_task_key_board, "app_task_key_board", 512, NULL, 6, &app_task_key_board_handle);
	xTaskCreate(app_task_pwd_chg, "app_task_pwd_chg", 512, NULL, 6, &app_task_pwd_chg_handle);

	/* 退出临界区，实际上恢复内核调度还有打开中断 */
	taskEXIT_CRITICAL();

	// 当初始化所有完毕，当前任务要删除，释放占用的内存空间
	vTaskDelete(NULL);
}

static void app_task_usart(void *pvParameters)
{
	uint8_t buf[32] = {0};

	while (1)
	{
		// 挂起任务本身
		if (g_task_sta.task_usart == 0)
		{
			xEventGroupSetBits(g_event_task_sta, EVENT_TASK_USART_SUSPEND);
			vTaskSuspend(NULL);
		}

		xQueueReceive(g_queue_usart, buf, portMAX_DELAY);
		
		dgb_printf_safe("recive %s \r\n",buf);

		if (strstr((const char *)buf, "SFM REG")) // “SFM REG#”
		{
			xEventGroupSetBits(g_event_fpm, EVENT_SFM_USER_REG);
		}

		if (strstr((const char *)buf, "SFM DEL")) // “SFM DEL#”
		{
			xEventGroupSetBits(g_event_fpm, EVENT_SFM_USER_DEL_ALL);
		}
		if (strstr((const char *)buf, "PWD CHG")) // “PWD CHANGE#” 修改密码
		{
			dgb_printf_safe("请输入新的密码 \r\n");
			memset(password,0,sizeof password);
			vTaskSuspend(app_task_sr04_handle);
			vTaskSuspend(app_task_key_board_handle);
			OLED_Clear();
			OLED_ShowString(0,2,"Input new password",16);
			xEventGroupSetBits(g_event_group_Authentication, g_event_key_chg);
		}
		if (strstr((const char *)buf, "open")) // “open#” 开门
		{
			motor_corotation_double_rev();
			dgb_printf_safe("门已开 \r\n");
			dgb_printf_safe("door is opened \r\n");
			OLED_ShowString(32,2,"Door open",16);
			vTaskDelay(5000);
			motor_corotation_double_pos();
			OLED_ShowString(32,2,"Door close",16);
			vTaskDelay(1000);
			OLED_Clear();
			
		}
	}
}

static void app_task_sr04(void *pvParameters)
{

	int32_t distance = 0;

	EventBits_t eb = 0;

	int32_t task_suspend = 0;

	for (;;)
	{
		// 挂起任务本身
		if (g_task_sta.task_sr04 == 0)
		{
			xEventGroupSetBits(g_event_task_sta, EVENT_TASK_SR04_SUSPEND);
			vTaskSuspend(NULL);
		}

		distance = sr04_get_distance();

		delay_ms(1000);

		if (distance < 0)
			continue;

		dgb_printf_safe("[app_task_sr04][info]: 距离 %d mm\r\n", distance);

		if (distance >= 20 && distance <= 100)
		{

			dgb_printf_safe("[app_task_sr04][info]: 探测到人在门前，执行验证操作\r\n");

			if (task_suspend == 0)
			{

				dgb_printf_safe("[app_task_sr04][info]: 挂起其他任务\r\n");

				OLED_SAFE(

					/* 清屏 */
					OLED_Clear();

					/* 显示指纹图标 */
					OLED_DrawBMP(32, 0, 96, 8, pic_finger_icon_64x64);

				)

				/* 唤醒指纹识别任务 */
				dgb_printf_safe("[app_task_sr04][info]: 唤醒指纹识别任务\r\n");
				xEventGroupSetBits(g_event_fpm, EVENT_SFM_USER_COMPARE);

				/* 等待指纹识别任务完成 */
				dgb_printf_safe("[app_task_sr04][info]: 等待指纹识别任务结果返回\r\n");
				xEventGroupWaitBits(g_event_fpm,
									EVENT_SFM_USER_COMPARE_OK | EVENT_SFM_USER_COMPARE_FAIL,
									pdTRUE,
									pdFALSE,
									portMAX_DELAY);

				/* 若验证通过，则提示离开门前 */
				while (eb & EVENT_SFM_USER_COMPARE_OK)
				{
					distance = sr04_get_distance();

					delay_ms(500);

					if (distance >= 20 && distance <= 100)
					{
						dgb_printf_safe("[app_task_sr04][info] 已验证通过，请离开门前...\r\n");
					}

					if (distance > 400)
						break;
				}

				task_suspend = 1;
			}
		}

		if (distance > 200 && task_suspend)
		{

			dgb_printf_safe("[app_task_sr04][info]: 恢复其他任务\r\n");

			OLED_SAFE(

				/* 清屏 */
				OLED_Clear();

			)

			task_suspend = 0;
		}
	}
}

static void app_task_fpm(void *pvParameters)
{
	EventBits_t eb = 0;
	uint8_t fmp_error_code;
	uint16_t id;
	uint16_t id_total;
	/* 指纹模块初始化函数 */
	fpm_init();

	dgb_printf_safe("[app_task_fpm][info]:create success\r\n");

	delay_ms(1000);

	for (;;)
	{
		// 等待事件组中的相应事件位，或同步
		eb = xEventGroupWaitBits(g_event_fpm, EVENT_SFM_USER_REG | EVENT_SFM_USER_COMPARE | EVENT_SFM_USER_DEL_ALL, pdTRUE, pdFALSE, portMAX_DELAY);

		/* 添加指纹 */
		if (eb & EVENT_SFM_USER_REG)
		{
			fpm_ctrl_led(FPM_LED_BLUE);

			dgb_printf_safe("[app_task_fpm][info]: 执行添加指纹操作,请将手指放到指纹模块触摸感应区\r\n");

			fmp_error_code = fpm_id_total(&id_total);

			if (fmp_error_code == 0)
			{
				dgb_printf_safe("[app_task_fpm][info]: 获取指纹总数：%04d\r\n", id_total);

				/* 添加指纹*/
				fmp_error_code = fpm_enroll_auto(id_total + 1);

				if (fmp_error_code == 0)
				{
					fpm_ctrl_led(FPM_LED_GREEN);

					dgb_printf_safe("[app_task_fpm][info]: 自动注册指纹成功\r\n");

					beep_on();
					delay_ms(50);
					beep_off();
				}
				else
				{
					fpm_ctrl_led(FPM_LED_RED);
				}

				delay_ms(100);

				fpm_sleep();

				delay_ms(1000);
			}
		}

		/* 刷指纹 */
		if (eb & EVENT_SFM_USER_COMPARE)
		{

			fpm_ctrl_led(FPM_LED_BLUE);

			dgb_printf_safe("[app_task_fpm][info]: 执行刷指纹操作,请将手指放到指纹模块触摸感应区\r\n");

			/* 参数为0xFFFF进行1:N匹配 */
			id = 0xFFFF;

			fmp_error_code = fpm_idenify_auto(&id);

			if (fmp_error_code == 0)
			{
				fpm_ctrl_led(FPM_LED_GREEN);

				dgb_printf_safe("[app_task_fpm][info]: 自动验证指纹%04d成功!\r\n", id);

				beep_on();
				delay_ms(50);
				beep_off();
				
				OLED_Clear();
				motor_corotation_double_rev();
				dgb_printf_safe("门已开 \r\n");
				dgb_printf_safe("door is opened \r\n");
				OLED_ShowString(32,2,"Door open",16);
				vTaskDelay(5000);
				motor_corotation_double_pos();
				OLED_ShowString(32,2,"Door close",16);
				vTaskDelay(1000);
				OLED_Clear();

				/* 发送刷指纹事件：比对成功 */
				xEventGroupSetBits(g_event_fpm, EVENT_SFM_USER_COMPARE_OK);
			}
			else
			{
				fpm_ctrl_led(FPM_LED_RED);

				dgb_printf_safe("[app_task_fpm][err]自动验证指纹失败\r\n");

				/* 发送刷指纹事件：比对失败 */
				xEventGroupSetBits(g_event_fpm, EVENT_SFM_USER_COMPARE_FAIL);
				OLED_Clear();
				OLED_ShowString(32,2,"Open failed",16);
			}

			delay_ms(100);

			fpm_sleep();
		}

		/* 获取用户总数 */
		if (eb & EVENT_SFM_USER_TOTAL)
		{
			fpm_ctrl_led(FPM_LED_BLUE);

			fmp_error_code = fpm_id_total(&id_total);

			if (fmp_error_code == 0)
			{
				fpm_ctrl_led(FPM_LED_GREEN);

				dgb_printf_safe("[app_task_fpm][info]: 获取指纹总数：%04d\r\n", id_total);

				beep_on();
				delay_ms(50);
				beep_off();
			}
			else
			{
				fpm_ctrl_led(FPM_LED_RED);
			}

			delay_ms(100);

			fpm_sleep();

			delay_ms(1000);
		}

		/* 删除所有指纹 */
		if (eb & EVENT_SFM_USER_DEL_ALL)
		{
			fpm_ctrl_led(FPM_LED_BLUE);

			fmp_error_code = fpm_empty();

			if (fmp_error_code == 0)
			{
				fpm_ctrl_led(FPM_LED_GREEN);

				dgb_printf_safe("[app_task_fpm][info]: 清空指纹成功\r\n");

				beep_on();
				delay_ms(50);
				beep_off();
			}
			else
			{
				fpm_ctrl_led(FPM_LED_RED);
			}
			delay_ms(100);

			fpm_sleep();

			delay_ms(1000);
		}
	}
}


static void app_task_key_board(void *pvParameters)
{
	uint32_t key_sta=0;
	char key_old=0;
	char key_cur=0;
//	EventBits_t eb;//判定是否触发身份验证
	char key_buf[32]={0};//输入密码储存
	uint8_t i=0;//偏移量
	uint8_t flag=0;

	//使能端口A的硬件时钟，就是对端口A供电
	RCC_AHB1PeriphClockCmd(RCC_AHB1Periph_GPIOA, ENABLE);	
	
	key_board_init();

	delay_ms(500);

	
	while(1)
	{
		//一直阻塞等待，逻辑与等待，等待事件标志组的bit0为1，等待成功后自动清零标志位
		//eb = xEventGroupWaitBits(g_event_group_Authentication,g_event_keyboard_pass|g_event_key_chg,pdTRUE,pdFALSE,portMAX_DELAY);
		
		
		/* 使用状态机思想得到按键的状态 */
		
//		if(eb & g_event_keyboard_pass)
//		{
			//dgb_printf_safe("Keyboard event triggered\r\n");
			for(;;)
			{
				switch(key_sta)
				{
					case 0://获取按下的按键
					{
						
						key_cur = get_key_board();	

						if(key_cur != 'N')
						{
							key_old = key_cur;
							key_sta=1;
						}
							
					
					}break;
					
					
					case 1://确认按下的按键
					{
						
						key_cur = get_key_board();	
							
						if((key_cur != 'N') && (key_cur == key_old))
						{
							dgb_printf_safe("KEY %c Down\r\n",key_cur);
							
							
							
							if(flag==1)
							{
								key_buf[i] = key_cur;
								i++;
								dgb_printf_safe("[password] input: %s\r\n",key_buf);
							}
							
							if(key_cur == '#')
							{
								dgb_printf_safe("[key_board]:开始密码比对,挂起其余比对项目\r\n");
								vTaskSuspend(app_task_sr04_handle);
								OLED_ShowString(0,2,"Enter your password...",16);
								flag=1;
							}
							
							
							key_sta=2;
						
						}
										
					
					}break;
				
					case 2://获取释放的按键
					{
						
						key_cur = get_key_board();	
							
						if(key_cur == 'N')
						{
							dgb_printf_safe("KEY %c Up\r\n",key_old);
							
							key_sta=0;
							
							key_old =  'N';
						
						}
										
					
					}break;

					default:break;
				}
				
				if(i == 6)//6位密码，比对密码
				{
					dgb_printf_safe("comparing the password...\r\n");
					if(strcmp(key_buf,"123456")==0 || strcmp(key_buf,password)==0)
					{
						OLED_Clear();
						OLED_ShowString(0,2,"Comparing password...",16);
						vTaskDelay(1000);
						dgb_printf_safe("password compare success!\r\n");
						memset(key_buf,0,sizeof key_buf);
						i=0;
						flag=0;
						motor_corotation_double_rev();
						dgb_printf_safe("门已开 \r\n");
						OLED_Clear();
						dgb_printf_safe("door is opened \r\n");
						OLED_ShowString(32,2,"Door open",16);
						vTaskDelay(5000);
						OLED_Clear();
						motor_corotation_double_pos();
						OLED_ShowString(32,2,"Door close",16);
						vTaskResume(app_task_sr04_handle);
						vTaskDelay(1000);
						OLED_Clear();
						
						break;
					}
					else
					{
						printf("password compare failed, please try again\r\n");
						OLED_Clear();
						OLED_ShowString(24,2,"Password wrong",16);
						memset(key_buf,0,sizeof key_buf);
						vTaskDelay(1000);
						OLED_Clear();
						i=0;
						flag=0;
						vTaskResume(app_task_sr04_handle);
						break;
					}
				}
			}
			
			
		//}
		

	}
}



static void app_task_pwd_chg(void *pvParameters)
{
	uint32_t key_sta=0;
	char key_old=0;
	char key_cur=0;
	EventBits_t eb;//判定是否触发身份验证
	uint8_t i=0;//偏移量

	//使能端口A的硬件时钟，就是对端口A供电
	RCC_AHB1PeriphClockCmd(RCC_AHB1Periph_GPIOA, ENABLE);	
	
	key_board_init();

	delay_ms(500);

	
	while(1)
	{
		//一直阻塞等待，逻辑与等待，等待事件标志组的bit0为1，等待成功后自动清零标志位
		eb = xEventGroupWaitBits(g_event_group_Authentication,g_event_keyboard_pass|g_event_key_chg,pdTRUE,pdFALSE,portMAX_DELAY);
		
		
		/* 使用状态机思想得到按键的状态 */
		
		if(eb & g_event_key_chg)
		{
			//dgb_printf_safe("Keyboard event triggered\r\n");
			for(;;)
			{
				switch(key_sta)
				{
					case 0://获取按下的按键
					{
						
						key_cur = get_key_board();	

						if(key_cur != 'N')
						{
							key_old = key_cur;
							key_sta=1;
						}
							
					
					}break;
					
					
					case 1://确认按下的按键
					{
						
						key_cur = get_key_board();	
							
						if((key_cur != 'N') && (key_cur == key_old))
						{
							dgb_printf_safe("KEY %c Down\r\n",key_cur);
																				
							password[i] = key_cur;
							i++;
							dgb_printf_safe("[password change]: %s\r\n",password);
							
							
							
							key_sta=2;
						
						}
										
					
					}break;
				
					case 2://获取释放的按键
					{
						
						key_cur = get_key_board();	
							
						if(key_cur == 'N')
						{
							dgb_printf_safe("KEY %c Up\r\n",key_old);
							
							key_sta=0;
							
							key_old =  'N';
						
						}
										
					
					}break;

					default:break;
				}
				
				if(i == 6)//6位密码，比对密码
				{
					dgb_printf_safe("change password success!\r\n");
					i=0;
					OLED_Clear();
					OLED_ShowString(0,2,"Change success",16);
					vTaskResume(app_task_sr04_handle);
					vTaskResume(app_task_key_board_handle);
					vTaskDelay(1000);
					OLED_Clear();
					break;
					
				}
			}
			
			
		}
		

	}

}


/*-----------------------------------------------------------*/

void vApplicationMallocFailedHook(void)
{
	/* vApplicationMallocFailedHook() will only be called if
	configUSE_MALLOC_FAILED_HOOK is set to 1 in FreeRTOSConfig.h.  It is a hook
	function that will get called if a call to pvPortMalloc() fails.
	pvPortMalloc() is called internally by the kernel whenever a task, queue,
	timer or semaphore is created.  It is also called by various parts of the
	demo application.  If heap_1.c or heap_2.c are used, then the size of the
	heap available to pvPortMalloc() is defined by configTOTAL_HEAP_SIZE in
	FreeRTOSConfig.h, and the xPortGetFreeHeapSize() API function can be used
	to query the size of free heap space that remains (although it does not
	provide information on how the remaining heap might be fragmented). */
	taskDISABLE_INTERRUPTS();
	for (;;)
		;
}
/*-----------------------------------------------------------*/

void vApplicationIdleHook(void)
{
	/* vApplicationIdleHook() will only be called if configUSE_IDLE_HOOK is set
	to 1 in FreeRTOSConfig.h.  It will be called on each iteration of the idle
	task.  It is essential that code added to this hook function never attempts
	to block in any way (for example, call xQueueReceive() with a block time
	specified, or call vTaskDelay()).  If the application makes use of the
	vTaskDelete() API function (as this demo application does) then it is also
	important that vApplicationIdleHook() is permitted to return to its calling
	function, because it is the responsibility of the idle task to clean up
	memory allocated by the kernel to any task that has since been deleted. */
}
/*-----------------------------------------------------------*/

void vApplicationStackOverflowHook(TaskHandle_t pxTask, char *pcTaskName)
{
	(void)pcTaskName;
	(void)pxTask;

	/* Run time stack overflow checking is performed if
	configCHECK_FOR_STACK_OVERFLOW is defined to 1 or 2.  This hook
	function is called if a stack overflow is detected. */
	taskDISABLE_INTERRUPTS();
	for (;;)
		;
}

void vApplicationTickHook(void)
{
}
