#include "core.h"
#include <algorithm>
#include <cstring>
#include <map>

namespace sds {

namespace {

std::map<std::wstring, std::wstring> queryDisplayFriendlyNames() {
    std::map<std::wstring, std::wstring> result;
    UINT32 pathCount = 0, modeCount = 0;
    if (GetDisplayConfigBufferSizes(QDC_ONLY_ACTIVE_PATHS, &pathCount, &modeCount) != ERROR_SUCCESS || !pathCount) {
        return result;
    }
    std::vector<DISPLAYCONFIG_PATH_INFO> paths(pathCount);
    std::vector<DISPLAYCONFIG_MODE_INFO> modes(modeCount);
    if (QueryDisplayConfig(QDC_ONLY_ACTIVE_PATHS, &pathCount, paths.data(), &modeCount, modes.data(), nullptr) != ERROR_SUCCESS) {
        return result;
    }
    for (UINT32 i = 0; i < pathCount; ++i) {
        DISPLAYCONFIG_SOURCE_DEVICE_NAME src{};
        src.header.type = DISPLAYCONFIG_DEVICE_INFO_GET_SOURCE_NAME;
        src.header.size = sizeof(src);
        src.header.adapterId = paths[i].sourceInfo.adapterId;
        src.header.id = paths[i].sourceInfo.id;
        if (DisplayConfigGetDeviceInfo(&src.header) != ERROR_SUCCESS) continue;

        DISPLAYCONFIG_TARGET_DEVICE_NAME tgt{};
        tgt.header.type = DISPLAYCONFIG_DEVICE_INFO_GET_TARGET_NAME;
        tgt.header.size = sizeof(tgt);
        tgt.header.adapterId = paths[i].targetInfo.adapterId;
        tgt.header.id = paths[i].targetInfo.id;
        if (DisplayConfigGetDeviceInfo(&tgt.header) != ERROR_SUCCESS) continue;

        std::wstring gdiName = src.viewGdiDeviceName;
        std::wstring friendly = tgt.monitorFriendlyDeviceName;
        if (!gdiName.empty() && !friendly.empty()) {
            result[gdiName] = friendly;
        }
    }
    return result;
}

UINT queryMonitorDpi(HMONITOR mon) {
    using GetDpiForMonitorFn = HRESULT(WINAPI*)(HMONITOR, int, UINT*, UINT*);
    static GetDpiForMonitorFn fn = []() -> GetDpiForMonitorFn {
        HMODULE shcore = LoadLibraryW(L"shcore.dll");
        if (!shcore) return nullptr;
        FARPROC p = GetProcAddress(shcore, "GetDpiForMonitor");
        GetDpiForMonitorFn f = nullptr;
        if (p) std::memcpy(&f, &p, sizeof(f));
        return f;
    }();
    if (fn) {
        UINT dx = 96, dy = 96;
        if (SUCCEEDED(fn(mon, 0 /* MDT_EFFECTIVE_DPI */, &dx, &dy)) && dx >= 72 && dx <= 480) {
            return dx;
        }
    }
    return 96;
}

struct EnumCtx {
    std::vector<MonitorInfo> list;
    std::map<std::wstring, std::wstring> friendlyMap;
};

BOOL CALLBACK monitorEnumProc(HMONITOR hMon, HDC, LPRECT, LPARAM lp) {
    auto* ctx = reinterpret_cast<EnumCtx*>(lp);
    MONITORINFOEXW mi{};
    mi.cbSize = sizeof(mi);
    if (!GetMonitorInfoW(hMon, &mi)) return TRUE;

    MonitorInfo info;
    info.handle = hMon;
    info.deviceName = mi.szDevice;
    info.bounds = mi.rcMonitor;
    info.workArea = mi.rcWork;
    info.primary = (mi.dwFlags & MONITORINFOF_PRIMARY) != 0;
    info.dpi = queryMonitorDpi(hMon);
    auto it = ctx->friendlyMap.find(info.deviceName);
    if (it != ctx->friendlyMap.end()) info.friendlyName = it->second;
    ctx->list.push_back(std::move(info));
    return TRUE;
}

} // namespace

std::wstring MonitorInfo::label() const {
    int w = bounds.right - bounds.left;
    int h = bounds.bottom - bounds.top;
    std::wstring role = primary ? L"主屏" : L"副屏";
    std::wstring base = L"显示器 " + std::to_wstring(index) + L" (" + role + L")";
    if (!friendlyName.empty()) {
        base += L" · " + friendlyName;
    }
    base += L" · " + std::to_wstring(w) + L"×" + std::to_wstring(h);
    return base;
}

std::vector<MonitorInfo> enumerateMonitors() {
    EnumCtx ctx;
    ctx.friendlyMap = queryDisplayFriendlyNames();
    EnumDisplayMonitors(nullptr, nullptr, monitorEnumProc, reinterpret_cast<LPARAM>(&ctx));

    // Stable order: Primary first, then secondary screens left-to-right, top-to-bottom
    std::sort(ctx.list.begin(), ctx.list.end(), [](const MonitorInfo& a, const MonitorInfo& b) {
        if (a.primary != b.primary) return a.primary;
        if (a.bounds.left != b.bounds.left) return a.bounds.left < b.bounds.left;
        return a.bounds.top < b.bounds.top;
    });
    for (size_t i = 0; i < ctx.list.size(); ++i) {
        ctx.list[i].index = int(i + 1);
    }
    return ctx.list;
}

MonitorInfo selectTargetMonitor(const std::wstring& target) {
    auto list = enumerateMonitors();
    if (list.empty()) {
        MonitorInfo fallback;
        fallback.bounds = {0, 0, GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN)};
        fallback.workArea = fallback.bounds;
        fallback.primary = true;
        fallback.index = 1;
        return fallback;
    }

    if (target == L"primary") {
        for (const auto& m : list) if (m.primary) return m;
        return list.front();
    }

    if (target == L"cursor") {
        POINT pt{};
        if (GetCursorPos(&pt)) {
            HMONITOR hm = MonitorFromPoint(pt, MONITOR_DEFAULTTONEAREST);
            for (const auto& m : list) if (m.handle == hm) return m;
        }
        return list.front();
    }

    if (target != L"secondary_first" && !target.empty()) {
        for (const auto& m : list) {
            if (CompareStringOrdinal(m.deviceName.c_str(), -1, target.c_str(), -1, TRUE) == CSTR_EQUAL) {
                return m;
            }
        }
    }

    // "secondary_first" (or fallback when saved specific monitor is unplugged):
    // Prefer first secondary monitor so primary gaming display stays untouched!
    for (const auto& m : list) {
        if (!m.primary) return m;
    }
    return list.front();
}

} // namespace sds
