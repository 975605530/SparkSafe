# SparkSafe — 车内儿童遗留智能监测与预警系统

基于**华为海思 WS63E + 星闪 SLE（SparkLink Enhanced）**的双板协同车载安全方案。

**作品定位**：针对夏季儿童被遗忘车内导致中暑/窒息的重大安全隐患，提出无摄像头、重隐私、低成本、高可靠的智能监测与三级分级预警方案。

---

## 系统架构

```
┌─────────────────── 车内（车厢顶部隐蔽安装）────────────────────┐
│                       SparkGuard 监测单元                     │
│                                                              │
│  SCD41(CO2)  SHT40(温湿度)  PIR红外  60GHz毫米波雷达           │
│       │           │           │           │                  │
│       └───────────┴─────┬─────┘           │                  │
│                         ↓                 │                  │
│                   传感器融合+风险评估      │                   │
│                   (非对称滞回算法)         │                  │
│                         │                 │                  │
│                         ↓                 ↓                  │
│                    WiFi STA (MQTT)   WiFi SoftAP (雷达)      │
│                         │                                    │
│                    SLE Client (星闪)                         │
└─────────────────────────┬────────────────────────────────────┘
                          │  SLE 125ms 连接间隔 / 10dBm
                          ↓
┌─────────────────── 仪表台 / 车外 ──────────────────────────────┐
│                      SparkAlert 报警单元                       │
│                                                               │
│                    SLE Server (星闪)  ← 接收 Guard 指令        │
│                         │                                     │
│          ┌──────────────┼──────────────┐                      │
│          ↓              ↓              ↓                      │
│     蜂鸣器(PWM)   三色LED(SK6812)   DC电机(TB6612)             │
│     声报警           光指示           开窗通风                  │
└───────────────────────────────────────────────────────────────┘
                          │
                    WiFi / 4G 互联网
                          ↓
                  华为云 IoT MQTT
                          ↓
                     车主手机 APP
```

---

## 工作流程

```
熄火锁车? ──否──→ IDLE 空闲（30s 轮询）
    │
    是
    ↓
雷达 + PIR 双模检测有人? ──否──→ MONITOR（10s 采样）
    │
    是（防抖：即时确认有人，连续5次无人方判空）
    ↓
传感器采集（SCD41=5s SHT40=9ms）
    ↓
风险评估（非对称滞回：升级即时、降级需超过滞回带）
    │
    ├─ SAFE    → 不上报，10s 循环
    ├─ CAUTION → 仅 MQTT 远程提醒家长，5s 循环
    ├─ WARNING → MQTT + 星闪→蜂鸣器声光报警，2s 循环
    └─ CRITICAL→ MQTT + 蜂鸣器 + 电机开窗通风，2s 循环
```

---

## 项目树结构

