# AudioSwitch（Windows 一键切换音频设备 & 麦克风）

**[中文](./README.md) | [English](./README.en.md)**

![Platform](https://img.shields.io/badge/Platform-Windows%2010%2F11-0078D4?logo=windows)
![Language](https://img.shields.io/badge/Language-C%2B%2B17%20Win32-00599C?logo=cplusplus)
![License](https://img.shields.io/badge/License-MIT-green)
![Release](https://img.shields.io/github/v/release/chinesechenyu/AudioSwitch)

纯 **C++17 原生 Windows** 音频输出设备（耳机/音箱）与输入设备（麦克风）一键切换及静音工具。专为**多屏游戏环境与宏控制台**打造，**零后台常驻进程**。

---

## 核心亮点

- **输出 + 输入双模块独立隔离**：
  - `audio-output/`：一键循环切换默认播放设备与通信设备，支持专属 OSD 配色、自定义提示音与音量进度条。
  - `mic-switch/`：一键循环切换默认麦克风 + **一键闭麦/开麦**（支持同步静音循环列表内的所有在线麦克风，防止切错麦漏音）。
- **零后台、游戏安全**：平时 0 进程 / 0 CPU / 0 内存；OSD 采用纯 CPU GDI+ 无焦点穿透窗口，不创建 GPU 上下文、不注入游戏进程。
- **副屏友好与自适应主题**：默认自动优先在副屏弹出无焦点 OSD 浮窗，支持自由拖拽定位、跟随 Windows 深浅色主题实时切换。
- **区分度极高的听觉反馈**：支持内置预设音效与自定义 WAV/MP3/M4A/FLAC；麦克风闭麦/开麦自动播放下降音/上升音，不看屏幕也能确认状态。

## 界面预览与宏键图标

| 播放设备切换配置 | 麦克风循环与静音配置 |
| :---: | :---: |
| ![Audio Switch Config](./docs/screenshots/ui-audio-config.png) | ![Mic Switch Config](./docs/screenshots/ui-mic-config.png) |

<p align="left">
  <img src="./audio-output/宏键图标-透明背景.png" width="72" alt="Audio Switch Icon" />
  <img src="./mic-switch/宏键图标-切换麦克风-透明背景.png" width="72" alt="Mic Switch Icon" />
  <img src="./mic-switch/宏键图标-静音麦克风-透明背景.png" width="72" alt="Mic Mute Icon" />
</p>

## 目录结构

| 目录 | 说明 |
| --- | --- |
| `audio-output/` | 音频输出设备切换工具（v2）源码、资源、单元测试与构建脚本 |
| `mic-switch/` | 麦克风切换 & 一键静音工具源码、资源、单元测试与构建脚本 |
| `docs/` | 详细中文使用说明（[输出设备](./docs/AUDIO-GUIDE.zh-CN.md) / [麦克风](./docs/MIC-GUIDE.zh-CN.md)） |

## 快速使用

1. 前往 **[Releases](https://github.com/chinesechenyu/AudioSwitch/releases)** 下载编译好的 `.exe` 压缩包。
2. 运行对应的配置端（图形化界面）勾选参与循环的设备、设置别名与浮窗位置。
3. 将切换/静音 `.exe` 绑定至控制台宏键或快捷键即可开箱即用。

## 从源码编译与测试

运行对应目录下的 `build.ps1` 即可自动编译并执行单元测试：

```powershell
powershell -ExecutionPolicy Bypass -File .\audio-output\build.ps1
powershell -ExecutionPolicy Bypass -File .\mic-switch\build.ps1
```

## License

[MIT License](./LICENSE)
