#include "StateM.h"
#include "hfsm.h"
#include "hfsm_errcode.h"
#include "systick.h"

#define STACK_SIZE_MC 1000
#define MC_TASKNAME "stateM_MC"
#define MC_EVENT_QUEUE_LEN 50/* 事件队列长度 */


/* 用户层定义状态机 */
typedef struct {
    /* 继承基类 框架统一管理: */
        StateMBase_t baseSM;
    
    /* 用户自定义数据: */
        int test1;
        int test2;
} StateM_MC_t;


/* 静态变量声明 */
static StateM_MC_t sm_mc;/* 内部使用 */
StateMBase_t* const StateM_MC=&(sm_mc.baseSM);/* 外部使用，用于状态机之间事件传递 */

/* 静态函数声明 */
static void MC_stateM_Task(void *pvParameters);
static void MC_stateM_off_state_enterfunc(void);
static void MC_stateM_off_state_exit(void);
static void MC_stateM_off_state_on_evt(Event_t* event);
static void MC_stateM_on_state_enter(void);
static void MC_stateM_on_state_exit(void);
static void MC_stateM_on_state_off_evt(Event_t* event);

/* 静态状态声明 */
static State_t MC_stateM_root_state;
static State_t MC_stateM_off_state;
static State_t MC_stateM_on_state;


/* 根状态，该状态机内所有状态的祖先 */
static State_t MC_stateM_root_state = 
{
    .parentState = NULL,
    .entryState = &MC_stateM_off_state,
    .enterfunc = NULL,
    .exitfunc = NULL,
    .numTransitions = 0,
    .transArray = (Transition_t[]){
        { EVENT_START, NULL, &MC_stateM_off_state, NULL,NULL,NULL}
     },
};

/* led off */
 static State_t MC_stateM_init_state = 
 {
     .parentState = &MC_stateM_root_state,
     .entryState = NULL,
     .enterfunc = MC_stateM_off_state_enterfunc,
     .exitfunc = MC_stateM_off_state_exit,
     .numTransitions = 1,
     .transArray = (Transition_t[]){
        { EVENT_ON, MC_stateM_off_state_on_evt, &MC_stateM_on_state, NULL,NULL,NULL}
     },
 };

 /* led on */
 static State_t MC_stateM_on_state = 
 {
     .parentState = &MC_stateM_root_state,
     .entryState = NULL,
     .enterfunc = MC_stateM_on_state_enter,
     .exitfunc = MC_stateM_on_state_exit,
     .numTransitions = 1,
     .transArray = (Transition_t[]){
        { EVENT_OFF, MC_stateM_on_state_off_evt, &MC_stateM_off_state, NULL,NULL,NULL}
     },
 };



void Led_StateM_Init(void)
{
    StateM_Config_t sm_led_cig;


    /* 根状态 */
    sm_led_cig.rootState=&MC_stateM_root_state;

    /* 队列配置 */
    sm_led_cig.queueSize=10;/* 队列可容纳的事件个数 */
    sm_led_cig.eventQueueStorage=NULL;/* 静态事件队列 */
    sm_led_cig.eventQueueBuffer=NULL;

    /* Task配置 */
    sm_led_cig.taskFunc=MC_stateM_Task;
    sm_led_cig.sateMName=LED_TASKNAME;
    sm_led_cig.taskFunc=MC_stateM_Task;
    sm_led_cig.stackDepth=STACK_SIZE_16KB;/* 单位为字，32位处理器即 100*4字节 */
    sm_led_cig.priority=PRIO_SM_LED;

    HFSMErrCode_e errcode=hfsm_stateM_start(&sm_led.baseSM, &sm_led_cig);
    if(errcode!=HFSM_ERR_OK)
    {
        log_i("led stateM hfsm_stateM_start error:%d\n",errcode);
    }
}


