/**
 * @file    wifi.c
 * @brief   WiFi + MQTT 华为云 IoT 通信驱动
 *
 * WiFi STA 连接手机热点 → MQTT 接入华为云 IoT 平台。
 * QoS 0（发完即忘）+ 自动重连，与雷达 SoftAP 共用射频。
 */

#include "wifi.h"
#include "soc_osal.h"
#include "los_memory.h"
#include <stdio.h>
#include <string.h>
#include "MQTTClient.h"
#include "lwip/netifapi.h"
#include "wifi_hotspot.h"
#include "wifi_hotspot_config.h"
#include "cmsis_os2.h"

/* ==================== WiFi STA 常量 ==================== */

#define WIFI_IFNAME_MAX_SIZE    16
#define WIFI_MAX_SSID_LEN       33
#define WIFI_SCAN_AP_LIMIT      64
#define WIFI_MAC_LEN            6
#define WIFI_TAG                "[WiFi STA]"
#define WIFI_NOT_AVAILABLE      0
#define WIFI_AVAILABLE          1
#define WIFI_GET_IP_MAX_COUNT   300

/* ==================== MQTT 任务常量 ==================== */

#define MQTT_TASK_PRIO          24
#define MQTT_TASK_STACK_SIZE    0x2000
#define MQTT_QOS                 0           /**< QoS 0：发完即忘，不与射频争 PUBACK */
#define MSG_MAX_LEN             512
#define MSG_QUEUE_SIZE           8

/* ==================== 属性上报 JSON 模板 ==================== */

#define JSON_FMT_SENSOR \
    "{\"services\":[{\"service_id\":\"%s\"," \
    "\"properties\":{" \
    "\"CO2\":\"%d\"," \
    "\"temperature\":\"%d.%d\"," \
    "\"humidity\":\"%d\"," \
    "\"level\":\"%s\"," \
    "\"child\":%d," \
    "\"alarm\":%d," \
    "\"window\":%d}}]}"

/* ==================== 内部消息类型 ==================== */

typedef enum {
    WIFI_MSG_PUBLISH = 1,
    WIFI_MSG_STOP    = 2,
} wifi_msg_type_t;

typedef struct {
    wifi_msg_type_t type;
    char            payload[MSG_MAX_LEN];
} wifi_msg_t;

#define WIFI_MSG_ITEM_SIZE  sizeof(wifi_msg_t)

/* ==================== 内部状态 ==================== */

static int g_inited         = 0;
static int g_wifi_ready     = 0;
static int g_mqtt_ready     = 0;
static int g_target_channel = 0;

static unsigned long g_msg_queue;
static MQTTClient g_mqtt_client;

/* ==================== WiFi STA 事件回调 ==================== */

static int g_wifi_state = 0;

enum {
    WIFI_STATE_INIT = 0,
    WIFI_STATE_SCANNING,
    WIFI_STATE_SCAN_DONE,
    WIFI_STATE_FOUND_TARGET,
    WIFI_STATE_CONNECTING,
    WIFI_STATE_CONNECT_DONE,
    WIFI_STATE_GET_IP,
};

static void wifi_scan_state_changed(int state, int size)
{
    (void)state;
    (void)size;
    osal_printk("%s Scan done.\r\n", WIFI_TAG);
    g_wifi_state = WIFI_STATE_SCAN_DONE;
}

static void wifi_connection_changed(int state, const wifi_linked_info_stru *info, int reason_code)
{
    (void)info;
    (void)reason_code;

    if (state == WIFI_NOT_AVAILABLE)
    {
        osal_printk("%s Connect fail, retry...\r\n", WIFI_TAG);
        g_wifi_state = WIFI_STATE_INIT;
        g_wifi_ready = 0;   /* STA 失联 → LED 应提示 WiFi 未就绪 */
    }
    else
    {
        osal_printk("%s Connect success.\r\n", WIFI_TAG);
        g_wifi_state = WIFI_STATE_CONNECT_DONE;
        g_wifi_ready = 1;   /* STA 恢复 → 等下 MQTT 重连就全绿 */
    }
}

static wifi_event_stru g_wifi_event_cb = {
    .wifi_event_connection_changed = wifi_connection_changed,
    .wifi_event_scan_state_changed = wifi_scan_state_changed,
};

/* ==================== WiFi STA 连接 ==================== */

