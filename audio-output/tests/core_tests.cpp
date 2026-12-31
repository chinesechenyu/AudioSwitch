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

void put16(std::vector<uint8_t>& b, unsigned n) { b.push_back(uint8_t(n)); b.push_back(uint8_t(n >> 8)); }
void put32(std::vector<uint8_t>& b, unsigned n) { put16(b, n); put16(b, n >> 16); }

std::vector<uint8_t> makeFloatWav(unsigned rate, unsigned frames) {
    std::vector<uint8_t> b;
    unsigned dataBytes = frames * 4;
    b.insert(b.end(), {'R', 'I', 'F', 'F'});
    put32(b, 36 + dataBytes);
    b.insert(b.end(), {'W', 'A', 'V', 'E', 'f', 'm', 't', ' '});
    put32(b, 16);
    put16(b, 3); // IEEE Float
    put16(b, 1); // Mono
    put32(b, rate);
    put32(b, rate * 4);
    put16(b, 4);
    put16(b, 32);
    b.insert(b.end(), {'d', 'a', 't', 'a'});
    put32(b, dataBytes);
    for (unsigned i = 0; i < frames; ++i) {
        float v = float(std::sin(2.0 * 3.141592653589793 * 440.0 * i / rate) * 0.5);
        uint32_t u = 0;
        std::memcpy(&u, &v, 4);
        put32(b, u);
    }
    return b;
}

} // namespace

