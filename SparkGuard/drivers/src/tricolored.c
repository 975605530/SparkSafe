/**
 * @file    tricolored.c
 * @brief   三色 RGB LED 驱动（SK6812 单总线协议，PWM 分段输出）
 *
 * 方案：利用 PWM hardware cycles 自动停止，分段发送，无需 ISR。
 *
 * 每段使用 repeat=false + cycles=N，PWM 硬件输出 N 个波形后自动停止。
 * 段间 close→open 切换在 ~10μs 内完成，不触发 SK6812 复位（>80μs）。
 * 复位信号也通过 PWM 输出（100μs LOW），避免切 GPIO 模式。
 *
 * 与 buzzer.c 共存：LED 和 buzzer 使用不同的 PWM 通道和 group，
 * LED 不调 deinit，因此不会误关 buzzer 的 PWM 时钟或通道。
 *
 * 协议要点：
 *   - 颜色顺序：GRB（非 RGB），MSB 优先
 *   - 0 码：HIGH ~300ns + LOW ~1000ns（周期 ~1.3μs）
 *   - 1 码：HIGH ~800ns + LOW ~500ns（周期 ~1.3μs）
 *   - 复位：LOW >80μs → 100μs
 */

#include "tricolored.h"
#include "pinctrl.h"
#include "pwm.h"
#include "tcxo.h"
#include "soc_osal.h"

/* ==================== 硬件定义 ==================== */

#define BSP_LED_PIN      5
#define BSP_LED_PIN_MODE 1     /**< GPIO_05 Mode 1 = PWM5 */

#define PWM_CHANNEL      5
#define PWM_GROUP_ID     2     /**< 避开 buzzer 的 group 1 */

/*
 * PWM 时钟：80 MHz（示波器实测），每 tick = 12.5 ns
 *
 * 命名（示波器验证）：
 *   config.low_time  → 实际 LOW 输出时长
 *   config.high_time → 实际 HIGH 输出时长
 *
 * SK6812 时序（@80MHz, 12.5ns/tick）：
 *   0 码：high_time=24 (300ns), low_time=80 (1000ns), 周期=104tick=1.3μs
 *   1 码：high_time=64 (800ns), low_time=40 (500ns), 周期=104tick=1.3μs
 *   复位：high_time=0, low_time=8000 (100μs)
 */
#define T0_HIGH   24
#define T0_LOW    80
#define T1_HIGH   64
#define T1_LOW    40
#define T_RESET   8000   /**< 复位 LOW 100μs @80MHz */

/*
 * 段间切换时间裕量：
 *   每周期 ~1.3μs，段 delay = cycles × 2μs（含充足裕量）
 *   段间 gap（close→open）实测约 5~15μs ≪ 80μs 复位阈值
 */
#define CYCLE_TIME_US      2

/* ==================== 位段描述 ==================== */

typedef struct {
    uint32_t low_time;
    uint32_t high_time;
    uint16_t cycles;
} bit_run_t;

/* ==================== 4 种固定颜色 ==================== */

static const bit_run_t g_green_runs[] = {
    { T1_LOW, T1_HIGH, 8  },   /* G: 8 个 1 */
    { T0_LOW, T0_HIGH, 16 },   /* R+B: 16 个 0 */
};
#define GREEN_RUNS  (sizeof(g_green_runs) / sizeof(bit_run_t))

static const bit_run_t g_red_runs[] = {
    { T0_LOW, T0_HIGH, 8  },   /* G: 8 个 0 */
    { T1_LOW, T1_HIGH, 8  },   /* R: 8 个 1 */
    { T0_LOW, T0_HIGH, 8  },   /* B: 8 个 0 */
};
#define RED_RUNS  (sizeof(g_red_runs) / sizeof(bit_run_t))

static const bit_run_t g_blue_runs[] = {
    { T0_LOW, T0_HIGH, 16 },   /* G+R: 16 个 0 */
    { T1_LOW, T1_HIGH, 8  },   /* B: 8 个 1 */
};
#define BLUE_RUNS  (sizeof(g_blue_runs) / sizeof(bit_run_t))

static const bit_run_t g_off_runs[] = {
    { T0_LOW, T0_HIGH, 24 },   /* GRB: 24 个 0 */
};
#define OFF_RUNS  (sizeof(g_off_runs) / sizeof(bit_run_t))

/* 复位位段（PWM 输出 100μs LOW，代替 GPIO 切换） */
static const bit_run_t g_reset_run = { T_RESET, 0, 1 };

/* ==================== 底层：发送一段 PWM 波形 ==================== */

static uint32_t g_run_seq = 0;

