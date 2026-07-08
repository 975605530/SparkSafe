/**
 * @file    sensor_service.c
 * @brief   传感器采集与风险评估服务
 *
 * 负责 CO2（SCD41 单次测量）+ 温湿度（SHT40 高精度）的周期采集。
 * SCD41 内置温湿度仅作对比参考，正式温湿度以 SHT40 为准。
 */

#include "sensor_service.h"
#include "co2.h"
#include "temp_humi.h"
#include "soc_osal.h"
#include <string.h>

/* ==================== 默认阈值 ==================== */

static sensor_threshold_t g_threshold = {
    /* CRITICAL */
    .co2_critical_ppm     = 7000.0f,
    .temp_critical_high_c = 42.0f,
    .temp_critical_low_c  = 0.0f,
    /* WARNING */
    .co2_warning_ppm      = 3000.0f,
    .temp_warning_high_c  = 37.0f,
    .temp_warning_low_c   = 10.0f,
    /* CAUTION */
    .co2_caution_ppm      = 1500.0f,
    .temp_caution_high_c  = 32.0f,
};

/* ==================== 滞后区间（避免临界值抖动反复触发） ==================== */

#define HYSTERESIS_CO2_PPM   150.0f   /**< 降级需低于阈值 150ppm 才生效 */
#define HYSTERESIS_TEMP_C      2.0f   /**< 降级需偏离阈值 2°C 才生效 */

/* ==================== 内部状态 ==================== */

static int g_initialized = 0;
static risk_level_t g_last_level = RISK_LEVEL_SAFE;   /**< 用于滞后判定 */

/* ==================== 内部辅助：浮点转整数打印（osal_printk 不支持 %f） ==================== */

#define FLOAT_TO_INT1(f)   ((int)((f) * 10.0f))   /* 1 位小数 → 整数 * 10 */
#define FLOAT_TO_INT0(f)   ((int)((f) + 0.5f))    /* 0 位小数 → 四舍五入 */

/* ==================== 内部辅助：SCD41 单次采集 ==================== */

/**
 * @brief SCD41 单次测量（CO2 + 内置温湿度，约 5 秒）
 * @return 0=成功, -1=失败
 */
static int sensor_read_co2(sensor_data_t *data)
{
    co2_measure_single_shot();

    for (int wait = 0; wait < 30; wait++)
    {
        osal_msleep(200);
        int8_t ret = co2_read_measurement(co2_data, CO2_RX_LEN_CTR);
        if (ret == 1)
        {
            co2_data_convert(co2_data, co2_values);
            data->co2_ppm       = co2_values[0];
            data->temperature_c = co2_values[1];   // SCD41 温度（对比用）
            data->humidity_pct  = co2_values[2];   // SCD41 湿度（对比用）
            return 0;
        }
        if (ret < 0)
        {
            osal_printk("[SensorSvc] SCD41 read err=%d\r\n", ret);
            return -1;
        }
    }
    osal_printk("[SensorSvc] SCD41 timeout\r\n");
    return -1;
}

/* ==================== 内部辅助：SHT40 高精度采集 ==================== */

/**
 * @brief SHT40 高精度测量（约 9ms + I2C 传输）
 * @return 0=成功, -1=失败
 */
static int sensor_read_sht40(sensor_data_t *data)
{
    if (temp_humi_write_read(TEMP_HUMI_CMD_MEASURE_HIGH, temp_humi_data) == 1)
    {
        temp_humi_data_convert(temp_humi_data, temp_humi_values);
        data->sht40_temperature_c = temp_humi_values[0];   // SHT40 温度（正式采用）
        data->sht40_humidity_pct  = temp_humi_values[1];   // SHT40 湿度（正式采用）
        return 0;
    }
    osal_printk("[SensorSvc] SHT40 read fail\r\n");
    return -1;
}

/* ==================== 接口实现 ==================== */

