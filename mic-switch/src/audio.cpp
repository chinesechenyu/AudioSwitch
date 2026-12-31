#include "core.h"
#include <audioclient.h>
#include <endpointvolume.h>
#include <mmreg.h>
#include <algorithm>
#include <cmath>
#include <cstring>

namespace sds {

struct Policy : IUnknown {
    virtual HRESULT STDMETHODCALLTYPE GetMixFormat(LPCWSTR, WAVEFORMATEX**) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetDeviceFormat(LPCWSTR, BOOL, WAVEFORMATEX**) = 0;
    virtual HRESULT STDMETHODCALLTYPE ResetDeviceFormat(LPCWSTR) = 0;
    virtual HRESULT STDMETHODCALLTYPE SetDeviceFormat(LPCWSTR, WAVEFORMATEX*, WAVEFORMATEX*) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetProcessingPeriod(LPCWSTR, BOOL, REFERENCE_TIME*, REFERENCE_TIME*) = 0;
    virtual HRESULT STDMETHODCALLTYPE SetProcessingPeriod(LPCWSTR, REFERENCE_TIME*) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetShareMode(LPCWSTR, void*) = 0;
    virtual HRESULT STDMETHODCALLTYPE SetShareMode(LPCWSTR, void*) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetPropertyValue(LPCWSTR, const PROPERTYKEY&, PROPVARIANT*) = 0;
    virtual HRESULT STDMETHODCALLTYPE SetPropertyValue(LPCWSTR, const PROPERTYKEY&, PROPVARIANT*) = 0;
    virtual HRESULT STDMETHODCALLTYPE SetDefaultEndpoint(LPCWSTR, ERole) = 0;
    virtual HRESULT STDMETHODCALLTYPE SetEndpointVisibility(LPCWSTR, BOOL) = 0;
};

namespace {

const GUID policyClass = {0x870af99c, 0x171d, 0x4f9e, {0xaf, 0x0d, 0xe6, 0x3d, 0xf4, 0x0c, 0x2b, 0xc9}};
const GUID policyVistaClass = {0x294935ce, 0xf637, 0x4e7c, {0xa4, 0x1b, 0xab, 0x25, 0x54, 0x60, 0xb8, 0x62}};
const GUID policyIds[] = {
    {0xf8679f50, 0x850a, 0x41cf, {0x9c, 0x72, 0x43, 0x0f, 0x29, 0x02, 0x90, 0xc8}},
    {0x6be54be8, 0xa068, 0x4875, {0xa4, 0x9d, 0x0c, 0x29, 0x66, 0x47, 0x3b, 0x11}},
    {0xca286fc3, 0x91fd, 0x42c3, {0x8e, 0x9b, 0xca, 0xaf, 0xa6, 0x62, 0x42, 0xe3}},
    {0x568b9108, 0x44bf, 0x40b4, {0x90, 0x06, 0x86, 0xaf, 0xe5, 0xb5, 0xa6, 0x20}}
};
const PROPERTYKEY containerKey = {{0x8c7ed206, 0x3f8a, 0x4827, {0xb3, 0xab, 0xae, 0x9e, 0x1f, 0xae, 0xfc, 0x6c}}, 2};
const PROPERTYKEY friendlyNameKey = {{0xa45c254e, 0xdf1c, 0x4efd, {0x80, 0x20, 0x67, 0xd1, 0x46, 0xa8, 0x50, 0xe0}}, 14};

std::wstring property(IPropertyStore* store, const PROPERTYKEY& key) {
    PROPVARIANT v{};
    std::wstring s;
    if (SUCCEEDED(store->GetValue(key, &v))) {
        if (v.vt == VT_LPWSTR && v.pwszVal) s = v.pwszVal;
        else if (v.vt == VT_CLSID && v.puuid) {
            wchar_t guid[40]{};
            StringFromGUID2(*v.puuid, guid, 40);
            s = guid;
        }
    }
    PropVariantClear(&v);
    return s;
}

struct Format {
    unsigned rate = 0, channels = 0, bits = 0, validBits = 0, block = 0;
    bool floating = false;
};

bool outputFormat(WAVEFORMATEX* w, Format& f) {
    unsigned tag = w->wFormatTag;
    f.rate = w->nSamplesPerSec;
    f.channels = w->nChannels;
    f.bits = w->wBitsPerSample;
    f.validBits = f.bits;
    f.block = w->nBlockAlign;
    if (tag == WAVE_FORMAT_EXTENSIBLE) {
        if (w->cbSize < 22) return false;
        auto* e = reinterpret_cast<WAVEFORMATEXTENSIBLE*>(w);
        const GUID pcm = {1, 0, 0x10, {0x80, 0, 0, 0xaa, 0, 0x38, 0x9b, 0x71}};
        const GUID flt = {3, 0, 0x10, {0x80, 0, 0, 0xaa, 0, 0x38, 0x9b, 0x71}};
        if (IsEqualGUID(e->SubFormat, pcm)) tag = WAVE_FORMAT_PCM;
        else if (IsEqualGUID(e->SubFormat, flt)) tag = WAVE_FORMAT_IEEE_FLOAT;
        else return false;
        f.validBits = e->Samples.wValidBitsPerSample;
    }
    f.floating = (tag == WAVE_FORMAT_IEEE_FLOAT);
    if (tag != WAVE_FORMAT_PCM && !f.floating) return false;
    return f.rate >= 8000 && f.rate <= 384000 && f.channels >= 1 && f.channels <= 32 &&
           f.validBits > 0 && f.validBits <= f.bits && f.block == f.channels * f.bits / 8 &&
           (f.floating ? f.bits == 32 : (f.bits == 8 || f.bits == 16 || f.bits == 24 || f.bits == 32));
}

class Shaper {
public:
    static constexpr int Taps = 64, Half = Taps / 2, Phases = 1024;
    Shaper(const Pcm& pcm, const Format& target) : pcm_(pcm) {
        channels_ = pcm.channels ? pcm.channels : 1;
        frames_ = pcm.samples.size() / channels_;
        ratio_ = double(pcm.rate) / double(target.rate);
        bypass_ = (pcm.rate == target.rate);
        if (bypass_ || !frames_ || !target.rate) return;
        double cutoff = std::min(1.0, double(target.rate) / double(pcm.rate)) * 0.94;
        double norm = besselI0(kBeta);
        table_.resize(size_t(Phases) * Taps);
        for (int ph = 0; ph < Phases; ++ph) {
            double frac = double(ph) / Phases;
            double taps[Taps];
            double sum = 0.0;
            for (int k = 0; k < Taps; ++k) {
                double t = double(k - Half + 1) - frac;
                double sinc = (t == 0.0) ? cutoff : std::sin(kPi * cutoff * t) / (kPi * t);
                double r = t / Half;
                taps[k] = sinc * besselI0(kBeta * std::sqrt(std::max(0.0, 1.0 - r * r))) / norm;
                sum += taps[k];
            }
            for (int k = 0; k < Taps; ++k) {
                table_[size_t(ph) * Taps + k] = float(taps[k] / sum);
            }
        }
    }

