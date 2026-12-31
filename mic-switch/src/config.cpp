#include "core.h"
#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <mferror.h>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <map>
#include <set>
#include <stdexcept>

namespace sds {

namespace {

constexpr double kPi = 3.14159265358979323846;

struct Json {
    enum Type { Object, Array, String, Number, Boolean, Null } type = Null;
    std::map<std::string, Json> object;
    std::vector<Json> array;
    std::string string;
    bool boolean = false;
};

class Parser {
    const std::string& s;
    size_t p = 0;
    [[noreturn]] void bad() { throw std::runtime_error("json"); }
    void ws() {
        while (p < s.size() && (s[p] == ' ' || s[p] == '\n' || s[p] == '\r' || s[p] == '\t')) ++p;
    }
    bool take(char c) {
        ws();
        if (p < s.size() && s[p] == c) { ++p; return true; }
        return false;
    }
    unsigned hex4() {
        unsigned n = 0;
        for (int i = 0; i < 4; ++i) {
            if (p >= s.size()) bad();
            char c = s[p++];
            unsigned d = 16;
            if (c >= '0' && c <= '9') d = unsigned(c - '0');
            else if (c >= 'a' && c <= 'f') d = unsigned(c - 'a' + 10);
            else if (c >= 'A' && c <= 'F') d = unsigned(c - 'A' + 10);
            if (d == 16) bad();
            n = (n << 4) | d;
        }
        return n;
    }
    std::string str() {
        if (!take('"')) bad();
        std::string r;
        while (p < s.size()) {
            unsigned char c = static_cast<unsigned char>(s[p++]);
            if (c == '"') { wide(r); return r; }
            if (c < 32) bad();
            if (c != '\\') { r += char(c); continue; }
            if (p >= s.size()) bad();
            char e = s[p++];
            switch (e) {
            case '"': case '\\': case '/': r += e; break;
            case 'b': r += '\b'; break;
            case 'f': r += '\f'; break;
            case 'n': r += '\n'; break;
            case 'r': r += '\r'; break;
            case 't': r += '\t'; break;
            case 'u': {
                unsigned h = hex4();
                std::wstring w;
                if (h >= 0xD800 && h <= 0xDBFF) {
                    if (p + 2 > s.size() || s[p] != '\\' || s[p + 1] != 'u') bad();
                    p += 2;
                    unsigned l = hex4();
                    if (l < 0xDC00 || l > 0xDFFF) bad();
                    w += wchar_t(h);
                    w += wchar_t(l);
                } else {
                    if (h >= 0xDC00 && h <= 0xDFFF) bad();
                    w += wchar_t(h);
                }
                r += utf8(w);
                break;
            }
            default: bad();
            }
        }
        bad();
    }
    Json value(unsigned depth) {
        if (depth > 16) bad();
        ws();
        if (p >= s.size()) bad();
        Json j;
        if (take('{')) {
            j.type = Json::Object;
            if (take('}')) return j;
            do {
                std::string k = str();
                if (!take(':')) bad();
                Json v = value(depth + 1);
                if (!j.object.emplace(k, std::move(v)).second) bad();
                if (j.object.size() > 256) bad();
            } while (take(','));
            if (!take('}')) bad();
            return j;
        }
        if (take('[')) {
            j.type = Json::Array;
            if (take(']')) return j;
            do {
                j.array.push_back(value(depth + 1));
                if (j.array.size() > 256) bad();
            } while (take(','));
            if (!take(']')) bad();
            return j;
        }
        if (s[p] == '"') { j.type = Json::String; j.string = str(); return j; }
        for (const auto& lit : {std::string("true"), std::string("false"), std::string("null")}) {
            if (s.compare(p, lit.size(), lit) == 0) {
                p += lit.size();
                j.type = (lit == "null") ? Json::Null : Json::Boolean;
                j.boolean = (lit == "true");
                return j;
            }
        }
        size_t begin = p;
        if (s[p] == '-') ++p;
        if (p >= s.size()) bad();
        if (s[p] == '0') ++p;
        else {
            if (s[p] < '1' || s[p] > '9') bad();
            while (p < s.size() && s[p] >= '0' && s[p] <= '9') ++p;
        }
        if (p < s.size() && s[p] == '.') {
            ++p;
            size_t start = p;
            while (p < s.size() && s[p] >= '0' && s[p] <= '9') ++p;
            if (start == p) bad();
        }
        if (p < s.size() && (s[p] == 'e' || s[p] == 'E')) {
            ++p;
            if (p < s.size() && (s[p] == '+' || s[p] == '-')) ++p;
            size_t start = p;
            while (p < s.size() && s[p] >= '0' && s[p] <= '9') ++p;
            if (start == p) bad();
        }
        j.type = Json::Number;
        j.string = s.substr(begin, p - begin);
        return j;
    }
public:
    explicit Parser(const std::string& text) : s(text) {}
    Json parse() {
        if (s.size() >= 3 && s.compare(0, 3, "\xEF\xBB\xBF") == 0) p = 3;
        Json j = value(0);
        ws();
        if (p != s.size()) bad();
        return j;
    }
};

const Json* findField(const Json& j, const char* key, Json::Type type) {
    if (j.type != Json::Object) return nullptr;
    auto it = j.object.find(key);
    if (it == j.object.end() || it->second.type != type) return nullptr;
    return &it->second;
}

int parseIntField(const Json& j, const char* key, int fallback, int minVal, int maxVal) {
    const Json* f = findField(j, key, Json::Number);
    if (!f) return fallback;
    try {
        int v = std::stoi(f->string);
        return std::max(minVal, std::min(maxVal, v));
    } catch (...) {
        return fallback;
    }
}

std::string quote(const std::wstring& w) {
    std::string r = "\"";
    std::string s = utf8(w);
    const char* hex = "0123456789abcdef";
    for (unsigned char c : s) {
        if (c == '"' || c == '\\') { r += '\\'; r += char(c); }
        else if (c == '\n') r += "\\n";
        else if (c == '\r') r += "\\r";
        else if (c == '\t') r += "\\t";
        else if (c < 32) { r += "\\u00"; r += hex[c >> 4]; r += hex[c & 15]; }
        else r += char(c);
    }
    return r + '"';
}

std::string themeToStr(ThemeMode t) {
    switch (t) {
    case ThemeMode::Light: return "light";
    case ThemeMode::Dark:  return "dark";
    default:               return "auto";
    }
}
ThemeMode strToTheme(const std::string& s) {
    if (s == "light") return ThemeMode::Light;
    if (s == "dark")  return ThemeMode::Dark;
    return ThemeMode::Auto;
}

std::string notifyModeToStr(NotifyMode m) {
    switch (m) {
    case NotifyMode::Off:   return "off";
    case NotifyMode::Toast: return "toast";
    case NotifyMode::Both:  return "both";
    default:                return "osd";
    }
}
NotifyMode strToNotifyMode(const std::string& s) {
    if (s == "off")   return NotifyMode::Off;
    if (s == "toast") return NotifyMode::Toast;
    if (s == "both")  return NotifyMode::Both;
    return NotifyMode::Osd;
}

std::string posToStr(OsdPosition p) {
    switch (p) {
    case OsdPosition::TopLeft:      return "top_left";
    case OsdPosition::TopCenter:    return "top_center";
    case OsdPosition::TopRight:     return "top_right";
    case OsdPosition::Center:       return "center";
    case OsdPosition::BottomLeft:   return "bottom_left";
    case OsdPosition::BottomCenter: return "bottom_center";
    case OsdPosition::Custom:       return "custom";
    default:                        return "bottom_right";
    }
}
OsdPosition strToPos(const std::string& s) {
    if (s == "top_left")      return OsdPosition::TopLeft;
    if (s == "top_center")    return OsdPosition::TopCenter;
    if (s == "top_right")     return OsdPosition::TopRight;
    if (s == "center")        return OsdPosition::Center;
    if (s == "bottom_left")   return OsdPosition::BottomLeft;
    if (s == "bottom_center") return OsdPosition::BottomCenter;
    if (s == "custom")        return OsdPosition::Custom;
    return OsdPosition::BottomRight;
}

std::string presetToStr(TonePreset p) {
    switch (p) {
    case TonePreset::MinimalClick: return "minimal_click";
    case TonePreset::GamingPulse:  return "gaming_pulse";
    case TonePreset::SoftChime:    return "soft_chime";
    case TonePreset::CustomFile:   return "custom_file";
    default:                       return "crisp_double";
    }
}
TonePreset strToPreset(const std::string& s) {
    if (s == "minimal_click") return TonePreset::MinimalClick;
    if (s == "gaming_pulse")  return TonePreset::GamingPulse;
    if (s == "soft_chime")    return TonePreset::SoftChime;
    if (s == "custom_file")   return TonePreset::CustomFile;
    return TonePreset::CrispDouble;
}

uint16_t u16(const uint8_t* p) { return uint16_t(p[0]) | (uint16_t(p[1]) << 8); }
uint32_t u32(const uint8_t* p) {
    return uint32_t(p[0]) | (uint32_t(p[1]) << 8) | (uint32_t(p[2]) << 16) | (uint32_t(p[3]) << 24);
}

bool decodeWithMediaFoundation(const std::wstring& fullPath, Pcm& outPcm) {
    HRESULT hr = MFStartup(MF_VERSION, MFSTARTUP_LITE);
    if (FAILED(hr)) return false;
    struct MfGuard { ~MfGuard() { MFShutdown(); } } guard;

    ComPtr<IMFSourceReader> reader;
    hr = MFCreateSourceReaderFromURL(fullPath.c_str(), nullptr, reader.put());
    if (FAILED(hr)) return false;

    hr = reader->SetStreamSelection(DWORD(MF_SOURCE_READER_ALL_STREAMS), FALSE);
    if (FAILED(hr)) return false;
    hr = reader->SetStreamSelection(DWORD(MF_SOURCE_READER_FIRST_AUDIO_STREAM), TRUE);
    if (FAILED(hr)) return false;

    ComPtr<IMFMediaType> partialType;
    hr = MFCreateMediaType(partialType.put());
    if (FAILED(hr)) return false;
    hr = partialType->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Audio);
    if (SUCCEEDED(hr)) hr = partialType->SetGUID(MF_MT_SUBTYPE, MFAudioFormat_Float);
    if (FAILED(hr)) return false;

