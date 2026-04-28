# M5Cardputer CCR — 项目进度跟踪

> 最后更新：2026-04-28

## 当前状态

| 阶段 | 状态 | 开始时间 | 完成时间 |
|------|------|----------|----------|
| Phase 1: 项目骨架 + USB 串口通信 | ✅ 已完成 | 2026-04-28 | 2026-04-28 |
| ╰ 开发环境迁移：PlatformIO → Arduino IDE | ✅ 已完成 | 2026-04-28 | 2026-04-28 |
| Phase 2: 一键命令系统 | 🔄 进行中 | 2026-04-28 | - |
| Phase 3: DeepSeek API 用量监控 | ⏳ 待开始 | - | - |
| Phase 4: 麦克风语音输入 | ⏳ 待开始 | - | - |
| Phase 5: 状态监控仪表盘 | ⏳ 待开始 | - | - |
| Phase 6: 通知 + 趣味音效 | ⏳ 待开始 | - | - |
| Phase 7: 体感控制 | ⏳ 待开始 | - | - |
| Phase 8: WiFi TCP 备用通道 + 配置完善 | ⏳ 待开始 | - | - |

## Phase 1 子任务

- [x] 1.1 固件 Arduino IDE 骨架（CCR_Cardputer.ino, protocol.h/cpp） ✅
- [x] 1.2 宿主端 Node.js/TS 骨架（package.json, index.ts, serial.ts） ✅
- [x] 1.3 通信协议实现（固件 protocol.cpp + 宿主 protocol.ts） ✅
- [x] 1.4 PING/PONG 保活 + 屏幕连接状态显示 ✅

## Phase 2 子任务

- [x] 2.1 新 UI 布局（顶栏状态+电量 / 中央大字状态 / 底栏命令） ✅
- [x] 2.2 键盘导航（;,. / + Enter + 数字键 0-9） ✅
- [x] 2.3 宿主端 CMD_EXEC 处理 + shell 执行 ✅
- [x] 2.4 修复键盘输入 bug（handleKeyboard 重复调用 update()） ✅
- [ ] 2.5 烧录测试 + 端到端验证

### Phase 2 设计要点
- **交互**: `;` `,` `.` `/` 导航命令 (↑←↓→), Enter 执行, 0-9 直接触发
- **UI**: 顶栏 14px (状态+电量), 中央 97px (大字橙色状态), 底栏 24px (命令标签)
- **命令**: 10 条预设，单页 5 条，`,/` 翻页
- **状态同步**: 宿主 `npm run dev` 通过 Serial 同步 CC 状态到 Cardputer
- **命令注入**: 宿主通过 osascript 注入按键到 Claude Code 会话

---

## 开发环境配置（Arduino IDE）

### 1. 安装开发板支持
- Arduino IDE → **File → Preferences → Additional Boards Manager URLs**
- 添加：`https://espressif.github.io/arduino-esp32/package_esp32_index.json`
- **Tools → Board → Boards Manager** → 搜索安装 `esp32` (by Espressif Systems)

### 2. 安装依赖库
Arduino IDE → **Tools → Manage Libraries** 搜索并安装：
| 库名 | 作者 | 最低版本 |
|------|------|----------|
| M5Cardputer | M5Stack | 1.1.0 |
| M5Unified | M5Stack | 0.2.8 |
| M5GFX | M5Stack | 0.2.10 |

### 3. 编译 & 烧录
- 打开 `firmware/CCR_Cardputer/CCR_Cardputer.ino`
- 选择开发板：**Tools → Board → ESP32 → M5Stack Cardputer**
- 选择端口，点击 Upload
- 串口监视器波特率：**115200**

---

## 硬件规格（Cardputer Adv K132-Adv，已核实）

