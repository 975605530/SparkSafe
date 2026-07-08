#ifndef SPARKSAFE_PROTOCOL_H
#define SPARKSAFE_PROTOCOL_H

/**
 * @file    protocol.h
 * @brief   SparkSafe 系统公共协议定义
 *
 * 本文件为监测单元 (SparkGuard) 和报警单元 (SparkAlert) 的共享协议层。
 * 所有跨单元通信的枚举、结构体、常量均在此定义，保证双方解析一致。
 *
 * 遵循本文件的模块：Guard/nearlink, Alert/nearlink, Guard/services, Alert/services
 */

#include "common_def.h"
#include <string.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ==================== 星闪通信命令字 ==================== */

typedef enum {
    NEARLINK_CMD_NONE          = 0x00,   /**< 无操作 */
    NEARLINK_CMD_ALARM_ON      = 0x01,   /**< 开启蜂鸣器报警 */
    NEARLINK_CMD_ALARM_OFF     = 0x02,   /**< 关闭蜂鸣器报警 */
    NEARLINK_CMD_WINDOW_OPEN   = 0x03,   /**< 开窗通风 */
    NEARLINK_CMD_WINDOW_CLOSE  = 0x04,   /**< 关闭车窗 */
    NEARLINK_CMD_HEARTBEAT     = 0x05,   /**< 心跳探测 */
    NEARLINK_CMD_STATUS_QUERY  = 0x06,   /**< 查询 Alert 状态 */
    NEARLINK_CMD_STATUS_REPORT = 0x07,   /**< Alert 状态上报 */
    NEARLINK_CMD_RESERVED_MAX  = 0xFF,   /**< 保留上限 */
} nearlink_cmd_t;

/* ==================== 星闪消息帧结构 ==================== */

#define NEARLINK_HEADER_SYNC   0xA5      /**< 帧同步头 */
#define NEARLINK_PAYLOAD_MAX   32        /**< 有效载荷最大字节数 */
#define NEARLINK_FRAME_MIN_LEN 5         /**< 最小帧长：sync+cmd+len+crc */

/** 星闪通信消息帧 */
typedef struct {
    uint8_t  sync;                        /**< 同步头，固定 0xA5 */
    uint8_t  cmd;                         /**< 命令字，见 nearlink_cmd_t */
    uint8_t  len;                         /**< 有效数据长度 (0 ~ NEARLINK_PAYLOAD_MAX) */
    uint8_t  payload[NEARLINK_PAYLOAD_MAX]; /**< 有效数据载荷 */
    uint8_t  crc;                         /**< CRC-8 校验（覆盖 cmd + len + payload） */
} nearlink_frame_t;

/* ==================== 风险/危险等级 ==================== */

typedef enum {
    RISK_LEVEL_SAFE     = 0,              /**< 安全：环境适宜，或无人 */
    RISK_LEVEL_CAUTION  = 1,              /**< 注意：温度/CO2 轻微偏高，仅提醒 */
    RISK_LEVEL_WARNING  = 2,              /**< 警告：温度/CO2 明显升高，本地报警 */
    RISK_LEVEL_CRITICAL = 3,              /**< 危险：极高温/低温或 CO2 严重超标，开窗 */
} risk_level_t;

/* ==================== 系统运行模式 ==================== */

typedef enum {
    SYS_MODE_IDLE      = 0,              /**< 空闲：车辆未熄火或未锁车 */
    SYS_MODE_MONITOR   = 1,              /**< 监测中：熄火锁车，周期性采集 */
    SYS_MODE_ALERT     = 2,              /**< 告警中：检测到儿童且环境达到 WARNING 等级，蜂鸣器报警 */
    SYS_MODE_EMERGENCY = 3,              /**< 应急：环境危险，正在告警+开窗 */
} sys_mode_t;

/* ==================== 传感器数据结构 ==================== */

/** 完整传感器原始数据 */
typedef struct {
    float    co2_ppm;                    /**< CO2 浓度 (ppm) — SCD41 */
    float    temperature_c;              /**< 温度 (°C) — SCD41 内置（对比用） */
    float    humidity_pct;               /**< 相对湿度 (%) — SCD41 内置（对比用） */
    float    sht40_temperature_c;        /**< 温度 (°C) — SHT40（正式采用） */
    float    sht40_humidity_pct;         /**< 相对湿度 (%) — SHT40（正式采用） */
    uint16_t pir_adc;                    /**< 人体红外 ADC 原始值 */
    int      radar_triggered;            /**< 雷达检测结果：1=有人，0=无人 */
} sensor_data_t;

