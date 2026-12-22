# TMC5160_demo — ESP32-S3 + TMC5160T Plus 工业级步进电机驱动与 3D 调试平台

<p align="center">
  <img src="https://img.shields.io/badge/MCU-ESP32--S3%20(ESP--IDF%20v5.2+)-blue?style=flat-square" alt="ESP32-S3" />
  <img src="https://img.shields.io/badge/Driver-TMC5160T%20Plus%20(22m%CE%A9)-0ea5e9?style=flat-square" alt="TMC5160T Plus" />
  <img src="https://img.shields.io/badge/Motors-28%20%2F%2035%20%2F%2042%20%2F%2057%20%2F%2086mm-10b981?style=flat-square" alt="Multi-Size Motors" />
  <img src="https://img.shields.io/badge/WebUI-HTML%20%2B%20Three.js%20%2B%20WebSerial-8b5cf6?style=flat-square" alt="WebSerial 3D UI" />
</p>

基于 **ESP32-S3（ESP-IDF）** 与 **BIGTREETECH TMC5160T Plus V1.0**（板载 `0.022 Ω` 大功率采样电阻，内置 `12 MHz` 时钟）的工业级步进电机驱动工程，配套免安装的 **HTML + Three.js + WebSerial** 3D 可视化调试控制台。

> 固件架构预留 **5 路独立片选（CS）** 扩展能力，已完整实现 **SPI 写入回读校验、掉电复位自动恢复、跨模式冲突拦截、多尺寸电机物理模型自整定（AutoTune）、AT#1/AT#2 硬件闭环校准、工业级坐标示波器与运动参数计算器**。

---

## 界面预览

### 1. 3D 电机数字孪生调试台
支持 **28 / 35 / 42 / 57 / 86 mm** 电机比例缩放、实时角度/目标游标/转速光环/故障闪烁指示，也支持导入自定义 `.glb / .gltf / .stl` 模型。

<p align="center">
  <img src="docs/images/web_debugger_overview.jpg" width="90%" alt="MOTODRIVE 3D Web Debugger Overview" />
</p>

### 2. 工业级坐标示波器与波形回放
| 整定后实测波形（SixPoint + IHOLDDELAY 平滑降流 + 稳定 SG） | 悬停十字光标精确读数（支持导出 CSV） |
| :---: | :---: |
| ![Tuned Waveform](docs/images/scope_tuned_waveform.png) | ![Scope Crosshair](docs/images/scope_crosshair.png) |

