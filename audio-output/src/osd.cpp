#include "core.h"
#include <objidl.h>
#include <gdiplus.h>
#include <roapi.h>
#include <winstring.h>
#include <windows.data.xml.dom.h>
#include <windows.ui.notifications.h>
#include <shlobj.h>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <cwctype>
#include <vector>

namespace sds {

namespace {

constexpr wchar_t kOsdClass[] = L"SoundDeviceSwitcher.Osd.v2";
constexpr wchar_t kBadgeClass[] = L"SoundDeviceSwitcher.MonBadge.v2";
constexpr wchar_t kToastAumid[] = L"OneClickAudioSwitcher.App";

struct GdiplusSession {
    ULONG_PTR token = 0;
    GdiplusSession() {
        Gdiplus::GdiplusStartupInput input;
        Gdiplus::GdiplusStartup(&token, &input, nullptr);
    }
    ~GdiplusSession() {
        if (token) Gdiplus::GdiplusShutdown(token);
    }
};

void addRoundedRect(Gdiplus::GraphicsPath& path, float x, float y, float w, float h, float r) {
    float d = std::min({r * 2.0f, w, h});
    path.AddArc(x, y, d, d, 180.0f, 90.0f);
    path.AddArc(x + w - d, y, d, d, 270.0f, 90.0f);
    path.AddArc(x + w - d, y + h - d, d, d, 0.0f, 90.0f);
    path.AddArc(x, y + h - d, d, d, 90.0f, 90.0f);
    path.CloseFigure();
}

bool containsIgnoreCase(const std::wstring& hay, const wchar_t* needle) {
    std::wstring low;
    low.reserve(hay.size());
    for (wchar_t c : hay) low.push_back(wchar_t(std::towlower(c)));
    std::wstring nlow;
    for (const wchar_t* p = needle; *p; ++p) nlow.push_back(wchar_t(std::towlower(*p)));
    return low.find(nlow) != std::wstring::npos;
}

bool looksLikeHeadphones(const std::wstring& name) {
    static const wchar_t* kHints[] = {
        L"耳机", L"耳麦", L"headphone", L"headset", L"earbud", L"airpod",
        L"buds", L"hyperx", L"steelseries", L"razer", L"astro", L"arctis",
        L"g pro", L"cloud", L"wh-1000", L"wf-1000", L"sennheiser", L"beyerdynamic"
    };
    for (const wchar_t* h : kHints) {
        if (containsIgnoreCase(name, h)) return true;
    }
    return false;
}

void drawDeviceGlyph(Gdiplus::Graphics& g, float cx, float cy, float size, bool headphones, bool muted) {
    float s = size / 24.0f;
    Gdiplus::Pen pen(Gdiplus::Color(255, 255, 255, 255), std::max(1.5f, 2.0f * s));
    pen.SetStartCap(Gdiplus::LineCapRound);
    pen.SetEndCap(Gdiplus::LineCapRound);
    pen.SetLineJoin(Gdiplus::LineJoinRound);
    Gdiplus::SolidBrush white(Gdiplus::Color(255, 255, 255, 255));

    if (headphones) {
        // Headband arc
        g.DrawArc(&pen, cx - 7.5f * s, cy - 8.0f * s, 15.0f * s, 15.0f * s, 180.0f, 180.0f);
        // Left & right earcups
        Gdiplus::GraphicsPath leftCup, rightCup;
        addRoundedRect(leftCup, cx - 9.0f * s, cy - 0.5f * s, 4.2f * s, 8.0f * s, 1.8f * s);
        addRoundedRect(rightCup, cx + 4.8f * s, cy - 0.5f * s, 4.2f * s, 8.0f * s, 1.8f * s);
        g.FillPath(&white, &leftCup);
        g.FillPath(&white, &rightCup);
    } else {
        // Speaker cone
        Gdiplus::PointF pts[6] = {
            {cx - 8.0f * s, cy - 3.2f * s},
            {cx - 4.2f * s, cy - 3.2f * s},
            {cx + 0.5f * s, cy - 7.2f * s},
            {cx + 0.5f * s, cy + 7.2f * s},
            {cx - 4.2f * s, cy + 3.2f * s},
            {cx - 8.0f * s, cy + 3.2f * s}
        };
        g.FillPolygon(&white, pts, 6);
        if (!muted) {
            g.DrawArc(&pen, cx + 0.2f * s, cy - 4.2f * s, 5.2f * s, 8.4f * s, -45.0f, 90.0f);
            Gdiplus::Pen pen2(Gdiplus::Color(200, 255, 255, 255), std::max(1.4f, 1.8f * s));
            pen2.SetStartCap(Gdiplus::LineCapRound);
            pen2.SetEndCap(Gdiplus::LineCapRound);
            g.DrawArc(&pen2, cx + 1.8f * s, cy - 7.0f * s, 8.2f * s, 14.0f * s, -45.0f, 90.0f);
        }
    }
    if (muted) {
        Gdiplus::Pen slash(Gdiplus::Color(255, 254, 202, 202), std::max(1.8f, 2.2f * s));
        slash.SetStartCap(Gdiplus::LineCapRound);
        slash.SetEndCap(Gdiplus::LineCapRound);
        g.DrawLine(&slash, cx - 7.5f * s, cy - 7.5f * s, cx + 7.5f * s, cy + 7.5f * s);
    }
}

struct LayeredBitmap {
    HDC memDc = nullptr;
    HBITMAP dib = nullptr;
    HGDIOBJ oldBmp = nullptr;
    void* bits = nullptr;
    int width = 0;
    int height = 0;

    bool create(int w, int h) {
        width = w;
        height = h;
        HDC screen = GetDC(nullptr);
        memDc = CreateCompatibleDC(screen);
        ReleaseDC(nullptr, screen);
        if (!memDc) return false;
        BITMAPINFO bmi{};
        bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        bmi.bmiHeader.biWidth = w;
        bmi.bmiHeader.biHeight = -h; // top-down
        bmi.bmiHeader.biPlanes = 1;
        bmi.bmiHeader.biBitCount = 32;
        bmi.bmiHeader.biCompression = BI_RGB;
        dib = CreateDIBSection(memDc, &bmi, DIB_RGB_COLORS, &bits, nullptr, 0);
        if (!dib || !bits) return false;
        oldBmp = SelectObject(memDc, dib);
        return true;
    }