    void render(BYTE* out, unsigned count, size_t offset, const Format& target) const {
        for (unsigned i = 0; i < count; ++i) {
            double position = double(offset + i) * ratio_;
            float left = at(position, 0);
            float right = channels_ > 1 ? at(position, 1) : left;
            for (unsigned ch = 0; ch < target.channels; ++ch) {
                float v = (target.channels == 1) ? (left + right) * 0.5f : (ch == 0 ? left : (ch == 1 ? right : 0.0f));
                v = std::max(-1.0f, std::min(0.999999f, v));
                BYTE* p = out + i * target.block + ch * (target.bits / 8);
                if (target.floating) {
                    std::memcpy(p, &v, 4);
                } else if (target.bits == 8) {
                    *p = uint8_t(std::max(0, std::min(255, int(v * 127 + 128))));
                } else {
                    int64_t n = int64_t(double(v) * double((uint64_t(1) << (target.validBits - 1)) - 1));
                    n *= int64_t(uint64_t(1) << (target.bits - target.validBits));
                    uint32_t u = uint32_t(n);
                    for (unsigned k = 0; k < target.bits / 8; ++k) p[k] = uint8_t(u >> (8 * k));
                }
            }
        }
    }

private:
    static constexpr double kPi = 3.14159265358979323846;
    static constexpr double kBeta = 8.6;
    static double besselI0(double x) {
        double sum = 1.0, term = 1.0, y = x * x * 0.25;
        for (int k = 1; k < 64; ++k) {
            term *= y / double(k * k);
            sum += term;
            if (term < 1e-15 * sum) break;
        }
        return sum;
    }
    float at(double position, unsigned channel) const {
        if (bypass_) {
            size_t i = size_t(position + 0.5);
            if (i >= frames_) i = frames_ - 1;
            return pcm_.samples[i * channels_ + channel];
        }
        double base = std::floor(position), frac = position - base;
        int ph = int(frac * Phases + 0.5);
        if (ph >= Phases) ph -= Phases;
        const float* h = &table_[size_t(ph) * Taps];
        long long i0 = static_cast<long long>(base), last = static_cast<long long>(frames_) - 1;
        float acc = 0.0f;
        for (int k = 0; k < Taps; ++k) {
            long long j = i0 + (k - Half + 1);
            if (j < 0) j = 0;
            else if (j > last) j = last;
            acc += pcm_.samples[size_t(j) * channels_ + channel] * h[k];
        }
        return acc;
    }

