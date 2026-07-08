#ifndef SENSOR_SERVICE_H
#define SENSOR_SERVICE_H

#include "common_def.h"
#include "errcode.h"
#include "protocol.h"

/**
 * @brief 传感器采集服务
 *
 * 负责 CO2（SCD41）、温湿度（SHT40）的周期性采集，
 * 并根据预设阈值进行风险评估，输出风险等级。
 *
 * 注意：人员检测由 presence_service 负责，不在本服务范围内。
 */

/* ==================== 阈值配置 ==================== */

typedef struct {
    /* ---- CRITICAL（危险：蜂鸣器 + 开窗） ---- */
    float co2_critical_ppm;      /**< CO2 危险阈值 (ppm)，默认 5000 */
    float temp_critical_high_c;  /**< 温度危险上限 (°C)，默认 43.0 */
    float temp_critical_low_c;   /**< 温度危险下限 (°C)，默认  5.0 */

    /* ---- WARNING（警告：蜂鸣器） ---- */
    float co2_warning_ppm;       /**< CO2 警告阈值 (ppm)，默认 2000 */
    float temp_warning_high_c;   /**< 温度警告上限 (°C)，默认 38.0 */
    float temp_warning_low_c;    /**< 温度警告下限 (°C)，默认 10.0 */

    /* ---- CAUTION（注意：仅 MQTT 提醒） ---- */
    float co2_caution_ppm;       /**< CO2 注意阈值 (ppm)，默认 1000 */
    float temp_caution_high_c;   /**< 温度注意上限 (°C)，默认 30.0 */
} sensor_threshold_t;

/* ==================== 接口 ==================== */

/**
 * @brief 初始化传感器服务（初始化 CO2 + 温湿度驱动）
 * @return ERRCODE_SUCC 成功
 */
errcode_t sensor_service_init(void);

/**
 * @brief 执行一次传感器采集
 * @param data 原始数据输出
 * @return ERRCODE_SUCC 成功
 */
errcode_t sensor_service_read(sensor_data_t *data);

/**
 * @brief 根据传感器数据评估风险等级
 * @param data 传感器数据
 * @return 风险等级
 *
 * 评估规则（从上到下依次判定，命中即返回）：
 *   CRITICAL: CO2 >= co2_critical_ppm  或 温度 >= temp_critical_high_c  或 温度 <= temp_critical_low_c
 *   WARNING:  CO2 >= co2_warning_ppm    或 温度 >= temp_warning_high_c    或 温度 <= temp_warning_low_c
 *   CAUTION:  CO2 >= co2_caution_ppm    或 温度 >= temp_caution_high_c
 *   SAFE:     其余
 */
risk_level_t sensor_service_evaluate(const sensor_data_t *data);

/**
 * @brief 一步完成"采集 + 评估"（便捷接口）
 * @param data  传感器数据输出（可为 NULL）
 * @param level 风险等级输出（可为 NULL）
 * @return ERRCODE_SUCC 成功
 */
errcode_t sensor_service_read_and_eval(sensor_data_t *data, risk_level_t *level);

/**
 * @brief 更新传感器阈值
 */
void sensor_service_set_threshold(const sensor_threshold_t *threshold);

/**
 * @brief 获取默认阈值
 */
const sensor_threshold_t *sensor_service_get_default_threshold(void);

#endif
