#ifndef __HFSMERRCODE_H
#define __HFSMERRCODE_H

typedef enum {
	HFSM_ERR_BASE = -200,
    HFSM_ERR_PARAM_ILLEGAL,/* 参数非法 */
	HFSM_ERR_QUEUE_NULL,/* 事件队列申请失败 */
	HFSM_ERR_TASK_CREATE_FAIL,/* 任务创建失败 */
	HFSM_ERR_CURRSTATE_NULL,/* 当前状态为空 */
	HFSM_ERR_TRANSITION_NULL,/* 找不到事件匹配的Trans*/
	HFSM_ERR_DEPTH_TOO_LARGE,/* 超过最大嵌套层数限制 */
	HFSM_ERR_LCA_NULL,/* 状态迁移没有共同祖先 */
	HFSM_ERR_POLLTYPE_NULL,/* 无效的事件池类型 */
	HFSM_ERR_EVENTSEND_FAIL,/* 事件发送失败 */
	HFSM_ERR_EVENTPOOL_NOTINIT,/* 内存池未初始化 */
	HFSM_ERR_EVENTMUTEX_FAIL,/* 内存池锁获取失败 */
	HFSM_ERR_POOLINDEX_ILLEGAL,/* 内存池索引非法 */
	HFSM_ERR_BLOCK_NOTUSED,/* 内存块未被分配，无法free */
	HFSM_ERR_MUTEX_NULL,/* 创建锁失败 */
	HFSM_ERR_CHANGETIMER_FAIL,/* 定时器修改周期失败 */
	HFSM_ERR_STARTTIMER_FAIL,/* 定时器修改开启失败 */
	HFSM_ERR_CREATIMER_FAIL,/* 定时器修改开启失败 */
    HFSM_ERR_OK=1,
} HFSMErrCode_e;

#endif