static int wifi_match_network(wifi_sta_config_stru *cfg, const char *ssid, const char *psk)
{
    uint32_t num = WIFI_SCAN_AP_LIMIT;
    uint32_t scan_len = sizeof(wifi_scan_info_stru) * WIFI_SCAN_AP_LIMIT;
    wifi_scan_info_stru *result = osal_kmalloc(scan_len, OSAL_GFP_ATOMIC);
    if (result == NULL)
    {
        return -1;
    }
    (void)memset(result, 0, scan_len);

    if (wifi_sta_get_scan_info(result, &num) != 0)
    {
        osal_kfree(result);
        return -1;
    }

    int found = 0;
    for (uint32_t i = 0; i < num; i++)
    {
        if (strlen(ssid) == strlen(result[i].ssid) &&
            memcmp(ssid, result[i].ssid, strlen(ssid)) == 0)
        {
            found = 1;
            (void)memcpy(cfg->ssid, ssid, strlen(ssid));
            (void)memcpy(cfg->bssid, result[i].bssid, WIFI_MAC_LEN);
            cfg->security_type = result[i].security_type;
            g_target_channel = result[i].channel_num;
            osal_printk("%s Found '%s' on channel %d\r\n", WIFI_TAG, ssid, g_target_channel);
            break;
        }
    }

    osal_kfree(result);
    if (!found)
    {
        return -1;
    }

    (void)memcpy(cfg->pre_shared_key, psk, strlen(psk));
    cfg->ip_type = 1;
    return 0;
}

static int wifi_do_sta_connect(const char *ssid, const char *psk)
{
    if (wifi_register_event_cb(&g_wifi_event_cb) != 0)
    {
        osal_printk("%s Event callback register fail.\r\n", WIFI_TAG);
        return -1;
    }

    while (wifi_is_wifi_inited() == 0)
    {
        osal_msleep(100);
    }
    osal_printk("%s WiFi init ok.\r\n", WIFI_TAG);

    if (wifi_sta_enable() != 0)
    {
        osal_printk("%s STA enable fail.\r\n", WIFI_TAG);
        return -1;
    }

    /* 启用 STA 自动重连：永不放弃（65535 次 ≈ 30 天） */
    wifi_sta_set_reconnect_policy(1, 30, 10, 65535);

    char ifname[WIFI_IFNAME_MAX_SIZE + 1] = "wlan0";
    wifi_sta_config_stru expected_bss = {0};
    struct netif *netif_p = NULL;
    uint32_t wait_count = 0;
    uint32_t scan_retries = 0;

    g_wifi_state = WIFI_STATE_INIT;

    do
    {
        osal_msleep(10);

        if (g_wifi_state == WIFI_STATE_INIT)
        {
            if (scan_retries >= 3)
            {
                osal_printk("%s Scan retry exhausted, give up.\r\n", WIFI_TAG);
                wifi_sta_disable();
                return -1;
            }
            scan_retries++;
            osal_printk("%s Scan start.\r\n", WIFI_TAG);
            g_wifi_state = WIFI_STATE_SCANNING;
            if (wifi_sta_scan() != 0)
            {
                g_wifi_state = WIFI_STATE_INIT;
            }
        }
        else if (g_wifi_state == WIFI_STATE_SCAN_DONE)
        {
            if (wifi_match_network(&expected_bss, ssid, psk) != 0)
            {
                osal_printk("%s AP '%s' not found, retry...\r\n", WIFI_TAG, ssid);
                g_wifi_state = WIFI_STATE_INIT;
            }
            else
            {
                g_wifi_state = WIFI_STATE_FOUND_TARGET;
            }
        }
        else if (g_wifi_state == WIFI_STATE_FOUND_TARGET)
        {
            osal_printk("%s Connecting to %s...\r\n", WIFI_TAG, ssid);
            g_wifi_state = WIFI_STATE_CONNECTING;
            if (wifi_sta_connect(&expected_bss) != 0)
            {
                g_wifi_state = WIFI_STATE_INIT;
            }
        }
        else if (g_wifi_state == WIFI_STATE_CONNECT_DONE)
        {
            osal_printk("%s DHCP start.\r\n", WIFI_TAG);
            g_wifi_state = WIFI_STATE_GET_IP;
            netif_p = netifapi_netif_find(ifname);
            if (netif_p == NULL || netifapi_dhcp_start(netif_p) != 0)
            {
                osal_printk("%s DHCP start fail.\r\n", WIFI_TAG);
                g_wifi_state = WIFI_STATE_INIT;
            }
        }
        else if (g_wifi_state == WIFI_STATE_GET_IP)
        {
            if (!ip_addr_isany(&(netif_p->ip_addr)) && wait_count <= WIFI_GET_IP_MAX_COUNT)
            {
                osal_printk("%s DHCP success.\r\n", WIFI_TAG);
                break;
            }

            wait_count++;
            if (wait_count > WIFI_GET_IP_MAX_COUNT)
            {
                osal_printk("%s DHCP timeout.\r\n", WIFI_TAG);
                wait_count = 0;
                g_wifi_state = WIFI_STATE_INIT;
            }
        }
    } while (1);

    g_wifi_ready = 1;
    osal_printk("%s STA ready: SSID=%s\r\n", WIFI_TAG, ssid);
    return 0;
}

