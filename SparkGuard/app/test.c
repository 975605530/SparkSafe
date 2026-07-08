/**
 * @file    test.c
 * @brief   SparkGuard 星闪 NearLink 通信测试
 *
 * 测试流程：
 *   1. 初始化 NearLink（SLE Client，开始扫描）
 *   2. 等待发现并连接 SparkAlert
 *   3. 依次发送测试指令，等待并验证 Alert 的应答
 *
 * 测试命令序列（对应 Alert test.c 的处理逻辑）：
 *   HEARTBEAT   → 期待 ACK
 *   STATUS_QUERY → 期待状态上报
 *   ALARM_ON    → 期待 ACK
 *   ALARM_OFF   → 期待 ACK
 *   WINDOW_OPEN → 期待 ACK
 *   WINDOW_CLOSE→ 期待 ACK
 */

#include "common_def.h"
#include "soc_osal.h"
#include "app_init.h"
#include "string.h"
#include "nearlink.h"            /* 内部已包含 protocol.h */

/* ==================== CRC-8 计算（多项式 0x07） ==================== */

static uint8_t crc8_calc(const uint8_t *data, uint8_t len)
{
    uint8_t crc = 0x00;
    for (uint8_t i = 0; i < len; i++)
    {
        crc ^= data[i];
        for (uint8_t j = 0; j < 8; j++)
        {
            if (crc & 0x80)
            {
                crc = (uint8_t)((crc << 1) ^ 0x07);
            }
            else
            {
                crc <<= 1;
            }
        }
    }
    return crc;
}

/* ==================== 构建指令帧 ==================== */

static void frame_build(nearlink_frame_t *frame, uint8_t cmd,
                         const uint8_t *data, uint8_t data_len)
{
    frame->sync = NEARLINK_HEADER_SYNC;
    frame->cmd  = cmd;
    frame->len  = (uint8_t)((data_len > NEARLINK_PAYLOAD_MAX) ? NEARLINK_PAYLOAD_MAX : data_len);

    if (data != NULL && frame->len > 0)
    {
        (void)memcpy(frame->payload, data, frame->len);
    }

    /* CRC-8 覆盖 cmd + len + payload */
    uint8_t crc_buf[1 + 1 + NEARLINK_PAYLOAD_MAX];
    crc_buf[0] = frame->cmd;
    crc_buf[1] = frame->len;
    if (frame->len > 0)
    {
        (void)memcpy(&crc_buf[2], frame->payload, frame->len);
    }
    frame->crc = crc8_calc(crc_buf, (uint8_t)(2 + frame->len));
}

/* ==================== 校验应答帧 ==================== */

static int frame_validate(const nearlink_frame_t *frame)
{
    if (frame->len > NEARLINK_PAYLOAD_MAX)
    {
        return 0;
    }

    uint8_t buf[1 + 1 + NEARLINK_PAYLOAD_MAX];
    buf[0] = frame->cmd;
    buf[1] = frame->len;
    (void)memcpy(&buf[2], frame->payload, frame->len);
    uint8_t calc = crc8_calc(buf, (uint8_t)(2 + frame->len));

    return (calc == frame->crc) ? 1 : 0;
}

/* ==================== 命令名查表 ==================== */

static const char *cmd_name(uint8_t cmd)
{
    switch (cmd)
    {
    case NEARLINK_CMD_NONE:          return "NONE";
    case NEARLINK_CMD_ALARM_ON:      return "ALARM_ON";
    case NEARLINK_CMD_ALARM_OFF:     return "ALARM_OFF";
    case NEARLINK_CMD_WINDOW_OPEN:   return "WINDOW_OPEN";
    case NEARLINK_CMD_WINDOW_CLOSE:  return "WINDOW_CLOSE";
    case NEARLINK_CMD_HEARTBEAT:     return "HEARTBEAT";
    case NEARLINK_CMD_STATUS_QUERY:  return "STATUS_QUERY";
    case NEARLINK_CMD_STATUS_REPORT: return "STATUS_REPORT";
    default:                         return "UNKNOWN";
    }
}

/* ==================== 发送指令并等待应答 ==================== */

