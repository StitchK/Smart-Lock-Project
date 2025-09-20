#include "includes.h"


static NVIC_InitTypeDef   NVIC_InitStructure;
static TIM_TimeBaseInitTypeDef  TIM_TimeBaseStructure;


//模块LED灯控制协议
static const uint8_t fpm_led_blue[16]  = {0xEF,0x01,0xFF,0xFF,0xFF,0xFF,0x01,0x00,0x07,0x3C,0x03,0x01,0x01,0x00,0x00,0x49};
static const uint8_t fpm_led_red[16]   = {0xEF,0x01,0xFF,0xFF,0xFF,0xFF,0x01,0x00,0x07,0x3C,0x02,0x04,0x04,0x02,0x00,0x50};
static const uint8_t fpm_led_green[16] = {0xEF,0x01,0xFF,0xFF,0xFF,0xFF,0x01,0x00,0x07,0x3C,0x02,0x02,0x02,0x02,0x00,0x4C};


static void tim3_init(void)
{
	//使能tim3的硬件时钟
	RCC_APB1PeriphClockCmd(RCC_APB1Periph_TIM3, ENABLE);
	
	//配置tim3的分频值、计数值
	//tim3硬件时钟=84MHz/8400=10000Hz，就是进行10000次计数，就是1秒时间的到达

	TIM_TimeBaseStructure.TIM_Period = 10000/1000-1; //计数值0 -> 999就是1毫秒时间的到达
	TIM_TimeBaseStructure.TIM_Prescaler = 8400-1;	//预分频值8400
	TIM_TimeBaseStructure.TIM_ClockDivision = 0;	//时钟分频，当前是没有的，不需要进行配置
	TIM_TimeBaseStructure.TIM_CounterMode = TIM_CounterMode_Up;
	
	TIM_TimeBaseInit(TIM3, &TIM_TimeBaseStructure);
	
	//配置tim3的中断
	TIM_ITConfig(TIM3,TIM_IT_Update,ENABLE);
	
	NVIC_InitStructure.NVIC_IRQChannel = TIM3_IRQn;
	NVIC_InitStructure.NVIC_IRQChannelPreemptionPriority = configLIBRARY_MAX_SYSCALL_INTERRUPT_PRIORITY;
	NVIC_InitStructure.NVIC_IRQChannelSubPriority = 1;
	NVIC_InitStructure.NVIC_IRQChannelCmd = ENABLE;
	NVIC_Init(&NVIC_InitStructure);
	
	TIM_Cmd(TIM3,ENABLE);
}


static uint16_t check_sum(uint8_t *buf,uint32_t len)
{
	uint16_t sum=0;
	
	uint8_t *p=buf;
	
	while(len--)
		sum+=*p++;
	
	return sum;
}	


/**
	* @brief	USART2串口发送函数
	* @param 	length: 发送数组长度
	* @param	FPM383C_Databuffer[]: 需要发送的功能协议数组，在上面已有定义
	* @return None
	*/
void fpm_send_data(int32_t length,uint8_t FPM383C_Databuffer[])
{
	int32_t i;
	
	for(i = 0;i<length;i++)
	{
		USART_SendData(USART2,FPM383C_Databuffer[i]);
		
		while(!USART_GetFlagStatus(USART2,USART_FLAG_TXE));
	}
	
	g_usart2_rx_end = 0;
	g_usart2_rx_cnt=0;
}


/**
	* @brief	发送睡眠指令，只有发送睡眠指令后，TOUCHOUT才会变成低电平
	* @param 	None
	* @return None
	*/
void fpm_sleep(void)
{
	//模块睡眠协议
	uint8_t buf_tx[12] = {0xEF,0x01,0xFF,0xFF,0xFF,0xFF,0x01,0x00,0x03,0x33,0x00,0x37};
	
	fpm_send_data(12,buf_tx);
}



uint8_t fpm_ctrl_led(uint8_t color)
{

	if(color == FPM_LED_RED)
		fpm_send_data(16,(uint8_t *)fpm_led_red);
	
	if(color == FPM_LED_GREEN)
		fpm_send_data(16,(uint8_t *)fpm_led_green);	
	
	if(color == FPM_LED_BLUE)
		fpm_send_data(16,(uint8_t *)fpm_led_blue);	
	
	return 0;
}


/* 清空指纹 */
int32_t fpm_empty(void)
{
    uint32_t timeout=4000;	
	BaseType_t xReturn = pdFALSE;
	uint8_t buf_tx[12] = {0xEF,0x01,0xFF,0xFF,0xFF,0xFF,0x01,0x00,0x03,0x0D,0x00,0x11};	
	uint8_t buf_rx[64] = {0};
	
	fpm_send_data(12,buf_tx);
	
	xQueueReset(g_queue_fpm);
	
	xReturn = xQueueReceive(g_queue_fpm,	/* 消息队列的句柄 */
							buf_rx,			/* 得到的消息内容 */
							timeout); 			/* 等待时间 */
	if (xReturn != pdPASS)
	{
		dgb_printf_safe("[fpm_empty] xQueueReceive error code is %d\r\n", xReturn);
		return -1;

	}	
	
	
	if(buf_rx[0]!=0xEF && buf_rx[1]!=0x01)
	{
		dgb_printf_safe("[fpm_empty] 请检查硬件连接\r\n");

		return -1;
	}	
	
	
	/*  打印出指纹模块工作出错原因 */
	if(buf_rx[9] != 0x00)
	{
	
		dgb_printf_safe("[fpm_empty] 清空指纹：失败 %02X\r\n",buf_rx[9] );
		dgb_printf_safe("[fpm_empty] 请不要按压指纹模块\r\n");
		return -1;
		
	}	
	return 0;
}

