#ifndef PRESENCE_SERVICE_H
#define PRESENCE_SERVICE_H

#include "common_def.h"
#include "errcode.h"

/**
 * @brief 人员存在检测服务
 *
 * 融合 PIR（人体红外）和 Radar（雷达）两项检测结果，
 * 综合判断车内是否有滞留人员（儿童）。
 *
 * 融合策略：PIR 或 Radar 任一触发即判定有人（降低漏报率）。
 *           可配置为两者同时触发才判定（降低误报率）。
 */

/** 融合策略 */
typedef enum {
    PRESENCE_STRATEGY_OR  = 0,  /**< PIR 或 Radar 任一触发 → 有人（默认） */
    PRESENCE_STRATEGY_AND = 1,  /**< PIR 且 Radar 同时触发 → 有人 */
} presence_strategy_t;

/**
 * @brief 初始化人员检测服务（初始化 PIR + Radar 驱动，不启动雷达检测）
 * @return ERRCODE_SUCC 成功
 */
errcode_t presence_service_init(void);

/**
 * @brief 启动人员检测（进入监测模式时调用，启动雷达）
 * @return ERRCODE_SUCC 成功
 */
errcode_t presence_service_start(void);

/**
 * @brief 停止人员检测（退出监测模式时调用，停止雷达）
 * @return ERRCODE_SUCC 成功
 */
errcode_t presence_service_stop(void);

/**
 * @brief 设置融合策略
 */
void presence_service_set_strategy(presence_strategy_t strategy);

/**
 * @brief 执行一次人员检测
 * @return 1=检测到人员，0=无人
 */
int presence_service_detect(void);

/**
 * @brief 获取 PIR 原始 ADC 值（用于数据上报）
 */
int presence_service_get_pir_raw(void);

/**
 * @brief 获取雷达原始触发状态（用于数据上报）
 */
int presence_service_get_radar_raw(void);

#endif
