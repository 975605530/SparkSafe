/**
 * @file    motor.c
 * @brief   直流减速电机驱动（TB6612，全 GPIO 控制）
 *
 * 引脚：
 *   STBY (GPIO_00) — 待机使能，0=待机 1=使能
 *   IN1  (GPIO_02) — 方向控制 1
 *   IN2  (GPIO_03) — 方向控制 2
 *   PWMA (GPIO_10) — 输出使能，1=受控 0=关闭
 *
 * TB6612 真值表（STBY=1 PWMA=1）：
 *   IN1=0 IN2=0 → 停止
 *   IN1=1 IN2=0 → 正转（开窗）
 *   IN1=0 IN2=1 → 反转（关窗）
 *   IN1=1 IN2=1 → 制动
 */

#include "motor.h"
#include "pinctrl.h"
#include "gpio.h"
#include "soc_osal.h"

/* ==================== 硬件引脚定义 ==================== */

#define MOTOR_STBY_PIN      GPIO_00
#define MOTOR_IN1_PIN       GPIO_02
#define MOTOR_IN2_PIN       GPIO_03
#define MOTOR_PWMA_PIN      GPIO_10
#define MOTOR_PIN_MODE      PIN_MODE_0

/* 预设行程（毫秒） */
#define WINDOW_OPEN_TIME_MS   1000
#define WINDOW_CLOSE_TIME_MS  1000

/* ==================== 内部状态 ==================== */

static int g_motor_inited = 0;
static motor_dir_t g_current_dir = MOTOR_DIR_STOP;

/* ==================== 内部辅助 ==================== */

static void motor_set_gpio(uint8_t in1, uint8_t in2, uint8_t stby, uint8_t pwma)
{
    uapi_gpio_set_val(MOTOR_STBY_PIN, stby);
    uapi_gpio_set_val(MOTOR_IN1_PIN,  in1);
    uapi_gpio_set_val(MOTOR_IN2_PIN,  in2);
    uapi_gpio_set_val(MOTOR_PWMA_PIN, pwma);
}

/* ==================== 接口实现 ==================== */

errcode_t motor_init(void)
{
    if (g_motor_inited)
    {
        return ERRCODE_SUCC;
    }

    uapi_pin_init();
    uapi_gpio_init();

    /* STBY */
    errcode_t ret = uapi_pin_set_mode(MOTOR_STBY_PIN, MOTOR_PIN_MODE);
    if (ret != ERRCODE_SUCC)
    {
        osal_printk("[Motor] STBY pin mode failed! ret=%d\r\n", ret);
        return ret;
    }
    uapi_gpio_set_dir(MOTOR_STBY_PIN, GPIO_DIRECTION_OUTPUT);

    /* IN1 */
    ret = uapi_pin_set_mode(MOTOR_IN1_PIN, MOTOR_PIN_MODE);
    if (ret != ERRCODE_SUCC)
    {
        osal_printk("[Motor] IN1 pin mode failed! ret=%d\r\n", ret);
        return ret;
    }
    uapi_gpio_set_dir(MOTOR_IN1_PIN, GPIO_DIRECTION_OUTPUT);

    /* IN2 */
    ret = uapi_pin_set_mode(MOTOR_IN2_PIN, MOTOR_PIN_MODE);
    if (ret != ERRCODE_SUCC)
    {
        osal_printk("[Motor] IN2 pin mode failed! ret=%d\r\n", ret);
        return ret;
    }
    uapi_gpio_set_dir(MOTOR_IN2_PIN, GPIO_DIRECTION_OUTPUT);

    /* PWMA（输出使能，GPIO 模式固定高 = 100% 占空比） */
    ret = uapi_pin_set_mode(MOTOR_PWMA_PIN, MOTOR_PIN_MODE);
    if (ret != ERRCODE_SUCC)
    {
        osal_printk("[Motor] PWMA pin mode failed! ret=%d\r\n", ret);
        return ret;
    }
    uapi_gpio_set_dir(MOTOR_PWMA_PIN, GPIO_DIRECTION_OUTPUT);

    /* 初始：待机（STBY=0, IN1=0, IN2=0, PWMA=0） */
    motor_set_gpio(GPIO_LEVEL_LOW, GPIO_LEVEL_LOW, GPIO_LEVEL_LOW, GPIO_LEVEL_LOW);

    g_motor_inited = 1;
    g_current_dir = MOTOR_DIR_STOP;
    osal_printk("[Motor] Init OK: TB6612 (STBY=%d IN1=%d IN2=%d PWMA=%d)\r\n",
                MOTOR_STBY_PIN, MOTOR_IN1_PIN, MOTOR_IN2_PIN, MOTOR_PWMA_PIN);
    return ERRCODE_SUCC;
}

