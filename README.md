# ESP32-S3 / TMC5160T Plus

基于 ESP32-S3（ESP-IDF）与 BIGTREETECH TMC5160T Plus V1.0（采样电阻 `0.022 Ω`，内置 12 MHz 时钟）的步进电机控制固件。支持完整的 TMC5160A SPI 寄存器读写、SixPoint™ 6 点柔性加减速、StealthChop2™ 静音与自动调谐、TPFD 中低速共振抑制、StallGuard2™ 堵转检测、CoolStep™ 智能节能、DcStep™ 负载调速、编码器与限位开关配置，以及面向串口和后续 Wi-Fi 接入的统一 JSON 命令与遥测接口（架构预留 5 路独立 CS 扩展）。

## 接线

断电后拔掉驱动板的 `SPI_MODE` 跳帽，保留 `SD_MODE` 短接，将驱动器设为 SPI + 内部运动控制器模式。ESP32-S3 的针脚编号见 [COREBOARD V1.4 原理图第 2 页](pcb/esp32S3_硬件原理图.pdf#page=2)。

| ESP32-S3 COREBOARD V1.4 | TMC5160T Plus P4 | 说明 |
| --- | --- | --- |
| J1-16 / GPIO10 | P4-2 / CS | 通道 0 片选 |
| J1-18 / GPIO12 | P4-3 / SCK | SPI 时钟（500 kHz，Mode 3） |
| J1-17 / GPIO11 | P4-4 / MOSI | 主发从收 |
| J1-19 / GPIO13 | P4-5 / MISO | 主收从发 |
| 3V3 | P4-10 / VIO | 3.3 V 逻辑供电（勿接 5 V） |
| J1-22 / GND | P4-12 / GND | 逻辑与 24 V 电源共地 |
| 24V 电源正极 | P4-11 (`24V`) + `HVIN+` | 不得超过 24 V |
| GND 或自定义 GPIO | P4-6 / EN (`DRV_ENN`) | **低有效**：板载 4.7 kΩ 上拉，只测 SPI 可留空；**带电机转动前需拉低接地或接 GPIO 并配置 `BOARD_TMC5160_EN_PIN`** |

上电顺序：**先上 24 V，再上 3.3 V (VIO) 和 ESP32-S3**；断电顺序相反。

## 代码结构

- `main/board_def.h`：板级引脚、`0.022 Ω` 采样电阻、12 MHz 时钟及最大 5 通道定义。
- `main/tmc5160_regs.h`：对照 TMC5160A Rev.1.18 手册整理的完整寄存器地址与位域宏。
- `main/tmc5160.h` / `main/tmc5160.c`：线程安全 SPI 驱动层，支持多通道实例、自动 `GLOBALSCALER + IRUN/IHOLD` 电流换算、SixPoint 斜坡、StealthChop2（含 AT#1 自动调谐）、TPFD 共振抑制、SpreadCycle、StallGuard2、CoolStep、DcStep、限位/编码器及全量状态与故障解析。
- `main/motor_ctrl.h` / `main/motor_ctrl.c`：与传输层解耦的命令解析与 JSON 遥测封装（串口与后续 Wi-Fi WebSocket/HTTP 共用同一套接口）。
- `main/serial_console.h` / `main/serial_console.c`：UART0 交互式命令行与周期 JSON 遥测流（`stream <ms>`）。
- `main/main.c`：初始化驱动（默认安全参数：`800 mA / 400 mA`，功率级默认关闭 `TOFF=0`），启动后台故障监控任务与串口控制台。

## 构建和烧录

```powershell
idf.py build
idf.py -p COM3 flash monitor
```

## 常用串口调试命令（115200 bps）

打开 `idf.py monitor` 或任意串口工具（支持 WebSerial），输入 `help` 查看全部指令。命令默认作用于当前选中通道，也可加 `ch <0..4>` 前缀指定通道。

```text
status                              # 读取完整 JSON 状态（位置/角度/转速/电流/StealthChop/StallGuard/全部故障位）
faults                              # 查看故障汇总与 P4-6 EN 引脚电平状态
clear                               # 清除锁存故障（GSTAT / RAMP_STAT / 短路复位）
current 1200 500                    # 设置运行电流 1200 mA、保持电流 500 mA（自动按 22 mΩ 计算 GS+CS）
preset smooth                       # 预设：smooth（类S柔性+静音+抗共振）/ silent（全速静音）/ dynamic（高动态大转矩）
enable 1                            # 使能功率级（TOFF 恢复；如 P4-6 悬空会给出提示）
at1                                 # 执行 StealthChop2 静止自动调谐 AT#1，返回 PWM_OFS_AUTO
tpfd 6                              # 实时调节中低速共振抑制（0..15）
stealth 1 120 1 0                   # StealthChop2 开关、切换转速(RPM)、PWM频率档位、静止模式(0正常/1滑行/2低边制动/3高边制动)
ramp 120 1.5 40 4.0 4.0 1.5         # SixPoint 参数：vmax(RPM) a1 v1 amax dmax d1（加速度单位 rps²）
sg 1 4 30 1                         # StallGuard2：堵转停机使能、SGT(-64..63)、最低生效转速(RPM)、滤波
coolstep 2 2 30 0                   # CoolStep 节能：semin semax min_rpm seimin_quarter
deg 360                             # 绝对位置转动到 360°（256 微步）
degrel -90                          # 相对反转 90°
vel 60                              # 速度模式正转 60 RPM（负数反转，0 平滑减速停止）
stop                                # 按斜坡平滑减速停止
estop                               # 紧急停止并立即关闭功率桥
zero                                # 当前位置清零（XACTUAL / XTARGET / X_ENC）
reg r 0x6f                          # 原始 SPI 读取任意寄存器（如 0x6F = DRV_STATUS）
reg w 0x2d 51200                    # 原始 SPI 写入任意寄存器
stream 200                          # 每 200 ms 输出一行 JSON 遥测（0 关闭，方便接 WebSerial/上位机绘图）
```
