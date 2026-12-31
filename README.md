# AudioSwitch（Windows 一键切换音频设备 & 麦克风）

> [!IMPORTANT]
> **⌨️ 支持普通键盘全局快捷键绑定（v2.1.0 新特性 · 默认关闭）**
> 无需宏控制台！可绑定 **`Menu / AppsKey` 菜单键**、`F1–F24`、`Pause` 等所有非字母/数字单键，以及任意 `Ctrl / Alt / Shift / Win / Menu + 按键` 组合键。**默认关闭（0 内存 / 0 CPU 占用）**，可随时彻底关闭，原有宏/命令行调用 100% 保持不变。
> 设置入口：在 `音频切换配置.exe` / `麦克风切换配置.exe` 左侧栏点击「全局快捷键」 · 参数：`--hotkey-daemon` / `--hotkey-stop`


**[中文](./README.md) | [English](./README.en.md)**

![Platform](https://img.shields.io/badge/Platform-Windows%2010%2F11-0078D4?logo=windows)
![Language](https://img.shields.io/badge/Language-C%2B%2B17%20Win32-00599C?logo=cplusplus)
![License](https://img.shields.io/badge/License-MIT-green)
![Release](https://img.shields.io/github/v/release/chinesechenyu/AudioSwitch)

纯 **C++17 原生 Windows** 音频输出设备（耳机/音箱）与输入设备（麦克风）一键切换及静音工具。专为**多屏游戏环境与宏控制台**打造，**零后台常驻进程**。

> **15 秒看懂它能干什么：**
> 按一下宏键即可循环切换默认**耳机/音箱**或**麦克风**，另一键实现**闭麦/开麦**；副屏弹出无焦点半透明 OSD 浮窗 + 区分度极高的提示音，**不抢游戏焦点、不注入游戏进程、平时 0 内存占用**。

---

## 界面总览

| 播放设备切换配置 | 麦克风循环与静音配置 |
| :---: | :---: |
| ![Audio Switch Config](./docs/screenshots/ui-audio-config.png) | ![Mic Switch Config](./docs/screenshots/ui-mic-config.png) |

## 分模块功能详解（特写图解）

### 模块一：播放设备循环切换（udio-output/）

#### 1. 勾选与排序播放设备、别名与专属浮窗配色

![播放设备循环列表](./docs/screenshots/audio-cycle.png)

- 勾选需要参与循环的耳机/音箱，通过 **「上移 ↑ / 下移 ↓」** 调整切换顺序。
- 支持为每台设备设置简短 **别名**（如 音箱、耳麦）和 **单设备专属 OSD 背景色**，一瞥就知道切到了哪台设备。
- 左侧导航还可切换到「提示音设置」（内置预设或导入 WAV/MP3/M4A/FLAC，含硬件唤醒防吞音缓冲）和「消息与外观」（副屏优先定位、跟随系统深浅色）。

#### 2. 一键绑定宏键与即时测试

![播放设备宏键绑定与测试](./docs/screenshots/audio-macro.png)

- 点击 **「复制路径」** 即可把 一键切换音频.exe 绑定到 Stream Deck / Ulanzi Studio 等宏键或快捷键。
- 点击 **「测试完整效果」** 或 **「立即切换一次」** 可当场预览提示音与 OSD 浮窗。

---

### 模块二：麦克风循环切换与一键闭麦/开麦（mic-switch/）

#### 1. 麦克风循环列表与「离线保留」

![麦克风循环列表](./docs/screenshots/mic-cycle.png)

- 实时标注 当前默认、在线、离线·保留 状态；拔掉无线耳机或手柄后不会丢失顺序，重新插上自动回到循环中。

#### 2. 全局同步静音防漏音 & 双宏键绑定

![麦克风同步静音与宏绑定](./docs/screenshots/mic-mute-macro.png)

- **同步静音所有在线麦克风开关**：开启后，按 一键静音麦克风.exe 会同时静音/恢复循环列表内的**所有在线麦克风**，彻底杜绝切错麦意外漏音。
- **闭麦/开麦专属区分音**：自动播放低沉下降音（闭麦）与清脆上升音（开麦），不看屏幕也能一耳确认状态。
- **分别复制切换 / 静音程序**：一键复制 一键切换麦克风.exe 和 一键静音麦克风.exe 的路径绑定相邻宏键即可。

---

## 配套透明宏键图标

<p align="left">
  <img src="./audio-output/宏键图标-透明背景.png" width="76" alt="Audio Switch Icon" />
  <img src="./mic-switch/宏键图标-切换麦克风-透明背景.png" width="76" alt="Mic Switch Icon" />
  <img src="./mic-switch/宏键图标-静音麦克风-透明背景.png" width="76" alt="Mic Mute Icon" />
</p>

## 快速下载与编译

1. 前往 **[Releases](https://github.com/chinesechenyu/AudioSwitch/releases)** 下载编译好的 .exe 与配套透明图标。
2. 完整使用指南：[输出设备切换指南](./docs/AUDIO-GUIDE.zh-CN.md) · [麦克风切换指南](./docs/MIC-GUIDE.zh-CN.md)。
3. 从源码编译并运行单元测试：
`powershell
powershell -ExecutionPolicy Bypass -File .\audio-output\build.ps1
powershell -ExecutionPolicy Bypass -File .\mic-switch\build.ps1
`

## License

[MIT License](./LICENSE)（完全开源，无任何限制）

---

## ⌨️ 可选全局快捷键绑定（新特性 · 默认关闭）

为照顾**没有宏控制台 / 不想绑定硬件宏**的普通键盘用户，本版本新增**可选的全局快捷键绑定**功能：

- **默认关闭 · 零后台驻留**：不开启时**没有任何常驻进程、不安装系统钩子、0 内存 / 0 CPU 占用**；原有宏/控制台/命令行调用方式 **100% 保持不变**。
- **随时彻底关闭**：在设置界面取消勾选并点击「保存并应用」（或运行 `--hotkey-stop`）即可立即退出后台监听并清理自启项。
- **超轻量事件驱动**：启用后仅使用原生 Win32 `WH_KEYBOARD_LL` 钩子与阻塞消息循环（**空闲 CPU 0.0%**，低内存占用）。
- **灵活按键规则**：
  - **单键绑定**：允许绑定除纯字母（`A–Z`）和纯数字（`0–9`）以外的所有按键（例如 **菜单键 `Menu / AppsKey`**、`F1–F24`、`Pause`、`ScrollLock`、`Insert/Delete/Home/End/PageUp/PageDown`、方向键、标点键等）。
  - **组合键绑定**：搭配 `Ctrl` / `Alt` / `Shift` / `Win` / `Menu (AppsKey)` 时**不限制主按键**（可自由组合 `Menu + 字母/数字`、`Ctrl + Alt + 字母` 等）。
- **智能 `Menu (AppsKey)` 处理**：支持将 `Menu` 键既作为单键触发（松开时触发并抑制默认右键菜单），也作为自定义修饰键与其它键组合使用。
- **可选开机自启**：仅在启用快捷键时生效，关闭快捷键自动移除启动项。

> **命令行参数**：`--hotkey-daemon`（启动轻量监听进程）/ `--hotkey-stop`（立即停止监听并移除自启）。

> **入口**：在 `音频切换配置.exe` 与 `麦克风切换配置.exe` 左侧栏点击「全局快捷键」分别设置。

> **当前最新版本**：`v2.1.0`
