/**
 * @file    nearlink.c
 * @brief   星闪 SLE 主设备驱动 — SparkGuard（基于 sle_led_client）
 *
 * Guard 作为 SLE Client，扫描指定 MAC 的 Alert Server，
 * 连接配对后通过 write_req 发送指令，通过 notification 接收响应。
 */

#include "nearlink.h"
#include "nearlink_local.h"
#include "soc_osal.h"
#include <string.h>
#include "sle_common.h"
#include "sle_errcode.h"
#include "sle_ssap_client.h"
#include "sle_connection_manager.h"
#include "sle_device_discovery.h"
#include "common_def.h"

/* ==================== 常量 ==================== */

#define UUID_16BIT_LEN           2
#define UUID_128BIT_LEN          16
#define SLE_SEEK_INTERVAL        100
#define SLE_SEEK_WINDOW          100
#define POLL_DELAY_MS            10

/* ==================== SLE 句柄 ==================== */

static sle_announce_seek_callbacks_t g_seek_cbk    = {0};
static sle_connection_callbacks_t    g_connect_cbk = {0};
static ssapc_callbacks_t             g_ssapc_cbk   = {0};

static sle_addr_t g_remote_addr = {0};
static uint16_t   g_conn_id     = 0;
static ssapc_find_service_result_t g_service = {0};
static uint16_t   g_property_handle = 0;   /* 真正可写的属性句柄 */

/* 待连接的 Alert MAC */
static uint8_t g_alert_mac[SLE_ADDR_LEN] = SLE_ALERT_MAC;

/* ==================== 接收缓冲区（回调 → 轮询） ==================== */

static uint8_t  g_rx_buf[sizeof(nearlink_frame_t)];
static uint16_t g_rx_len    = 0;
static int      g_rx_ready  = 0;
static int      g_connected = 0;

/* 扫描-连接流程状态 */
static int g_pair_done = 0;

static void start_scan(void);   /* 前向声明 */

/* ==================== SSAPC 回调（客户端） ==================== */

static void notification_cbk(uint8_t client_id, uint16_t conn_id,
                              ssapc_handle_value_t *data, errcode_t status)
{
    (void)client_id;
    (void)conn_id;

    osal_printk("[NearLink] notify_cbk: status=0x%x len=%d\r\n",
                status, data ? (int)data->data_len : -1);

    if (status != ERRCODE_SUCC || data == NULL || data->data == NULL)
    {
        osal_printk("[NearLink] notify_cbk dropped: status=0x%x data=%p\r\n",
                    status, (void *)data);
        return;
    }

    if (data->data_len > sizeof(g_rx_buf))
    {
        osal_printk("[NearLink] RX overflow: %d\r\n", data->data_len);
        return;
    }

    (void)memcpy(g_rx_buf, data->data, data->data_len);
    g_rx_len   = data->data_len;
    g_rx_ready = 1;

    osal_printk("[NearLink] RX notify: len=%d cmd=0x%02X\r\n",
                data->data_len,
                (data->data_len >= 2) ? data->data[1] : 0);
}

static void indication_cbk(uint8_t client_id, uint16_t conn_id,
                            ssapc_handle_value_t *data, errcode_t status)
{
    (void)client_id;
    (void)conn_id;
    (void)data;
    (void)status;
}

static void exchange_info_cbk(uint8_t client_id, uint16_t conn_id,
                               ssap_exchange_info_t *param, errcode_t status)
{
    (void)client_id;
    (void)conn_id;
    osal_printk("[NearLink] ExchangeInfo: mtu=%d status=0x%x\r\n",
                param->mtu_size, status);

    if (status == ERRCODE_SUCC)
    {
        ssapc_find_structure_param_t find = {0};
        find.type      = SSAP_FIND_TYPE_PRIMARY_SERVICE;
        find.start_hdl = 1;
        find.end_hdl   = 0xFFFF;
        ssapc_find_structure(0, conn_id, &find);
    }
}