    hr = reader->SetCurrentMediaType(DWORD(MF_SOURCE_READER_FIRST_AUDIO_STREAM), nullptr, partialType.get());
    if (FAILED(hr)) return false;

    ComPtr<IMFMediaType> actualType;
    hr = reader->GetCurrentMediaType(DWORD(MF_SOURCE_READER_FIRST_AUDIO_STREAM), actualType.put());
    if (FAILED(hr)) return false;

    UINT32 channels = 0, rate = 0;
    if (FAILED(actualType->GetUINT32(MF_MT_AUDIO_NUM_CHANNELS, &channels)) ||
        FAILED(actualType->GetUINT32(MF_MT_AUDIO_SAMPLES_PER_SECOND, &rate))) {
        return false;
    }
    if (channels < 1 || channels > 8 || rate < 8000 || rate > 192000) return false;

    const size_t maxFrames = size_t(uint64_t(rate) * kMaxDecodedMs / 1000);
    Pcm pcm;
    pcm.rate = rate;
    pcm.channels = uint16_t(channels > 2 ? 2 : channels);
    pcm.samples.reserve(std::min<size_t>(maxFrames, rate) * pcm.channels);

    size_t decodedFrames = 0;
    while (decodedFrames < maxFrames) {
        DWORD flags = 0;
        ComPtr<IMFSample> sample;
        hr = reader->ReadSample(DWORD(MF_SOURCE_READER_FIRST_AUDIO_STREAM), 0, nullptr, &flags, nullptr, sample.put());
        if (FAILED(hr)) return false;
        if (flags & MF_SOURCE_READERF_ENDOFSTREAM) break;
        if (!sample) continue;

        ComPtr<IMFMediaBuffer> buffer;
        if (FAILED(sample->ConvertToContiguousBuffer(buffer.put()))) return false;
        BYTE* raw = nullptr;
        DWORD len = 0;
        if (FAILED(buffer->Lock(&raw, nullptr, &len))) return false;

        const size_t frameFloats = size_t(channels);
        const size_t totalFloats = len / sizeof(float);
        const size_t framesInBuf = totalFloats / frameFloats;
        const size_t takeFrames = std::min(framesInBuf, maxFrames - decodedFrames);
        const float* src = reinterpret_cast<const float*>(raw);

        for (size_t f = 0; f < takeFrames; ++f) {
            if (pcm.channels == 1) {
                pcm.samples.push_back(src[f * frameFloats]);
            } else {
                pcm.samples.push_back(src[f * frameFloats + 0]);
                pcm.samples.push_back(src[f * frameFloats + (channels > 1 ? 1 : 0)]);
            }
        }
        decodedFrames += takeFrames;
        buffer->Unlock();
    }