    ~LayeredBitmap() {
        if (memDc && oldBmp) SelectObject(memDc, oldBmp);
        if (dib) DeleteObject(dib);
        if (memDc) DeleteDC(memDc);
    }
};

void pushLayered(HWND hwnd, const LayeredBitmap& bmp, int x, int y, BYTE alpha) {
    POINT ptDst{x, y};
    SIZE sizeWnd{bmp.width, bmp.height};
    POINT ptSrc{0, 0};
    BLENDFUNCTION bf{};
    bf.BlendOp = AC_SRC_OVER;
    bf.BlendFlags = 0;
    bf.SourceConstantAlpha = alpha;
    bf.AlphaFormat = AC_SRC_ALPHA;
    UpdateLayeredWindow(hwnd, nullptr, &ptDst, &sizeWnd, bmp.memDc, &ptSrc, 0, &bf, ULW_ALPHA);
}

bool parseHexColor(const std::wstring& hex, BYTE& r, BYTE& g, BYTE& b) {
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

Gdiplus::Color mixColor(BYTE r1, BYTE g1, BYTE b1, BYTE r2, BYTE g2, BYTE b2, double t, BYTE alpha = 255) {
    auto lerp = [&](BYTE a, BYTE b) -> BYTE {
        return BYTE(std::max(0, std::min(255, int(std::round(a + (b - a) * t)))));
    };
    return Gdiplus::Color(alpha, lerp(r1, r2), lerp(g1, g2), lerp(b1, b2));
}

bool renderOsdCard(LayeredBitmap& bmp, float scale, bool dark, const NotificationPayload& payload) {
    const int shadowPad = int(std::round(14.0f * scale));
    const int padX = int(std::round(16.0f * scale));
    const int iconSize = int(std::round(42.0f * scale));
    const int gap = int(std::round(14.0f * scale));
    const int minCardW = int(std::round(296.0f * scale));
    const int maxCardW = int(std::round(480.0f * scale));
    const bool hasVolRow = (payload.volumePercent >= 0 || payload.muted);
    const int cardH = int(std::round((hasVolRow ? 92.0f : 74.0f) * scale));

    Gdiplus::FontFamily family(L"Microsoft YaHei UI");
    Gdiplus::Font titleFont(&family, 10.5f * scale, Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
    Gdiplus::Font bodyFont(&family, 15.0f * scale, Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
    Gdiplus::Font tagFont(&family, 10.0f * scale, Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
    Gdiplus::Font volFont(&family, 16.5f * scale, Gdiplus::FontStyleBold, Gdiplus::UnitPixel);

    // Measure text width using a temporary scratch DC
    int textWidth = int(std::round(180.0f * scale));
    std::wstring badgeTag;
    if (payload.cycleTotal > 0 && payload.cycleIndex > 0) {
        badgeTag = std::to_wstring(payload.cycleIndex) + L"/" + std::to_wstring(payload.cycleTotal);
    }

    {
        HDC tmp = CreateCompatibleDC(nullptr);
        Gdiplus::Graphics mg(tmp);
        mg.SetTextRenderingHint(Gdiplus::TextRenderingHintAntiAliasGridFit);
        Gdiplus::RectF rTitle, rBody, rTag;
        Gdiplus::StringFormat sf;
        sf.SetFormatFlags(Gdiplus::StringFormatFlagsNoWrap);
        mg.MeasureString(payload.title.c_str(), -1, &titleFont, Gdiplus::PointF(0, 0), &sf, &rTitle);
        mg.MeasureString(payload.body.c_str(), -1, &bodyFont, Gdiplus::PointF(0, 0), &sf, &rBody);
        float tagW = 0.0f;
        if (!badgeTag.empty()) {
            mg.MeasureString(badgeTag.c_str(), -1, &tagFont, Gdiplus::PointF(0, 0), &sf, &rTag);
            tagW = rTag.Width + 22.0f * scale;
        }
        float needed = std::max(rTitle.Width + tagW, rBody.Width) + 10.0f * scale;
        textWidth = int(std::ceil(needed));
        DeleteDC(tmp);
    }

    int cardW = std::max(minCardW, std::min(maxCardW, padX * 2 + iconSize + gap + textWidth));
    int totalW = cardW + shadowPad * 2;
    int totalH = cardH + shadowPad * 2;
    if (!bmp.create(totalW, totalH)) return false;

    Gdiplus::Bitmap canvas(totalW, totalH, totalW * 4, PixelFormat32bppPARGB, static_cast<BYTE*>(bmp.bits));
    Gdiplus::Graphics g(&canvas);
    g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
    g.SetTextRenderingHint(Gdiplus::TextRenderingHintAntiAliasGridFit);
    g.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHighQuality);
    g.Clear(Gdiplus::Color(0, 0, 0, 0));

    float cx = float(shadowPad);
    float cy = float(shadowPad);
    float cw = float(cardW);
    float ch = float(cardH);
    float radius = 14.0f * scale;

    // Soft layered drop shadow (CPU-only, zero GPU involvement)
    for (int i = 4; i >= 1; --i) {
        float spread = float(i) * 2.2f * scale;
        float dy = float(i) * 1.1f * scale;
        BYTE a = BYTE(dark ? (14 - i * 2) : (16 - i * 3));
        Gdiplus::GraphicsPath sp;
        addRoundedRect(sp, cx - spread * 0.45f, cy + dy, cw + spread * 0.9f, ch + spread * 0.45f, radius + spread * 0.35f);
        Gdiplus::SolidBrush sb(Gdiplus::Color(a, 0, 0, 0));
        g.FillPath(&sb, &sp);
    }

    BYTE cr = 0, cg = 0, cb = 0;
    bool hasCustomColor = parseHexColor(payload.osdColor, cr, cg, cb);

    // Compute card background, border, and auto-contrasted foreground colors
    Gdiplus::Color bgTop, bgBot, borderCol, titleCol, bodyCol, pillBg, pillFg, ac1, ac2, trackBg, barFill;
    if (hasCustomColor) {
        // Rich custom-colored background gradient (unmistakably the device's own color!)
        bgTop = mixColor(cr, cg, cb, 255, 255, 255, 0.08, 244);
        bgBot = mixColor(cr, cg, cb, 10, 14, 24, 0.32, 244);
        double lum = (0.299 * bgTop.GetR() + 0.587 * bgTop.GetG() + 0.114 * bgTop.GetB()) / 255.0;
        bool brightBg = (lum > 0.64);
        borderCol = brightBg ? mixColor(cr, cg, cb, 15, 23, 42, 0.35, 190) : Gdiplus::Color(95, 255, 255, 255);
        titleCol  = brightBg ? Gdiplus::Color(225, 30, 41, 59)  : Gdiplus::Color(225, 241, 245, 249);
        bodyCol   = brightBg ? Gdiplus::Color(255, 15, 23, 42)  : Gdiplus::Color(255, 255, 255, 255);
        pillBg    = brightBg ? Gdiplus::Color(38, 15, 23, 42)   : Gdiplus::Color(55, 0, 0, 0);
        pillFg    = brightBg ? Gdiplus::Color(255, 15, 23, 42)  : Gdiplus::Color(255, 255, 255, 255);
        ac1       = brightBg ? mixColor(cr, cg, cb, 15, 23, 42, 0.25, 255) : Gdiplus::Color(58, 255, 255, 255);
        ac2       = brightBg ? mixColor(cr, cg, cb, 15, 23, 42, 0.45, 255) : Gdiplus::Color(32, 255, 255, 255);
        trackBg   = brightBg ? Gdiplus::Color(45, 15, 23, 42)   : Gdiplus::Color(65, 0, 0, 0);
        barFill   = payload.muted
                        ? Gdiplus::Color(255, 251, 191, 36)
                        : (brightBg ? Gdiplus::Color(255, 15, 23, 42) : Gdiplus::Color(245, 255, 255, 255));
    } else {
        bgTop     = dark ? Gdiplus::Color(242, 26, 32, 44) : Gdiplus::Color(246, 252, 253, 255);
        bgBot     = dark ? Gdiplus::Color(242, 18, 22, 32) : Gdiplus::Color(246, 241, 246, 253);
        borderCol = dark ? Gdiplus::Color(48, 255, 255, 255) : Gdiplus::Color(36, 15, 23, 42);
        titleCol  = dark ? Gdiplus::Color(255, 148, 163, 184) : Gdiplus::Color(255, 100, 116, 139);
        bodyCol   = dark ? Gdiplus::Color(255, 248, 250, 252) : Gdiplus::Color(255, 15, 23, 42);
        pillBg    = dark ? Gdiplus::Color(40, 56, 189, 248) : Gdiplus::Color(26, 37, 99, 235);
        pillFg    = dark ? Gdiplus::Color(255, 125, 211, 252) : Gdiplus::Color(255, 29, 78, 216);
        ac1       = payload.muted ? Gdiplus::Color(255, 245, 158, 11) : Gdiplus::Color(255, 14, 165, 233);
        ac2       = payload.muted ? Gdiplus::Color(255, 217, 119, 6)  : Gdiplus::Color(255, 37, 99, 235);
        trackBg   = dark ? Gdiplus::Color(255, 42, 52, 72) : Gdiplus::Color(255, 220, 227, 236);
        barFill   = payload.muted ? Gdiplus::Color(255, 245, 158, 11) : Gdiplus::Color(255, 14, 165, 233);
    }

    // Main card body
    Gdiplus::GraphicsPath cardPath;
    addRoundedRect(cardPath, cx, cy, cw, ch, radius);
    Gdiplus::LinearGradientBrush bgBrush(Gdiplus::RectF(cx, cy, cw, ch), bgTop, bgBot, 90.0f);
    g.FillPath(&bgBrush, &cardPath);

    Gdiplus::Pen borderPen(borderCol, std::max(1.0f, 1.2f * scale));
    g.DrawPath(&borderPen, &cardPath);

    // Left icon squircle
    float ix = cx + float(padX);
    float iy = cy + (ch - float(iconSize)) * 0.5f;
    Gdiplus::GraphicsPath iconPath;
    addRoundedRect(iconPath, ix, iy, float(iconSize), float(iconSize), 11.0f * scale);
    Gdiplus::LinearGradientBrush iconBrush(Gdiplus::RectF(ix, iy, float(iconSize), float(iconSize)), ac1, ac2, 45.0f);
    g.FillPath(&iconBrush, &iconPath);

    drawDeviceGlyph(g, ix + iconSize * 0.5f, iy + iconSize * 0.5f, float(iconSize) * 0.62f,
                    looksLikeHeadphones(payload.rawDeviceName + L" " + payload.body), payload.muted);

    // Text layout
    float tx = ix + float(iconSize) + float(gap);
    float availW = cw - (tx - cx) - float(padX);

    Gdiplus::StringFormat sf;
    sf.SetTrimming(Gdiplus::StringTrimmingEllipsisCharacter);
    sf.SetFormatFlags(Gdiplus::StringFormatFlagsNoWrap);

    float tagReserve = 0.0f;
    if (!badgeTag.empty()) {
        Gdiplus::RectF rTag;
        g.MeasureString(badgeTag.c_str(), -1, &tagFont, Gdiplus::PointF(0, 0), &sf, &rTag);
        float pillW = rTag.Width + 14.0f * scale;
        float pillH = 18.0f * scale;
        float px = cx + cw - float(padX) - pillW;
        float py = cy + 12.0f * scale;
        Gdiplus::GraphicsPath pill;
        addRoundedRect(pill, px, py, pillW, pillH, pillH * 0.5f);
        Gdiplus::SolidBrush pb(pillBg);
        g.FillPath(&pb, &pill);

        Gdiplus::StringFormat centerSf;
        centerSf.SetAlignment(Gdiplus::StringAlignmentCenter);
        centerSf.SetLineAlignment(Gdiplus::StringAlignmentCenter);
        Gdiplus::SolidBrush ptb(pillFg);
        g.DrawString(badgeTag.c_str(), -1, &tagFont, Gdiplus::RectF(px, py, pillW, pillH), &centerSf, &ptb);
        tagReserve = pillW + 8.0f * scale;
    }

    Gdiplus::SolidBrush titleBrush(titleCol);
    Gdiplus::SolidBrush bodyBrush(bodyCol);

    g.DrawString(payload.title.c_str(), -1, &titleFont,
                 Gdiplus::RectF(tx, cy + 13.0f * scale, std::max(20.0f, availW - tagReserve), 18.0f * scale),
                 &sf, &titleBrush);
    g.DrawString(payload.body.c_str(), -1, &bodyFont,
                 Gdiplus::RectF(tx, cy + 33.0f * scale, std::max(20.0f, availW), 24.0f * scale),
                 &sf, &bodyBrush);

    // Bottom volume progress bar + prominent bold percentage readout
    if (hasVolRow) {
        float vy = cy + 61.0f * scale;
        std::wstring volTxt = payload.muted
                                  ? (payload.volumePercent >= 0 ? (L"静音 " + std::to_wstring(payload.volumePercent) + L"%") : L"已静音")
                                  : (std::to_wstring(payload.volumePercent) + L"%");
        Gdiplus::RectF rVol;
        g.MeasureString(volTxt.c_str(), -1, &volFont, Gdiplus::PointF(0, 0), &sf, &rVol);
        float labelW = std::ceil(rVol.Width) + 6.0f * scale;
        float barW = std::max(40.0f * scale, availW - labelW - 12.0f * scale);
        float barH = 6.0f * scale;
        float barY = vy + 7.5f * scale;

        Gdiplus::GraphicsPath trackPath;
        addRoundedRect(trackPath, tx, barY, barW, barH, barH * 0.5f);
        Gdiplus::SolidBrush tb(trackBg);
        g.FillPath(&tb, &trackPath);

        int pct = payload.muted ? 0 : std::max(0, std::min(100, payload.volumePercent));
        if (pct > 0) {
            float fillW = std::max(barH, barW * (float(pct) / 100.0f));
            Gdiplus::GraphicsPath fillPath;
            addRoundedRect(fillPath, tx, barY, fillW, barH, barH * 0.5f);
            Gdiplus::SolidBrush fb(barFill);
            g.FillPath(&fb, &fillPath);
        }

        Gdiplus::StringFormat sfR;
        sfR.SetAlignment(Gdiplus::StringAlignmentFar);
        sfR.SetLineAlignment(Gdiplus::StringAlignmentCenter);
        sfR.SetFormatFlags(Gdiplus::StringFormatFlagsNoWrap);
        Gdiplus::SolidBrush volBrush(payload.muted ? Gdiplus::Color(255, 251, 191, 36) : bodyCol);
        g.DrawString(volTxt.c_str(), -1, &volFont,
                     Gdiplus::RectF(tx + barW + 6.0f * scale, vy - 1.0f * scale, labelW + 6.0f * scale, 22.0f * scale),
                     &sfR, &volBrush);
    }

    return true;
}

POINT computeOsdOrigin(const MonitorInfo& mon, const NotifyConfig& cfg, int totalW, int totalH, float scale) {
    const int margin = int(std::round(20.0f * scale));
    const int shadowPad = int(std::round(14.0f * scale));
    const RECT& r = mon.workArea;
    const int minX = r.left + margin - shadowPad;
    const int maxX = std::max(minX, int(r.right - totalW - margin + shadowPad));
    const int minY = r.top + margin - shadowPad;
    const int maxY = std::max(minY, int(r.bottom - totalH - margin + shadowPad));

    int x = maxX;
    int y = maxY;

    switch (cfg.position) {
    case OsdPosition::TopLeft:
        x = minX;
        y = minY;
        break;
    case OsdPosition::TopCenter:
        x = r.left + (r.right - r.left - totalW) / 2;
        y = minY;
        break;
    case OsdPosition::TopRight:
        x = maxX;
        y = minY;
        break;
    case OsdPosition::Center:
        x = r.left + (r.right - r.left - totalW) / 2;
        y = r.top + (r.bottom - r.top - totalH) / 2;
        break;
    case OsdPosition::BottomLeft:
        x = minX;
        y = maxY;
        break;
    case OsdPosition::BottomCenter:
        x = r.left + (r.right - r.left - totalW) / 2;
        y = maxY;
        break;
    case OsdPosition::Custom: {
        double fx = std::max(0.0, std::min(1.0, double(cfg.customX) / 1000.0));
        double fy = std::max(0.0, std::min(1.0, double(cfg.customY) / 1000.0));
        x = minX + int(std::round(fx * double(maxX - minX)));
        y = minY + int(std::round(fy * double(maxY - minY)));
        break;
    }
    case OsdPosition::BottomRight:
    default:
        x = maxX;
        y = maxY;
        break;
    }
    return {x, y};
}

LRESULT CALLBACK simpleOverlayProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == WM_MOUSEACTIVATE) return MA_NOACTIVATE;
    if (msg == WM_NCHITTEST) return HTTRANSPARENT;
    if (msg == WM_CLOSE) { DestroyWindow(hwnd); return 0; }
    if (msg == WM_DESTROY) { PostQuitMessage(0); return 0; }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

void ensureOverlayClass(const wchar_t* clsName) {
    WNDCLASSW wc{};
    if (GetClassInfoW(GetModuleHandleW(nullptr), clsName, &wc)) return;
    wc.lpfnWndProc = simpleOverlayProc;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.lpszClassName = clsName;
    RegisterClassW(&wc);
}

void runLayeredAnimationLoop(HWND hwnd, const LayeredBitmap& bmp, POINT basePt,
                             int slideDir, int slidePx, int holdMs,
                             CancelFn cancelled, void* cancelCtx) {
    constexpr int kFadeInMs = 130;
    constexpr int kFadeOutMs = 190;
    const ULONGLONG t0 = GetTickCount64();
    const ULONGLONG tHoldEnd = t0 + kFadeInMs + holdMs;
    const ULONGLONG tEnd = tHoldEnd + kFadeOutMs;

    pushLayered(hwnd, bmp, basePt.x, basePt.y + slideDir * slidePx, 0);
    ShowWindow(hwnd, SW_SHOWNOACTIVATE);

    bool holdRendered = false;
    MSG msg{};
    for (;;) {
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
            if (msg.message == WM_QUIT) return;
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        if (!IsWindow(hwnd)) return;
        if (cancelled && cancelled(cancelCtx)) {
            DestroyWindow(hwnd);
            return;
        }
        ULONGLONG now = GetTickCount64();
        if (now >= tEnd) {
            DestroyWindow(hwnd);
            return;
        }

        if (now < t0 + kFadeInMs) {
            double u = double(now - t0) / kFadeInMs;
            double ease = 1.0 - std::pow(1.0 - u, 3.0);
            int dy = int(std::round(slideDir * slidePx * (1.0 - ease)));
            pushLayered(hwnd, bmp, basePt.x, basePt.y + dy, BYTE(std::round(255.0 * ease)));
            MsgWaitForMultipleObjects(0, nullptr, FALSE, 15, QS_ALLINPUT);
        } else if (now < tHoldEnd) {
            if (!holdRendered) {
                pushLayered(hwnd, bmp, basePt.x, basePt.y, 255);
                holdRendered = true;
            }
            // Zero animation redraws while holding -> ~0% CPU!
            DWORD sleepMs = DWORD(std::min<ULONGLONG>(35, tHoldEnd - now));
            MsgWaitForMultipleObjects(0, nullptr, FALSE, sleepMs, QS_ALLINPUT);
        } else {
            double u = double(now - tHoldEnd) / kFadeOutMs;
            double ease = 1.0 - u;
            pushLayered(hwnd, bmp, basePt.x, basePt.y, BYTE(std::max(0, int(std::round(255.0 * ease)))));
            MsgWaitForMultipleObjects(0, nullptr, FALSE, 15, QS_ALLINPUT);
        }
    }
}

struct HString {
    HSTRING h = nullptr;
    explicit HString(const std::wstring& s) {
        WindowsCreateString(s.c_str(), UINT32(s.size()), &h);
    }
    ~HString() { if (h) WindowsDeleteString(h); }
    HString(const HString&) = delete;
    HString& operator=(const HString&) = delete;
};

std::wstring xmlEscape(const std::wstring& in) {
    std::wstring out;
    out.reserve(in.size() + 16);
    for (wchar_t c : in) {
        switch (c) {
        case L'&': out += L"&amp;"; break;
        case L'<': out += L"&lt;"; break;
        case L'>': out += L"&gt;"; break;
        case L'"': out += L"&quot;"; break;
        case L'\'': out += L"&apos;"; break;
        default:
            if (c >= 0x20 || c == L'\t' || c == L'\n' || c == L'\r') out.push_back(c);
            break;
        }
    }
    return out;
}

bool getPngEncoderClsid(CLSID& clsid) {
    UINT num = 0, size = 0;
    if (Gdiplus::GetImageEncodersSize(&num, &size) != Gdiplus::Ok || size == 0) return false;
    std::vector<BYTE> buf(size);
    auto* codecs = reinterpret_cast<Gdiplus::ImageCodecInfo*>(buf.data());
    if (Gdiplus::GetImageEncoders(num, size, codecs) != Gdiplus::Ok) return false;
    for (UINT i = 0; i < num; ++i) {
        if (codecs[i].MimeType && lstrcmpiW(codecs[i].MimeType, L"image/png") == 0) {
            clsid = codecs[i].Clsid;
            return true;
        }
    }
    return false;
}

std::wstring ensureToastIconPng() {
    wchar_t localApp[MAX_PATH]{};
    if (!GetEnvironmentVariableW(L"LOCALAPPDATA", localApp, MAX_PATH)) return {};
    std::wstring dir = std::wstring(localApp) + L"\\OneClickAudioSwitcher";
    CreateDirectoryW(dir.c_str(), nullptr);
    std::wstring pngPath = dir + L"\\icon_v2.png";
    if (GetFileAttributesW(pngPath.c_str()) != INVALID_FILE_ATTRIBUTES) return pngPath;

    GdiplusSession gdip;
    HICON hIcon = static_cast<HICON>(LoadImageW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(kAppIconId),
                                                IMAGE_ICON, 128, 128, LR_DEFAULTCOLOR));
    if (!hIcon) return {};
    Gdiplus::Bitmap bmp(hIcon);
    CLSID pngClsid{};
    if (bmp.GetLastStatus() == Gdiplus::Ok && getPngEncoderClsid(pngClsid)) {
        bmp.Save(pngPath.c_str(), &pngClsid, nullptr);
    }
    DestroyIcon(hIcon);
    return GetFileAttributesW(pngPath.c_str()) != INVALID_FILE_ATTRIBUTES ? pngPath : L"";
}

void ensureToastAumidRegistered() {
    std::wstring keyPath = std::wstring(L"Software\\Classes\\AppUserModelId\\") + kToastAumid;
    HKEY key = nullptr;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, keyPath.c_str(), 0, nullptr, 0, KEY_SET_VALUE, nullptr, &key, nullptr) != ERROR_SUCCESS) {
        return;
    }
    auto setStr = [&](const wchar_t* name, const std::wstring& val) {
        RegSetValueExW(key, name, 0, REG_SZ, reinterpret_cast<const BYTE*>(val.c_str()),
                       DWORD((val.size() + 1) * sizeof(wchar_t)));
    };
    setStr(L"DisplayName", L"一键切换音频设备");
    setStr(L"IconBackgroundColor", L"FF0EA5E9");
    std::wstring iconPath = ensureToastIconPng();
    if (!iconPath.empty()) setStr(L"IconUri", iconPath);
    RegCloseKey(key);
}

} // namespace