static void find_structure_cbk(uint8_t client_id, uint16_t conn_id,
                                ssapc_find_service_result_t *svc,
                                errcode_t status)
{
    (void)client_id;
    (void)conn_id;
    osal_printk("[NearLink] FindStructure: start=0x%04x end=0x%04x status=0x%x\r\n",
                svc->start_hdl, svc->end_hdl, status);

    if (status == ERRCODE_SUCC)
    {
        g_service.start_hdl = svc->start_hdl;
        g_service.end_hdl   = svc->end_hdl;
        (void)memcpy(&g_service.uuid, &svc->uuid, sizeof(sle_uuid_t));
    }
}

static void find_structure_cmp_cbk(uint8_t client_id, uint16_t conn_id,
                                    ssapc_find_structure_result_t *result,
                                    errcode_t status)
{
    (void)client_id;
    (void)result;
    osal_printk("[NearLink] FindStructureCmp status=0x%x\r\n", status);

    /*
     * 服务发现完成后，继续发现该服务下的属性，拿到真正可写的属性句柄。
     * 注意：本回调对"服务发现"和"属性发现"都会触发，
     * 用 g_property_handle == 0 判断，避免属性发现完成后再次触发形成死循环。
     */
    if (status == ERRCODE_SUCC && g_service.start_hdl != 0 && g_property_handle == 0)
    {
        ssapc_find_structure_param_t find = {0};
        find.type      = SSAP_FIND_TYPE_PROPERTY;
        find.start_hdl = g_service.start_hdl;
        find.end_hdl   = g_service.end_hdl;
        ssapc_find_structure(0, conn_id, &find);
    }
}

static void find_property_cbk(uint8_t client_id, uint16_t conn_id,
                               ssapc_find_property_result_t *prop,
                               errcode_t status)
{
    (void)client_id;
    (void)conn_id;

    if (status == ERRCODE_SUCC && prop != NULL)
    {
        g_property_handle = prop->handle;
        osal_printk("[NearLink] FindProperty: handle=0x%x\r\n", prop->handle);
    }
}

static void write_cfm_cbk(uint8_t client_id, uint16_t conn_id,
                           ssapc_write_result_t *result, errcode_t status)
{
    (void)client_id;
    (void)conn_id;
    osal_printk("[NearLink] WriteCfm: handle=0x%x status=0x%x\r\n",
                (result ? result->handle : 0), status);
}

static void read_cfm_cbk(uint8_t client_id, uint16_t conn_id,
                          ssapc_handle_value_t *data, errcode_t status)
{
    (void)client_id;
    (void)conn_id;
    (void)data;
    (void)status;
}

static void ssapc_register_cbks(void)
{
    g_ssapc_cbk.exchange_info_cb        = exchange_info_cbk;
    g_ssapc_cbk.find_structure_cb       = find_structure_cbk;
    g_ssapc_cbk.find_structure_cmp_cb   = find_structure_cmp_cbk;
    g_ssapc_cbk.ssapc_find_property_cbk = find_property_cbk;
    g_ssapc_cbk.write_cfm_cb            = write_cfm_cbk;
    g_ssapc_cbk.read_cfm_cb             = read_cfm_cbk;
    g_ssapc_cbk.notification_cb         = notification_cbk;
    g_ssapc_cbk.indication_cb           = indication_cbk;
}

/* ==================== 连接回调 ==================== */

