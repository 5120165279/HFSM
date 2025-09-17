#include "hfsm.h"
#include "elog.h"


#define MAX_DEPTH_LIMIT 5 /* 状态嵌套最大层数限制 */
#define BITMAP_SIZE(numBlocks) ((numBlocks + 7) / 8)/* 计算位图所需字节数 */
#define SET_BIT(bitmap, idx)   (bitmap[(idx)/8] |=  (1 << ((idx)%8)))/* 设置比特位为1（占用） */
#define CLR_BIT(bitmap, idx)   (bitmap[(idx)/8] &= ~(1 << ((idx)%8)))/* 清除比特位为0（空闲） */
#define CHECK_BIT(bitmap, idx)  (bitmap[(idx)/8] &  (1 << ((idx)%8)))/* 检查比特位是否为1  false:未分配   成功：非零*/

/* 三级内存池 */
EventPollHandle_t smallpoll_handle={.isInit=false};
EventPollHandle_t mediumpoll_handle={.isInit=false};
EventPollHandle_t largepoll_handle={.isInit=false};

/* 静态函数声明 */
static void hfsm_oneshot_timercb(TimerHandle_t xTimer);
static void *hfsm_eventpool_alloc(EventPollHandle_t *pool_handle,uint32_t* poolIndex);/* 从指定内存池分配一个block的内存 */
static State_t* hfsm_find_lowest_common_ancestor(State_t* currState, State_t* targetState);/* 查找两个状态的最低共同祖先(LCA) */
static State_t* hfsm_process_entrystate_chain(State_t* targetState, HFSMErrCode_e* err_code);/* 进入状态链 */
static HFSMErrCode_e hfsm_get_transition(StateMBase_t* fsm, Event_t* event,Transition_t* triggerTrans);/* 获取触发事件对应的转移链（transition） */
static EventPollHandle_t *hfsm_get_eventpollhandle(size_t eventsize,EventPollType_t* pollId);/* 根据事件大小判断所属内存池 */



/**
 * @brief 状态机初始化
 * @param[out] fsm  状态机指针
 * @param[in] fsm_cfig  状态机配置信息
 * @return HFSMErrCode_e 错误码
 */