/* 状态机任务主函数 */
void MC_stateM_Task(void *pvParameters) 
{
    log_i("enter MC_stateM_Task");
    StateMBase_t *fsm = (StateMBase_t*)pvParameters;
    Event_t* event;
    HFSMErrCode_e errcode;

    
    sm_led.baseSM.currState->enterfunc();/* 执行初始状态的进入动作 */
   

    while (1) 
    {
        // 阻塞等待事件
        log_i("4 Available queue spaces:%d",QUEUE_SPACES_AVAILABLE(fsm->eventQueue));
        if (xQueueReceive(fsm->eventQueue,&event, portMAX_DELAY) == pdPASS) 
        {
            log_i("5 Available queue spaces:%d",QUEUE_SPACES_AVAILABLE(fsm->eventQueue));
            log_i("queue recv evt:%d\n",event->eventType);
            errcode=hfsm_event_handle(fsm,event); // 处理事件
            if(errcode!=HFSM_ERR_OK)
            {
                log_i("led stateM hfsm_event_handle error:%d\n",errcode);
            }
            /* 释放事件内存 */
            errcode=hfsm_event_free(event);
            if(errcode!=HFSM_ERR_OK)
            {
                log_i("led stateM hfsm_event_free error:%d\n",errcode);
            }
        }
    }
}


/* off */
void MC_stateM_off_state_enterfunc(void)
{
     log_i("led off enter\n");
      /* 延时 */
      vTaskDelay(pdMS_TO_TICKS(1000));
    //  delay_1ms(1000);


     

      testEvt_1* evt=(testEvt_1*)hfsm_event_new(sizeof(testEvt_1));
      if(evt!=NULL)
      {
        evt->baseEvent.eventType=EVENT_ON;
        evt->test1=1;
      }

      log_i("currstate:off,post to LED,evt:%d\n",evt->baseEvent.eventType);
      HFSMErrCode_e ret=hfsm_event_post(StateM_Led,(Event_t*)evt);
      if(ret!=HFSM_ERR_OK)
      {
        log_i("led stateM post event error:%d\n",ret);
      }
}


void MC_stateM_off_state_exit(void)
{

    log_i("test1 Available queue spaces:%d",QUEUE_SPACES_AVAILABLE(sm_led.baseSM.eventQueue));
    printf("led off exit\n");
}


void MC_stateM_off_state_on_evt(Event_t* event)
{
    testEvt_1* evt=(testEvt_1*)event;
    sm_led.test1=evt->test1;


    printf("currstate:off,evt:%d\n",event->eventType);

}

/* on  */
void MC_stateM_on_state_enter(void)
{  
    /* 单位为字 */
    UBaseType_t highWaterMark = uxTaskGetStackHighWaterMark(NULL);
    log_i("highWaterMark:%d",highWaterMark);
if(highWaterMark < 100) { // 设置安全阈值
    // 堆栈不足处理
}

    // log_i("test3 Available queue spaces:%d",QUEUE_SPACES_AVAILABLE(sm_led.baseSM.eventQueue));
    // printf("led on enter\n");
    /* 延时 */
    // vTaskDelay(pdMS_TO_TICKS(1000));
    // delay_1ms(1000);
    log_i("test5 Available queue spaces:%d",QUEUE_SPACES_AVAILABLE(sm_led.baseSM.eventQueue));
    testEvt_2* evt=(testEvt_2*)hfsm_event_new(sizeof(testEvt_2));
    if(evt!=NULL)
    {
      evt->baseEvent.eventType=EVENT_OFF;
      evt->test2=2;
    }
    log_i("test4 Available queue spaces:%d",QUEUE_SPACES_AVAILABLE(sm_led.baseSM.eventQueue));
    // log_i("currstate:on,post to LED,evt:%d\n",evt->baseEvent.eventType);


    HFSMErrCode_e ret=hfsm_event_post(StateM_Led,(Event_t*)evt);
    if(ret!=HFSM_ERR_OK)
    {
      log_i("led stateM post event error:%d\n",ret);
    }

}


void MC_stateM_on_state_exit(void)
{
    printf("led on exit\n");
}


void MC_stateM_on_state_off_evt(Event_t* event)
{
   
    testEvt_2* evt=(testEvt_2*)event;
    sm_led.test2=evt->test2;

    printf("currstate:on,evt:%d\n",event->eventType);
}