/* ==================== 车辆状态 ==================== */

typedef enum {
    VEHICLE_IGNITION_OFF = 0,           /**< 熄火 */
    VEHICLE_IGNITION_ACC = 1,           /**< ACC 通电 */
    VEHICLE_IGNITION_ON  = 2,           /**< 点火运行 */
} vehicle_ignition_t;

typedef enum {
    VEHICLE_LOCK_UNLOCKED = 0,          /**< 未锁车 */
    VEHICLE_LOCK_LOCKED   = 1,          /**< 已锁车 */
} vehicle_lock_t;

/* ==================== 动态采样周期（毫秒） ==================== */

#define SAMPLE_INTERVAL_IDLE_MS      30000   /**< 空闲：30 秒 */
#define SAMPLE_INTERVAL_MONITOR_MS   10000   /**< 监测无儿童：10 秒 */
#define SAMPLE_INTERVAL_CAUTION_MS    5000   /**< 注意级：5 秒 */
#define SAMPLE_INTERVAL_WARNING_MS    2000   /**< 警告/危险：2 秒 */

/* ==================== MQTT 推送主题 ==================== */

#define MQTT_TOPIC_ALERT    "sparksafe/alert"      /**< 告警推送 */
#define MQTT_TOPIC_STATUS   "sparksafe/status"      /**< 状态上报 */
#define MQTT_TOPIC_SENSOR   "sparksafe/sensor"      /**< 传感器数据 */

/* ==================== 帧 CRC-8 辅助函数 ==================== */

/**
 * @brief 计算 CRC-8（多项式 0x07）
 * @param data 数据指针
 * @param len  数据长度
 * @return CRC-8 校验值
 */
static inline uint8_t protocol_crc8(const uint8_t *data, uint8_t len)
{
    uint8_t crc = 0x00;
    for (uint8_t i = 0; i < len; i++)
    {
        crc ^= data[i];
        for (uint8_t j = 0; j < 8; j++)
        {
            if (crc & 0x80)
            {
                crc = (uint8_t)((crc << 1) ^ 0x07);
            }
            else
            {
                crc <<= 1;
            }
        }
    }
    return crc;
}

/**
 * @brief 为帧填充 sync 头和 CRC-8（覆盖 cmd + len + payload）
 *
 * 用法：业务层构建 frame（填 cmd, len, payload），
 *       调本函数自动设置 sync=0xA5 并计算 CRC。
 */
static inline void protocol_frame_seal(nearlink_frame_t *frame)
{
    frame->sync = NEARLINK_HEADER_SYNC;

    uint8_t buf[1 + 1 + NEARLINK_PAYLOAD_MAX];
    buf[0] = frame->cmd;
    buf[1] = frame->len;
    if (frame->len > 0)
    {
        (void)memcpy(&buf[2], frame->payload, frame->len);
    }
    frame->crc = protocol_crc8(buf, (uint8_t)(2 + frame->len));
}

/**
 * @brief 校验帧的 sync 和 CRC-8
 * @return 1=有效，0=无效
 */
static inline int protocol_frame_valid(const nearlink_frame_t *frame)
{
    if (frame->sync != NEARLINK_HEADER_SYNC)
    {
        return 0;
    }
    if (frame->len > NEARLINK_PAYLOAD_MAX)
    {
        return 0;
    }

    uint8_t buf[1 + 1 + NEARLINK_PAYLOAD_MAX];
    buf[0] = frame->cmd;
    buf[1] = frame->len;
    if (frame->len > 0)
    {
        (void)memcpy(&buf[2], frame->payload, frame->len);
    }
    uint8_t calc = protocol_crc8(buf, (uint8_t)(2 + frame->len));
    return (calc == frame->crc) ? 1 : 0;
}

#ifdef __cplusplus
}
#endif

#endif /* SPARKSAFE_PROTOCOL_H */