static void send_run(const bit_run_t *run)
{
    pwm_config_t cfg = {
        .low_time    = run->low_time,
        .high_time   = run->high_time,
        .offset_time = 0,
        .cycles      = run->cycles,
        .repeat      = false,
    };
    errcode_t ret;
    uint32_t seq = g_run_seq++;

    ret = uapi_pwm_init();
    if (ret) { osal_printk("[LED:%u] ERR init=%d\r\n", seq, ret); return; }

    ret = uapi_pwm_open(PWM_CHANNEL, &cfg);
    if (ret) { osal_printk("[LED:%u] ERR open=%d\r\n", seq, ret); return; }

    uint8_t ch = PWM_CHANNEL;
    ret = uapi_pwm_clear_group(PWM_GROUP_ID);
    if (ret) { osal_printk("[LED:%u] ERR clear_group=%d\r\n", seq, ret); }

    ret = uapi_pwm_set_group(PWM_GROUP_ID, &ch, 1);
    if (ret) { osal_printk("[LED:%u] ERR set_group=%d\r\n", seq, ret); }

    ret = uapi_pwm_start_group(PWM_GROUP_ID);
    if (ret) { osal_printk("[LED:%u] ERR start_group=%d\r\n", seq, ret); }

    uapi_tcxo_delay_us((uint32_t)run->cycles * CYCLE_TIME_US);

    ret = uapi_pwm_close(PWM_CHANNEL);
    if (ret) { osal_printk("[LED:%u] ERR close=%d\r\n", seq, ret); }
}

/* ==================== 发送一帧（数据段 + PWM 复位） ==================== */

static void send_frame(const bit_run_t runs[], uint8_t count)
{
    for (uint8_t i = 0; i < count; i++)
    {
        send_run(&runs[i]);
    }
    /* PWM 复位代替 GPIO 切换：100μs LOW，无缝接在末位 LOW 之后 */
    send_run(&g_reset_run);
}

/* ==================== 单色预设 ==================== */

void green_led(void) { send_frame(g_green_runs, GREEN_RUNS); }
void red_led(void)   { send_frame(g_red_runs, RED_RUNS); }
void blue_led(void)  { send_frame(g_blue_runs, BLUE_RUNS); }
void led_off(void)   { send_frame(g_off_runs, OFF_RUNS); }

/* ==================== 通用 RGB 设置 ==================== */

void tricolored_setRGB(uint8_t red, uint8_t green, uint8_t blue)
{
    bit_run_t runs[24];
    uint8_t colors[3] = { green, red, blue };
    uint8_t run_idx = 0;
    uint8_t prev_bit = 0xFF;
    uint8_t run_len = 0;

    for (uint8_t c = 0; c < 3; c++)
    {
        for (int8_t b = 7; b >= 0; b--)
        {
            uint8_t bit = (colors[c] >> b) & 1;
            if (bit == prev_bit)
            {
                run_len++;
            }
            else
            {
                if (run_len > 0)
                {
                    runs[run_idx].cycles = run_len;
                    run_idx++;
                }
                runs[run_idx].low_time  = bit ? T1_LOW  : T0_LOW;
                runs[run_idx].high_time = bit ? T1_HIGH : T0_HIGH;
                run_len = 1;
                prev_bit = bit;
            }
        }
    }
    runs[run_idx].cycles = run_len;
    run_idx++;

    send_frame(runs, run_idx);
}

/* ==================== 初始化 ==================== */

void tricolored_init(void)
{
    uapi_pin_init();
    uapi_tcxo_init();

    /* 引脚设为 PWM5 模式 */
    uapi_pin_set_mode(BSP_LED_PIN, BSP_LED_PIN_MODE);

    /*
     * PWM 初始化 + group 绑定一次完成。send_run 中不再操作 group，
     * 直接用 start_group 启停，避免与 buzzer 竞争 g_pwm_group。
     */
    uapi_pwm_init();

    /* 上电自检：依次亮红 → 灭 → 绿 → 灭 */
    red_led();
    osal_msleep(100);
    led_off();
    osal_msleep(100);
    green_led();
    osal_msleep(100);
    led_off();
    osal_msleep(100);

    osal_printk("[Tricolored] PWM Init OK, pin=GPIO_%d\r\n", BSP_LED_PIN);
}

/* ==================== 便捷接口 ==================== */

void tricolored_off(void)
{
    led_off();
}

void tricolored_flash(uint8_t red, uint8_t green, uint8_t blue,
                       uint32_t duration_ms, uint8_t times)
{
    for (uint8_t t = 0; t < times; t++)
    {
        tricolored_setRGB(red, green, blue);
        osal_msleep(duration_ms);
        led_off();
        if (t < times - 1)
        {
            osal_msleep(duration_ms);
        }
    }
}
