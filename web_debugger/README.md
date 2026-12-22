# MOTODRIVE 57 · TMC5160T Plus 3D 网页调试台

基于 **HTML + Three.js + WebSerial** 的步进电机（28/35/42/57/86）3D 可视化调试控制台，直接对接 [ESP32-S3 固件](../README.md) 的串口 JSON 协议。

## 启动方式

因为浏览器的 **WebSerial API** 和 **ES Module** 需要通过本地 HTTP 服务访问（不能直接双击 `file://` 打开），在 `web_debugger` 目录运行：

```powershell
.\start_server.ps1
```

脚本会自动启动本地静态服务并打开 `http://localhost:8080`（请使用 **Chrome** 或 **Edge** 浏览器）。

## 主要功能

- **57 步进电机（NEMA 23，57.2×57.2×76 mm）高精度 3D 模型**：
  - 精确按 NEMA 23 尺寸建模（47.14 mm 安装孔距、Ø38.1 mm 止口、叠片定子、4 芯出线、独立旋转 Ø8 mm D 型轴与角度指示环）；
  - 实时同步显示当前角度、目标角度游标、转速动态光环、StealthChop2 / SpreadCycle / 过温 / 故障状态色彩；
  - 支持右上角 **导入 3D 模型** 加载你自己的 `.glb` / `.gltf` / `.stl` 57 电机装配体。
- **开箱即用的模拟演示模式**：页面打开默认进入本地 SixPoint 物理仿真模式，未插板子也能直接拖动滑块体验 3D 旋转与实时波形；点击 **连接串口 (WebSerial)** 后自动切换为真实 ESP32-S3 通信（`115200 bps`，自动开启 `stream 100` 实时遥测）。
- **全参数可视化调节**：
  - **运动与曲线**：功率级使能、反向、位置清零、平滑停、急停、Smooth/Silent/Dynamic 一键预设、角度定位/点动、速度模式、SixPoint 6 点类 S 曲线实时预览与写入；
  - **静音与共振**：22 mΩ 电流自动换算（IRUN/IHOLD/IHOLDDELAY）、StealthChop2 开关与切换转速、PWM 载波频率、静止滑行/制动、一键 AT#1 自动调谐、TPFD 中低速共振抑制实时滑块、CHOPCONF 斩波器细调；
  - **保护与终端**：StallGuard2 堵转停机与灵敏度、CoolStep 智能节能、原始 SPI 寄存器读写、实时串口交互终端。