HFSMErrCode_e hfsm_stateM_start(StateMBase_t* fsm,StateM_Config_t* fsm_cfig) 
{

    if((fsm==NULL)||(fsm_cfig==NULL)||(fsm_cfig->rootState->entryState==NULL))
    {
        return HFSM_ERR_PARAM_ILLEGAL;
    }

    /* 队列长度 */
    fsm->queueSize = fsm_cfig->queueSize;

     /* 创建事件队列 */
    fsm->eventQueue = xQueueCreate(fsm_cfig->queueSize,sizeof(Event_t*));
    if(fsm->eventQueue==NULL)
    {
        
        return HFSM_ERR_QUEUE_NULL;
    }


    /* 执行root的进入函数，一般用于初始化变量 */
    fsm_cfig->rootState->enterfunc();

    
    /* 当前状态 */
    fsm->currState = fsm_cfig->rootState->entryState;

    /* 开启任务 */
    BaseType_t ret=xTaskCreate(
        fsm_cfig->taskFunc,       // 任务函数
        fsm_cfig->sateMName,              // 任务名称
        fsm_cfig->stackDepth,            // 栈深度
        (void*)fsm,            // 参数
        fsm_cfig->priority,              // 优先级
        &fsm->taskHandle       // 任务句柄
    );

    if (ret != pdPASS) 
    {
       
        return HFSM_ERR_TASK_CREATE_FAIL;
    }

    

    return HFSM_ERR_OK;
}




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
HFSMErrCode_e hfsm_event_handle(StateMBase_t* fsm, Event_t* event)
{
    if((fsm==NULL)||(event==NULL))
    {
        return HFSM_ERR_PARAM_ILLEGAL;
    }

   if ( fsm->currState==NULL )
   {
      return HFSM_ERR_CURRSTATE_NULL;
   }

   HFSMErrCode_e errcode=HFSM_ERR_OK;
   Transition_t triggerTrans;

   /* 获取转移链 */
   errcode=hfsm_get_transition(fsm,event,&triggerTrans);
   if(errcode!=HFSM_ERR_OK)
   {
      return errcode;
   }


  /* 处理转移链（递归处理分支） 目的：1.执行各个转移分支的动作  2.确定targetState*/
  State_t* targetState = NULL;
  Transition_t* currentTrans = &triggerTrans;/* 定位到触发的trans */

  while(currentTrans != NULL)
  {
       /* 执行转移动作（如果有）(转移动作是必须执行的，和转移分支无关) */
      if(currentTrans->transAction != NULL)
      {
          currentTrans->transAction(event);/* 用户定义的转移动作 */
      }

       /* 是否有转移分支 */
      if(currentTrans->guardFunc != NULL)
      {
          if(currentTrans->guardFunc()==true)
          {
              currentTrans = currentTrans->trueTrans;/* 将trans转移到trueTrans */
          }
          else
          {
              currentTrans = currentTrans->falseTrans;
          }
      }
      else
      {
          // 没有分支，使用targetState
          targetState = currentTrans->targetState;
          break;
      }
  }

   // 3. 如果没有目标状态，则无需改变fsm，不涉及状态迁移的处理
   if(targetState == NULL)
   {
       return HFSM_ERR_OK;
   }



   /* 状态迁移exntry链和exit链的处理 */
   State_t* currState = fsm->currState;

   State_t* lca = NULL;

  /* 找到当前状态和目标状态的最低共同祖先(LCA) */
  if(currState == targetState)
  {
    /* 即使当前状态和目标状态相同，也执行退出和进入动作 */
    lca = currState->parentState;
  
  }else
  {
    lca = hfsm_find_lowest_common_ancestor(currState, targetState);
    if(lca == NULL) 
    {
     return HFSM_ERR_LCA_NULL;
    }

  }

  /* TODO:嵌套层数限制 */
  /* 当前状态退出路径执行，由当前状态到祖先状态，逐级退出 */
  State_t* exitState = currState;
  while (exitState != lca && exitState != NULL)
 {
    if (exitState->exitfunc != NULL) 
    {
        exitState->exitfunc();
    }
    exitState = exitState->parentState;
 }



  /* 目标状态进入路径执行 */
  State_t* enterPath[MAX_DEPTH_LIMIT]; // 假设最大深度为MAX_DEPTH_LIMIT
  int enterDepth = 0;
  State_t* enterState = targetState;

  while (enterState != lca && enterState != NULL && enterDepth < MAX_DEPTH_LIMIT) 
  {
    enterPath[enterDepth++] = enterState;/* 0-(MAX_DEPTH_LIMIT-1) ,最后一次多加了一次，所以后面要减1*/
    enterState = enterState->parentState;
  }

 // 按从LCA到目标状态的顺序执行进入动作
for (int i = enterDepth - 1; i >= 0; i--) 
{
    if (enterPath[i]->enterfunc != NULL) 
    {
        enterPath[i]->enterfunc();
    }
}

/* 处理目标状态的 entryState 链 */
State_t* finalState = hfsm_process_entrystate_chain(targetState,&errcode);
if(errcode!=HFSM_ERR_OK)
{
    return errcode;
}

/* 更新当前状态 */
if(finalState!=NULL)
{
    fsm->currState = finalState;
}


return HFSM_ERR_OK;
}


/**
 * @brief 获取触发事件对应的转移链（transition）
 * @note 每个状态都有对应的转移链数组，事件是转移的属性，所以需要从当前状态开始向上查找匹配的事件对应的转移链。
 * @param[in] fsm  状态机指针
 * @param[in] event  事件指针
 * @param[out] triggerTrans  转移链指针
 * @return HFSMErrCode_e 错误码
 */
HFSMErrCode_e hfsm_get_transition(StateMBase_t* fsm, Event_t* event,Transition_t* triggerTrans)
{
    if ((fsm == NULL) ||( event == NULL))
    {
        return HFSM_ERR_PARAM_ILLEGAL;
    }

    size_t i;
    State_t *temp_currState = fsm->currState;

    while(temp_currState!=NULL)
    {
        /* 状态机内当前状态的trans数量 */
        for ( i = 0; i < temp_currState->numTransitions; i++ )
        {

            if(temp_currState->transArray[i].trigger_eventType==event->eventType)
            {

                *triggerTrans=(temp_currState->transArray[i]);
                return HFSM_ERR_OK;
            }
        }
        temp_currState=temp_currState->parentState;
    }

    /* 没有对应的事件 */
    return HFSM_ERR_TRANSITION_NULL;
}





/**
 * @brief 查找两个状态的最低共同祖先(LCA)
 * @param[in] currState  当前状态指针
 * @param[in] targetState  目标状态指针
 * @return 共同祖先状态指针，如果没有找到返回NULL
 */
