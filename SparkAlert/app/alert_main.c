/**
 * @file    alert_main.c
 * @brief   SparkAlert 报警单元 — 应用入口
 *
 * 本文件为车内儿童遗留智能监测与预警系统的报警单元入口。
 * 安装于仪表台/车外，作为星闪从设备等待监测单元连接。
 * 接收指令后驱动蜂鸣器报警、电机开窗。LED 仅作连接状态指示灯。
 *
 * 工作流程：
 *   while(1)
 *   {
 *     1. alert_link_service_loop() — 等消息 → 分发执行
 *     2. 短休眠（100ms）保证任务调度友好
 *   }
 *
 * 调用链：alert_main.c → alert_link_service → drivers
 */

#include "common_def.h"
#include "soc_osal.h"
#include "app_init.h"
#include "alert_link_service.h"

/* ==================== 任务配置 ==================== */

#define ALERT_TASK_PRIO        24
#define ALERT_TASK_STACK_SIZE  0x2000

/** 主循环间隔（毫秒）— 保持短周期以保证消息响应及时 */
#define ALERT_LOOP_INTERVAL_MS 100

/* ==================== 报警任务 ==================== */

static int alert_task(void *arg)
{
    (void)arg;

    osal_printk("\r\n");
    osal_printk("========================================\r\n");
    osal_printk("  SparkAlert 报警单元 v1.0\r\n");
    osal_printk("  车内儿童遗留智能监测与预警系统\r\n");
    osal_printk("========================================\r\n\r\n");

    /* 1. 初始化报警服务（星闪从设备 + 蜂鸣器 + 三色灯 + 电机） */
    alert_link_service_init();

    osal_printk("[AlertMain] Entering main loop, waiting for Guard...\r\n\r\n");

    /* 2. 主循环 */
    while (1)
    {
        /*
         *    等待星闪消息 → 解析命令 → 分发到驱动执行 → 回复响应
         */
        alert_link_service_loop();

        /* 短休眠，保证对其他任务的调度友好 */
        osal_msleep(ALERT_LOOP_INTERVAL_MS);
    }

    return 0;
}

/* ==================== 入口 ==================== */

static void alert_entry(void)
{
    osal_task *task_handle = NULL;
    osal_kthread_lock();
    task_handle = osal_kthread_create((osal_kthread_handler)alert_task,
        0, "AlertTask", ALERT_TASK_STACK_SIZE);
    if (task_handle != NULL)
    {
        osal_kthread_set_priority(task_handle, ALERT_TASK_PRIO);
        osal_kfree(task_handle);
    }
    osal_kthread_unlock();
}

app_run(alert_entry);