errcode_t sensor_service_init(void)
{
    if (g_initialized)
    {
        return ERRCODE_SUCC;
    }

    co2_init();
    temp_humi_init();

    g_initialized = 1;
    osal_printk("[SensorSvc] Initialized: SCD41(single-shot) + SHT40(high-precision)\r\n");
    return ERRCODE_SUCC;
}

errcode_t sensor_service_read(sensor_data_t *data)
{
    if (data == NULL) return ERRCODE_INVALID_PARAM;

    (void)memset(data, 0, sizeof(sensor_data_t));

    /* CO2 + 内置温湿度 (SCD41) */
    int co2_ok = (sensor_read_co2(data) == 0);

    /* 温湿度 (SHT40，高精度) */
    int sht40_ok = (sensor_read_sht40(data) == 0);

    if (co2_ok && sht40_ok)
    {
        int co2_int        = FLOAT_TO_INT0(data->co2_ppm);
        int t_scd41_val    = FLOAT_TO_INT1(data->temperature_c);
        int h_scd41_val    = FLOAT_TO_INT0(data->humidity_pct);
        int t_sht40_val    = FLOAT_TO_INT1(data->sht40_temperature_c);
        int h_sht40_val    = FLOAT_TO_INT0(data->sht40_humidity_pct);
        int t_diff         = FLOAT_TO_INT1(data->temperature_c - data->sht40_temperature_c);
        int h_diff         = FLOAT_TO_INT1(data->humidity_pct  - data->sht40_humidity_pct);

        osal_printk("[SensorSvc] SCD41: CO2=%dppm T=%d.%dC RH=%d%%\r\n",
                    co2_int,
                    t_scd41_val / 10, (t_scd41_val < 0 ? -t_scd41_val : t_scd41_val) % 10,
                    h_scd41_val);
        osal_printk("[SensorSvc] SHT40:           T=%d.%dC RH=%d%%  "
                    "(dT=%d.%d dRH=%d.%d)\r\n",
                    t_sht40_val / 10, (t_sht40_val < 0 ? -t_sht40_val : t_sht40_val) % 10,
                    h_sht40_val,
                    t_diff / 10, (t_diff < 0 ? -t_diff : t_diff) % 10,
                    h_diff / 10, (h_diff < 0 ? -h_diff : h_diff) % 10);
    }
    else if (co2_ok)
    {
        int co2_int     = FLOAT_TO_INT0(data->co2_ppm);
        int t_scd41_val = FLOAT_TO_INT1(data->temperature_c);
        int h_scd41_val = FLOAT_TO_INT0(data->humidity_pct);

        osal_printk("[SensorSvc] SCD41: CO2=%dppm T=%d.%dC RH=%d%%  "
                    "(SHT40 failed)\r\n",
                    co2_int,
                    t_scd41_val / 10, (t_scd41_val < 0 ? -t_scd41_val : t_scd41_val) % 10,
                    h_scd41_val);
    }
    else
    {
        osal_printk("[SensorSvc] SCD41 failed\r\n");
    }

    return (co2_ok || sht40_ok) ? ERRCODE_SUCC : ERRCODE_FAIL;
}

/**
 * @brief 判定是否达到某等级的"进入条件"（不含滞后）
 */
static int sensor_hits_critical(float co2, float temp)
{
    return (co2 >= g_threshold.co2_critical_ppm ||
            temp >= g_threshold.temp_critical_high_c ||
            temp <= g_threshold.temp_critical_low_c) ? 1 : 0;
}

static int sensor_hits_warning(float co2, float temp)
{
    return (co2 >= g_threshold.co2_warning_ppm ||
            temp >= g_threshold.temp_warning_high_c ||
            temp <= g_threshold.temp_warning_low_c) ? 1 : 0;
}

static int sensor_hits_caution(float co2, float temp)
{
    return (co2 >= g_threshold.co2_caution_ppm ||
            temp >= g_threshold.temp_caution_high_c) ? 1 : 0;
}