State_t* hfsm_find_lowest_common_ancestor(State_t* currState, State_t* targetState)
{
    if (currState == NULL || targetState == NULL)
    {
        return NULL;
    }

     /* 计算两个状态的深度 */
    int currstate_depth = 0, targetstate_depth = 0;
    State_t* temp;
    
    for (temp = currState; temp != NULL; temp = temp->parentState) 
    {
        currstate_depth++;
    }
    
    for (temp = targetState; temp != NULL; temp = temp->parentState) 
    {
        targetstate_depth++;
    }

    /* 将较深的状态上移到与较浅状态相同的深度 */
    while (currstate_depth > targetstate_depth) 
    {
        currState = currState->parentState;
        currstate_depth--;
    }
    
    while (targetstate_depth > currstate_depth) {
        targetState = targetState->parentState;
        targetstate_depth--;
    }

    /* 现在两个状态在同一深度，同时向上查找共同祖先  当两个状态相等时，说明此时是共同祖先*/
    while (currState != targetState && currState != NULL && targetState != NULL) 
    {
        currState = currState->parentState;
        targetState = targetState->parentState;
    }

    return (currState == targetState) ? currState : NULL;
}



/**
 * @brief 目标状态的 entryState 链
 * @param[in] targetState  目标状态
 * @param[out] err_code  错误码
 * @return 进入的最后一个状态，如果有错误则返回NULL.
 */
State_t* hfsm_process_entrystate_chain(State_t* targetState, HFSMErrCode_e* err_code) 
{
    if (targetState == NULL) 
    {
        if (err_code) *err_code = HFSM_ERR_PARAM_ILLEGAL;
        return NULL;
    }

    State_t* temp_state = targetState;
    uint8_t depth = 0;

    while (temp_state->entryState != NULL) 
    {
        temp_state = temp_state->entryState;
        depth++;

        if (depth > MAX_DEPTH_LIMIT) 
        {
            if (err_code) *err_code = HFSM_ERR_DEPTH_TOO_LARGE;
            return temp_state; // 返回当前已进入的状态
        }

        if (temp_state->enterfunc != NULL) 
        {
            temp_state->enterfunc();
        }
    }

    if (err_code) *err_code = HFSM_ERR_OK;
    return temp_state;
}

/**
 * @brief 时间内存池初始化
 * @param[in] memory  用户传入的静态内存
 * @param[in] blockSize  每个block的大小
 * @param[in] numBlocks  block数量
 * @param[in] poolType  内存池类型
 * @return HFSMErrCode_e 错误码
 */
HFSMErrCode_e hfsm_evtmempool_init(void *memory,size_t blockSize,size_t numBlocks,EventPollType_t poolType) 
{


    EventPollHandle_t *pool = NULL;

    switch (poolType) {
        case EVENTPOOL_TYPE_SMALL:
            pool = &smallpoll_handle;
            break;
        case EVENTPOOL_TYPE_MEDIUM:
            pool = &mediumpoll_handle;
            break;
        case EVENTPOOL_TYPE_LARGE:
            pool = &largepoll_handle;
            break;
        default:
            return HFSM_ERR_POLLTYPE_NULL ; // 无效的池类型
    }

    pool->isInit = true;
    pool->pool = memory;
    pool->blockSize = blockSize;
    pool->numBlocks = numBlocks;
    pool->mutex = xSemaphoreCreateMutex();
    if(pool->mutex == NULL) 
    {
        return HFSM_ERR_MUTEX_NULL;  // 添加适当的错误码
    }
    
    // 动态分配位图（自动计算大小）
    pool->isUsed = (uint8_t *)pvPortMalloc(BITMAP_SIZE(numBlocks));
    memset(pool->isUsed, 0, BITMAP_SIZE(numBlocks)); // 初始化为全0
}




/**
 * @brief 从指定内存池分配一个block的内存
 * @param[in] pool_handle  内存池句柄
 * @param[out] poolIndex  分配的block索引号
 * @return 成功：返回分配的block内存 错误：NULL
 */