    if (pcm.samples.empty()) return false;
    outPcm = std::move(pcm);
    return true;
}

} // namespace

std::wstring exeDirectory() {
    std::wstring path(32768, L'\0');
    DWORD n = GetModuleFileNameW(nullptr, &path[0], DWORD(path.size()));
    if (!n || n >= path.size()) return {};
    path.resize(n);
    auto pos = path.find_last_of(L"\\/");
    return pos == std::wstring::npos ? L"" : path.substr(0, pos);
}

std::wstring resolvePath(const std::wstring& path) {
    if (path.empty()) return {};
    if (path.size() >= 2 && (path[1] == L':' || (path[0] == L'\\' && path[1] == L'\\'))) {
        return path;
    }
    std::wstring dir = exeDirectory();
    if (dir.empty()) return path;
    return dir + L"\\" + path;
}

std::string utf8(const std::wstring& s) {
    if (s.empty()) return {};
    int n = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, s.data(), int(s.size()), nullptr, 0, nullptr, nullptr);
    if (!n) throw std::runtime_error("unicode");
    std::string r(n, '\0');
    WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, s.data(), int(s.size()), &r[0], n, nullptr, nullptr);
    return r;
}

std::wstring wide(const std::string& s) {
    if (s.empty()) return {};
    int n = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, s.data(), int(s.size()), nullptr, 0);
    if (!n) throw std::runtime_error("utf8");
    std::wstring r(n, L'\0');
    MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, s.data(), int(s.size()), &r[0], n);
    return r;
}

