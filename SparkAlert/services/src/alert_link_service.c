/**
 * @file    alert_link_service.c
 * @brief   星闪报警通信服务（Alert 从设备）
 *
 * 等待 Guard 连接 → 接收指令 → 驱动蜂鸣器 / 三色 LED / 电机。
 *
 * Alert 系统模式（SYS_MODE_*）：
 *   IDLE      未连接 Guard，蓝闪等待
 *   MONITOR   Guard 已连接，正常监测中（LED 灭，无报警）
 *   EMERGENCY 报警中或开窗中（蜂鸣器响 / 电机开窗）
 *
 * LED 指示灯方案（仅作指示，不参与报警，避免与蜂鸣器 PWM 冲突）：
 *   蓝色闪亮 = 等待连接 / 连接断开
 *   绿色闪 3 次 = 连接建立
 *   完全熄灭   = 正常工作 / 报警中 / 开窗通风
 */

#include "alert_link_service.h"
#include "nearlink.h"
#include "tricolored.h"
#include "buzzer.h"
#include "motor.h"
#include "soc_osal.h"

/* ==================== 调试开关 ==================== */

#define BUZZER_ENABLE   1   /**< 1=蜂鸣器正常，0=静默（测试时关掉不扰民） */

/* ==================== 超时配置 ==================== */

#define ALERT_WAIT_TIMEOUT_MS   500    /**< 缩短以支持 LED 闪烁切换频率 */

/* ==================== 内部状态 ==================== */

static int g_initialized = 0;
static sys_mode_t g_mode = SYS_MODE_IDLE;

static int g_alarm_active  = 0;   /**< 报警是否激活（蜂鸣器持续） */
static int g_window_opened = 0;   /**< 车窗是否打开（电机开窗，无蜂鸣器） */

/* ==================== 内部辅助：命令分发 ==================== */

/**
 * @brief 发送 1 字节 ACK 回复（payload 固定 0x00）
 */
static void send_ack(uint8_t cmd)
{
    nearlink_frame_t ack = {0};
    ack.cmd  = cmd;
    ack.len  = 1;
    ack.payload[0] = 0x00;
    protocol_frame_seal(&ack);
    nearlink_send_response(&ack);
}

static void alert_dispatch_command(const nearlink_frame_t *frame)
{
    if (frame == NULL) {
        return;
    }

    osal_printk("[AlertSvc] Dispatch cmd=0x%02X\r\n", frame->cmd);

    switch (frame->cmd) {
    case NEARLINK_CMD_ALARM_ON:
        if (!g_alarm_active) {
            g_alarm_active = 1;
            g_mode = SYS_MODE_EMERGENCY;
            buzzer_set_pattern(BUZZER_PATTERN_CONTINUE);
            osal_printk("[AlertSvc] ALARM ON: Buzzer=4000Hz\r\n");
        }
        send_ack(NEARLINK_CMD_ALARM_ON);
        break;

    case NEARLINK_CMD_ALARM_OFF:
        if (g_alarm_active) {
            g_alarm_active = 0;
            g_mode = (g_window_opened ? SYS_MODE_EMERGENCY : SYS_MODE_MONITOR);
            buzzer_set_pattern(BUZZER_PATTERN_OFF);
            osal_printk("[AlertSvc] ALARM OFF\r\n");
        }
        send_ack(NEARLINK_CMD_ALARM_OFF);
        break;

    case NEARLINK_CMD_WINDOW_OPEN:
        if (!g_window_opened) {
            g_window_opened = 1;
            g_mode = SYS_MODE_EMERGENCY;
            motor_auto_open_window();
            osal_printk("[AlertSvc] WINDOW OPEN\r\n");
        }
        send_ack(NEARLINK_CMD_WINDOW_OPEN);
        break;

    case NEARLINK_CMD_WINDOW_CLOSE:
        if (g_window_opened) {
            g_window_opened = 0;
            motor_auto_close_window();
            g_mode = (g_alarm_active ? SYS_MODE_EMERGENCY : SYS_MODE_MONITOR);
            osal_printk("[AlertSvc] WINDOW CLOSED\r\n");
        }
        send_ack(NEARLINK_CMD_WINDOW_CLOSE);
        break;

    case NEARLINK_CMD_HEARTBEAT:
        send_ack(NEARLINK_CMD_HEARTBEAT);
        break;

    /* ---- 状态查询 ---- */
    case NEARLINK_CMD_STATUS_QUERY:
        {
            nearlink_frame_t resp = {0};
            resp.cmd = NEARLINK_CMD_STATUS_REPORT;
            resp.len = 4;
            resp.payload[0] = 0x00;
            resp.payload[1] = (g_alarm_active ? 1 : 0);
            resp.payload[2] = (g_window_opened ? 1 : 0);
            resp.payload[3] = 0x01;
            protocol_frame_seal(&resp);
            nearlink_send_response(&resp);
            osal_printk("[AlertSvc] STATUS_REPORT: alarm=%d window=%d\r\n",
                        g_alarm_active, g_window_opened);
        }
        break;

    default:
        osal_printk("[AlertSvc] Unknown command 0x%02X, ignored.\r\n",
                    frame->cmd);
        break;
    }
}

