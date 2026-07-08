#ifndef RADAR_H
#define RADAR_H

#include "common_def.h"
#include "errcode.h"

/**
 * @brief 毫米波雷达传感器驱动
 *
 * 通过 WiFi SoftAP 与雷达模组通信，检测车内人体存在。
 * 雷达结果通过回调推送，LED 指示检测状态。
 */

/**
 * @brief 初始化雷达（WiFi SoftAP + 参数配置，但不启动检测）
 * @return ERRCODE_SUCC 成功
 */
errcode_t radar_init(void);

/**
 * @brief 启动雷达检测（进入监测模式时调用）
 * @return ERRCODE_SUCC 成功
 */
errcode_t radar_start(void);

/**
 * @brief 停止雷达检测（退出监测模式时调用）
 * @return ERRCODE_SUCC 成功
 */
errcode_t radar_stop(void);

/**
 * @brief 读取雷达最近一次检测结果
 * @return 1=有人，0=无人
 */
int radar_is_triggered(void);

/**
 * @brief 停止雷达并关闭 SoftAP
 * @return ERRCODE_SUCC 成功
 */
errcode_t radar_deinit(void);

#endif
