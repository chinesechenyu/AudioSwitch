#pragma once
#include <windows.h>
#include <string>

namespace sds {
namespace hotkey {

constexpr int kModCtrl  = 1;
constexpr int kModAlt   = 2;
constexpr int kModShift = 4;
constexpr int kModWin   = 8;
constexpr int kModApps  = 16;
constexpr int kVkApps   = 0x5D;

struct HotkeyConfig {
    bool enabled = false;
    int vkCode = 0;
    int modifiers = 0;
    bool autoStart = false;
};

struct AppSpec {
    const wchar_t* appId;
    const wchar_t* runValueName;
    const wchar_t* windowTitle;
    const wchar_t* targetExeName;
    const wchar_t* targetArgs;
};

std::wstring configPath();
HotkeyConfig loadConfig();
bool saveConfig(const HotkeyConfig& cfg);

bool isPureModifier(int vk);
bool isAllowedHotkey(int vk, int mods, std::wstring* reasonOut = nullptr);
std::wstring formatHotkey(int vk, int mods);

bool isDaemonRunning(const AppSpec& spec);
void stopDaemon(const AppSpec& spec);
void setAutoStart(const AppSpec& spec, bool enable);
void applyDaemon(const AppSpec& spec, const HotkeyConfig& cfg);
int runDaemon(const AppSpec& spec);

void showSettingsDialog(HWND owner, const AppSpec& spec);

} // namespace hotkey
} // namespace sds
