/**
 * @file    co2.c
 * @brief   CO2 传感器驱动（Sensirion SCD41 / I2C）
 *
 * 通过 I2C 总线与 SCD41 通信。
 * 支持单次测量和周期测量，数据带 CRC-8 校验。
 *
 * SCL -- GPIO 16
 * SDA -- GPIO 15
 */

#include "co2.h"
#include "soc_osal.h"
#include "pinctrl.h"
#include "i2c.h"

/* ==================== 硬件定义 ==================== */

#define SCL_PIN             GPIO_16
#define SDA_PIN             GPIO_15
#define I2C_BAUDRATE        100000
#define I2C_ADDRESS         0x62

/* CRC-8，多项式 0x31（Sensirion SCD30/SCD4x 标准） */
#define CRC8_POLYNOMIAL     0x31
#define CRC8_INIT           0xFF

/* ==================== 全局缓冲区 ==================== */

uint16_t co2_data[3]  = {0};
float    co2_values[3] = {0};

/* ==================== 内部状态 ==================== */

static int g_inited = 0;

/* ==================== 内部辅助：CRC-8 ==================== */

static uint8_t co2_crc8(const uint8_t *data, uint32_t len)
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

/* ==================== 内部辅助：I2C 通信 ==================== */

// static errcode_t co2_write_i2c_sequence(uint16_t address, uint16_t data)
// {
//     i2c_data_t RS_data = {0};
//     uint8_t data_arr[2];
//     data_arr[0] = data>>8;
//     data_arr[1] = data&0xFF;
//     uint8_t data_crc = co2_crc8(data_arr, 2);
//     uint8_t tx_buf[5];
//     tx_buf[0] = address>>8;
//     tx_buf[1] = address&0xFF;
//     tx_buf[2] = data>>8;
//     tx_buf[3] = data&0xFF;
//     tx_buf[4] = data_crc;
//     RS_data.send_buf = tx_buf;
//     RS_data.send_len = 5;

//     return uapi_i2c_master_write(I2C_BUS_1, I2C_ADDRESS, &RS_data);
// }

static errcode_t co2_send_i2c_command_sequence(uint16_t command)
{
    i2c_data_t RS_data = {0};
    uint8_t tx_buf[2];

    tx_buf[0] = command >> 8;
    tx_buf[1] = command & 0xFF;

    RS_data.send_buf = tx_buf;
    RS_data.send_len = 2;

    errcode_t ret = uapi_i2c_master_write(I2C_BUS_1, I2C_ADDRESS, &RS_data);

    return ret;
}

static errcode_t co2_read_i2c_sequence(uint16_t address, uint8_t *rx_buf, uint8_t rx_len)
{
    i2c_data_t RS_data = {0};
    uint8_t tx_buf[2];
    tx_buf[0] = address >> 8;
    tx_buf[1] = address & 0xFF;
    RS_data.send_buf = tx_buf;
    RS_data.send_len = 2;

    errcode_t ret = uapi_i2c_master_write(I2C_BUS_1, I2C_ADDRESS, &RS_data);
    if (ret != ERRCODE_SUCC)
    {
        return ret;
    }
    osal_mdelay(2);     // 等待2 ms处理命令

    RS_data.receive_buf = rx_buf;
    RS_data.receive_len = rx_len;

    return uapi_i2c_master_read(I2C_BUS_1, I2C_ADDRESS, &RS_data);
}

// static errcode_t co2_send_command_and_fetch_result(uint16_t command, uint8_t* rx_buf, uint8_t rx_len)
// {
//     i2c_data_t RS_data = {0};
//     uint8_t tx_buf[2];
//     tx_buf[0] = command>>8;
//     tx_buf[1] = command&0xFF;
//     RS_data.send_buf = tx_buf;
//     RS_data.send_len = 2;
//     RS_data.receive_buf = rx_buf;
//     RS_data.receive_len = rx_len;

//     return uapi_i2c_master_writeread(I2C_BUS_1, I2C_ADDRESS, &RS_data);
// }

/* ==================== 内部辅助：数据就绪检测 ==================== */

static int8_t co2_get_data_ready_status(void)
{
    // 16-bit status + 8-bit CRC
    uint8_t status_data[3] = {0};
    errcode_t ret = co2_read_i2c_sequence(0xE4B8, status_data, 3);
    if (ret != ERRCODE_SUCC)
    {
        return -1;      // 读时序出错
    }
    if (status_data[2] != co2_crc8(status_data, 2))
    {
        return -2;      // CRC校验出错
    }

    uint16_t status = (status_data[0] << 8) | (status_data[1]);
    if ((status & 0x07FF) == 0)    // 低11位是0，未准备好
    {
        return 0;       // 未准备好
    }
    return 1;           // 已准备好
}

