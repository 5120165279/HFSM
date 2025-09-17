/*********************************************************************
* @file HFSM.h
* @brief 有限层次状态机(Hierarchical Finite State Machine)的头文件

* @author Patar.Feng@quectel.com
* @date 2025-06-22
*
* @copyright Copyright (c) 2023 Quectel Wireless Solution, Co., Ltd.
* All Rights Reserved. Quectel Wireless Solution Proprietary and Confidential.
*
* @par EDIT HISTORY FOR MODULE

**********************************************************************/

#ifndef __HFSM_H
#define __HFSM_H
#include <stdbool.h>
#include "FreeRTOS.h"
#include "queue.h"     
#include "semphr.h"
#include "hfsm_errcode.h"
#include "task.h"
#include "timers.h"



#define StateM_EventQueue_t QueueHandle_t
#define StateM_TaskHandle_t TaskHandle_t
#define StateM_StaticQueue_t StaticQueue_t
#define QUEUE_SPACES_AVAILABLE(queue) uxQueueSpacesAvailable(queue)
typedef struct Transition_t Transition_t;
typedef struct State_t State_t;


/* 事件内存池类型  */
typedef enum {
    EVENTPOOL_TYPE_SMALL,  // 小事件池（SmallEventBlock）
    EVENTPOOL_TYPE_MEDIUM,  // 中等事件池（MediumEventBlock）
    EVENTPOOL_TYPE_LARGE,  // 大事件池（LargeEventBlock）
    EVENTPOOL_TYPE_NOTUSE,  //不从内存池分配事件 
    EVENTPOOL_TYPE_NONE  // 无类型
} EventPollType_t;

/* 事件 */
typedef struct {
	uint32_t eventType;/* 事件类型,由用户定义*/
    const EventPollType_t pollId;/* 事件内存池类型，用于从对应的事件内存池中分配和释放事件 框架自动设置，用户只读*/
    const uint32_t poolIndex;/* 事件内存池索引，用于从对应的事件内存池中分配和释放事件 框架自动设置，用户只读*/
} Event_t;


/* 事件池句柄 */
typedef struct {
    bool isInit;              // 初始化标志 false：未初始化 true：已初始化
    void *pool;               // 内存池起始地址（void*泛型指针）
    uint8_t *isUsed;          // 块占用标记数组 位图（每个比特表示一个块的状态）
    size_t blockSize;         // 每个块的实际大小
    size_t numBlocks;         // 总块数
    EventPollType_t poolType;      // 池类型标识
    SemaphoreHandle_t mutex;  // 互斥锁
} EventPollHandle_t;


/* 状态 */
struct State_t{
	State_t * parentState;/* 父状态 */
    State_t* entryState;  /* 指向作为入口状态的子状态，如果没有则为NULL */
    void (*enterfunc)(void);/* 进入动作 */
	void (*exitfunc)(void);/* 退出动作 */
    size_t numTransitions;/* 状态转移数量 */
    Transition_t* transArray;/* 指向状态迁移的数组 */
} ;


/* 状态迁移 */
struct Transition_t{
	uint32_t trigger_eventType;/* 触发事件类型,即什么事件触发该状态迁移 */
    void (*transAction)(Event_t* event);/* 状态迁移的动作 */
    State_t* targetState;/* 状态迁移的目的地.有分支优先走分支，没分支则考虑targetState*/
    bool ( *guardFunc )(void );/* 分支判断函数，返回true:HFSM会跳转到trueTrans  返回false:跳转falseTrans.  无分支则为NULL  */
    Transition_t* trueTrans;/*状态迁移分支  无分支则为NULL*/
    Transition_t* falseTrans;/*状态迁移分支*/
} ;


/* 状态机基类 */
typedef struct {
	State_t * currState;/* 指向状态机内当前的状态 */
    StateM_EventQueue_t  eventQueue; /* 事件队列  */
    UBaseType_t  queueSize;       /* 事件队列容量 */
    StateM_TaskHandle_t taskHandle;     /* 状态机句柄 */
} StateMBase_t;


/* 状态机配置 */
typedef struct {
    State_t* rootState;/* 状态机初始状态 */
    UBaseType_t  queueSize;       /* 事件队列大小 */
    uint8_t* eventQueueStorage;/* 事件队列静态存储空间 */
    StateM_StaticQueue_t* eventQueueBuffer;/* 队列控制块 */
    void (* taskFunc)( void * arg );/* 状态机任务函数 */
    char * sateMName;/* 状态机名称 */
    uint32_t stackDepth;/* 状态机栈大小 */
    unsigned long priority;/* 状态机优先级 */
} StateM_Config_t;


/* 定时器 */
typedef struct {
    Event_t base_evt;/* 继承基类，事件队列需要 */
    StateMBase_t *target_fsm;/* 状态机指针,该定时器将要抛事件的对象,通常是本状态机 */
    TimerHandle_t timerhandle;/* 定时器句柄 */
} TimerEvt_t;


/**
 * @brief 状态机初始化
 * @param[out] fsm  状态机指针
 * @param[in] fsm_cfig  状态机配置信息
 * @return HFSMErrCode_e 错误码
 */
HFSMErrCode_e hfsm_stateM_start(StateMBase_t* fsm,StateM_Config_t* fsm_cfig);

/**
 * @brief 事件处理函数
 * @note 事件处理主要分为三部分
 * % 1.转移链的处理
 *   2.状态迁移exntry链和exit链的处理
 *   3.目标状态的子exntry状态链处理
 * @param[out] fsm  状态机指针
 * @param[in] event  事件指针
 * @return HFSMErrCode_e 错误码
 */
HFSMErrCode_e hfsm_event_handle(StateMBase_t* fsm, Event_t* event);

/**
 * @brief 时间内存池初始化
 * @param[in] memory  用户传入的静态内存
 * @param[in] blockSize  每个block的大小
 * @param[in] numBlocks  block数量
 * @param[in] poolType  内存池类型
 * @return HFSMErrCode_e 错误码
 */
HFSMErrCode_e hfsm_evtmempool_init(void *memory,size_t blockSize,size_t numBlocks,EventPollType_t poolType);

/**
 * @brief 从指定内存池分配一个block的内存
 * @param[in] eventsize  需要分配的事件大小
 * @return 成功：返回分配的block内存 错误：NULL
 */
void *hfsm_event_new(size_t eventsize);

/**
 * @brief 发送事件到状态机队列
 * @param[in] fsm 目标状态机
 * @param[in] event 事件指针
 * @return HFSMErrCode_e 错误码
 */
HFSMErrCode_e hfsm_event_post(StateMBase_t* const fsm, Event_t* event);

/**
 * @brief 释放事件内存块到所属内存池
 * @param[in] event 要释放的事件指针
 * @return HFSMErrCode_e 错误码
 */
HFSMErrCode_e hfsm_event_free(Event_t *event);

/**
 * @brief 初始化定时器
 * @param[in] xTimer 传入的定时器指针
 * @return HFSMErrCode_e 错误码
 */
HFSMErrCode_e hfsm_timer_init(TimerEvt_t* const timer);

/**
 * @brief 初始化定时器，
 * 对于单个定时器而言，其是顺序执行的，新的start定时器会停止之前的定时器，重新计时.
 * 若想实现复杂定时器功能，用户可自行新建定时器执行
 * @param[in] xTimer 传入的定时器指针
 * @param[in] timeout_ms 定时器时长 单位：ms
 * @return HFSMErrCode_e 错误码
 */
HFSMErrCode_e hfsm_timer_start(TimerEvt_t* const timer, uint32_t timeout_ms);

#endif