std::wstring formatTemplate(const std::wstring& tpl, const std::wstring& displayName,
                            const std::wstring& rawName, int index, int total,
                            int volumePercent, bool muted) {
    std::wstring out = tpl.empty() ? L"{name}" : tpl;
    auto replaceAll = [&](const std::wstring& key, const std::wstring& val) {
        size_t pos = 0;
        while ((pos = out.find(key, pos)) != std::wstring::npos) {
            out.replace(pos, key.size(), val);
            pos += val.size();
        }
    };
    replaceAll(L"{name}", displayName);
    replaceAll(L"{raw}", rawName);
    replaceAll(L"{index}", std::to_wstring(index));
    replaceAll(L"{total}", std::to_wstring(total));
    std::wstring volStr = muted ? L"静音" : (volumePercent >= 0 ? (std::to_wstring(volumePercent) + L"%") : L"--");
    replaceAll(L"{volume}", volStr);
    return out;
}

bool systemPrefersDark() {
    DWORD val = 1;
    DWORD sz = sizeof(val);
    if (RegGetValueW(HKEY_CURRENT_USER,
                     L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
                     L"AppsUseLightTheme", RRF_RT_REG_DWORD, nullptr, &val, &sz) == ERROR_SUCCESS) {
        return val == 0;
    }
    return false;
}

bool effectiveDarkTheme(ThemeMode mode) {
    if (mode == ThemeMode::Light) return false;
    if (mode == ThemeMode::Dark)  return true;
    return systemPrefersDark();
}

bool parseConfig(const std::string& text, Config& config) {
    try {
        if (text.size() > kMaxConfigBytes) return false;
        Json j = Parser(text).parse();
        if (j.type != Json::Object) return false;

        const Json* ver = findField(j, "version", Json::Number);
        if (!ver || (ver->string != "1" && ver->string != "2")) return false;

        Config c;
        const Json* devices = findField(j, "devices", Json::Array);
        if (!devices || devices->array.size() > 128) return false;

        std::set<std::wstring> ids;
        for (const auto& d : devices->array) {
            const Json* jid = findField(d, "id", Json::String);
            const Json* jname = findField(d, "name", Json::String);
            if (!jid || !jname) return false;
            DeviceEntry e;
            e.id = wide(jid->string);
            e.name = wide(jname->string);
            if (e.id.empty() || e.id.size() > 4096 || e.name.size() > 1024 ||
                e.id.find(L'\0') != std::wstring::npos || e.name.find(L'\0') != std::wstring::npos ||
                !ids.insert(e.id).second) {
                return false;
            }
            if (const Json* cid = findField(d, "container_id", Json::String)) {
                e.containerId = wide(cid->string);
                if (e.containerId.size() > 128 || e.containerId.find(L'\0') != std::wstring::npos) return false;
            }
            if (const Json* al = findField(d, "alias", Json::String)) {
                e.alias = wide(al->string);
                if (e.alias.size() > 256 || e.alias.find(L'\0') != std::wstring::npos) return false;
            }
            if (const Json* col = findField(d, "osd_color", Json::String)) {
                e.osdColor = wide(col->string);
                if (e.osdColor.size() > 32 || e.osdColor.find(L'\0') != std::wstring::npos) return false;
            }
            c.devices.push_back(std::move(e));
        }

        if (const Json* th = findField(j, "theme", Json::String)) {
            c.theme = strToTheme(th->string);
        }
        if (const Json* ma = findField(j, "mute_all_in_cycle", Json::Boolean)) {
            c.muteAllInCycle = ma->boolean;
        }

        if (const Json* snd = findField(j, "sound", Json::Object)) {
            if (const Json* en = findField(*snd, "enabled", Json::Boolean)) c.sound.enabled = en->boolean;
            if (const Json* pr = findField(*snd, "preset", Json::String)) c.sound.preset = strToPreset(pr->string);
            if (const Json* cp = findField(*snd, "custom_path", Json::String)) c.sound.customPath = wide(cp->string);
            c.sound.volumePercent = parseIntField(*snd, "volume_percent", 100, 10, 200);
            c.sound.maxDurationMs = parseIntField(*snd, "max_duration_ms", 500, 0, 2000);
            c.sound.wakeDelayMs = parseIntField(*snd, "wake_delay_ms", 40, 0, 400);
        } else if (const Json* beep = findField(j, "beep", Json::Object)) {
            // Backward compatibility with v1 config.json
            if (const Json* en = findField(*beep, "enabled", Json::Boolean)) c.sound.enabled = en->boolean;
        }

        if (const Json* ntf = findField(j, "notify", Json::Object)) {
            if (const Json* m = findField(*ntf, "mode", Json::String)) c.notify.mode = strToNotifyMode(m->string);
            if (const Json* mon = findField(*ntf, "monitor_target", Json::String)) {
                if (!mon->string.empty()) c.notify.monitorTarget = wide(mon->string);
            }
            if (const Json* pos = findField(*ntf, "position", Json::String)) c.notify.position = strToPos(pos->string);
            c.notify.customX = parseIntField(*ntf, "custom_x", 500, 0, 1000);
            c.notify.customY = parseIntField(*ntf, "custom_y", 500, 0, 1000);
            c.notify.durationMs = parseIntField(*ntf, "duration_ms", 1600, 600, 4000);
            if (const Json* t = findField(*ntf, "title", Json::String)) c.notify.title = wide(t->string);
            if (const Json* b = findField(*ntf, "body_template", Json::String)) c.notify.bodyTemplate = wide(b->string);
        }

        config = std::move(c);
        return true;
    } catch (...) {
        return false;
    }
}

