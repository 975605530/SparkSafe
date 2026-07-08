/**
 * @file    nearlink.c
 * @brief   星闪 SLE 从设备驱动 — SparkAlert
 *
 * Alert 作为 SLE Server 广播等待 Guard 连接。
 * 接收 Guard 写请求 → 通过回调存入共享缓冲区，
 * near_wait_frame() 轮询取出交给上层。
 */

#include "nearlink.h"
#include "nearlink_local.h"
#include "soc_osal.h"
#include <string.h>
#include "sle_common.h"
#include "sle_errcode.h"
#include "sle_ssap_server.h"
#include "sle_connection_manager.h"
#include "sle_device_discovery.h"
#include "common_def.h"

/* ==================== 常量 ==================== */

#define UUID_LEN_2               2
#define SLE_OCTET_BIT_LEN        8
#define SLE_MTU_SIZE             300

#define SLE_CONN_INTV_MIN        0x64
#define SLE_CONN_INTV_MAX        0x64
#define SLE_ADV_INTV_MIN         0xC8
#define SLE_ADV_INTV_MAX         0xC8
#define SLE_CONN_SUPERVISION     0x1F4
#define SLE_CONN_MAX_LATENCY     0x1F3
#define SLE_ADV_TX_POWER         10
#define SLE_ADV_HANDLE           1
#define SLE_ADV_DATA_LEN_MAX     251
#define SLE_ADV_NAME_MAX         15

#define POLL_DELAY_MS            10

/* ==================== 广播 AD 数据类型（示例头文件） ==================== */

typedef enum {
    SLE_ADV_CHANNEL_MAP_77 = 0x01,
    SLE_ADV_CHANNEL_MAP_78 = 0x02,
    SLE_ADV_CHANNEL_MAP_79 = 0x04,
    SLE_ADV_CHANNEL_MAP_DEFAULT = 0x07
} sle_adv_channel_map_t;

typedef enum {
    SLE_ADV_DATA_TYPE_DISCOVERY_LEVEL                   = 0x01,
    SLE_ADV_DATA_TYPE_ACCESS_MODE                       = 0x02,
    SLE_ADV_DATA_TYPE_SERVICE_DATA_16BIT_UUID           = 0x03,
    SLE_ADV_DATA_TYPE_SERVICE_DATA_128BIT_UUID          = 0x04,
    SLE_ADV_DATA_TYPE_COMPLETE_LIST_OF_16BIT_SERVICE_UUIDS  = 0x05,
    SLE_ADV_DATA_TYPE_COMPLETE_LIST_OF_128BIT_SERVICE_UUIDS = 0x06,
    SLE_ADV_DATA_TYPE_INCOMPLETE_LIST_OF_16BIT_SERVICE_UUIDS  = 0x07,
    SLE_ADV_DATA_TYPE_INCOMPLETE_LIST_OF_128BIT_SERVICE_UUIDS = 0x08,
    SLE_ADV_DATA_TYPE_SERVICE_STRUCTURE_HASH_VALUE      = 0x09,
    SLE_ADV_DATA_TYPE_SHORTENED_LOCAL_NAME              = 0x0A,
    SLE_ADV_DATA_TYPE_COMPLETE_LOCAL_NAME               = 0x0B,
    SLE_ADV_DATA_TYPE_TX_POWER_LEVEL                    = 0x0C,
    SLE_ADV_DATA_TYPE_SLB_COMMUNICATION_DOMAIN          = 0x0D,
    SLE_ADV_DATA_TYPE_SLB_MEDIA_ACCESS_LAYER_ID         = 0x0E,
    SLE_ADV_DATA_TYPE_EXTENDED                          = 0xFE,
    SLE_ADV_DATA_TYPE_MANUFACTURER_SPECIFIC_DATA        = 0xFF
} sle_adv_data_type_t;

struct sle_adv_common_value {
    uint8_t length;
    uint8_t type;
    uint8_t value;
};

/* ==================== UUID 编码宏 ==================== */

#define encode2byte_little(_ptr, data)           \
    do {                                         \
        *(uint8_t *)((_ptr) + 1) = (uint8_t)((data) >> 8); \
        *(uint8_t *)(_ptr) = (uint8_t)(data);    \
    } while (0)

