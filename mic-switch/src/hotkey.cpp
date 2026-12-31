#include "hotkey.h"
#include "core.h"
#include <shellapi.h>
#include <algorithm>
#include <atomic>
#include <vector>
#include <cstdio>

namespace sds {
namespace hotkey {
namespace {

constexpr int kIdChkEnabled   = 2001;
constexpr int kIdTxtKey       = 2002;
constexpr int kIdBtnRecord    = 2003;
constexpr int kIdBtnClear     = 2004;
constexpr int kIdChkAutoStart = 2005;
constexpr int kIdLblHint      = 2006;
constexpr int kIdLblStatus    = 2007;
constexpr int kIdBtnSave      = 2008;
constexpr int kIdBtnClose     = 2009;

HHOOK gHook = nullptr;
HotkeyConfig gActiveCfg{};
AppSpec gActiveSpec{};
bool gAppsDown = false;
bool gAppsUsedAsMod = false;
ULONGLONG gLastFireTick = 0;

std::wstring mutexName(const AppSpec& spec) {
    return std::wstring(L"Local\\") + spec.appId + L"_HotkeyDaemon_Mutex";
}
std::wstring stopEventName(const AppSpec& spec) {
    return std::wstring(L"Local\\") + spec.appId + L"_HotkeyDaemon_Stop";
}
std::wstring targetExeFullPath(const AppSpec& spec) {
    return sds::exeDirectory() + L"\\" + spec.targetExeName;
}

int readIntField(const std::string& content, const char* key, int defVal) {
    std::string k = std::string(key) + "=";
    size_t pos = content.find(k);
    if (pos == std::string::npos) return defVal;
    return atoi(content.c_str() + pos + k.size());
}

std::wstring formatVkName(int vk) {
    if (vk == kVkApps) return L"Menu (菜单键)";
    if (vk >= 0x70 && vk <= 0x87) return L"F" + std::to_wstring(vk - 0x6F);
    if (vk >= 0x41 && vk <= 0x5A) return std::wstring(1, wchar_t(vk));
    if (vk >= 0x30 && vk <= 0x39) return std::wstring(1, wchar_t(vk));
    if (vk >= 0x60 && vk <= 0x69) return L"Num" + std::to_wstring(vk - 0x60);
    switch (vk) {
    case 0x13: return L"Pause";
    case 0x14: return L"CapsLock";
    case 0x20: return L"Space";
    case 0x21: return L"PageUp";
    case 0x22: return L"PageDown";
    case 0x23: return L"End";
    case 0x24: return L"Home";
    case 0x25: return L"Left";
    case 0x26: return L"Up";
    case 0x27: return L"Right";
    case 0x28: return L"Down";
    case 0x2C: return L"PrintScreen";
    case 0x2D: return L"Insert";
    case 0x2E: return L"Delete";
    case 0x6A: return L"Num*";
    case 0x6B: return L"Num+";
    case 0x6D: return L"Num-";
    case 0x6E: return L"Num.";
    case 0x6F: return L"Num/";
    case 0x90: return L"NumLock";
    case 0x91: return L"ScrollLock";
    case 0x09: return L"Tab";
    case 0x08: return L"Backspace";
    case 0x0D: return L"Enter";
    case 0x1B: return L"Esc";
    case 0xBA: return L";";
    case 0xBB: return L"=";
    case 0xBC: return L",";
    case 0xBD: return L"-";
    case 0xBE: return L".";
    case 0xBF: return L"/";
    case 0xC0: return L"`";
    case 0xDB: return L"[";
    case 0xDC: return L"\\";
    case 0xDD: return L"]";
    case 0xDE: return L"'";
    default: {
        wchar_t buf[64]{};
        UINT sc = MapVirtualKeyW(UINT(vk), MAPVK_VK_TO_VSC);
        if (sc && GetKeyNameTextW(LONG(sc << 16), buf, 63) > 0) return buf;
        return L"VK_" + std::to_wstring(vk);
    }
    }
}

int currentSystemMods() {
    int m = 0;
    if (GetAsyncKeyState(VK_CONTROL) & 0x8000) m |= kModCtrl;
    if (GetAsyncKeyState(VK_MENU) & 0x8000)    m |= kModAlt;
    if (GetAsyncKeyState(VK_SHIFT) & 0x8000)   m |= kModShift;
    if ((GetAsyncKeyState(VK_LWIN) & 0x8000) || (GetAsyncKeyState(VK_RWIN) & 0x8000)) m |= kModWin;
    if (gAppsDown) m |= kModApps;
    return m;
}

void fireAction() {
    ULONGLONG now = GetTickCount64();
    if (now - gLastFireTick < 250) return;
    gLastFireTick = now;

    std::wstring exe = targetExeFullPath(gActiveSpec);
    std::wstring dir = sds::exeDirectory();
    std::wstring args = gActiveSpec.targetArgs ? gActiveSpec.targetArgs : L"";
    std::wstring cmd = L"\"" + exe + L"\"" + (args.empty() ? L"" : L" " + args);
    STARTUPINFOW si{};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi{};
    if (CreateProcessW(exe.c_str(), cmd.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, dir.c_str(), &si, &pi)) {
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
    }
}

LRESULT CALLBACK hookProc(int nCode, WPARAM wParam, LPARAM lParam) {
    if (nCode >= 0) {
        const auto* kb = reinterpret_cast<const KBDLLHOOKSTRUCT*>(lParam);
        bool injected = (kb->flags & LLKHF_INJECTED) != 0;
        if (!injected) {
            bool isDown = (wParam == WM_KEYDOWN || wParam == WM_SYSKEYDOWN);
            bool isUp   = (wParam == WM_KEYUP   || wParam == WM_SYSKEYUP);
            int vk = int(kb->vkCode);
            if (vk == kVkApps) {
                if (isDown) {
                    if (!gAppsDown) { gAppsDown = true; gAppsUsedAsMod = false; }
                    if ((gActiveCfg.modifiers == 0 && gActiveCfg.vkCode == kVkApps) ||
                        (gActiveCfg.modifiers & kModApps)) {
                        return 1;
                    }
                } else if (isUp) {
                    bool wasUsed = gAppsUsedAsMod;
                    gAppsDown = false;
                    gAppsUsedAsMod = false;
                    if (gActiveCfg.modifiers == 0 && gActiveCfg.vkCode == kVkApps) {
                        if (!wasUsed) fireAction();
                        return 1;
                    }
                    if ((gActiveCfg.modifiers & kModApps) && wasUsed) return 1;
                }
            } else if (isDown) {
                if (gAppsDown) gAppsUsedAsMod = true;
                if (vk == gActiveCfg.vkCode && currentSystemMods() == gActiveCfg.modifiers) {
                    fireAction();
                    return 1;
                }
            }
        }
    }
    return CallNextHookEx(gHook, nCode, wParam, lParam);
}

struct StopWatchCtx {
    HANDLE stopEvent = nullptr;
    DWORD mainThreadId = 0;
};

DWORD WINAPI stopWatcher(LPVOID param) {
    auto* ctx = static_cast<StopWatchCtx*>(param);
    WaitForSingleObject(ctx->stopEvent, INFINITE);
    PostThreadMessageW(ctx->mainThreadId, WM_QUIT, 0, 0);
    return 0;
}

struct DlgState {
    AppSpec spec{};
    HotkeyConfig cfg{};
    int pendingVk = 0;
    int pendingMods = 0;
    bool recording = false;
    bool recAppsDown = false;
    HWND lblTitle = nullptr;
    HWND chkEnabled = nullptr;
    HWND lblKey = nullptr;
    HWND txtKey = nullptr;
    HWND btnRecord = nullptr;
    HWND btnClear = nullptr;
    HWND chkAutoStart = nullptr;
    HWND lblHint = nullptr;
    HWND lblStatus = nullptr;
    HWND btnSave = nullptr;
    HWND btnClose = nullptr;
    HFONT font = nullptr;
    HFONT fontBold = nullptr;
    HFONT fontSmall = nullptr;
    float scale = 1.0f;
    bool done = false;
    int S(int px) const { return int(px * scale + 0.5f); }
};

void layoutDlg(DlgState* st, HWND hwnd) {
    RECT rc{};
    GetClientRect(hwnd, &rc);
    int cw = rc.right - rc.left;
    int ch = rc.bottom - rc.top;
    int pad = st->S(24);
    int inner = std::max(st->S(420), cw - pad * 2);

    MoveWindow(st->lblTitle, pad, st->S(18), inner, st->S(28), TRUE);
    MoveWindow(st->chkEnabled, pad, st->S(54), inner, st->S(28), TRUE);

    int keyY = st->S(96);
    int lblKeyW = st->S(84);
    int btnRecW = st->S(100);
    int btnClrW = st->S(72);
    int gap = st->S(10);
    int editW = std::max(st->S(160), inner - lblKeyW - btnRecW - btnClrW - gap * 3);
    int rowH = st->S(34);
    MoveWindow(st->lblKey, pad, keyY + st->S(5), lblKeyW, st->S(26), TRUE);
    MoveWindow(st->txtKey, pad + lblKeyW + gap, keyY, editW, rowH, TRUE);
    MoveWindow(st->btnRecord, pad + lblKeyW + gap + editW + gap, keyY - st->S(1), btnRecW, rowH + st->S(2), TRUE);
    MoveWindow(st->btnClear, pad + lblKeyW + gap + editW + gap + btnRecW + gap, keyY - st->S(1), btnClrW, rowH + st->S(2), TRUE);

    int hintY = keyY + rowH + st->S(12);
    int bottomBtnY = std::max(hintY + st->S(110), ch - pad - st->S(38));
    int statusY = bottomBtnY - st->S(32);
    int autoY = statusY - st->S(34);
    int hintH = std::max(st->S(38), autoY - hintY - st->S(8));

    MoveWindow(st->lblHint, pad, hintY, inner, hintH, TRUE);
    MoveWindow(st->chkAutoStart, pad, autoY, inner, st->S(26), TRUE);
    MoveWindow(st->lblStatus, pad, statusY, inner, st->S(24), TRUE);

    int bCloseW = st->S(92);
    int bSaveW = st->S(124);
    MoveWindow(st->btnClose, cw - pad - bCloseW, bottomBtnY, bCloseW, st->S(38), TRUE);
    MoveWindow(st->btnSave, cw - pad - bCloseW - gap - bSaveW, bottomBtnY, bSaveW, st->S(38), TRUE);
}

void refreshDlgStatus(DlgState* st) {
    bool running = isDaemonRunning(st->spec);
    SetWindowTextW(st->lblStatus, running
        ? L"当前状态：后台监听运行中（按 Esc 可取消录制）"
        : L"当前状态：监听已关闭（0 内存 / 0 CPU 占用）");
}

LRESULT CALLBACK dlgProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    auto* st = reinterpret_cast<DlgState*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    switch (msg) {
    case WM_CREATE: {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lp);
        st = static_cast<DlgState*>(cs->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(st));
        st->font = CreateFontW(-st->S(14), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Microsoft YaHei UI");
        st->fontBold = CreateFontW(-st->S(17), 0, 0, 0, FW_BOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Microsoft YaHei UI");
        st->fontSmall = CreateFontW(-st->S(12), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Microsoft YaHei UI");

        st->lblTitle = CreateWindowExW(0, L"STATIC", L"全局快捷键绑定（可选 · 默认关闭）", WS_CHILD | WS_VISIBLE, 0, 0, 10, 10, hwnd, nullptr, nullptr, nullptr);
        SendMessageW(st->lblTitle, WM_SETFONT, WPARAM(st->fontBold), TRUE);

        st->chkEnabled = CreateWindowExW(0, L"BUTTON", L"启用后台快捷键监听（关闭后零内存 / CPU 占用，宏调用不受影响）",
            WS_CHILD | WS_VISIBLE | BS_AUTOCHECKBOX, 0, 0, 10, 10, hwnd, HMENU(kIdChkEnabled), nullptr, nullptr);
        SendMessageW(st->chkEnabled, WM_SETFONT, WPARAM(st->font), TRUE);
        SendMessageW(st->chkEnabled, BM_SETCHECK, st->cfg.enabled ? BST_CHECKED : BST_UNCHECKED, 0);

        st->lblKey = CreateWindowExW(0, L"STATIC", L"触发按键：", WS_CHILD | WS_VISIBLE, 0, 0, 10, 10, hwnd, nullptr, nullptr, nullptr);
        SendMessageW(st->lblKey, WM_SETFONT, WPARAM(st->font), TRUE);

        st->txtKey = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", formatHotkey(st->pendingVk, st->pendingMods).c_str(),
            WS_CHILD | WS_VISIBLE | ES_READONLY | ES_CENTER, 0, 0, 10, 10, hwnd, HMENU(kIdTxtKey), nullptr, nullptr);
        SendMessageW(st->txtKey, WM_SETFONT, WPARAM(st->font), TRUE);

        st->btnRecord = CreateWindowExW(0, L"BUTTON", L"点击录制", WS_CHILD | WS_VISIBLE, 0, 0, 10, 10, hwnd, HMENU(kIdBtnRecord), nullptr, nullptr);
        SendMessageW(st->btnRecord, WM_SETFONT, WPARAM(st->font), TRUE);

        st->btnClear = CreateWindowExW(0, L"BUTTON", L"清除", WS_CHILD | WS_VISIBLE, 0, 0, 10, 10, hwnd, HMENU(kIdBtnClear), nullptr, nullptr);
        SendMessageW(st->btnClear, WM_SETFONT, WPARAM(st->font), TRUE);

        st->lblHint = CreateWindowExW(0, L"STATIC", L"单键允许除纯字母 / 数字外所有按键（如 Menu、F9、Pause）；组合键（含 Ctrl / Alt / Shift / Win / Menu）不限。",
            WS_CHILD | WS_VISIBLE, 0, 0, 10, 10, hwnd, HMENU(kIdLblHint), nullptr, nullptr);
        SendMessageW(st->lblHint, WM_SETFONT, WPARAM(st->fontSmall), TRUE);

        st->chkAutoStart = CreateWindowExW(0, L"BUTTON", L"开机自动启动快捷键监听（仅在启用快捷键时生效）",
            WS_CHILD | WS_VISIBLE | BS_AUTOCHECKBOX, 0, 0, 10, 10, hwnd, HMENU(kIdChkAutoStart), nullptr, nullptr);
        SendMessageW(st->chkAutoStart, WM_SETFONT, WPARAM(st->font), TRUE);
        SendMessageW(st->chkAutoStart, BM_SETCHECK, st->cfg.autoStart ? BST_CHECKED : BST_UNCHECKED, 0);

        st->lblStatus = CreateWindowExW(0, L"STATIC", L"", WS_CHILD | WS_VISIBLE, 0, 0, 10, 10, hwnd, HMENU(kIdLblStatus), nullptr, nullptr);
        SendMessageW(st->lblStatus, WM_SETFONT, WPARAM(st->fontSmall), TRUE);

        st->btnSave = CreateWindowExW(0, L"BUTTON", L"保存并应用", WS_CHILD | WS_VISIBLE | BS_DEFPUSHBUTTON, 0, 0, 10, 10, hwnd, HMENU(kIdBtnSave), nullptr, nullptr);
        SendMessageW(st->btnSave, WM_SETFONT, WPARAM(st->font), TRUE);

        st->btnClose = CreateWindowExW(0, L"BUTTON", L"关闭", WS_CHILD | WS_VISIBLE, 0, 0, 10, 10, hwnd, HMENU(kIdBtnClose), nullptr, nullptr);
        SendMessageW(st->btnClose, WM_SETFONT, WPARAM(st->font), TRUE);

        layoutDlg(st, hwnd);
        refreshDlgStatus(st);
        return 0;
    }
    case WM_SIZE:
        if (st) layoutDlg(st, hwnd);
        return 0;
    case WM_GETMINMAXINFO: {
        auto* mmi = reinterpret_cast<MINMAXINFO*>(lp);
        if (st) {
            mmi->ptMinTrackSize.x = st->S(560);
            mmi->ptMinTrackSize.y = st->S(340);
        }
        return 0;
    }
    case WM_COMMAND: {
        if (!st) break;
        int id = LOWORD(wp);
        if (id == kIdBtnRecord) {
            st->recording = !st->recording;
            st->recAppsDown = false;
            SetWindowTextW(st->btnRecord, st->recording ? L"按任意键..." : L"点击录制");
            if (st->recording) {
                SetWindowTextW(st->txtKey, L"等待按键 (Esc 取消)");
                SetWindowTextW(st->lblHint, L"请按下要绑定的单键或组合键（如 Menu、Menu+A、F10、Ctrl+Alt+A）...");
                SetFocus(hwnd);
            } else {
                SetWindowTextW(st->txtKey, formatHotkey(st->pendingVk, st->pendingMods).c_str());
            }
            return 0;
        }
        if (id == kIdBtnClear) {
            st->recording = false;
            st->recAppsDown = false;
            st->pendingVk = 0;
            st->pendingMods = 0;
            SetWindowTextW(st->btnRecord, L"点击录制");
            SetWindowTextW(st->txtKey, L"未绑定");
            SetWindowTextW(st->lblHint, L"单键允许除纯字母/数字外所有按键（如 Menu、F9、Pause）；组合键不限。");
            return 0;
        }
        if (id == kIdBtnSave) {
            bool en = (SendMessageW(st->chkEnabled, BM_GETCHECK, 0, 0) == BST_CHECKED);
            bool as = (SendMessageW(st->chkAutoStart, BM_GETCHECK, 0, 0) == BST_CHECKED);
            std::wstring reason;
            if (en && !isAllowedHotkey(st->pendingVk, st->pendingMods, &reason)) {
                MessageBoxW(hwnd, reason.c_str(), L"按键无效", MB_OK | MB_ICONWARNING);
                return 0;
            }
            st->cfg.enabled = en;
            st->cfg.vkCode = st->pendingVk;
            st->cfg.modifiers = st->pendingMods;
            st->cfg.autoStart = as;
            saveConfig(st->cfg);
            applyDaemon(st->spec, st->cfg);
            Sleep(150);
            refreshDlgStatus(st);
            std::wstring msgText = en
                ? (L"已启用并启动后台监听：\n" + formatHotkey(st->cfg.vkCode, st->cfg.modifiers))
                : L"已彻底关闭后台快捷键监听（零内存/CPU 占用）。";
            MessageBoxW(hwnd, msgText.c_str(), L"已保存", MB_OK | MB_ICONINFORMATION);
            return 0;
        }
        if (id == kIdBtnClose) {
            DestroyWindow(hwnd);
            return 0;
        }
        break;
    }
    case WM_CLOSE:
        DestroyWindow(hwnd);
        return 0;
    case WM_DESTROY:
        if (st) {
            if (st->font) DeleteObject(st->font);
            if (st->fontBold) DeleteObject(st->fontBold);
            if (st->fontSmall) DeleteObject(st->fontSmall);
            st->done = true;
        }
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

} // namespace

std::wstring configPath() {
    return sds::exeDirectory() + L"\\hotkey_config.ini";
}

HotkeyConfig loadConfig() {
    HotkeyConfig cfg{};
    std::vector<uint8_t> bytes;
    if (!sds::readBytes(configPath(), bytes, 65536)) return cfg;
    std::string text(reinterpret_cast<const char*>(bytes.data()), bytes.size());
    cfg.enabled   = readIntField(text, "hotkey_enabled", 0) != 0;
    cfg.vkCode    = readIntField(text, "hotkey_vk", 0);
    cfg.modifiers = readIntField(text, "hotkey_mods", 0);
    cfg.autoStart = readIntField(text, "hotkey_autostart", 0) != 0;
    return cfg;
}

bool saveConfig(const HotkeyConfig& cfg) {
    char buf[256]{};
    int len = snprintf(buf, sizeof(buf),
        "hotkey_enabled=%d\r\nhotkey_vk=%d\r\nhotkey_mods=%d\r\nhotkey_autostart=%d\r\n",
        cfg.enabled ? 1 : 0, cfg.vkCode, cfg.modifiers, cfg.autoStart ? 1 : 0);
    if (len <= 0) return false;
    std::wstring path = configPath();
    HANDLE h = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    DWORD written = 0;
    BOOL ok = WriteFile(h, buf, DWORD(len), &written, nullptr);
    CloseHandle(h);
    return ok && written == DWORD(len);
}

bool isPureModifier(int vk) {
    return vk == VK_CONTROL || vk == VK_LCONTROL || vk == VK_RCONTROL
        || vk == VK_MENU    || vk == VK_LMENU    || vk == VK_RMENU
        || vk == VK_SHIFT   || vk == VK_LSHIFT   || vk == VK_RSHIFT
        || vk == VK_LWIN    || vk == VK_RWIN;
}

bool isAllowedHotkey(int vk, int mods, std::wstring* reasonOut) {
    if (reasonOut) reasonOut->clear();
    if (vk <= 0) {
        if (reasonOut) *reasonOut = L"请先按下一个有效按键。";
        return false;
    }
    if (isPureModifier(vk)) {
        if (reasonOut) *reasonOut = L"不能只绑定修饰键（Ctrl/Alt/Shift/Win），请搭配其他按键或单绑菜单键（Menu）。";
        return false;
    }
    if (mods == 0) {
        bool isLetter = (vk >= 0x41 && vk <= 0x5A);
        bool isDigit  = (vk >= 0x30 && vk <= 0x39);
        if (isLetter || isDigit) {
            if (reasonOut) *reasonOut = L"为避免影响正常打字，单键不允许绑定纯字母（A-Z）或纯数字（0-9）。请改用菜单键、F1-F24 等功能键，或搭配 Ctrl/Alt/Shift/Win/Menu 组合键。";
            return false;
        }
    }
    return true;
}

std::wstring formatHotkey(int vk, int mods) {
    if (vk <= 0) return L"未绑定";
    std::wstring out;
    auto add = [&](const wchar_t* part) {
        if (!out.empty()) out += L" + ";
        out += part;
    };
    if (mods & kModCtrl)  add(L"Ctrl");
    if (mods & kModAlt)   add(L"Alt");
    if (mods & kModShift) add(L"Shift");
    if (mods & kModWin)   add(L"Win");
    if (mods & kModApps)  add(L"Menu");
    std::wstring key = formatVkName(vk);
    if (!out.empty()) out += L" + ";
    out += key;
    return out;
}

bool isDaemonRunning(const AppSpec& spec) {
    HANDLE m = OpenMutexW(SYNCHRONIZE, FALSE, mutexName(spec).c_str());
    if (m) { CloseHandle(m); return true; }
    return false;
}

void stopDaemon(const AppSpec& spec) {
    HANDLE ev = OpenEventW(EVENT_MODIFY_STATE, FALSE, stopEventName(spec).c_str());
    if (ev) { SetEvent(ev); CloseHandle(ev); }
    for (int i = 0; i < 20; ++i) {
        if (!isDaemonRunning(spec)) return;
        Sleep(50);
    }
}

void setAutoStart(const AppSpec& spec, bool enable) {
    HKEY key = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Run", 0, KEY_SET_VALUE, &key) != ERROR_SUCCESS)
        return;
    if (enable) {
        std::wstring cmd = L"\"" + targetExeFullPath(spec) + L"\" --hotkey-daemon";
        RegSetValueExW(key, spec.runValueName, 0, REG_SZ,
            reinterpret_cast<const BYTE*>(cmd.c_str()), DWORD((cmd.size() + 1) * sizeof(wchar_t)));
    } else {
        RegDeleteValueW(key, spec.runValueName);
    }
    RegCloseKey(key);
}

void applyDaemon(const AppSpec& spec, const HotkeyConfig& cfg) {
    stopDaemon(spec);
    setAutoStart(spec, cfg.enabled && cfg.autoStart && cfg.vkCode > 0);
    if (!cfg.enabled || !isAllowedHotkey(cfg.vkCode, cfg.modifiers, nullptr)) return;
    std::wstring exe = targetExeFullPath(spec);
    std::wstring dir = sds::exeDirectory();
    std::wstring cmd = L"\"" + exe + L"\" --hotkey-daemon";
    STARTUPINFOW si{};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi{};
    if (CreateProcessW(exe.c_str(), cmd.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, dir.c_str(), &si, &pi)) {
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
    }
}

int runDaemon(const AppSpec& spec) {
    HANDLE mutex = CreateMutexW(nullptr, TRUE, mutexName(spec).c_str());
    if (!mutex || GetLastError() == ERROR_ALREADY_EXISTS) {
        if (mutex) CloseHandle(mutex);
        return 0;
    }
    gActiveSpec = spec;
    gActiveCfg = loadConfig();
    if (!gActiveCfg.enabled || !isAllowedHotkey(gActiveCfg.vkCode, gActiveCfg.modifiers, nullptr)) {
        CloseHandle(mutex);
        return 0;
    }
    HANDLE stopEv = CreateEventW(nullptr, FALSE, FALSE, stopEventName(spec).c_str());
    StopWatchCtx wctx{stopEv, GetCurrentThreadId()};
    HANDLE wThread = stopEv ? CreateThread(nullptr, 0, stopWatcher, &wctx, 0, nullptr) : nullptr;

    gHook = SetWindowsHookExW(WH_KEYBOARD_LL, hookProc, GetModuleHandleW(nullptr), 0);
    if (gHook) {
        MSG msg{};
        while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        UnhookWindowsHookEx(gHook);
        gHook = nullptr;
    }
    if (stopEv) { SetEvent(stopEv); }
    if (wThread) { WaitForSingleObject(wThread, 200); CloseHandle(wThread); }
    if (stopEv) CloseHandle(stopEv);
    CloseHandle(mutex);
    return 0;
}

void showSettingsDialog(HWND owner, const AppSpec& spec) {
    static const wchar_t* kCls = L"SdsHotkeySettingsDlgClass";
    static bool registered = false;
    if (!registered) {
        WNDCLASSEXW wc{};
        wc.cbSize = sizeof(wc);
        wc.lpfnWndProc = dlgProc;
        wc.hInstance = GetModuleHandleW(nullptr);
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.hbrBackground = HBRUSH(COLOR_WINDOW + 1);
        wc.lpszClassName = kCls;
        RegisterClassExW(&wc);
        registered = true;
    }

    DlgState st{};
    st.spec = spec;
    st.cfg = loadConfig();
    st.pendingVk = st.cfg.vkCode;
    st.pendingMods = st.cfg.modifiers;
    UINT dpi = 96;
    if (owner) {
        HMODULE u32 = GetModuleHandleW(L"user32.dll");
        if (u32) {
            using GetDpiForWindowFn = UINT (WINAPI*)(HWND);
            auto fn = reinterpret_cast<GetDpiForWindowFn>(GetProcAddress(u32, "GetDpiForWindow"));
            if (fn) dpi = fn(owner);
        }
    }
    st.scale = std::max(1.0f, dpi / 96.0f);

    DWORD style = WS_OVERLAPPEDWINDOW | WS_VISIBLE;
    RECT wr{0, 0, st.S(640), st.S(360)};
    AdjustWindowRectEx(&wr, style, FALSE, 0);
    int w = wr.right - wr.left;
    int h = wr.bottom - wr.top;
    RECT pr{};
    GetWindowRect(owner, &pr);
    int x = pr.left + ((pr.right - pr.left) - w) / 2;
    int y = pr.top + ((pr.bottom - pr.top) - h) / 2;

    HWND dlg = CreateWindowExW(0, kCls, spec.windowTitle,
        style, x, y, w, h, owner, nullptr, GetModuleHandleW(nullptr), &st);
    if (!dlg) return;

    EnableWindow(owner, FALSE);
    MSG msg{};
    while (!st.done && GetMessageW(&msg, nullptr, 0, 0) > 0) {
        if (st.recording && (msg.message == WM_KEYDOWN || msg.message == WM_SYSKEYDOWN)) {
            int vk = int(msg.wParam);
            if (vk == VK_ESCAPE) {
                st.recording = false;
                st.recAppsDown = false;
                SetWindowTextW(st.btnRecord, L"点击录制");
                SetWindowTextW(st.txtKey, formatHotkey(st.pendingVk, st.pendingMods).c_str());
                SetWindowTextW(st.lblHint, L"已取消录制。");
                continue;
            }
            if (vk == kVkApps) {
                st.recAppsDown = true;
                st.pendingVk = vk;
                st.pendingMods = 0;
                SetWindowTextW(st.txtKey, L"Menu (菜单键) - 松开单绑或再按其他键组合");
                continue;
            }
            if (isPureModifier(vk)) continue;
            int mods = 0;
            if (GetAsyncKeyState(VK_CONTROL) & 0x8000) mods |= kModCtrl;
            if (GetAsyncKeyState(VK_MENU) & 0x8000)    mods |= kModAlt;
            if (GetAsyncKeyState(VK_SHIFT) & 0x8000)   mods |= kModShift;
            if (st.recAppsDown) mods |= kModApps;
            std::wstring reason;
            if (!isAllowedHotkey(vk, mods, &reason)) {
                SetWindowTextW(st.lblHint, reason.c_str());
                continue;
            }
            st.pendingVk = vk;
            st.pendingMods = mods;
            st.recording = false;
            st.recAppsDown = false;
            SetWindowTextW(st.btnRecord, L"点击录制");
            SetWindowTextW(st.txtKey, formatHotkey(st.pendingVk, st.pendingMods).c_str());
            SetWindowTextW(st.lblHint, L"按键有效！点击“保存并应用”即可生效。");
            continue;
        }
        if (st.recording && st.recAppsDown && (msg.message == WM_KEYUP || msg.message == WM_SYSKEYUP) && int(msg.wParam) == kVkApps) {
            st.pendingVk = kVkApps;
            st.pendingMods = 0;
            st.recording = false;
            st.recAppsDown = false;
            SetWindowTextW(st.btnRecord, L"点击录制");
            SetWindowTextW(st.txtKey, formatHotkey(st.pendingVk, st.pendingMods).c_str());
            SetWindowTextW(st.lblHint, L"已录制 Menu (菜单键)！点击“保存并应用”即可生效。");
            continue;
        }
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    EnableWindow(owner, TRUE);
    SetForegroundWindow(owner);
}

} // namespace hotkey
} // namespace sds