void *hfsm_eventpool_alloc(EventPollHandle_t *pool_handle,uint32_t* poolIndex) 
{
    if (xSemaphoreTake(pool_handle->mutex,portMAX_DELAY) != pdTRUE)
    {
        return NULL;
    }
    
    void *blockmem = NULL;

    for (uint32_t i = 0; i < pool_handle->numBlocks; i++) 
    {
        /* 检查此块是否已被分配，若没分配则将其分配出去 */
        if (CHECK_BIT(pool_handle->isUsed, i)==false) 
        {
            SET_BIT(pool_handle->isUsed, i);
            (*poolIndex) = i;
            blockmem = (uint8_t*)pool_handle->pool + (i * pool_handle->blockSize);/* 起始位置+字节偏移量 */
            memset(blockmem, 0, pool_handle->blockSize);
            break;
        }
    }
    xSemaphoreGive(pool_handle->mutex);
    return (void *)blockmem;/* 若没找到空block则返回初值NULL */
}


/**
 * @brief 从指定内存池分配一个block的内存
 * @param[in] eventsize  需要分配的事件大小
 * @return 成功：返回分配的block内存 错误：NULL
 */
void *hfsm_event_new(size_t eventsize) 
{

    EventPollType_t pollId=EVENTPOOL_TYPE_NONE;
    uint32_t poolIndex=0;


    EventPollHandle_t* pool_handle = hfsm_get_eventpollhandle(eventsize,&pollId);
    if(pool_handle==NULL)
    {
        /* 无匹配的内存池 */
        return NULL;
    }

    Event_t*base_event=(Event_t*)hfsm_eventpool_alloc(pool_handle,&poolIndex);
    if(base_event==NULL)
    {
        /* 内存分配失败 */
        return NULL;
    }

    /* 内存池ID和索引由框架分配，用户无需关心,只读字段（仅框架有权操作）*/
    *(EventPollType_t *)&base_event->pollId=pollId;
    *(uint32_t *)&base_event->poolIndex=poolIndex;

    return (void*)base_event;

}


/**
 * @brief 根据事件大小判断所属内存池

 * @param[in] eventsize  需要分配的事件大小
 * @param[out] pollId  事件内存池ID（小、中、大）
 * @return 成功：返回所属内存池句柄 错误：NULL
 */
EventPollHandle_t *hfsm_get_eventpollhandle(size_t eventsize,EventPollType_t* pollId) 
{

     // 按小→中→大顺序尝试分配
    if ((eventsize <= smallpoll_handle.blockSize)&&(smallpoll_handle.isInit==true)) 
    {
        (*pollId)=EVENTPOOL_TYPE_SMALL;
        return (&smallpoll_handle);
    }

    if ((eventsize <= mediumpoll_handle.blockSize)&&(mediumpoll_handle.isInit==true)) 
    {
        (*pollId)=EVENTPOOL_TYPE_MEDIUM;
        return (&mediumpoll_handle);
    }

    if ((eventsize <= largepoll_handle.blockSize)&&(largepoll_handle.isInit==true)) 
    {
        (*pollId)=EVENTPOOL_TYPE_LARGE;
        return (&largepoll_handle);
    }

    return NULL; // 无匹配的内存池

}



/**
 * @brief 发送事件到状态机队列
 * @param[in] fsm 目标状态机
 * @param[in] event 事件指针
 * @return HFSMErrCode_e 错误码
 */
HFSMErrCode_e hfsm_event_post(StateMBase_t* const fsm, Event_t* event) 
{
    if ((fsm == NULL) || (event == NULL)|| (fsm->eventQueue == NULL)) 
    {
        return HFSM_ERR_PARAM_ILLEGAL;
    }

    // 发送事件指针到队列   非阻塞发送：0
    log_i("2 Available queue spaces:%d",QUEUE_SPACES_AVAILABLE(fsm->eventQueue));
    BaseType_t ret = xQueueSendToBack(fsm->eventQueue, &event, 0);
    if (ret != pdPASS) 
    {
        return HFSM_ERR_EVENTSEND_FAIL;
    } 
    log_i("3 Available queue spaces:%d",QUEUE_SPACES_AVAILABLE(fsm->eventQueue));
    return HFSM_ERR_OK;
}



/**
 * @brief 释放事件内存块到所属内存池
 * @param[in] event 要释放的事件指针
 * @return HFSMErrCode_e 错误码
 */
