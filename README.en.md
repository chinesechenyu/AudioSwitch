# AudioSwitch (Windows One-Click Audio & Mic Switcher)

> [!IMPORTANT]
> **⌨️ Global Keyboard Hotkey Binding (v2.1.0 New · Off by Default)**
> No macro deck required! Bind **`Menu / AppsKey`**, `F1–F24`, `Pause`, or any non-alphanumeric single key, plus any `Ctrl / Alt / Shift / Win / Menu + key` combo. **Off by default (0 MB RAM / 0% CPU)** with an instant kill switch; existing macro/CLI usage stays 100% unchanged.
> Settings: Click **全局快捷键** in the sidebar of `音频切换配置.exe` / `麦克风切换配置.exe` · CLI: `--hotkey-daemon` / `--hotkey-stop`


**[中文](./README.md) | [English](./README.en.md)**

![Platform](https://img.shields.io/badge/Platform-Windows%2010%2F11-0078D4?logo=windows)
![Language](https://img.shields.io/badge/Language-C%2B%2B17%20Win32-00599C?logo=cplusplus)
![License](https://img.shields.io/badge/License-MIT-green)
![Release](https://img.shields.io/github/v/release/chinesechenyu/AudioSwitch)

Pure **C++17 native Windows** utilities for one-click cycling of default audio output devices (headphones/speakers) and input devices (microphones), plus instant mic mute/unmute. **Zero background daemon, anti-cheat safe.**

---

## UI Overview

| Playback Device Switcher | Mic Switcher & Mute Toggle |
| :---: | :---: |
| ![Audio Switch Config](./docs/screenshots/ui-audio-config.png) | ![Mic Switch Config](./docs/screenshots/ui-mic-config.png) |

## Feature Breakdown

### Module 1: Audio Output Switcher (udio-output/)

#### 1. Device Cycle, Aliases & Per-Device OSD Colors

![Audio cycle list](./docs/screenshots/audio-cycle.png)

- Check the speakers/headsets to include and reorder them with Move Up / Down.
- Assign short aliases and unique OSD background colors per device.
- Configure built-in presets or custom WAV/MP3/M4A/FLAC cues, wake-buffer delay, secondary-screen OSD placement, and automatic Windows Light/Dark theme.

#### 2. One-Click Macro Binding & Preview

![Audio macro binding](./docs/screenshots/audio-macro.png)

- Copy the 一键切换音频.exe path straight into Stream Deck, Ulanzi Studio, or any hotkey tool, and preview the full OSD + sound effect instantly.

---

### Module 2: Microphone Switcher & Mute Toggle (mic-switch/)

#### 1. Mic Cycle List with Offline Preservation

![Mic cycle list](./docs/screenshots/mic-cycle.png)

- Live badges show Default, Online, and Offline (preserved) so unplugging a wireless headset or controller never breaks your cycle order.

#### 2. Sync-Mute All Online Mics & Dual Macro Binding

![Mic sync mute and macro](./docs/screenshots/mic-mute-macro.png)

- **Sync-mute toggle**: Optionally mute/unmute *every* online microphone in the cycle list at once so you never accidentally hot-mic.
- **Distinct mute/unmute chimes**: Plays a descending tone when muting and an ascending tone when unmuting.
- **Separate paths**: Copy 一键切换麦克风.exe and 一键静音麦克风.exe directly to adjacent macro keys.

---

## Macro Icons

<p align="left">
  <img src="./audio-output/宏键图标-透明背景.png" width="76" alt="Audio Switch Icon" />
  <img src="./mic-switch/宏键图标-切换麦克风-透明背景.png" width="76" alt="Mic Switch Icon" />
  <img src="./mic-switch/宏键图标-静音麦克风-透明背景.png" width="76" alt="Mic Mute Icon" />
</p>

## Download & Build

Download prebuilt binaries from **[Releases](https://github.com/chinesechenyu/AudioSwitch/releases)**, or compile and run unit tests:

`powershell
powershell -ExecutionPolicy Bypass -File .\audio-output\build.ps1
powershell -ExecutionPolicy Bypass -File .\mic-switch\build.ps1
`

## License

[MIT License](./LICENSE)

---

## ⌨️ Optional Global Hotkey Binding (New · Off by Default)

For users **without a macro deck or hardware console**, this release adds an **optional global hotkey binding** feature:

- **Off by default · Zero background footprint**: When disabled, **no resident process runs and no system hook is installed (0 MB RAM / 0% CPU)**. Existing macro/CLI usage remains **100% unchanged**.
- **Instant kill switch**: Uncheck and click **Save & Apply** in settings (or run `--hotkey-stop`) to immediately stop the listener and remove any auto-start entry.
- **Ultra-lightweight & event-driven**: Uses a native Win32 `WH_KEYBOARD_LL` hook with a blocking message loop (**0.0% idle CPU**, minimal memory).
- **Flexible key rules**:
  - **Single key**: Allows every key **except** bare letters (`A–Z`) and digits (`0–9`) — e.g. **Menu (`AppsKey`)**, `F1–F24`, `Pause`, `ScrollLock`, `Insert/Delete/Home/End/PageUp/PageDown`, arrows, punctuation, etc.
  - **Key combos**: With any modifier (`Ctrl` / `Alt` / `Shift` / `Win` / `Menu`), **all keys including letters and digits are allowed** (e.g. `Menu + Q`, `Ctrl + Alt + 1`).
- **Smart `Menu (AppsKey)` handling**: Works both as a standalone trigger (fires on release without popping up the context menu) and as a custom modifier prefix.
- **Optional auto-start**: Only active while hotkey listening is enabled; automatically cleaned up when disabled.

> **CLI flags**: `--hotkey-daemon` (start lightweight listener) / `--hotkey-stop` (stop listener & remove auto-start).

> **Settings entry**: Click **全局快捷键 (Global Hotkey)** in the sidebar of `音频切换配置.exe` and `麦克风切换配置.exe`.

> **Latest version**: `v2.1.0`
