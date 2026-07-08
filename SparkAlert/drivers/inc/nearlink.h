#ifndef ALERT_NEARLINK_H
#define ALERT_NEARLINK_H

#include "common_def.h"
#include "errcode.h"
#include "protocol.h"

/**
 * @brief 星闪通信驱动 — 报警单元端（从设备）
 *
 * Alert 作为从设备广播等待 Guard 连接，被动接收指令并执行。
 * 通信协议由 common/protocol.h 统一定义。
 */

/**
 * @brief 初始化星闪模块（从设备模式，开始广播）
 * @return ERRCODE_SUCC 成功
 */
errcode_t nearlink_init(void);

/**
 * @brief 去初始化星闪模块
 */
errcode_t nearlink_deinit(void);

/**
 * @brief 等待接收来自监测单元的指令帧（阻塞）
 * @param frame      接收缓冲区
 * @param timeout_ms 超时时间（毫秒），0 表示永久等待
 * @return ERRCODE_SUCC 收到帧，ERRCODE_TIMEOUT 超时
 */
errcode_t nearlink_wait_frame(nearlink_frame_t *frame, uint32_t timeout_ms);

/**
 * @brief 发送响应帧到监测单元
 * @param frame 消息帧指针
 * @return ERRCODE_SUCC 成功
 */
errcode_t nearlink_send_response(const nearlink_frame_t *frame);

/**
 * @brief 检查是否已与监测单元建立连接
 * @return 1=已连接，0=未连接
 */
int nearlink_is_connected(void);

#endif