HFSMErrCode_e hfsm_event_free(Event_t *event) 
{
    if (event == NULL) 
    {
        return HFSM_ERR_PARAM_ILLEGAL;
    }

    // 1. 获取事件的内存池信息

    EventPollType_t pollId = event->pollId;
    uint32_t poolIndex = event->poolIndex;

    // 2. 根据 pollId 获取对应的内存池句柄
    EventPollHandle_t *pool_handle = NULL;
    switch (pollId) {
        case EVENTPOOL_TYPE_SMALL:
            pool_handle = &smallpoll_handle;
            break;
        case EVENTPOOL_TYPE_MEDIUM:
            pool_handle = &mediumpoll_handle;
            break;
        case EVENTPOOL_TYPE_LARGE:
            pool_handle = &largepoll_handle;
            break;
        case EVENTPOOL_TYPE_NOTUSE:
            return HFSM_ERR_OK;
        default:
            return HFSM_ERR_PARAM_ILLEGAL; // 无效的 pollId
    }

    // 3. 检查内存池是否初始化
    if ((pool_handle == NULL) || (pool_handle->isInit==false)) 
    {
        return HFSM_ERR_EVENTPOOL_NOTINIT;
    }

    // 4. 加锁保护
    if (xSemaphoreTake(pool_handle->mutex, portMAX_DELAY) != pdTRUE)
    {
        return HFSM_ERR_EVENTMUTEX_FAIL;
    }

    // 5. 验证 poolIndex 是否有效
    if (poolIndex >= pool_handle->numBlocks) 
    {
        xSemaphoreGive(pool_handle->mutex);
        return HFSM_ERR_POOLINDEX_ILLEGAL;
    }

    // 6. 检查该块是否已被分配（避免重复释放）
    if (CHECK_BIT(pool_handle->isUsed, poolIndex)==false) 
    {
        xSemaphoreGive(pool_handle->mutex);
        return HFSM_ERR_BLOCK_NOTUSED; // 该块未被分配，可能是重复释放
    }

    // 7. 释放内存块（标记为未使用）
    CLR_BIT(pool_handle->isUsed, poolIndex);

    // 8. 释放锁
    xSemaphoreGive(pool_handle->mutex);

    return HFSM_ERR_OK;
}



/**
 * @brief 定时器回调
 * @param[in] xTimer 传入的状态机指针
 * @return void
 */
void hfsm_oneshot_timercb(TimerHandle_t xTimer) 
{

    TimerEvt_t* timer = (TimerEvt_t*)pvTimerGetTimerID(xTimer);
    if(timer==NULL)
    {
        return;
    }


    /* 不内存池分配 */
    *(EventPollType_t *)&timer->base_evt.pollId=EVENTPOOL_TYPE_NOTUSE;


    HFSMErrCode_e ret=hfsm_event_post(timer->target_fsm, &(timer->base_evt));
    if (ret!=HFSM_ERR_OK)
    {
        log_i("hfsm_oneshot_timercb error:%d",ret);
    }
    return;
    
} 


/**
 * @brief 初始化定时器
 * @param[in] xTimer 传入的定时器指针
 * @return HFSMErrCode_e 错误码
 */
HFSMErrCode_e hfsm_timer_init(TimerEvt_t* const timer) 
{
    if((timer->target_fsm==NULL)||(timer==NULL))
    {
        return HFSM_ERR_PARAM_ILLEGAL;
    }

    /* 定时器 */
    timer->timerhandle = xTimerCreate("TIMER", pdMS_TO_TICKS(1000), pdFALSE, (void*)timer, hfsm_oneshot_timercb);
    if(timer->timerhandle==NULL)
    {
        return HFSM_ERR_CREATIMER_FAIL;
    }
    return HFSM_ERR_OK;
}

/**
 * @brief 初始化定时器，对于单个定时器而言，其是顺序执行的，新的start定时器会停止之前的定时器，重新计时.若想实现复杂定时器功能，用户可自行新建定时器执行
 * @param[in] xTimer 传入的定时器指针
 * @param[in] timeout_ms 定时器时长 单位：ms
 * @return HFSMErrCode_e 错误码
 */
HFSMErrCode_e hfsm_timer_start(TimerEvt_t* const timer, uint32_t timeout_ms) 
{
    if ((timer == NULL) || (timer->timerhandle == NULL))
    {
        return HFSM_ERR_PARAM_ILLEGAL;
    }


    xTimerStop(timer->timerhandle, 0);
    if (xTimerChangePeriod(timer->timerhandle, pdMS_TO_TICKS(timeout_ms), 0) != pdPASS) 
    {
        return HFSM_ERR_CHANGETIMER_FAIL;
    }

    if(xTimerStart(timer->timerhandle, 0)!=pdPASS)
    {
        return HFSM_ERR_STARTTIMER_FAIL;
    }

    return HFSM_ERR_OK;
}