std::string serializeConfig(const Config& c) {
    std::string s = "{\n  \"version\": 2,\n";
    s += "  \"theme\": \"" + themeToStr(c.theme) + "\",\n";
    s += "  \"mute_all_in_cycle\": " + std::string(c.muteAllInCycle ? "true" : "false") + ",\n";
    s += "  \"devices\": [";
    for (size_t i = 0; i < c.devices.size(); ++i) {
        const auto& e = c.devices[i];
        s += (i ? ",\n" : "\n");
        s += "    {\"id\": " + quote(e.id) +
             ", \"name\": " + quote(e.name) +
             ", \"container_id\": " + quote(e.containerId) +
             ", \"alias\": " + quote(e.alias) +
             ", \"osd_color\": " + quote(e.osdColor) + "}";
    }
    s += "\n  ],\n";
    s += "  \"sound\": {\n";
    s += "    \"enabled\": " + std::string(c.sound.enabled ? "true" : "false") + ",\n";
    s += "    \"preset\": \"" + presetToStr(c.sound.preset) + "\",\n";
    s += "    \"custom_path\": " + quote(c.sound.customPath) + ",\n";
    s += "    \"volume_percent\": " + std::to_string(c.sound.volumePercent) + ",\n";
    s += "    \"max_duration_ms\": " + std::to_string(c.sound.maxDurationMs) + ",\n";
    s += "    \"wake_delay_ms\": " + std::to_string(c.sound.wakeDelayMs) + "\n";
    s += "  },\n";
    s += "  \"notify\": {\n";
    s += "    \"mode\": \"" + notifyModeToStr(c.notify.mode) + "\",\n";
    s += "    \"monitor_target\": " + quote(c.notify.monitorTarget) + ",\n";
    s += "    \"position\": \"" + posToStr(c.notify.position) + "\",\n";
    s += "    \"custom_x\": " + std::to_string(c.notify.customX) + ",\n";
    s += "    \"custom_y\": " + std::to_string(c.notify.customY) + ",\n";
    s += "    \"duration_ms\": " + std::to_string(c.notify.durationMs) + ",\n";
    s += "    \"title\": " + quote(c.notify.title) + ",\n";
    s += "    \"body_template\": " + quote(c.notify.bodyTemplate) + "\n";
    s += "  }\n}\n";
    return s;
}

bool readBytes(const std::wstring& path, std::vector<uint8_t>& out, size_t limit) {
    Handle f(CreateFileW(path.c_str(), GENERIC_READ,
                         FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                         nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr));
    if (!f) return false;
    LARGE_INTEGER size{};
    if (!GetFileSizeEx(f.get(), &size) || size.QuadPart < 0 || uint64_t(size.QuadPart) > limit) return false;
    out.resize(size_t(size.QuadPart));
    DWORD done = 0;
    return out.empty() || (ReadFile(f.get(), out.data(), DWORD(out.size()), &done, nullptr) && done == out.size());
}

bool loadConfig(const std::wstring& path, Config& config) {
    std::vector<uint8_t> bytes;
    if (!readBytes(path, bytes, kMaxConfigBytes)) return false;
    return parseConfig(std::string(bytes.begin(), bytes.end()), config);
}

bool saveConfig(const std::wstring& path, const Config& c) {
    std::string text;
    try {
        text = serializeConfig(c);
        Config check;
        if (!parseConfig(text, check)) return false;
    } catch (...) {
        return false;
    }
    std::wstring temp = path + L".tmp." + std::to_wstring(GetCurrentProcessId());
    bool ok = false;
    {
        Handle f(CreateFileW(temp.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr));
        if (!f) return false;
        DWORD written = 0;
        ok = WriteFile(f.get(), text.data(), DWORD(text.size()), &written, nullptr) &&
             written == text.size() && FlushFileBuffers(f.get());
    }
    if (ok) ok = MoveFileExW(temp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) != FALSE;
    if (!ok) DeleteFileW(temp.c_str());
    return ok;
}