static int test_send_and_recv(nearlink_frame_t *tx, nearlink_frame_t *rx,
                               uint32_t timeout_ms)
{
    errcode_t ret;

    ret = nearlink_send_frame(tx);
    if (ret != ERRCODE_SUCC)
    {
        osal_printk("[Test]   SEND FAIL: 0x%x\r\n", ret);
        return -1;
    }
    osal_printk("[Test]   TX OK\r\n");

    ret = nearlink_recv_frame(rx, timeout_ms);
    if (ret != ERRCODE_SUCC)
    {
        osal_printk("[Test]   RECV FAIL: 0x%x (timeout?)\r\n", ret);
        return -1;
    }

    osal_printk("[Test]   RX: cmd=0x%02X (%s) len=%d payload[0]=0x%02X\r\n",
                rx->cmd, cmd_name(rx->cmd), rx->len,
                (rx->len > 0) ? rx->payload[0] : 0);

    /* 校验 CRC */
    if (!frame_validate(rx))
    {
        osal_printk("[Test]   WARN: CRC mismatch\r\n");
    }

    return 0;
}

/* ==================== 测试任务 ==================== */

static int nearlink_test_task(void *arg)
{
    (void)arg;

    osal_printk("\r\n");
    osal_printk("========================================\r\n");
    osal_printk("  SparkGuard NearLink 通信测试\r\n");
    osal_printk("========================================\r\n\r\n");

    /* ---- 1. 初始化 NearLink（SLE Client，开始扫描） ---- */
    osal_printk("[Test] Initializing NearLink...\r\n");
    errcode_t ret = nearlink_init();
    if (ret != ERRCODE_SUCC)
    {
        osal_printk("[Test] FAIL: nearlink_init() = 0x%x\r\n", ret);
        while (1)
        {
            osal_msleep(1000);
        }
    }
    osal_printk("[Test] NearLink OK, scanning for SparkAlert...\r\n\r\n");

    /* ---- 2. 等待连接 ---- */
    osal_printk("[Test] Waiting for connection to Alert...\r\n");
    uint32_t wait_elapsed = 0;
    while (!nearlink_is_peer_online())
    {
        osal_msleep(500);
        wait_elapsed += 500;
        if (wait_elapsed >= 60000)   /* 最多等 60 秒 */
        {
            osal_printk("[Test] FAIL: Connection timeout\r\n");
            while (1)
            {
                osal_msleep(1000);
            }
        }
    }
    osal_printk("[Test] Connected to Alert!\r\n");

    /* 等待配对 + MTU 交换 + 服务发现完成 */
    osal_printk("[Test] Waiting for service discovery...\r\n");
    {
        uint32_t svc_wait = 0;
        while (!nearlink_is_service_ready())
        {
            osal_msleep(200);
            svc_wait += 200;
            if (svc_wait >= 15000)
            {
                osal_printk("[Test] FAIL: Service discovery timeout\r\n");
                while (1) { osal_msleep(1000); }
            }
        }
    }
    osal_printk("[Test] Service ready.\r\n\r\n");

    /* ---- 3. 测试序列 ---- */
    osal_printk("========================================\r\n");
    osal_printk("  开始指令测试\r\n");
    osal_printk("========================================\r\n\r\n");

    nearlink_frame_t tx_frame, rx_frame;
    uint32_t test_num = 0;
    int pass_count = 0;
    int fail_count = 0;

    /* 测试 1：心跳 */
    test_num++;
    osal_printk("[Test] === #%d HEARTBEAT ===\r\n", test_num);
    (void)memset(&tx_frame, 0, sizeof(tx_frame));
    (void)memset(&rx_frame, 0, sizeof(rx_frame));
    frame_build(&tx_frame, NEARLINK_CMD_HEARTBEAT, NULL, 0);
    if (test_send_and_recv(&tx_frame, &rx_frame, 3000) == 0 &&
        rx_frame.cmd == NEARLINK_CMD_HEARTBEAT &&
        rx_frame.payload[0] == 0x00)
    {
        osal_printk("[Test]   PASS\r\n\r\n");
        pass_count++;
    }
    else
    {
        osal_printk("[Test]   FAIL\r\n\r\n");
        fail_count++;
    }

    osal_msleep(5000);  /* 等待 Alert 执行硬件动作 */

    /* 测试 2：查询状态 */
    test_num++;
    osal_printk("[Test] === #%d STATUS_QUERY ===\r\n", test_num);
    (void)memset(&tx_frame, 0, sizeof(tx_frame));
    (void)memset(&rx_frame, 0, sizeof(rx_frame));
    frame_build(&tx_frame, NEARLINK_CMD_STATUS_QUERY, NULL, 0);
    if (test_send_and_recv(&tx_frame, &rx_frame, 3000) == 0 &&
        rx_frame.cmd == NEARLINK_CMD_STATUS_REPORT &&
        rx_frame.payload[0] == 0x00)
    {
        osal_printk("[Test]   PASS (status=%02X %02X %02X %02X)\r\n\r\n",
                    rx_frame.payload[0], rx_frame.payload[1],
                    rx_frame.payload[2], rx_frame.payload[3]);
        pass_count++;
    }
    else
    {
        osal_printk("[Test]   FAIL\r\n\r\n");
        fail_count++;
    }

    osal_msleep(5000);  /* 等待 Alert 执行硬件动作 */

    /* 测试 3：开启报警 */
    test_num++;
    osal_printk("[Test] === #%d ALARM_ON ===\r\n", test_num);
    (void)memset(&tx_frame, 0, sizeof(tx_frame));
    (void)memset(&rx_frame, 0, sizeof(rx_frame));
    frame_build(&tx_frame, NEARLINK_CMD_ALARM_ON, NULL, 0);
    if (test_send_and_recv(&tx_frame, &rx_frame, 3000) == 0 &&
        rx_frame.cmd == NEARLINK_CMD_ALARM_ON &&
        rx_frame.payload[0] == 0x00)
    {
        osal_printk("[Test]   PASS\r\n\r\n");
        pass_count++;
    }
    else
    {
        osal_printk("[Test]   FAIL\r\n\r\n");
        fail_count++;
    }

    osal_msleep(5000);  /* 等待 Alert 执行硬件动作 */

    /* 测试 4：关闭报警 */
    test_num++;
    osal_printk("[Test] === #%d ALARM_OFF ===\r\n", test_num);
    (void)memset(&tx_frame, 0, sizeof(tx_frame));
    (void)memset(&rx_frame, 0, sizeof(rx_frame));
    frame_build(&tx_frame, NEARLINK_CMD_ALARM_OFF, NULL, 0);
    if (test_send_and_recv(&tx_frame, &rx_frame, 3000) == 0 &&
        rx_frame.cmd == NEARLINK_CMD_ALARM_OFF &&
        rx_frame.payload[0] == 0x00)
    {
        osal_printk("[Test]   PASS\r\n\r\n");
        pass_count++;
    }
    else
    {
        osal_printk("[Test]   FAIL\r\n\r\n");
        fail_count++;
    }

    osal_msleep(5000);  /* 等待 Alert 执行硬件动作 */

    /* 测试 5：开窗 */
    test_num++;
    osal_printk("[Test] === #%d WINDOW_OPEN ===\r\n", test_num);
    (void)memset(&tx_frame, 0, sizeof(tx_frame));
    (void)memset(&rx_frame, 0, sizeof(rx_frame));
    frame_build(&tx_frame, NEARLINK_CMD_WINDOW_OPEN, NULL, 0);
    if (test_send_and_recv(&tx_frame, &rx_frame, 3000) == 0 &&
        rx_frame.cmd == NEARLINK_CMD_WINDOW_OPEN &&
        rx_frame.payload[0] == 0x00)
    {
        osal_printk("[Test]   PASS\r\n\r\n");
        pass_count++;
    }
    else
    {
        osal_printk("[Test]   FAIL\r\n\r\n");
        fail_count++;
    }

    osal_msleep(5000);  /* 等待 Alert 执行硬件动作 */

    /* 测试 6：关窗 */
    test_num++;
    osal_printk("[Test] === #%d WINDOW_CLOSE ===\r\n", test_num);
    (void)memset(&tx_frame, 0, sizeof(tx_frame));
    (void)memset(&rx_frame, 0, sizeof(rx_frame));
    frame_build(&tx_frame, NEARLINK_CMD_WINDOW_CLOSE, NULL, 0);
    if (test_send_and_recv(&tx_frame, &rx_frame, 3000) == 0 &&
        rx_frame.cmd == NEARLINK_CMD_WINDOW_CLOSE &&
        rx_frame.payload[0] == 0x00)
    {
        osal_printk("[Test]   PASS\r\n\r\n");
        pass_count++;
    }
    else
    {
        osal_printk("[Test]   FAIL\r\n\r\n");
        fail_count++;
    }

    /* ---- 4. 结果汇总 ---- */
    osal_printk("========================================\r\n");
    osal_printk("  测试结束: PASS=%d FAIL=%d / %d\r\n",
                pass_count, fail_count, test_num);
    osal_printk("========================================\r\n\r\n");

    osal_printk("[Test] Idle loop, press reset to re-run.\r\n");
    while (1)
    {
        osal_msleep(10000);
    }

    return 0;
}

/* ==================== 入口 ==================== */

static void test_entry(void)
{
    osal_task *task_handle = NULL;
    osal_kthread_lock();
    task_handle = osal_kthread_create(
        (osal_kthread_handler)nearlink_test_task,
        0,
        "NearlinkTest",
        0x2000);
    if (task_handle != NULL)
    {
        osal_kthread_set_priority(task_handle, 24);
        osal_kfree(task_handle);
    }
    osal_kthread_unlock();
}

app_run(test_entry);