/* ==================== MQTT 回调 ==================== */

static void mqtt_conn_lost(void *context, char *cause)
{
    (void)context;
    osal_printk("[WiFi MQTT] Connection lost: %s\r\n", cause);
    g_mqtt_ready = 0;
}

/* ==================== MQTT 连接 ==================== */

extern int MQTTClient_init(void);

static int mqtt_connect(void)
{
    MQTTClient_connectOptions conn_opts = MQTTClient_connectOptions_initializer;
    int rc;

    osal_printk("[WiFi MQTT] Connecting to Huawei Cloud...\r\n");

    MQTTClient_init();
    MQTTClient_create(&g_mqtt_client, CLOUD_BROKER_ADDR, CLOUD_DEVICE_ID,
                      MQTTCLIENT_PERSISTENCE_NONE, NULL);

    conn_opts.keepAliveInterval = 120;
    conn_opts.cleansession = 1;
    conn_opts.username = CLOUD_USERNAME;
    conn_opts.password = CLOUD_PASSWORD;

    MQTTClient_setCallbacks(g_mqtt_client, NULL, mqtt_conn_lost,
                            NULL, NULL);

    rc = MQTTClient_connect(g_mqtt_client, &conn_opts);
    if (rc != MQTTCLIENT_SUCCESS)
    {
        osal_printk("[WiFi MQTT] Connect fail, rc=%d\r\n", rc);
        return -1;
    }

    osal_printk("[WiFi MQTT] Connected.\r\n");
    return 0;
}

/* ==================== MQTT 工作线程 ==================== */

static int mqtt_task(void *arg)
{
    (void)arg;

    wifi_msg_t *msg = osal_kmalloc(WIFI_MSG_ITEM_SIZE, 0);
    if (msg == NULL)
    {
        return -1;
    }
    (void)memset(msg, 0, WIFI_MSG_ITEM_SIZE);

    char report_topic[128];
    (void)snprintf(report_topic, sizeof(report_topic),
                   "$oc/devices/%s/sys/properties/report",
                   CLOUD_USERNAME);

    uint32_t debug_count = 0;

    while (1)
    {
        uint32_t size = WIFI_MSG_ITEM_SIZE;
        int ret = osal_msg_queue_read_copy(g_msg_queue, msg, &size, OSAL_WAIT_FOREVER);
        if (ret != 0)
        {
            continue;
        }

        debug_count++;

        if (msg->type == WIFI_MSG_STOP)
        {
            osal_printk("[WiFi MQTT] Task stopping.\r\n");
            break;
        }

        if (msg->type == WIFI_MSG_PUBLISH)
        {
            /* 每 3 条消息打印一次 WiFi 连接状态 */
            if (debug_count % 3 == 0)
            {
                osal_printk("[WiFi DBG] mqtt_ready=%d\r\n", g_mqtt_ready);

                /* 查看 STA 是否还连着手机热点 */
                wifi_linked_info_stru ap_info;
                memset(&ap_info, 0, sizeof(ap_info));
                if (wifi_sta_get_ap_info(&ap_info) == ERRCODE_SUCC)
                {
                    osal_printk("[WiFi DBG] STA state=%d rssi=%d\r\n",
                                ap_info.conn_state, ap_info.rssi);
                }
                else
                {
                    osal_printk("[WiFi DBG] wifi_sta_get_ap_info FAIL\r\n");
                }
            }
            /* 自动重连 */
            if (!g_mqtt_ready)
            {
                osal_printk("[WiFi MQTT] Reconnecting...\r\n");
                MQTTClient_destroy(&g_mqtt_client);
                if (mqtt_connect() == 0)
                {
                    g_mqtt_ready = 1;
                    osal_printk("[WiFi MQTT] Reconnected.\r\n");
                }
                else
                {
                    osal_printk("[WiFi MQTT] Reconnect fail, skip this msg.\r\n");
                    continue;
                }
            }

            MQTTClient_message pubmsg = MQTTClient_message_initializer;
            pubmsg.payload = msg->payload;
            pubmsg.payloadlen = (int)strlen(msg->payload);
            pubmsg.qos = MQTT_QOS;
            pubmsg.retained = 0;

            int rc = MQTTClient_publishMessage(g_mqtt_client, report_topic, &pubmsg, NULL);
            if (rc == MQTTCLIENT_SUCCESS)
            {
                osal_printk("[WiFi MQTT] Published OK.\r\n");
            }
            else
            {
                osal_printk("[WiFi MQTT] Publish fail, rc=%d\r\n", rc);
            }
        }
    }

    osal_kfree(msg);
    return 0;
}