### 3. 多尺寸电机物理模型自整定（AutoTune）
借鉴 [`klipper_tmc_autotune`](https://github.com/andrewmcgr/klipper_tmc_autotune) 算法，按电机 $R / L / T / I / V_M$ 自动计算最优斩波与静音初值，并针对 `22 mΩ` 板载电阻为 **28 / 35 小电流电机** 自动做低电流补偿与过流限幅保护。

<p align="center">
  <img src="docs/images/autotune_28_panel.png" width="380" alt="Multi-size AutoTune Panel" />
</p>

---

## 系统架构

```mermaid
flowchart LR
  subgraph Web["Web 3D 调试台 (Chrome / Edge)"]
    UI["参数面板 / 计算器 / A↔B 往复"]
    Three["Three.js 3D 电机模型 (28~86mm)"]
    Scope["4通道坐标示波器 + CSV 导出"]
    WS["WebSerial (115200 bps)"]
  end

  subgraph ESP["ESP32-S3 固件 (ESP-IDF)"]
    CLI["serial_console.c<br/>UART0 命令行 + JSON 流"]
    Ctrl["motor_ctrl.c<br/>传输层解耦命令/遥测引擎"]
    AT["tmc5160_autotune.c<br/>多尺寸物理整定模型"]
    DRV["tmc5160.c<br/>线程安全 SPI + 影子寄存器校验"]
  end

  subgraph HW["TMC5160T Plus V1.0 (SPI2)"]
    TMC["TMC5160A<br/>SixPoint / StealthChop2 / SG2"]
    MOT["步进电机<br/>(28 / 35 / 42 / 57 / 86)"]
  end

  UI <--> WS
  WS <-->|JSON / 文本指令| CLI
  CLI <--> Ctrl
  Ctrl --> AT
  Ctrl <--> DRV
  AT --> DRV
  DRV <-->|"CS / SCK / MOSI / MISO + EN(GPIO14)"| TMC
  TMC --> MOT
  Ctrl --> Scope
  Ctrl --> Three
```

---

## 核心特性

### 1. 工业级 ESP32-S3 TMC5160 驱动层
- **影子寄存器 + 写后回读校验**：借鉴 [`TMCStepper`](https://github.com/teemuatlut/TMCStepper) 设计，关键配置寄存器写后自动回读校验（失败重试 2 次），状态栏实时统计 SPI 误码与复位次数。
- **意外复位安全保护**：监测到 `GSTAT.reset` 后立即切断功率桥（`TOFF=0`）并自动恢复全部影子寄存器，防止 24V 波动导致芯片以默认 `10.6A` 满量程裸奔。
- **跨功能冲突拦截**：
  - 禁止在电机运转中切换 `GCONF.en_pwm_mode`、反转方向、修改 `MRES` 细分数或执行整定（防止瞬间失步剧烈抖动）；
  - 修改 `MRES` 细分数时自动按物理角度重缩放 `XACTUAL/XTARGET`，并用物理单位 `ramp_phys` 重算全部斜坡寄存器；
  - 自动协调 `TCOOLTHRS ≤ TPWMTHRS`、`HEND + HSTRT ≤ 18`、`sg_stop` 与 `en_softstop` 互斥；
  - 仅在位置模式下实时写入 `VMAX`，彻底杜绝速度模式停机后调斜坡突然猛冲。
- **全量 TMC5160A 特色功能**：`GLOBALSCALER + IRUN/IHOLD` 自动最优电流换算、SixPoint™ 6 点柔性加减速、StealthChop2™ 静音与 `AT#1 / AT#2` 硬件闭环校准、`TPFD` 中低速共振抑制、StallGuard2™ 堵转检测、CoolStep™ 节能、DcStep™、限位锁存与 ABN 编码器接口。

### 2. 多尺寸电机物理模型自整定（AutoTune）
- 内置 **12 款常用模板**：覆盖 `28 (NEMA 11)`、`35 (NEMA 14)`、`42 (NEMA 17)`、`57 (NEMA 23)`、`86 (NEMA 34)`，也支持自定义填入电机规格书 $R / L / T / I / V_M$。
- **小电流 28 电机专属优化**：过流安全限幅（不超过额定电流 `105%`）、`CS_ACTUAL=31` 基准的 `PWM_OFS` 补偿、`pwm_autoscale=0 → 1` 双步强制重装载、`35.1 kHz` 高频 PWM、`TBL=1` 与 `FILT_ISENSE=3` 抗噪滤波。

### 3. SixPoint™ 6 点类 S 曲线规划（液体防晃 / 平稳启停）

```text
    速度 v
      ▲
 VMAX ┤             ③━━━━━━━━━━━━━④
      │            ╱               ╲
      │     AMAX ╱                   ╲ DMAX
      │         ╱                     ╲
   V1 ┤       ②                       ⑤   ← 过渡拐点 (建议与模式切换转速错开)
      │      ╱ A1                   D1  ╲
VSTOP ┤     ╱                           ⑥
VSTART┤   ①                             │
    0 ┼───┴─────────────────────────────┴───► 时间 t
        起步                           停靠 (+ TZEROWAIT)
```

- **移液超柔配方**：设 `A1 < AMAX`、`D1 < DMAX`（建议比值 `2 ~ 2.5` 倍），起步轻柔不激起波浪，刹停柔和无回弹。
- **高速动态配方**：设 `A1 > AMAX`、`D1 > DMAX`，贴合步进电机低速力矩大、高速衰减的物理特性。

### 4. 快捷参数计算器与仿真器
在网页右侧 **「参数计算器」** 标签页输入 **① 自整定结果、② 目标圈数、③ 目标转速、④ 全程静音/全程高转矩/双模切换**（以及可选的负载率与柔顺风格），即可：
- 实时仿真 6 段速度-时间曲线与加速/匀速/减速圈数占比；
- 自动校验 **StealthChop2 电压饱和上限**、**高速感抗转矩衰减** 和 **短行程削顶三角形曲线**，不可行时给出具体调整建议；
- 工程师确认后一键 **「确认并填入面板」** 或 **「填入并下发芯片」**。

---

## 目录结构

```text
TMC5160_demo/
├── CMakeLists.txt                       # ESP-IDF 顶层工程配置
├── sdkconfig                            # ESP32-S3 编译配置
├── main/
│   ├── board_def.h                      # 引脚、22mΩ 采样电阻、12MHz 时钟与 5 通道定义
│   ├── tmc5160_regs.h                   # TMC5160A Rev.1.18 完整 SPI 寄存器与位域宏
│   ├── tmc5160.h / tmc5160.c            # 线程安全 SPI 驱动、影子寄存器、回读校验与故障恢复
│   ├── tmc5160_autotune.h / .c          # 多尺寸 (28~86mm) 物理模型自整定与内置电机库
│   ├── tmc5160_gpio_probe.c             # 可选启动 MISO 弱上拉/弱下拉硬件排障工具
│   ├── motor_ctrl.h / motor_ctrl.c      # 传输层解耦命令解析与 JSON 遥测引擎（串口/Wi-Fi 通用）
│   ├── serial_console.h / .c            # UART0 交互命令行与周期 JSON 遥测流
│   └── main.c                           # 应用入口与 500ms 后台故障监控任务
├── web_debugger/                        # HTML + Three.js + WebSerial 3D 调试控制台
│   ├── index.html                       # 4 标签页控制台（运动控制 / 静音整定 / 参数计算器 / 保护终端）
│   ├── style.css                        # 深色工业风 UI 样式
│   ├── motor3d.js                       # NEMA 23 参数化 3D 模型（支持 28~86 缩放与自定义导入）
│   ├── scope.js                         # 带坐标刻度、十字光标、暂停与 CSV 导出的 4 通道示波器
│   ├── calculator.js                    # SixPoint 运动规划与物理可行性参数计算器
│   ├── serial.js                        # WebSerial 115200 通讯 + 本地物理模拟演示引擎
│   ├── app.js                           # 前端状态同步、A↔B 往复测试与交互绑定
│   ├── start_server.ps1                 # 本地 HTTP 服务启动脚本（自动选 Chrome/Edge）
│   └── 启动3D调试台.bat                  # Windows 一键双击启动入口
├── docs/
│   ├── images/                          # README 展示截图
│   ├── TMC5160TPlus.md                  # 驱动模块规格说明
│   └── TMC5160T Plus/                   # TMC5160A 数据手册与模块原理图 PDF
└── pcb/
    └── esp32S3_硬件原理图.pdf            # ESP32-S3 COREBOARD V1.4 原理图
```

---

## 硬件接线与上电顺序

### 1. 驱动板模式跳帽设置（务必断电操作）
| 跳帽丝印 | 状态 | 作用 |
| --- | --- | --- |
| **`SPI_MODE`** | **拔掉（断开）** | 拉高进入 SPI 通信模式 |
| **`SD_MODE`** | **插上（短接）** | 拉低启用芯片内部 SixPoint 运动控制器（**必须短接，否则 SPI 位置/速度指令无效**） |

### 2. 通道 0 接线表
详细针脚编号见 [esp32S3_硬件原理图.pdf](pcb/esp32S3_硬件原理图.pdf) 与 [BIGTREETECH TMC5160T Plus V1.0-SCH.pdf](docs/TMC5160T%20Plus/BIGTREETECH%20TMC5160T%20Plus%20V1.0-SCH.pdf)。

| ESP32-S3 COREBOARD V1.4 / 电源 | TMC5160T Plus P4 / 电源口 | 说明 |
| --- | --- | --- |
| `J1-16` / `GPIO10` | `P4-2` (`CS`) | 通道 0 片选 |
| `J1-18` / `GPIO12` | `P4-3` (`SCK`) | SPI 时钟（Mode 3，500 kHz） |
| `J1-17` / `GPIO11` | `P4-4` (`MOSI`) | 主发从收 |
| `J1-19` / `GPIO13` | `P4-5` (`MISO`) | 主收从发 |
| `J1-20` / `GPIO14` | `P4-6` (`EN` / `DRV_ENN`) | 低电平有效，上电默认拉高（安全禁用） |
| `3V3` | `P4-10` (`VIO`) | **必须接 3.3 V**（严禁接 5 V） |
| `J1-22` / `GND` | `P4-12` (`GND`) | 逻辑与主电源共地 |
| `24V` 电源正极 | `P4-11` (`24V`) + `HVIN+` | **`P4-11` 严禁超过 24 V**；高速应用可将 `HVIN+` 单独升至 `36–48V` 并共地 |
| `24V` 电源负极 | `HVIN-` + `P4-12` (`GND`) | 与 ESP32 共地 |

> **上电顺序**：先上 **`24V` 主电源**，再上 **`3.3V (VIO)` 与 ESP32-S3**；断电时顺序相反。正常上电后，驱动板 `D3 (VIO)`、`D4 (12V)`、`D5 (HV)` 三颗绿灯应全亮。

---

## 快速开始

### 1. 编译与烧录固件（ESP-IDF v5.2+）
在 ESP-IDF 终端进入本仓库根目录执行：

```powershell
idf.py build
idf.py -p COM3 flash
```

*(如在 VS Code 中开发，请直接打开本仓库根目录，确保 `CMakeLists.txt` 位于工作区顶层以自动激活 ESP-IDF 插件。)*

### 2. 启动 3D 网页调试台
- **方式 A（最简单）**：直接双击 [`web_debugger/启动3D调试台.bat`](web_debugger/启动3D调试台.bat)。
- **方式 B（命令行）**：
  ```powershell
  cd web_debugger
  .\start_server.ps1
  ```

用 **Chrome / Edge** 打开 `http://localhost:8080`：
1. 未接硬件时默认运行在 **模拟演示模式**，可直接拖动滑块体验 3D 旋转与示波器；
2. 接好 ESP32-S3 后（请先关闭 `idf.py monitor` 释放串口），点击右上角 **「连接串口 (WebSerial)」** 选择对应 COM 口即可实时控制真机。

---

## 常用串口 / 协议指令速查（115200 bps）

所有命令默认作用于当前选中通道，也可加 `ch <0..4>` 前缀指定通道：

| 命令 | 说明 |
| --- | --- |
| `help` / `status` / `config` | 查看指令列表 / 完整 JSON 遥测 / 同步当前配置快照 |
| `faults` / `clear` | 查看故障汇总 / 清除锁存故障（含短路复位） |
| `hw_en <0\|1>` / `enable <0\|1>` | 控制 `GPIO14` 硬件 EN 引脚 / 软件 `TOFF` 功率级开关 |
| `autotune list` | 列出内置的 12 款 `28 / 35 / 42 / 57 / 86` 电机模板 |
| `autotune preset <id> [V] [goal]` | 一键按型号自整定（如 `autotune preset 28x45 24 silent`） |
| `autotune <R> <L> <T> <Imax> <Irun> <Ihold> <V> <silent\|auto\|perf> [size] [id] [sync_ramp]` | 按自定义电气参数执行物理模型自整定 |
| `at1` / `at2` | 执行 StealthChop2 静止 `AT#1` / 动态 ±1 圈 `AT#1+AT#2` 硬件校准 |
| `current <run_mA> [hold_mA] [dly]` | 设置运行/保持电流（自动按 `22 mΩ` 最优分配 `GS + CS`） |
| `mres <256\|128\|...\|1> [intpol 0\|1]` | 设置细分数（自动重缩放当前位置与斜坡参数） |
| `stealth <0\|1> [sw_rpm] [freq] [fw]` | 配置 StealthChop2 开关、切换转速、载波频率与静止模式 |
| `tpfd <0..15>` | 实时调节中低速共振抑制（Passive Fast Decay） |
| `ramp <vmax> <a1> <v1> <amax> <dmax> <d1>` | 配置 SixPoint 6 点加减速参数（RPM 与 rps²） |
| `deg <angle>` / `degrel <delta>` | 绝对角度 / 相对角度定位（支持任意圈数） |
| `vel <rpm>` / `stop` / `estop` / `zero` | 速度模式（±1000 RPM）/ 平滑停 / 双重急停 / 位置清零 |
| `sg <stop> <sgt> <min_rpm> [filt]` | 配置 StallGuard2 堵转检测与自动停机 |
| `coolstep <semin> <semax> <min_rpm>` | 配置 CoolStep 智能节能电流 |
| `reg r <hex>` / `reg w <hex> <val>` | 原始 SPI 读写任意 TMC5160 寄存器 |
| `stream <ms>` | 开启周期 JSON 遥测流（`0` 关闭） |

---

## 常见问题速查

- **`SPI OK` 但电机不转、无锁轴力矩**：检查 `hw_en` 与 `enable` 两个开关是否都已开启，底部状态栏 `P4-6 EN` 须显示为 **`低(允许驱动)`**。
- **有锁轴力矩但不响应位置/速度指令**：断电检查驱动板 **`SD_MODE` 跳帽必须插上短接**，`SPI_MODE` 拔掉，确认 `status` 中 `"sd_mode": false`。
- **上电报 `UV_CP` 电荷泵欠压**：确认先上 24V 再上 ESP32 USB，且 `HVIN+` 已接 24V；上电后点击 **「清除故障」** 即可消除锁存位。
- **中低速有轻微共振**：点击 **「一键参数自整定」** 后执行一次 **`at2` 动态实测校准**，或将 `TPFD` 在 `2 ~ 8` 之间微调；若在某个转速有模式切换感，将切换转速改为 `0`（全速静音）或 `40 RPM`。
