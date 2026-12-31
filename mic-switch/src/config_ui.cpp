#include "core.h"
#include "hotkey.h"
#include <objidl.h>
#include <gdiplus.h>
#include <commdlg.h>
#include <dwmapi.h>
#include <shellapi.h>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

namespace {

constexpr wchar_t kWindowClass[] = L"OneClickMicSwitcher.Config.v1";
constexpr wchar_t kAliasClass[] = L"OneClickMicSwitcher.AliasDialog.v1";
constexpr int kEditTitleId = 301;
constexpr int kEditBodyId = 302;
constexpr int kAliasEditId = 401;
constexpr int kAliasOkId = 402;
constexpr int kAliasClearId = 403;
constexpr int kAliasCancelId = 404;
constexpr UINT_PTR kSaveTimerId = 10;
constexpr UINT_PTR kPreviewPollTimerId = 11;

struct GdiplusGuard {
    ULONG_PTR token = 0;
    GdiplusGuard() {
        Gdiplus::GdiplusStartupInput input;
        Gdiplus::GdiplusStartup(&token, &input, nullptr);
    }
    ~GdiplusGuard() {
        if (token) Gdiplus::GdiplusShutdown(token);
    }
};

struct Palette {
    bool dark = false;
    Gdiplus::Color canvas;
    Gdiplus::Color sidebar;
    Gdiplus::Color card;
    Gdiplus::Color cardBorder;
    Gdiplus::Color divider;
    Gdiplus::Color textPrimary;
    Gdiplus::Color textSecondary;
    Gdiplus::Color textMuted;
    Gdiplus::Color accent;
    Gdiplus::Color accentHover;
    Gdiplus::Color accentSoft;
    Gdiplus::Color btnBg;
    Gdiplus::Color btnHover;
    Gdiplus::Color btnBorder;
    Gdiplus::Color rowHover;
    Gdiplus::Color rowSelected;
    Gdiplus::Color okBg, okFg;
    Gdiplus::Color offBg, offFg;
    Gdiplus::Color defBg, defFg;
    COLORREF editBgRef = 0;
    COLORREF editFgRef = 0;
};

Palette makePalette(bool dark) {
    Palette p;
    p.dark = dark;
    if (!dark) {
        p.canvas        = Gdiplus::Color(255, 246, 250, 254);
        p.sidebar       = Gdiplus::Color(255, 236, 244, 252);
        p.card          = Gdiplus::Color(255, 255, 255, 255);
        p.cardBorder    = Gdiplus::Color(255, 218, 232, 246);
        p.divider       = Gdiplus::Color(255, 224, 236, 248);
        p.textPrimary   = Gdiplus::Color(255, 15, 23, 42);
        p.textSecondary = Gdiplus::Color(255, 71, 85, 105);
        p.textMuted     = Gdiplus::Color(255, 148, 163, 184);
        p.accent        = Gdiplus::Color(255, 14, 165, 233);
        p.accentHover   = Gdiplus::Color(255, 2, 132, 199);
        p.accentSoft    = Gdiplus::Color(255, 224, 242, 254);
        p.btnBg         = Gdiplus::Color(255, 248, 250, 252);
        p.btnHover      = Gdiplus::Color(255, 238, 244, 251);
        p.btnBorder     = Gdiplus::Color(255, 203, 213, 225);
        p.rowHover      = Gdiplus::Color(255, 244, 248, 253);
        p.rowSelected   = Gdiplus::Color(255, 228, 242, 254);
        p.okBg          = Gdiplus::Color(255, 220, 252, 231);
        p.okFg          = Gdiplus::Color(255, 21, 128, 61);
        p.offBg         = Gdiplus::Color(255, 241, 245, 249);
        p.offFg         = Gdiplus::Color(255, 100, 116, 139);
        p.defBg         = Gdiplus::Color(255, 219, 234, 254);
        p.defFg         = Gdiplus::Color(255, 29, 78, 216);
        p.editBgRef     = RGB(248, 250, 252);
        p.editFgRef     = RGB(15, 23, 42);
    } else {
        p.canvas        = Gdiplus::Color(255, 17, 22, 34);
        p.sidebar       = Gdiplus::Color(255, 13, 17, 26);
        p.card          = Gdiplus::Color(255, 26, 33, 48);
        p.cardBorder    = Gdiplus::Color(255, 42, 52, 72);
        p.divider       = Gdiplus::Color(255, 38, 48, 66);
        p.textPrimary   = Gdiplus::Color(255, 248, 250, 252);
        p.textSecondary = Gdiplus::Color(255, 148, 163, 184);
        p.textMuted     = Gdiplus::Color(255, 100, 116, 139);
        p.accent        = Gdiplus::Color(255, 14, 165, 233);
        p.accentHover   = Gdiplus::Color(255, 56, 189, 248);
        p.accentSoft    = Gdiplus::Color(255, 23, 42, 66);
        p.btnBg         = Gdiplus::Color(255, 34, 43, 62);
        p.btnHover      = Gdiplus::Color(255, 46, 58, 82);
        p.btnBorder     = Gdiplus::Color(255, 56, 68, 92);
        p.rowHover      = Gdiplus::Color(255, 32, 40, 58);
        p.rowSelected   = Gdiplus::Color(255, 24, 52, 84);
        p.okBg          = Gdiplus::Color(255, 18, 53, 36);
        p.okFg          = Gdiplus::Color(255, 74, 222, 128);
        p.offBg         = Gdiplus::Color(255, 37, 46, 63);
        p.offFg         = Gdiplus::Color(255, 148, 163, 184);
        p.defBg         = Gdiplus::Color(255, 23, 46, 79);
        p.defFg         = Gdiplus::Color(255, 125, 211, 252);
        p.editBgRef     = RGB(34, 43, 62);
        p.editFgRef     = RGB(248, 250, 252);
    }
    return p;
}

void applyTitleBarTheme(HWND hwnd, bool dark) {
    BOOL val = dark ? TRUE : FALSE;
    // Attribute 20 on Win10 2004+ / Win11, fallback 19 on earlier Win10
    if (FAILED(DwmSetWindowAttribute(hwnd, 20, &val, sizeof(val)))) {
        DwmSetWindowAttribute(hwnd, 19, &val, sizeof(val));
    }
}

void addRoundRect(Gdiplus::GraphicsPath& p, float x, float y, float w, float h, float r) {
    float d = std::min({r * 2.0f, w, h});
    if (d <= 0.1f) { p.AddRectangle(Gdiplus::RectF(x, y, w, h)); return; }
    p.AddArc(x, y, d, d, 180.0f, 90.0f);
    p.AddArc(x + w - d, y, d, d, 270.0f, 90.0f);
    p.AddArc(x + w - d, y + h - d, d, d, 0.0f, 90.0f);
    p.AddArc(x, y + h - d, d, d, 90.0f, 90.0f);
    p.CloseFigure();
}

void fillRoundRect(Gdiplus::Graphics& g, const Gdiplus::RectF& r, float radius, Gdiplus::Color col) {
    Gdiplus::GraphicsPath path;
    addRoundRect(path, r.X, r.Y, r.Width, r.Height, radius);
    Gdiplus::SolidBrush br(col);
    g.FillPath(&br, &path);
}

void strokeRoundRect(Gdiplus::Graphics& g, const Gdiplus::RectF& r, float radius, Gdiplus::Color col, float w = 1.0f) {
    Gdiplus::GraphicsPath path;
    addRoundRect(path, r.X, r.Y, r.Width, r.Height, radius);
    Gdiplus::Pen pen(col, w);
    g.DrawPath(&pen, &path);
}

bool parseHexUi(const std::wstring& hex, BYTE& r, BYTE& g, BYTE& b) {
    if (hex.empty()) return false;
    size_t i = (hex[0] == L'#') ? 1 : 0;
    if (hex.size() - i != 6) return false;
    auto nib = [](wchar_t c) -> int {
        if (c >= L'0' && c <= L'9') return c - L'0';
        if (c >= L'a' && c <= L'f') return c - L'a' + 10;
        if (c >= L'A' && c <= L'F') return c - L'A' + 10;
        return -1;
    };
    int v[6];
    for (int k = 0; k < 6; ++k) {
        v[k] = nib(hex[i + k]);
        if (v[k] < 0) return false;
    }
    r = BYTE((v[0] << 4) | v[1]);
    g = BYTE((v[2] << 4) | v[3]);
    b = BYTE((v[4] << 4) | v[5]);
    return true;
}

bool ptInRectF(const Gdiplus::RectF& r, float x, float y) {
    return x >= r.X && x <= r.X + r.Width && y >= r.Y && y <= r.Y + r.Height;
}

struct Row {
    sds::DeviceEntry entry;
    bool selected = false;
    bool online = false;
    bool isDefault = false;
    bool muted = false;
};

struct HitRegion {
    int id = 0;
    int param = 0;
    Gdiplus::RectF rect{};
    bool enabled = true;
};

enum HitId {
    HIT_NONE = 0,
    HIT_TAB = 1,
    HIT_DEV_CHECK = 2,
    HIT_DEV_ROW = 3,
    HIT_BTN_UP = 10,
    HIT_BTN_DOWN = 11,
    HIT_BTN_ALIAS = 12,
    HIT_BTN_COLOR = 16,
    HIT_BTN_REMOVE = 13,
    HIT_BTN_REFRESH = 14,
    HIT_BTN_COPY_PATH = 15,
    HIT_BTN_COPY_MUTE_PATH = 17,
    HIT_MUTE_ALL_TOGGLE = 18,
    HIT_SOUND_TOGGLE = 20,
    HIT_PRESET = 21,
    HIT_CHOOSE_AUDIO = 22,
    HIT_SLIDER_VOL = 23,
    HIT_SLIDER_TRUNC = 24,
    HIT_SLIDER_WAKE = 25,
    HIT_BTN_AUDITION = 26,
    HIT_NOTIFY_MODE = 30,
    HIT_MON_DROPDOWN = 31,
    HIT_MON_IDENTIFY = 32,
    HIT_OSD_POS = 33,
    HIT_SLIDER_DURATION = 34,
    HIT_THEME_MODE = 35,
    HIT_EDIT_TITLE = 36,
    HIT_EDIT_BODY = 37,
    HIT_OSD_DRAG_PICK = 38,
    HIT_BTN_PREVIEW_ALL = 40,
    HIT_BTN_SWITCH_NOW = 41,
    HIT_BTN_HOTKEY = 43,
    HIT_BTN_MUTE_NOW = 42
};

// Lightweight modal dialog for editing text / alias (full Chinese IME support!)
struct AliasDialogState {
    std::wstring windowTitle;
    std::wstring topLine;
    std::wstring promptLine;
    std::wstring resetLabel;
    std::wstring resetValue;
    std::wstring value;
    bool dark = false;
    UINT dpi = 96;
    bool accepted = false;
    bool done = false;
    HWND edit = nullptr;
    HFONT font = nullptr;
    HBRUSH bgBrush = nullptr;
    HBRUSH editBrush = nullptr;
};

LRESULT CALLBACK aliasProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    auto* st = reinterpret_cast<AliasDialogState*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (msg == WM_NCCREATE) {
        st = static_cast<AliasDialogState*>(reinterpret_cast<CREATESTRUCTW*>(lp)->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(st));
    }
    if (!st) return DefWindowProcW(hwnd, msg, wp, lp);