static uint8_t g_sle_uuid_base[] = {
    0x37, 0xBE, 0xA8, 0x80, 0xFC, 0x70, 0x11, 0xEA,
    0xB7, 0x20, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00
};

/* ==================== SLE 句柄 ==================== */

static char     g_app_uuid[UUID_LEN_2] = {0x0, 0x0};
static char     g_property_val[SLE_OCTET_BIT_LEN] = {0};
static uint16_t g_conn_id        = 0;
static uint8_t  g_server_id      = 0;
static uint16_t g_service_handle = 0;
static uint16_t g_property_handle = 0;

/* ==================== 接收缓冲区（回调 → 轮询） ==================== */

static uint8_t  g_rx_buf[sizeof(nearlink_frame_t)];
static uint16_t g_rx_len    = 0;
static int      g_rx_ready  = 0;
static int      g_connected = 0;

/* ==================== 内部 UUID 工具 ==================== */

static void sle_uuid_set_u2(uint16_t u2, sle_uuid_t *out)
{
    (void)memcpy(out->uuid, g_sle_uuid_base, SLE_UUID_LEN);
    out->len = UUID_LEN_2;
    encode2byte_little(&out->uuid[14], u2);
}

/* ==================== 发送通知（server → client） ==================== */

static errcode_t nearlink_server_send_notify(const uint8_t *data, uint16_t len)
{
    ssaps_ntf_ind_t param = {0};
    param.handle    = g_property_handle;
    param.type      = SSAP_PROPERTY_TYPE_VALUE;
    param.value     = osal_vmalloc(len);
    param.value_len = len;

    if (param.value == NULL)
    {
        return ERRCODE_MALLOC;
    }
    (void)memcpy(param.value, data, len);

    errcode_t ret = ssaps_notify_indicate(g_server_id, g_conn_id, &param);
    osal_printk("[NearLink] notify_indicate: sid=0x%x conn=0x%x handle=0x%x ret=0x%x\r\n",
                g_server_id, g_conn_id, g_property_handle, ret);
    osal_vfree(param.value);
    return ret;
}

/* ==================== SSAPS 回调 ==================== */

static void ssaps_write_request_cbk(uint8_t server_id, uint16_t conn_id,
                                     ssaps_req_write_cb_t *cb, errcode_t status)
{
    (void)server_id;
    (void)conn_id;
    (void)status;

    if (cb == NULL || cb->value == NULL || cb->length == 0)
    {
        return;
    }

    if (cb->length > sizeof(g_rx_buf))
    {
        osal_printk("[NearLink] RX overflow: %d > %d\r\n",
                    cb->length, (int)sizeof(g_rx_buf));
        return;
    }

    (void)memcpy(g_rx_buf, cb->value, cb->length);
    g_rx_len   = cb->length;
    g_rx_ready = 1;

    osal_printk("[NearLink] RX write_req: len=%d cmd=0x%02X\r\n",
                cb->length, cb->value[1]);
}

static void ssaps_read_request_cbk(uint8_t server_id, uint16_t conn_id,
                                    ssaps_req_read_cb_t *cb, errcode_t status)
{
    (void)server_id;
    (void)conn_id;
    (void)cb;
    (void)status;
}

static void ssaps_mtu_changed_cbk(uint8_t server_id, uint16_t conn_id,
                                   ssap_exchange_info_t *mtu, errcode_t status)
{
    (void)server_id;
    (void)conn_id;
    (void)mtu;
    (void)status;
}

static void ssaps_start_service_cbk(uint8_t server_id, uint16_t handle,
                                     errcode_t status)
{
    (void)server_id;
    (void)handle;
    (void)status;
}

static errcode_t ssaps_register_cbks(void)
{
    ssaps_callbacks_t cbk = {0};
    cbk.start_service_cb   = ssaps_start_service_cbk;
    cbk.mtu_changed_cb     = ssaps_mtu_changed_cbk;
    cbk.read_request_cb    = ssaps_read_request_cbk;
    cbk.write_request_cb   = ssaps_write_request_cbk;
    return ssaps_register_callbacks(&cbk);
}

/* ==================== 连接状态回调 ==================== */