/* ==================== 接口实现 ==================== */

errcode_t co2_init(void)
{
    if (g_inited)
    {
        return ERRCODE_SUCC;
    }

    uapi_pin_init();

    if (uapi_pin_set_mode(SCL_PIN, PIN_MODE_2) != ERRCODE_SUCC)
    {
        osal_printk("[SCD41] SCL_PIN init failed!!!\r\n");
        return ERRCODE_FAIL;
    }
    if (uapi_pin_set_mode(SDA_PIN, PIN_MODE_2) != ERRCODE_SUCC)
    {
        osal_printk("[SCD41] SDA_PIN init failed!!!\r\n");
        return ERRCODE_FAIL;
    }

    uapi_i2c_deinit(I2C_BUS_1);
    if (uapi_i2c_master_init(I2C_BUS_1, I2C_BAUDRATE, 0) != ERRCODE_SUCC)
    {
        osal_printk("[SCD41] I2C master init failed!!!\r\n");
        return ERRCODE_FAIL;
    }

    // 确保传感器处于IDLE状态
    co2_send_i2c_command_sequence(0x3F86);  // stop_periodic_measurement
    osal_msleep(500);

    g_inited = 1;
    osal_printk("[SCD41] Init OK: I2C addr=0x%02X\r\n", I2C_ADDRESS);
    return ERRCODE_SUCC;
}

errcode_t co2_start_periodic_measurement(void)
{
    return co2_send_i2c_command_sequence(0x21B1);
}

int8_t co2_read_measurement(uint16_t *rx_buf, uint8_t rx_len)
{
    int8_t status = co2_get_data_ready_status();
    if (status == 1)
    {
        uint8_t crc_data[2]  = {0};
        uint8_t read_data[9] = {0};
        errcode_t ret = co2_read_i2c_sequence(0xEC05, read_data, rx_len);
        if (ret != ERRCODE_SUCC)
        {
            return -1;          // 读时序出错
        }

        switch (rx_len)
        {
        case 9:
            crc_data[0] = read_data[6];
            crc_data[1] = read_data[7];
            if (read_data[8] != co2_crc8(crc_data, 2))
            {
                return -2;      // CRC校验出错
            }

            rx_buf[2] = ((uint16_t)read_data[6] << 8) | (read_data[7]);
        case 6:
            crc_data[0] = read_data[3];
            crc_data[1] = read_data[4];
            if (read_data[5] != co2_crc8(crc_data, 2))
            {
                return -2;      // CRC校验出错
            }

            rx_buf[1] = ((uint16_t)read_data[3] << 8) | (read_data[4]);
        case 3:
            crc_data[0] = read_data[0];
            crc_data[1] = read_data[1];
            if (read_data[2] != co2_crc8(crc_data, 2))
            {
                return -2;      // CRC校验出错
            }

            rx_buf[0] = ((uint16_t)read_data[0] << 8) | (read_data[1]);
            break;
        default:
            return -3;          // 长度无效
        }
        return 1;               // 数据已读取
    }
    return status;              // 未准备好
}

void co2_data_convert(uint16_t *data, float *values)
{
    values[0] = data[0];
    values[1] = data[1] / 65536.0f * 175.0f - 45.0f;
    values[2] = data[2] / 65536.0f * 100.0f;

    // 湿度边界保护
    if (values[2] > 100.0f)
    {
        values[2] = 100.0f;
    }
    else if (values[2] < 0.0f)
    {
        values[2] = 0.0f;
    }
}

errcode_t co2_stop_periodic_measurement(void)
{
    errcode_t ret = co2_send_i2c_command_sequence(0x3F86);
    osal_msleep(500);
    return ret;
}

errcode_t co2_start_low_power_periodic_measurement(void)
{
    return co2_send_i2c_command_sequence(0x21AC);
}

errcode_t co2_measure_single_shot(void)
{
    errcode_t ret = co2_send_i2c_command_sequence(0x219D);
    osal_msleep(5000);
    return ret;
}

errcode_t co2_measure_single_shot_rht_only(void)
{
    errcode_t ret = co2_send_i2c_command_sequence(0x2196);
    osal_msleep(50);
    return ret;
}