errcode_t motor_run(motor_dir_t dir, uint32_t duration_ms)
{
    if (!g_motor_inited)
    {
        return ERRCODE_FAIL;
    }

    osal_printk("[Motor] Run dir=%d duration=%dms\r\n", dir, duration_ms);

    switch (dir)
    {
    case MOTOR_DIR_CLOSE:
        motor_set_gpio(GPIO_LEVEL_HIGH, GPIO_LEVEL_LOW,
                        GPIO_LEVEL_HIGH, GPIO_LEVEL_HIGH);
        break;
    case MOTOR_DIR_OPEN:
        motor_set_gpio(GPIO_LEVEL_LOW, GPIO_LEVEL_HIGH,
                        GPIO_LEVEL_HIGH, GPIO_LEVEL_HIGH);
        break;
    case MOTOR_DIR_BRAKE:
        motor_set_gpio(GPIO_LEVEL_HIGH, GPIO_LEVEL_HIGH,
                        GPIO_LEVEL_HIGH, GPIO_LEVEL_HIGH);
        break;
    case MOTOR_DIR_STOP:
    default:
        motor_stop();
        return ERRCODE_SUCC;
    }

    g_current_dir = dir;

    if (duration_ms > 0)
    {
        osal_msleep(duration_ms);
        motor_stop();
    }

    return ERRCODE_SUCC;
}

errcode_t motor_stop(void)
{
    if (!g_motor_inited)
    {
        return ERRCODE_FAIL;
    }

    /* STBY=1, IN1=0, IN2=0, PWMA=1：自由滑行停止 */
    motor_set_gpio(GPIO_LEVEL_LOW, GPIO_LEVEL_LOW,
                    GPIO_LEVEL_HIGH, GPIO_LEVEL_HIGH);

    g_current_dir = MOTOR_DIR_STOP;
    osal_printk("[Motor] Stopped (coast).\r\n");
    return ERRCODE_SUCC;
}

errcode_t motor_brake(void)
{
    if (!g_motor_inited)
    {
        return ERRCODE_FAIL;
    }

    /* STBY=1, IN1=1, IN2=1, PWMA=1：电机制动刹车 */
    motor_set_gpio(GPIO_LEVEL_HIGH, GPIO_LEVEL_HIGH,
                    GPIO_LEVEL_HIGH, GPIO_LEVEL_HIGH);

    g_current_dir = MOTOR_DIR_BRAKE;
    osal_printk("[Motor] Brake.\r\n");
    return ERRCODE_SUCC;
}

errcode_t motor_standby(void)
{
    if (!g_motor_inited)
    {
        return ERRCODE_FAIL;
    }

    /* STBY=0, PWMA=0：待机（忽略 IN1/IN2） */
    motor_set_gpio(GPIO_LEVEL_LOW, GPIO_LEVEL_LOW,
                    GPIO_LEVEL_LOW, GPIO_LEVEL_LOW);

    g_current_dir = MOTOR_DIR_STOP;
    osal_printk("[Motor] Standby.\r\n");
    return ERRCODE_SUCC;
}

errcode_t motor_auto_open_window(void)
{
    osal_printk("[Motor] Auto open window...\r\n");
    return motor_run(MOTOR_DIR_OPEN, WINDOW_OPEN_TIME_MS);
}

errcode_t motor_auto_close_window(void)
{
    osal_printk("[Motor] Auto close window...\r\n");
    return motor_run(MOTOR_DIR_CLOSE, WINDOW_CLOSE_TIME_MS);
}
