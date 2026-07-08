#ifndef WIFI_H
#define WIFI_H

#include "common_def.h"
#include "errcode.h"
#include "protocol.h"

/**
 * @file    wifi.h
 * @brief   WiFi + MQTT（华为云 IoT）通信驱动
 *
 * WiFi STA 连接 → MQTT 接入华为云 IoT 平台。
 * 上报 CO2、温湿度、报警状态、开窗状态等属性。
 * 华为云规则引擎可根据属性触发短信/邮件通知用户。
 */

/* ==================== 华为云连接参数 ==================== */

#define CLOUD_BROKER_ADDR   "tcp://2b3f628dbc.st1.iotda-device.cn-south-1.myhuaweicloud.com"
#define CLOUD_DEVICE_ID     "6a26844ac9429d337f4f0dea_13717158575_0_0_2026060809"
#define CLOUD_USERNAME      "6a26844ac9429d337f4f0dea_13717158575"
#define CLOUD_PASSWORD      "3de714f544e5715ceb224033fdafe2612f3a4db2147acb89d87b27fe9f0d8297"
#define CLOUD_SERVICE_ID    "environment"

/* ==================== 接口 ==================== */

/**
 * @brief 初始化 WiFi STA 并连接华为云 MQTT
 * @param ssid     WiFi SSID（手机热点名）
 * @param password WiFi 密码
 * @return ERRCODE_SUCC 成功
 */
errcode_t spark_wifi_init(const char *ssid, const char *password);

/**
 * @brief 断开 MQTT 及 WiFi
 * @return ERRCODE_SUCC 成功
 */
errcode_t spark_wifi_deinit(void);

/**
 * @brief 检查 WiFi + MQTT 是否就绪
 * @return 1=已连接，0=未连接
 */
int wifi_is_connected(void);

/**
 * @brief 获取扫描到的目标 AP 信道号
 * @return 信道号（1~13），未扫描到时返回默认值 6
 */
int wifi_get_target_channel(void);

/**
 * @brief 推送告警 + 传感器数据到华为云
 * @param level     风险等级
 * @param data      传感器数据指针
 * @param has_child 是否检测到儿童
 * @param alarm_on  警报是否激活
 * @param window_open 车窗是否打开
 * @return ERRCODE_SUCC 成功
 */
errcode_t wifi_push_data(risk_level_t level, const sensor_data_t *data,
                          int has_child, int alarm_on, int window_open);

#endif