/* 自动注册指纹 */
int32_t fpm_enroll_auto(uint16_t id)
{
    uint8_t buf_tx[17];
	uint8_t buf_rx[64] = {0};
	uint16_t cs=0;
    uint32_t timeout=4000;
	BaseType_t xReturn = pdFALSE;	
	
    /* 包头：2字节 */
    buf_tx[0]=0xEF;buf_tx[1]=0x01;
    
    /* 设备地址：4字节 */    
    buf_tx[2]=0xFF;buf_tx[3]=0xFF;buf_tx[4]=0xFF;buf_tx[5]=0xFF;
	
    /* 包标识：1字节 */ 
    buf_tx[6]=0x01;
    
    /* 包长度：2字节 */
    buf_tx[7]=0x00;buf_tx[8]=0x08;
    
    /* 指令码：1字节 */
    buf_tx[9]=0x31;
    
    /* ID两字节：2字节 */
    buf_tx[10]=(id>>8)&0xFF;buf_tx[11]=id&0xFF;
    
    /* 录入次数：1字节 */
    buf_tx[12]=1;
    
    /* 参数：2字节 */
    buf_tx[13]=0x00;
    
    buf_tx[14]=0x3F;
    
    cs=check_sum(&buf_tx[6],9);
    
    buf_tx[15]=(cs>>8)&0xFF;
    buf_tx[16]=(cs)&0xFF;   
	
	
	fpm_send_data(17,buf_tx);
	
	xQueueReset(g_queue_fpm);
	
	xReturn = xQueueReceive(g_queue_fpm,	/* 消息队列的句柄 */
							buf_rx,			/* 得到的消息内容 */
							timeout); 			/* 等待时间 */
	if (xReturn != pdPASS)
	{
		dgb_printf_safe("[fpm_enroll_auto] xQueueReceive error code is %d\r\n", xReturn);
		return -1;

	}	
	
	if(buf_rx[0]!=0xEF && buf_rx[1]!=0x01)
	{
		dgb_printf_safe("[fpm_enroll_auto] 自动注册指纹:数据包异常！\r\n");
		dgb_printf_safe("[fpm_enroll_auto] 1.检查硬件连接\r\n");
		dgb_printf_safe("[fpm_enroll_auto] 2.检查是否有按压指纹模块\r\n");		
		return -1;
	}	
	

	/*  打印出指纹模块工作出错原因 */
	if(buf_rx[9] != 0x00)
	{
	
		dgb_printf_safe("[fpm_enroll_auto] 自动注册指纹：失败 %02X\r\n",buf_rx[9] );
		
		return -1;
		
	}	
	
	
	/* 正确返回 */ 	
	return 0;
}


/* 自动认证指纹 */
int32_t fpm_idenify_auto(uint16_t *id)
{
    uint8_t buf_tx[17];
	uint8_t buf_rx[64] = {0};
	uint16_t cs=0;
    uint32_t timeout=4000;
	BaseType_t xReturn = pdFALSE;	
    
    /* 包头：2字节 */
    buf_tx[0]=0xEF;buf_tx[1]=0x01;
    
    /* 设备地址：4字节 */    
    buf_tx[2]=0xFF;buf_tx[3]=0xFF;buf_tx[4]=0xFF;buf_tx[5]=0xFF;
	
    /* 包标识：1字节 */ 
    buf_tx[6]=0x01;
    
    /* 包长度：2字节 */
    buf_tx[7]=0x00;buf_tx[8]=0x08;
    
    /* 指令码：1字节 */
    buf_tx[9]=0x32;
    
    /* 分数等级：1字节 */
    buf_tx[10]=80;
    
    /* ID两字节：2字节 */
    buf_tx[11]=(*id>>8)&0xFF;buf_tx[12]=*id&0xFF;
    
    /* 参数：2字节 */
    buf_tx[13]=0x00;
    
    buf_tx[14]=0x07;
    
    cs=check_sum(&buf_tx[6],9);
    
    buf_tx[15]=(cs>>8)&0xFF;
    buf_tx[16]=(cs)&0xFF;    
    

	fpm_send_data(17,buf_tx);
	
	xQueueReset(g_queue_fpm);
	
	xReturn = xQueueReceive(g_queue_fpm,	/* 消息队列的句柄 */
							buf_rx,			/* 得到的消息内容 */
							timeout); 			/* 等待时间 */
	if (xReturn != pdPASS)
	{
		dgb_printf_safe("[fpm_idenify_auto] xQueueReceive error code is %d\r\n", xReturn);
		return -1;

	}	
	
	
	
	if(buf_rx[0]!=0xEF && buf_rx[1]!=0x01)
	{
		dgb_printf_safe("[fpm_idenify_auto] 自动验证指纹:数据包异常！\r\n");
		dgb_printf_safe("[fpm_idenify_auto] 1.检查硬件连接\r\n");
		dgb_printf_safe("[fpm_idenify_auto] 2.检查是否有按压指纹模块\r\n");		
		return -1;
	}	
	
	
	/*  打印出指纹模块工作出错原因 */
	if(buf_rx[9] != 0x00)
	{
	
		dgb_printf_safe("[fpm_idenify_auto] 自动验证指纹：失败 %02X\r\n",buf_rx[9] );
		
		return -1;
		
	}
	
	/* 分数值异常 */
	if(((buf_rx[13]<<8)|buf_rx[14])==0xFFFF)
	{
		dgb_printf_safe("[fpm_idenify_auto] 自动验证指纹：分数值异常，可能没有存在该指纹\r\n");
		
		return -1;		
	
	}		
	
	/* 成功匹配到指纹的ID值 */
	*id = (buf_rx[11]<<8)|buf_rx[12];
	

	
	/* 正确返回 */ 	
	return 0;
}

