/**
 * @file    led_service.c
 * @brief   Guard 端三色 LED 指示灯服务
 *
 * 根据星闪和 WiFi 连接状态自动切换灯效。
 * 不涉及传感器数据或告警判定，纯状态显示。
 */

#include "led_service.h"
#include "tricolored.h"
#include "soc_osal.h"

/* ==================== 内部状态 ==================== */

static int g_initialized = 0;
static uint8_t g_blink_toggle = 0;

/* ==================== 接口实现 ==================== */

errcode_t led_service_init(void)
{
    if (g_initialized)
    {
        return ERRCODE_SUCC;
    }

    tricolored_init();

    g_initialized = 1;
    return ERRCODE_SUCC;
}

void led_service_update(int near_link_ready, int wifi_ready)
{
    if (!g_initialized) return;

    g_blink_toggle++;

    if (near_link_ready && wifi_ready)
    {
        /* 全部就绪：灭灯 */
        led_off();
    }
    else if (!near_link_ready && !wifi_ready)
    {
        /* 两个都没连上：蓝色和红色交替亮 */
        if (g_blink_toggle & 1)
        {
            blue_led();
        }
        else
        {
            red_led();
        }
    }
    else if (!near_link_ready)
    {
        /* 只等星闪：蓝色闪 */
        if (g_blink_toggle & 1)
        {
            blue_led();
        }
        else
        {
            led_off();
        }
    }
    else /* !wifi_ready */
    {
        /* 只等 WiFi：红色闪 */
        if (g_blink_toggle & 1)
        {
            red_led();
        }
        else
        {
            led_off();
        }
    }
}

/* ==================== 瞬时提示（阻塞） ==================== */

void led_indicate_ready(void)
{
    /* 绿闪 3 次：亮 300ms + 灭 200ms，跟 Alert 一致 */
    tricolored_flash(0x00, 0xFF, 0x00, 300, 3);
}

void led_indicate_enter_monitor(void)
{
    green_led();
    osal_msleep(1000);
    led_off();
}

void led_indicate_red_1s(void)
{
    red_led();
    osal_msleep(1000);
    led_off();
}

void led_indicate_blue_1s(void)
{
    blue_led();
    osal_msleep(1000);
    led_off();
}
