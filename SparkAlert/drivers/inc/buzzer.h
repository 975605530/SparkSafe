#ifndef BUZZER_H
#define BUZZER_H

#include "common_def.h"
#include "errcode.h"

/**
 * @brief 蜂鸣器驱动模块（PWM 驱动）
 *
 * 使用 PWM 输出驱动蜂鸣器，通过调整频率控制音调高低，
 * 通过占空比控制音量（默认 50%）。
 *
 * 引脚：GPIO_09，复用模式 PIN_MODE_1（PWM）
 */

/* ==================== 频率宏（可调整） ==================== */

#define BUZZER_FREQ_URGENT     2000    /**< 紧急长鸣 (Hz) — MLT-8530 谐振点 */
#define BUZZER_FREQ_WARNING    1500    /**< 警告 (Hz) */
#define BUZZER_FREQ_REMIND     1000    /**< 提醒 (Hz) */
#define BUZZER_DUTY_PERCENT     80     /**< 占空比 (%) */

/* ==================== 报警模式 ==================== */

typedef enum {
    BUZZER_PATTERN_OFF      = 0,    /**< 关闭 */
    BUZZER_PATTERN_SLOW     = 1,    /**< 慢速间歇（提醒，低频） */
    BUZZER_PATTERN_FAST     = 2,    /**< 快速间歇（警告，中频） */
    BUZZER_PATTERN_CONTINUE = 3,    /**< 持续长鸣（紧急，高频） */
} buzzer_pattern_t;

/* ==================== 接口 ==================== */

/**
 * @brief 初始化蜂鸣器 PWM
 * @return ERRCODE_SUCC 成功，其他值失败
 */
errcode_t buzzer_init(void);

/**
 * @brief 设置蜂鸣器报警模式（非阻塞，立即返回）
 * @param pattern 报警模式
 * @return ERRCODE_SUCC 成功
 */
errcode_t buzzer_set_pattern(buzzer_pattern_t pattern);

/**
 * @brief 立即关闭蜂鸣器
 */
errcode_t buzzer_off(void);

/**
 * @brief 蜂鸣器单次短鸣（阻塞，用于操作反馈）
 * @param duration_ms 鸣叫时长（毫秒）
 * @param freq_hz     频率（Hz），0 则使用默认提醒频率
 * @return ERRCODE_SUCC 成功
 */
errcode_t buzzer_beep(uint32_t duration_ms, uint32_t freq_hz);

#endif
