/**
 * @file    led_service.h
 * @brief   Guard 端三色 LED 指示灯服务
 *
 * 通过 SK6812 RGB LED 显示系统连接状态和工作模式。
 * 核心原则：正常工作灭灯（省电），只在需要关注时亮灯。
 *
 * LED 方案：
 *   蓝红交替闪 = 等待星闪 + 等待 WiFi
 *   蓝闪       = 等待星闪（WiFi 已就绪）
 *   红闪       = 等待 WiFi（星闪已就绪）
 *   绿闪 3 次   = 全部就绪（首次 / 恢复）
 *   灭         = 正常工作中
 *   绿常亮 1 秒 = 进入监测
 *   红常亮 1 秒 = 退出监测 / 切换到按键模式
 *   蓝常亮 1 秒 = 切换到 UART 模式
 */

#ifndef LED_SERVICE_H
#define LED_SERVICE_H

#include "common_def.h"
#include "errcode.h"

/**
 * @brief 初始化 LED 服务（初始化 SK6812 硬件）
 * @return ERRCODE_SUCC 成功
 */
errcode_t led_service_init(void);

/**
 * @brief 持续状态 LED 更新（每个主循环周期调用一次）
 *
 * 根据连接状态维持闪烁或灭灯，不可阻塞。
 *
 * @param near_link_ready  1=星闪已连接，0=未连接
 * @param wifi_ready       1=WiFi+MQTT 已就绪，0=未就绪
 */
void led_service_update(int near_link_ready, int wifi_ready);

/**
 * @brief 绿色常亮 1 秒后灭（进入监测提示，阻塞）
 */
/**
 * @brief 绿色闪 3 次后灭（全部就绪提示，阻塞，类似 Alert 连上效果）
 */
void led_indicate_ready(void);

void led_indicate_enter_monitor(void);

/**
 * @brief 红色常亮 1 秒后灭（退出监测提示 / 回到按键模式提示，阻塞）
 */
void led_indicate_red_1s(void);

/**
 * @brief 蓝色常亮 1 秒后灭（切换到 UART 模式提示，阻塞）
 */
void led_indicate_blue_1s(void);

#endif
