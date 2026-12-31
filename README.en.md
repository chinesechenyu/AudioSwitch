# AudioSwitch (Windows One-Click Audio & Mic Switcher)

**[中文](./README.md) | [English](./README.en.md)**

![Platform](https://img.shields.io/badge/Platform-Windows%2010%2F11-0078D4?logo=windows)
![Language](https://img.shields.io/badge/Language-C%2B%2B17%20Win32-00599C?logo=cplusplus)
![License](https://img.shields.io/badge/License-MIT-green)
![Release](https://img.shields.io/github/v/release/chinesechenyu/AudioSwitch)

Pure **C++17 native Windows** utilities for one-click cycling of default audio output devices (headphones/speakers) and input devices (microphones), plus instant mic mute/unmute. Designed for **gaming and macro decks with zero background daemon**.

---

## Highlights

- **Two isolated modules**:
  - `audio-output/`: Cycles default playback & communication devices with per-device OSD colors, custom sound cues, and live volume bar.
  - `mic-switch/`: Cycles default recording/communication mics + **one-click mute/unmute** (optionally mutes all online mics in the cycle list to prevent accidental hot-micing).
- **Zero idle footprint & anti-cheat safe**: 0 processes, 0% CPU, 0 MB RAM when idle. The OSD uses a pure CPU GDI+ click-through, non-activating window — no D3D/GPU hook, no game injection.
- **Secondary-monitor OSD & auto theme**: Automatically prefers your secondary display, supports drag-to-position, and follows Windows Light/Dark mode.
- **Distinct audio feedback**: Built-in presets plus WAV/MP3/M4A/FLAC import; mic mute/unmute plays distinct descending/ascending tones.

## UI Preview & Macro Icons

| Playback Device Switcher | Mic Switcher & Mute Toggle |
| :---: | :---: |
| ![Audio Switch Config](./docs/screenshots/ui-audio-config.png) | ![Mic Switch Config](./docs/screenshots/ui-mic-config.png) |

<p align="left">
  <img src="./audio-output/宏键图标-透明背景.png" width="72" alt="Audio Switch Icon" />
  <img src="./mic-switch/宏键图标-切换麦克风-透明背景.png" width="72" alt="Mic Switch Icon" />
  <img src="./mic-switch/宏键图标-静音麦克风-透明背景.png" width="72" alt="Mic Mute Icon" />
</p>

## Repository Structure

| Folder | Description |
| --- | --- |
| `audio-output/` | Playback device switcher (v2) source, resources, tests, and `build.ps1` |
| `mic-switch/` | Microphone switcher & mute toggle source, resources, tests, and `build.ps1` |
| `docs/` | Detailed Chinese guides |

## Quick Start & Build

Download prebuilt binaries from **[Releases](https://github.com/chinesechenyu/AudioSwitch/releases)**, or compile and run unit tests with PowerShell:

```powershell
powershell -ExecutionPolicy Bypass -File .\audio-output\build.ps1
powershell -ExecutionPolicy Bypass -File .\mic-switch\build.ps1
```

## License

[MIT License](./LICENSE)
