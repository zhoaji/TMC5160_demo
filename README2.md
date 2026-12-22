# 5ch_motodrive — ESP32-S3 + TMC5160T Plus 步进电机驱动与 3D 调试系统

基于 **ESP32-S3（ESP-IDF）** 与 **BIGTREETECH TMC5160T Plus V1.0**（57 / NEMA 23 大电流步进电机驱动模块，板载 22 mΩ 采样电阻）的步进电机控制工程，配套 **HTML + Three.js + WebSerial** 3D 可视化调试网页。

架构支持扩展至 **5 路独立片选（CS）步进电机**，目前已完整实现单通道 SPI 驱动、TMC5160 全部核心特色功能、全量状态与故障诊断、串口 JSON 调试协议以及 3D 网页控制台。

---

## 目录结构

```text
5ch_motodrive/
├── README.md                              # 本说明文档
├── programme/motodrive/                   # ESP32-S3 固件工程（ESP-IDF）
│   ├── main/
│   │   ├── board_def.h                    # 引脚、22 mΩ 采样电阻、12 MHz 时钟及 5 通道定义
│   │   ├── tmc5160_regs.h                 # TMC5160A Rev.1.18 完整 SPI 寄存器与位域宏
│   │   ├── tmc5160.h / tmc5160.c          # 线程安全 TMC5160 完整驱动层（运动/静音/抗共振/诊断）
│   │   ├── motor_ctrl.h / motor_ctrl.c    # 与传输层解耦的命令解析与 JSON 遥测引擎（串口/Wi-Fi 通用）
│   │   ├── serial_console.h / .c          # UART0 交互命令行与周期 JSON 遥测流
│   │   ├── tmc5160_gpio_probe.c           # 可选的启动 MISO 弱上拉/弱下拉硬件排障工具
│   │   └── main.c                         # 入口、默认安全初始化与后台故障监控任务
│   ├── pcb/esp32S3_硬件原理图.pdf          # ESP32-S3 COREBOARD V1.4 原理图
│   └── README.md                          # 固件详细说明与指令表
├── web_debugger/                          # 57 步进电机 3D 网页调试台（Three.js + WebSerial）
│   ├── index.html                         # 深色工业风调试界面
│   ├── style.css                          # 样式表
│   ├── motor3d.js                         # NEMA 23 (57×57×76mm) 3D 模型、刻度环与自定义模型导入
│   ├── serial.js                          # WebSerial 115200 驱动 + 本地 SixPoint 模拟演示引擎
│   ├── app.js                             # 滑块交互、三通道实时示波器、SixPoint 斜坡预览
│   ├── start_server.ps1                   # 一键本地 HTTP 启动脚本
│   └── README.md                          # 网页调试台说明
├── docs/TMC5160TPlus.md                   # TMC5160T Plus 模块规格说明
└── TMC5160T Plus/                         # 芯片与模块官方文档
    ├── TMC5160A_datasheet_rev1.18.pdf     # TMC5160A 芯片手册
    └── BIGTREETECH TMC5160T Plus V1.0-SCH.pdf  # 驱动板原理图
```

---

## 核心特性

### 1. ESP32-S3 固件（TMC5160A 完整 SPI 控制）
- **22 mΩ 电流自动最优换算**：输入目标 RMS 电流（mA）后，自动联合计算 `GLOBALSCALER`（避开禁止区间 `1..31`）与 `IRUN / IHOLD`（优先保持在 `16..31` 最佳微步精度区间）。上电默认安全限流 `800 mA / 400 mA` 且默认关闭功率桥（`TOFF=0`）。
- **SixPoint™ 6 点柔性加减速（类 S 曲线效果）**：支持 `VSTART`、`A1`、`V1`、`AMAX`、`VMAX`、`DMAX`、`D1`、`VSTOP`、`TZEROWAIT` 及 RPM / rps² / 角度° 换算，内置 `smooth`、`silent`、`dynamic` 三种一键预设。
- **StealthChop2™ 静音与自动调谐**：支持 `PWMCONF` 全参数配置、`TPWMTHRS` 速度阈值自动切换 SpreadCycle、静止自由滑行/高低边短路制动（`freewheel`），以及 **AT#1 静止自动调谐** 与 `PWM_OFS_AUTO / PWM_GRAD_AUTO` 回读。
- **中低速共振抑制与桥臂保护**：支持 `CHOPCONF.TPFD`（0..15 被动快衰减抗中低速共振）、`DRV_CONF.FILT_ISENSE`、`DRVSTRENGTH`、`BBMCLKS` 与 `SHORT_CONF` 短路保护配置。
- **StallGuard2™ / CoolStep™ / DcStep™ / 限位 / 编码器**：支持无感负载测量、堵转停机（`sg_stop`）、负载自适应节能电流、负载自适应调速、硬件限位锁存与 ABN 编码器接口。
- **全量状态与故障监控**：实时解析 `IOIN`、`GSTAT`（复位/驱动错误/电荷泵欠压）、`DRV_STATUS`（过温/过温预警/AB 相对地或对电源短路/开路/堵转/`SG_RESULT`/`CS_ACTUAL`）、`RAMP_STAT`、`PWM_SCALE`、`PWM_AUTO`，后台任务 500 ms 监控异常。
- **传输层解耦接口**：`motor_ctrl_execute_command()` 与 `motor_ctrl_format_telemetry_json()` 输出统一 JSON，可直接对接串口（WebSerial）或后续 Wi-Fi（WebSocket / TCP / HTTP）。

