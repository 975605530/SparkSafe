/**
 * @file    pir.c
 * @brief   人体红外 PIR 传感器驱动（GPIO 数字输入）
 *
 * PIR 模块内部含比较器，输出为 CMOS 电平：
 *   无人 → 低电平 (GPIO_LEVEL_LOW)
 *   有人 → 高电平 (GPIO_LEVEL_HIGH)
 */

#include "pir.h"
#include "pinctrl.h"
#include "gpio.h"
#include "soc_osal.h"

/* ==================== 硬件定义 ==================== */

#define PIR_GPIO_PIN        GPIO_12
#define PIR_GPIO_PIN_MODE   PIN_MODE_0

/* ==================== 内部状态 ==================== */

static int g_inited = 0;

/* ==================== 接口实现 ==================== */

errcode_t pir_init(void)
{
    if (g_inited)
    {
        return ERRCODE_SUCC;
    }

    uapi_pin_init();
    uapi_gpio_init();

    uapi_pin_set_mode(PIR_GPIO_PIN, PIR_GPIO_PIN_MODE);
    uapi_gpio_set_dir(PIR_GPIO_PIN, GPIO_DIRECTION_INPUT);
    uapi_pin_set_pull(PIR_GPIO_PIN, PIN_PULL_TYPE_DOWN);  /* 默认下拉 → 无人 */

    g_inited = 1;
    osal_printk("[PIR] Init OK: pin=GPIO_%d\r\n", PIR_GPIO_PIN);
    return ERRCODE_SUCC;
}

/**
 * @brief PIR 高电平有效：有人 → 输出拉高
 */
int pir_is_triggered(void)
{
    gpio_level_t level = uapi_gpio_get_val(PIR_GPIO_PIN);

    /* LOW = 有人触发 */
    return (level == GPIO_LEVEL_HIGH) ? 1 : 0;
}