/**
 * @brief 判定是否仍应停留在当前等级（含滞后：需明显低于阈值才允许降级）
 */
static int sensor_still_at_or_above(risk_level_t level, float co2, float temp)
{
    switch (level)
    {
    case RISK_LEVEL_CRITICAL:
        return (co2 >= g_threshold.co2_critical_ppm - HYSTERESIS_CO2_PPM ||
                temp >= g_threshold.temp_critical_high_c - HYSTERESIS_TEMP_C ||
                temp <= g_threshold.temp_critical_low_c + HYSTERESIS_TEMP_C) ? 1 : 0;

    case RISK_LEVEL_WARNING:
        return (co2 >= g_threshold.co2_warning_ppm - HYSTERESIS_CO2_PPM ||
                temp >= g_threshold.temp_warning_high_c - HYSTERESIS_TEMP_C ||
                temp <= g_threshold.temp_warning_low_c + HYSTERESIS_TEMP_C) ? 1 : 0;

    case RISK_LEVEL_CAUTION:
        return (co2 >= g_threshold.co2_caution_ppm - HYSTERESIS_CO2_PPM ||
                temp >= g_threshold.temp_caution_high_c - HYSTERESIS_TEMP_C) ? 1 : 0;

    default:
        return 0;
    }
}

risk_level_t sensor_service_evaluate(const sensor_data_t *data)
{
    if (data == NULL) return RISK_LEVEL_SAFE;

    /* 以 SHT40 温湿度为准，SCD41 CO2 为准 */
    float temp = data->sht40_temperature_c;
    float co2  = data->co2_ppm;

    /* 先算不含滞后的原始等级（用于判断是否需要升级） */
    risk_level_t raw_level;
    if (sensor_hits_critical(co2, temp))
    {
        raw_level = RISK_LEVEL_CRITICAL;
    }
    else if (sensor_hits_warning(co2, temp))
    {
        raw_level = RISK_LEVEL_WARNING;
    }
    else if (sensor_hits_caution(co2, temp))
    {
        raw_level = RISK_LEVEL_CAUTION;
    }
    else
    {
        raw_level = RISK_LEVEL_SAFE;
    }

    risk_level_t final_level;

    if (raw_level >= g_last_level)
    {
        /* 升级或维持：立即生效，安全优先，不做滞后 */
        final_level = raw_level;
    }
    else
    {
        /* 降级：只有明显低于阈值（超出滞后区间）才允许降级，
           否则维持在原等级，避免临界值抖动反复触发 MQTT/雷达重启。 */
        final_level = sensor_still_at_or_above(g_last_level, co2, temp)
                      ? g_last_level
                      : raw_level;
    }

    g_last_level = final_level;
    return final_level;
}

errcode_t sensor_service_read_and_eval(sensor_data_t *data, risk_level_t *level)
{
    sensor_data_t local_data;
    sensor_data_t *p_data = (data != NULL) ? data : &local_data;

    errcode_t ret = sensor_service_read(p_data);
    if (ret != ERRCODE_SUCC)
    {
        /* 即使读取失败也尝试评估（可能部分数据有效） */
    }

    risk_level_t lv = sensor_service_evaluate(p_data);
    if (level != NULL)
    {
        *level = lv;
    }

    const char *lv_str[] = { "SAFE", "CAUTION", "WARNING", "CRITICAL" };
    osal_printk("[SensorSvc] Risk=%s\r\n", lv_str[lv]);

    return ret;
}

void sensor_service_set_threshold(const sensor_threshold_t *threshold)
{
    if (threshold != NULL)
    {
        g_threshold = *threshold;
        osal_printk("[SensorSvc] Threshold updated.\r\n");
    }
}

const sensor_threshold_t *sensor_service_get_default_threshold(void)
{
    return &g_threshold;
}
