#ifndef CO2_H
#define CO2_H

#include "common_def.h"
#include "errcode.h"

/**
 * @file    co2.h
 * @brief   CO2 传感器驱动（SCD41 / I2C）
 *
 * 通过 I2C 总线与 Sensirion SCD41 通信，支持：
 *   - 单次测量（single shot）
 *   - 低功耗周期测量
 *   - 数据 CRC-8 校验
 */

/* ==================== 读取长度宏 ==================== */

#define CO2_RX_LEN_C        3    /**< 仅 CO2 */
#define CO2_RX_LEN_CT       6    /**< CO2 + 温度 */
#define CO2_RX_LEN_CTR      9    /**< CO2 + 温度 + 湿度 */

/* ==================== 全局缓冲区（sensor_service 直接访问） ==================== */

extern uint16_t co2_data[3];
extern float    co2_values[3];

/* ==================== 接口 ==================== */

/**
 * @brief 初始化 I2C 及 SCD41（引脚 + 时钟 + 停止周期测量）
 * @return ERRCODE_SUCC 成功
 */
errcode_t co2_init(void);

/**
 * @brief 开始周期测量
 * @return ERRCODE_SUCC 成功
 */
errcode_t co2_start_periodic_measurement(void);

/**
 * @brief 停止周期测量
 * @return ERRCODE_SUCC 成功
 */
errcode_t co2_stop_periodic_measurement(void);

/**
 * @brief 开始低功耗周期测量
 * @return ERRCODE_SUCC 成功
 */
errcode_t co2_start_low_power_periodic_measurement(void);

/**
 * @brief 触发单次测量（CO2 + 温度 + 湿度，最长 5s）
 * @return ERRCODE_SUCC 成功
 */
errcode_t co2_measure_single_shot(void);

/**
 * @brief 触发单次测量（仅温湿度，~50ms）
 * @return ERRCODE_SUCC 成功
 */
errcode_t co2_measure_single_shot_rht_only(void);

/**
 * @brief 读取测量结果到缓冲区
 * @param rx_buf 接收数组（uint16_t[3]）
 * @param rx_len 读取字节数（3/6/9，见 CO2_RX_LEN_* 宏）
 * @return 1=成功, 0=未就绪, -1=读时序出错, -2=CRC出错, -3=长度无效
 */
int8_t co2_read_measurement(uint16_t *rx_buf, uint8_t rx_len);

/**
 * @brief 将原始数据转换为物理值
 * @param data   原始 uint16 数组
 * @param values 物理值输出 [CO2_ppm, T_C, RH_%]
 */
void co2_data_convert(uint16_t *data, float *values);

#endif