    const Pcm& pcm_;
    std::vector<float> table_;
    size_t frames_ = 0;
    unsigned channels_ = 1;
    double ratio_ = 1.0;
    bool bypass_ = true;
};

} // namespace

HRESULT enumerateCapture(ComPtr<IMMDeviceEnumerator>& enumerator, std::vector<Endpoint>& devices) {
    devices.clear();
    HRESULT hr = CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_INPROC_SERVER,
                                  __uuidof(IMMDeviceEnumerator), reinterpret_cast<void**>(enumerator.put()));
    if (FAILED(hr)) return hr;
    ComPtr<IMMDeviceCollection> collection;
    hr = enumerator->EnumAudioEndpoints(eCapture, DEVICE_STATE_ACTIVE, collection.put());
    if (FAILED(hr)) return hr;
    UINT count = 0;
    if (FAILED(hr = collection->GetCount(&count))) return hr;
    for (UINT i = 0; i < count; ++i) {
        Endpoint e;
        if (FAILED(collection->Item(i, e.device.put()))) continue;
        DWORD state = 0;
        if (FAILED(e.device->GetState(&state)) || state != DEVICE_STATE_ACTIVE) continue;
        LPWSTR id = nullptr;
        if (FAILED(e.device->GetId(&id)) || !id) continue;
        e.id = id;
        CoTaskMemFree(id);
        ComPtr<IPropertyStore> store;
        if (SUCCEEDED(e.device->OpenPropertyStore(STGM_READ, store.put()))) {
            e.name = property(store.get(), friendlyNameKey);
            e.containerId = property(store.get(), containerKey);
        }
        if (e.containerId == L"{00000000-0000-0000-0000-000000000000}" ||
            e.containerId == L"{00000000-0000-0000-FFFF-FFFFFFFFFFFF}") {
            e.containerId.clear();
        }
        if (e.name.empty()) e.name = e.id;
        devices.push_back(std::move(e));
    }
    return S_OK;
}

std::wstring defaultCaptureId(IMMDeviceEnumerator* enumerator, ERole role) {
    ComPtr<IMMDevice> d;
    if (!enumerator || FAILED(enumerator->GetDefaultAudioEndpoint(eCapture, role, d.put()))) return {};
    LPWSTR id = nullptr;
    if (FAILED(d->GetId(&id)) || !id) return {};
    std::wstring s = id;
    CoTaskMemFree(id);
    return s;
}

HRESULT defaultRenderDevice(IMMDeviceEnumerator* enumerator, ComPtr<IMMDevice>& outDevice) {
    if (!enumerator) return E_INVALIDARG;
    return enumerator->GetDefaultAudioEndpoint(eRender, eMultimedia, outDevice.put());
}

HRESULT setDefaultCapture(IMMDeviceEnumerator* enumerator, const std::wstring& id, std::wstring* method) {
    const std::wstring ids[3] = {id, id, id};
    return setDefaultCaptureRoles(enumerator, ids, method);
}

HRESULT setDefaultCaptureRoles(IMMDeviceEnumerator* enumerator, const std::wstring* ids, std::wstring* method) {
    const ERole roles[] = {eConsole, eCommunications, eMultimedia};
    std::wstring old[3];
    for (int i = 0; i < 3; ++i) old[i] = defaultCaptureId(enumerator, roles[i]);
    HRESULT last = E_NOINTERFACE;
    for (int variant = 0; variant < 4; ++variant) {
        ComPtr<Policy> policy;
        last = CoCreateInstance(variant == 3 ? policyVistaClass : policyClass, nullptr, CLSCTX_ALL,
                                policyIds[variant], reinterpret_cast<void**>(policy.put()));
        if (FAILED(last)) continue;
        int changed = 0;
        for (; changed < 3; ++changed) {
            last = ids[roles[changed]].empty()
                       ? E_INVALIDARG
                       : policy->SetDefaultEndpoint(ids[roles[changed]].c_str(), roles[changed]);
            if (FAILED(last)) break;
        }
        if (changed == 3) {
            if (method) {
                *method = variant == 0 ? L"IPolicyConfig"
                                       : (variant == 3 ? L"IPolicyConfigVista" : L"IPolicyConfigLegacy");
            }
            return S_OK;
        }
        for (int i = changed - 1; i >= 0; --i) {
            if (!old[i].empty()) policy->SetDefaultEndpoint(old[i].c_str(), roles[i]);
        }
    }
    return last;
}

