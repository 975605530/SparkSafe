/**
 * @file    radar.c
 * @brief   毫米波雷达传感器驱动
 *
 * 通过 WiFi SoftAP 与雷达模组通信，检测车内人体存在。
 * 检测结果通过回调推送、串口打印。
 *
 * 重要：SoftAP 在 init 阶段一次开启后持续运行，不随 start/stop 开关。
 *       start/stop 只控制雷达探测算法（RF 脉冲），避免脉冲干扰 MQTT 接收。
 */

#include "radar.h"
#include "wifi.h"
#include "soc_osal.h"
#include <string.h>
#include "wifi_hotspot.h"
#include "lwip/netifapi.h"
#include "radar_service.h"
#include "cmsis_os2.h"

/* ==================== 内部状态 ==================== */

static int g_inited           = 0;
static int g_started          = 0;
static int g_radar_triggered  = 0;

/* ==================== 内部辅助：WiFi SoftAP ==================== */

static int radar_start_softap(void)
{
    softap_config_stru softap_config = {0};
    (void)memcpy(softap_config.ssid, "abcdef", strlen("abcdef"));
    (void)memcpy(softap_config.pre_shared_key, "12345678", strlen("12345678"));
    softap_config.security_type = WIFI_SEC_TYPE_WPA2PSK;
    softap_config.channel_num   = wifi_get_target_channel();
    softap_config.wifi_psk_type = 0;

    if (wifi_softap_enable(&softap_config))
    {
        osal_printk("[Radar] SoftAP enable fail!\r\n");
        return -1;
    }

    struct netif *netif_p = netif_find("ap0");
    ip4_addr_t ip, mask, gw;
    IP4_ADDR(&ip, 192, 168, 130, 1);
    IP4_ADDR(&mask, 255, 255, 255, 0);
    IP4_ADDR(&gw, 192, 168, 130, 1);

    netifapi_netif_set_addr(netif_p, &ip, &mask, &gw);
    netifapi_dhcps_start(netif_p, NULL, 0);

    osal_printk("[Radar] SoftAP started: SSID=abcdef CH=%d\r\n", softap_config.channel_num);
    return 0;
}

/* ==================== 雷达结果回调 ==================== */

static void radar_callback(radar_result_t *res)
{
    g_radar_triggered = res->is_human_presence;

    if (res->is_human_presence == 1)
    {
        if (res->lower_boundary == 0 && res->upper_boundary == 50)
        {
            osal_printk("[Radar] 有人！距离：非常近 (< 0.5m)\r\n");
        }
        else if (res->lower_boundary == 0 && res->upper_boundary == 100)
        {
            osal_printk("[Radar] 有人！距离：1 米内\r\n");
        }
        else if (res->lower_boundary == 100 && res->upper_boundary == 200)
        {
            osal_printk("[Radar] 有人！距离：1 ~ 2 米\r\n");
        }
        else if (res->lower_boundary == 200 && res->upper_boundary == 600)
        {
            osal_printk("[Radar] 有人！距离：2 ~ 6 米\r\n");
        }
        else
        {
            osal_printk("[Radar] 有人！距离范围：%u ~ %u cm\r\n",
                        res->lower_boundary, res->upper_boundary);
        }
    }
    else
    {
        osal_printk("[Radar] 无人\r\n");
    }
}

/* ==================== 接口实现 ==================== */

errcode_t radar_init(void)
{
    if (g_inited)
    {
        return ERRCODE_SUCC;
    }

    osal_msleep(500);  /* 等待雷达模组上电稳定 */

    /* SoftAP 在 init 阶段一次开启，持续运行整个生命周期。
       start/stop 不再碰 SoftAP，只控制雷达探测算法。 */
    if (radar_start_softap() != 0)
    {
        osal_printk("[Radar] SoftAP init fail!\r\n");
        return ERRCODE_FAIL;
    }

    uapi_radar_register_result_cb(radar_callback);
    uapi_radar_set_delay_time(8);

    radar_sel_para_t sel_para =
    {
        .height       = RADAR_HEIGHT_1M,
        .scenario     = RADAR_SCENARIO_TYPE_HOME,
        .material     = RADAR_MATERIAL_PLATSIC,
        .fusion_track = 1,
        .fusion_ai    = 1
    };
    uapi_radar_select_alg_para(&sel_para);

    g_inited = 1;
    osal_printk("[Radar] Init OK (not started).\r\n");
    return ERRCODE_SUCC;
}

errcode_t radar_start(void)
{
    if (!g_inited)
    {
        return ERRCODE_FAIL;
    }
    if (g_started)
    {
        return ERRCODE_SUCC;
    }

    uapi_radar_set_status(RADAR_STATUS_START);
    g_started = 1;
    osal_printk("[Radar] Started.\r\n");
    return ERRCODE_SUCC;
}

errcode_t radar_stop(void)
{
    if (!g_inited || !g_started)
    {
        return ERRCODE_SUCC;
    }

    uapi_radar_set_status(RADAR_STATUS_STOP);
    g_started = 0;
    g_radar_triggered = 0;
    osal_printk("[Radar] Stopped.\r\n");
    return ERRCODE_SUCC;
}

int radar_is_triggered(void)
{
    return g_radar_triggered;
}

errcode_t radar_deinit(void)
{
    if (!g_inited)
    {
        return ERRCODE_SUCC;
    }

    if (g_started)
    {
        uapi_radar_set_status(RADAR_STATUS_STOP);
    }
    wifi_softap_disable();

    g_inited          = 0;
    g_started         = 0;
    g_radar_triggered = 0;
    osal_printk("[Radar] Deinit OK.\r\n");
    return ERRCODE_SUCC;
}
