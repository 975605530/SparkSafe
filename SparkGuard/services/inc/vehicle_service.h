#ifndef VEHICLE_SERVICE_H
#define VEHICLE_SERVICE_H

#include "common_def.h"
#include "errcode.h"
#include "protocol.h"

/**
 * @brief 车辆状态服务
 *
 * 封装车辆状态的获取与判断逻辑，对上层只暴露一个核心问题：
 * "现在是否应该开始监测？"
 *
 * 内部调用 vehicle_status 驱动（UART/GPIO 双模），
 * 上层不关心状态来源。
 */

/**
 * @brief 初始化车辆状态服务
 * @return ERRCODE_SUCC 成功
 */
errcode_t vehicle_service_init(void);

/**
 * @brief 周期性轮询车辆状态（需在主循环中调用）
 *
 * 内部根据输入模式（UART/GPIO）自动分发处理。
 */
void vehicle_service_poll(void);

/**
 * @brief 判断车辆是否处于"熄火且锁车"的可监测状态
 * @return 1=应该监测，0=不应该监测
 */
int vehicle_service_should_monitor(void);

/**
 * @brief 获取当前输入模式描述（用于调试输出）
 * @return "UART" 或 "GPIO"
 */
const char *vehicle_service_get_mode_str(void);

#endif
