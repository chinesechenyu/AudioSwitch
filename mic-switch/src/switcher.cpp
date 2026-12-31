#include "core.h"
#include "hotkey.h"
#include <shellapi.h>
#include <algorithm>
#include <atomic>
#include <memory>

namespace {

constexpr wchar_t kSwitchMutexName[] = L"Local\\OneClickMicSwitcher.Switch.v1";
constexpr wchar_t kRunOwnerName[] = L"Local\\OneClickMicSwitcher.RunOwner.v1";

struct RunContext {
    bool debug = false;
    bool toggleMute = false;
    std::atomic<ULONGLONG> deadline{0};
    std::atomic<int> timeoutCode{5};
};

void debugLine(const std::wstring& directory, const std::wstring& message) {
    try {
        std::wstring path = directory + L"\\mic-switcher-debug.log";
        sds::Handle f(CreateFileW(path.c_str(), GENERIC_WRITE | GENERIC_READ, FILE_SHARE_READ,
                                  nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr));
        if (!f) return;
        LARGE_INTEGER size{};
        GetFileSizeEx(f.get(), &size);
        if (size.QuadPart > 65536) {
            LARGE_INTEGER zero{};
            SetFilePointerEx(f.get(), zero, nullptr, FILE_BEGIN);
            SetEndOfFile(f.get());
        }
        LARGE_INTEGER end{};
        SetFilePointerEx(f.get(), end, nullptr, FILE_END);
        std::string line = sds::utf8(std::to_wstring(GetTickCount64()) +
                                     L" pid=" + std::to_wstring(GetCurrentProcessId()) +
                                     L" " + message + L"\r\n");
        DWORD done = 0;
        WriteFile(f.get(), line.data(), DWORD(line.size()), &done, nullptr);
    } catch (...) {}
}

void waitForDefaultCapture(IMMDeviceEnumerator* enumerator, const std::wstring& id, int budgetMs) {
    for (int waited = 0;; waited += 10) {
        std::wstring current = sds::defaultCaptureId(enumerator);
        if (!current.empty() &&
            CompareStringOrdinal(current.c_str(), -1, id.c_str(), -1, TRUE) == CSTR_EQUAL) {
            return;
        }
        if (waited >= budgetMs) return;
        Sleep(10);
    }
}

struct AudioTask {
    sds::Pcm pcm;
    ULONGLONG deadline = 0;
    sds::RunOwner* owner = nullptr;
    HRESULT result = S_OK;
};

// Always renders confirmation tone to the current default OUTPUT (render) device
DWORD WINAPI audioWorker(void* raw) {
    auto* task = static_cast<AudioTask*>(raw);
    HRESULT hr = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    if (FAILED(hr)) { task->result = hr; return 0; }
    {
        sds::ComPtr<IMMDeviceEnumerator> enumerator;
        sds::ComPtr<IMMDevice> renderDev;
        hr = CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_INPROC_SERVER,
                              __uuidof(IMMDeviceEnumerator), reinterpret_cast<void**>(enumerator.put()));
        if (SUCCEEDED(hr)) hr = sds::defaultRenderDevice(enumerator.get(), renderDev);
        if (SUCCEEDED(hr) && renderDev) {
            hr = sds::playPcm(renderDev.get(), task->pcm, task->deadline,
                              task->owner ? &sds::RunOwner::superseded : nullptr, task->owner);
        }
        task->result = hr;
    }
    CoUninitialize();
    return 0;
}

struct ToastTask {
    sds::NotifyConfig cfg;
    sds::NotificationPayload payload;
    sds::RunOwner* owner = nullptr;
};

DWORD WINAPI toastWorker(void* raw) {
    auto* task = static_cast<ToastTask*>(raw);
    HRESULT hr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    sds::showSystemToastBlocking(task->cfg, task->payload,
                                 task->owner ? &sds::RunOwner::superseded : nullptr, task->owner);
    if (SUCCEEDED(hr)) CoUninitialize();
    return 0;
}