unsigned Pcm::durationMs() const {
    return rate && channels ? unsigned((uint64_t(samples.size() / channels) * 1000 + rate - 1) / rate) : 0;
}

bool parseWav(const std::vector<uint8_t>& b, Pcm& pcm) {
    if (b.size() < 44 || b.size() > kMaxAudioFileBytes) return false;
    if (std::memcmp(b.data(), "RIFF", 4) != 0 || std::memcmp(b.data() + 8, "WAVE", 4) != 0) return false;
    size_t riffEnd = std::min<size_t>(b.size(), size_t(u32(b.data() + 4)) + 8);
    if (riffEnd < 44) return false;

    const uint8_t* fmt = nullptr;
    const uint8_t* data = nullptr;
    size_t fmtSize = 0, dataSize = 0;

    for (size_t p = 12; p + 8 <= riffEnd;) {
        size_t n = u32(b.data() + p + 4);
        size_t start = p + 8;
        if (n > riffEnd - start) n = riffEnd - start;
        if (std::memcmp(b.data() + p, "fmt ", 4) == 0 && !fmt) { fmt = b.data() + start; fmtSize = n; }
        else if (std::memcmp(b.data() + p, "data", 4) == 0 && !data) { data = b.data() + start; dataSize = n; }
        size_t step = n + (n & 1);
        if (step > riffEnd - start) break;
        p = start + step;
    }
    if (!fmt || fmtSize < 16 || !data || !dataSize) return false;

    unsigned tag = u16(fmt);
    unsigned channels = u16(fmt + 2);
    unsigned rate = u32(fmt + 4);
    unsigned align = u16(fmt + 12);
    unsigned bits = u16(fmt + 14);

    if (tag == 0xFFFE) {
        static const uint8_t pcmGuid[16] = {1,0,0,0,0,0,16,0,128,0,0,170,0,56,155,113};
        static const uint8_t fltGuid[16] = {3,0,0,0,0,0,16,0,128,0,0,170,0,56,155,113};
        if (fmtSize < 40 || u16(fmt + 16) < 22) return false;
        if (std::memcmp(fmt + 24, pcmGuid, 16) == 0) tag = 1;
        else if (std::memcmp(fmt + 24, fltGuid, 16) == 0) tag = 3;
        else return false;
    }

    bool isFloat = (tag == 3);
    if (tag != 1 && !isFloat) return false;
    if (channels < 1 || channels > 2 || rate < 8000 || rate > 192000) return false;
    if (isFloat && bits != 32) return false;
    if (!isFloat && bits != 8 && bits != 16 && bits != 24 && bits != 32) return false;
    if (align != channels * (bits / 8) || align == 0) return false;

    size_t totalFrames = dataSize / align;
    size_t maxFrames = size_t(uint64_t(rate) * kMaxDecodedMs / 1000);
    size_t frames = std::min(totalFrames, maxFrames);
    if (frames == 0) return false;

    Pcm r;
    r.rate = rate;
    r.channels = uint16_t(channels);
    r.samples.resize(frames * channels);

    for (size_t i = 0; i < r.samples.size(); ++i) {
        const uint8_t* p = data + i * (bits / 8);
        float v = 0.0f;
        if (isFloat) {
            std::memcpy(&v, p, 4);
            if (!std::isfinite(v)) v = 0.0f;
        } else if (bits == 8) {
            v = float((int(p[0]) - 128) / 128.0);
        } else if (bits == 16) {
            v = float(int16_t(u16(p)) / 32768.0);
        } else if (bits == 24) {
            int32_t n = int32_t(p[0] | (unsigned(p[1]) << 8) | (unsigned(p[2]) << 16));
            if (n & 0x800000) n |= int32_t(0xFF000000);
            v = float(n / 8388608.0);
        } else {
            v = float(int32_t(u32(p)) / 2147483648.0);
        }
        r.samples[i] = std::max(-1.0f, std::min(1.0f, v));
    }
    pcm = std::move(r);
    return true;
}