/* ==================== 接口实现 ==================== */

errcode_t alert_link_service_init(void)
{
    if (g_initialized) return ERRCODE_SUCC;

    osal_printk("[AlertSvc] Initializing...\r\n");

    nearlink_init();

    tricolored_init();
    buzzer_init();
    motor_init();

    /* 初始状态：蓝色常亮 = 等待 Guard */
    blue_led();
#if BUZZER_ENABLE
    buzzer_set_pattern(BUZZER_PATTERN_OFF);
#endif

    g_initialized = 1;
    g_mode = SYS_MODE_IDLE;
    g_alarm_active = 0;
    g_window_opened = 0;

    osal_printk("[AlertSvc] Init done, waiting for Guard...\r\n");
    return ERRCODE_SUCC;
}

void alert_link_service_loop(void)
{
    static int last_connected = 0;
    static uint8_t blink_toggle = 0;

    if (!g_initialized) return;

    int connected = nearlink_is_connected();

    /* ---- 连接状态变化处理 ---- */
    if (connected != last_connected)
    {
        if (connected)
        {
            g_mode = SYS_MODE_MONITOR;
            osal_printk("[AlertSvc] Guard connected!\r\n");
            /* 连上：绿灯闪 3 次，每次亮 300ms、灭 200ms */
            tricolored_flash(0x00, 0xFF, 0x00, 300, 3);
        }
        else
        {
            g_mode = SYS_MODE_IDLE;
            osal_printk("[AlertSvc] Guard disconnected.\r\n");
            blink_toggle = 0;
        }
        last_connected = connected;
    }

    /* ---- 持续状态 LED 更新（每次循环翻转一次，≈500ms 周期） ---- */
    if (!connected)
    {
        /* 未连接：蓝色闪亮 */
        blink_toggle = !blink_toggle;
        if (blink_toggle)
        {
            blue_led();
        }
        else
        {
            led_off();
        }
    }
    else if (g_alarm_active || g_window_opened)
    {
        /* 报警 / 开窗期间 LED 不参与，避免与蜂鸣器 PWM 冲突 */
        led_off();
    }
    else
    {
        /* 正常工作：灭灯 */
        led_off();
    }

    /* ---- 等待 Guard 指令 ---- */
    nearlink_frame_t frame = {0};
    errcode_t ret = nearlink_wait_frame(&frame, ALERT_WAIT_TIMEOUT_MS);

    if (ret == ERRCODE_SUCC)
    {
        if (frame.sync == NEARLINK_HEADER_SYNC)
        {
            alert_dispatch_command(&frame);
        }
        else
        {
            osal_printk("[AlertSvc] Bad sync byte: 0x%02X\r\n", frame.sync);
        }
    }
}

sys_mode_t alert_link_get_mode(void)
{
    return g_mode;
}

int alert_link_is_guard_connected(void)
{
    return nearlink_is_connected();
}
