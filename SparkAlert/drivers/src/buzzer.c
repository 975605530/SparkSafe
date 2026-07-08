/**
 * @file    buzzer.c
 * @brief   蜂鸣器 PWM 驱动实现
 *
 * PWM 启停严格对齐 pwm_example.c（已验证可正常启停）：
 *   启动: init → open → set_group → start
 *   停止: close → deinit
 *
 * 引脚：GPIO_09，复用模式 PIN_MODE_1（PWM）
 */

#include "buzzer.h"
#include "pinctrl.h"
#include "pwm.h"
#include "tcxo.h"
#include "soc_osal.h"

/* ==================== 硬件定义 ==================== */

#define BUZZER_PIN          GPIO_09
#define BUZZER_PIN_MODE     PIN_MODE_1
#define BUZZER_PWM_CHANNEL  1
#define BUZZER_PWM_GROUP    1
#define BUZZER_PWM_CLOCK_HZ 32000000

/* ==================== 内部状态 ==================== */

static int g_buzzer_inited = 0;
static buzzer_pattern_t g_current_pattern = BUZZER_PATTERN_OFF;
static uint32_t g_current_freq = 0;
static int g_pwm_running = 0;       /**< PWM 是否正在输出 */

/* ==================== 内部辅助 ==================== */

static void buzzer_freq_to_cfg(uint32_t freq_hz, pwm_config_t *cfg)
{
    uint32_t period_ticks;

    if (freq_hz == 0)
    {
        cfg->low_time  = 0;
        cfg->high_time = 0;
        return;
    }

    period_ticks = BUZZER_PWM_CLOCK_HZ / freq_hz;
    if (period_ticks < 2)
    {
        period_ticks = 2;
    }

    cfg->low_time    = (period_ticks * BUZZER_DUTY_PERCENT) / 100;
    cfg->high_time   = period_ticks - cfg->low_time;
    cfg->offset_time = 0;
    cfg->cycles      = 1;
    cfg->repeat      = true;
}

/**
 * @brief 启动 PWM — 严格对齐 pwm_example.c
 *        init → open → set_group → start
 */
static errcode_t buzzer_pwm_start(uint32_t freq_hz)
{
    pwm_config_t cfg = {0};

    if (freq_hz == 0)
    {
        return ERRCODE_INVALID_PARAM;
    }

    buzzer_freq_to_cfg(freq_hz, &cfg);

    uapi_pwm_init();
    uapi_pwm_open(BUZZER_PWM_CHANNEL, &cfg);

    {
        uint8_t ch = BUZZER_PWM_CHANNEL;
        uapi_pwm_set_group(BUZZER_PWM_GROUP, &ch, 1);
    }
    uapi_pwm_start(BUZZER_PWM_CHANNEL);

    g_current_freq = freq_hz;
    g_pwm_running = 1;
    return ERRCODE_SUCC;
}

/**
 * @brief 停止 PWM — 严格对齐 pwm_example.c
 *        close → deinit
 */
static errcode_t buzzer_pwm_stop(void)
{
    uapi_pwm_close(BUZZER_PWM_CHANNEL);
    uapi_pwm_deinit();

    g_current_freq = 0;
    g_pwm_running = 0;
    return ERRCODE_SUCC;
}

static uint32_t buzzer_pattern_to_freq(buzzer_pattern_t pattern)
{
    switch (pattern)
    {
        case BUZZER_PATTERN_CONTINUE: return BUZZER_FREQ_URGENT;
        case BUZZER_PATTERN_FAST:     return BUZZER_FREQ_WARNING;
        case BUZZER_PATTERN_SLOW:     return BUZZER_FREQ_REMIND;
        case BUZZER_PATTERN_OFF:
        default:                      return 0;
    }
}

/* ==================== 接口实现 ==================== */

errcode_t buzzer_init(void)
{
    if (g_buzzer_inited)
    {
        return ERRCODE_SUCC;
    }

    errcode_t ret = uapi_pin_set_mode(BUZZER_PIN, BUZZER_PIN_MODE);
    if (ret != ERRCODE_SUCC)
    {
        osal_printk("[Buzzer] Pin mode set failed! ret=%d\r\n", ret);
        return ret;
    }

    g_buzzer_inited = 1;
    g_current_pattern = BUZZER_PATTERN_OFF;

    osal_printk("[Buzzer] Init OK: pin=GPIO_%d, freq=%d~%dHz\r\n",
                BUZZER_PIN, BUZZER_FREQ_REMIND, BUZZER_FREQ_URGENT);
    return ERRCODE_SUCC;
}

errcode_t buzzer_set_pattern(buzzer_pattern_t pattern)
{
    if (!g_buzzer_inited)
    {
        return ERRCODE_FAIL;
    }

    g_current_pattern = pattern;

    if (pattern == BUZZER_PATTERN_OFF)
    {
        if (g_pwm_running)
        {
            buzzer_pwm_stop();
        }
        osal_printk("[Buzzer] OFF\r\n");
        return ERRCODE_SUCC;
    }

    uint32_t freq = buzzer_pattern_to_freq(pattern);
    buzzer_pwm_start(freq);

    osal_printk("[Buzzer] Pattern=%d, freq=%dHz\r\n", pattern, freq);
    return ERRCODE_SUCC;
}

errcode_t buzzer_off(void)
{
    return buzzer_set_pattern(BUZZER_PATTERN_OFF);
}

errcode_t buzzer_beep(uint32_t duration_ms, uint32_t freq_hz)
{
    if (!g_buzzer_inited)
    {
        return ERRCODE_FAIL;
    }

    if (freq_hz == 0)
    {
        freq_hz = BUZZER_FREQ_REMIND;
    }

    osal_printk("[Buzzer] Beep: %dms @ %dHz\r\n", duration_ms, freq_hz);

    buzzer_pattern_t saved = g_current_pattern;

    buzzer_pwm_start(freq_hz);
    osal_msleep(duration_ms);
    buzzer_pwm_stop();

    if (saved != BUZZER_PATTERN_OFF)
    {
        uint32_t restore_freq = buzzer_pattern_to_freq(saved);
        buzzer_pwm_start(restore_freq);
        g_current_pattern = saved;
    }

    return ERRCODE_SUCC;
}
