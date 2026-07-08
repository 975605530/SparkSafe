/**
 * @file    action_service.c
 * @brief   告警执行服务
 *
 * 根据风险等级执行告警动作：
 *   SAFE:     本地不动，云端不发，MQTT 不入队
 *   CAUTION:  本地不动，云端短信通知家长（MQTT alarm=1）
 *   WARNING:  星闪→Alert蜂鸣器 + 云端短信
 *   CRITICAL: 星闪→Alert蜂鸣器 + 云端短信 + 电机开窗
 *
 * 关键行为：
 *   - 云端短信标记（g_cloud_alarm）与 Alert 蜂鸣器（g_buzzer_alarm）独立控制
 *   - 风险降级时自动取消对应动作（CRIT→WARN 关窗、WARN→SAFE 停蜂鸣器）
 *   - MQTT 统一 60 秒节流一次
 *     （避免传感器在阈值附近抖动时反复触发 MQTT 发送 → 雷达重启 → 射频冲突）
 */

#include "action_service.h"
#include "wifi.h"
#include "nearlink.h"
#include "soc_osal.h"
#include "los_tick.h"

/* ==================== MQTT 推送间隔（毫秒） ==================== */

#define MQTT_INTERVAL_ALL_MS        60000   /**< 统一 60 秒推送一次 */

/* ==================== 内部状态 ==================== */

static int g_initialized    = 0;
static int g_wifi_ready     = 0;
static int g_buzzer_alarm   = 0;   /**< Alert 蜂鸣器是否激活（星闪 ALARM_ON/OFF） */
static int g_cloud_alarm    = 0;   /**< 云端短信告警标记（MQTT 上报 alarm 字段） */
static int g_window_active  = 0;   /**< 开窗指令是否已发送 */
static risk_level_t g_current_level = RISK_LEVEL_SAFE;

/* MQTT 推送节流：初值设为"很久以前"，保证上电后第一次立即推送一次 */
static uint32_t g_last_mqtt_time = (uint32_t)(0 - MQTT_INTERVAL_ALL_MS);

/* ==================== 内部辅助：星闪指令 ==================== */

/**
 * @brief 构建并发送星闪指令帧（带 CRC）
 *
 * 仅在服务就绪时发送，未就绪则跳过并打印警告。
 */
static errcode_t action_send_nearlink_cmd(nearlink_cmd_t cmd)
{
    if (!nearlink_is_service_ready())
    {
        osal_printk("[ActionSvc] NearLink not ready, skip cmd=0x%02X\r\n", cmd);
        return ERRCODE_FAIL;
    }

    nearlink_frame_t frame = {0};
    frame.cmd = (uint8_t)cmd;
    frame.len = 0;
    protocol_frame_seal(&frame);

    return nearlink_send_frame(&frame);
}

/* ==================== 内部辅助：MQTT 节流判断 ==================== */

/**
 * @brief 检查 MQTT 推送是否应该放行
 *
 * 放行规则：统一按固定间隔节流，不因等级变化绕过。
 * Alert 蜂鸣器/开窗由星闪指令单独立即触发，不依赖本判断，
 * 所以真正紧急的告警反应不会被延迟——只有云端上报会延迟最多 60 秒。
 *
 * @param level 当前风险等级（未使用，保留参数以兼容调用方式）
 * @return 1=应该推送，0=跳过
 */
static int action_should_push_mqtt(risk_level_t level)
{
    (void)level;

    if (!g_wifi_ready)
    {
        return 0;
    }

    uint32_t now = (uint32_t)LOS_Tick2MS((uint32_t)LOS_TickCountGet());

    if (now - g_last_mqtt_time >= MQTT_INTERVAL_ALL_MS)
    {
        g_last_mqtt_time = now;
        return 1;
    }

    return 0;
}

/* ==================== 内部辅助：MQTT 推送 ==================== */

/**
 * @brief 执行一次 MQTT 数据推送（封装 wifi_push_data）
 */
static void action_do_mqtt_push(risk_level_t level, const sensor_data_t *data, int has_child)
{
    if (!data)
    {
        return;
    }

    errcode_t ret = wifi_push_data(level, data, has_child, g_cloud_alarm, g_window_active);
    if (ret != ERRCODE_SUCC)
    {
        osal_printk("[ActionSvc] MQTT push fail: 0x%x\r\n", ret);
    }
}

/* ==================== 接口实现 ==================== */

errcode_t action_service_init(void)
{
    if (g_initialized)
    {
        return ERRCODE_SUCC;
    }

    nearlink_init();

    g_initialized    = 1;
    g_buzzer_alarm   = 0;
    g_cloud_alarm    = 0;
    g_window_active  = 0;
    g_current_level  = RISK_LEVEL_SAFE;

    osal_printk("[ActionSvc] Initialized.\r\n");
    return ERRCODE_SUCC;
}

errcode_t action_service_connect_wifi(const char *ssid, const char *password,
                                       const char *broker_uri, const char *client_id)
{
    (void)broker_uri;
    (void)client_id;

    errcode_t ret = spark_wifi_init(ssid, password);
    if (ret != ERRCODE_SUCC)
    {
        osal_printk("[ActionSvc] WiFi init failed! ret=0x%x\r\n", ret);
        return ret;
    }

    /* spark_wifi_init 内部已包含 WiFi STA + MQTT 连接 */
    g_wifi_ready = wifi_is_connected();
    if (g_wifi_ready)
    {
        osal_printk("[ActionSvc] WiFi + MQTT ready.\r\n");
    }
    else
    {
        osal_printk("[ActionSvc] WiFi connected but MQTT not ready.\r\n");
    }

    return g_wifi_ready ? ERRCODE_SUCC : ERRCODE_FAIL;
}

