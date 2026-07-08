/**
 * @file    test.c
 * @brief   SparkAlert — LED + 蜂鸣器 硬件测试
 *
 * 依次测试 RGB LED 各颜色 和 蜂鸣器各频率。
 */

#include "common_def.h"
#include "soc_osal.h"
#include "app_init.h"
#include "tricolored.h"
#include "buzzer.h"

/* ==================== 测试任务 ==================== */

static int alert_test_task(void *arg)
{
    (void)arg;

    osal_printk("\r\n");
    osal_printk("========================================\r\n");
    osal_printk("  SparkAlert LED + 蜂鸣器 硬件测试\r\n");
    osal_printk("========================================\r\n\r\n");

    /* ---- 1. 初始化 ---- */
    osal_printk("[Test] Initializing LED + Buzzer...\r\n");
    tricolored_init();
    buzzer_init();
    osal_printk("[Test] Init OK.\r\n\r\n");

    while (1)
    {
        /* ==================== LED 纯色测试 ==================== */
        osal_printk("[Test] === LED 纯色 ===\r\n");

        osal_printk("[Test] Red\r\n");
        tricolored_setRGB(0xFF, 0x00, 0x00);
        osal_msleep(1500);

        osal_printk("[Test] Green\r\n");
        tricolored_setRGB(0x00, 0xFF, 0x00);
        osal_msleep(1500);

        osal_printk("[Test] Blue\r\n");
        tricolored_setRGB(0x00, 0x00, 0xFF);
        osal_msleep(1500);

        osal_printk("[Test] Off\r\n");
        tricolored_off();
        osal_msleep(1000);

        /* ==================== 蜂鸣器 频率测试 ==================== */
        osal_printk("[Test] === 蜂鸣器 ===\r\n");

        osal_printk("[Test] Buzzer OFF\r\n");
        buzzer_off();
        osal_msleep(1000);

        osal_printk("[Test] Buzzer REMIND 2000Hz\r\n");
        buzzer_beep(1000, BUZZER_FREQ_REMIND);
        osal_msleep(1000);

        osal_printk("[Test] Buzzer WARNING 3000Hz\r\n");
        buzzer_beep(1000, BUZZER_FREQ_WARNING);
        osal_msleep(1000);

        osal_printk("[Test] Buzzer URGENT 4000Hz\r\n");
        buzzer_beep(1000, BUZZER_FREQ_URGENT);
        osal_msleep(1000);

        osal_printk("[Test] Buzzer OFF\r\n");
        buzzer_off();
        osal_msleep(1000);

        /* ==================== LED + 蜂鸣器 联动 ==================== */
        osal_printk("[Test] === 联动 ===\r\n");

        osal_printk("[Test] RED + URGENT\r\n");
        tricolored_setRGB(0xFF, 0x00, 0x00);
        buzzer_set_pattern(BUZZER_PATTERN_CONTINUE);
        osal_msleep(2000);

        osal_printk("[Test] OFF\r\n");
        tricolored_off();
        buzzer_off();
        osal_msleep(1000);

        osal_printk("\r\n");
    }

    return 0;
}

/* ==================== 入口 ==================== */

static void test_entry(void)
{
    osal_task *task_handle = NULL;
    osal_kthread_lock();
    task_handle = osal_kthread_create(
        (osal_kthread_handler)alert_test_task,
        0,
        "AlertTest",
        0x1000);
    if (task_handle != NULL)
    {
        osal_kthread_set_priority(task_handle, 24);
        osal_kfree(task_handle);
    }
    osal_kthread_unlock();
}

app_run(test_entry);
