#include "core.h"
#include <cmath>
#include <cstring>
#include <iostream>
#include <stdexcept>
#include <vector>

namespace {

int g_passed = 0;
void check(bool cond, const char* msg) {
    if (!cond) {
        std::cerr << "FAIL: " << msg << std::endl;
        throw std::runtime_error(msg);
    }
    ++g_passed;
}

} // namespace

int main() {
    try {
        // 1. Config roundtrip (including muteAllInCycle, osdColor, Custom X/Y)
        sds::Config c;
        c.theme = sds::ThemeMode::Auto;
        c.muteAllInCycle = true;
        c.devices.push_back({L"{mic-1}", L"USB Condenser Mic", L"{cont-1}", L"桌面电容麦", L"#0284C7"});
        c.devices.push_back({L"{mic-2}", L"Headset Mic", L"{cont-2}", L"耳机麦", L"#059669"});
        c.sound.enabled = true;
        c.sound.preset = sds::TonePreset::CrispDouble;
        c.sound.volumePercent = 120;
        c.sound.maxDurationMs = 450;
        c.sound.wakeDelayMs = 40;
        c.notify.mode = sds::NotifyMode::Both;
        c.notify.monitorTarget = L"secondary_first";
        c.notify.position = sds::OsdPosition::Custom;
        c.notify.customX = 500;
        c.notify.customY = 480;
        c.notify.durationMs = 1800;
        c.notify.title = L"已切换麦克风";
        c.notify.bodyTemplate = L"{name} ({volume})";

        std::string json = sds::serializeConfig(c);
        sds::Config parsed;
        check(sds::parseConfig(json, parsed), "config parse");
        check(parsed.theme == sds::ThemeMode::Auto, "theme auto roundtrip");
        check(parsed.muteAllInCycle == true, "muteAllInCycle roundtrip");
        check(parsed.devices.size() == 2, "devices count");
        check(parsed.devices[0].alias == L"桌面电容麦", "alias roundtrip");
        check(parsed.devices[0].osdColor == L"#0284C7", "osdColor roundtrip");
        check(parsed.notify.position == sds::OsdPosition::Custom, "custom pos roundtrip");
        check(parsed.notify.customX == 500 && parsed.notify.customY == 480, "custom X/Y roundtrip");

        // 2. Template formatting with volume & muted
        check(sds::formatTemplate(L"{name} {volume}", L"桌面电容麦", L"USB Mic", 1, 2, 85, false) == L"桌面电容麦 85%", "format volume");
        check(sds::formatTemplate(L"{name} {volume}", L"桌面电容麦", L"USB Mic", 1, 2, 85, true) == L"桌面电容麦 静音", "format muted");

        // 3. Built-in presets + distinct mute/unmute tones
        for (auto p : {sds::TonePreset::CrispDouble, sds::TonePreset::MinimalClick,
                       sds::TonePreset::GamingPulse, sds::TonePreset::SoftChime}) {
            auto pcm = sds::generatePresetTone(p);
            check(pcm.rate == 48000 && pcm.durationMs() >= 80 && pcm.durationMs() <= 300, "switch preset valid");
        }
        auto muteOff = sds::generateMuteTone(false);
        auto muteOn = sds::generateMuteTone(true);
        check(muteOff.rate == 48000 && muteOff.durationMs() >= 120 && muteOff.durationMs() <= 250, "unmute tone valid");
        check(muteOn.rate == 48000 && muteOn.durationMs() >= 120 && muteOn.durationMs() <= 250, "mute tone valid");

        // 4. Cycle resolution
        std::vector<sds::DeviceEntry> active = {
            {L"{mic-1}", L"USB Condenser Mic", L"{cont-1}", L"", L""},
            {L"{mic-2}", L"Headset Mic", L"{cont-2}", L"", L""}
        };
        check(sds::nextEndpoint(c, active, L"{mic-1}") == 1, "cycle 0->1");
        check(sds::nextEndpoint(c, active, L"{mic-2}") == 0, "cycle 1->0");

        // 5. Real capture device enumeration on this machine
        HRESULT hr = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        sds::ComPtr<IMMDeviceEnumerator> enumerator;
        std::vector<sds::Endpoint> captureDevs;
        check(SUCCEEDED(sds::enumerateCapture(enumerator, captureDevs)), "enumerateCapture succeeded");
        std::cout << "  (Active capture microphones detected: " << captureDevs.size() << ")" << std::endl;
        if (SUCCEEDED(hr)) CoUninitialize();

        // 6. Monitor enumeration
        auto mons = sds::enumerateMonitors();
        check(!mons.empty(), "monitor detected");

        std::cout << "ALL " << g_passed << " MIC CORE TESTS PASSED! (Monitors: " << mons.size() << ")" << std::endl;
        return 0;
    } catch (...) {
        return 1;
    }
}
