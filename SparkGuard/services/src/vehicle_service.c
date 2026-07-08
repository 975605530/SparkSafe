#include "vehicle_service.h"
#include "vehicle_status.h"
#include "soc_osal.h"

/* ==================== 内部状态 ==================== */

static int g_initialized = 0;
static int g_last_state = 0;   /**< 上一轮的是否熄火锁车状态，用于打印状态变化 */

/* ==================== 接口实现 ==================== */

errcode_t vehicle_service_init(void)
{
    if (g_initialized)
    {
        return ERRCODE_SUCC;
    }

    errcode_t ret = vehicle_status_init();
    if (ret != ERRCODE_SUCC)
    {
        osal_printk("[VehicleSvc] Init failed! ret=%d\r\n", ret);
        return ret;
    }

    g_initialized = 1;
    g_last_state = 0;
    osal_printk("[VehicleSvc] Initialized.\r\n");
    return ERRCODE_SUCC;
}

void vehicle_service_poll(void)
{
    if (!g_initialized) return;

    vehicle_status_poll();

    int cur_state = vehicle_is_parked_and_locked();

    /* 状态变化时打印 */
    if (cur_state != g_last_state)
    {
        if (cur_state)
        {
            osal_printk("[VehicleSvc] >>> 车辆熄火锁车，具备监测条件 <<<\r\n");
        }
        else
        {
            osal_printk("[VehicleSvc] >>> 车辆未熄火/未锁车，退出监测 <<<\r\n");
        }
        g_last_state = cur_state;
    }
}

int vehicle_service_should_monitor(void)
{
    if (!g_initialized) return 0;
    return vehicle_is_parked_and_locked();
}

const char *vehicle_service_get_mode_str(void)
{
    vehicle_input_mode_t mode = vehicle_status_get_input_mode();
    return (mode == VEHICLE_INPUT_MODE_GPIO) ? "GPIO" : "UART";
}
