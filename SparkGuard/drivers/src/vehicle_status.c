#include "vehicle_status.h"
#include "pinctrl.h"
#include "gpio.h"
#include "hal_gpio.h"
#include "uart.h"
#include "soc_osal.h"
#include "los_tick.h"

/* ==================== 硬件引脚定义 ==================== */

#define MODE_BTN_PIN        GPIO_13     /**< 模式切换按键 */
#define MODE_BTN_PIN_MODE   PIN_MODE_0

/* UART 配置 */
#define VEHICLE_UART_BUS    0           /**< UART 总线号 */
#define VEHICLE_UART_BAUD   115200      /**< 波特率 */

/* 长按阈值（毫秒） */
#define LONG_PRESS_MS       2000

/* ==================== 内部状态 ==================== */

static int g_inited = 0;

/* 长按开关（监测状态下禁用，防止误切模式导致短按失效） */
static int g_long_press_allowed = 1;

/* 车辆状态 */
static vehicle_ignition_t g_ignition = VEHICLE_IGNITION_OFF;
static vehicle_lock_t     g_lock     = VEHICLE_LOCK_UNLOCKED;

/* 输入模式 */
static vehicle_input_mode_t g_input_mode = VEHICLE_INPUT_MODE_GPIO;

/* GPIO 按键中断（ISR 记录时间戳，主循环处理事件） */
static volatile uint32_t g_btn_isr_press_time = 0;  /**< 按下时刻（由 ISR 写入） */
static volatile int      g_btn_isr_released   = 0;  /**< 1=释放事件待主循环处理 */

/* 长按已触发标记（仅主循环访问，无需 volatile） */
static int g_btn_long_fired = 0;

/* UART 接收缓冲区 */
#define UART_RX_BUF_SIZE 64
static uint8_t g_uart_rx_buf[UART_RX_BUF_SIZE];
static uint8_t g_uart_rx_idx = 0;

/* ==================== 内部辅助：UART 指令解析 ==================== */

/**
 * @brief 解析 UART 指令：IGN=<0|1>,LOCK=<0|1>\r\n
 * @param cmd 指令字符串
 */
/* UART 指令解析（待 UART 接口实现后启用） */
#if 0
static void vehicle_status_parse_uart_cmd(const char *cmd)
{
    int ign_val = -1, lock_val = -1;

    const char *p = cmd;
    while (*p) {
        if (osal_strncmp(p, "IGN=", 4) == 0) {
            ign_val = (p[4] == '1') ? 1 : 0;
        }
        if (osal_strncmp(p, "LOCK=", 5) == 0) {
            lock_val = (p[5] == '1') ? 1 : 0;
        }
        while (*p && *p != ',' && *p != '\r' && *p != '\n') p++;
        if (*p == ',') p++;
    }

    if (ign_val >= 0) {
        g_ignition = ign_val ? VEHICLE_IGNITION_ON : VEHICLE_IGNITION_OFF;
    }
    if (lock_val >= 0) {
        g_lock = lock_val ? VEHICLE_LOCK_LOCKED : VEHICLE_LOCK_UNLOCKED;
    }

    if (ign_val >= 0 || lock_val >= 0) {
        osal_printk("[Vehicle] UART cmd parsed: IGN=%d LOCK=%d\r\n",
                    g_ignition, g_lock);
    }
}
#endif

/**
 * @brief 从 UART 缓冲区读取并解析
 */
static void vehicle_status_uart_poll(void)
{
    /*
     * TODO: 调用 uapi_uart_read() 读取可用字节
     * 当前为占位实现，展示解析逻辑
     *
     * 示例：
     *   uint8_t ch;
     *   while (uapi_uart_read(VEHICLE_UART_BUS, &ch, 1) == 1) {
     *       if (ch == '\n') {
     *           g_uart_rx_buf[g_uart_rx_idx] = '\0';
     *           vehicle_status_parse_uart_cmd((const char *)g_uart_rx_buf);
     *           g_uart_rx_idx = 0;
     *       } else if (g_uart_rx_idx < UART_RX_BUF_SIZE - 1) {
     *           g_uart_rx_buf[g_uart_rx_idx++] = ch;
     *       }
     *   }
     */
    (void)g_uart_rx_buf;
    (void)g_uart_rx_idx;
}

/* ==================== GPIO 中断回调 ==================== */

/**
 * @brief GPIO 双边沿中断回调（ISR 上下文，不可阻塞！）
 *
 * 下降沿（按下）：记录时间戳，清除释放标记。
 * 上升沿（释放）：通知主循环处理。
 */
static void gpio_button_isr(pin_t pin, uintptr_t param)
{
    (void)param;
    gpio_level_t level = uapi_gpio_get_val(pin);

    if (level == GPIO_LEVEL_LOW)
    {
        /* 下降沿：按下 */
        g_btn_isr_press_time = (uint32_t)LOS_Tick2MS((uint32_t)LOS_TickCountGet());
        g_btn_isr_released   = 0;
    }
    else
    {
        /* 上升沿：释放 */
        g_btn_isr_released = 1;
    }
}

/* ==================== 内部辅助：按键事件处理（主循环调用） ==================== */

/**
 * @brief 处理按键事件（主循环每次迭代调用一次，非阻塞）。
 *
 * 中断保证按下/释放时间戳精确到微秒级。
 *
 * 短按：松手后执行（用户主动松手，立刻响应）。
 * 长按：计时满 2 秒立刻执行（用户看到灯亮后松手即可）。
 */
