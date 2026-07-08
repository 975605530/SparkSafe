/**
 * @file    temp_humi.c
 * @brief   温湿度传感器驱动（Sensirion SHT40 / I2C）
 *
 * 通过 I2C 总线与 SHT40 通信，支持多精度测量。
 * 数据带 CRC-8 校验（Sensirion 标准多项式 0x31）。
 *
 * SCL -- GPIO 16
 * SDA -- GPIO 15
 */

#include "temp_humi.h"
#include "soc_osal.h"
#include "pinctrl.h"
#include "i2c.h"

/* ==================== 硬件定义 ==================== */

#define SCL_PIN             GPIO_16
#define SDA_PIN             GPIO_15
#define I2C_BAUDRATE        100000
#define I2C_ADDRESS         0x44

/* CRC-8，多项式 0x31（Sensirion SCD30/SCD4x 标准） */
#define CRC8_POLYNOMIAL     0x31
#define CRC8_INIT           0xFF

/* ==================== 全局缓冲区 ==================== */

uint8_t temp_humi_data[6]  = {0};
float   temp_humi_values[2] = {0};

/* ==================== 内部状态 ==================== */

static int g_inited = 0;

/* ==================== 内部辅助：CRC-8 ==================== */

static uint8_t temp_humi_crc8(const uint8_t *data, uint32_t len)
{
    uint8_t crc = CRC8_INIT;
    for (uint32_t i = 0; i < len; i++)
    {
        crc ^= data[i];
        for (uint8_t j = 0; j < 8; j++)
        {
            if (crc & 0x80)
            {
                crc = (crc << 1) ^ CRC8_POLYNOMIAL;
            }
            else
            {
                crc <<= 1;
            }
        }
    }
    return crc;
}

/* ==================== 接口实现 ==================== */

errcode_t temp_humi_init(void)
{
    if (g_inited)
    {
        return ERRCODE_SUCC;
    }

    uapi_pin_init();

    if (uapi_pin_set_mode(SCL_PIN, PIN_MODE_2) != ERRCODE_SUCC)
    {
        osal_printk("[SHT40] SCL_PIN init failed!!!\r\n");
        return ERRCODE_FAIL;
    }
    if (uapi_pin_set_mode(SDA_PIN, PIN_MODE_2) != ERRCODE_SUCC)
    {
        osal_printk("[SHT40] SDA_PIN init failed!!!\r\n");
        return ERRCODE_FAIL;
    }

    uapi_i2c_deinit(I2C_BUS_1);
    if (uapi_i2c_master_init(I2C_BUS_1, I2C_BAUDRATE, 0) != ERRCODE_SUCC)
    {
        osal_printk("[SHT40] I2C master init failed!!!\r\n");
        return ERRCODE_FAIL;
    }

    g_inited = 1;
    osal_printk("[SHT40] Init OK: I2C addr=0x%02X\r\n", I2C_ADDRESS);
    return ERRCODE_SUCC;
}

int8_t temp_humi_write_read(uint8_t command, uint8_t *data)
{
    i2c_data_t RS_data = {0};

    RS_data.send_buf = &command;
    RS_data.send_len = 1;

    errcode_t ret = uapi_i2c_master_write(I2C_BUS_1, I2C_ADDRESS, &RS_data);
    if (ret != ERRCODE_SUCC)
    {
        return 0;   // 写I2C错误
    }

    if (command == TEMP_HUMI_CMD_SOFT_RESET)
    {
        osal_msleep(1);
        return 1;   // 复位成功
    }
    else if (command == TEMP_HUMI_CMD_READ_SERIAL)
    {
        osal_msleep(1);
    }
    else if (command == TEMP_HUMI_CMD_MEASURE_LOW)
    {
        osal_msleep(2);
    }
    else if (command == TEMP_HUMI_CMD_MEASURE_MEDIUM)
    {
        osal_msleep(5);
    }
    else if (command == TEMP_HUMI_CMD_MEASURE_HIGH)
    {
        osal_msleep(9);
    }
    else if ((command == TEMP_HUMI_CMD_HEATER_200MW_1S)  ||
             (command == TEMP_HUMI_CMD_HEATER_110MW_1S)  ||
             (command == TEMP_HUMI_CMD_HEATER_20MW_1S))
    {
        osal_msleep(1100);
    }
    else if ((command == TEMP_HUMI_CMD_HEATER_200MW_100MS) ||
             (command == TEMP_HUMI_CMD_HEATER_110MW_100MS) ||
             (command == TEMP_HUMI_CMD_HEATER_20MW_100MS))
    {
        osal_msleep(110);
    }
    else
    {
        return -2;  // 命令错误
    }

    RS_data.receive_buf = data;
    RS_data.receive_len = 6;

    ret = uapi_i2c_master_read(I2C_BUS_1, I2C_ADDRESS, &RS_data);
    if (ret != ERRCODE_SUCC)
    {
        return 0;   // 读I2C错误
    }

    uint8_t crc_data[2] = {0};
    crc_data[0] = data[0];
    crc_data[1] = data[1];
    if (temp_humi_crc8(crc_data, 2) != data[2])
    {
        return -1;  // CRC校验错误
    }
    crc_data[0] = data[3];
    crc_data[1] = data[4];
    if (temp_humi_crc8(crc_data, 2) != data[5])
    {
        return -1;  // CRC校验错误
    }

    return 1;       // 读取数据成功
}

void temp_humi_data_convert(uint8_t *data, float *values)
{
    values[0] = (((uint16_t)data[0] << 8) | (data[1])) / 65535.0f * 175.0f - 45.0f;
    values[1] = (((uint16_t)data[3] << 8) | (data[4])) / 65535.0f * 125.0f - 6.0f;

    // 湿度边界保护
    if (values[1] > 100.0f)
    {
        values[1] = 100.0f;
    }
    else if (values[1] < 0.0f)
    {
        values[1] = 0.0f;
    }
}