/* 获取有效指纹总数 */
int32_t fpm_id_total(uint16_t *total)
{

    uint32_t timeout=4000;	
	BaseType_t xReturn = pdFALSE;	

	uint8_t buf_tx[12] = {0xEF,0x01,0xFF,0xFF,0xFF,0xFF,0x01,0x00,0x03,0x1D,0x00,0x21};	
	uint8_t buf_rx[64] = {0};
	
	fpm_send_data(12,buf_tx);
	
	xQueueReset(g_queue_fpm);	
	
	xReturn = xQueueReceive(g_queue_fpm,	/* 消息队列的句柄 */
							buf_rx,			/* 得到的消息内容 */
							timeout); 			/* 等待时间 */
	if (xReturn != pdPASS)
	{
		dgb_printf_safe("[fpm_id_total] xQueueReceive error code is %d\r\n", xReturn);
		return -1;

	}	

	if(buf_rx[0]!=0xEF && buf_rx[1]!=0x01)
	{
		dgb_printf_safe("[fpm_id_total] 请检查硬件连接\r\n");

		return -1;
	}	
	

	
	/*  打印出指纹模块工作出错原因 */
	if(buf_rx[9] != 0x00)
	{
	
		dgb_printf_safe("[fpm_id_total] 获取有效指纹总数：失败 %02X\r\n",buf_rx[9] );
		dgb_printf_safe("[fpm_id_total] 请不要按压指纹模块\r\n");
		return -1;
		
	}	
	
	*total=(buf_rx[10]<<8)|buf_rx[11];

	return 0;

}





/**
	* @brief	在main函数里调用此函数以初始化FPM383C指纹模块
	* @param 	None
	* @return None
	*/
void fpm_init(void)
{
	tim3_init();
	usart2_init(57600);
	fpm_sleep();
}


const char *fpm_error_code_auto_enroll(uint8_t error_code)
{
	const char *p;
	
	switch(error_code)
	{
		case 0x00:p="自动注册成功";
		break;
		
		case 0x01:p="自动执行失败";
		break;	

		case 0x07:p="生成特征失败";
		break;		

		case 0x0A:p="合并模板";
		break;		

		case 0x0B:p="ID号超出范围";
		break;	
		
		case 0x1F:p="指纹库已满";
		break;		
	
		case 0x22:p="指纹模板非空";
		break;	
		
		case 0x25:p="录入次数设置错误";
		break;	

		case 0x26:p="超时";
		break;	

		case 0x27:p="指纹已存在";
		break;	
		
		case 0x31:p="功能与加密等级不匹配";
		break;

		default :
			p="模块返回确认码有误";break;
	}

	return p;
}


void TIM3_IRQHandler(void)
{
	static uint32_t cnt=0;
	
	uint32_t ulReturn;	
	
	/* 进入临界段，临界段可以嵌套 */
	ulReturn = taskENTER_CRITICAL_FROM_ISR();		

	//检测标志位
	if(TIM_GetITStatus(TIM3,TIM_IT_Update) == SET)
	{
		if(cnt!=g_usart2_rx_cnt)
		{
			cnt=g_usart2_rx_cnt;
		}
		else if(cnt && (cnt == g_usart2_rx_cnt))
		{
			xQueueSendFromISR(g_queue_fpm,(void *)&g_usart2_rx_buf,NULL);
			
			memset((void *)g_usart2_rx_buf,0,sizeof g_usart2_rx_buf);
			
			g_usart2_rx_cnt=0;
			
			cnt=0;
		}
		
		//清空标志位
		TIM_ClearITPendingBit(TIM3,TIM_IT_Update);
	}
	
	/* 退出临界段 */
	taskEXIT_CRITICAL_FROM_ISR( ulReturn );		
}

