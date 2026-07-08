#ifndef GUARD_NEARLINK_H
#define GUARD_NEARLINK_H

#include "common_def.h"
#include "errcode.h"
#include "protocol.h"

/**
 * @brief 星闪通信驱动 — 监测单元端（主设备）
 *
 * Guard 作为主设备主动发起连接、发送指令、接收响应。
 * 通信协议由 common/protocol.h 统一定义。
 */

/**
 * @brief 初始化星闪模块（主设备模式）
 * @return ERRCODE_SUCC 成功，其他值失败
 */
errcode_t nearlink_init(void);

/**
 * @brief 去初始化星闪模块
 */
errcode_t nearlink_deinit(void);

/**
 * @brief 发送指令帧到报警单元
 * @param frame 消息帧指针
 * @return ERRCODE_SUCC 成功
 */
errcode_t nearlink_send_frame(const nearlink_frame_t *frame);

/**
 * @brief 接收报警单元的响应帧
 * @param frame      接收缓冲区
 * @param timeout_ms 超时时间（毫秒）
 * @return ERRCODE_SUCC 成功，ERRCODE_TIMEOUT 超时
 */
errcode_t nearlink_recv_frame(nearlink_frame_t *frame, uint32_t timeout_ms);

/**
 * @brief 检查报警单元是否在线
 * @return 1=在线，0=离线
 */
int nearlink_is_peer_online(void);

/**
 * @brief 检查服务发现是否完成（可发送指令）
 * @return 1=就绪，0=未完成
 */
int nearlink_is_service_ready(void);

#endif