int run(RunContext& context) {
    const bool debug = context.debug;
    const bool toggleMute = context.toggleMute;
    const ULONGLONG started = GetTickCount64();
    std::wstring dir = sds::exeDirectory();

    sds::Handle mutex(CreateMutexW(nullptr, FALSE, kSwitchMutexName));
    if (!mutex) return 5;
    DWORD lock = WaitForSingleObject(mutex.get(), 1500);
    if (lock != WAIT_OBJECT_0 && lock != WAIT_ABANDONED) return 5;

    const ULONGLONG acquired = GetTickCount64();
    bool held = true;
    struct Unlock {
        bool* held;
        HANDLE mutex;
        ~Unlock() { if (*held) ReleaseMutex(mutex); }
    } unlockOnExit{&held, mutex.get()};

    context.timeoutCode.store(3);
    context.deadline.store(acquired + 1200);

    auto finish = [&](int code, const std::wstring& details) {
        if (debug) {
            debugLine(dir, L"mode=" + std::wstring(toggleMute ? L"mute" : L"switch") +
                           L" code=" + std::to_wstring(code) +
                           L" wait_ms=" + std::to_wstring(acquired - started) +
                           L" total_ms=" + std::to_wstring(GetTickCount64() - started) +
                           L" " + details);
        }
        return code;
    };

    sds::Config config;
    bool loaded = !dir.empty() && sds::loadConfig(dir + L"\\config.json", config);
    if (!loaded && !toggleMute) {
        return finish(4, L"invalid_config");
    }

    HRESULT hr = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    if (FAILED(hr)) return finish(3, L"com_init");
    struct ComEnd { ~ComEnd() { CoUninitialize(); } } comEnd;

    sds::ComPtr<IMMDeviceEnumerator> enumerator;
    std::vector<sds::Endpoint> devices;
    if (FAILED(hr = sds::enumerateCapture(enumerator, devices))) {
        return finish(3, L"enumerate_hr=" + std::to_wstring(hr));
    }
    if (devices.empty()) return finish(2, L"no_active_capture_devices");

    std::vector<sds::DeviceEntry> active;
    active.reserve(devices.size());
    for (const auto& d : devices) active.push_back(d);

    std::wstring curDefId = sds::defaultCaptureId(enumerator.get());
    std::wstring method = L"mute_toggle";
    std::wstring displayName;
    std::wstring rawName;
    std::wstring osdColor;
    int cycleIndex = 0;
    int cycleTotal = 0;
    bool muted = false;
    int volumePercent = -1;
    std::wstring targetId;

    if (toggleMute) {
        int curIdx = -1;
        for (size_t i = 0; i < devices.size(); ++i) {
            if (!curDefId.empty() &&
                CompareStringOrdinal(devices[i].id.c_str(), -1, curDefId.c_str(), -1, TRUE) == CSTR_EQUAL) {
                curIdx = int(i);
                break;
            }
        }
        if (curIdx < 0) curIdx = 0;

        bool wasMuted = sds::endpointMuted(devices[curIdx].device.get());
        bool newMute = !wasMuted;

        hr = sds::setEndpointMuted(devices[curIdx].device.get(), newMute);
        if (FAILED(hr)) return finish(3, L"mute_hr=" + std::to_wstring(hr));

        if (config.muteAllInCycle) {
            auto cycle = sds::resolvedCycle(config, active);
            for (int idx : cycle) {
                if (idx >= 0 && size_t(idx) < devices.size() && idx != curIdx) {
                    sds::setEndpointMuted(devices[idx].device.get(), newMute);
                }
            }
        }

        targetId = devices[curIdx].id;
        rawName = devices[curIdx].name;
        displayName = rawName;
        for (const auto& cfgDev : config.devices) {
            if (sds::resolve(cfgDev, active) == curIdx) {
                if (!cfgDev.alias.empty()) displayName = cfgDev.alias;
                osdColor = cfgDev.osdColor;
                break;
            }
        }
        muted = newMute;
        volumePercent = sds::endpointVolumePercent(devices[curIdx].device.get());
    } else {
        auto cycle = sds::resolvedCycle(config, active);
        int next = sds::nextEndpoint(config, active, curDefId);
        if (next < 0) return finish(2, L"fewer_than_two_distinct_active_mics");

        displayName = devices[next].name;
        rawName = devices[next].name;
        for (const auto& cfgDev : config.devices) {
            if (sds::resolve(cfgDev, active) == next) {
                if (!cfgDev.alias.empty()) displayName = cfgDev.alias;
                osdColor = cfgDev.osdColor;
                break;
            }
        }
        cycleIndex = 1;
        for (size_t i = 0; i < cycle.size(); ++i) {
            if (cycle[i] == next) { cycleIndex = int(i + 1); break; }
        }
        cycleTotal = int(cycle.size());

        if (FAILED(hr = sds::setDefaultCapture(enumerator.get(), devices[next].id, &method))) {
            return finish(3, L"switch_hr=" + std::to_wstring(hr));
        }

        const ULONGLONG switchedAt = GetTickCount64();
        context.deadline.store(switchedAt + 400);
        waitForDefaultCapture(enumerator.get(), devices[next].id, 150);
        targetId = devices[next].id;
        muted = sds::endpointMuted(devices[next].device.get());
        volumePercent = sds::endpointVolumePercent(devices[next].device.get());
    }

    const ULONGLONG actionDone = GetTickCount64();
    if (held) { ReleaseMutex(mutex.get()); held = false; }
    context.timeoutCode.store(0);

    sds::RunOwner owner;
    LONG64 token = (LONG64(GetTickCount64()) << 20) ^ LONG64(GetCurrentProcessId());
    bool owned = owner.attach(kRunOwnerName, token);
    if (config.notify.mode != sds::NotifyMode::Off) {
        sds::dismissExistingNotifications();
    }

    std::unique_ptr<AudioTask> audioTask;
    ULONGLONG audioBudgetMs = 0;
    if (config.sound.enabled) {
        sds::Pcm pcm;
        if (toggleMute) {
            auto rawTone = sds::generateMuteTone(muted);
            pcm = sds::preparePlaybackPcm(rawTone, config.sound.volumePercent, config.sound.maxDurationMs, config.sound.wakeDelayMs);
        } else {
            sds::loadConfiguredTone(config.sound, pcm);
        }
        if (!pcm.samples.empty()) {
            audioTask = std::make_unique<AudioTask>();
            audioTask->pcm = std::move(pcm);
            audioBudgetMs = ULONGLONG(audioTask->pcm.durationMs()) + 1200;
            audioTask->deadline = GetTickCount64() + audioBudgetMs;
            audioTask->owner = owned ? &owner : nullptr;
        }
    }

    sds::NotificationPayload payload;
    if (toggleMute) {
        payload.title = muted ? L"麦克风已静音（闭麦）" : L"麦克风已开启（开麦）";
        payload.body = displayName;
        if (config.muteAllInCycle) payload.body += L"（已同步全部循环麦）";
        payload.isMuteAction = true;
    } else {
        payload.title = config.notify.title.empty() ? L"已切换麦克风" : config.notify.title;
        payload.body = sds::formatTemplate(config.notify.bodyTemplate, displayName, rawName,
                                           cycleIndex, cycleTotal, volumePercent, muted);
    }
    payload.rawDeviceName = rawName;
    payload.osdColor = osdColor;
    payload.cycleIndex = cycleIndex;
    payload.cycleTotal = cycleTotal;
    payload.volumePercent = volumePercent;
    payload.muted = muted;

    ULONGLONG notifyBudgetMs = 0;
    if (config.notify.mode == sds::NotifyMode::Osd || config.notify.mode == sds::NotifyMode::Both) {
        notifyBudgetMs = ULONGLONG(config.notify.durationMs) + 700;
    } else if (config.notify.mode == sds::NotifyMode::Toast) {
        notifyBudgetMs = 1000;
    }

    ULONGLONG maxBudget = std::max(audioBudgetMs, notifyBudgetMs);
    context.deadline.store(GetTickCount64() + maxBudget + 600);

    sds::Handle audioThread;
    if (audioTask) {
        audioThread = sds::Handle(CreateThread(nullptr, 0, audioWorker, audioTask.get(), 0, nullptr));
    }

    std::unique_ptr<ToastTask> toastTask;
    sds::Handle toastThread;
    if (config.notify.mode == sds::NotifyMode::Both) {
        toastTask = std::make_unique<ToastTask>();
        toastTask->cfg = config.notify;
        toastTask->payload = payload;
        toastTask->owner = owned ? &owner : nullptr;
        toastThread = sds::Handle(CreateThread(nullptr, 0, toastWorker, toastTask.get(), 0, nullptr));
    }

    if (config.notify.mode == sds::NotifyMode::Osd || config.notify.mode == sds::NotifyMode::Both) {
        sds::showOsdBlocking(config.notify, config.theme, payload,
                             owned ? &sds::RunOwner::superseded : nullptr, owned ? &owner : nullptr);
    } else if (config.notify.mode == sds::NotifyMode::Toast) {
        sds::showSystemToastBlocking(config.notify, payload,
                                     owned ? &sds::RunOwner::superseded : nullptr, owned ? &owner : nullptr);
    }

    if (audioThread) WaitForSingleObject(audioThread.get(), DWORD(audioBudgetMs + 400));
    if (toastThread) WaitForSingleObject(toastThread.get(), DWORD(notifyBudgetMs + 400));
    owner.detach();

    return finish(0, L"action_ms=" + std::to_wstring(actionDone - started) +
                     L" method=" + method +
                     L" muted=" + std::to_wstring(muted ? 1 : 0) +
                     L" audio_hr=" + std::to_wstring(audioTask ? audioTask->result : S_OK) +
                     L" target=" + targetId);
}

