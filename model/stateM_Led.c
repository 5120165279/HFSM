#include "StateM.h"
#include "hfsm.h"
#include "hfsm_errcode.h"
#include "systick.h"


/* 用户状态机 */
typedef struct {
    /* 继承基类 框架统一管理: */
        StateMBase_t baseSM;

    /* 用户自定义数据: */
    TimerEvt_t timer1;
    TimerEvt_t timer2;
        int test1;
        int test2;
        int testplus;
} StateM_Led_t;


#define STACK_SIZE_16KB 1000
#define LED_TASKNAME "stateM_Led"
#define LED_EVENT_QUEUE_LEN 50/* 事件队列长度 */


/* 静态变量声明 */
static StateM_Led_t sm_led;/* 内部使用 */
StateMBase_t* const StateM_Led=&(sm_led.baseSM);/* 外部使用，用于状态机之间事件传递 */

/* 静态函数声明 */
static void ledstaeM_Task(void *pvParameters);
static void ledstaeM_off_state_enterfunc(void);
static void ledstaeM_off_state_exit(void);
static void ledstaeM_off_state_on_evt(Event_t* event);
static void ledstaeM_off_state_timer1_evt(Event_t* event);
static void ledstaeM_on_state_enter(void);
static void ledstaeM_on_state_exit(void);
static void ledstaeM_on_state_off_evt(Event_t* event);
static void ledstaeM_root_state_init(void);
static bool ledstaeM_off_state_timer1_evt_guardfunc(void);
static void event_timer1_true_trans_func(Event_t* event);
static void event_timer1_false_trans_func(Event_t* event);

/* 静态状态声明 */
static State_t ledstaeM_root_state;
static State_t ledstaeM_off_state;
static State_t ledstaeM_on_state;

/* trans声明 */
static Transition_t event_timer1_true_trans;
static Transition_t event_timer1_false_trans;

/* 根状态，该状态机内所有状态的祖先 */
static State_t ledstaeM_root_state = 
{
    .parentState = NULL,
    .entryState = &ledstaeM_off_state,
    .enterfunc = ledstaeM_root_state_init,
    .exitfunc = NULL,
    .numTransitions = 0,
    .transArray = (Transition_t[]){
        { EVENT_START, NULL, &ledstaeM_off_state, NULL,NULL,NULL}
     },
};

/* led off */
 static State_t ledstaeM_off_state = 
 {
     .parentState = &ledstaeM_root_state,
     .entryState = NULL,
     .enterfunc = ledstaeM_off_state_enterfunc,
     .exitfunc = ledstaeM_off_state_exit,
     .numTransitions = 2,
     .transArray = (Transition_t[]){
        { EVENT_ON, ledstaeM_off_state_on_evt, &ledstaeM_on_state, NULL,NULL,NULL},
        { EVENT_TIMER1, ledstaeM_off_state_timer1_evt, NULL, ledstaeM_off_state_timer1_evt_guardfunc,&event_timer1_true_trans,&event_timer1_false_trans}
     },
 };

 /* led on */
 static State_t ledstaeM_on_state = 
 {
     .parentState = &ledstaeM_root_state,
     .entryState = NULL,
     .enterfunc = ledstaeM_on_state_enter,
     .exitfunc = ledstaeM_on_state_exit,
     .numTransitions = 2,
     .transArray = (Transition_t[]){
        { EVENT_OFF, ledstaeM_on_state_off_evt, &ledstaeM_off_state, NULL,NULL,NULL},
        { EVENT_TIMER2, NULL, &ledstaeM_off_state, NULL,NULL,NULL}
     },
 };


 static Transition_t event_timer1_true_trans=
 {
    .trigger_eventType=EVENT_TIMER1,
    .transAction=event_timer1_true_trans_func,
    .targetState=&ledstaeM_on_state,
    .guardFunc=NULL,
 };

 static Transition_t event_timer1_false_trans=
 {
    .trigger_eventType=EVENT_TIMER1,
    .transAction=event_timer1_false_trans_func,
    .targetState=&ledstaeM_off_state,
    .guardFunc=NULL,
 };


 