void action_service_execute(risk_level_t level, const sensor_data_t *data, int has_child)
{
    if (!g_initialized)
    {
        return;
    }

    risk_level_t prev_level = g_current_level;

    /* ---- 确定目标告警状态 ----
       need_buzzer     = Alert 蜂鸣器（星闪 ALARM_ON/OFF）
       need_cloud_alarm = 云端短信（MQTT 上报 alarm 字段）
       need_window      = 电机开窗         */
    int need_buzzer       = 0;
    int need_cloud_alarm  = 0;
    int need_window       = 0;

    switch (level)
    {
    case RISK_LEVEL_SAFE:
        /* 安全：本地不动，云端不发 */
        need_buzzer       = 0;
        need_cloud_alarm  = 0;
        need_window       = 0;
        break;

    case RISK_LEVEL_CAUTION:
        /* 注意：云端短信通知家长，本地不报警 */
        need_buzzer       = 0;
        need_cloud_alarm  = 1;
        need_window       = 0;
        break;

    case RISK_LEVEL_WARNING:
        /* 警告：云端短信 + Alert 蜂鸣器 */
        need_buzzer       = 1;
        need_cloud_alarm  = 1;
        need_window       = 0;
        break;

    case RISK_LEVEL_CRITICAL:
        /* 危险：云端短信 + Alert 蜂鸣器 + 开窗 */
        need_buzzer       = 1;
        need_cloud_alarm  = 1;
        need_window       = 1;
        break;

    default:
        break;
    }

    /* ---- 无儿童时：抑制告警动作（蜂鸣器/短信），但已开的窗不能因短暂无人关闭 ---- */
    if (!has_child)
    {
        need_buzzer      = 0;
        need_cloud_alarm = 0;
        if (!g_window_active) {
            need_window  = 0;   /* 窗还没开就别开了 */
        }
        /* 窗已开 → 保持 need_window 不变，靠等级降级或 cancel() 来关窗 */
    }

    /* ---- 执行 Alert 蜂鸣器变化 ---- */
    if (need_buzzer && !g_buzzer_alarm)
    {
        action_send_nearlink_cmd(NEARLINK_CMD_ALARM_ON);
        g_buzzer_alarm = 1;
        osal_printk("[ActionSvc] BUZZER ON\r\n");
    }
    if (!need_buzzer && g_buzzer_alarm)
    {
        action_send_nearlink_cmd(NEARLINK_CMD_ALARM_OFF);
        g_buzzer_alarm = 0;
        osal_printk("[ActionSvc] BUZZER OFF\r\n");
    }

    /* ---- 执行云端短信标记 ---- */
    g_cloud_alarm = need_cloud_alarm;

    /* 开窗：0→1 发送 WINDOW_OPEN */
    if (need_window && !g_window_active)
    {
        action_send_nearlink_cmd(NEARLINK_CMD_WINDOW_OPEN);
        g_window_active = 1;
        osal_printk("[ActionSvc] WINDOW OPEN\r\n");
    }

    /* 关窗：1→0 发送 WINDOW_CLOSE */
    if (!need_window && g_window_active)
    {
        action_send_nearlink_cmd(NEARLINK_CMD_WINDOW_CLOSE);
        g_window_active = 0;
        osal_printk("[ActionSvc] WINDOW CLOSE\r\n");
    }

    /* ---- MQTT 推送（节流控制） ---- */
    if (action_should_push_mqtt(level))
    {
        action_do_mqtt_push(level, data, has_child);
    }

    /* ---- 等级变化日志 ---- */
    if (level != prev_level)
    {
        const char *name[] = { "SAFE", "CAUTION", "WARNING", "CRITICAL" };
        osal_printk("[ActionSvc] Level: %s → %s (buzzer=%d cloud=%d window=%d)\r\n",
                    name[prev_level], name[level], g_buzzer_alarm, g_cloud_alarm, g_window_active);
    }

    g_current_level = level;
}

void action_service_cancel(void)
{
    if (!g_initialized)
    {
        return;
    }

    /* 关闭蜂鸣器 */
    if (g_buzzer_alarm)
    {
        action_send_nearlink_cmd(NEARLINK_CMD_ALARM_OFF);
        g_buzzer_alarm = 0;
    }

    /* 清除云端短信标记 */
    g_cloud_alarm = 0;

    /* 关窗 */
    if (g_window_active)
    {
        action_send_nearlink_cmd(NEARLINK_CMD_WINDOW_CLOSE);
        g_window_active = 0;
    }

    g_current_level = RISK_LEVEL_SAFE;
    osal_printk("[ActionSvc] All alarms cancelled.\r\n");
}

void action_service_handle_response(uint32_t timeout_ms)
{
    if (!g_initialized)
    {
        return;
    }

    nearlink_frame_t resp = {0};
    errcode_t ret = nearlink_recv_frame(&resp, timeout_ms);

    if (ret == ERRCODE_SUCC && protocol_frame_valid(&resp))
    {
        osal_printk("[ActionSvc] Response: cmd=0x%02X\r\n", resp.cmd);

        switch (resp.cmd)
        {
        case NEARLINK_CMD_HEARTBEAT:
            /* Alert 心跳响应 — 确认在线 */
            break;

        case NEARLINK_CMD_STATUS_REPORT:
            /* Alert 状态上报 */
            osal_printk("[ActionSvc] Alert status: len=%d\r\n", resp.len);
            break;

        default:
            osal_printk("[ActionSvc] Unknown response cmd=0x%02X\r\n", resp.cmd);
            break;
        }
    }
}

int action_service_is_alert_online(void)
{
    return nearlink_is_peer_online();
}

int action_service_is_wifi_ready(void)
{
    return wifi_is_connected();
}