```
SparkSafe/
│
├── README.md                             ← 本文件
├── CMakeLists.txt                         ← 顶层构建（按 Kconfig 选择编译 Guard/Alert）
├── Kconfig                                    (在 samples/Kconfig 中定义，不在此目录)
│
├── common/                                ★ 公共协议层（Guard 和 Alert 共享）
│   ├── CMakeLists.txt                         - 导出头文件目录
│   └── protocol.h                             - 帧格式、命令字、风险等级、CRC-8 等定义
│
│
│
├── SparkGuard/                            ★ 监测单元（安装于车内顶部）
│   │
│   ├── CMakeLists.txt                         - 子目录汇总
│   │
│   ├── app/                                   ● 应用层入口
│   │   ├── CMakeLists.txt
│   │   ├── guard_main.c                       - 主程序：6 阶段初始化 + 主循环（200ms 分块轮询）
│   │   └── test.c                             - 星闪通信全指令收发测试
│   │
│   ├── drivers/                               ● 驱动层
│   │   ├── CMakeLists.txt                     - 导出 inc 到 PUBLIC_HEADER
│   │   │
│   │   ├── inc/                               □ 头文件
│   │   │   ├── co2.h                          - SCD41 CO2 传感器 (I2C 0x62)
│   │   │   ├── temp_humi.h                    - SHT40 温湿度传感器 (I2C 0x44)
│   │   │   ├── pir.h                          - 人体红外传感器 (GPIO 数字量)
│   │   │   ├── radar.h                        - 毫米波雷达 (WiFi SoftAP 连接)
│   │   │   ├── wifi.h                         - WiFi STA + MQTT (华为云 IoT)
│   │   │   ├── nearlink.h                     - 星闪 SLE Client (扫描→连接→发现服务→收发)
│   │   │   ├── nearlink_local.h               - Guard 本地配置 (Alert MAC / MTU)
│   │   │   ├── tricolored.h                   - SK6812 RGB LED (PWM 分段波形法)
│   │   │   └── vehicle_status.h               - 车辆熄火/锁车状态 (GPIO 按钮 + UART 模拟)
│   │   │
│   │   └── src/                               □ 实现文件
│   │       ├── CMakeLists.txt
│   │       ├── co2.c                          - SCD41 单次测量 + CRC-8 校验 + 数据缓存
│   │       ├── temp_humi.c                    - SHT40 高精度模式 + 6 种加热器命令
│   │       ├── pir.c                          - GPIO 下降沿中断 → 有人/无人
│   │       ├── radar.c                        - SoftAP 生命周期管理 + 异步回调 + 通道共置
│   │       ├── wifi.c                         - WiFi 状态机 + MQTT 消息队列 + QoS 0
│   │       ├── nearlink.c                     - SLE Client: 扫描/配对/MTU/发现/收发/自动重连
│   │       ├── tricolored.c                   - SK6812 GRB 24-bit 帧 PWM 硬件自动停波
│   │       └── vehicle_status.c               - ISR 记录按键时间 + 主循环事件处理 + CAN 预留
│   │
│   └── services/                             ● 服务层（调度 + 融合 + 决策）
│       ├── CMakeLists.txt                     - 导出 inc 到 PUBLIC_HEADER
│       │
│       ├── inc/                               □ 头文件
│       │   ├── vehicle_service.h              - 车辆状态服务（熄火+锁车 综合判断）
│       │   ├── presence_service.h             - 存在检测服务（PIR+雷达 OR 融合 + 防抖）
│       │   ├── sensor_service.h               - 传感器读取+风险评估（非对称滞回算法）
│       │   ├── action_service.h               - 动作执行（星闪指令+MQTT推送+状态机）
│       │   └── led_service.h                  - LED 状态指示服务（4 种连接状态 → 颜色）
│       │
│       └── src/                               □ 实现文件
│           ├── CMakeLists.txt
│           ├── vehicle_service.c              - 透传 driver，打印中英文状态变化日志
│           ├── presence_service.c             - OR/AND 策略 + 5 次消抖 + 强制检测开关
│           ├── sensor_service.c               - SCD41+SHT40 双读 + 对比校验 + 阈值可配
│           ├── action_service.c               - 3 路执行器独立追踪 + MQTT 60s 节流 + 儿童保护逻辑
│           └── led_service.c                  - 4 状态颜色映射 + 一次性指示 + 暗灯默认
│
│
└── SparkAlert/                            ★ 报警单元（安装于仪表台/车外）
    │
    ├── CMakeLists.txt                         - 子目录汇总
    │
    ├── app/                                   ● 应用层入口
    │   ├── CMakeLists.txt
    │   ├── alert_main.c                       - 主程序：初始化服务 → 主循环 100ms 轮询指令
    │   └── test.c                             - LED + 蜂鸣器 硬件逐项测试
    │
    ├── drivers/                               ● 驱动层
    │   ├── CMakeLists.txt                     - 导出 inc 到 PUBLIC_HEADER
    │   │
    │   ├── inc/                               □ 头文件
    │   │   ├── buzzer.h                       - 蜂鸣器 (PWM, MLT-8530, 三种频率模式)
    │   │   ├── tricolored.h                   - SK6812 RGB LED (PWM 分段波形法, 同 Guard)
    │   │   ├── motor.h                        - DC 电机 (TB6612 双 H 桥, GPIO 控制开窗/关窗)
    │   │   ├── nearlink.h                     - 星闪 SLE Server (广播→连接→接收→Notify 回复)
    │   │   └── nearlink_local.h               - Alert 本地配置 (Service UUID / Property UUID / MAC / 广播名)
    │   │
    │   └── src/                               □ 实现文件
    │       ├── CMakeLists.txt
    │       ├── buzzer.c                       - PWM V151 驱动: init→open→set_group→start / close→deinit
    │       ├── tricolored.c                   - 同 Guard: bit-run 编码 + 硬件自动停波 + 自检序列
    │       ├── motor.c                        - TB6612 真值表: 正转/反转/滑行停/制动/待机
    │       └── nearlink.c                     - SLE Server: 注册服务/属性/CCCD → 广播 → 写回调 → Notify
    │
    └── services/                             ● 服务层
        ├── CMakeLists.txt                     - 导出 inc 到 PUBLIC_HEADER
        │
        ├── inc/                               □ 头文件
        │   └── alert_link_service.h           - 报警通信服务（指令分发 + 执行器驱动 + LED 状态）
        │
        └── src/                               □ 实现文件
            ├── CMakeLists.txt
            └── alert_link_service.c           - 6 条指令分发 + ACK 回复 + 模式联动 + PWM 冲突规避
```

---

## 通信协议

### 星闪 SLE 参数