static void connect_state_changed_cbk(uint16_t conn_id, const sle_addr_t *addr,
                                       sle_acb_state_t conn_state,
                                       sle_pair_state_t pair_state,
                                       sle_disc_reason_t disc_reason)
{
    (void)pair_state;
    (void)disc_reason;

    osal_printk("[NearLink] ConnState conn=%d state=%d addr:%02x:**:%02x:%02x\r\n",
                conn_id, conn_state,
                addr->addr[0], addr->addr[4], addr->addr[5]);

    g_conn_id = conn_id;

    if (conn_state == SLE_ACB_STATE_CONNECTED)
    {
        g_connected = 1;
    }
    else if (conn_state == SLE_ACB_STATE_DISCONNECTED)
    {
        g_connected = 0;
        g_rx_ready  = 0;
        sle_start_announce(SLE_ADV_HANDLE);
    }
}

static void pair_complete_cbk(uint16_t conn_id, const sle_addr_t *addr,
                               errcode_t status)
{
    (void)addr;
    osal_printk("[NearLink] PairComplete conn=%d status=0x%x\r\n",
                conn_id, status);
}

static errcode_t conn_register_cbks(void)
{
    sle_connection_callbacks_t cbk = {0};
    cbk.connect_state_changed_cb = connect_state_changed_cbk;
    cbk.pair_complete_cb         = pair_complete_cbk;
    return sle_connection_register_callbacks(&cbk);
}

/* ==================== UUID Server（service + property） ==================== */

static errcode_t server_service_add(void)
{
    sle_uuid_t uuid = {0};
    sle_uuid_set_u2(SLE_UUID_SERVER_SERVICE, &uuid);
    errcode_t ret = ssaps_add_service_sync(g_server_id, &uuid, true, &g_service_handle);
    if (ret != ERRCODE_SUCC)
    {
        osal_printk("[NearLink] Add service fail: 0x%x\r\n", ret);
        return ERRCODE_FAIL;
    }
    return ERRCODE_SUCC;
}

static errcode_t server_property_add(void)
{
    ssaps_property_info_t prop = {0};
    ssaps_desc_info_t     desc = {0};
    uint8_t ntf_val[] = {0x01, 0x0};

    prop.permissions = SSAP_PERMISSION_READ | SSAP_PERMISSION_WRITE;
    sle_uuid_set_u2(SLE_UUID_SERVER_PROPERTY, &prop.uuid);
    prop.operate_indication = SSAP_OPERATE_INDICATION_BIT_READ |
                              SSAP_OPERATE_INDICATION_BIT_NOTIFY;
    prop.value = osal_vmalloc(sizeof(g_property_val));
    if (prop.value == NULL)
    {
        return ERRCODE_MALLOC;
    }
    (void)memcpy(prop.value, g_property_val, sizeof(g_property_val));

    errcode_t ret = ssaps_add_property_sync(g_server_id, g_service_handle,
                                             &prop, &g_property_handle);
    osal_vfree(prop.value);
    if (ret != ERRCODE_SUCC)
    {
        osal_printk("[NearLink] Add property fail: 0x%x\r\n", ret);
        return ERRCODE_FAIL;
    }

    /* descriptor */
    desc.permissions = SSAP_PERMISSION_READ | SSAP_PERMISSION_WRITE;
    desc.type        = SSAP_DESCRIPTOR_USER_DESCRIPTION;
    desc.operate_indication = SSAP_OPERATE_INDICATION_BIT_READ |
                              SSAP_OPERATE_INDICATION_BIT_WRITE;
    desc.value      = ntf_val;
    desc.value_len  = sizeof(ntf_val);

    ret = ssaps_add_descriptor_sync(g_server_id, g_service_handle,
                                     g_property_handle, &desc);
    if (ret != ERRCODE_SUCC)
    {
        osal_printk("[NearLink] Add descriptor fail: 0x%x\r\n", ret);
    }
    return ERRCODE_SUCC;
}

static errcode_t server_add(void)
{
    sle_uuid_t app_uuid = {0};
    app_uuid.len = sizeof(g_app_uuid);
    (void)memcpy(app_uuid.uuid, g_app_uuid, sizeof(g_app_uuid));
    ssaps_register_server(&app_uuid, &g_server_id);

    if (server_service_add() != ERRCODE_SUCC)
    {
        ssaps_unregister_server(g_server_id);
        return ERRCODE_FAIL;
    }
    if (server_property_add() != ERRCODE_SUCC)
    {
        ssaps_unregister_server(g_server_id);
        return ERRCODE_FAIL;
    }

    osal_printk("[NearLink] Server add ok: sid=0x%x svc=0x%x prop=0x%x\r\n",
                g_server_id, g_service_handle, g_property_handle);
    return ssaps_start_service(g_server_id, g_service_handle);
}