bool loadAudioFile(const std::wstring& path, Pcm& pcm, std::wstring* errorOut) {
    std::wstring full = resolvePath(path);
    if (full.empty()) {
        if (errorOut) *errorOut = L"未指定音频文件路径";
        return false;
    }
    DWORD attr = GetFileAttributesW(full.c_str());
    if (attr == INVALID_FILE_ATTRIBUTES || (attr & FILE_ATTRIBUTE_DIRECTORY)) {
        if (errorOut) *errorOut = L"找不到音频文件：" + full;
        return false;
    }

    // Fast path: native PCM / IEEE-Float WAV parser (zero Media Foundation overhead)
    std::vector<uint8_t> bytes;
    if (readBytes(full, bytes, kMaxAudioFileBytes) && parseWav(bytes, pcm)) {
        return true;
    }

    // Universal path: Windows Media Foundation (MP3, M4A, WMA, FLAC, compressed WAV)
    if (decodeWithMediaFoundation(full, pcm)) {
        return true;
    }

    if (errorOut) *errorOut = L"无法解码该音频文件（支持 WAV / 浮点 WAV / MP3 / M4A / FLAC）";
    return false;
}

Pcm generatePresetTone(TonePreset preset) {
    constexpr uint32_t rate = 48000;
    Pcm pcm;
    pcm.rate = rate;
    pcm.channels = 1;

    auto addNote = [&](double startSec, double durSec, double freq, double amp,
                       double attackSec, double decayTau, double overtoneRatio, double overtoneAmp) {
        size_t s0 = size_t(startSec * rate);
        size_t len = size_t(durSec * rate);
        if (pcm.samples.size() < s0 + len) pcm.samples.resize(s0 + len, 0.0f);
        for (size_t i = 0; i < len; ++i) {
            double t = double(i) / rate;
            double env = 1.0;
            if (attackSec > 0.0 && t < attackSec) {
                env = 0.5 * (1.0 - std::cos(kPi * t / attackSec));
            }
            env *= std::exp(-t / decayTau);
            double tail = durSec - t;
            if (tail < 0.012) {
                env *= 0.5 * (1.0 - std::cos(kPi * std::max(0.0, tail) / 0.012));
            }
            double wave = std::sin(2.0 * kPi * freq * t) +
                          overtoneAmp * std::sin(2.0 * kPi * freq * overtoneRatio * t);
            pcm.samples[s0 + i] += float(amp * env * wave);
        }
    };

    switch (preset) {
    case TonePreset::MinimalClick:
        // Ultra-snappy ~100ms crisp UI pop/click with sparkling transient
        addNote(0.000, 0.040, 1046.5, 0.24, 0.001, 0.011, 2.0, 0.25);
        addNote(0.018, 0.082, 1567.98, 0.22, 0.0015, 0.022, 2.0, 0.15);
        break;
    case TonePreset::GamingPulse:
        // Tight, punchy ~150ms dual-pulse esports confirmation
        addNote(0.000, 0.070, 659.25, 0.25, 0.0015, 0.022, 2.0, 0.22);
        addNote(0.052, 0.098, 987.77, 0.28, 0.0015, 0.032, 2.0, 0.18);
        break;
    case TonePreset::SoftChime:
        // Warm, calm ~230ms marimba-like ping
        addNote(0.000, 0.230, 587.33, 0.24, 0.004, 0.070, 2.0, 0.12);
        addNote(0.015, 0.210, 880.00, 0.14, 0.006, 0.065, 2.0, 0.08);
        break;
    case TonePreset::CrispDouble:
    default:
        // Signature ~185ms crisp ascending double-chime (A5 -> E6), bright & decisive
        addNote(0.000, 0.095, 880.00, 0.23, 0.002, 0.030, 2.0, 0.18);
        addNote(0.062, 0.125, 1318.51, 0.26, 0.002, 0.042, 2.0, 0.15);
        break;
    }

    for (float& s : pcm.samples) {
        s = std::max(-0.95f, std::min(0.95f, s));
    }
    return pcm;
}

Pcm generateMuteTone(bool muted) {
    constexpr uint32_t rate = 48000;
    Pcm pcm;
    pcm.rate = rate;
    pcm.channels = 1;

    auto addNote = [&](double startSec, double durSec, double freq, double amp, double decayTau) {
        size_t s0 = size_t(startSec * rate);
        size_t len = size_t(durSec * rate);
        if (pcm.samples.size() < s0 + len) pcm.samples.resize(s0 + len, 0.0f);
        for (size_t i = 0; i < len; ++i) {
            double t = double(i) / rate;
            double env = (t < 0.002) ? 0.5 * (1.0 - std::cos(kPi * t / 0.002)) : 1.0;
            env *= std::exp(-t / decayTau);
            double tail = durSec - t;
            if (tail < 0.010) env *= 0.5 * (1.0 - std::cos(kPi * std::max(0.0, tail) / 0.010));
            double wave = std::sin(2.0 * kPi * freq * t) + 0.16 * std::sin(4.0 * kPi * freq * t);
            pcm.samples[s0 + i] += float(amp * env * wave);
        }
    };

    if (muted) {
        // Distinct descending 2-note chime (E5 -> A4): unmistakably "Mic OFF / Muted"
        addNote(0.000, 0.080, 659.25, 0.24, 0.028);
        addNote(0.058, 0.115, 440.00, 0.26, 0.040);
    } else {
        // Distinct ascending 2-note chime (D5 -> A5): unmistakably "Mic ON / Live"
        addNote(0.000, 0.078, 587.33, 0.23, 0.026);
        addNote(0.055, 0.115, 880.00, 0.27, 0.038);
    }

    for (float& s : pcm.samples) s = std::max(-0.95f, std::min(0.95f, s));
    return pcm;
}

