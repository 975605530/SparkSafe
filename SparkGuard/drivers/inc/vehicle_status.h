#ifndef VEHICLE_STATUS_H
#define VEHICLE_STATUS_H

#include "common_def.h"
#include "errcode.h"
#include "protocol.h"

/**
 * @brief 汽车状态获取驱动模块
 *
 * 提供车辆点火状态、门锁状态的获取能力，支持两种输入模式：
 *
 *   模式 A — UART 指令模式：通过串口接收汽车状态指令（演示期用笔记本模拟）
 *     指令格式：IGN=<0|1>,LOCK=<0|1>\\r\\n
 *     示例：IGN=0,LOCK=1\\r\\n  表示熄火且锁车
 *
 *   模式 B — GPIO 按键模式：通过按键切换车辆状态（自闭环演示）
 *     短按：切换"熄火锁车 / 点火解锁"状态
 *     长按（>2秒）：切换 UART/GPIO 模式
 *
 * 落地后只需替换本驱动为 CAN 收发实现，上层 service 无需修改。
 */

/* ==================== 状态输入模式 ==================== */

typedef enum {
    VEHICLE_INPUT_MODE_UART = 0,    /**< UART 指令模式 */
    VEHICLE_INPUT_MODE_GPIO = 1,    /**< GPIO 按键模式 */
} vehicle_input_mode_t;

/* ==================== 接口 ==================== */

/**
 * @brief 初始化车辆状态检测（UART + GPIO 双模）
 * @return ERRCODE_SUCC 成功
 */
errcode_t vehicle_status_init(void);

/**
 * @brief 切换输入模式
 * @param mode 目标模式
 */
void vehicle_status_set_input_mode(vehicle_input_mode_t mode);

/**
 * @brief 获取当前输入模式
 */
vehicle_input_mode_t vehicle_status_get_input_mode(void);

/**
 * @brief 获取车辆点火状态
 */
vehicle_ignition_t vehicle_get_ignition(void);

/**
 * @brief 获取车辆门锁状态
 */
vehicle_lock_t vehicle_get_lock(void);

/**
 * @brief 判断车辆是否处于"熄火且锁车"状态
 * @return 1=满足监测触发条件，0=不满足
 */
int vehicle_is_parked_and_locked(void);

/**
 * @brief 手动设置车辆状态（GPIO 模式或调试用）
 * @param ignition 点火状态
 * @param lock     门锁状态
 */
void vehicle_status_set(vehicle_ignition_t ignition, vehicle_lock_t lock);

/**
 * @brief 车辆状态轮询（从 UART 缓冲区解析指令，需周期性调用）
 */
void vehicle_status_poll(void);

/**
 * @brief 设置是否允许长按切换输入模式
 * @param allowed 1=允许，0=禁止（监测中禁用）
 */
void vehicle_status_set_long_press_allowed(int allowed);

#endif
