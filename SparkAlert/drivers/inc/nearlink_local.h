#ifndef ALERT_NEARLINK_LOCAL_H
#define ALERT_NEARLINK_LOCAL_H

/* SparkAlert SLE Server 专用 UUID 定义 */

#define SLE_UUID_SERVER_SERVICE    0xABCD
#define SLE_UUID_SERVER_PROPERTY   0x3344

/* 本机 MAC（Alert 从设备广播地址，Guard 按此搜索） */
#define SLE_ALERT_MAC              {0x04, 0x01, 0x06, 0x08, 0x06, 0x03}

/* 广播名称 */
#define SLE_ALERT_NAME             "SparkAlert"

#endif