Pcm preparePlaybackPcm(const Pcm& source, int volumePercent, int maxDurationMs, int wakeDelayMs) {
    if (source.samples.empty() || !source.rate || !source.channels) return {};

    const int vol = std::max(10, std::min(200, volumePercent));
    const double gain = double(vol) / 100.0;
    const int wake = std::max(0, std::min(400, wakeDelayMs));

    const size_t srcFrames = source.samples.size() / source.channels;
    size_t keepFrames = srcFrames;
    bool truncated = false;
    if (maxDurationMs > 0) {
        size_t capFrames = size_t(uint64_t(source.rate) * unsigned(maxDurationMs) / 1000);
        if (capFrames > 0 && capFrames < keepFrames) {
            keepFrames = capFrames;
            truncated = true;
        }
    }

    const size_t wakeFrames = size_t(uint64_t(source.rate) * unsigned(wake) / 1000);
    const size_t fadeOutFrames = truncated ? std::min<size_t>(keepFrames / 3, size_t(source.rate * 25 / 1000)) : 0;

    Pcm out;
    out.rate = source.rate;
    out.channels = source.channels;
    out.samples.assign((wakeFrames + keepFrames) * out.channels, 0.0f);

    for (size_t f = 0; f < keepFrames; ++f) {
        double env = 1.0;
        if (fadeOutFrames > 0 && f >= keepFrames - fadeOutFrames) {
            double u = double(keepFrames - 1 - f) / double(fadeOutFrames);
            env = 0.5 * (1.0 - std::cos(kPi * std::max(0.0, u)));
        }
        for (uint16_t ch = 0; ch < out.channels; ++ch) {
            double v = double(source.samples[f * out.channels + ch]) * gain * env;
            // Soft limiter so 200% boost stays clean without harsh digital clipping
            if (std::abs(v) > 0.90) {
                double sign = v < 0 ? -1.0 : 1.0;
                v = sign * (0.90 + 0.095 * std::tanh((std::abs(v) - 0.90) / 0.10));
            }
            out.samples[(wakeFrames + f) * out.channels + ch] = float(std::max(-0.995, std::min(0.995, v)));
        }
    }
    return out;
}

bool loadConfiguredTone(const SoundConfig& sound, Pcm& outPcm, std::wstring* errorOut) {
    Pcm raw;
    if (sound.preset == TonePreset::CustomFile && !sound.customPath.empty()) {
        if (!loadAudioFile(sound.customPath, raw, errorOut)) {
            // Fall back to CrispDouble so user still gets feedback if custom file moved
            raw = generatePresetTone(TonePreset::CrispDouble);
            outPcm = preparePlaybackPcm(raw, sound.volumePercent, sound.maxDurationMs, sound.wakeDelayMs);
            return false;
        }
    } else {
        TonePreset p = (sound.preset == TonePreset::CustomFile) ? TonePreset::CrispDouble : sound.preset;
        raw = generatePresetTone(p);
    }
    outPcm = preparePlaybackPcm(raw, sound.volumePercent, sound.maxDurationMs, sound.wakeDelayMs);
    return !outPcm.samples.empty();
}

bool RunOwner::attach(const wchar_t* name, LONG64 token) {
    detach();
    mapping = CreateFileMappingW(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0, DWORD(sizeof(LONG64)), name);
    if (!mapping) return false;
    view = MapViewOfFile(mapping, FILE_MAP_ALL_ACCESS, 0, 0, sizeof(LONG64));
    if (!view) { CloseHandle(mapping); mapping = nullptr; return false; }
    slot = static_cast<volatile LONG64*>(view);
    self = token;
    InterlockedExchange64(const_cast<LONG64*>(slot), self);
    return true;
}

void RunOwner::detach() {
    if (slot) {
        InterlockedCompareExchange64(const_cast<LONG64*>(slot), 0, self);
        slot = nullptr;
    }
    if (view) { UnmapViewOfFile(view); view = nullptr; }
    if (mapping) { CloseHandle(mapping); mapping = nullptr; }
}

bool RunOwner::superseded(void* raw) {
    auto* owner = static_cast<RunOwner*>(raw);
    return owner && owner->slot && InterlockedCompareExchange64(const_cast<LONG64*>(owner->slot), 0, 0) != owner->self;
}

} // namespace sds