/* ==================== 广播（Advertising） ==================== */

static uint8_t g_sle_mac[SLE_ADDR_LEN] = SLE_ALERT_MAC;
static uint8_t g_sle_name[] = SLE_ALERT_NAME;

static uint8_t g_adv_data[SLE_ADV_DATA_LEN_MAX];
static uint8_t g_rsp_data[SLE_ADV_DATA_LEN_MAX];

static uint16_t adv_set_scan_rsp(uint8_t *buf)
{
    uint16_t idx = 0;
    uint8_t name_len = (uint8_t)strlen((char *)g_sle_name);

    /* TX power */
    struct sle_adv_common_value tx = {
        .length = sizeof(struct sle_adv_common_value) - 1,
        .type   = SLE_ADV_DATA_TYPE_TX_POWER_LEVEL,
        .value  = SLE_ADV_TX_POWER,
    };
    (void)memcpy(&buf[idx], &tx, sizeof(tx));
    idx += sizeof(tx);

    /* Local name */
    buf[idx++] = name_len + 1;
    buf[idx++] = SLE_ADV_DATA_TYPE_COMPLETE_LOCAL_NAME;
    (void)memcpy(&buf[idx], g_sle_name, name_len);
    idx += name_len;

    return idx;
}

static uint16_t adv_set_data(uint8_t *buf)
{
    uint16_t idx = 0;

    struct sle_adv_common_value disc = {
        .length = sizeof(struct sle_adv_common_value) - 1,
        .type   = SLE_ADV_DATA_TYPE_DISCOVERY_LEVEL,
        .value  = SLE_ANNOUNCE_LEVEL_NORMAL,
    };
    (void)memcpy(&buf[idx], &disc, sizeof(disc));
    idx += sizeof(disc);

    struct sle_adv_common_value access = {
        .length = sizeof(struct sle_adv_common_value) - 1,
        .type   = SLE_ADV_DATA_TYPE_ACCESS_MODE,
        .value  = 0,
    };
    (void)memcpy(&buf[idx], &access, sizeof(access));
    idx += sizeof(access);

    return idx;
}

static void adv_enable_cbk(uint32_t id, errcode_t status)
{
    osal_printk("[NearLink] Adv enable id=%d status=0x%x\r\n", id, status);
}

static void adv_disable_cbk(uint32_t id, errcode_t status)
{
    osal_printk("[NearLink] Adv disable id=%d status=0x%x\r\n", id, status);
}

static void adv_terminal_cbk(uint32_t id)
{
    osal_printk("[NearLink] Adv terminal id=%d\r\n", id);
}

static void sle_enable_cbk(errcode_t status)
{
    osal_printk("[NearLink] SLE enable status=0x%x\r\n", status);
}

static void adv_register_cbks(void)
{
    sle_announce_seek_callbacks_t cbk = {0};
    cbk.sle_enable_cb          = sle_enable_cbk;
    cbk.announce_enable_cb    = adv_enable_cbk;
    cbk.announce_disable_cb   = adv_disable_cbk;
    cbk.announce_terminal_cb  = adv_terminal_cbk;
    sle_announce_seek_register_callbacks(&cbk);
}