| 项目 | 参数 |
|---|---|
| 角色 | Guard=Client（主）, Alert=Server（从） |
| Alert MAC | `04:01:06:08:06:03` |
| Alert 广播名 | `"SparkAlert"` |
| Service UUID | `0xABCD` |
| Property UUID | `0x3344` |
| 广播间隔 | 125ms（三信道） |
| 连接间隔 | 125ms |
| MTU | 300 字节 |
| 发射功率 | 10 dBm |
| 断连重连 | 2s 自动恢复（清除旧配对密钥） |

### 应用帧格式

```
┌──────┬──────┬──────┬────────────────────┬──────┐
│ sync │ cmd  │ len  │   payload (0~32B)  │ CRC8 │
│ 1B   │ 1B   │ 1B   │      可变          │ 1B   │
│0xA5  │      │      │                    │      │
└──────┴──────┴──────┴────────────────────┴──────┘
```

### 指令集

| 指令 | 编码 | 方向 | 含义 |
|---|---|---|---|
| ALARM_ON | 0x01 | Guard→Alert | 开启蜂鸣器 |
| ALARM_OFF | 0x02 | Guard→Alert | 关闭蜂鸣器 |
| WINDOW_OPEN | 0x03 | Guard→Alert | 开窗通风 |
| WINDOW_CLOSE | 0x04 | Guard→Alert | 关闭车窗 |
| HEARTBEAT | 0x05 | 双向 | 心跳保活 |
| STATUS_QUERY | 0x06 | Guard→Alert | 查询 Alert 状态 |
| STATUS_REPORT | 0x07 | Alert→Guard | 上报当前状态 |

### 风险等级

| 等级 | 值 | 触发条件（默认阈值） | 动作 |
|---|---|---|---|
| SAFE | 0 | CO2<1500, 12°C<T<32°C | 不动作 |
| CAUTION | 1 | CO2>1500 或 T>32°C | 仅 MQTT 远程提醒 |
| WARNING | 2 | CO2>3000 或 T>37°C 或 T<10°C | MQTT + 蜂鸣器 |
| CRITICAL | 3 | CO2>7000 或 T>42°C 或 T<0°C | MQTT + 蜂鸣器 + 开窗 |

---

## 引脚分配

| 引脚 | 所在单元 | 功能 | 工作模式 |
|---|---|---|---|
| GPIO_00 | Alert | 电机 STBY（待机控制） | GPIO OUT |
| GPIO_02 | Alert | 电机 IN1（方向控制） | GPIO OUT |
| GPIO_03 | Alert | 电机 IN2（方向控制） | GPIO OUT |
| GPIO_05 | 双板通用 | SK6812 三色 LED | PWM5（MODE_1） |
| GPIO_09 | Alert | MLT-8530 蜂鸣器 | PWM1（MODE_1） |
| GPIO_10 | Alert | 电机 PWMA（使能） | GPIO OUT |
| GPIO_12 | Guard | PIR 人体红外 | GPIO IN（下拉） |
| GPIO_13 | Guard | 模式按键（模拟锁车） | GPIO IN（上拉+双边沿 ISR） |
| GPIO_15 | Guard | I2C SDA（SCD41+SHT40 共享） | I2C1_SDA（MODE_2） |
| GPIO_16 | Guard | I2C SCL（SCD41+SHT40 共享） | I2C1_SCL（MODE_2） |

---

## 编译与烧录

### 前提

1. WS63 SDK 环境已就绪
2. 在 `application/samples/Kconfig` 的 `choice "SparkSafe Sample"` 中选择 `SparkAlert` 或 `SparkGuard`
3. `make menuconfig` 启用 SLE 协议栈支持

### 编译

```bash
# Alert 单元（烧录到板 1 — 报警器）
make menuconfig → 选 SparkAlert
make

# Guard 单元（烧录到板 2 — 监测器）
make menuconfig → 选 SparkGuard
make
```

### 测试流程

1. 先烧录 **SparkAlert** → 上电 → 蓝色 LED 闪烁（等待连接）
2. 再烧录 **SparkGuard** → 上电 → LED 依次变色指示 6 阶段初始化
3. Guard 连上 Alert 后：
   - Alert LED 绿闪 3 次 → 熄灭
   - 按下 Guard 的 GPIO_13 按钮模拟锁车 → 系统进入监测模式
   - 有人 + 环境超标 → 蜂鸣器响 / 电机开窗

---

## 关键技术亮点

1. **无摄像头隐私保护** — 雷达+PIR 双模非成像检测，天然隐私合规
2. **非对称滞回算法** — 风险升级即时、降级延迟，宁可误报不漏报
3. **三射频共存** — 一台 Guard 同时承载 WiFi STA + WiFi SoftAP + 星闪 SLE，共信道免干扰
4. **PWM 分段波形法** — 不占 ISR 的 SK6812 驱动，LED/蜂鸣器分组隔离
5. **驱动-服务-应用三层解耦** — 上实车仅换 CAN 驱动，上层代码一行不改
6. **独立执行器状态机** — 蜂鸣器/云端短信/开窗独立追踪，级间过渡精细