static void mqtt_task_start(void)
{
    osal_task *task_handle = NULL;
    osal_kthread_lock();
    task_handle = osal_kthread_create((osal_kthread_handler)mqtt_task, 0,
                                      "MqttTask", MQTT_TASK_STACK_SIZE);
    if (task_handle != NULL)
    {
        osal_kthread_set_priority(task_handle, MQTT_TASK_PRIO);
        osal_kfree(task_handle);
    }
    osal_kthread_unlock();
}

/* ==================== 接口实现 ==================== */

errcode_t spark_wifi_init(const char *ssid, const char *password)
{
    if (g_inited)
    {
        return ERRCODE_SUCC;
    }

    osal_printk("[WiFi] Init: SSID=%s\r\n", ssid);

    if (osal_msg_queue_create("wifi_q", MSG_QUEUE_SIZE, &g_msg_queue, 0, WIFI_MSG_ITEM_SIZE) != OSAL_SUCCESS)
    {
        osal_printk("[WiFi] Queue create fail!\r\n");
        return ERRCODE_FAIL;
    }

    if (wifi_do_sta_connect(ssid, password) != 0)
    {
        osal_printk("[WiFi] STA connect fail!\r\n");
        return ERRCODE_FAIL;
    }

    if (mqtt_connect() != 0)
    {
        osal_printk("[WiFi] MQTT connect fail!\r\n");
        g_wifi_ready = 0;
        return ERRCODE_FAIL;
    }

    g_mqtt_ready = 1;
    mqtt_task_start();

    g_inited = 1;
    osal_printk("[WiFi] Init OK: WiFi + MQTT ready.\r\n");
    return ERRCODE_SUCC;
}

errcode_t spark_wifi_deinit(void)
{
    if (!g_inited)
    {
        return ERRCODE_SUCC;
    }

    wifi_msg_t *msg = osal_kmalloc(WIFI_MSG_ITEM_SIZE, 0);
    if (msg != NULL)
    {
        (void)memset(msg, 0, WIFI_MSG_ITEM_SIZE);
        msg->type = WIFI_MSG_STOP;
        osal_msg_queue_write_copy(g_msg_queue, msg, WIFI_MSG_ITEM_SIZE, OSAL_WAIT_FOREVER);
        osal_kfree(msg);
    }

    MQTTClient_disconnect(g_mqtt_client, 1000);
    MQTTClient_destroy(&g_mqtt_client);
    wifi_sta_disable();

    g_inited     = 0;
    g_wifi_ready = 0;
    g_mqtt_ready = 0;

    osal_printk("[WiFi] Deinit OK.\r\n");
    return ERRCODE_SUCC;
}

int wifi_is_connected(void)
{
    return (g_wifi_ready && g_mqtt_ready) ? 1 : 0;
}

int wifi_get_target_channel(void)
{
    return (g_target_channel > 0) ? g_target_channel : 6;
}

errcode_t wifi_push_data(risk_level_t level, const sensor_data_t *data,
                          int has_child, int alarm_on, int window_open)
{
    /* 断连也不拦截，让消息入队触发自动重连 */
    if (data == NULL)
    {
        return ERRCODE_INVALID_PARAM;
    }

    const char *level_str = "safe";
    switch (level)
    {
    case RISK_LEVEL_CAUTION:  level_str = "caution";  break;
    case RISK_LEVEL_WARNING:  level_str = "warning";  break;
    case RISK_LEVEL_CRITICAL: level_str = "critical"; break;
    default: break;
    }

    int co2_int       = (int)(data->co2_ppm + 0.5f);
    int sht40_t_val   = (int)(data->sht40_temperature_c * 10.0f);
    int sht40_t_int   = sht40_t_val / 10;
    int sht40_t_dec   = (sht40_t_val < 0 ? -sht40_t_val : sht40_t_val) % 10;
    int sht40_h_val   = (int)(data->sht40_humidity_pct + 0.5f);

    wifi_msg_t *msg = osal_kmalloc(WIFI_MSG_ITEM_SIZE, 0);
    if (msg == NULL)
    {
        return ERRCODE_MALLOC;
    }
    (void)memset(msg, 0, WIFI_MSG_ITEM_SIZE);

    msg->type = WIFI_MSG_PUBLISH;

    int len = snprintf(msg->payload, MSG_MAX_LEN, JSON_FMT_SENSOR,
                       CLOUD_SERVICE_ID,
                       co2_int,
                       sht40_t_int, sht40_t_dec,
                       sht40_h_val,
                       level_str,
                       has_child,
                       alarm_on,
                       window_open);
    if (len < 0)
    {
        osal_kfree(msg);
        return ERRCODE_FAIL;
    }

    osal_printk("[WiFi] Push: %s\r\n", msg->payload);

    uint32_t ret = osal_msg_queue_write_copy(g_msg_queue, msg, WIFI_MSG_ITEM_SIZE, OSAL_WAIT_FOREVER);
    osal_kfree(msg);

    return (ret == 0) ? ERRCODE_SUCC : ERRCODE_FAIL;
}