static void vehicle_status_gpio_poll(void)
{
    /* ---- 分支 1：按键已释放 ---- */
    if (g_btn_isr_released)
    {
        g_btn_isr_released = 0;

        if (g_btn_long_fired)
        {
            /* 长按已在上次 poll 中触发，这里只做清理 */
            g_btn_long_fired     = 0;
            g_btn_isr_press_time = 0;
            return;
        }

        /* 短按（松手前未满 2 秒） */
        uint32_t elapsed = (uint32_t)LOS_Tick2MS((uint32_t)LOS_TickCountGet()) - g_btn_isr_press_time;
        g_btn_isr_press_time = 0;

        /* 仅在 GPIO 模式下响应短按，且忽略超长按（如长按开关被禁用的情况） */
        if (g_input_mode == VEHICLE_INPUT_MODE_GPIO && elapsed < LONG_PRESS_MS)
        {
            if (g_ignition == VEHICLE_IGNITION_OFF && g_lock == VEHICLE_LOCK_LOCKED)
            {
                g_ignition = VEHICLE_IGNITION_ON;
                g_lock = VEHICLE_LOCK_UNLOCKED;
                osal_printk("[Vehicle] GPIO: IGN=ON LOCK=UNLOCKED\r\n");
            }
            else
            {
                g_ignition = VEHICLE_IGNITION_OFF;
                g_lock = VEHICLE_LOCK_LOCKED;
                osal_printk("[Vehicle] GPIO: IGN=OFF LOCK=LOCKED (trigger)\r\n");
            }
        }
        return;
    }

    /* ---- 分支 2：按键按住中，检查是否到长按阈值 ---- */
    if (g_btn_isr_press_time > 0 && !g_btn_long_fired)
    {
        uint32_t elapsed = (uint32_t)LOS_Tick2MS((uint32_t)LOS_TickCountGet()) - g_btn_isr_press_time;

        if (elapsed >= LONG_PRESS_MS && g_long_press_allowed)
        {
            /* 长按：计时到，立刻执行（不等松手） */
            g_btn_long_fired = 1;
            if (g_input_mode == VEHICLE_INPUT_MODE_UART)
            {
                g_input_mode = VEHICLE_INPUT_MODE_GPIO;
                osal_printk("[Vehicle] Switched to GPIO mode\r\n");
            }
            else
            {
                g_input_mode = VEHICLE_INPUT_MODE_UART;
                osal_printk("[Vehicle] Switched to UART mode\r\n");
            }
        }
    }
}

/* ==================== 接口实现 ==================== */

errcode_t vehicle_status_init(void)
{
    if (g_inited)
    {
        return ERRCODE_SUCC;
    }

    uapi_pin_init();
    uapi_gpio_init();

    /* 初始化模式切换按键（输入，上拉，低电平有效） */
    errcode_t ret = uapi_pin_set_mode(MODE_BTN_PIN, MODE_BTN_PIN_MODE);
    if (ret != ERRCODE_SUCC)
    {
        osal_printk("[Vehicle] Button pin mode failed! ret=%d\r\n", ret);
        return ret;
    }
    uapi_gpio_set_dir(MODE_BTN_PIN, GPIO_DIRECTION_INPUT);
    uapi_pin_set_pull(MODE_BTN_PIN, PIN_PULL_TYPE_UP);

    /* 注册 GPIO 双边沿中断，替代轮询 */
    gpio_select_core(MODE_BTN_PIN, CORES_APPS_CORE);
    ret = uapi_gpio_register_isr_func(MODE_BTN_PIN, GPIO_INTERRUPT_DEDGE, gpio_button_isr);
    if (ret != ERRCODE_SUCC)
    {
        osal_printk("[Vehicle] GPIO ISR register failed! ret=%d\r\n", ret);
        return ret;
    }

    /*
     * TODO: 初始化 UART 用于接收汽车状态指令
     *   uapi_uart_init(VEHICLE_UART_BUS, VEHICLE_UART_BAUD, ...);
     */

    g_inited = 1;
    osal_printk("[Vehicle] Init OK: pin=GPIO_%d (IRQ), default=GPIO mode\r\n", MODE_BTN_PIN);
    return ERRCODE_SUCC;
}

void vehicle_status_set_input_mode(vehicle_input_mode_t mode)
{
    g_input_mode = mode;
}

vehicle_input_mode_t vehicle_status_get_input_mode(void)
{
    return g_input_mode;
}

vehicle_ignition_t vehicle_get_ignition(void)
{
    return g_ignition;
}

vehicle_lock_t vehicle_get_lock(void)
{
    return g_lock;
}

int vehicle_is_parked_and_locked(void)
{
    return (g_ignition == VEHICLE_IGNITION_OFF && g_lock == VEHICLE_LOCK_LOCKED) ? 1 : 0;
}

void vehicle_status_set(vehicle_ignition_t ignition, vehicle_lock_t lock)
{
    g_ignition = ignition;
    g_lock = lock;
}

void vehicle_status_set_long_press_allowed(int allowed)
{
    g_long_press_allowed = allowed;
}

void vehicle_status_poll(void)
{
    if (!g_inited) return;

    /* GPIO 按键始终轮询（长按切模式受 g_long_press_allowed 控制） */
    vehicle_status_gpio_poll();

    /* UART 模式下额外解析串口指令 */
    if (g_input_mode == VEHICLE_INPUT_MODE_UART)
    {
        vehicle_status_uart_poll();
    }
}
