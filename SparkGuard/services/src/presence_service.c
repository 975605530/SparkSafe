#include "presence_service.h"
#include "pir.h"
#include "radar.h"
#include "soc_osal.h"

/* ==================== 防抖配置 ==================== */

/**
 * @brief 连续 N 次"无人"后才确认无人，防止雷达/PIR 短时漏检导致误关窗。
 *        产品发布建议 3~5，测试可设 0（不防抖）。
 */
#define PRESENCE_NO_CHILD_DEBOUNCE   5

/**
 * @brief 强制有人：1=始终认为有人（测试告警/开窗逻辑），0=正常检测。
 *        产品发布必须改回 0。
 */
#define PRESENCE_FORCE_DETECT       0

/* ==================== 内部状态 ==================== */

static int g_initialized = 0;
static presence_strategy_t g_strategy = PRESENCE_STRATEGY_OR;
static int g_pir_triggered = 0;
static int g_radar_val      = 0;
static int g_no_child_count = 0;   /**< 连续无人计数（防抖用） */

/* ==================== 接口实现 ==================== */

errcode_t presence_service_init(void)
{
    if (g_initialized)
    {
        return ERRCODE_SUCC;
    }

    pir_init();
    radar_init();

    g_initialized = 1;
    osal_printk("[PresenceSvc] Initialized (strategy=OR, radar not started).\r\n");
    return ERRCODE_SUCC;
}

errcode_t presence_service_start(void)
{
    if (!g_initialized) return ERRCODE_FAIL;
    return radar_start();
}

errcode_t presence_service_stop(void)
{
    if (!g_initialized) return ERRCODE_SUCC;
    return radar_stop();
}

void presence_service_set_strategy(presence_strategy_t strategy)
{
    g_strategy = strategy;
    osal_printk("[PresenceSvc] Strategy=%s\r\n",
                (strategy == PRESENCE_STRATEGY_AND) ? "AND" : "OR");
}

int presence_service_detect(void)
{
    if (!g_initialized) return 0;

    /* 读取 PIR（GPIO 数字输入，瞬间完成） */
    g_pir_triggered = pir_is_triggered();

    /* 读取雷达最近一次检测结果（回调异步更新） */
    g_radar_val = radar_is_triggered();

    /* 融合判断（原始结果） */
    int raw_detected = 0;
    if (g_strategy == PRESENCE_STRATEGY_AND)
    {
        raw_detected = (g_pir_triggered && g_radar_val) ? 1 : 0;
    }
    else
    {
        raw_detected = (g_pir_triggered || g_radar_val) ? 1 : 0;
    }

    /* ---- 测试强制有人（产品发布时 PRESENCE_FORCE_DETECT=0） ---- */
    if (PRESENCE_FORCE_DETECT)
    {
        raw_detected = 1;
    }

    /* ---- 防抖：连续 N 次无人后才确认无人 ---- */
    int confirmed;
    if (raw_detected)
    {
        g_no_child_count = 0;
        confirmed = 1;
    }
    else
    {
        if (g_no_child_count < PRESENCE_NO_CHILD_DEBOUNCE)
        {
            g_no_child_count++;
        }
        confirmed = (g_no_child_count >= PRESENCE_NO_CHILD_DEBOUNCE) ? 0 : 1;
    }

    osal_printk("[PresenceSvc] PIR=%s Radar=%d Raw=%s → Confirmed=%s (cnt=%d/%d)\r\n",
                g_pir_triggered ? "有人" : "无人",
                g_radar_val,
                raw_detected ? "有人" : "无人",
                confirmed ? "有人" : "无人",
                g_no_child_count, PRESENCE_NO_CHILD_DEBOUNCE);

    return confirmed;
}

int presence_service_get_pir_raw(void)
{
    return g_pir_triggered;
}

int presence_service_get_radar_raw(void)
{
    return g_radar_val;
}