| 组件 | 规格 |
|------|------|
| SoC | ESP32-S3FN8 (双核 Xtensa LX7, 240MHz) |
| Flash | 8 MB（内置，无 PSRAM） |
| 屏幕 | 1.14" ST7789V2, 240×135 |
| 键盘 | 56 键 (4×14 矩阵)，TCA8418RTWR I²C 控制器 |
| 扬声器 | NS4150B 功放, 1W@8Ω, ES8311 音频编解码器 |
| 麦克风 | MEMS 硅麦, SNR 65dB |
| IMU | BMI270 6轴（3轴加速度+3轴陀螺仪） |
| 红外 | IR LED ×1 (GPIO G44) |
| microSD | SPI 接口 (CS G12, MOSI G14, CLK G40, MISO G39) |
| 电池 | 1750mAh 锂电池，ADC 电量检测 (G10) |
| 无线 | WiFi 2.4GHz + BLE 5.0 |
| 扩展 | HY2.0-4P Grove 接口 + EXT 2.54-14P 扩展总线 |

---

## 测试记录

| 日期 | 阶段 | 测试项 | 结果 |
|------|------|--------|------|
| 2026-04-28 | Phase 1 | 固件烧录 & 启动画面 | ✅ 屏幕显示 "CCR v0.1.0 / Waiting for host..." |
| 2026-04-28 | Phase 1 | USB 串口连接 | ✅ 宿主连接后状态栏变绿 [Connected] |
| 2026-04-28 | Phase 1 | PING/PONG 保活 | ✅ 每 2s 收发心跳包 |
| 2026-04-28 | Phase 1 | 断线检测 | ✅ 宿主断开 5s 后变红 [Disconnected] |
| 2026-04-28 | Phase 1 | 重连恢复 | ✅ 重启宿主后恢复绿色 |
| 2026-04-28 | 屏幕闪烁 | ❌ → ✅ 改为状态变化时局部刷新；fillRect 高度 10→14 消除文字残留 |

## 用户反馈记录

| 日期 | 反馈内容 | 处理状态 |
|------|---------|----------|
| 2026-04-28 | 确认硬件为 Cardputer Adv (K132-Adv)，纠正 LCD/扬声器/IMU 规格 | ✅ 已纳入设计 |
| 2026-04-28 | 键盘主要用于一键命令，增加语音输入 | ✅ 已纳入 Phase 4 |
| 2026-04-28 | 增加体感控制 | ✅ 已纳入 Phase 7 |
| 2026-04-28 | 通知使用趣味音效（用户可选） | ✅ 已纳入 Phase 6 |
| 2026-04-28 | 增加 DeepSeek API 用量监控 | ✅ 已纳入 Phase 3 |
| 2026-04-28 | 通信方式：USB Serial 主力 + WiFi TCP 备用 | ✅ 已确认 |
| 2026-04-28 | GitHub 仓库管理 by Doublehuhu | ✅ 已配置 |
| 2026-04-28 | 屏幕闪烁：每 200ms 整屏清黑重绘 | ✅ 已修复 — 改为状态变化时局部刷新 |
| 2026-04-28 | 键盘输入无效：handleKeyboard 重复调用 update() 导致 isChange() 被清 | ✅ 已修复 |
| 2026-04-28 | 导航键改为 Cardputer 键盘原生方向键 `;,. /` | ✅ 已实施 |
| 2026-04-28 | 命令改为 ECC 插件常用命令，写入 /tmp/ccr-cmd | ✅ 已实施 |

## 变更记录

| 日期 | 变更内容 |
|------|---------|
| 2026-04-28 | 项目初始化，创建仓库，开始 Phase 1 |
| 2026-04-28 | 开发环境从 PlatformIO 迁移到 Arduino IDE |
| 2026-04-28 | Phase 1 测试通过（5/5），修复屏幕闪烁问题 |
| 2026-04-28 | Phase 2 实现：新 UI + 键盘导航 + 命令执行 |
| 2026-04-28 | HID 方案回退，保留 Serial + osascript 宿主模式 |