DWORD WINAPI worker(void* raw) {
    auto& context = *static_cast<RunContext*>(raw);
    try { return DWORD(run(context)); } catch (...) { return 3; }
}

} // namespace

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int) {
    SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX | SEM_NOOPENFILEERRORBOX);
    bool debug = false;
    bool hkDaemon = false;
    bool hkStop = false;
#ifdef MIC_DEFAULT_MUTE_MODE
    bool toggleMute = true;
#else
    bool toggleMute = false;
#endif
    int argc = 0;
    LPWSTR* args = CommandLineToArgvW(GetCommandLineW(), &argc);
    if (args) {
        for (int i = 1; i < argc; ++i) {
            if (lstrcmpW(args[i], L"--debug") == 0) debug = true;
            else if (lstrcmpW(args[i], L"--toggle-mute") == 0) toggleMute = true;
            else if (lstrcmpW(args[i], L"--hotkey-daemon") == 0) hkDaemon = true;
            else if (lstrcmpW(args[i], L"--hotkey-stop") == 0) hkStop = true;
        }
        LocalFree(args);
    }
    if (hkDaemon || hkStop) {
        sds::hotkey::AppSpec spec{L"AudioSwitchMic", L"AudioSwitchMicHotkey",
                                  L"麦克风切换 全局快捷键设置", L"一键切换麦克风.exe", L""};
        if (hkStop) { sds::hotkey::stopDaemon(spec); sds::hotkey::setAutoStart(spec, false); return 0; }
        return sds::hotkey::runDaemon(spec);
    }

    RunContext context;
    context.debug = debug;
    context.toggleMute = toggleMute;
    context.deadline.store(GetTickCount64() + 2000);

    sds::Handle thread(CreateThread(nullptr, 0, worker, &context, 0, nullptr));
    if (!thread) return 3;

    for (;;) {
        ULONGLONG now = GetTickCount64();
        ULONGLONG deadline = context.deadline.load();
        DWORD remaining = (now < deadline) ? DWORD(std::min<ULONGLONG>(deadline - now, 5000)) : 0;
        DWORD wait = WaitForSingleObject(thread.get(), remaining);
        if (wait == WAIT_OBJECT_0) {
            DWORD result = 3;
            GetExitCodeThread(thread.get(), &result);
            return int(result);
        }
        if (wait == WAIT_TIMEOUT && GetTickCount64() < context.deadline.load()) continue;
        if (debug) {
            debugLine(sds::exeDirectory(), L"code=" + std::to_wstring(context.timeoutCode.load()) + L" watchdog_timeout");
        }
        ExitProcess(UINT(context.timeoutCode.load()));
    }
}
