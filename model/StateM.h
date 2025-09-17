#ifndef __LEDHFSM_H
#define __LEDHFSM_H

#include "hfsm.h"
#include "elog.h"

/* -----------------事件定义区------------- */

typedef struct 
{
    Event_t baseEvent;
    uint8_t test1;
} testEvt_1;

typedef struct 
{
    Event_t baseEvent;
    uint8_t test2;
} testEvt_2;

/* 小尺寸事件池内存预分配 */
typedef union
{
    void   *e0; /* 最小事件大小 */
    uint8_t e1[sizeof(Event_t)];
    uint8_t e2[sizeof(testEvt_1)];
    uint8_t e3[sizeof(testEvt_2)];
} SmallEvents_t;


/* -------------事件类型定义区--------------- */

typedef enum
{
    EVENT_TIMEOUT = 0,/* 定时器事件，固定用户不可修改 */
    EVENT_OFF,
    EVENT_ON,
    EVENT_START,
    EVENT_TIMER1,
    EVENT_TIMER2,

}EventType_t;


/* -------------优先级定义区--------------- */

typedef enum {
	PRIO_LOWEST=1,
    PRIO_SM_LED=3,
    PRIO_MAX=(configMAX_PRIORITIES-1),
    
} FsmPrio_e;/* 越大优先级越高 */


/* -------------状态机初始化函数声明区--------------- */

void Led_StateM_Init(void);

/* -------------状态机句柄声明区--------------- */

/* 状态机外部声明 */
extern StateMBase_t* const StateM_Led;

#endif