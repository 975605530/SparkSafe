#ifndef ALERT_LINK_SERVICE_H
#define ALERT_LINK_SERVICE_H

#include "common_def.h"
#include "errcode.h"
#include "protocol.h"

/**
 * @brief 报警单元通信与命令分发服务
 *
 * 报警单元唯一的核心服务。职责：
 *   1. 初始化星闪从设备并等待 Guard 连接
 *   2. 接收 Guard 下发的指令帧
 *   3. 根据命令字分发到对应驱动（tricolored / buzzer / motor）
 *   4. 发送响应（心跳 ACK、状态上报等）
 *
 * 本服务不关心"为什么发这个指令"，只负责"收到指令后怎么做"。
 */

/**
 * @brief 初始化报警服务（初始化所有驱动 + 星闪从设备）
 * @return ERRCODE_SUCC 成功
 */
errcode_t alert_link_service_init(void);

/**
 * @brief 单次服务循环（由 app 层周期性调用）
 *
 * 流程：
 *   1. 等待星闪消息（超时 2 秒）
 *   2. 收到消息 → 解析命令 → 执行 → 必要时回复
 *   3. 超时 → 返回（app 层休眠后再次调用）
 */
void alert_link_service_loop(void);

/**
 * @brief 获取当前报警单元状态
 * @return 系统模式
 */
sys_mode_t alert_link_get_mode(void);

/**
 * @brief 检查是否与 Guard 建立连接
 * @return 1=已连接，0=未连接
 */
int alert_link_is_guard_connected(void);

#endif