bool endpointMuted(IMMDevice* endpoint) {
    ComPtr<IAudioEndpointVolume> volume;
    BOOL muted = FALSE;
    return endpoint &&
           SUCCEEDED(endpoint->Activate(__uuidof(IAudioEndpointVolume), CLSCTX_INPROC_SERVER, nullptr,
                                        reinterpret_cast<void**>(volume.put()))) &&
           SUCCEEDED(volume->GetMute(&muted)) && muted;
}

HRESULT setEndpointMuted(IMMDevice* endpoint, bool muted) {
    if (!endpoint) return E_INVALIDARG;
    ComPtr<IAudioEndpointVolume> volume;
    HRESULT hr = endpoint->Activate(__uuidof(IAudioEndpointVolume), CLSCTX_INPROC_SERVER, nullptr,
                                    reinterpret_cast<void**>(volume.put()));
    if (FAILED(hr)) return hr;
    return volume->SetMute(muted ? TRUE : FALSE, nullptr);
}

int endpointVolumePercent(IMMDevice* endpoint) {
    ComPtr<IAudioEndpointVolume> volume;
    float scalar = 0.0f;
    if (!endpoint ||
        FAILED(endpoint->Activate(__uuidof(IAudioEndpointVolume), CLSCTX_INPROC_SERVER, nullptr,
                                  reinterpret_cast<void**>(volume.put()))) ||
        FAILED(volume->GetMasterVolumeLevelScalar(&scalar))) {
        return -1;
    }
    return std::max(0, std::min(100, int(std::round(scalar * 100.0f))));
}

HRESULT playPcm(IMMDevice* endpoint, const Pcm& pcm, ULONGLONG deadline, CancelFn cancelled, void* cancelContext) {
    if (GetTickCount64() >= deadline) return S_OK;
    if (!endpoint || pcm.samples.empty() || !pcm.rate || !pcm.channels) return E_INVALIDARG;

    ComPtr<IAudioClient> client;
    HRESULT hr = endpoint->Activate(__uuidof(IAudioClient), CLSCTX_INPROC_SERVER, nullptr,
                                    reinterpret_cast<void**>(client.put()));
    if (FAILED(hr)) return hr;

    WAVEFORMATEX* mix = nullptr;
    if (FAILED(hr = client->GetMixFormat(&mix))) return hr;
    Format f;
    bool supported = outputFormat(mix, f);

    constexpr REFERENCE_TIME kBufferDuration = 1600000; // 160 ms shared-mode buffer
    hr = supported ? client->Initialize(AUDCLNT_SHAREMODE_SHARED,
                                        0x00080000 /* NOPERSIST */,
                                        kBufferDuration, 0, mix, nullptr)
                   : AUDCLNT_E_UNSUPPORTED_FORMAT;
    CoTaskMemFree(mix);
    if (FAILED(hr)) return hr;

    ComPtr<IAudioRenderClient> renderer;
    if (FAILED(hr = client->GetService(__uuidof(IAudioRenderClient), reinterpret_cast<void**>(renderer.put())))) {
        return hr;
    }

    UINT capacity = 0;
    if (FAILED(hr = client->GetBufferSize(&capacity))) return hr;
    size_t total = (pcm.samples.size() / pcm.channels * uint64_t(f.rate) + pcm.rate - 1) / pcm.rate;
    size_t submitted = 0;
    Shaper shaper(pcm, f);

    UINT initWrite = UINT(std::min(size_t(capacity), total));
    if (initWrite) {
        BYTE* out = nullptr;
        if (FAILED(hr = renderer->GetBuffer(initWrite, &out))) return hr;
        shaper.render(out, initWrite, submitted, f);
        if (FAILED(hr = renderer->ReleaseBuffer(initWrite, 0))) return hr;
        submitted += initWrite;
    }

    if (FAILED(hr = client->Start())) return hr;

    while (GetTickCount64() < deadline) {
        if (cancelled && cancelled(cancelContext)) { hr = S_OK; break; }
        UINT padding = 0;
        if (FAILED(hr = client->GetCurrentPadding(&padding))) break;
        if (submitted == total && padding == 0) { hr = S_OK; break; }
        if (padding > capacity) { hr = E_FAIL; break; }
        UINT n = UINT(std::min(size_t(capacity - padding), total - submitted));
        if (n) {
            BYTE* out = nullptr;
            if (FAILED(hr = renderer->GetBuffer(n, &out))) break;
            shaper.render(out, n, submitted, f);
            if (FAILED(hr = renderer->ReleaseBuffer(n, 0))) break;
            submitted += n;
        }
        ULONGLONG now = GetTickCount64();
        if (now >= deadline) break;
        Sleep(DWORD(std::min<ULONGLONG>(15, deadline - now)));
    }
    client->Stop();
    return hr;
}

} // namespace sds