static void connect_state_changed_cbk(uint16_t conn_id, const sle_addr_t *addr,
                                       sle_acb_state_t conn_state,
                                       sle_pair_state_t pair_state,
                                       sle_disc_reason_t disc_reason)
{
    (void)addr;
    (void)disc_reason;

    osal_printk("[NearLink] ConnState conn=%d state=%d pair=%d\r\n",
                conn_id, conn_state, pair_state);

    if (conn_state == SLE_ACB_STATE_CONNECTED)
    {
        g_connected = 1;
        g_conn_id   = conn_id;
        if (pair_state == SLE_PAIR_NONE)
        {
            sle_pair_remote_device(&g_remote_addr);
        }
    }
    else if (conn_state == SLE_ACB_STATE_DISCONNECTED)
    {
        g_connected  = 0;
        g_rx_ready   = 0;
        g_pair_done  = 0;
        g_conn_id    = 0;
        g_service.start_hdl = 0;
        g_property_handle   = 0;

        osal_printk("[NearLink] Disconnected, restarting scan in 2s...\r\n");
        osal_msleep(2000);
        sle_remove_all_pairs();  /* 清除旧配对密钥，否则重连会被拒 */
        start_scan();
    }
}

static void pair_complete_cbk(uint16_t conn_id, const sle_addr_t *addr,
                               errcode_t status)
{
    (void)addr;
    osal_printk("[NearLink] PairComplete conn=%d status=0x%x\r\n",
                conn_id, status);
    if (status == ERRCODE_SUCC)
    {
        g_pair_done = 1;
        ssap_exchange_info_t info = {0};
        info.mtu_size = SLE_MTU_SIZE;
        info.version  = 1;
        ssapc_exchange_info_req(1, conn_id, &info);
    }
}

static void connect_register_cbks(void)
{
    g_connect_cbk.connect_state_changed_cb = connect_state_changed_cbk;
    g_connect_cbk.pair_complete_cb         = pair_complete_cbk;
}

/* ==================== 扫描回调 ==================== */

static void sle_enable_cbk(errcode_t status)
{
    osal_printk("[NearLink] SLE enable status=0x%x\r\n", status);
    if (status == ERRCODE_SUCC)
    {
        start_scan();
    }
}

static void seek_enable_cbk(errcode_t status)
{
    (void)status;
}

static void seek_disable_cbk(errcode_t status)
{
    if (status == ERRCODE_SUCC)
    {
        sle_connect_remote_device(&g_remote_addr);
    }
}

static void seek_result_info_cbk(sle_seek_result_info_t *result)
{
    if (result == NULL) return;

    if (memcmp(result->addr.addr, g_alert_mac, SLE_ADDR_LEN) == 0)
    {
        osal_printk("[NearLink] Found Alert: %02x:**:%02x:%02x\r\n",
                    g_alert_mac[0], g_alert_mac[4], g_alert_mac[5]);
        (void)memcpy(&g_remote_addr, &result->addr, sizeof(sle_addr_t));
        sle_stop_seek();
    }
}

static void seek_register_cbks(void)
{
    g_seek_cbk.sle_enable_cb   = sle_enable_cbk;
    g_seek_cbk.seek_enable_cb  = seek_enable_cbk;
    g_seek_cbk.seek_disable_cb = seek_disable_cbk;
    g_seek_cbk.seek_result_cb  = seek_result_info_cbk;
}

static void start_scan(void)
{
    sle_seek_param_t param = {0};
    param.own_addr_type       = 0;
    param.filter_duplicates   = 0;
    param.seek_filter_policy  = 0;
    param.seek_phys           = 1;
    param.seek_type[0]        = 0;
    param.seek_interval[0]    = SLE_SEEK_INTERVAL;
    param.seek_window[0]      = SLE_SEEK_WINDOW;
    sle_set_seek_param(&param);
    sle_start_seek();
}

/* ==================== 发送指令 ==================== */

static errcode_t nearlink_client_write(const uint8_t *data, uint16_t len)
{
    if (!g_connected || g_property_handle == 0)
    {
        return ERRCODE_FAIL;
    }

    ssapc_write_param_t param = {0};
    param.handle    = g_property_handle;
    param.type      = SSAP_PROPERTY_TYPE_VALUE;
    param.data_len  = len;
    param.data      = osal_vmalloc(len);

    if (param.data == NULL)
    {
        return ERRCODE_MALLOC;
    }
    (void)memcpy(param.data, data, len);

    errcode_t ret = ssapc_write_req(0, g_conn_id, &param);
    osal_vfree(param.data);
    return ret;
}