    auto px = [&](int n) { return MulDiv(n, int(st->dpi), 96); };
    switch (msg) {
    case WM_CREATE: {
        applyTitleBarTheme(hwnd, st->dark);
        st->font = CreateFontW(-px(14), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                               DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                               CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Microsoft YaHei UI");
        st->bgBrush = CreateSolidBrush(st->dark ? RGB(26, 33, 48) : RGB(248, 250, 252));
        st->editBrush = CreateSolidBrush(st->dark ? RGB(17, 22, 34) : RGB(255, 255, 255));

        auto mk = [&](const wchar_t* cls, const wchar_t* txt, DWORD style, int x, int y, int w, int h, int id) {
            HWND c = CreateWindowExW(0, cls, txt, WS_CHILD | WS_VISIBLE | style,
                                     px(x), px(y), px(w), px(h), hwnd,
                                     reinterpret_cast<HMENU>(INT_PTR(id)), GetModuleHandleW(nullptr), nullptr);
            SendMessageW(c, WM_SETFONT, reinterpret_cast<WPARAM>(st->font), TRUE);
            return c;
        };
        mk(L"STATIC", st->topLine.c_str(), SS_PATHELLIPSIS, 20, 16, 400, 22, 0);
        mk(L"STATIC", st->promptLine.c_str(), 0, 20, 44, 400, 22, 0);
        st->edit = mk(L"EDIT", st->value.c_str(), WS_BORDER | WS_TABSTOP | ES_AUTOHSCROLL, 20, 72, 400, 32, kAliasEditId);
        SendMessageW(st->edit, EM_SETLIMITTEXT, 120, 0);
        SendMessageW(st->edit, EM_SETSEL, 0, -1);
        mk(L"BUTTON", st->resetLabel.c_str(), BS_PUSHBUTTON | WS_TABSTOP, 20, 120, 96, 32, kAliasClearId);
        mk(L"BUTTON", L"取消", BS_PUSHBUTTON | WS_TABSTOP, 240, 120, 84, 32, kAliasCancelId);
        mk(L"BUTTON", L"确定", BS_DEFPUSHBUTTON | WS_TABSTOP, 334, 120, 86, 32, kAliasOkId);
        SetFocus(st->edit);
        return 0;
    }
    case WM_CTLCOLORSTATIC:
    case WM_CTLCOLORBTN: {
        HDC hdc = reinterpret_cast<HDC>(wp);
        SetTextColor(hdc, st->dark ? RGB(226, 232, 240) : RGB(30, 41, 59));
        SetBkColor(hdc, st->dark ? RGB(26, 33, 48) : RGB(248, 250, 252));
        return reinterpret_cast<LRESULT>(st->bgBrush);
    }
    case WM_CTLCOLOREDIT: {
        HDC hdc = reinterpret_cast<HDC>(wp);
        SetTextColor(hdc, st->dark ? RGB(248, 250, 252) : RGB(15, 23, 42));
        SetBkColor(hdc, st->dark ? RGB(17, 22, 34) : RGB(255, 255, 255));
        return reinterpret_cast<LRESULT>(st->editBrush);
    }
    case WM_ERASEBKGND: {
        RECT r{};
        GetClientRect(hwnd, &r);
        FillRect(reinterpret_cast<HDC>(wp), &r, st->bgBrush);
        return 1;
    }
    case WM_COMMAND: {
        int id = LOWORD(wp);
        if (id == kAliasOkId || id == IDOK) {
            wchar_t buf[256]{};
            GetWindowTextW(st->edit, buf, 256);
            st->value = buf;
            while (!st->value.empty() && st->value.front() == L' ') st->value.erase(st->value.begin());
            while (!st->value.empty() && st->value.back() == L' ') st->value.pop_back();
            st->accepted = true;
            st->done = true;
            DestroyWindow(hwnd);
        } else if (id == kAliasClearId) {
            st->value = st->resetValue;
            st->accepted = true;
            st->done = true;
            DestroyWindow(hwnd);
        } else if (id == kAliasCancelId || id == IDCANCEL) {
            st->done = true;
            DestroyWindow(hwnd);
        }
        return 0;
    }
    case WM_CLOSE:
        st->done = true;
        DestroyWindow(hwnd);
        return 0;
    case WM_DESTROY:
        if (st->font) DeleteObject(st->font);
        if (st->bgBrush) DeleteObject(st->bgBrush);
        if (st->editBrush) DeleteObject(st->editBrush);
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

bool showTextInputDialog(HWND parent, UINT dpi, bool dark,
                         const std::wstring& windowTitle,
                         const std::wstring& topLine,
                         const std::wstring& promptLine,
                         const std::wstring& resetLabel,
                         const std::wstring& resetValue,
                         std::wstring& valueInOut) {
    WNDCLASSW wc{};
    if (!GetClassInfoW(GetModuleHandleW(nullptr), kAliasClass, &wc)) {
        wc.lpfnWndProc = aliasProc;
        wc.hInstance = GetModuleHandleW(nullptr);
        wc.lpszClassName = kAliasClass;
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        RegisterClassW(&wc);
    }
    AliasDialogState st;
    st.windowTitle = windowTitle;
    st.topLine = topLine;
    st.promptLine = promptLine;
    st.resetLabel = resetLabel;
    st.resetValue = resetValue;
    st.value = valueInOut;
    st.dark = dark;
    st.dpi = dpi;

    int w = MulDiv(456, int(dpi), 96);
    int h = MulDiv(208, int(dpi), 96);
    RECT pr{};
    GetWindowRect(parent, &pr);
    int x = pr.left + (pr.right - pr.left - w) / 2;
    int y = pr.top + (pr.bottom - pr.top - h) / 2;

    EnableWindow(parent, FALSE);
    HWND dlg = CreateWindowExW(WS_EX_DLGMODALFRAME, kAliasClass, windowTitle.c_str(),
                               WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_VISIBLE,
                               x, y, w, h, parent, nullptr, GetModuleHandleW(nullptr), &st);
    if (!dlg) { EnableWindow(parent, TRUE); return false; }

    MSG msg{};
    while (!st.done && GetMessageW(&msg, nullptr, 0, 0) > 0) {
        if (msg.message == WM_KEYDOWN && msg.wParam == VK_RETURN) {
            SendMessageW(dlg, WM_COMMAND, kAliasOkId, 0);
            continue;
        }
        if (msg.message == WM_KEYDOWN && msg.wParam == VK_ESCAPE) {
            SendMessageW(dlg, WM_COMMAND, kAliasCancelId, 0);
            continue;
        }
        if (!IsDialogMessageW(dlg, &msg)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    }
    EnableWindow(parent, TRUE);
    SetForegroundWindow(parent);
    if (st.accepted) {
        valueInOut = st.value;
        return true;
    }
    return false;
}

struct PreviewJob {
    std::wstring deviceId;
    sds::Pcm pcm;
    bool playAudio = false;
    bool showNotify = false;
    sds::NotifyConfig notifyCfg;
    sds::ThemeMode theme = sds::ThemeMode::Auto;
    sds::NotificationPayload payload;
    std::atomic<bool> cancel{false};
    HRESULT audioResult = S_OK;

    static bool isCancelled(void* raw) {
        return static_cast<PreviewJob*>(raw)->cancel.load();
    }
};

struct ToastPreviewArg {
    PreviewJob* job = nullptr;
};

DWORD WINAPI toastPreviewThread(void* raw) {
    std::unique_ptr<ToastPreviewArg> arg(static_cast<ToastPreviewArg*>(raw));
    HRESULT hr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    sds::showSystemToastBlocking(arg->job->notifyCfg, arg->job->payload, &PreviewJob::isCancelled, arg->job);
    if (SUCCEEDED(hr)) CoUninitialize();
    return 0;
}

struct AudioPreviewArg {
    PreviewJob* job = nullptr;
};

DWORD WINAPI audioPreviewThread(void* raw) {
    std::unique_ptr<AudioPreviewArg> arg(static_cast<AudioPreviewArg*>(raw));
    HRESULT hr = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    if (FAILED(hr)) { arg->job->audioResult = hr; return 0; }
    {
        sds::ComPtr<IMMDeviceEnumerator> enumerator;
        sds::ComPtr<IMMDevice> dev;
        hr = CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_INPROC_SERVER,
                              __uuidof(IMMDeviceEnumerator), reinterpret_cast<void**>(enumerator.put()));
        if (SUCCEEDED(hr)) hr = sds::defaultRenderDevice(enumerator.get(), dev);
        if (SUCCEEDED(hr) && dev) {
            ULONGLONG budget = arg->job->pcm.durationMs() + 1200;
            hr = sds::playPcm(dev.get(), arg->job->pcm, GetTickCount64() + budget,
                              &PreviewJob::isCancelled, arg->job);
        }
        arg->job->audioResult = hr;
    }
    CoUninitialize();
    return 0;
}

DWORD WINAPI previewRunner(void* raw) {
    auto* job = static_cast<PreviewJob*>(raw);
    sds::Handle audioThr;
    if (job->playAudio && !job->deviceId.empty() && !job->pcm.samples.empty()) {
        auto* arg = new AudioPreviewArg{job};
        audioThr = sds::Handle(CreateThread(nullptr, 0, audioPreviewThread, arg, 0, nullptr));
    }

    sds::Handle toastThr;
    if (job->showNotify && job->notifyCfg.mode == sds::NotifyMode::Both) {
        auto* arg = new ToastPreviewArg{job};
        toastThr = sds::Handle(CreateThread(nullptr, 0, toastPreviewThread, arg, 0, nullptr));
    }

    if (job->showNotify) {
        if (job->notifyCfg.mode == sds::NotifyMode::Osd || job->notifyCfg.mode == sds::NotifyMode::Both) {
            sds::showOsdBlocking(job->notifyCfg, job->theme, job->payload, &PreviewJob::isCancelled, job);
        } else if (job->notifyCfg.mode == sds::NotifyMode::Toast) {
            HRESULT hr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
            sds::showSystemToastBlocking(job->notifyCfg, job->payload, &PreviewJob::isCancelled, job);
            if (SUCCEEDED(hr)) CoUninitialize();
        }
    }

    if (audioThr) WaitForSingleObject(audioThr.get(), 6000);
    if (toastThr) WaitForSingleObject(toastThr.get(), 6000);
    return 0;
}

struct IdentifyJob {
    sds::MonitorInfo mon;
    sds::ThemeMode theme = sds::ThemeMode::Auto;
};

DWORD WINAPI identifyWorker(void* raw) {
    std::unique_ptr<IdentifyJob> job(static_cast<IdentifyJob*>(raw));
    sds::showMonitorIdentifyBadge(job->mon, job->theme);
    return 0;
}

struct App {
    HWND window = nullptr;
    HWND titleEdit = nullptr;
    HWND bodyEdit = nullptr;
    HFONT editFont = nullptr;
    HBRUSH editBrush = nullptr;
    UINT dpi = 96;

    std::wstring directory = sds::exeDirectory();
    std::wstring configPath = directory + L"\\config.json";
    std::wstring switcherPath = directory + L"\\一键切换麦克风.exe";
    std::wstring muterPath = directory + L"\\一键静音麦克风.exe";

    sds::Config config;
    sds::ComPtr<IMMDeviceEnumerator> enumerator;
    std::vector<sds::Endpoint> active;
    std::vector<Row> rows;
    std::vector<sds::MonitorInfo> monitors;
    std::wstring currentDefaultId;
    std::wstring statusText;
    std::wstring customAudioMeta;

    int activeTab = 0; // 0 = 设备循环, 1 = 提示音, 2 = 消息与外观
    int selectedRow = -1;
    int listScroll = 0;
    int listMaxScroll = 0;
    Gdiplus::RectF listViewport{};

    std::vector<HitRegion> hits;
    int hoverId = HIT_NONE;
    int hoverParam = 0;
    int draggingSlider = HIT_NONE;
    Gdiplus::RectF dragSliderRect{};
    bool suppressEditNotify = false;
    bool pendingTextSave = false;

    HANDLE previewThread = nullptr;
    std::unique_ptr<PreviewJob> previewJob;

    float scale() const { return std::max(1.0f, float(dpi) / 96.0f); }
    int px(float dip) const { return int(std::round(dip * scale())); }

    bool isDark() const { return sds::effectiveDarkTheme(config.theme); }
    Palette palette() const { return makePalette(isDark()); }

    void rebuildEditResources() {
        if (editFont) { DeleteObject(editFont); editFont = nullptr; }
        if (editBrush) { DeleteObject(editBrush); editBrush = nullptr; }
        editFont = CreateFontW(-px(13.5f), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                               DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                               CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Microsoft YaHei UI");
        editBrush = CreateSolidBrush(palette().editBgRef);
        if (titleEdit) SendMessageW(titleEdit, WM_SETFONT, reinterpret_cast<WPARAM>(editFont), TRUE);
        if (bodyEdit) SendMessageW(bodyEdit, WM_SETFONT, reinterpret_cast<WPARAM>(editFont), TRUE);
    }

    void syncEditVisibility() {
        bool show = (activeTab == 2);
        if (titleEdit) ShowWindow(titleEdit, show ? SW_SHOW : SW_HIDE);
        if (bodyEdit) ShowWindow(bodyEdit, show ? SW_SHOW : SW_HIDE);
        if (show) positionEdits();
    }

    void positionEdits() {
        if (!window || !titleEdit || !bodyEdit) return;
        RECT rc{};
        GetClientRect(window, &rc);
        float w = float(rc.right);
        float s = scale();
        float sideW = 206.0f * s;
        float contentX = sideW + 24.0f * s;
        float contentW = std::max(300.0f * s, w - contentX - 24.0f * s);
        float cardY = 400.0f * s;
        float innerX = contentX + 18.0f * s;
        float halfW = (contentW - 52.0f * s) * 0.5f;
        float editY = cardY + 50.0f * s;
        float editH = 24.0f * s;
        MoveWindow(titleEdit, int(innerX + 8.0f * s), int(editY + 5.0f * s), int(halfW - 16.0f * s), int(editH), TRUE);
        MoveWindow(bodyEdit, int(innerX + halfW + 16.0f * s + 8.0f * s), int(editY + 5.0f * s), int(halfW - 16.0f * s), int(editH), TRUE);
        if (editFont) {
            SendMessageW(titleEdit, WM_SETFONT, reinterpret_cast<WPARAM>(editFont), TRUE);
            SendMessageW(bodyEdit, WM_SETFONT, reinterpret_cast<WPARAM>(editFont), TRUE);
        }
    }

    void updateCustomAudioMeta() {
        if (config.sound.customPath.empty()) {
            customAudioMeta = L"尚未选择自定义文件（支持 WAV / 浮点 WAV / MP3 / M4A）";
            return;
        }
        sds::Pcm pcm;
        std::wstring err;
        if (sds::loadAudioFile(config.sound.customPath, pcm, &err)) {
            std::wstring fname = config.sound.customPath;
            auto slash = fname.find_last_of(L"\\/");
            if (slash != std::wstring::npos) fname = fname.substr(slash + 1);
            customAudioMeta = fname + L"  ·  " + std::to_wstring(pcm.durationMs()) + L" ms / " +
                              std::to_wstring(pcm.rate / 1000) + L" kHz";
        } else {
            customAudioMeta = L"无法读取：" + err;
        }
    }

    void create() {
        UINT(WINAPI* getDpi)(HWND) = nullptr;
        FARPROC addr = GetProcAddress(GetModuleHandleW(L"user32.dll"), "GetDpiForWindow");
        if (addr) std::memcpy(&getDpi, &addr, sizeof(getDpi));
        if (getDpi) dpi = getDpi(window);

        bool exists = GetFileAttributesW(configPath.c_str()) != INVALID_FILE_ATTRIBUTES;
        bool damaged = exists && !sds::loadConfig(configPath, config);

        applyTitleBarTheme(window, isDark());

        monitors = sds::enumerateMonitors();
        updateCustomAudioMeta();
        refreshDevices(false);

        if (damaged) statusText = L"原 config.json 无法读取，修改任意设置后将自动生成新版配置。";
        else if (!exists) statusText = L"勾选至少 2 支在线麦克风即可循环切换；一键静音开箱即用。";
        else statusText = L"配置已载入。把 一键切换麦克风.exe 和 一键静音麦克风.exe 绑到宏键即可零后台使用。";
        redraw();
    }

    void save(const std::wstring& customMsg = L"") {
        if (sds::saveConfig(configPath, config)) {
            if (!customMsg.empty()) {
                statusText = customMsg;
            } else {
                std::vector<sds::DeviceEntry> entries;
                for (const auto& e : active) entries.push_back(e);
                auto cnt = sds::resolvedCycle(config, entries).size();
                if (cnt < 2) {
                    statusText = L"已自动保存 · 当前在线参与设备不足 2 台（需勾选至少 2 台在线设备）。";
                } else {
                    statusText = L"已自动保存 · 当前 " + std::to_wstring(cnt) + L" 台在线设备参与循环切换。";
                }
            }
        } else {
            statusText = L"保存失败：请确认程序所在目录对当前用户可写。";
        }
        redraw();
    }

    void refreshDevices(bool persist) {
        std::wstring keepId;
        if (selectedRow >= 0 && size_t(selectedRow) < rows.size()) keepId = rows[selectedRow].entry.id;

        HRESULT hr = sds::enumerateCapture(enumerator, active);
        if (FAILED(hr)) {
            statusText = L"读取麦克风设备失败，请检查 Windows 音频服务后刷新。";
            redraw();
            return;
        }
        currentDefaultId = sds::defaultCaptureId(enumerator.get());

        std::vector<sds::DeviceEntry> entries;
        entries.reserve(active.size());
        for (const auto& e : active) entries.push_back(e);

        std::vector<bool> used(active.size(), false);
        std::vector<size_t> reserved(active.size(), config.devices.size());
        for (size_t i = 0; i < config.devices.size(); ++i) {
            for (size_t k = 0; k < entries.size(); ++k) {
                if (CompareStringOrdinal(config.devices[i].id.c_str(), -1, entries[k].id.c_str(), -1, TRUE) == CSTR_EQUAL) {
                    reserved[k] = i;
                }
            }
        }

        rows.clear();
        for (size_t i = 0; i < config.devices.size(); ++i) {
            auto& cfgDev = config.devices[i];
            int match = sds::resolve(cfgDev, entries);
            bool online = match >= 0 && !used[match] &&
                          (reserved[match] == config.devices.size() || reserved[match] == i);
            if (online) {
                used[match] = true;
                if (keepId == cfgDev.id) keepId = entries[match].id;
                std::wstring savedAlias = cfgDev.alias;
                std::wstring savedColor = cfgDev.osdColor;
                cfgDev = entries[match];
                cfgDev.alias = savedAlias;
                cfgDev.osdColor = savedColor;
            }
            bool isDef = online && !currentDefaultId.empty() &&
                         CompareStringOrdinal(cfgDev.id.c_str(), -1, currentDefaultId.c_str(), -1, TRUE) == CSTR_EQUAL;
            bool isMuted = online && sds::endpointMuted(active[match].device.get());
            rows.push_back({cfgDev, true, online, isDef, isMuted});
        }
        for (size_t i = 0; i < active.size(); ++i) {
            if (!used[i]) {
                bool isDef = !currentDefaultId.empty() &&
                             CompareStringOrdinal(entries[i].id.c_str(), -1, currentDefaultId.c_str(), -1, TRUE) == CSTR_EQUAL;
                bool isMuted = sds::endpointMuted(active[i].device.get());
                rows.push_back({entries[i], false, true, isDef, isMuted});
            }
        }

        selectedRow = -1;
        for (size_t i = 0; i < rows.size(); ++i) {
            if (!keepId.empty() && rows[i].entry.id == keepId) {
                selectedRow = int(i);
                break;
            }
        }
        if (selectedRow < 0 && !rows.empty()) selectedRow = 0;

        monitors = sds::enumerateMonitors();
        if (persist) save(L"设备与显示器列表已刷新。");
        else redraw();
    }

    int findConfigIndex(const std::wstring& id) const {
        for (size_t i = 0; i < config.devices.size(); ++i) {
            if (CompareStringOrdinal(config.devices[i].id.c_str(), -1, id.c_str(), -1, TRUE) == CSTR_EQUAL) {
                return int(i);
            }
        }
        return -1;
    }

    void toggleRow(int rowIdx) {
        if (rowIdx < 0 || size_t(rowIdx) >= rows.size()) return;
        const auto entry = rows[rowIdx].entry;
        int cfgIdx = findConfigIndex(entry.id);
        if (cfgIdx >= 0) {
            config.devices.erase(config.devices.begin() + cfgIdx);
        } else {
            if (config.devices.size() >= 128) {
                statusText = L"最多支持保存 128 台设备。";
                redraw();
                return;
            }
            config.devices.push_back(entry);
        }
        refreshDevices(false);
        for (size_t i = 0; i < rows.size(); ++i) {
            if (rows[i].entry.id == entry.id) { selectedRow = int(i); break; }
        }
        save();
    }

    void moveSelected(int dir) {
        if (selectedRow < 0 || size_t(selectedRow) >= rows.size()) return;
        int cfgIdx = findConfigIndex(rows[selectedRow].entry.id);
        int other = cfgIdx + dir;
        if (cfgIdx < 0 || other < 0 || size_t(other) >= config.devices.size()) return;
        std::wstring keepId = config.devices[cfgIdx].id;
        std::swap(config.devices[cfgIdx], config.devices[other]);
        refreshDevices(false);
        for (size_t i = 0; i < rows.size(); ++i) {
            if (rows[i].entry.id == keepId) { selectedRow = int(i); break; }
        }
        save();
    }

    void removeSelected() {
        if (selectedRow < 0 || size_t(selectedRow) >= rows.size()) return;
        int cfgIdx = findConfigIndex(rows[selectedRow].entry.id);
        if (cfgIdx < 0) return;
        config.devices.erase(config.devices.begin() + cfgIdx);
        refreshDevices(false);
        save();
    }

    void editSelectedAlias() {
        if (selectedRow < 0 || size_t(selectedRow) >= rows.size()) return;
        auto& row = rows[selectedRow];
        int cfgIdx = findConfigIndex(row.entry.id);
        if (cfgIdx < 0) {
            // Auto-add to cycle first so alias persists cleanly
            config.devices.push_back(row.entry);
            cfgIdx = int(config.devices.size()) - 1;
        }
        std::wstring alias = config.devices[cfgIdx].alias;
        if (showTextInputDialog(window, dpi, isDark(),
                                L"设置设备别名",
                                L"原设备名：" + config.devices[cfgIdx].name,
                                L"自定义别名（留空则显示原名，用于列表和切换通知）：",
                                L"清除别名", L"", alias)) {
            config.devices[cfgIdx].alias = alias;
            std::wstring keepId = config.devices[cfgIdx].id;
            refreshDevices(false);
            for (size_t i = 0; i < rows.size(); ++i) {
                if (rows[i].entry.id == keepId) { selectedRow = int(i); break; }
            }
            save(alias.empty() ? L"已恢复设备原名。" : L"已保存设备别名：" + alias);
        }
    }

    void editSelectedColor(const Gdiplus::RectF& anchor) {
        if (selectedRow < 0 || size_t(selectedRow) >= rows.size()) return;
        auto entry = rows[selectedRow].entry;
        int cfgIdx = findConfigIndex(entry.id);
        if (cfgIdx < 0) {
            config.devices.push_back(entry);
            cfgIdx = int(config.devices.size()) - 1;
        }

        struct ColorPreset { const wchar_t* label; const wchar_t* hex; };
        const ColorPreset presets[7] = {
            {L"天空蓝 (#0284C7)", L"#0284C7"},
            {L"翡翠绿 (#059669)", L"#059669"},
            {L"紫罗兰 (#7C3AED)", L"#7C3AED"},
            {L"琥珀橙 (#D97706)", L"#D97706"},
            {L"烈焰红 (#DC2626)", L"#DC2626"},
            {L"樱花粉 (#DB2777)", L"#DB2777"},
            {L"高级深灰 (#334155)", L"#334155"}
        };

        HMENU menu = CreatePopupMenu();
        std::wstring cur = config.devices[cfgIdx].osdColor;
        AppendMenuW(menu, MF_STRING | (cur.empty() ? MF_CHECKED : 0), 1, L"默认（跟随界面主题）");
        AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
        for (int i = 0; i < 7; ++i) {
            UINT fl = MF_STRING;
            if (CompareStringOrdinal(cur.c_str(), -1, presets[i].hex, -1, TRUE) == CSTR_EQUAL) fl |= MF_CHECKED;
            AppendMenuW(menu, fl, UINT(10 + i), presets[i].label);
        }
        AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
        AppendMenuW(menu, MF_STRING, 99, L"自定义调色板…");

        POINT pt{int(anchor.X), int(anchor.Y)};
        ClientToScreen(window, &pt);
        int cmd = TrackPopupMenuEx(menu, TPM_RETURNCMD | TPM_NONOTIFY | TPM_LEFTALIGN | TPM_BOTTOMALIGN,
                                   pt.x, pt.y, window, nullptr);
        DestroyMenu(menu);

        std::wstring newColor = cur;
        if (cmd == 1) {
            newColor.clear();
        } else if (cmd >= 10 && cmd < 17) {
            newColor = presets[cmd - 10].hex;
        } else if (cmd == 99) {
            static COLORREF customPalette[16] = {
                RGB(2,132,199), RGB(5,150,105), RGB(124,58,237), RGB(217,119,6),
                RGB(220,38,38), RGB(219,39,119), RGB(51,65,85), RGB(15,23,42),
                RGB(56,189,248), RGB(52,211,153), RGB(167,139,250), RGB(251,191,36),
                RGB(248,113,113), RGB(244,114,182), RGB(148,163,184), RGB(255,255,255)
            };
            COLORREF initCol = RGB(2, 132, 199);
            BYTE r = 0, g = 0, b = 0;
            if (parseHexUi(cur, r, g, b)) initCol = RGB(r, g, b);
            CHOOSECOLORW cc{};
            cc.lStructSize = sizeof(cc);
            cc.hwndOwner = window;
            cc.rgbResult = initCol;
            cc.lpCustColors = customPalette;
            cc.Flags = CC_FULLOPEN | CC_RGBINIT;
            if (!ChooseColorW(&cc)) return;
            wchar_t hexBuf[16]{};
            swprintf(hexBuf, 16, L"#%02X%02X%02X", GetRValue(cc.rgbResult), GetGValue(cc.rgbResult), GetBValue(cc.rgbResult));
            newColor = hexBuf;
        } else {
            return;
        }

        config.devices[cfgIdx].osdColor = newColor;
        std::wstring keepId = config.devices[cfgIdx].id;
        refreshDevices(false);
        for (size_t i = 0; i < rows.size(); ++i) {
            if (rows[i].entry.id == keepId) { selectedRow = int(i); break; }
        }
        save(newColor.empty() ? L"已恢复该设备的默认浮窗配色。" : (L"已设置该设备的浮窗背景色：" + newColor));
    }

    void copyPathToClipboard(const std::wstring& path, const std::wstring& label) {
        if (OpenClipboard(window)) {
            EmptyClipboard();
            size_t bytes = (path.size() + 1) * sizeof(wchar_t);
            HGLOBAL h = GlobalAlloc(GMEM_MOVEABLE, bytes);
            if (h) {
                void* p = GlobalLock(h);
                if (p) { std::memcpy(p, path.c_str(), bytes); GlobalUnlock(h); }
                SetClipboardData(CF_UNICODETEXT, h);
            }
            CloseClipboard();
            statusText = L"已复制 " + label + L" 路径，可直接粘贴到控制台/宏软件中。";
            redraw();
        }
    }

    void chooseAudioFile() {
        wchar_t file[32768]{};
        OPENFILENAMEW ofn{};
        ofn.lStructSize = sizeof(ofn);
        ofn.hwndOwner = window;
        ofn.lpstrFilter = L"音频文件 (*.wav;*.mp3;*.m4a;*.flac;*.wma)\0*.wav;*.mp3;*.m4a;*.flac;*.wma\0所有文件 (*.*)\0*.*\0\0";
        ofn.lpstrFile = file;
        ofn.nMaxFile = 32768;
        ofn.lpstrTitle = L"选择切换提示音文件";
        ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR | OFN_DONTADDTORECENT;
        if (!GetOpenFileNameW(&ofn)) return;

        sds::Pcm testPcm;
        std::wstring err;
        if (!sds::loadAudioFile(file, testPcm, &err)) {
            statusText = L"导入失败：" + err;
            redraw();
            return;
        }

        // Store relative path if file is inside the same folder as Config.exe (portable!)
        std::wstring chosen = file;
        std::wstring prefix = directory + L"\\";
        if (chosen.size() > prefix.size() &&
            CompareStringOrdinal(chosen.c_str(), int(prefix.size()), prefix.c_str(), int(prefix.size()), TRUE) == CSTR_EQUAL) {
            chosen = chosen.substr(prefix.size());
        }
        config.sound.preset = sds::TonePreset::CustomFile;
        config.sound.customPath = chosen;
        updateCustomAudioMeta();
        save(L"已载入自定义提示音（" + std::to_wstring(testPcm.durationMs()) + L" ms），可用下方滑块调节音量和截断时长。");
    }

    void stopActivePreview() {
        if (previewJob) previewJob->cancel.store(true);
        sds::dismissExistingNotifications();
        if (previewThread) {
            WaitForSingleObject(previewThread, 400);
            CloseHandle(previewThread);
            previewThread = nullptr;
        }
        previewJob.reset();
        KillTimer(window, kPreviewPollTimerId);
    }

    void startPreview(bool withAudio, bool withNotify) {
        stopActivePreview();

        std::wstring targetId;
        std::wstring displayName = L"测试音频设备";
        std::wstring rawName = L"Speakers (Preview Audio Device)";
        std::wstring osdColor;
        bool muted = false;
        int volumePercent = -1;
        int idx = 1, total = std::max(1, int(config.devices.size()));

        if (selectedRow >= 0 && size_t(selectedRow) < rows.size() && rows[selectedRow].online) {
            targetId = rows[selectedRow].entry.id;
            displayName = rows[selectedRow].entry.displayName();
            rawName = rows[selectedRow].entry.name;
            osdColor = rows[selectedRow].entry.osdColor;
            idx = rows[selectedRow].selected ? (selectedRow + 1) : 1;
        } else if (!active.empty()) {
            targetId = currentDefaultId.empty() ? active.front().id : currentDefaultId;
            for (const auto& r : rows) {
                if (r.entry.id == targetId) {
                    displayName = r.entry.displayName();
                    rawName = r.entry.name;
                    osdColor = r.entry.osdColor;
                    break;
                }
            }
        }

        for (const auto& ep : active) {
            if (ep.id == targetId) {
                muted = sds::endpointMuted(ep.device.get());
                volumePercent = sds::endpointVolumePercent(ep.device.get());
                break;
            }
        }

        previewJob = std::make_unique<PreviewJob>();
        previewJob->deviceId = targetId;
        previewJob->playAudio = withAudio && (config.sound.enabled || !withNotify);
        previewJob->showNotify = withNotify && config.notify.mode != sds::NotifyMode::Off;
        previewJob->notifyCfg = config.notify;
        previewJob->theme = config.theme;
        previewJob->payload.title = config.notify.title.empty() ? L"已切换麦克风" : config.notify.title;
        previewJob->payload.body = sds::formatTemplate(config.notify.bodyTemplate, displayName, rawName, idx, total, volumePercent, muted);
        previewJob->payload.rawDeviceName = rawName;
        previewJob->payload.osdColor = osdColor;
        previewJob->payload.cycleIndex = idx;
        previewJob->payload.cycleTotal = total;
        previewJob->payload.volumePercent = volumePercent;
        previewJob->payload.muted = muted;

        if (previewJob->playAudio) {
            std::wstring err;
            sds::loadConfiguredTone(config.sound, previewJob->pcm, &err);
        }

        if (!previewJob->playAudio && !previewJob->showNotify) {
            previewJob.reset();
            statusText = L"提示音与消息通知均已关闭，请至少开启一项后再测试。";
            redraw();
            return;
        }

        previewThread = CreateThread(nullptr, 0, previewRunner, previewJob.get(), 0, nullptr);
        if (!previewThread) {
            previewJob.reset();
            statusText = L"无法启动预览线程。";
            redraw();
            return;
        }
        SetTimer(window, kPreviewPollTimerId, 50, nullptr);
        statusText = withNotify ? L"正在选定屏幕上预览完整切换效果（OSD/系统通知 + 提示音）…"
                                : L"正在试听当前提示音（包含音量、截断与唤醒缓冲效果）…";
        redraw();
    }

    void runRealSwitchTest(bool muteTest = false) {
        save();
        const std::wstring& exePath = muteTest ? muterPath : switcherPath;
        const std::wstring exeName = muteTest ? L"一键静音麦克风.exe" : L"一键切换麦克风.exe";
        if (GetFileAttributesW(exePath.c_str()) == INVALID_FILE_ATTRIBUTES) {
            statusText = L"当前目录未找到 " + exeName + L"，请确认所有程序放在同一目录。";
            redraw();
            return;
        }
        HINSTANCE res = ShellExecuteW(nullptr, L"open", exePath.c_str(), nullptr, directory.c_str(), SW_HIDE);
        if (reinterpret_cast<INT_PTR>(res) <= 32) {
            statusText = L"无法启动 " + exeName + L" 进行测试。";
        } else {
            statusText = muteTest ? L"已触发一次真实开麦/闭麦切换！稍后自动刷新静音状态。"
                                  : L"已触发一次真实麦克风切换！稍后自动刷新当前默认设备。";
            SetTimer(window, 12, 380, nullptr);
        }
        redraw();
    }

    void showMonitorMenu(const Gdiplus::RectF& anchor) {
        monitors = sds::enumerateMonitors();
        HMENU menu = CreatePopupMenu();
        AppendMenuW(menu, MF_STRING | (config.notify.monitorTarget == L"secondary_first" ? MF_CHECKED : 0),
                    1, L"自动 · 副屏优先（推荐，游戏零干扰）");
        AppendMenuW(menu, MF_STRING | (config.notify.monitorTarget == L"primary" ? MF_CHECKED : 0),
                    2, L"主显示器");
        AppendMenuW(menu, MF_STRING | (config.notify.monitorTarget == L"cursor" ? MF_CHECKED : 0),
                    3, L"鼠标指针所在屏幕");
        if (!monitors.empty()) AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
        for (size_t i = 0; i < monitors.size(); ++i) {
            UINT flags = MF_STRING;
            if (CompareStringOrdinal(config.notify.monitorTarget.c_str(), -1, monitors[i].deviceName.c_str(), -1, TRUE) == CSTR_EQUAL) {
                flags |= MF_CHECKED;
            }
            AppendMenuW(menu, flags, UINT(100 + i), monitors[i].label().c_str());
        }
        POINT pt{int(anchor.X), int(anchor.Y + anchor.Height + 4)};
        ClientToScreen(window, &pt);
        int cmd = TrackPopupMenuEx(menu, TPM_RETURNCMD | TPM_NONOTIFY | TPM_LEFTALIGN | TPM_TOPALIGN,
                                   pt.x, pt.y, window, nullptr);
        DestroyMenu(menu);
        if (cmd == 1) config.notify.monitorTarget = L"secondary_first";
        else if (cmd == 2) config.notify.monitorTarget = L"primary";
        else if (cmd == 3) config.notify.monitorTarget = L"cursor";
        else if (cmd >= 100 && size_t(cmd - 100) < monitors.size()) {
            config.notify.monitorTarget = monitors[cmd - 100].deviceName;
        } else return;
        save(L"已更新 OSD 目标屏幕：" + currentMonitorLabel());
    }

    std::wstring currentMonitorLabel() const {
        if (config.notify.monitorTarget == L"secondary_first") {
            sds::MonitorInfo resolved = sds::selectTargetMonitor(L"secondary_first");
            return L"自动 · 副屏优先（当前 → 显示器 " + std::to_wstring(resolved.index) +
                   (resolved.primary ? L" 主屏）" : L" 副屏）");
        }
        if (config.notify.monitorTarget == L"primary") return L"主显示器";
        if (config.notify.monitorTarget == L"cursor") return L"鼠标指针所在屏幕";
        for (const auto& m : monitors) {
            if (CompareStringOrdinal(m.deviceName.c_str(), -1, config.notify.monitorTarget.c_str(), -1, TRUE) == CSTR_EQUAL) {
                return m.label();
            }
        }
        return config.notify.monitorTarget + L"（当前未连接，将自动回退）";
    }

    void identifySelectedMonitor() {
        auto* job = new IdentifyJob{sds::selectTargetMonitor(config.notify.monitorTarget), config.theme};
        HANDLE h = CreateThread(nullptr, 0, identifyWorker, job, 0, nullptr);
        if (h) CloseHandle(h);
        else delete job;
        statusText = L"已在目标屏幕上闪现识别标识（无焦点、不干扰游戏）。";
        redraw();
    }

    void updateSliderFromX(int sliderId, const Gdiplus::RectF& track, float x) {
        float t = (x - track.X) / std::max(1.0f, track.Width);
        t = std::max(0.0f, std::min(1.0f, t));
        if (sliderId == HIT_SLIDER_VOL) {
            int val = int(std::round((10.0f + t * 190.0f) / 5.0f)) * 5;
            config.sound.volumePercent = std::max(10, std::min(200, val));
        } else if (sliderId == HIT_SLIDER_TRUNC) {
            // 0 = 不截断 (full), 1..95 -> 120..2000ms in 20ms steps
            int step = int(std::round(t * 95.0f));
            config.sound.maxDurationMs = (step == 0) ? 0 : std::min(2000, 100 + step * 20);
        } else if (sliderId == HIT_SLIDER_WAKE) {
            int val = int(std::round((t * 400.0f) / 10.0f)) * 10;
            config.sound.wakeDelayMs = std::max(0, std::min(400, val));
        } else if (sliderId == HIT_SLIDER_DURATION) {
            int val = int(std::round((600.0f + t * 3400.0f) / 100.0f)) * 100;
            config.notify.durationMs = std::max(600, std::min(4000, val));
        }
        redraw();
    }

    void redraw() {
        if (window) InvalidateRect(window, nullptr, FALSE);
    }

    // ---------- Fluent GDI+ Double-Buffered Paint ----------
    void drawButton(Gdiplus::Graphics& g, const Palette& pal, int id, int param,
                    const Gdiplus::RectF& r, const std::wstring& label,
                    bool primary = false, bool enabled = true) {
        hits.push_back({id, param, r, enabled});
        bool hovered = enabled && (hoverId == id && hoverParam == param);
        float s = scale();
        float rad = 7.0f * s;

        Gdiplus::Color bg, fg, bd;
        if (primary) {
            bg = !enabled ? pal.btnBg : (hovered ? pal.accentHover : pal.accent);
            fg = !enabled ? pal.textMuted : Gdiplus::Color(255, 255, 255, 255);
            bd = bg;
        } else {
            bg = !enabled ? pal.canvas : (hovered ? pal.btnHover : pal.btnBg);
            fg = !enabled ? pal.textMuted : pal.textPrimary;
            bd = hovered ? pal.accent : pal.btnBorder;
        }
        fillRoundRect(g, r, rad, bg);
        if (!primary) strokeRoundRect(g, r, rad, bd, 1.0f);

        Gdiplus::FontFamily fam(L"Microsoft YaHei UI");
        Gdiplus::Font font(&fam, 13.0f * s, primary ? Gdiplus::FontStyleBold : Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
        Gdiplus::StringFormat sf;
        sf.SetAlignment(Gdiplus::StringAlignmentCenter);
        sf.SetLineAlignment(Gdiplus::StringAlignmentCenter);
        sf.SetFormatFlags(Gdiplus::StringFormatFlagsNoWrap);
        Gdiplus::SolidBrush br(fg);
        g.DrawString(label.c_str(), -1, &font, r, &sf, &br);
    }

    void drawSlider(Gdiplus::Graphics& g, const Palette& pal, int id,
                    float x, float y, float w, const std::wstring& title,
                    const std::wstring& valText, const std::wstring& hint, float norm) {
        float s = scale();
        Gdiplus::FontFamily fam(L"Microsoft YaHei UI");
        Gdiplus::Font fTitle(&fam, 13.0f * s, Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
        Gdiplus::Font fVal(&fam, 13.0f * s, Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
        Gdiplus::Font fHint(&fam, 11.5f * s, Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);

        Gdiplus::SolidBrush bPrimary(pal.textPrimary);
        Gdiplus::SolidBrush bAccent(pal.accent);
        Gdiplus::SolidBrush bMuted(pal.textSecondary);

        Gdiplus::StringFormat sfL, sfR;
        sfR.SetAlignment(Gdiplus::StringAlignmentFar);
        g.DrawString(title.c_str(), -1, &fTitle, Gdiplus::RectF(x, y, w * 0.65f, 20.0f * s), &sfL, &bPrimary);
        g.DrawString(valText.c_str(), -1, &fVal, Gdiplus::RectF(x + w * 0.5f, y, w * 0.5f, 20.0f * s), &sfR, &bAccent);
        g.DrawString(hint.c_str(), -1, &fHint, Gdiplus::RectF(x, y + 20.0f * s, w, 18.0f * s), &sfL, &bMuted);

        float trackY = y + 46.0f * s;
        float trackH = 5.0f * s;
        Gdiplus::RectF track(x + 8.0f * s, trackY, w - 16.0f * s, trackH);
        Gdiplus::RectF hitRect(x, trackY - 12.0f * s, w, 28.0f * s);
        hits.push_back({id, 0, hitRect, true});

        fillRoundRect(g, track, trackH * 0.5f, pal.divider);
        float fillW = std::max(trackH, track.Width * std::max(0.0f, std::min(1.0f, norm)));
        fillRoundRect(g, Gdiplus::RectF(track.X, track.Y, fillW, track.Height), trackH * 0.5f, pal.accent);

        bool active = (hoverId == id || draggingSlider == id);
        float thumbR = (active ? 8.5f : 7.0f) * s;
        float tx = track.X + track.Width * std::max(0.0f, std::min(1.0f, norm));
        float ty = track.Y + track.Height * 0.5f;
        Gdiplus::SolidBrush thumbOuter(pal.card);
        Gdiplus::Pen thumbRing(pal.accent, 2.5f * s);
        g.FillEllipse(&thumbOuter, tx - thumbR, ty - thumbR, thumbR * 2.0f, thumbR * 2.0f);
        g.DrawEllipse(&thumbRing, tx - thumbR, ty - thumbR, thumbR * 2.0f, thumbR * 2.0f);
    }

    void drawToggle(Gdiplus::Graphics& g, const Palette& pal, int id, float x, float y, bool on) {
        float s = scale();
        float w = 44.0f * s, h = 24.0f * s;
        Gdiplus::RectF r(x, y, w, h);
        hits.push_back({id, 0, r, true});
        fillRoundRect(g, r, h * 0.5f, on ? pal.accent : pal.divider);
        if (!on) strokeRoundRect(g, r, h * 0.5f, pal.btnBorder, 1.0f);
        float knob = 18.0f * s;
        float kx = on ? (x + w - knob - 3.0f * s) : (x + 3.0f * s);
        float ky = y + (h - knob) * 0.5f;
        Gdiplus::SolidBrush kb(Gdiplus::Color(255, 255, 255, 255));
        g.FillEllipse(&kb, kx, ky, knob, knob);
    }

    void drawMiniBrandIcon(Gdiplus::Graphics& g, float x, float y, float sz) {
        Gdiplus::GraphicsPath p;
        addRoundRect(p, x, y, sz, sz, sz * 0.24f);
        Gdiplus::LinearGradientBrush br(Gdiplus::RectF(x, y, sz, sz),
                                        Gdiplus::Color(255, 186, 230, 253),
                                        Gdiplus::Color(255, 56, 189, 248), 45.0f);
        g.FillPath(&br, &p);

        float k = sz / 32.0f;
        Gdiplus::SolidBrush wb(Gdiplus::Color(255, 255, 255, 255));
        Gdiplus::GraphicsPath cap;
        addRoundRect(cap, x + 12.2f*k, y + 6.5f*k, 7.6f*k, 11.5f*k, 3.8f*k);
        g.FillPath(&wb, &cap);
        Gdiplus::Pen wp(Gdiplus::Color(255, 255, 255, 255), std::max(1.5f, 2.2f * k));
        wp.SetStartCap(Gdiplus::LineCapRound);
        wp.SetEndCap(Gdiplus::LineCapRound);
        g.DrawArc(&wp, x + 9.0f*k, y + 10.0f*k, 14.0f*k, 12.0f*k, 12.0f, 156.0f);
        g.DrawLine(&wp, x + 16.0f*k, y + 22.0f*k, x + 16.0f*k, y + 25.6f*k);
        g.DrawLine(&wp, x + 12.0f*k, y + 25.6f*k, x + 20.0f*k, y + 25.6f*k);
    }

    void paint() {
        PAINTSTRUCT ps{};
        HDC hdc = BeginPaint(window, &ps);
        RECT rc{};
        GetClientRect(window, &rc);
        int W = std::max(1, int(rc.right - rc.left));
        int H = std::max(1, int(rc.bottom - rc.top));

        HDC memDc = CreateCompatibleDC(hdc);
        HBITMAP memBmp = CreateCompatibleBitmap(hdc, W, H);
        HGDIOBJ oldBmp = SelectObject(memDc, memBmp);

        Gdiplus::Graphics g(memDc);
        g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
        g.SetTextRenderingHint(Gdiplus::TextRenderingHintClearTypeGridFit);

        const Palette pal = palette();
        const float s = scale();
        hits.clear();

        // Background canvas + Sidebar + Bottom bar
        const float sideW = 206.0f * s;
        const float bottomH = 58.0f * s;
        g.Clear(pal.canvas);

        Gdiplus::SolidBrush sideBr(pal.sidebar);
        g.FillRectangle(&sideBr, 0.0f, 0.0f, sideW, float(H));
        Gdiplus::Pen divPen(pal.divider, 1.0f);
        g.DrawLine(&divPen, sideW, 0.0f, sideW, float(H));

        // Sidebar brand header
        drawMiniBrandIcon(g, 18.0f * s, 20.0f * s, 34.0f * s);
        Gdiplus::FontFamily fam(L"Microsoft YaHei UI");
        Gdiplus::Font fBrand(&fam, 14.5f * s, Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
        Gdiplus::Font fSub(&fam, 11.0f * s, Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
        Gdiplus::Font fH1(&fam, 20.0f * s, Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
        Gdiplus::Font fCardTitle(&fam, 14.0f * s, Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
        Gdiplus::Font fBody(&fam, 13.0f * s, Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
        Gdiplus::Font fSmall(&fam, 11.5f * s, Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
        Gdiplus::Font fBoldSmall(&fam, 11.5f * s, Gdiplus::FontStyleBold, Gdiplus::UnitPixel);

        Gdiplus::SolidBrush bPrimary(pal.textPrimary);
        Gdiplus::SolidBrush bSecondary(pal.textSecondary);
        Gdiplus::SolidBrush bMuted(pal.textMuted);
        Gdiplus::SolidBrush bAccent(pal.accent);
        Gdiplus::StringFormat sfL, sfC, sfEllipsis;
        sfC.SetAlignment(Gdiplus::StringAlignmentCenter);
        sfC.SetLineAlignment(Gdiplus::StringAlignmentCenter);
        sfEllipsis.SetTrimming(Gdiplus::StringTrimmingEllipsisCharacter);
        sfEllipsis.SetFormatFlags(Gdiplus::StringFormatFlagsNoWrap);
        sfEllipsis.SetLineAlignment(Gdiplus::StringAlignmentCenter);

        g.DrawString(L"一键切换麦克风", -1, &fBrand, Gdiplus::RectF(62.0f * s, 19.0f * s, 136.0f * s, 20.0f * s), &sfL, &bPrimary);
        g.DrawString(L"v1.0 · 零后台版", -1, &fSub, Gdiplus::RectF(62.0f * s, 39.0f * s, 136.0f * s, 16.0f * s), &sfL, &bSecondary);

        // Sidebar Navigation Items
        const wchar_t* navNames[3] = {L"麦克风与静音", L"提示音设置", L"消息与外观"};
        const wchar_t* navSubs[3] = {L"循环 · 静音 · 绑定", L"预设 · MP3 · 音量", L"副屏 OSD · 系统通知"};
        for (int i = 0; i < 3; ++i) {
            Gdiplus::RectF nr(12.0f * s, (78.0f + i * 58.0f) * s, sideW - 24.0f * s, 50.0f * s);
            hits.push_back({HIT_TAB, i, nr, true});
            bool active = (activeTab == i);
            bool hovered = (hoverId == HIT_TAB && hoverParam == i);
            if (active) {
                fillRoundRect(g, nr, 9.0f * s, pal.accentSoft);
                fillRoundRect(g, Gdiplus::RectF(nr.X + 4.0f * s, nr.Y + 12.0f * s, 3.5f * s, nr.Height - 24.0f * s), 2.0f * s, pal.accent);
            } else if (hovered) {
                fillRoundRect(g, nr, 9.0f * s, pal.rowHover);
            }
            Gdiplus::SolidBrush titleB(active ? pal.accent : pal.textPrimary);
            g.DrawString(navNames[i], -1, &fCardTitle, Gdiplus::RectF(nr.X + 16.0f * s, nr.Y + 7.0f * s, nr.Width - 22.0f * s, 20.0f * s), &sfL, &titleB);
            g.DrawString(navSubs[i], -1, &fSmall, Gdiplus::RectF(nr.X + 16.0f * s, nr.Y + 27.0f * s, nr.Width - 22.0f * s, 16.0f * s), &sfL, &bSecondary);
        }

        // Sidebar Hotkey button
        {
            sds::hotkey::AppSpec hkSpec{L"AudioSwitchMic", L"AudioSwitchMicHotkey",
                                        L"麦克风切换 全局快捷键设置", L"一键切换麦克风.exe", L""};
            bool hkRunning = sds::hotkey::isDaemonRunning(hkSpec);
            sds::hotkey::HotkeyConfig hkCfg = sds::hotkey::loadConfig();
            Gdiplus::RectF hkr(12.0f * s, (78.0f + 3 * 58.0f) * s, sideW - 24.0f * s, 50.0f * s);
            hits.push_back({HIT_BTN_HOTKEY, 0, hkr, true});
            bool hovered = (hoverId == HIT_BTN_HOTKEY);
            if (hovered) fillRoundRect(g, hkr, 9.0f * s, pal.rowHover);
            strokeRoundRect(g, hkr, 9.0f * s, hkRunning ? pal.accent : pal.cardBorder, 1.0f);
            Gdiplus::SolidBrush titleB(hkRunning ? pal.accent : pal.textPrimary);
            g.DrawString(L"全局快捷键", -1, &fCardTitle, Gdiplus::RectF(hkr.X + 16.0f * s, hkr.Y + 7.0f * s, hkr.Width - 22.0f * s, 20.0f * s), &sfL, &titleB);
            std::wstring sub = hkRunning ? (L"监听中 · " + sds::hotkey::formatHotkey(hkCfg.vkCode, hkCfg.modifiers)) : L"默认关闭 · 点击绑定";
            g.DrawString(sub.c_str(), -1, &fSmall, Gdiplus::RectF(hkr.X + 16.0f * s, hkr.Y + 27.0f * s, hkr.Width - 22.0f * s, 16.0f * s), &sfEllipsis, &bSecondary);
        }

        // Sidebar footer summary pill
        {
            std::vector<sds::DeviceEntry> entries;
            for (const auto& e : active) entries.push_back(e);
            size_t onlineCycle = sds::resolvedCycle(config, entries).size();
            Gdiplus::RectF infoBox(14.0f * s, float(H) - 102.0f * s, sideW - 28.0f * s, 84.0f * s);
            fillRoundRect(g, infoBox, 10.0f * s, pal.card);
            strokeRoundRect(g, infoBox, 10.0f * s, pal.cardBorder, 1.0f);
            g.DrawString(L"运行架构", -1, &fBoldSmall, Gdiplus::RectF(infoBox.X + 12.0f * s, infoBox.Y + 10.0f * s, infoBox.Width - 24.0f * s, 18.0f * s), &sfL, &bAccent);
            g.DrawString(L"无常驻进程 · 0 闲置占用", -1, &fSmall, Gdiplus::RectF(infoBox.X + 12.0f * s, infoBox.Y + 30.0f * s, infoBox.Width - 24.0f * s, 18.0f * s), &sfL, &bPrimary);
            std::wstring cntLine = L"已选 " + std::to_wstring(onlineCycle) + L" 台 · " + std::to_wstring(monitors.size()) + L" 块显示器";
            g.DrawString(cntLine.c_str(), -1, &fSmall, Gdiplus::RectF(infoBox.X + 12.0f * s, infoBox.Y + 52.0f * s, infoBox.Width - 20.0f * s, 18.0f * s), &sfEllipsis, &bSecondary);
        }

        // Content area coordinates
        const float cx = sideW + 24.0f * s;
        const float cw = std::max(320.0f * s, float(W) - cx - 24.0f * s);
        const float contentBottom = float(H) - bottomH;

        if (activeTab == 0) {
            // ================= PAGE 0: 麦克风与静音 =================
            g.DrawString(L"麦克风循环与静音", -1, &fH1, Gdiplus::RectF(cx, 20.0f * s, cw, 28.0f * s), &sfL, &bPrimary);
            g.DrawString(L"勾选要切换的麦克风，支持别名与单设备浮窗配色；一键静音程序可单独绑定到控制台宏键。", -1, &fSmall,
                         Gdiplus::RectF(cx, 50.0f * s, cw, 20.0f * s), &sfL, &bSecondary);

            float actionBarH = 40.0f * s;
            float macroCardH = 104.0f * s;
            float listTop = 80.0f * s;
            float listH = std::max(130.0f * s, contentBottom - listTop - actionBarH - macroCardH - 32.0f * s);
            Gdiplus::RectF listCard(cx, listTop, cw, listH);
            fillRoundRect(g, listCard, 11.0f * s, pal.card);
            strokeRoundRect(g, listCard, 11.0f * s, pal.cardBorder, 1.0f);

            listViewport = Gdiplus::RectF(listCard.X + 6.0f * s, listCard.Y + 6.0f * s,
                                          listCard.Width - 12.0f * s, listCard.Height - 12.0f * s);
            float rowH = 54.0f * s;
            int totalContentH = int(rows.size() * rowH);
            listMaxScroll = std::max(0, totalContentH - int(listViewport.Height));
            listScroll = std::max(0, std::min(listScroll, listMaxScroll));

            g.SetClip(listViewport);
            if (rows.empty()) {
                g.DrawString(L"未检测到活跃播放设备，请点击下方“刷新设备”。", -1, &fBody, listViewport, &sfC, &bSecondary);
            }
            for (size_t i = 0; i < rows.size(); ++i) {
                float ry = listViewport.Y + float(i) * rowH - float(listScroll);
                if (ry + rowH < listViewport.Y || ry > listViewport.Y + listViewport.Height) continue;
                Gdiplus::RectF rr(listViewport.X + 2.0f * s, ry + 2.0f * s, listViewport.Width - 10.0f * s, rowH - 4.0f * s);
                const auto& row = rows[i];

                bool isSel = (int(i) == selectedRow);
                bool isHov = (hoverId == HIT_DEV_ROW && hoverParam == int(i)) ||
                             (hoverId == HIT_DEV_CHECK && hoverParam == int(i));
                if (isSel) fillRoundRect(g, rr, 8.0f * s, pal.rowSelected);
                else if (isHov) fillRoundRect(g, rr, 8.0f * s, pal.rowHover);

                // Checkbox hit region
                Gdiplus::RectF chk(rr.X + 12.0f * s, rr.Y + (rr.Height - 20.0f * s) * 0.5f, 20.0f * s, 20.0f * s);
                hits.push_back({HIT_DEV_CHECK, int(i), Gdiplus::RectF(rr.X, rr.Y, 44.0f * s, rr.Height), true});
                hits.push_back({HIT_DEV_ROW, int(i), Gdiplus::RectF(rr.X + 44.0f * s, rr.Y, rr.Width - 44.0f * s, rr.Height), true});

                if (row.selected) {
                    fillRoundRect(g, chk, 5.0f * s, pal.accent);
                    Gdiplus::Pen cp(Gdiplus::Color(255, 255, 255, 255), 2.1f * s);
                    cp.SetStartCap(Gdiplus::LineCapRound);
                    cp.SetEndCap(Gdiplus::LineCapRound);
                    cp.SetLineJoin(Gdiplus::LineJoinRound);
                    g.DrawLine(&cp, chk.X + 5.0f * s, chk.Y + 10.5f * s, chk.X + 8.8f * s, chk.Y + 14.2f * s);
                    g.DrawLine(&cp, chk.X + 8.8f * s, chk.Y + 14.2f * s, chk.X + 15.2f * s, chk.Y + 6.5f * s);
                } else {
                    fillRoundRect(g, chk, 5.0f * s, pal.btnBg);
                    strokeRoundRect(g, chk, 5.0f * s, pal.btnBorder, 1.3f * s);
                }

                // Sequence badge
                float seqX = chk.X + 30.0f * s;
                Gdiplus::RectF seqR(seqX, rr.Y + (rr.Height - 22.0f * s) * 0.5f, 26.0f * s, 22.0f * s);
                if (row.selected) {
                    fillRoundRect(g, seqR, 6.0f * s, pal.accentSoft);
                    g.DrawString(std::to_wstring(i + 1).c_str(), -1, &fBoldSmall, seqR, &sfC, &bAccent);
                } else {
                    g.DrawString(L"—", -1, &fSmall, seqR, &sfC, &bMuted);
                }

                // Status badges on the right
                float rightEdge = rr.X + rr.Width - 12.0f * s;
                float statusW = (row.online ? 46.0f : 74.0f) * s;
                Gdiplus::RectF stPill(rightEdge - statusW, rr.Y + (rr.Height - 22.0f * s) * 0.5f, statusW, 22.0f * s);
                fillRoundRect(g, stPill, 11.0f * s, row.online ? pal.okBg : pal.offBg);
                Gdiplus::SolidBrush stFg(row.online ? pal.okFg : pal.offFg);
                g.DrawString(row.online ? L"在线" : L"离线·保留", -1, &fBoldSmall, stPill, &sfC, &stFg);
                rightEdge = stPill.X - 8.0f * s;

                if (row.muted) {
                    float mutW = 54.0f * s;
                    Gdiplus::RectF mutPill(rightEdge - mutW, rr.Y + (rr.Height - 22.0f * s) * 0.5f, mutW, 22.0f * s);
                    fillRoundRect(g, mutPill, 11.0f * s, pal.dark ? Gdiplus::Color(255, 68, 42, 16) : Gdiplus::Color(255, 254, 243, 199));
                    Gdiplus::SolidBrush mutFg(pal.dark ? Gdiplus::Color(255, 252, 211, 77) : Gdiplus::Color(255, 180, 83, 9));
                    g.DrawString(L"已静音", -1, &fBoldSmall, mutPill, &sfC, &mutFg);
                    rightEdge = mutPill.X - 8.0f * s;
                }

                if (row.isDefault) {
                    float defW = 60.0f * s;
                    Gdiplus::RectF defPill(rightEdge - defW, rr.Y + (rr.Height - 22.0f * s) * 0.5f, defW, 22.0f * s);
                    fillRoundRect(g, defPill, 11.0f * s, pal.defBg);
                    Gdiplus::SolidBrush defFg(pal.defFg);
                    g.DrawString(L"当前默认", -1, &fBoldSmall, defPill, &sfC, &defFg);
                    rightEdge = defPill.X - 8.0f * s;
                }

                // Device Name + Optional Color Dot + Optional Subtitle
                float textX = seqX + 36.0f * s;
                BYTE dr = 0, dg = 0, db = 0;
                if (parseHexUi(row.entry.osdColor, dr, dg, db)) {
                    float dotSz = 12.0f * s;
                    float dotY = rr.Y + (rr.Height - dotSz) * 0.5f;
                    Gdiplus::SolidBrush dotBr(Gdiplus::Color(255, dr, dg, db));
                    g.FillEllipse(&dotBr, textX, dotY, dotSz, dotSz);
                    Gdiplus::Pen dotRing(pal.cardBorder, 1.0f);
                    g.DrawEllipse(&dotRing, textX, dotY, dotSz, dotSz);
                    textX += dotSz + 8.0f * s;
                }
                float textW = std::max(40.0f * s, rightEdge - textX);
                Gdiplus::SolidBrush nameBr(row.online ? pal.textPrimary : pal.textMuted);
                if (!row.entry.alias.empty()) {
                    g.DrawString(row.entry.alias.c_str(), -1, &fCardTitle,
                                 Gdiplus::RectF(textX, rr.Y + 6.0f * s, textW, 20.0f * s), &sfEllipsis, &nameBr);
                    std::wstring orig = L"原名：" + row.entry.name;
                    g.DrawString(orig.c_str(), -1, &fSmall,
                                 Gdiplus::RectF(textX, rr.Y + 26.0f * s, textW, 18.0f * s), &sfEllipsis, &bSecondary);
                } else {
                    g.DrawString(row.entry.name.c_str(), -1, &fBody,
                                 Gdiplus::RectF(textX, rr.Y + 4.0f * s, textW, rr.Height - 8.0f * s), &sfEllipsis, &nameBr);
                }
            }
            g.ResetClip();

            // Action button bar
            int selCfgIdx = (selectedRow >= 0 && size_t(selectedRow) < rows.size())
                                ? findConfigIndex(rows[selectedRow].entry.id)
                                : -1;
            float ay = listTop + listH + 12.0f * s;
            float bh = 34.0f * s;
            drawButton(g, pal, HIT_BTN_UP, 0, Gdiplus::RectF(cx, ay, 72.0f * s, bh), L"上移 ↑", false, selCfgIdx > 0);
            drawButton(g, pal, HIT_BTN_DOWN, 0, Gdiplus::RectF(cx + 80.0f * s, ay, 72.0f * s, bh), L"下移 ↓", false, selCfgIdx >= 0 && size_t(selCfgIdx + 1) < config.devices.size());
            drawButton(g, pal, HIT_BTN_ALIAS, 0, Gdiplus::RectF(cx + 160.0f * s, ay, 94.0f * s, bh), L"设置别名…", false, selectedRow >= 0);
            drawButton(g, pal, HIT_BTN_COLOR, 0, Gdiplus::RectF(cx + 262.0f * s, ay, 94.0f * s, bh), L"浮窗配色…", false, selectedRow >= 0);
            drawButton(g, pal, HIT_BTN_REMOVE, 0, Gdiplus::RectF(cx + 364.0f * s, ay, 86.0f * s, bh), L"移出循环", false, selCfgIdx >= 0);
            drawButton(g, pal, HIT_BTN_REFRESH, 0, Gdiplus::RectF(cx + cw - 92.0f * s, ay, 92.0f * s, bh), L"刷新设备", false, true);

            // Macro binding + Mute Scope helper card
            float my = ay + actionBarH + 8.0f * s;
            Gdiplus::RectF macroCard(cx, my, cw, macroCardH);
            fillRoundRect(g, macroCard, 11.0f * s, pal.card);
            strokeRoundRect(g, macroCard, 11.0f * s, pal.cardBorder, 1.0f);

            g.DrawString(L"同步静音循环列表中的所有麦克风（关闭则仅静音当前默认麦）", -1, &fSmall,
                         Gdiplus::RectF(cx + 16.0f * s, my + 14.0f * s, cw - 90.0f * s, 20.0f * s), &sfEllipsis, &bPrimary);
            drawToggle(g, pal, HIT_MUTE_ALL_TOGGLE, cx + cw - 60.0f * s, my + 11.0f * s, config.muteAllInCycle);

            g.DrawLine(&divPen, cx + 14.0f * s, my + 44.0f * s, cx + cw - 14.0f * s, my + 44.0f * s);

            g.DrawString(L"控制台宏键绑定（点击直接复制对应 .exe 路径）", -1, &fBoldSmall,
                         Gdiplus::RectF(cx + 16.0f * s, my + 54.0f * s, cw - 280.0f * s, 18.0f * s), &sfL, &bSecondary);
            g.DrawString(L"切换麦：一键切换麦克风.exe  ·  闭/开麦：一键静音麦克风.exe", -1, &fSmall,
                         Gdiplus::RectF(cx + 16.0f * s, my + 74.0f * s, cw - 280.0f * s, 18.0f * s), &sfEllipsis, &bMuted);

            drawButton(g, pal, HIT_BTN_COPY_PATH, 0,
                       Gdiplus::RectF(cx + cw - 252.0f * s, my + 56.0f * s, 116.0f * s, 34.0f * s), L"复制切换程序", false, true);
            drawButton(g, pal, HIT_BTN_COPY_MUTE_PATH, 0,
                       Gdiplus::RectF(cx + cw - 128.0f * s, my + 56.0f * s, 114.0f * s, 34.0f * s), L"复制静音程序", false, true);

        } else if (activeTab == 1) {
            // ================= PAGE 1: 提示音设置 =================
            g.DrawString(L"提示音设置", -1, &fH1, Gdiplus::RectF(cx, 20.0f * s, cw, 28.0f * s), &sfL, &bPrimary);
            g.DrawString(L"内置多套干脆利落的提示音，也支持直接导入 MP3 / WAV 并按需调节音量、截断时长和蓝牙防吞音。", -1, &fSmall,
                         Gdiplus::RectF(cx, 50.0f * s, cw, 20.0f * s), &sfL, &bSecondary);

            // Card 1: Enable & Preset selector
            Gdiplus::RectF c1(cx, 82.0f * s, cw, 184.0f * s);
            fillRoundRect(g, c1, 11.0f * s, pal.card);
            strokeRoundRect(g, c1, 11.0f * s, pal.cardBorder, 1.0f);

            g.DrawString(L"切换后播放提示音", -1, &fCardTitle, Gdiplus::RectF(cx + 18.0f * s, c1.Y + 16.0f * s, 240.0f * s, 22.0f * s), &sfL, &bPrimary);
            drawToggle(g, pal, HIT_SOUND_TOGGLE, cx + cw - 62.0f * s, c1.Y + 15.0f * s, config.sound.enabled);

            struct PresetDesc { sds::TonePreset p; const wchar_t* name; const wchar_t* desc; };
            const PresetDesc presets[5] = {
                {sds::TonePreset::CrispDouble,  L"清脆双音", L"推荐 · 185ms"},
                {sds::TonePreset::MinimalClick, L"极简短促", L"利落 · 100ms"},
                {sds::TonePreset::GamingPulse,  L"电竞脉冲", L"急促 · 150ms"},
                {sds::TonePreset::SoftChime,    L"柔和轻音", L"不刺耳 · 230ms"},
                {sds::TonePreset::CustomFile,   L"自定义音频", L"MP3 / WAV"}
            };
            float gap = 10.0f * s;
            float pw = (cw - 36.0f * s - gap * 4.0f) / 5.0f;
            float py = c1.Y + 54.0f * s;
            float ph = 62.0f * s;
            for (int i = 0; i < 5; ++i) {
                Gdiplus::RectF pr(cx + 18.0f * s + i * (pw + gap), py, pw, ph);
                hits.push_back({HIT_PRESET, int(presets[i].p), pr, true});
                bool sel = (config.sound.preset == presets[i].p);
                bool hov = (hoverId == HIT_PRESET && hoverParam == int(presets[i].p));
                fillRoundRect(g, pr, 9.0f * s, sel ? pal.accentSoft : (hov ? pal.btnHover : pal.btnBg));
                strokeRoundRect(g, pr, 9.0f * s, sel ? pal.accent : pal.btnBorder, sel ? 1.8f : 1.0f);
                Gdiplus::SolidBrush tBr(sel ? pal.accent : pal.textPrimary);
                g.DrawString(presets[i].name, -1, &fCardTitle, Gdiplus::RectF(pr.X + 4.0f * s, pr.Y + 11.0f * s, pr.Width - 8.0f * s, 20.0f * s), &sfC, &tBr);
                g.DrawString(presets[i].desc, -1, &fSmall, Gdiplus::RectF(pr.X + 4.0f * s, pr.Y + 34.0f * s, pr.Width - 8.0f * s, 18.0f * s), &sfC, &bSecondary);
            }

            // Custom file row
            float fy = c1.Y + 132.0f * s;
            g.DrawString(customAudioMeta.c_str(), -1, &fSmall,
                         Gdiplus::RectF(cx + 18.0f * s, fy + 6.0f * s, cw - 175.0f * s, 22.0f * s), &sfEllipsis, &bSecondary);
            drawButton(g, pal, HIT_CHOOSE_AUDIO, 0,
                       Gdiplus::RectF(cx + cw - 144.0f * s, fy, 126.0f * s, 34.0f * s), L"选择音频文件…", false, true);

            // Card 2: DSP Sliders
            Gdiplus::RectF c2(cx, c1.Y + c1.Height + 14.0f * s, cw, 276.0f * s);
            fillRoundRect(g, c2, 11.0f * s, pal.card);
            strokeRoundRect(g, c2, 11.0f * s, pal.cardBorder, 1.0f);

            float sx = cx + 20.0f * s;
            float sw = cw - 40.0f * s;
            float volNorm = float(config.sound.volumePercent - 10) / 190.0f;
            drawSlider(g, pal, HIT_SLIDER_VOL, sx, c2.Y + 14.0f * s, sw,
                       L"提示音音量增益", std::to_wstring(config.sound.volumePercent) + L"%",
                       L"独立调节提示音大小（内置防削波保护，调大不破音）", volNorm);

            float truncNorm = (config.sound.maxDurationMs == 0) ? 0.0f : float(config.sound.maxDurationMs - 100) / 1900.0f;
            std::wstring truncText = (config.sound.maxDurationMs == 0)
                                         ? L"完整播放（不截断）"
                                         : (L"最多 " + std::to_wstring(config.sound.maxDurationMs) + L" ms + 平滑淡出");
            drawSlider(g, pal, HIT_SLIDER_TRUNC, sx, c2.Y + 84.0f * s, sw,
                       L"最长播放截断", truncText,
                       L"拖到最左不截断；设成 300~600ms 可把长音频裁得干脆利落", truncNorm);

            float wakeNorm = float(config.sound.wakeDelayMs) / 400.0f;
            drawSlider(g, pal, HIT_SLIDER_WAKE, sx, c2.Y + 154.0f * s, sw,
                       L"蓝牙 / USB 硬件唤醒缓冲", std::to_wstring(config.sound.wakeDelayMs) + L" ms",
                       L"播放前先发极短静音帧唤醒休眠声卡/耳机，防止开头被吞音", wakeNorm);

            drawButton(g, pal, HIT_BTN_AUDITION, 0,
                       Gdiplus::RectF(cx + cw - 154.0f * s, c2.Y + 230.0f * s, 134.0f * s, 32.0f * s),
                       L"试听当前提示音", false, !active.empty());

        } else {
            // ================= PAGE 2: 消息与外观 =================
            g.DrawString(L"消息通知与外观", -1, &fH1, Gdiplus::RectF(cx, 18.0f * s, cw, 28.0f * s), &sfL, &bPrimary);
            g.DrawString(L"自由切换副屏无焦点 OSD 浮窗或 Windows 系统通知，全屏打游戏零干扰。", -1, &fSmall,
                         Gdiplus::RectF(cx, 48.0f * s, cw, 18.0f * s), &sfL, &bSecondary);

            // Card 1: Notification Mode (4-way segmented)
            Gdiplus::RectF c1(cx, 74.0f * s, cw, 88.0f * s);
            fillRoundRect(g, c1, 11.0f * s, pal.card);
            strokeRoundRect(g, c1, 11.0f * s, pal.cardBorder, 1.0f);
            g.DrawString(L"切换成功后的消息形式", -1, &fCardTitle, Gdiplus::RectF(cx + 18.0f * s, c1.Y + 12.0f * s, 260.0f * s, 20.0f * s), &sfL, &bPrimary);

            struct ModeOpt { sds::NotifyMode m; const wchar_t* txt; };
            const ModeOpt modes[4] = {
                {sds::NotifyMode::Osd,   L"副屏 OSD 浮窗"},
                {sds::NotifyMode::Toast, L"Windows 系统通知"},
                {sds::NotifyMode::Both,  L"两者同时显示"},
                {sds::NotifyMode::Off,   L"关闭消息"}
            };
            float mw = (cw - 36.0f * s - 24.0f * s) / 4.0f;
            for (int i = 0; i < 4; ++i) {
                Gdiplus::RectF mr(cx + 18.0f * s + i * (mw + 8.0f * s), c1.Y + 42.0f * s, mw, 34.0f * s);
                hits.push_back({HIT_NOTIFY_MODE, int(modes[i].m), mr, true});
                bool sel = (config.notify.mode == modes[i].m);
                bool hov = (hoverId == HIT_NOTIFY_MODE && hoverParam == int(modes[i].m));
                fillRoundRect(g, mr, 8.0f * s, sel ? pal.accent : (hov ? pal.btnHover : pal.btnBg));
                if (!sel) strokeRoundRect(g, mr, 8.0f * s, pal.btnBorder, 1.0f);
                Gdiplus::SolidBrush mb(sel ? Gdiplus::Color(255, 255, 255, 255) : pal.textPrimary);
                g.DrawString(modes[i].txt, -1, &fBody, mr, &sfC, &mb);
            }

            // Card 2: Monitor & OSD Position + Duration
            Gdiplus::RectF c2(cx, 174.0f * s, cw, 214.0f * s);
            fillRoundRect(g, c2, 11.0f * s, pal.card);
            strokeRoundRect(g, c2, 11.0f * s, pal.cardBorder, 1.0f);

            g.DrawString(L"OSD 目标屏幕（避免遮挡主屏游戏）", -1, &fCardTitle,
                         Gdiplus::RectF(cx + 18.0f * s, c2.Y + 12.0f * s, cw - 36.0f * s, 20.0f * s), &sfL, &bPrimary);

            // Custom Monitor Dropdown Pill + Identify button
            Gdiplus::RectF dropR(cx + 18.0f * s, c2.Y + 38.0f * s, cw - 150.0f * s, 34.0f * s);
            hits.push_back({HIT_MON_DROPDOWN, 0, dropR, true});
            bool dropHov = (hoverId == HIT_MON_DROPDOWN);
            fillRoundRect(g, dropR, 8.0f * s, dropHov ? pal.btnHover : pal.btnBg);
            strokeRoundRect(g, dropR, 8.0f * s, dropHov ? pal.accent : pal.btnBorder, 1.0f);
            std::wstring monTxt = currentMonitorLabel();
            g.DrawString(monTxt.c_str(), -1, &fBody,
                         Gdiplus::RectF(dropR.X + 12.0f * s, dropR.Y, dropR.Width - 34.0f * s, dropR.Height),
                         &sfEllipsis, &bPrimary);
            g.DrawString(L"▾", -1, &fBody, Gdiplus::RectF(dropR.X + dropR.Width - 26.0f * s, dropR.Y, 20.0f * s, dropR.Height), &sfC, &bSecondary);

            drawButton(g, pal, HIT_MON_IDENTIFY, 0,
                       Gdiplus::RectF(dropR.X + dropR.Width + 10.0f * s, c2.Y + 38.0f * s, 104.0f * s, 34.0f * s),
                       L"识别屏幕", false, true);

            // Left half: Visual 7-position monitor selector (including 正中); Right half: Duration + Custom Drag
            float splitY = c2.Y + 80.0f * s;
            float leftW = 246.0f * s;
            g.DrawString(L"OSD 弹出位置（含正中）", -1, &fBoldSmall, Gdiplus::RectF(cx + 18.0f * s, splitY, leftW, 18.0f * s), &sfL, &bSecondary);

            Gdiplus::RectF screenBox(cx + 18.0f * s, splitY + 20.0f * s, leftW, 102.0f * s);
            fillRoundRect(g, screenBox, 9.0f * s, pal.canvas);
            strokeRoundRect(g, screenBox, 9.0f * s, pal.cardBorder, 1.2f);

            struct PosBtn { sds::OsdPosition pos; const wchar_t* label; int col; int row; };
            const PosBtn posBtns[7] = {
                {sds::OsdPosition::TopLeft,      L"左上", 0, 0},
                {sds::OsdPosition::TopCenter,    L"顶中", 1, 0},
                {sds::OsdPosition::TopRight,     L"右上", 2, 0},
                {sds::OsdPosition::Center,       L"正中", 1, 1},
                {sds::OsdPosition::BottomLeft,   L"左下", 0, 2},
                {sds::OsdPosition::BottomCenter, L"底中", 1, 2},
                {sds::OsdPosition::BottomRight,  L"右下", 2, 2}
            };
            float cellW = (screenBox.Width - 24.0f * s) / 3.0f;
            float cellH = 26.0f * s;
            for (const auto& pbItem : posBtns) {
                Gdiplus::RectF pr(screenBox.X + 8.0f * s + pbItem.col * (cellW + 4.0f * s),
                                  screenBox.Y + 7.0f * s + pbItem.row * (cellH + 5.0f * s), cellW, cellH);
                int idx = int(pbItem.pos);
                hits.push_back({HIT_OSD_POS, idx, pr, true});
                bool sel = (config.notify.position == pbItem.pos);
                bool hov = (hoverId == HIT_OSD_POS && hoverParam == idx);
                fillRoundRect(g, pr, 6.0f * s, sel ? pal.accent : (hov ? pal.btnHover : pal.card));
                if (!sel) strokeRoundRect(g, pr, 6.0f * s, pal.btnBorder, 1.0f);
                Gdiplus::SolidBrush pb(sel ? Gdiplus::Color(255, 255, 255, 255) : pal.textPrimary);
                g.DrawString(pbItem.label, -1, &fSmall, pr, &sfC, &pb);
            }

            // Right half: Duration slider + Interactive Drag-to-Place button
            float durX = cx + 18.0f * s + leftW + 22.0f * s;
            float durW = std::max(140.0f * s, cw - leftW - 58.0f * s);
            float durNorm = float(config.notify.durationMs - 600) / 3400.0f;
            wchar_t durBuf[32]{};
            swprintf(durBuf, 32, L"%.1f 秒", config.notify.durationMs / 1000.0);
            drawSlider(g, pal, HIT_SLIDER_DURATION, durX, splitY + 4.0f * s, durW,
                       L"OSD 停留时长", durBuf,
                       L"停留结束后平滑淡出并彻底退出进程", durNorm);

            bool isCustomPos = (config.notify.position == sds::OsdPosition::Custom);
            std::wstring dragLabel = isCustomPos
                ? (L"自定义位置 (" + std::to_wstring(int(std::round(config.notify.customX / 10.0))) + L"%, " +
                   std::to_wstring(int(std::round(config.notify.customY / 10.0))) + L"%) · 重新拖拽")
                : L"自由拖拽自定义位置…";
            drawButton(g, pal, HIT_OSD_DRAG_PICK, 0,
                       Gdiplus::RectF(durX, splitY + 86.0f * s, durW, 34.0f * s),
                       dragLabel, isCustomPos, true);

            // Card 3: Custom text templates & Theme
            Gdiplus::RectF c3(cx, 400.0f * s, cw, 138.0f * s);
            fillRoundRect(g, c3, 11.0f * s, pal.card);
            strokeRoundRect(g, c3, 11.0f * s, pal.cardBorder, 1.0f);

            g.DrawString(L"自定义文案与界面主题", -1, &fCardTitle,
                         Gdiplus::RectF(cx + 18.0f * s, c3.Y + 12.0f * s, cw - 36.0f * s, 20.0f * s), &sfL, &bPrimary);
            float halfW = (cw - 52.0f * s) * 0.5f;
            float eY = c3.Y + 50.0f * s;
            g.DrawString(L"消息标题", -1, &fSmall, Gdiplus::RectF(cx + 18.0f * s, c3.Y + 32.0f * s, halfW, 16.0f * s), &sfL, &bSecondary);
            g.DrawString(L"内容模板（{name}、{raw}、{volume}、{index}/{total}）", -1, &fSmall,
                         Gdiplus::RectF(cx + 18.0f * s + halfW + 16.0f * s, c3.Y + 32.0f * s, halfW, 16.0f * s), &sfL, &bSecondary);

            // Crisp clickable GDI+ input fields (opens themed modal editor with IME support)
            Gdiplus::RectF box1(cx + 18.0f * s, eY, halfW, 34.0f * s);
            Gdiplus::RectF box2(cx + 18.0f * s + halfW + 16.0f * s, eY, halfW, 34.0f * s);
            hits.push_back({HIT_EDIT_TITLE, 0, box1, true});
            hits.push_back({HIT_EDIT_BODY, 0, box2, true});
            bool h1 = (hoverId == HIT_EDIT_TITLE);
            bool h2 = (hoverId == HIT_EDIT_BODY);

            fillRoundRect(g, box1, 7.0f * s, h1 ? pal.btnHover : pal.btnBg);
            strokeRoundRect(g, box1, 7.0f * s, h1 ? pal.accent : pal.btnBorder, h1 ? 1.4f : 1.0f);
            std::wstring titleShow = config.notify.title.empty() ? L"（默认：已切换音频设备）" : config.notify.title;
            g.DrawString(titleShow.c_str(), -1, &fBody,
                         Gdiplus::RectF(box1.X + 12.0f * s, box1.Y, box1.Width - 52.0f * s, box1.Height),
                         &sfEllipsis, config.notify.title.empty() ? &bMuted : &bPrimary);
            g.DrawString(L"编辑", -1, &fSmall,
                         Gdiplus::RectF(box1.X + box1.Width - 42.0f * s, box1.Y, 34.0f * s, box1.Height),
                         &sfC, &bAccent);

            fillRoundRect(g, box2, 7.0f * s, h2 ? pal.btnHover : pal.btnBg);
            strokeRoundRect(g, box2, 7.0f * s, h2 ? pal.accent : pal.btnBorder, h2 ? 1.4f : 1.0f);
            std::wstring bodyShow = config.notify.bodyTemplate.empty() ? L"{name}" : config.notify.bodyTemplate;
            g.DrawString(bodyShow.c_str(), -1, &fBody,
                         Gdiplus::RectF(box2.X + 12.0f * s, box2.Y, box2.Width - 52.0f * s, box2.Height),
                         &sfEllipsis, &bPrimary);
            g.DrawString(L"编辑", -1, &fSmall,
                         Gdiplus::RectF(box2.X + box2.Width - 42.0f * s, box2.Y, 34.0f * s, box2.Height),
                         &sfC, &bAccent);

            // Theme 3-way segmented control
            float ty = eY + 42.0f * s;
            g.DrawString(L"主题风格：", -1, &fBoldSmall, Gdiplus::RectF(cx + 18.0f * s, ty + 6.0f * s, 74.0f * s, 20.0f * s), &sfL, &bSecondary);
            const wchar_t* themeNames[3] = {L"跟随系统", L"清爽浅色", L"现代深色"};
            float tw = 96.0f * s;
            for (int i = 0; i < 3; ++i) {
                Gdiplus::RectF tr(cx + 96.0f * s + i * (tw + 8.0f * s), ty, tw, 30.0f * s);
                hits.push_back({HIT_THEME_MODE, i, tr, true});
                bool sel = (int(config.theme) == i);
                bool hov = (hoverId == HIT_THEME_MODE && hoverParam == i);
                fillRoundRect(g, tr, 7.0f * s, sel ? pal.accent : (hov ? pal.btnHover : pal.btnBg));
                if (!sel) strokeRoundRect(g, tr, 7.0f * s, pal.btnBorder, 1.0f);
                Gdiplus::SolidBrush tb(sel ? Gdiplus::Color(255, 255, 255, 255) : pal.textPrimary);
                g.DrawString(themeNames[i], -1, &fSmall, tr, &sfC, &tb);
            }
        }

        // Bottom persistent bar
        Gdiplus::SolidBrush botBr(pal.card);
        g.FillRectangle(&botBr, sideW + 1.0f, contentBottom, float(W) - sideW, bottomH);
        g.DrawLine(&divPen, sideW, contentBottom, float(W), contentBottom);

        float btnW1 = 108.0f * s, btnW2 = 102.0f * s, btnW3 = 106.0f * s;
        float rightBtnsX = float(W) - 24.0f * s - btnW1 - btnW2 - btnW3 - 16.0f * s;
        g.DrawString(statusText.c_str(), -1, &fSmall,
                     Gdiplus::RectF(cx, contentBottom + 8.0f * s, std::max(80.0f * s, rightBtnsX - cx - 12.0f * s), bottomH - 16.0f * s),
                     &sfEllipsis, &bSecondary);

        drawButton(g, pal, HIT_BTN_PREVIEW_ALL, 0,
                   Gdiplus::RectF(rightBtnsX, contentBottom + 12.0f * s, btnW1, 34.0f * s),
                   L"测试完整效果", false, true);
        drawButton(g, pal, HIT_BTN_MUTE_NOW, 0,
                   Gdiplus::RectF(rightBtnsX + btnW1 + 8.0f * s, contentBottom + 12.0f * s, btnW2, 34.0f * s),
                   L"一键静音测试", false, true);
        drawButton(g, pal, HIT_BTN_SWITCH_NOW, 0,
                   Gdiplus::RectF(rightBtnsX + btnW1 + btnW2 + 16.0f * s, contentBottom + 12.0f * s, btnW3, 34.0f * s),
                   L"立即切换一次", true, true);

        BitBlt(hdc, 0, 0, W, H, memDc, 0, 0, SRCCOPY);
        SelectObject(memDc, oldBmp);
        DeleteObject(memBmp);
        DeleteDC(memDc);
        EndPaint(window, &ps);
    }

    const HitRegion* hitTest(float x, float y) const {
        for (auto it = hits.rbegin(); it != hits.rend(); ++it) {
            if (it->enabled && ptInRectF(it->rect, x, y)) return &(*it);
        }
        return nullptr;
    }

    void onMouseMove(float x, float y) {
        if (draggingSlider != HIT_NONE) {
            updateSliderFromX(draggingSlider, dragSliderRect, x);
            return;
        }
        const HitRegion* h = hitTest(x, y);
        int nid = h ? h->id : HIT_NONE;
        int nparam = h ? h->param : 0;
        if (nid != hoverId || nparam != hoverParam) {
            hoverId = nid;
            hoverParam = nparam;
            SetCursor(LoadCursorW(nullptr, nid != HIT_NONE ? IDC_HAND : IDC_ARROW));
            redraw();
        }
    }

    void onLeftDown(float x, float y) {
        const HitRegion* h = hitTest(x, y);
        if (!h) return;

        switch (h->id) {
        case HIT_TAB:
            if (activeTab != h->param) {
                activeTab = h->param;
                syncEditVisibility();
                redraw();
            }
            break;
        case HIT_DEV_CHECK:
            selectedRow = h->param;
            toggleRow(h->param);
            break;
        case HIT_DEV_ROW:
            selectedRow = h->param;
            redraw();
            break;
        case HIT_BTN_UP: moveSelected(-1); break;
        case HIT_BTN_DOWN: moveSelected(1); break;
        case HIT_BTN_ALIAS: editSelectedAlias(); break;
        case HIT_BTN_COLOR: editSelectedColor(h->rect); break;
        case HIT_BTN_REMOVE: removeSelected(); break;
        case HIT_BTN_REFRESH: refreshDevices(true); break;
        case HIT_BTN_COPY_PATH: copyPathToClipboard(switcherPath, L"一键切换麦克风.exe"); break;
        case HIT_BTN_COPY_MUTE_PATH: copyPathToClipboard(muterPath, L"一键静音麦克风.exe"); break;
        case HIT_MUTE_ALL_TOGGLE:
            config.muteAllInCycle = !config.muteAllInCycle;
            save(config.muteAllInCycle ? L"已开启：一键静音将同步静音循环列表中的所有麦克风。"
                                       : L"已设为：一键静音仅作用于当前默认麦克风。");
            break;
        case HIT_SOUND_TOGGLE:
            config.sound.enabled = !config.sound.enabled;
            save();
            break;
        case HIT_PRESET:
            config.sound.preset = static_cast<sds::TonePreset>(h->param);
            if (config.sound.preset == sds::TonePreset::CustomFile && config.sound.customPath.empty()) {
                chooseAudioFile();
            } else {
                save();
            }
            break;
        case HIT_CHOOSE_AUDIO:
            chooseAudioFile();
            break;
        case HIT_SLIDER_VOL:
        case HIT_SLIDER_TRUNC:
        case HIT_SLIDER_WAKE:
        case HIT_SLIDER_DURATION:
            draggingSlider = h->id;
            dragSliderRect = Gdiplus::RectF(h->rect.X + 8.0f * scale(), h->rect.Y, h->rect.Width - 16.0f * scale(), h->rect.Height);
            SetCapture(window);
            updateSliderFromX(draggingSlider, dragSliderRect, x);
            break;
        case HIT_BTN_AUDITION:
            startPreview(true, false);
            break;
        case HIT_NOTIFY_MODE:
            config.notify.mode = static_cast<sds::NotifyMode>(h->param);
            save();
            break;
        case HIT_MON_DROPDOWN:
            showMonitorMenu(h->rect);
            break;
        case HIT_MON_IDENTIFY:
            identifySelectedMonitor();
            break;
        case HIT_OSD_POS:
            config.notify.position = static_cast<sds::OsdPosition>(h->param);
            save();
            break;
        case HIT_OSD_DRAG_PICK: {
            int nx = config.notify.customX, ny = config.notify.customY;
            if (sds::dragPickOsdPosition(window, config.notify, config.theme, nx, ny)) {
                config.notify.position = sds::OsdPosition::Custom;
                config.notify.customX = nx;
                config.notify.customY = ny;
                save(L"已保存自定义 OSD 位置（X " + std::to_wstring(int(std::round(nx / 10.0))) +
                     L"%, Y " + std::to_wstring(int(std::round(ny / 10.0))) + L"%）。");
            }
            break;
        }
        case HIT_THEME_MODE:
            config.theme = static_cast<sds::ThemeMode>(h->param);
            applyTitleBarTheme(window, isDark());
            save();
            break;
        case HIT_EDIT_TITLE: {
            std::wstring val = config.notify.title;
            if (showTextInputDialog(window, dpi, isDark(),
                                    L"自定义消息标题",
                                    L"显示在 OSD 浮窗上方和 Windows 系统通知标题栏。",
                                    L"请输入标题文字：",
                                    L"恢复默认", L"已切换音频设备", val)) {
                config.notify.title = val.empty() ? L"已切换音频设备" : val;
                save(L"已更新消息标题：" + config.notify.title);
            }
            break;
        }
        case HIT_EDIT_BODY: {
            std::wstring val = config.notify.bodyTemplate;
            if (showTextInputDialog(window, dpi, isDark(),
                                    L"自定义消息内容模板",
                                    L"可用占位符：{name} 别名/设备名 · {raw} 原名 · {index}/{total} 序号",
                                    L"例如：已切换至 {name} ({index}/{total})",
                                    L"恢复默认", L"{name}", val)) {
                config.notify.bodyTemplate = val.empty() ? L"{name}" : val;
                save(L"已更新消息内容模板：" + config.notify.bodyTemplate);
            }
            break;
        }
        case HIT_BTN_PREVIEW_ALL:
            startPreview(true, true);
            break;
        case HIT_BTN_MUTE_NOW:
            runRealSwitchTest(true);
            break;
        case HIT_BTN_HOTKEY: {
            sds::hotkey::AppSpec hkSpec{L"AudioSwitchMic", L"AudioSwitchMicHotkey",
                                        L"麦克风切换 全局快捷键设置", L"一键切换麦克风.exe", L""};
            sds::hotkey::showSettingsDialog(window, hkSpec);
            redraw();
            break;
        }
        case HIT_BTN_SWITCH_NOW:
            runRealSwitchTest(false);
            break;
        }
    }

    void onLeftUp() {
        if (draggingSlider != HIT_NONE) {
            draggingSlider = HIT_NONE;
            ReleaseCapture();
            save();
        }
    }

    void onDoubleClick(float x, float y) {
        const HitRegion* h = hitTest(x, y);
        if (h && h->id == HIT_DEV_ROW) {
            toggleRow(h->param);
        }
    }

    void onWheel(int delta) {
        if (activeTab == 0 && listMaxScroll > 0) {
            listScroll -= (delta / WHEEL_DELTA) * px(44.0f);
            listScroll = std::max(0, std::min(listScroll, listMaxScroll));
            redraw();
        }
    }

    ~App() {
        stopActivePreview();
        if (editFont) DeleteObject(editFont);
        if (editBrush) DeleteObject(editBrush);
    }
};

LRESULT CALLBACK windowProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    auto* app = reinterpret_cast<App*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (msg == WM_NCCREATE) {
        app = static_cast<App*>(reinterpret_cast<CREATESTRUCTW*>(lp)->lpCreateParams);
        app->window = hwnd;
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(app));
    }
    if (!app) return DefWindowProcW(hwnd, msg, wp, lp);

    try {
        switch (msg) {
        case WM_CREATE:
            app->create();
            return 0;
        case WM_ERASEBKGND:
            return 1;
        case WM_PAINT:
            app->paint();
            return 0;
        case WM_SIZE:
            app->positionEdits();
            app->redraw();
            return 0;
        case WM_GETMINMAXINFO: {
            auto* info = reinterpret_cast<MINMAXINFO*>(lp);
            info->ptMinTrackSize = {app->px(820.0f), app->px(610.0f)};
            return 0;
        }
        case WM_DPICHANGED: {
            app->dpi = HIWORD(wp);
            app->rebuildEditResources();
            auto* r = reinterpret_cast<RECT*>(lp);
            SetWindowPos(hwnd, nullptr, r->left, r->top, r->right - r->left, r->bottom - r->top,
                         SWP_NOZORDER | SWP_NOACTIVATE);
            app->positionEdits();
            app->redraw();
            return 0;
        }
        case WM_SETTINGCHANGE:
            if (app->config.theme == sds::ThemeMode::Auto) {
                applyTitleBarTheme(hwnd, app->isDark());
                app->rebuildEditResources();
                app->redraw();
            }
            return 0;
        case WM_CTLCOLOREDIT: {
            HDC hdc = reinterpret_cast<HDC>(wp);
            auto pal = app->palette();
            SetTextColor(hdc, pal.editFgRef);
            SetBkColor(hdc, pal.editBgRef);
            return reinterpret_cast<LRESULT>(app->editBrush);
        }
        case WM_COMMAND:
            if (HIWORD(wp) == EN_CHANGE && !app->suppressEditNotify &&
                (LOWORD(wp) == kEditTitleId || LOWORD(wp) == kEditBodyId)) {
                wchar_t buf[256]{};
                if (LOWORD(wp) == kEditTitleId) {
                    GetWindowTextW(app->titleEdit, buf, 256);
                    app->config.notify.title = buf;
                } else {
                    GetWindowTextW(app->bodyEdit, buf, 256);
                    app->config.notify.bodyTemplate = buf;
                }
                app->pendingTextSave = true;
                SetTimer(hwnd, kSaveTimerId, 450, nullptr);
            }
            return 0;
        case WM_TIMER:
            if (wp == kSaveTimerId) {
                KillTimer(hwnd, kSaveTimerId);
                if (app->pendingTextSave) {
                    app->pendingTextSave = false;
                    app->save();
                }
            } else if (wp == kPreviewPollTimerId) {
                if (app->previewThread && WaitForSingleObject(app->previewThread, 0) == WAIT_OBJECT_0) {
                    HRESULT audioHr = app->previewJob ? app->previewJob->audioResult : S_OK;
                    bool playedAudio = app->previewJob && app->previewJob->playAudio;
                    CloseHandle(app->previewThread);
                    app->previewThread = nullptr;
                    app->previewJob.reset();
                    KillTimer(hwnd, kPreviewPollTimerId);
                    app->statusText = (playedAudio && FAILED(audioHr))
                                          ? L"预览结束：当前设备无法播放共享模式提示音，但切换与消息功能正常。"
                                          : L"预览结束。如满意可直接关闭设置窗口（无后台进程）。";
                    app->redraw();
                }
            } else if (wp == 12) {
                KillTimer(hwnd, 12);
                app->refreshDevices(false);
            }
            return 0;
        case WM_MOUSEMOVE:
            app->onMouseMove(float(short(LOWORD(lp))), float(short(HIWORD(lp))));
            return 0;
        case WM_LBUTTONDOWN:
            app->onLeftDown(float(short(LOWORD(lp))), float(short(HIWORD(lp))));
            return 0;
        case WM_LBUTTONUP:
            app->onLeftUp();
            return 0;
        case WM_LBUTTONDBLCLK:
            app->onDoubleClick(float(short(LOWORD(lp))), float(short(HIWORD(lp))));
            return 0;
        case WM_MOUSEWHEEL:
            app->onWheel(GET_WHEEL_DELTA_WPARAM(wp));
            return 0;
        case WM_CLOSE:
            if (app->pendingTextSave) {
                app->pendingTextSave = false;
                app->save();
            }
            app->stopActivePreview();
            DestroyWindow(hwnd);
            return 0;
        case WM_DESTROY:
            PostQuitMessage(0);
            return 0;
        }
    } catch (...) {
        app->statusText = L"操作出现异常，请点击刷新设备后重试。";
        app->redraw();
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

UINT primaryMonitorDpi() {
    POINT pt{0, 0};
    HMONITOR mon = MonitorFromPoint(pt, MONITOR_DEFAULTTOPRIMARY);
    using GetDpiForMonitorFn = HRESULT(WINAPI*)(HMONITOR, int, UINT*, UINT*);
    HMODULE shcore = LoadLibraryW(L"shcore.dll");
    if (shcore) {
        FARPROC p = GetProcAddress(shcore, "GetDpiForMonitor");
        GetDpiForMonitorFn fn = nullptr;
        if (p) std::memcpy(&fn, &p, sizeof(fn));
        UINT dx = 96, dy = 96;
        if (fn && SUCCEEDED(fn(mon, 0, &dx, &dy)) && dx >= 72) {
            FreeLibrary(shcore);
            return dx;
        }
        FreeLibrary(shcore);
    }
    return 96;
}

} // namespace

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int) {
    SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX | SEM_NOOPENFILEERRORBOX);
    sds::Handle mutex(CreateMutexW(nullptr, TRUE, L"Local\\OneClickMicSwitcher.Config.v1"));
    if (!mutex) return 1;
    if (GetLastError() == ERROR_ALREADY_EXISTS) {
        HWND other = FindWindowW(kWindowClass, nullptr);
        if (other) {
            ShowWindow(other, SW_RESTORE);
            SetForegroundWindow(other);
        }
        return 0;
    }

    HRESULT hr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    if (FAILED(hr)) return 1;

    int result = 0;
    {
        GdiplusGuard gdip;
        App app;

        HICON bigIcon = static_cast<HICON>(LoadImageW(instance, MAKEINTRESOURCEW(sds::kAppIconId),
                                                      IMAGE_ICON, 48, 48, LR_DEFAULTCOLOR));
        HICON smallIcon = static_cast<HICON>(LoadImageW(instance, MAKEINTRESOURCEW(sds::kAppIconId),
                                                        IMAGE_ICON, 16, 16, LR_DEFAULTCOLOR));

        WNDCLASSEXW wc{};
        wc.cbSize = sizeof(wc);
        wc.style = CS_DBLCLKS;
        wc.lpfnWndProc = windowProc;
        wc.hInstance = instance;
        wc.lpszClassName = kWindowClass;
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.hIcon = bigIcon ? bigIcon : LoadIconW(nullptr, IDI_APPLICATION);
        wc.hIconSm = smallIcon ? smallIcon : wc.hIcon;
        RegisterClassExW(&wc);

        // Compute proper DPI-scaled initial window size (fixes v1 high-DPI initial size bug!)
        UINT initDpi = primaryMonitorDpi();
        int initW = MulDiv(920, int(initDpi), 96);
        int initH = MulDiv(650, int(initDpi), 96);
        int sx = GetSystemMetrics(SM_CXSCREEN);
        int sy = GetSystemMetrics(SM_CYSCREEN);
        int initX = std::max(20, (sx - initW) / 2);
        int initY = std::max(20, (sy - initH) / 2);

        HWND window = CreateWindowExW(0, kWindowClass, L"一键切换麦克风 · 配置",
                                      WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN, initX, initY, initW, initH,
                                      nullptr, nullptr, instance, &app);
        if (!window) {
            result = 1;
        } else {
            ShowWindow(window, SW_SHOW);
            UpdateWindow(window);
            MSG msg{};
            while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
                TranslateMessage(&msg);
                DispatchMessageW(&msg);
            }
        }
        if (bigIcon) DestroyIcon(bigIcon);
        if (smallIcon) DestroyIcon(smallIcon);
    }

    CoUninitialize();
    return result;
}
