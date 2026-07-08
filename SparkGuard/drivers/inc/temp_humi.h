#ifndef TEMP_HUMI_H
#define TEMP_HUMI_H

#include "common_def.h"
#include "errcode.h"

/**
 * @file    temp_humi.h
 * @brief   温湿度传感器驱动（Sensirion SHT40 / I2C）
 *
 * 通过 I2C 总线与 SHT40 通信，支持：
 *   - 高/中/低精度测量
 *   - CRC-8 校验
 */

/* ==================== 测量指令 (Measurement Commands) ==================== */

#define TEMP_HUMI_CMD_MEASURE_HIGH          0xFD  /* 高精度测量 T & RH (High repeatability) */
#define TEMP_HUMI_CMD_MEASURE_MEDIUM        0xF6  /* 中精度测量 T & RH (Medium repeatability) */
#define TEMP_HUMI_CMD_MEASURE_LOW           0xE0  /* 低精度测量 T & RH (Low repeatability) */

/* ==================== 系统指令 (System Commands) ==================== */

#define TEMP_HUMI_CMD_READ_SERIAL           0x89  /* 读取传感器唯一序列号 (Read serial number) */
#define TEMP_HUMI_CMD_SOFT_RESET            0x94  /* 软复位 (Soft reset) */

/* ==================== 加热器指令 (Heater Commands) ==================== */

/* 警告: 正常测量切勿使用加热器指令，仅用于除露或极限环境自恢复！ */
#define TEMP_HUMI_CMD_HEATER_200MW_1S       0x39  /* 加热 200mW 持续 1秒 */
#define TEMP_HUMI_CMD_HEATER_200MW_100MS    0x32  /* 加热 200mW 持续 0.1秒 */
#define TEMP_HUMI_CMD_HEATER_110MW_1S       0x2F  /* 加热 110mW 持续 1秒 */
#define TEMP_HUMI_CMD_HEATER_110MW_100MS    0x24  /* 加热 110mW 持续 0.1秒 */
#define TEMP_HUMI_CMD_HEATER_20MW_1S        0x1E  /* 加热 20mW  持续 1秒 */
#define TEMP_HUMI_CMD_HEATER_20MW_100MS     0x15  /* 加热 20mW  持续 0.1秒 */

/* ==================== 全局缓冲区（sensor_service 直接访问） ==================== */

extern uint8_t temp_humi_data[6];
extern float   temp_humi_values[2];

/* ==================== 接口 ==================== */

/**
 * @brief 初始化 I2C 及 SHT40
 * @return ERRCODE_SUCC 成功
 */
errcode_t temp_humi_init(void);

/**
 * @brief 发送命令并读取 6 字节测量结果（带 CRC-8 校验）
 * @param command SHT40 命令字
 * @param data    6 字节接收缓冲区
 * @return 1=成功, 0=I2C读写错误, -1=CRC校验错误, -2=命令错误
 */
int8_t temp_humi_write_read(uint8_t command, uint8_t *data);

/**
 * @brief 将原始数据转换为物理值
 * @param data   原始 6 字节数组
 * @param values 物理值输出 [T_C, RH_%]
 */
void temp_humi_data_convert(uint8_t *data, float *values);

#endif
