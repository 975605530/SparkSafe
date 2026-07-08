/**
 * @file    guard_main.c
 * @brief   SparkGuard 监测单元 — 儿童滞留检测与预警系统
 *
 * 完整集成所有服务和驱动。
 *
 * ==================== LED 指示灯 ====================
 *
 *   蓝红交替闪 = 等待星闪 + 等待 WiFi
 *   蓝闪       = 等待星闪（WiFi 已就绪）
 *   红闪       = 等待 WiFi（星闪已就绪）
 *   灭         = 全部就绪，正常工作中
 *   绿常亮 1 秒 = 进入监测
 *   红常亮 1 秒 = 退出监测 / 切换到按键模式
 *   蓝常亮 1 秒 = 切换到 UART 模式
 *
 * ==================== 操作说明 ====================
 *
 *   短按 GPIO_13：切换"熄火锁车 / 点火解锁"状态
 *   长按 GPIO_13：切换 UART / GPIO 模式（仅在非监测状态下有效）
 *
 * ==================== 初始化顺序（不可调换！） ====================
 *
 *   0. led_service           — LED（最先初始化，指示后续步骤状态）
 *   1. vehicle_service       — GPIO 按键
 *   2. action_service        — 星闪 NearLink
 *   3. presence_service      — PIR + Radar（必须在 WiFi 扫描后？先做硬件初始化）
 *   4. WiFi STA + MQTT       — 连接手机热点
 *   5. sensor_service        — SCD41 + SHT40
 */

#include "common_def.h"
#include "soc_osal.h"
#include "app_init.h"
#include "vehicle_service.h"
#include "vehicle_status.h"
#include "presence_service.h"
#include "sensor_service.h"
#include "action_service.h"
#include "led_service.h"

/* ==================== 用户配置 ==================== */

#define WIFI_SSID       "ohos"
#define WIFI_PASSWORD   "openharmony"

/* ==================== 任务配置 ==================== */

#define GUARD_TASK_PRIO        24
#define GUARD_TASK_STACK_SIZE  0x4000

/* ==================== 辅助 ==================== */

static const char *mode_str(sys_mode_t m)
{
    const char *s[] = { "IDLE", "MONITOR", "ALERT", "EMERGENCY" };
    return s[m];
}

static const char *risk_str(risk_level_t r)
{
    const char *s[] = { "SAFE", "CAUTION", "WARNING", "CRITICAL" };
    return s[r];
}

/* ==================== LED 状态辅助 ==================== */

static int g_last_fully_ready = 0;

/**
 * @brief LED 状态更新（持续闪烁） + 首次就绪绿闪检测
 */
static void guard_led_update(void)
{
    int nl_ready = action_service_is_alert_online();
    int wf_ready = action_service_is_wifi_ready();
    int fully_ready = (nl_ready && wf_ready) ? 1 : 0;

    if (fully_ready && !g_last_fully_ready)
    {
        led_indicate_ready();   /* 首次全部就绪：绿闪 3 次 */
    }
    g_last_fully_ready = fully_ready;

    led_service_update(nl_ready, wf_ready);
}

/* ==================== 主任务 ==================== */