void Led_StateM_Init(void)
{
    StateM_Config_t sm_led_cig;
    HFSMErrCode_e errcode;


    /* 根状态 */
    sm_led_cig.rootState=&ledstaeM_root_state;

    /* 队列配置 */
    sm_led_cig.queueSize=10;/* 队列可容纳的事件个数 */
    sm_led_cig.eventQueueStorage=NULL;/* 静态事件队列 */
    sm_led_cig.eventQueueBuffer=NULL;

    /* Task配置 */
    sm_led_cig.taskFunc=ledstaeM_Task;
    sm_led_cig.sateMName=LED_TASKNAME;
    sm_led_cig.taskFunc=ledstaeM_Task;
    sm_led_cig.stackDepth=STACK_SIZE_16KB;/* 单位为字，32位处理器即 100*4字节 */
    sm_led_cig.priority=PRIO_SM_LED;

    /* 定时器 */
    sm_led.timer1.target_fsm=&(sm_led.baseSM);/* 指向状态机基类，用于定时器到时后向该状态机发送事件 */
    sm_led.timer2.target_fsm=&(sm_led.baseSM);

    sm_led.timer1.base_evt.eventType=EVENT_TIMER1;/* 定时器到时后向状态机发送的事件类型 */
    sm_led.timer2.base_evt.eventType=EVENT_TIMER2;

    errcode=hfsm_timer_init(&(sm_led.timer1));
    if(errcode!=HFSM_ERR_OK)
    {
        log_i("led stateM hfsm_timer_init error:%d\n",errcode);
        return ;
    }

    errcode=hfsm_timer_init(&(sm_led.timer2));
    if(errcode!=HFSM_ERR_OK)
    {
        log_i("led stateM hfsm_timer_init error:%d\n",errcode);
        return ;
    }



    /* 初始化状态机 */
    errcode=hfsm_stateM_start(&sm_led.baseSM, &sm_led_cig);
    if(errcode!=HFSM_ERR_OK)
    {
        log_i("led stateM hfsm_stateM_start error:%d\n",errcode);
        return ;
    }
}


/* 状态机任务主函数 */
void ledstaeM_Task(void *pvParameters) 
{
    log_i("enter ledstaeM_Task");
    StateMBase_t *fsm = (StateMBase_t*)pvParameters;
    Event_t* event;
    HFSMErrCode_e errcode;

    /* 调度器开启之后，再做执行动作，因为有些执行动作依赖调度器 */
    sm_led.baseSM.currState->enterfunc();/* 执行初始状态的进入动作 */    /* 这里对外可以定义为start状态机 */
   

    while (1) 
    {
        // 阻塞等待事件
        log_i("4 Available queue spaces:%d",QUEUE_SPACES_AVAILABLE(fsm->eventQueue));
        if (xQueueReceive(fsm->eventQueue,&event, portMAX_DELAY) == pdPASS) 
        {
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
void ledstaeM_off_state_enterfunc(void)
{
     log_i("led off enter\n");


     hfsm_timer_start(&(sm_led.timer1), 1000);

#if 0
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
#endif
}


void ledstaeM_off_state_exit(void)
{

    log_i("test1 Available queue spaces:%d",QUEUE_SPACES_AVAILABLE(sm_led.baseSM.eventQueue));
    log_i("led off exit\n");
}


void ledstaeM_off_state_on_evt(Event_t* event)
{
    testEvt_1* evt=(testEvt_1*)event;
    sm_led.test1=evt->test1;


    log_i("currstate:off,evt:%d\n",event->eventType);

}


void ledstaeM_off_state_timer1_evt(Event_t* event)
{
    sm_led.testplus++;

    log_i("timer1 out:%d\n",sm_led.testplus);

}

/* on  */
void ledstaeM_on_state_enter(void)
{  
    log_i("led on enter\n");
    hfsm_timer_start(&(sm_led.timer2), 1000);
    #if 0
    /* 单位为字 */
    UBaseType_t highWaterMark = uxTaskGetStackHighWaterMark(NULL);
    log_i("highWaterMark:%d",highWaterMark);
if(highWaterMark < 100) { // 设置安全阈值
    // 堆栈不足处理
}

    // log_i("test3 Available queue spaces:%d",QUEUE_SPACES_AVAILABLE(sm_led.baseSM.eventQueue));
    // log_i("led on enter\n");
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
#endif
}


void ledstaeM_on_state_exit(void)
{
    log_i("led on exit\n");
}


void ledstaeM_on_state_off_evt(Event_t* event)
{
   
    testEvt_2* evt=(testEvt_2*)event;
    sm_led.test2=evt->test2;

    log_i("currstate:on,evt:%d\n",event->eventType);
}


void ledstaeM_root_state_init(void)
{
    log_i("ledstaeM_root_state_enter\n");

    sm_led.testplus=0;
}


bool ledstaeM_off_state_timer1_evt_guardfunc(void)
{
    log_i("ledstaeM_root_state_enter\n");

    if(sm_led.testplus%2==0)
    {
        return true;
    }else{
        return false;
    }
}

void event_timer1_true_trans_func(Event_t* event)
{

    log_i("event_timer1_true_trans_func:%d\n",sm_led.testplus);

}


void event_timer1_false_trans_func(Event_t* event)
{

    log_i("event_timer1_false_trans_func:%d\n",sm_led.testplus);

}