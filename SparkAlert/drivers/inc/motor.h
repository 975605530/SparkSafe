#ifndef MOTOR_H
#define MOTOR_H

#include "common_def.h"
#include "errcode.h"

/**
 * @brief 直流减速电机驱动模块（TB6612 全 GPIO 控制，无 PWM）
 *
 * 用于控制车窗升降。当系统判断车内环境危险时，
 * 通过电机自动降窗通风，防止儿童窒息。
 *
 * TB6612 真值表（STBY=1 时生效）：
 *   IN1=0 IN2=0 → 停止（自由滑行）
 *   IN1=1 IN2=0 → 正转（开窗）
 *   IN1=0 IN2=1 → 反转（关窗）
 *   IN1=1 IN2=1 → 制动（刹车）
 *   STBY=0      → 待机（低功耗）
 */

/** 电机动作方向 */
typedef enum {
    MOTOR_DIR_STOP    = 0,    /**< 停止：IN1=0 IN2=0 STBY=1 */
    MOTOR_DIR_OPEN    = 1,    /**< 正转：IN1=1 IN2=0 STBY=1（开窗） */
    MOTOR_DIR_CLOSE   = 2,    /**< 反转：IN1=0 IN2=1 STBY=1（关窗） */
    MOTOR_DIR_BRAKE   = 3,    /**< 制动：IN1=1 IN2=1 STBY=1（急停） */
} motor_dir_t;

/**
 * @brief 初始化电机控制 GPIO（STBY + IN1 + IN2）
 * @return ERRCODE_SUCC 成功
 */
errcode_t motor_init(void);

/**
 * @brief 控制电机运转
 * @param dir         运转方向
 * @param duration_ms 运转时长（毫秒），0=持续运转直到手动停止
 * @return ERRCODE_SUCC 成功
 */
errcode_t motor_run(motor_dir_t dir, uint32_t duration_ms);

/**
 * @brief 立即停止电机（自由滑行，非制动）
 */
errcode_t motor_stop(void);

/**
 * @brief 电机制动（急停刹车）
 */
errcode_t motor_brake(void);

/**
 * @brief 进入待机（STBY=0，低功耗）
 */
errcode_t motor_standby(void);

/**
 * @brief 自动开窗通风（预设行程）
 */
errcode_t motor_auto_open_window(void);

/**
 * @brief 自动关窗（预设行程）
 */
errcode_t motor_auto_close_window(void);

#endif