void dismissExistingNotifications() {
    HWND prev = nullptr;
    while ((prev = FindWindowExW(nullptr, prev, kOsdClass, nullptr)) != nullptr) {
        PostMessageW(prev, WM_CLOSE, 0, 0);
    }
}

void showOsdBlocking(const NotifyConfig& cfg, ThemeMode theme, const NotificationPayload& payload,
                     CancelFn cancelled, void* cancelCtx) {
    GdiplusSession gdip;
    ensureOverlayClass(kOsdClass);

    MonitorInfo mon = selectTargetMonitor(cfg.monitorTarget);
    float scale = std::max(1.0f, float(mon.dpi) / 96.0f);
    bool dark = effectiveDarkTheme(theme);

    LayeredBitmap bmp;
    if (!renderOsdCard(bmp, scale, dark, payload)) return;

    POINT origin = computeOsdOrigin(mon, cfg, bmp.width, bmp.height, scale);
    bool topAligned = (cfg.position == OsdPosition::TopLeft ||
                       cfg.position == OsdPosition::TopCenter ||
                       cfg.position == OsdPosition::TopRight);
    int slideDir = (cfg.position == OsdPosition::Center) ? 0 : (topAligned ? -1 : 1);
    int slidePx = (cfg.position == OsdPosition::Center) ? 0 : int(std::round(10.0f * scale));

    DWORD exStyle = WS_EX_LAYERED | WS_EX_TOPMOST | WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW | WS_EX_TRANSPARENT;
    HWND hwnd = CreateWindowExW(exStyle, kOsdClass, L"", WS_POPUP,
                                origin.x, origin.y, bmp.width, bmp.height,
                                nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
    if (!hwnd) return;

    int holdMs = std::max(600, std::min(4000, cfg.durationMs));
    runLayeredAnimationLoop(hwnd, bmp, origin, slideDir, slidePx, holdMs, cancelled, cancelCtx);
    if (IsWindow(hwnd)) DestroyWindow(hwnd);
}

void showMonitorIdentifyBadge(const MonitorInfo& mon, ThemeMode theme) {
    GdiplusSession gdip;
    ensureOverlayClass(kBadgeClass);

    float scale = std::max(1.0f, float(mon.dpi) / 96.0f);
    bool dark = effectiveDarkTheme(theme);

    int cardW = int(std::round(360.0f * scale));
    int cardH = int(std::round(112.0f * scale));
    int pad = int(std::round(16.0f * scale));
    LayeredBitmap bmp;
    if (!bmp.create(cardW + pad * 2, cardH + pad * 2)) return;

    Gdiplus::Bitmap canvas(bmp.width, bmp.height, bmp.width * 4, PixelFormat32bppPARGB, static_cast<BYTE*>(bmp.bits));
    Gdiplus::Graphics g(&canvas);
    g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
    g.SetTextRenderingHint(Gdiplus::TextRenderingHintAntiAliasGridFit);
    g.Clear(Gdiplus::Color(0, 0, 0, 0));

    float cx = float(pad), cy = float(pad), cw = float(cardW), ch = float(cardH);
    Gdiplus::GraphicsPath card;
    addRoundedRect(card, cx, cy, cw, ch, 18.0f * scale);
    Gdiplus::SolidBrush bg(dark ? Gdiplus::Color(242, 15, 23, 42) : Gdiplus::Color(246, 255, 255, 255));
    g.FillPath(&bg, &card);
    Gdiplus::Pen border(Gdiplus::Color(255, 14, 165, 233), std::max(2.0f, 2.5f * scale));
    g.DrawPath(&border, &card);

    Gdiplus::FontFamily fam(L"Microsoft YaHei UI");
    Gdiplus::Font bigFont(&fam, 26.0f * scale, Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
    Gdiplus::Font subFont(&fam, 13.0f * scale, Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);

    Gdiplus::StringFormat sf;
    sf.SetAlignment(Gdiplus::StringAlignmentCenter);
    sf.SetLineAlignment(Gdiplus::StringAlignmentCenter);
    sf.SetTrimming(Gdiplus::StringTrimmingEllipsisCharacter);
    sf.SetFormatFlags(Gdiplus::StringFormatFlagsNoWrap);

    std::wstring line1 = L"显示器 " + std::to_wstring(mon.index) + (mon.primary ? L" · 主屏" : L" · 副屏");
    int w = mon.bounds.right - mon.bounds.left;
    int h = mon.bounds.bottom - mon.bounds.top;
    std::wstring line2 = (mon.friendlyName.empty() ? mon.deviceName : mon.friendlyName) +
                         L"  (" + std::to_wstring(w) + L"×" + std::to_wstring(h) + L")";

    Gdiplus::SolidBrush b1(dark ? Gdiplus::Color(255, 248, 250, 252) : Gdiplus::Color(255, 15, 23, 42));
    Gdiplus::SolidBrush b2(dark ? Gdiplus::Color(255, 125, 211, 252) : Gdiplus::Color(255, 37, 99, 235));
    g.DrawString(line1.c_str(), -1, &bigFont, Gdiplus::RectF(cx + 12.0f * scale, cy + 16.0f * scale, cw - 24.0f * scale, 42.0f * scale), &sf, &b1);
    g.DrawString(line2.c_str(), -1, &subFont, Gdiplus::RectF(cx + 12.0f * scale, cy + 64.0f * scale, cw - 24.0f * scale, 26.0f * scale), &sf, &b2);

    POINT origin{
        mon.bounds.left + (mon.bounds.right - mon.bounds.left - bmp.width) / 2,
        mon.bounds.top + (mon.bounds.bottom - mon.bounds.top - bmp.height) / 2
    };
    DWORD exStyle = WS_EX_LAYERED | WS_EX_TOPMOST | WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW | WS_EX_TRANSPARENT;
    HWND hwnd = CreateWindowExW(exStyle, kBadgeClass, L"", WS_POPUP,
                                origin.x, origin.y, bmp.width, bmp.height,
                                nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
    if (!hwnd) return;
    runLayeredAnimationLoop(hwnd, bmp, origin, 1, int(std::round(8.0f * scale)), 1100, nullptr, nullptr);
    if (IsWindow(hwnd)) DestroyWindow(hwnd);
}

void showSystemToastBlocking(const NotifyConfig&, const NotificationPayload& payload,
                             CancelFn cancelled, void* cancelCtx) {
    if (cancelled && cancelled(cancelCtx)) return;
    ensureToastAumidRegistered();

    // Ensure WinRT is initialized on this thread (works cleanly alongside COM STA/MTA)
    HRESULT roHr = RoInitialize(RO_INIT_MULTITHREADED);
    bool needRoUninit = SUCCEEDED(roHr);
    if (roHr == RPC_E_CHANGED_MODE) {
        // Thread is already STA (e.g. Config UI preview thread), WinRT works in STA too!
        roHr = RoInitialize(RO_INIT_SINGLETHREADED);
        needRoUninit = SUCCEEDED(roHr);
    }
    struct RoGuard {
        bool active = false;
        ~RoGuard() { if (active) RoUninitialize(); }
    } roGuard{needRoUninit};

    using namespace ABI::Windows::UI::Notifications;
    using namespace ABI::Windows::Data::Xml::Dom;

    ComPtr<IToastNotificationManagerStatics> manager;
    HString mgrClass(L"Windows.UI.Notifications.ToastNotificationManager");
    if (FAILED(RoGetActivationFactory(mgrClass.h, __uuidof(IToastNotificationManagerStatics),
                                      reinterpret_cast<void**>(manager.put()))) || !manager) {
        return;
    }

    ComPtr<IXmlDocument> xmlDoc;
    if (FAILED(manager->GetTemplateContent(ToastTemplateType_ToastText02, xmlDoc.put())) || !xmlDoc) {
        return;
    }

    ComPtr<IXmlDocumentIO> xmlIo;
    if (FAILED(xmlDoc->QueryInterface(__uuidof(IXmlDocumentIO), reinterpret_cast<void**>(xmlIo.put()))) || !xmlIo) {
        return;
    }

    std::wstring body = payload.body;
    if (payload.muted) body += L"（设备当前已静音）";

    std::wstring xmlStr =
        L"<toast duration=\"short\"><visual><binding template=\"ToastGeneric\">"
        L"<text>" + xmlEscape(payload.title) + L"</text>"
        L"<text>" + xmlEscape(body) + L"</text>"
        L"</binding></visual><audio silent=\"true\"/></toast>";
    HString xmlH(xmlStr);
    if (FAILED(xmlIo->LoadXml(xmlH.h))) return;

    ComPtr<IToastNotificationFactory> factory;
    HString toastClass(L"Windows.UI.Notifications.ToastNotification");
    if (FAILED(RoGetActivationFactory(toastClass.h, __uuidof(IToastNotificationFactory),
                                      reinterpret_cast<void**>(factory.put()))) || !factory) {
        return;
    }

    ComPtr<IToastNotification> toast;
    if (FAILED(factory->CreateToastNotification(xmlDoc.get(), toast.put())) || !toast) {
        return;
    }

    // Set Tag & Group so rapid switches replace the previous Windows notification in-place!
    ComPtr<IToastNotification2> toast2;
    if (SUCCEEDED(toast->QueryInterface(__uuidof(IToastNotification2), reinterpret_cast<void**>(toast2.put()))) && toast2) {
        HString tag(L"switch"), grp(L"audio");
        toast2->put_Tag(tag.h);
        toast2->put_Group(grp.h);
    }

    ComPtr<IToastNotifier> notifier;
    HString aumid(kToastAumid);
    if (FAILED(manager->CreateToastNotifierWithId(aumid.h, notifier.put())) || !notifier) {
        return;
    }

    notifier->Show(toast.get());
}

namespace {

constexpr wchar_t kDragPickerClass[] = L"SoundDeviceSwitcher.DragPicker.v2";

struct DragPickerState {
    MonitorInfo mon;
    float scale = 1.0f;
    bool dark = false;
    NotificationPayload payload;
    int cardTotalW = 0;
    int cardTotalH = 0;
    int barH = 0;
    int curX = 0;
    int curY = 0;
    int minX = 0, maxX = 0, minY = 0, maxY = 0;
    bool dragging = false;
    POINT dragOffset{};
    Gdiplus::RectF saveBtn{};
    Gdiplus::RectF cancelBtn{};
    int hoverBtn = 0; // 0=none, 1=save, 2=cancel
    bool accepted = false;
    bool done = false;

    int normX() const {
        if (maxX <= minX) return 500;
        return std::max(0, std::min(1000, int(std::round(double(curX - minX) * 1000.0 / double(maxX - minX)))));
    }
    int normY() const {
        if (maxY <= minY) return 500;
        return std::max(0, std::min(1000, int(std::round(double(curY - minY) * 1000.0 / double(maxY - minY)))));
    }

    void renderAndPush(HWND hwnd) {
        LayeredBitmap cardBmp;
        if (!renderOsdCard(cardBmp, scale, dark, payload)) return;
        cardTotalW = cardBmp.width;
        cardTotalH = cardBmp.height;
        barH = int(std::round(36.0f * scale));
        int fullH = cardTotalH + barH;

        LayeredBitmap fullBmp;
        if (!fullBmp.create(cardTotalW, fullH)) return;
        // Copy card pixels to top of fullBmp
        std::memcpy(fullBmp.bits, cardBmp.bits, size_t(cardTotalW) * size_t(cardTotalH) * 4);

        Gdiplus::Bitmap canvas(fullBmp.width, fullBmp.height, fullBmp.width * 4, PixelFormat32bppPARGB,
                               static_cast<BYTE*>(fullBmp.bits));
        Gdiplus::Graphics g(&canvas);
        g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
        g.SetTextRenderingHint(Gdiplus::TextRenderingHintAntiAliasGridFit);

        float pad = 14.0f * scale;
        float cw = float(cardTotalW) - pad * 2.0f;
        float ch = float(cardTotalH) - pad * 2.0f;

        // Crisp dashed sky-blue selection outline around the draggable card
        Gdiplus::GraphicsPath outline;
        addRoundedRect(outline, pad, pad, cw, ch, 14.0f * scale);
        Gdiplus::Pen dashPen(Gdiplus::Color(235, 14, 165, 233), std::max(1.8f, 2.2f * scale));
        float dashes[2] = {5.0f, 3.5f};
        dashPen.SetDashPattern(dashes, 2);
        g.DrawPath(&dashPen, &outline);

        // Sleek floating toolbar right below the card: coords + [保存] + [取消]
        float by = float(cardTotalH) - 4.0f * scale;
        float bh = 30.0f * scale;
        Gdiplus::GraphicsPath barPath;
        addRoundedRect(barPath, pad, by, cw, bh, 9.0f * scale);
        Gdiplus::SolidBrush barBg(dark ? Gdiplus::Color(242, 15, 23, 42) : Gdiplus::Color(246, 255, 255, 255));
        g.FillPath(&barBg, &barPath);
        Gdiplus::Pen barBorder(dark ? Gdiplus::Color(70, 56, 189, 248) : Gdiplus::Color(70, 2, 132, 199), 1.2f * scale);
        g.DrawPath(&barBorder, &barPath);

        Gdiplus::FontFamily fam(L"Microsoft YaHei UI");
        Gdiplus::Font fInfo(&fam, 11.0f * scale, Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
        Gdiplus::Font fBtn(&fam, 11.5f * scale, Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
        Gdiplus::StringFormat sfL, sfC;
        sfL.SetLineAlignment(Gdiplus::StringAlignmentCenter);
        sfL.SetFormatFlags(Gdiplus::StringFormatFlagsNoWrap);
        sfC.SetAlignment(Gdiplus::StringAlignmentCenter);
        sfC.SetLineAlignment(Gdiplus::StringAlignmentCenter);

        int pxPct = int(std::round(normX() / 10.0));
        int pyPct = int(std::round(normY() / 10.0));
        std::wstring coordTxt = L"拖动定位 · X " + std::to_wstring(pxPct) + L"%  Y " + std::to_wstring(pyPct) + L"%";
        Gdiplus::SolidBrush infoBr(dark ? Gdiplus::Color(255, 203, 213, 225) : Gdiplus::Color(255, 51, 65, 85));
        g.DrawString(coordTxt.c_str(), -1, &fInfo,
                     Gdiplus::RectF(pad + 10.0f * scale, by, cw - 122.0f * scale, bh), &sfL, &infoBr);

        float btnW = 48.0f * scale;
        float btnH = 22.0f * scale;
        float btnY = by + (bh - btnH) * 0.5f;
        cancelBtn = Gdiplus::RectF(pad + cw - btnW - 6.0f * scale, btnY, btnW, btnH);
        saveBtn = Gdiplus::RectF(cancelBtn.X - btnW - 6.0f * scale, btnY, btnW, btnH);

        Gdiplus::GraphicsPath sp, cp;
        addRoundedRect(sp, saveBtn.X, saveBtn.Y, saveBtn.Width, saveBtn.Height, 6.0f * scale);
        addRoundedRect(cp, cancelBtn.X, cancelBtn.Y, cancelBtn.Width, cancelBtn.Height, 6.0f * scale);
        Gdiplus::SolidBrush saveBg(hoverBtn == 1 ? Gdiplus::Color(255, 3, 105, 161) : Gdiplus::Color(255, 14, 165, 233));
        Gdiplus::SolidBrush cancelBg(hoverBtn == 2
                                         ? (dark ? Gdiplus::Color(255, 51, 65, 85) : Gdiplus::Color(255, 226, 232, 240))
                                         : (dark ? Gdiplus::Color(255, 30, 41, 59) : Gdiplus::Color(255, 241, 245, 249)));
        g.FillPath(&saveBg, &sp);
        g.FillPath(&cancelBg, &cp);
        Gdiplus::SolidBrush whiteBr(Gdiplus::Color(255, 255, 255, 255));
        Gdiplus::SolidBrush cancelFg(dark ? Gdiplus::Color(255, 226, 232, 240) : Gdiplus::Color(255, 51, 65, 85));
        g.DrawString(L"保存", -1, &fBtn, saveBtn, &sfC, &whiteBr);
        g.DrawString(L"取消", -1, &fBtn, cancelBtn, &sfC, &cancelFg);

        pushLayered(hwnd, fullBmp, curX, curY, 255);
    }
};

LRESULT CALLBACK dragPickerProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    auto* st = reinterpret_cast<DragPickerState*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (msg == WM_NCCREATE) {
        st = static_cast<DragPickerState*>(reinterpret_cast<CREATESTRUCTW*>(lp)->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(st));
    }
    if (!st) return DefWindowProcW(hwnd, msg, wp, lp);

    auto inRect = [](const Gdiplus::RectF& r, float x, float y) {
        return x >= r.X && x <= r.X + r.Width && y >= r.Y && y <= r.Y + r.Height;
    };

    switch (msg) {
    case WM_SETCURSOR: {
        POINT pt{};
        GetCursorPos(&pt);
        ScreenToClient(hwnd, &pt);
        float fx = float(pt.x), fy = float(pt.y);
        bool overBtn = inRect(st->saveBtn, fx, fy) || inRect(st->cancelBtn, fx, fy);
        SetCursor(LoadCursorW(nullptr, overBtn ? IDC_HAND : IDC_SIZEALL));
        return TRUE;
    }
    case WM_LBUTTONDOWN: {
        float fx = float(short(LOWORD(lp))), fy = float(short(HIWORD(lp)));
        if (inRect(st->saveBtn, fx, fy)) {
            st->accepted = true;
            st->done = true;
            DestroyWindow(hwnd);
            return 0;
        }
        if (inRect(st->cancelBtn, fx, fy)) {
            st->done = true;
            DestroyWindow(hwnd);
            return 0;
        }
        st->dragging = true;
        POINT pt{};
        GetCursorPos(&pt);
        st->dragOffset = {pt.x - st->curX, pt.y - st->curY};
        SetCapture(hwnd);
        return 0;
    }
    case WM_MOUSEMOVE: {
        if (st->dragging) {
            POINT pt{};
            GetCursorPos(&pt);
            int nx = std::max(st->minX, std::min(st->maxX, int(pt.x - st->dragOffset.x)));
            int ny = std::max(st->minY, std::min(st->maxY, int(pt.y - st->dragOffset.y)));
            // Gentle magnetic snap to exact center (50%) within 12px
            int midX = (st->minX + st->maxX) / 2;
            int midY = (st->minY + st->maxY) / 2;
            int snapPx = int(std::round(12.0f * st->scale));
            if (std::abs(nx - midX) <= snapPx) nx = midX;
            if (std::abs(ny - midY) <= snapPx) ny = midY;
            if (nx != st->curX || ny != st->curY) {
                st->curX = nx;
                st->curY = ny;
                st->renderAndPush(hwnd);
            }
            return 0;
        }
        float fx = float(short(LOWORD(lp))), fy = float(short(HIWORD(lp)));
        int nh = inRect(st->saveBtn, fx, fy) ? 1 : (inRect(st->cancelBtn, fx, fy) ? 2 : 0);
        if (nh != st->hoverBtn) {
            st->hoverBtn = nh;
            st->renderAndPush(hwnd);
        }
        return 0;
    }
    case WM_LBUTTONUP:
        if (st->dragging) {
            st->dragging = false;
            ReleaseCapture();
        }
        return 0;
    case WM_LBUTTONDBLCLK:
        st->accepted = true;
        st->done = true;
        DestroyWindow(hwnd);
        return 0;
    case WM_RBUTTONUP:
        st->done = true;
        DestroyWindow(hwnd);
        return 0;
    case WM_KEYDOWN:
        if (wp == VK_RETURN) {
            st->accepted = true;
            st->done = true;
            DestroyWindow(hwnd);
        } else if (wp == VK_ESCAPE) {
            st->done = true;
            DestroyWindow(hwnd);
        }
        return 0;
    case WM_CLOSE:
        st->done = true;
        DestroyWindow(hwnd);
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

} // namespace

bool dragPickOsdPosition(HWND ownerHwnd, const NotifyConfig& cfg, ThemeMode theme, int& outX, int& outY) {
    GdiplusSession gdip;
    WNDCLASSW wc{};
    if (!GetClassInfoW(GetModuleHandleW(nullptr), kDragPickerClass, &wc)) {
        wc.style = CS_DBLCLKS;
        wc.lpfnWndProc = dragPickerProc;
        wc.hInstance = GetModuleHandleW(nullptr);
        wc.lpszClassName = kDragPickerClass;
        wc.hCursor = LoadCursorW(nullptr, IDC_SIZEALL);
        RegisterClassW(&wc);
    }

    DragPickerState st;
    st.mon = selectTargetMonitor(cfg.monitorTarget);
    st.scale = std::max(1.0f, float(st.mon.dpi) / 96.0f);
    st.dark = effectiveDarkTheme(theme);
    st.payload.title = cfg.title.empty() ? L"已切换音频设备" : cfg.title;
    st.payload.body = formatTemplate(cfg.bodyTemplate, L"游戏耳机（拖拽定位预览）", L"Headphones", 1, 2);
    st.payload.rawDeviceName = L"Headphones";
    st.payload.cycleIndex = 1;
    st.payload.cycleTotal = 2;

    LayeredBitmap probe;
    if (!renderOsdCard(probe, st.scale, st.dark, st.payload)) return false;
    st.cardTotalW = probe.width;
    st.cardTotalH = probe.height;
    st.barH = int(std::round(36.0f * st.scale));

    const int margin = int(std::round(20.0f * st.scale));
    const int shadowPad = int(std::round(14.0f * st.scale));
    const RECT& r = st.mon.workArea;
    st.minX = r.left + margin - shadowPad;
    st.maxX = std::max(st.minX, int(r.right - st.cardTotalW - margin + shadowPad));
    st.minY = r.top + margin - shadowPad;
    st.maxY = std::max(st.minY, int(r.bottom - st.cardTotalH - margin + shadowPad));

    POINT startPt = computeOsdOrigin(st.mon, cfg, st.cardTotalW, st.cardTotalH, st.scale);
    st.curX = std::max(st.minX, std::min(st.maxX, int(startPt.x)));
    st.curY = std::max(st.minY, std::min(st.maxY, int(startPt.y)));

    if (ownerHwnd) EnableWindow(ownerHwnd, FALSE);
    DWORD exStyle = WS_EX_LAYERED | WS_EX_TOPMOST | WS_EX_TOOLWINDOW;
    HWND hwnd = CreateWindowExW(exStyle, kDragPickerClass, L"拖拽定位 OSD", WS_POPUP,
                                st.curX, st.curY, st.cardTotalW, st.cardTotalH + st.barH,
                                ownerHwnd, nullptr, GetModuleHandleW(nullptr), &st);
    if (!hwnd) {
        if (ownerHwnd) EnableWindow(ownerHwnd, TRUE);
        return false;
    }

    st.renderAndPush(hwnd);
    ShowWindow(hwnd, SW_SHOW);
    SetForegroundWindow(hwnd);

    MSG msg{};
    while (!st.done && GetMessageW(&msg, nullptr, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }

    if (IsWindow(hwnd)) DestroyWindow(hwnd);
    if (ownerHwnd) {
        EnableWindow(ownerHwnd, TRUE);
        SetForegroundWindow(ownerHwnd);
    }

    if (st.accepted) {
        outX = st.normX();
        outY = st.normY();
        return true;
    }
    return false;
}

} // namespace sds