static int guard_task(void *arg)
{
    (void)arg;

    osal_printk("\r\n");
    osal_printk("========================================\r\n");
    osal_printk("  SparkGuard 儿童滞留检测预警系统\r\n");
    osal_printk("  GPIO_13 短按 = 切换熄火锁车\r\n");
    osal_printk("  GPIO_13 长按 = 切换 GPIO/UART\r\n");
    osal_printk("========================================\r\n\r\n");

    /* ========== 0. LED 服务（最先初始化，后续步骤用 LED 指示状态） ========== */
    osal_printk("[Main] 0/5 Init led_service...\r\n");
    errcode_t ret = led_service_init();
    if (ret != ERRCODE_SUCC)
    {
        osal_printk("[Main] led_service fail: 0x%x\r\n", ret);
    }

    /* ========== 1. 车辆状态服务 ========== */
    osal_printk("[Main] 1/5 Init vehicle_service...\r\n");
    ret = vehicle_service_init();
    if (ret != ERRCODE_SUCC)
    {
        osal_printk("[Main] vehicle_service fail: 0x%x\r\n", ret);
    }
    osal_printk("[Main] vehicle_service OK (mode=%s)\r\n\r\n",
                vehicle_service_get_mode_str());

    /* ========== 2. action_service（星闪 NearLink） ========== */
    osal_printk("[Main] 2/5 Init action_service (NearLink)...\r\n");
    ret = action_service_init();
    if (ret != ERRCODE_SUCC)
    {
        osal_printk("[Main] action_service fail: 0x%x\r\n", ret);
    }

    osal_printk("[Main] Waiting for Alert...\r\n");
    int alert_online = 0;
    for (int i = 0; i < 60; i++)
    {
        alert_online = action_service_is_alert_online();
        led_service_update(alert_online, 0);   /* WiFi 还没连，只更新星闪状态 */
        if (alert_online)
        {
            osal_printk("[Main] Alert online!\r\n");
            break;
        }
        osal_msleep(500);
    }
    osal_printk("\r\n");

    /* ========== 3. 人员检测（PIR + Radar） ========== */
    osal_printk("[Main] 3/5 Init presence_service...\r\n");
    ret = presence_service_init();
    if (ret != ERRCODE_SUCC)
    {
        osal_printk("[Main] presence_service fail: 0x%x\r\n", ret);
    }
    osal_printk("\r\n");

    /* ========== 4. WiFi STA + MQTT ========== */
    osal_printk("[Main] 4/5 Connect WiFi (SSID=%s)...\r\n", WIFI_SSID);
    ret = action_service_connect_wifi(WIFI_SSID, WIFI_PASSWORD, NULL, NULL);
    if (ret != ERRCODE_SUCC)
    {
        osal_printk("[Main] WiFi fail (0x%x), continue without cloud.\r\n", ret);
    }
    osal_printk("\r\n");

    /* ========== 5. 传感器（SCD41 + SHT40） ========== */
    osal_printk("[Main] 5/5 Init sensor_service...\r\n");
    ret = sensor_service_init();
    if (ret != ERRCODE_SUCC)
    {
        osal_printk("[Main] sensor_service fail: 0x%x\r\n", ret);
    }
    osal_printk("\r\n");

    /* ========== 6. 主循环 ========== */
    osal_printk("[Main] ==== 系统就绪 ====\r\n\r\n");

    sys_mode_t   mode           = SYS_MODE_IDLE;
    sys_mode_t   last_mode      = SYS_MODE_IDLE;
    risk_level_t env_level      = RISK_LEVEL_SAFE;
    risk_level_t last_env_level = RISK_LEVEL_SAFE;
    int          has_child      = 0;
    int          last_has_child = -1;

    /* 跟踪车辆输入模式变化，用于 LED 指示 */
    vehicle_input_mode_t last_input_mode = vehicle_status_get_input_mode();

    while (1)
    {
        /* ---- 轮询车辆状态 ---- */
        vehicle_service_poll();

        /* ---- 检测输入模式切换（长按） ---- */
        vehicle_input_mode_t cur_input_mode = vehicle_status_get_input_mode();
        if (cur_input_mode != last_input_mode)
        {
            if (cur_input_mode == VEHICLE_INPUT_MODE_UART)
            {
                osal_printk("[Main] >>> Switched to UART mode <<<\r\n");
                led_indicate_blue_1s();
            }
            else
            {
                osal_printk("[Main] >>> Switched to GPIO mode <<<\r\n");
                led_indicate_red_1s();
            }
            last_input_mode = cur_input_mode;
        }

        if (!vehicle_service_should_monitor())
        {
            if (last_input_mode != cur_input_mode)
            {
                last_input_mode = cur_input_mode;
            }

            if (mode != SYS_MODE_IDLE)
            {
                osal_printk("[Main] >>> 车辆解锁/点火，退出监测 <<<\r\n");
                vehicle_status_set_long_press_allowed(1);   /* 退出监测，恢复长按 */
                led_indicate_red_1s();
                action_service_cancel();
                presence_service_stop();
                mode           = SYS_MODE_IDLE;
                has_child      = 0;
                last_has_child = -1;
                env_level      = RISK_LEVEL_SAFE;
            }

            /* IDLE 状态 LED 更新 */
            guard_led_update();
            osal_msleep(200);
            continue;
        }

        /* 首次进入监测 */
        if (mode == SYS_MODE_IDLE)
        {
            mode = SYS_MODE_MONITOR;
            presence_service_start();
            vehicle_status_set_long_press_allowed(0);   /* 监测中禁止长按切模式 */
            led_indicate_enter_monitor();
            osal_printk("[Main] >>> 熄火锁车，开始监测 <<<\r\n");
        }

        /* ---- 环境传感器采集 + 风险评估 ---- */
        sensor_data_t sdata;
        ret = sensor_service_read_and_eval(&sdata, &env_level);
        if (ret != ERRCODE_SUCC)
        {
            osal_printk("[Main] Sensor read fail (0x%x), retry.\r\n", ret);
            guard_led_update();
            osal_msleep(200);   /* 短轮询，保证按键响应灵敏 */
            continue;
        }

        /* ---- 人员检测 ---- */
        has_child = presence_service_detect();

        /* 把真实 PIR + Radar 值写入传感器数据 */
        sdata.pir_adc         = presence_service_get_pir_raw();
        sdata.radar_triggered = presence_service_get_radar_raw();

        /* ---- 系统模式决策 ---- */
        if (has_child && env_level >= RISK_LEVEL_CRITICAL)
        {
            mode = SYS_MODE_EMERGENCY;
        }
        else if (has_child && env_level >= RISK_LEVEL_WARNING)
        {
            mode = SYS_MODE_ALERT;
        }
        else
        {
            mode = SYS_MODE_MONITOR;
        }

        /* ---- 执行告警动作 ---- */

        /* 短暂停雷达 100ms，让 MQTT 发包窗口干净。
           不影响检测连续性（delay_time=8s 完全容差）。 */
        presence_service_stop();
        osal_msleep(100);

        if (has_child)
        {
            action_service_execute(env_level, &sdata, has_child);
        }
        else
        {
            action_service_execute(env_level, &sdata, 0);
        }

        presence_service_start();

        /* ---- 状态变化日志 ---- */
        if (mode != last_mode || env_level != last_env_level || has_child != last_has_child)
        {
            osal_printk("[Main] Mode=%s Risk=%s Child=%d\r\n",
                        mode_str(mode), risk_str(env_level), has_child);
            last_mode      = mode;
            last_env_level = env_level;
            last_has_child = has_child;
        }

        /* ---- 接收 Alert 响应 ---- */
        action_service_handle_response(100);

        /* ---- LED 状态更新（监测中正常灭灯） ---- */
        guard_led_update();

        /* ---- 动态休眠（拆成 200ms 分段，保证按键响应） ---- */
        {
            uint32_t total_delay;
            switch (mode)
            {
            case SYS_MODE_EMERGENCY:
            case SYS_MODE_ALERT:
                total_delay = SAMPLE_INTERVAL_WARNING_MS;
                break;
            default:
                total_delay = has_child ? SAMPLE_INTERVAL_CAUTION_MS
                                        : SAMPLE_INTERVAL_MONITOR_MS;
                break;
            }

            uint32_t chunks = total_delay / 200;
            for (uint32_t c = 0; c < chunks; c++)
            {
                vehicle_service_poll();
                if (!vehicle_service_should_monitor()) break;
                osal_msleep(200);
            }
        }
    }

    return 0;
}

/* ==================== 入口 ==================== */

static void guard_entry(void)
{
    osal_task *task_handle = NULL;
    osal_kthread_lock();
    task_handle = osal_kthread_create(
        (osal_kthread_handler)guard_task,
        0,
        "GuardMain",
        GUARD_TASK_STACK_SIZE);
    if (task_handle != NULL)
    {
        osal_kthread_set_priority(task_handle, GUARD_TASK_PRIO);
        osal_kfree(task_handle);
    }
    osal_kthread_unlock();
}

app_run(guard_entry);