### 2. 57 步进电机 3D 网页调试台
- **NEMA 23（57×57×76 mm）高精度 3D 模型**：实时同步转轴角度、目标角度游标、转速动态光环和故障告警色；支持导入自定义 `.glb / .gltf / .stl` 模型。
- **WebSerial 零安装直连**：Chrome / Edge 插上 USB 即可在浏览器里调参、看三通道实时示波器（转速 / StallGuard 负载 / 电流）和 SixPoint 斜坡曲线。
- **内置模拟演示模式**：无需连接硬件即可打开页面体验 3D 运动与调参界面。

---

## 硬件接线与安全须知

### 跳帽设置（断电操作）
- **拔掉 `SPI_MODE` 跳帽**（拉高进入 SPI 模式）；
- **保留 `SD_MODE` 短接**（使用 TMC5160 内部运动控制器）。

### 通道 0 接线表

| ESP32-S3 COREBOARD V1.4 / 电源 | TMC5160T Plus P4 / 电源口 | 说明 |
| --- | --- | --- |
| `J1-16` / `GPIO10` | `P4-2` (`CS`) | 通道 0 片选 |
| `J1-18` / `GPIO12` | `P4-3` (`SCK`) | SPI 时钟（Mode 3，500 kHz） |
| `J1-17` / `GPIO11` | `P4-4` (`MOSI`) | 主发从收 |
| `J1-19` / `GPIO13` | `P4-5` (`MISO`) | 主收从发 |
| `3V3` | `P4-10` (`VIO`) | **必须接 3.3 V**（禁止接 5 V） |
| `J1-22` / `GND` | `P4-12` (`GND`) | 逻辑与 24 V 电源必须共地 |
| 24V 电源正极 | `P4-11` (`24V`) + `HVIN+` | **必须接 24 V**（`P4-11` 严禁超过 24 V） |
| 24V 电源负极 | `HVIN-` + `P4-12` (`GND`) | 共地 |
| `J1-20` / `GPIO14` | `P4-6` (`EN` / `DRV_ENN`) | 低电平有效；上电默认高电平（禁用），通过网页「硬件 EN 使能」开关或串口 `hw_en 1` 控制 |

> **上电顺序**：先上 **24 V 主电源**，再上 **3.3 V (VIO) 与 ESP32-S3**；断电时顺序相反。正常上电后，驱动板 `D3 (VIO)`、`D4 (12V)`、`D5 (HV)` 三颗绿灯应全亮。

---

## 快速开始

### 1. 编译与烧录固件

在 VS Code 中直接打开文件夹 `programme/motodrive`（确保 `CMakeLists.txt` 位于工作区顶层以激活 ESP-IDF 插件），或在 ESP-IDF 终端运行：

```powershell
cd programme\motodrive
idf.py build
idf.py -p COM3 flash monitor
```

将 `COM3` 替换为实际串口号（波特率 `115200`）。

### 2. 启动 3D 网页调试台

烧录完成后，**先关闭串口监视器（释放 COM 口）**，然后运行：

```powershell
cd web_debugger
.\start_server.ps1
```

在 **Chrome / Edge** 中打开 `http://localhost:8080`，点击右上角 **「连接串口 (WebSerial)」** 选择对应端口即可实时控制与监控。

---

## 常用串口调试指令

在 `idf.py monitor` 或网页终端中均支持以下命令（可选前缀 `ch <0..4>` 指定通道）：

| 命令 | 说明 |
| --- | --- |
| `help` | 显示完整指令列表 |
| `status` / `telemetry` | 输出完整 JSON 遥测（角度、转速、电流、StealthChop、StallGuard、故障位） |
| `faults` / `clear` | 查看故障详情 / 清除锁存故障 |
| `hw_en <0\|1>` / `enable <0\|1>` | 控制 ESP32 `GPIO14` 硬件 EN 引脚 / 软件 `TOFF` 功率级开关 |
| `dir <0\|1>` | 反转电机方向 |
| `current <run_mA> [hold_mA] [dly]` | 设置运行与保持电流（自动按 22 mΩ 换算） |
| `preset <smooth\|silent\|dynamic>` | 切换一键预设（类 S 柔性 / 全速静音 / 高动态大转矩） |
| `ramp <vmax> <a1> <v1> <amax> <dmax> <d1>` | 配置 SixPoint 6 点加减速参数（RPM 与 rps²） |
| `stealth <0\|1> [sw_rpm] [freq] [fw]` | 配置 StealthChop2 静音、切换转速、载波频率与静止制动模式 |
| `at1` | 执行 StealthChop2 静止自动调谐 AT#1 |
| `tpfd <0..15>` | 实时调节中低速共振抑制（Passive Fast Decay） |
| `sg <stop> <sgt> <min_rpm> [filt]` | 配置 StallGuard2 堵转检测与自动停机 |
| `coolstep <semin> <semax> <min_rpm>` | 配置 CoolStep 智能节能电流 |
| `deg <angle>` / `degrel <delta>` | 绝对角度 / 相对角度定位 |
| `vel <rpm>` / `stop` / `estop` / `zero` | 速度模式 / 平滑减速停止 / 急停 / 位置清零 |
| `reg r <hex>` / `reg w <hex> <val>` | 原始 SPI 读写任意 TMC5160 寄存器 |
| `stream <ms>` | 开启周期 JSON 遥测流（`0` 关闭） |

---

## 后续扩展计划

- **多通道扩展（5 路）**：在 `board_def.h` 中增加 CH1–CH4 的 `CS` 引脚，并在 `main.c` 中复用 `tmc5160_device_init()` 与 `motor_ctrl_register(1..4, ...)` 即可直接接入现有串口与网页通道切换栏。
- **Wi-Fi 无线调试**：新增 Wi-Fi + WebSocket 服务任务，将收到的消息直接转发给 `motor_ctrl_execute_command()`，并定时广播 `motor_ctrl_format_telemetry_json()`，无需改动底层驱动和协议格式。
