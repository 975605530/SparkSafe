#ifndef TRICOLORED_H
#define TRICOLORED_H

#include "common_def.h"

/**
 * @brief 三色 RGB LED 驱动（SK6812 单总线协议，PWM 分段输出）
 *
 * Guard 端 LED 仅作系统状态指示灯，不参与告警：
 *   - 蓝闪/红闪：等待连接
 *   - 绿闪：全部就绪
 *   - 熄灭：正常工作中
 */

/* ==================== 预设颜色宏 ==================== */

#define TRICOLORED_RED      0xFF, 0x00, 0x00   /**< 红色（紧急报警） */
#define TRICOLORED_GREEN    0x00, 0xFF, 0x00   /**< 绿色（正常/连接） */
#define TRICOLORED_BLUE     0x00, 0x00, 0xFF   /**< 蓝色 */
#define TRICOLORED_ORANGE   0xFF, 0x60, 0x00   /**< 橙色（通风中） */
#define TRICOLORED_OFF      0x00, 0x00, 0x00   /**< 全灭 */

/* ==================== 接口 ==================== */

void tricolored_init(void);
void tricolored_setRGB(uint8_t red, uint8_t green, uint8_t blue);
void tricolored_off(void);
void tricolored_flash(uint8_t red, uint8_t green, uint8_t blue,
                       uint32_t duration_ms, uint8_t times);

/* ---- 单色预设 ---- */

void green_led(void);
void red_led(void);
void blue_led(void);
void led_off(void);

#endif