int main() {
    try {
        // 1. Config v2 roundtrip
        sds::Config c;
        c.theme = sds::ThemeMode::Dark;
        c.devices.push_back({L"{dev-1}", L"Speakers (Realtek)", L"{cont-1}", L"桌面音箱", L"#0284C7"});
        c.devices.push_back({L"{dev-2}", L"Headphones (HyperX)", L"{cont-2}", L"游戏耳机", L"#7C3AED"});
        c.sound.enabled = true;
        c.sound.preset = sds::TonePreset::GamingPulse;
        c.sound.customPath = L"sounds\\beep.mp3";
        c.sound.volumePercent = 135;
        c.sound.maxDurationMs = 420;
        c.sound.wakeDelayMs = 80;
        c.notify.mode = sds::NotifyMode::Both;
        c.notify.monitorTarget = L"\\\\.\\DISPLAY2";
        c.notify.position = sds::OsdPosition::Custom;
        c.notify.customX = 325;
        c.notify.customY = 780;
        c.notify.durationMs = 2100;
        c.notify.title = L"音频切换";
        c.notify.bodyTemplate = L"已切换 → {name} ({index}/{total})";

        std::string json = sds::serializeConfig(c);
        sds::Config parsed;
        check(sds::parseConfig(json, parsed), "v2 config parse");
        check(parsed.theme == sds::ThemeMode::Dark, "theme roundtrip");
        check(parsed.devices.size() == 2, "devices count");
        check(parsed.devices[0].alias == L"桌面音箱", "alias roundtrip 0");
        check(parsed.devices[0].osdColor == L"#0284C7", "osdColor roundtrip 0");
        check(parsed.devices[1].osdColor == L"#7C3AED", "osdColor roundtrip 1");
        check(parsed.devices[1].displayName() == L"游戏耳机", "displayName uses alias");
        check(parsed.sound.preset == sds::TonePreset::GamingPulse, "preset roundtrip");
        check(parsed.sound.customPath == L"sounds\\beep.mp3", "customPath roundtrip");
        check(parsed.sound.volumePercent == 135, "volume roundtrip");
        check(parsed.sound.maxDurationMs == 420, "maxDuration roundtrip");
        check(parsed.sound.wakeDelayMs == 80, "wakeDelay roundtrip");
        check(parsed.notify.mode == sds::NotifyMode::Both, "notify mode roundtrip");
        check(parsed.notify.monitorTarget == L"\\\\.\\DISPLAY2", "monitorTarget roundtrip");
        check(parsed.notify.position == sds::OsdPosition::Custom, "position custom roundtrip");
        check(parsed.notify.customX == 325 && parsed.notify.customY == 780, "custom X/Y roundtrip");
        check(parsed.notify.durationMs == 2100, "duration roundtrip");
        check(parsed.notify.title == L"音频切换", "title roundtrip");
        check(parsed.notify.bodyTemplate == L"已切换 → {name} ({index}/{total})", "bodyTemplate roundtrip");

        // 2. v1 backward compatibility
        std::string v1 = R"({"version":1,"devices":[{"id":"id1","name":"Dev1","container_id":""}],"beep":{"enabled":false,"wav_base64":""}})";
        sds::Config c1;
        check(sds::parseConfig(v1, c1), "v1 backward-compat parse");
        check(c1.devices.size() == 1 && c1.devices[0].name == L"Dev1", "v1 device");
        check(!c1.sound.enabled, "v1 beep enabled mapped");

        // 3. Template formatting
        std::wstring msg = sds::formatTemplate(L"{name} [{index}/{total}] {volume} - {raw}", L"游戏耳机", L"HyperX Cloud", 2, 3, 75, false);
        check(msg == L"游戏耳机 [2/3] 75% - HyperX Cloud", "formatTemplate with volume");
        std::wstring msgMuted = sds::formatTemplate(L"{name} {volume}", L"游戏耳机", L"HyperX Cloud", 2, 3, 75, true);
        check(msgMuted == L"游戏耳机 静音", "formatTemplate muted");

        // 4. Built-in presets
        for (auto p : {sds::TonePreset::CrispDouble, sds::TonePreset::MinimalClick,
                       sds::TonePreset::GamingPulse, sds::TonePreset::SoftChime}) {
            auto pcm = sds::generatePresetTone(p);
            check(pcm.rate == 48000 && pcm.channels == 1, "preset rate/ch");
            check(pcm.durationMs() >= 80 && pcm.durationMs() <= 300, "preset crisp duration");
            float peak = 0.0f;
            for (float s : pcm.samples) peak = std::max(peak, std::abs(s));
            check(peak > 0.1f && peak <= 0.96f, "preset healthy amplitude");
        }

        // 5. IEEE Float WAV support
        auto fwav = makeFloatWav(48000, 48000); // 1000ms
        sds::Pcm fpcm;
        check(sds::parseWav(fwav, fpcm), "32-bit float WAV parse");
        check(fpcm.rate == 48000 && fpcm.durationMs() == 1000, "float WAV duration");

        // 6. DSP: truncation + wake delay + volume boost soft limiter
        auto shaped = sds::preparePlaybackPcm(fpcm, 200, 300, 50);
        // Expected total: 50ms wake + 300ms truncated = 350ms -> 16800 frames at 48kHz
        check(shaped.samples.size() == 16800, "DSP wake+truncate exact frames");
        bool firstSilent = true;
        for (size_t i = 0; i < 2400; ++i) {
            if (shaped.samples[i] != 0.0f) { firstSilent = false; break; }
        }
        check(firstSilent, "wake pre-roll is exact silence");
        check(std::abs(shaped.samples.back()) < 0.02f, "truncation ends with smooth fade-out");
        float maxAmp = 0.0f;
        for (float s : shaped.samples) maxAmp = std::max(maxAmp, std::abs(s));
        check(maxAmp <= 0.996f && maxAmp > 0.7f, "soft limiter caps 200% boost cleanly");

        // 7. Cycle resolution
        std::vector<sds::DeviceEntry> active = {
            {L"{dev-1}", L"Speakers (Realtek)", L"{cont-1}", L""},
            {L"{dev-2}", L"Headphones (HyperX)", L"{cont-2}", L""}
        };
        check(sds::nextEndpoint(c, active, L"{dev-1}") == 1, "cycle 0->1");
        check(sds::nextEndpoint(c, active, L"{dev-2}") == 0, "cycle 1->0");
        check(sds::nextEndpoint(c, active, L"{other}") == 0, "cycle fallback to first");

        // 8. Monitor enumeration
        auto mons = sds::enumerateMonitors();
        check(!mons.empty(), "at least one monitor detected");
        auto target = sds::selectTargetMonitor(L"secondary_first");
        check(target.bounds.right > target.bounds.left, "valid monitor bounds");

        // 9. Media Foundation MP3 decoding check (if user's sample MP3 exists)
        const std::wstring mp3Path = L"H:\\控制台一键切换音频设备\\切换音频.mp3";
        if (GetFileAttributesW(mp3Path.c_str()) != INVALID_FILE_ATTRIBUTES) {
            HRESULT hr = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
            sds::Pcm mp3Pcm;
            std::wstring err;
            check(sds::loadAudioFile(mp3Path, mp3Pcm, &err), "Media Foundation MP3 decode");
            check(mp3Pcm.rate >= 8000 && mp3Pcm.durationMs() > 0, "decoded MP3 valid PCM");
            std::cout << "  (Verified real MP3 decode: " << mp3Pcm.durationMs() << " ms, "
                      << mp3Pcm.rate << " Hz, " << mp3Pcm.channels << " ch)" << std::endl;
            if (SUCCEEDED(hr)) CoUninitialize();
        }

        std::cout << "ALL " << g_passed << " CORE TESTS PASSED! (Monitors detected: " << mons.size() << ")" << std::endl;
        return 0;
    } catch (...) {
        return 1;
    }
}