/* ==================== 接口实现 ==================== */

errcode_t nearlink_init(void)
{
    static int g_inited = 0;
    if (g_inited) return ERRCODE_SUCC;
    g_inited = 1;

    osal_printk("[NearLink] Init SLE client, target=%02x:%02x...\r\n",
                g_alert_mac[0], g_alert_mac[5]);

    osal_msleep(5000);

    seek_register_cbks();
    connect_register_cbks();
    ssapc_register_cbks();

    if (sle_announce_seek_register_callbacks(&g_seek_cbk) != ERRCODE_SUCC)
    {
        osal_printk("[NearLink] seek cbk fail!\r\n");
        return ERRCODE_FAIL;
    }
    if (sle_connection_register_callbacks(&g_connect_cbk) != ERRCODE_SUCC)
    {
        osal_printk("[NearLink] conn cbk fail!\r\n");
        return ERRCODE_FAIL;
    }
    if (ssapc_register_callbacks(&g_ssapc_cbk) != ERRCODE_SUCC)
    {
        osal_printk("[NearLink] ssapc cbk fail!\r\n");
        return ERRCODE_FAIL;
    }
    if (enable_sle() != ERRCODE_SUCC)
    {
        osal_printk("[NearLink] enable_sle fail!\r\n");
        return ERRCODE_FAIL;
    }

    /* 清除旧的配对信息，避免重新烧录后密钥不匹配导致配对被拒 */
    sle_remove_all_pairs();

    /* enable_sle 成功后 sle_enable_cbk 会调用 start_scan */
    osal_printk("[NearLink] Init done, scanning for Alert...\r\n");
    return ERRCODE_SUCC;
}

errcode_t nearlink_deinit(void)
{
    g_connected = 0;
    g_rx_ready  = 0;
    g_pair_done = 0;
    return ERRCODE_SUCC;
}

errcode_t nearlink_send_frame(const nearlink_frame_t *frame)
{
    if (!g_connected)
    {
        return ERRCODE_FAIL;
    }
    if (frame == NULL)
    {
        return ERRCODE_INVALID_PARAM;
    }

    uint8_t buf[sizeof(nearlink_frame_t)];
    (void)memcpy(buf, frame, sizeof(nearlink_frame_t));
    buf[0] = NEARLINK_HEADER_SYNC;

    osal_printk("[NearLink] TX frame: cmd=0x%02X len=%d\r\n",
                frame->cmd, frame->len);
    return nearlink_client_write(buf, sizeof(nearlink_frame_t));
}

errcode_t nearlink_recv_frame(nearlink_frame_t *frame, uint32_t timeout_ms)
{
    if (frame == NULL)
    {
        return ERRCODE_INVALID_PARAM;
    }

    uint32_t elapsed = 0;
    while (!g_rx_ready)
    {
        osal_msleep(POLL_DELAY_MS);
        elapsed += POLL_DELAY_MS;
        if (timeout_ms > 0 && elapsed >= timeout_ms)
        {
            return ERRCODE_FAIL;
        }
    }

    uint16_t copy_len = (g_rx_len < sizeof(nearlink_frame_t)) ? g_rx_len : sizeof(nearlink_frame_t);
    (void)memcpy(frame, g_rx_buf, copy_len);
    g_rx_ready = 0;

    if (frame->sync != NEARLINK_HEADER_SYNC)
    {
        osal_printk("[NearLink] Bad sync: 0x%02X\r\n", frame->sync);
        return ERRCODE_FAIL;
    }

    osal_printk("[NearLink] RX frame: cmd=0x%02X len=%d\r\n",
                frame->cmd, frame->len);
    return ERRCODE_SUCC;
}

int nearlink_is_peer_online(void)
{
    return g_connected;
}

int nearlink_is_service_ready(void)
{
    return (g_connected && g_property_handle != 0) ? 1 : 0;
}
