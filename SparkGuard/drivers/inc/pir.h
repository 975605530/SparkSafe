#ifndef PIR_H
#define PIR_H

#include "common_def.h"
#include "errcode.h"

/**
 * @brief 人体红外 PIR 传感器驱动（GPIO 数字输入）
 *
 * PIR 模块内部含比较器，输出为干净的 CMOS 电平：
 *   - 高电平 ~3.3V → 无人
 *   - 低电平  0V  → 有人（触发）
 *
 * 使用 GPIO 读取，比 ADC 更快、更省电。
 */

/**
 * @brief 初始化 PIR 引脚为 GPIO 数字输入
 * @return ERRCODE_SUCC 成功
 */
errcode_t pir_init(void);

/**
 * @brief 读取 PIR 触发状态
 * @return 1=检测到人，0=无人
 */
int pir_is_triggered(void);

#endif