static errcode_t adv_init(void)
{
    sle_announce_param_t param = {0};
    param.announce_mode          = SLE_ANNOUNCE_MODE_CONNECTABLE_SCANABLE;
    param.announce_handle        = SLE_ADV_HANDLE;
    param.announce_gt_role       = SLE_ANNOUNCE_ROLE_T_CAN_NEGO;
    param.announce_level         = SLE_ANNOUNCE_LEVEL_NORMAL;
    param.announce_channel_map   = SLE_ADV_CHANNEL_MAP_DEFAULT;
    param.announce_interval_min  = SLE_ADV_INTV_MIN;
    param.announce_interval_max  = SLE_ADV_INTV_MAX;
    param.conn_interval_min      = SLE_CONN_INTV_MIN;
    param.conn_interval_max      = SLE_CONN_INTV_MAX;
    param.conn_max_latency       = SLE_CONN_MAX_LATENCY;
    param.conn_supervision_timeout = SLE_CONN_SUPERVISION;
    param.announce_tx_power      = SLE_ADV_TX_POWER;
    param.own_addr.type          = 0;
    (void)memcpy(param.own_addr.addr, g_sle_mac, SLE_ADDR_LEN);

    errcode_t ret = sle_set_announce_param(param.announce_handle, &param);
    if (ret != ERRCODE_SUCC)
    {
        return ret;
    }

    /* data */
    sle_announce_data_t data = {0};
    uint16_t adv_len = adv_set_data(g_adv_data);
    data.announce_data     = g_adv_data;
    data.announce_data_len = adv_len;

    uint16_t rsp_len = adv_set_scan_rsp(g_rsp_data);
    data.seek_rsp_data     = g_rsp_data;
    data.seek_rsp_data_len = rsp_len;

    ret = sle_set_announce_data(SLE_ADV_HANDLE, &data);
    if (ret != ERRCODE_SUCC)
    {
        return ret;
    }

    /* addr + name */
    sle_addr_t addr = {0};
    addr.type = 0;
    (void)memcpy(addr.addr, g_sle_mac, SLE_ADDR_LEN);
    sle_set_local_addr(&addr);
    sle_set_local_name(g_sle_name, sizeof(g_sle_name) - 1);

    sle_start_announce(SLE_ADV_HANDLE);
    return ERRCODE_SUCC;
}

/* ==================== 接口实现 ==================== */

errcode_t nearlink_init(void)
{
    static int g_inited = 0;
    if (g_inited) return ERRCODE_SUCC;
    g_inited = 1;

    osal_printk("[NearLink] Init SLE server, MAC=%02x:%02x...\r\n",
                g_sle_mac[0], g_sle_mac[5]);

    osal_msleep(5000);  /* 等待 SLE 固件就绪 */

    if (enable_sle() != ERRCODE_SUCC)
    {
        osal_printk("[NearLink] enable_sle fail!\r\n");
        return ERRCODE_FAIL;
    }

    /* 清除旧的配对信息，避免重新烧录后密钥不匹配导致配对被拒 */
    sle_remove_all_pairs();

    if (conn_register_cbks() != ERRCODE_SUCC)
    {
        osal_printk("[NearLink] conn cbk fail!\r\n");
        return ERRCODE_FAIL;
    }
    if (ssaps_register_cbks() != ERRCODE_SUCC)
    {
        osal_printk("[NearLink] ssaps cbk fail!\r\n");
        return ERRCODE_FAIL;
    }
    if (server_add() != ERRCODE_SUCC)
    {
        osal_printk("[NearLink] server_add fail!\r\n");
        return ERRCODE_FAIL;
    }

    adv_register_cbks();
    if (adv_init() != ERRCODE_SUCC)
    {
        osal_printk("[NearLink] adv_init fail!\r\n");
        return ERRCODE_FAIL;
    }

    osal_printk("[NearLink] Init done, advertising...\r\n");
    return ERRCODE_SUCC;
}

errcode_t nearlink_deinit(void)
{
    sle_stop_announce(SLE_ADV_HANDLE);
    g_connected = 0;
    g_rx_ready  = 0;
    return ERRCODE_SUCC;
}

errcode_t nearlink_wait_frame(nearlink_frame_t *frame, uint32_t timeout_ms)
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

    /* sync 校验 */
    if (frame->sync != NEARLINK_HEADER_SYNC)
    {
        osal_printk("[NearLink] Bad sync: 0x%02X\r\n", frame->sync);
        return ERRCODE_FAIL;
    }

    osal_printk("[NearLink] RX frame: cmd=0x%02X len=%d\r\n",
                frame->cmd, frame->len);
    return ERRCODE_SUCC;
}

errcode_t nearlink_send_response(const nearlink_frame_t *frame)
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
    buf[0] = NEARLINK_HEADER_SYNC;  /* 确保 sync 正确 */

    osal_printk("[NearLink] TX response: cmd=0x%02X\r\n", frame->cmd);
    return nearlink_server_send_notify(buf, sizeof(nearlink_frame_t));
}

int nearlink_is_connected(void)
{
    return g_connected;
}
