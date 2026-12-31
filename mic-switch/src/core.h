#pragma once
#include <windows.h>
#include <mmdeviceapi.h>
#include <string>
#include <vector>
#include <cstdint>

namespace sds {

constexpr int kAppIconId = 101;
constexpr size_t kMaxConfigBytes = 1024 * 1024;
constexpr size_t kMaxAudioFileBytes = 12 * 1024 * 1024;
constexpr unsigned kMaxDecodedMs = 5000;

template<class T> class ComPtr {
    T* p_ = nullptr;
public:
    ComPtr() = default;
    ~ComPtr() { reset(); }
    ComPtr(const ComPtr&) = delete;
    ComPtr& operator=(const ComPtr&) = delete;
    ComPtr(ComPtr&& b) noexcept : p_(b.p_) { b.p_ = nullptr; }
    ComPtr& operator=(ComPtr&& b) noexcept {
        if (this != &b) { reset(); p_ = b.p_; b.p_ = nullptr; }
        return *this;
    }
    void reset() { if (p_) p_->Release(); p_ = nullptr; }
    T** put() { reset(); return &p_; }
    T* get() const { return p_; }
    T* operator->() const { return p_; }
    explicit operator bool() const { return p_ != nullptr; }
};

class Handle {
    HANDLE h_ = nullptr;
public:
    explicit Handle(HANDLE h = nullptr) : h_(h) {}
    ~Handle() { if (h_ && h_ != INVALID_HANDLE_VALUE) CloseHandle(h_); }
    Handle(const Handle&) = delete;
    Handle& operator=(const Handle&) = delete;
    Handle(Handle&& b) noexcept : h_(b.h_) { b.h_ = nullptr; }
    Handle& operator=(Handle&& b) noexcept {
        if (this != &b) {
            if (h_ && h_ != INVALID_HANDLE_VALUE) CloseHandle(h_);
            h_ = b.h_;
            b.h_ = nullptr;
        }
        return *this;
    }
    HANDLE get() const { return h_; }
    explicit operator bool() const { return h_ && h_ != INVALID_HANDLE_VALUE; }
};

enum class ThemeMode { Auto = 0, Light = 1, Dark = 2 };
enum class NotifyMode { Off = 0, Osd = 1, Toast = 2, Both = 3 };
enum class OsdPosition {
    TopLeft = 0,
    TopCenter = 1,
    TopRight = 2,
    Center = 3,
    BottomLeft = 4,
    BottomCenter = 5,
    BottomRight = 6,
    Custom = 7
};
enum class TonePreset {
    CrispDouble = 0,
    MinimalClick = 1,
    GamingPulse = 2,
    SoftChime = 3,
    CustomFile = 4
};

struct DeviceEntry {
    std::wstring id;
    std::wstring name;
    std::wstring containerId;
    std::wstring alias;
    std::wstring osdColor; // Optional "#RRGGBB" custom OSD background color
    std::wstring displayName() const { return alias.empty() ? name : alias; }
};

struct Endpoint : DeviceEntry {
    ComPtr<IMMDevice> device;
};

struct SoundConfig {
    bool enabled = true;
    TonePreset preset = TonePreset::CrispDouble;
    std::wstring customPath;
    int volumePercent = 100;   // 10..200
    int maxDurationMs = 500;   // 0 = full (up to 5000ms), else 120..2000
    int wakeDelayMs = 40;      // 0..400 ms silent WASAPI pre-roll on default output
};

struct NotifyConfig {
    NotifyMode mode = NotifyMode::Osd;
    std::wstring monitorTarget = L"secondary_first";
    OsdPosition position = OsdPosition::BottomRight;
    int customX = 500;         // 0..1000
    int customY = 500;         // 0..1000
    int durationMs = 1600;     // 600..4000 ms
    std::wstring title = L"已切换麦克风";
    std::wstring bodyTemplate = L"{name}";
};

struct Config {
    std::vector<DeviceEntry> devices;
    SoundConfig sound;
    NotifyConfig notify;
    ThemeMode theme = ThemeMode::Auto; // Default: follow Windows Light/Dark
    bool muteAllInCycle = false;       // false = mute current default mic; true = sync-mute all online mics in cycle
};

struct Pcm {
    uint32_t rate = 0;
    uint16_t channels = 0;
    std::vector<float> samples;
    unsigned durationMs() const;
};

struct MonitorInfo {
    HMONITOR handle = nullptr;
    std::wstring deviceName;
    std::wstring friendlyName;
    RECT bounds{};
    RECT workArea{};
    UINT dpi = 96;
    bool primary = false;
    int index = 0;
    std::wstring label() const;
};

struct NotificationPayload {
    std::wstring title;
    std::wstring body;
    std::wstring rawDeviceName;
    std::wstring osdColor;
    int cycleIndex = 0;
    int cycleTotal = 0;
    int volumePercent = -1;
    bool muted = false;
    bool isMuteAction = false;
};

// Path & string helpers
std::wstring exeDirectory();
std::wstring resolvePath(const std::wstring& path);
std::string utf8(const std::wstring& text);
std::wstring wide(const std::string& text);
std::wstring formatTemplate(const std::wstring& tpl, const std::wstring& displayName,
                            const std::wstring& rawName, int index, int total,
                            int volumePercent = -1, bool muted = false);
bool systemPrefersDark();
bool effectiveDarkTheme(ThemeMode mode);

// Config persistence
bool parseConfig(const std::string& json, Config& config);
std::string serializeConfig(const Config& config);
bool loadConfig(const std::wstring& path, Config& config);
bool saveConfig(const std::wstring& path, const Config& config);
bool readBytes(const std::wstring& path, std::vector<uint8_t>& data, size_t limit);

// Audio loading, built-in presets & DSP
bool parseWav(const std::vector<uint8_t>& data, Pcm& pcm);
bool loadAudioFile(const std::wstring& path, Pcm& pcm, std::wstring* errorOut = nullptr);
Pcm generatePresetTone(TonePreset preset);
Pcm generateMuteTone(bool muted);
Pcm preparePlaybackPcm(const Pcm& source, int volumePercent, int maxDurationMs, int wakeDelayMs);
bool loadConfiguredTone(const SoundConfig& sound, Pcm& outPcm, std::wstring* errorOut = nullptr);

// Device cycle resolution
int resolve(const DeviceEntry& entry, const std::vector<DeviceEntry>& active);
std::vector<int> resolvedCycle(const Config& config, const std::vector<DeviceEntry>& active);
int nextEndpoint(const Config& config, const std::vector<DeviceEntry>& active, const std::wstring& current);

// WASAPI capture enumeration, switching, mute/volume & playback on default output
HRESULT enumerateCapture(ComPtr<IMMDeviceEnumerator>& enumerator, std::vector<Endpoint>& devices);
std::wstring defaultCaptureId(IMMDeviceEnumerator* enumerator, ERole role = eMultimedia);
HRESULT defaultRenderDevice(IMMDeviceEnumerator* enumerator, ComPtr<IMMDevice>& outDevice);
HRESULT setDefaultCapture(IMMDeviceEnumerator* enumerator, const std::wstring& id, std::wstring* method = nullptr);
HRESULT setDefaultCaptureRoles(IMMDeviceEnumerator* enumerator, const std::wstring* ids, std::wstring* method = nullptr);
bool endpointMuted(IMMDevice* endpoint);
HRESULT setEndpointMuted(IMMDevice* endpoint, bool muted);
int endpointVolumePercent(IMMDevice* endpoint);

using CancelFn = bool (*)(void*);
HRESULT playPcm(IMMDevice* endpoint, const Pcm& pcm, ULONGLONG deadline,
                CancelFn cancelled = nullptr, void* context = nullptr);

// Multi-monitor & notification (OSD + Windows Toast)
std::vector<MonitorInfo> enumerateMonitors();
MonitorInfo selectTargetMonitor(const std::wstring& monitorTarget);
void dismissExistingNotifications();
void showOsdBlocking(const NotifyConfig& cfg, ThemeMode theme, const NotificationPayload& payload,
                     CancelFn cancelled = nullptr, void* cancelCtx = nullptr);
void showSystemToastBlocking(const NotifyConfig& cfg, const NotificationPayload& payload,
                             CancelFn cancelled = nullptr, void* cancelCtx = nullptr);
void showMonitorIdentifyBadge(const MonitorInfo& mon, ThemeMode theme);
bool dragPickOsdPosition(HWND ownerHwnd, const NotifyConfig& cfg, ThemeMode theme, int& outX, int& outY);

struct RunOwner {
    HANDLE mapping = nullptr;
    void* view = nullptr;
    volatile LONG64* slot = nullptr;
    LONG64 self = 0;
    bool attach(const wchar_t* name, LONG64 token);
    void detach();
    ~RunOwner() { detach(); }
    static bool superseded(void* raw);
};

} // namespace sds
