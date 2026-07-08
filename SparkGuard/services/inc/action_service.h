#ifndef ACTION_SERVICE_H
#define ACTION_SERVICE_H

#include "common_def.h"
#include "errcode.h"
#include "protocol.h"

/**
 * @brief 告警执行服务
 *
 * 根据风险等级和人员检测结果，执行对应的告警动作：
 *   - MQTT 远程推送（WiFi）
 *   - 星闪指令下发（NearLink）→ Alert 执行蜂鸣器/开窗
 *   - 接收并处理报警单元的响应（心跳 ACK、状态上报等）
 *
 * 本服务不关心"为什么告警"，只关心"怎么告警"。
 */

/**
 * @brief 初始化告警执行服务（初始化 WiFi + 星闪驱动）
 * @return ERRCODE_SUCC 成功
 */
errcode_t action_service_init(void);

/**
 * @brief 连接 WiFi 和 MQTT
 * @param ssid       WiFi SSID
 * @param password   WiFi 密码
 * @param broker_uri MQTT Broker URI
 * @param client_id  MQTT Client ID
 * @return ERRCODE_SUCC 成功
 */
errcode_t action_service_connect_wifi(const char *ssid, const char *password,
                                       const char *broker_uri, const char *client_id);

/**
 * @brief 根据风险等级执行告警动作
 * @param level     风险等级
 * @param data      传感器数据（用于 MQTT 消息体）
 * @param has_child 是否检测到儿童
 *
 * 动作映射：
 *   SAFE:     无动作（或定期上报状态）
 *   CAUTION:  MQTT 提醒推送（低频）
 *   WARNING:  MQTT 告警推送 + 星闪→Alert 蜂鸣器
 *   CRITICAL: MQTT 紧急推送 + 星闪→Alert 蜂鸣器 + 开窗
 */
void action_service_execute(risk_level_t level, const sensor_data_t *data, int has_child);

/**
 * @brief 取消所有告警（危险解除时调用）
 */
void action_service_cancel(void);

/**
 * @brief 接收并处理报警单元的响应（心跳 ACK 等）
 * @param timeout_ms 等待超时（毫秒）
 */
void action_service_handle_response(uint32_t timeout_ms);

/**
 * @brief 判断报警单元是否在线
 * @return 1=在线，0=离线
 */
int action_service_is_alert_online(void);

/**
 * @brief 判断 WiFi + MQTT 是否就绪
 * @return 1=已连接，0=未连接
 */
int action_service_is_wifi_ready(void);

#endif
