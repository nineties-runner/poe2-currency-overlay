#include "settings_ui.h"
#include "ui_font.h"

#include <gdiplus.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>

namespace {

const wchar_t* kSettingsClassName = L"PoE2CurrencyOverlaySettingsClass";

constexpr int kWinW = 580;
constexpr int kWinH = 600;

constexpr int kCloseX = kWinW - 42;
constexpr int kCloseY = 15;
constexpr int kCloseSz = 26;

constexpr int kTabY = 58;
constexpr int kTabH = 32;
constexpr int kTabW = 118;
constexpr int kTabGap = 6;
constexpr int kTabX0 = 45;

constexpr int kPanelX = 24;
constexpr int kPanelY = 90;
constexpr int kPanelW = kWinW - 48;
constexpr int kPanelH = 434;

constexpr int kCtrlX = 266;
constexpr int kSliderW = 210;

constexpr int kBtnY = 540;
constexpr int kBtnH = 38;
constexpr int kBtnW = 168;
constexpr int kBtnX[2] = {112, 300};  // Defaults, Close

const char* kCatNames[15] = {
    "Currency", "Essences", "Delirium", "Breach", "Ritual",
    "Expedition", "Runes", "Abyss", "Fragments", "Vaal",
    "Forgemarks", "Verisium", "Custom", "UncutGems", "Waystones"
};

const wchar_t* kHkLabels[6] = {
    L"Open Settings", L"Pause / Resume", L"Debug Hud",
    L"Freeze Screen", L"Manual Calibrate", L"Add Custom Icon"
};

std::wstring to_wide_ui(const std::string& s) {
    if (s.empty()) return L"";
    int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), nullptr, 0);
    std::wstring out(n, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), &out[0], n);
    return out;
}

std::string vk_to_hotkey_string(WPARAM vk) {
    if (vk == VK_BACK || vk == VK_DELETE) return "none";
    if (vk == VK_CONTROL || vk == VK_SHIFT || vk == VK_MENU ||
        vk == VK_LCONTROL || vk == VK_RCONTROL || vk == VK_LSHIFT ||
        vk == VK_RSHIFT || vk == VK_LMENU || vk == VK_RMENU || vk == VK_ESCAPE) {
        return "";
    }

    std::string key;
    if (vk >= VK_F1 && vk <= VK_F12) {
        key = "F" + std::to_string(static_cast<int>(vk - VK_F1 + 1));
    } else if (vk >= 'A' && vk <= 'Z') {
        key.push_back(static_cast<char>(vk));
    } else if (vk >= '0' && vk <= '9') {
        key.push_back(static_cast<char>(vk));
    } else if (vk == VK_INSERT) {
        key = "Insert";
    } else if (vk == VK_HOME) {
        key = "Home";
    } else if (vk == VK_END) {
        key = "End";
    } else if (vk == VK_PRIOR) {
        key = "PgUp";
    } else if (vk == VK_NEXT) {
        key = "PgDn";
    } else {
        return "";
    }

    std::string out;
    if (GetKeyState(VK_CONTROL) & 0x8000) out += "Ctrl+";
    if (GetKeyState(VK_MENU) & 0x8000) out += "Alt+";
    if (GetKeyState(VK_SHIFT) & 0x8000) out += "Shift+";
    out += key;
    return out;
}

bool pt_in_rect(int x, int y, int rx, int ry, int rw, int rh) {
    return x >= rx && x < rx + rw && y >= ry && y < ry + rh;
}

// Fast deterministic 2D value noise for organic stone & distressed antique-gold parchment
inline float hash2(int x, int y) {
    uint32_t n = static_cast<uint32_t>(x * 374761393 + y * 668265263);
    n = (n ^ (n >> 13)) * 1274126177u;
    return static_cast<float>((n ^ (n >> 16)) & 0xFFFFu) / 65535.0f;
}

float value_noise(float x, float y) {
    int ix = static_cast<int>(std::floor(x));
    int iy = static_cast<int>(std::floor(y));
    float fx = x - ix;
    float fy = y - iy;
    fx = fx * fx * (3.0f - 2.0f * fx);
    fy = fy * fy * (3.0f - 2.0f * fy);
    float a = hash2(ix, iy);
    float b = hash2(ix + 1, iy);
    float c = hash2(ix, iy + 1);
    float d = hash2(ix + 1, iy + 1);
    return (a + (b - a) * fx) + ((c - a) + (a - b - c + d) * fx) * fy;
}

float fbm3(float x, float y) {
    return 0.55f * value_noise(x, y) +
           0.30f * value_noise(x * 2.13f + 17.3f, y * 2.13f + 9.1f) +
           0.15f * value_noise(x * 4.31f + 31.7f, y * 4.31f + 43.2f);
}

void add_pill_path(Gdiplus::GraphicsPath& path, float x, float y, float w, float h) {
    float r = h * 0.5f;
    path.AddArc(x, y, h, h, 90.0f, 180.0f);
    path.AddArc(x + w - h, y, h, h, 270.0f, 180.0f);
    path.CloseFigure();
    (void)r;
}

}  // namespace

void SettingsWindow::free_chrome_bitmap() {
    if (chrome_bmp_) {
        delete chrome_bmp_;
        chrome_bmp_ = nullptr;
    }
}

void SettingsWindow::build_chrome_bitmap() {
    free_chrome_bitmap();
    chrome_bmp_ = new Gdiplus::Bitmap(kWinW, kWinH, PixelFormat32bppARGB);

    // 1. Procedural carved basalt stone slab + mottled distressed gold Options plaque
    Gdiplus::Rect rc(0, 0, kWinW, kWinH);
    Gdiplus::BitmapData bd;
    if (chrome_bmp_->LockBits(&rc, Gdiplus::ImageLockModeWrite, PixelFormat32bppARGB, &bd) == Gdiplus::Ok) {
        uint8_t* base = static_cast<uint8_t*>(bd.Scan0);

        const float plq_x0 = (kWinW - 256.0f) * 0.5f;
        const float plq_x1 = plq_x0 + 256.0f;
        const float plq_y0 = 11.0f;
        const float plq_y1 = plq_y0 + 38.0f;
        const float plq_cx = (plq_x0 + plq_x1) * 0.5f;
        const float plq_cy = (plq_y0 + plq_y1) * 0.5f;

        for (int y = 0; y < kWinH; ++y) {
            uint8_t* row = base + y * bd.Stride;
            for (int x = 0; x < kWinW; ++x) {
                float n = fbm3(x * 0.045f, y * 0.045f);
                float fine = value_noise(x * 0.22f, y * 0.22f);

                // Base carved dark stone
                float r = 20.0f + n * 14.0f + fine * 3.0f;
                float g = 19.0f + n * 13.0f + fine * 3.0f;
                float b = 17.5f + n * 11.0f + fine * 2.5f;

                // Top dark frieze band (y < 58)
                if (y < 58) {
                    r *= 0.68f;
                    g *= 0.67f;
                    b *= 0.65f;
                }

                // Subtle edge vignette on outer stone
                int edge_d = std::min({x, y, kWinW - 1 - x, kWinH - 1 - y});
                if (edge_d < 16) {
                    float vig = 0.55f + 0.45f * (edge_d / 16.0f);
                    r *= vig;
                    g *= vig;
                    b *= vig;
                }

                // Inner recessed panel interior
                if (x > kPanelX + 2 && x < kPanelX + kPanelW - 2 &&
                    y > kPanelY + 2 && y < kPanelY + kPanelH - 2) {
                    r = 14.5f + n * 6.5f;
                    g = 14.0f + n * 6.2f;
                    b = 13.0f + n * 5.5f;

                    // Soft 14px inward dark vignette inside panel
                    int pd = std::min({x - kPanelX, y - kPanelY,
                                       (kPanelX + kPanelW) - x, (kPanelY + kPanelH) - y});
                    if (pd < 14) {
                        float pv = 0.40f + 0.60f * (pd / 14.0f);
                        r *= pv;
                        g *= pv;
                        b *= pv;
                    }
                }

                // Distressed antique-gold Options scroll plaque
                if (x >= plq_x0 && x <= plq_x1 && y >= plq_y0 && y <= plq_y1) {
                    float dx = (x - plq_cx) / 128.0f;
                    float dy = (y - plq_cy) / 19.0f;
                    float radial = std::clamp(1.0f - (dx * dx * 0.58f + dy * dy * 0.36f), 0.0f, 1.0f);
                    float mottle = fbm3(x * 0.075f + 5.0f, y * 0.095f + 11.0f);
                    float sheen = std::clamp(radial * 0.85f + mottle * 0.45f - 0.12f, 0.0f, 1.0f);

                    r = 104.0f + sheen * 134.0f;
                    g = 82.0f  + sheen * 126.0f;
                    b = 40.0f  + sheen * 102.0f;
                }

                uint8_t* p = row + x * 4;
                p[0] = static_cast<uint8_t>(std::clamp(b, 0.0f, 255.0f));
                p[1] = static_cast<uint8_t>(std::clamp(g, 0.0f, 255.0f));
                p[2] = static_cast<uint8_t>(std::clamp(r, 0.0f, 255.0f));
                p[3] = 255;
            }
        }
        chrome_bmp_->UnlockBits(&bd);
    }

    // 2. Vector architectural moldings, watermark, and engraved Options title
    Gdiplus::Graphics g(chrome_bmp_);
    g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
    g.SetTextRenderingHint(Gdiplus::TextRenderingHintAntiAlias);

    // Outer chiseled stone bevel
    Gdiplus::Pen p_out_hi(Gdiplus::Color(220, 74, 65, 50), 1.5f);
    Gdiplus::Pen p_out_dk(Gdiplus::Color(255, 8, 7, 6), 2.0f);
    g.DrawRectangle(&p_out_dk, 0.5f, 0.5f, kWinW - 2.0f, kWinH - 2.0f);
    g.DrawRectangle(&p_out_hi, 2.0f, 2.0f, kWinW - 5.0f, kWinH - 5.0f);

    // Top horizontal chiseled molding below frieze
    Gdiplus::Pen p_ledge_hi(Gdiplus::Color(160, 86, 74, 54), 1.0f);
    Gdiplus::Pen p_ledge_dk(Gdiplus::Color(240, 6, 5, 4), 2.0f);
    g.DrawLine(&p_ledge_dk, 4, 57, kWinW - 4, 57);
    g.DrawLine(&p_ledge_hi, 4, 59, kWinW - 4, 59);

    // Plaque ornate tarnished-bronze frame + engraved "Options" title
    float plq_x = (kWinW - 256.0f) * 0.5f;
    float plq_y = 11.0f;
    Gdiplus::Pen plq_sh(Gdiplus::Color(180, 0, 0, 0), 3.0f);
    g.DrawRectangle(&plq_sh, plq_x + 1.0f, plq_y + 2.0f, 256.0f, 38.0f);
    Gdiplus::Pen plq_outer(Gdiplus::Color(255, 84, 66, 34), 2.0f);
    Gdiplus::Pen plq_inner(Gdiplus::Color(190, 240, 218, 156), 1.0f);
    g.DrawRectangle(&plq_outer, plq_x, plq_y, 256.0f, 38.0f);
    g.DrawRectangle(&plq_inner, plq_x + 2.5f, plq_y + 2.5f, 251.0f, 33.0f);

    Gdiplus::Font f_title(UiFonts::smallcaps(), 22.0f, Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
    Gdiplus::StringFormat fmt_c;
    fmt_c.SetAlignment(Gdiplus::StringAlignmentCenter);
    fmt_c.SetLineAlignment(Gdiplus::StringAlignmentCenter);
    draw_poe_string(g, L"Options", f_title, Gdiplus::RectF(plq_x, plq_y - 1.0f, 256.0f, 38.0f), fmt_c,
                    Gdiplus::Color(245, 28, 21, 12), 1.0f, Gdiplus::Color(115, 252, 236, 185));

    // Faint engraved astrolabe / gear ring watermark inside inner panel (PoE2 Options signature)
    float wcx = kPanelX + kPanelW * 0.5f;
    float wcy = kPanelY + kPanelH * 0.50f;
    Gdiplus::Pen p_wm1(Gdiplus::Color(11, 210, 195, 165), 14.0f);
    Gdiplus::Pen p_wm2(Gdiplus::Color(13, 210, 195, 165), 2.0f);
    g.DrawEllipse(&p_wm1, wcx - 118.0f, wcy - 118.0f, 236.0f, 236.0f);
    g.DrawEllipse(&p_wm2, wcx - 150.0f, wcy - 150.0f, 300.0f, 300.0f);
    g.DrawEllipse(&p_wm2, wcx - 72.0f,  wcy - 72.0f,  144.0f, 144.0f);

    // Recessed 3-layer tarnished antique-brass inner panel frame
    Gdiplus::Pen p_moat(Gdiplus::Color(255, 6, 5, 4), 2.5f);
    Gdiplus::Pen p_brass_hi(Gdiplus::Color(235, 102, 86, 58), 1.4f);
    Gdiplus::Pen p_brass_in(Gdiplus::Color(180, 62, 52, 36), 1.0f);
    g.DrawRectangle(&p_moat, static_cast<float>(kPanelX - 2), static_cast<float>(kPanelY - 2),
                    static_cast<float>(kPanelW + 4), static_cast<float>(kPanelH + 4));
    g.DrawRectangle(&p_brass_hi, static_cast<float>(kPanelX), static_cast<float>(kPanelY),
                    static_cast<float>(kPanelW), static_cast<float>(kPanelH));
    g.DrawRectangle(&p_brass_in, static_cast<float>(kPanelX + 3), static_cast<float>(kPanelY + 3),
                    static_cast<float>(kPanelW - 6), static_cast<float>(kPanelH - 6));
}

void SettingsWindow::open(HINSTANCE hInst, const AppConfig& cfg, bool initial_frozen,
                          const UiUpdateState& initial_upd, SettingsCallbacks cbs) {
    if (hwnd_ && IsWindow(hwnd_)) {
        frozen_ = initial_frozen;
        upd_state_ = initial_upd;
        InvalidateRect(hwnd_, nullptr, FALSE);
        SetForegroundWindow(hwnd_);
        return;
    }

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = wnd_proc;
    wc.hInstance = hInst;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hbrBackground = nullptr;
    wc.lpszClassName = kSettingsClassName;
    wc.hIcon = LoadIconW(hInst, MAKEINTRESOURCEW(101));
    RegisterClassExW(&wc);

    cfg_ = cfg;
    frozen_ = initial_frozen;
    upd_state_ = initial_upd;
    cbs_ = std::move(cbs);
    active_tab_ = 0;
    dragging_slider_ = 0;
    capturing_hk_ = -1;
    hover_btn_ = -1;

    build_chrome_bitmap();

    int sx = (GetSystemMetrics(SM_CXSCREEN) - kWinW) / 2;
    int sy = (GetSystemMetrics(SM_CYSCREEN) - kWinH) / 2;

    hwnd_ = CreateWindowExW(
        WS_EX_TOPMOST | WS_EX_APPWINDOW,
        kSettingsClassName,
        L"PoE2 Currency Overlay — Options",
        WS_POPUP,
        sx, sy, kWinW, kWinH,
        nullptr, nullptr, hInst, this);

    if (!hwnd_) return;

    ShowWindow(hwnd_, SW_SHOW);
    UpdateWindow(hwnd_);
    SetForegroundWindow(hwnd_);
}

void SettingsWindow::close() {
    if (hwnd_ && IsWindow(hwnd_)) {
        DestroyWindow(hwnd_);
    }
    hwnd_ = nullptr;
    free_chrome_bitmap();
}

void SettingsWindow::set_frozen(bool frozen) {
    frozen_ = frozen;
    if (hwnd_ && IsWindow(hwnd_)) {
        InvalidateRect(hwnd_, nullptr, FALSE);
    }
}

void SettingsWindow::set_update_state(const UiUpdateState& st) {
    upd_state_ = st;
    if (hwnd_ && IsWindow(hwnd_)) {
        InvalidateRect(hwnd_, nullptr, FALSE);
    }
}

void SettingsWindow::notify_change(bool save_disk) {
    if (cbs_.on_change) {
        cbs_.on_change(cfg_, save_disk);
    }
}

void SettingsWindow::paint(HDC hdc) {
    HDC mem = CreateCompatibleDC(hdc);
    HBITMAP bmp = CreateCompatibleBitmap(hdc, kWinW, kWinH);
    HGDIOBJ old = SelectObject(mem, bmp);

    {
        Gdiplus::Graphics g(mem);
        g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
        g.SetTextRenderingHint(Gdiplus::TextRenderingHintAntiAlias);

        if (chrome_bmp_) {
            g.DrawImage(chrome_bmp_, 0, 0, kWinW, kWinH);
        }

        Gdiplus::Font f_tab(UiFonts::smallcaps(), 14.5f, Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
        Gdiplus::Font f_sec(UiFonts::smallcaps(), 19.0f, Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
        Gdiplus::Font f_lbl(UiFonts::smallcaps(), 15.5f, Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
        Gdiplus::Font f_val(UiFonts::regular(),   14.5f, Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
        Gdiplus::Font f_btn(UiFonts::smallcaps(), 15.5f, Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);

        Gdiplus::StringFormat fmt_c;
        fmt_c.SetAlignment(Gdiplus::StringAlignmentCenter);
        fmt_c.SetLineAlignment(Gdiplus::StringAlignmentCenter);

        Gdiplus::StringFormat fmt_l;
        fmt_l.SetAlignment(Gdiplus::StringAlignmentNear);
        fmt_l.SetLineAlignment(Gdiplus::StringAlignmentCenter);

        const Gdiplus::Color col_sec(234, 224, 220, 210);    // Soft ivory (Display Settings)
        const Gdiplus::Color col_lbl(230, 196, 176, 136);    // Warm muted parchment (Renderer)
        const Gdiplus::Color col_val(232, 224, 220, 210);    // Soft silver-cream
        const Gdiplus::Color col_muted(215, 134, 126, 112);  // Inactive stone tab

        // 1. Round ruby-enamel close button [x]
        {
            Gdiplus::GraphicsPath cp;
            cp.AddEllipse(static_cast<float>(kCloseX), static_cast<float>(kCloseY),
                          static_cast<float>(kCloseSz), static_cast<float>(kCloseSz));
            Gdiplus::PathGradientBrush pgb(&cp);
            pgb.SetCenterColor(hover_btn_ == 3 ? Gdiplus::Color(255, 185, 52, 34) : Gdiplus::Color(255, 148, 36, 22));
            Gdiplus::Color sur[1] = {Gdiplus::Color(255, 56, 12, 8)};
            int cnt = 1;
            pgb.SetSurroundColors(sur, &cnt);
            g.FillPath(&pgb, &cp);

            Gdiplus::Pen ring_out(Gdiplus::Color(255, 16, 13, 10), 2.2f);
            Gdiplus::Pen ring_in(Gdiplus::Color(245, 178, 142, 78), 1.4f);
            g.DrawEllipse(&ring_out, kCloseX - 1, kCloseY - 1, kCloseSz + 2, kCloseSz + 2);
            g.DrawEllipse(&ring_in, kCloseX, kCloseY, kCloseSz, kCloseSz);

            Gdiplus::Pen pen_x(Gdiplus::Color(235, 232, 216, 182), 1.8f);
            g.DrawLine(&pen_x, kCloseX + 8, kCloseY + 8, kCloseX + kCloseSz - 8, kCloseY + kCloseSz - 8);
            g.DrawLine(&pen_x, kCloseX + kCloseSz - 8, kCloseY + 8, kCloseX + 8, kCloseY + kCloseSz - 8);
        }

        // 2. Sculpted Chamfered Stone Tabs (General | Hotkeys | Categories | Debug)
        const wchar_t* tabs[4] = {L"General", L"Hotkeys", L"Categories", L"Debug"};
        for (int i = 0; i < 4; ++i) {
            float tx = static_cast<float>(kTabX0 + i * (kTabW + kTabGap));
            float ty = static_cast<float>(kTabY);
            float tw = static_cast<float>(kTabW);
            float th = static_cast<float>(kTabH);
            bool act = (i == active_tab_);

            Gdiplus::PointF poly[6] = {
                {tx, ty + th},
                {tx + 5.0f, ty + 5.0f},
                {tx + 10.0f, ty},
                {tx + tw - 10.0f, ty},
                {tx + tw - 5.0f, ty + 5.0f},
                {tx + tw, ty + th}
            };
            Gdiplus::LinearGradientBrush tb(
                Gdiplus::PointF(tx, ty), Gdiplus::PointF(tx, ty + th),
                act ? Gdiplus::Color(255, 58, 53, 45) : Gdiplus::Color(255, 34, 32, 28),
                act ? Gdiplus::Color(255, 28, 25, 21) : Gdiplus::Color(255, 19, 18, 16));
            Gdiplus::Pen tp(act ? Gdiplus::Color(235, 130, 110, 74) : Gdiplus::Color(220, 62, 55, 45), 1.2f);
            g.FillPolygon(&tb, poly, 6);
            g.DrawPolygon(&tp, poly, 6);

            draw_poe_string(g, tabs[i], f_tab, Gdiplus::RectF(tx, ty + 1.0f, tw, th), fmt_c,
                            act ? Gdiplus::Color(240, 224, 212, 184) : col_muted, 1.1f);
        }

        // Helpers for PoE2 controls
        auto draw_row_band = [&](int row_idx, int y, int h) {
            Gdiplus::SolidBrush rb(row_idx % 2 == 1 ? Gdiplus::Color(11, 255, 248, 228)
                                                    : Gdiplus::Color(16, 0, 0, 0));
            g.FillRectangle(&rb, kPanelX + 5, y, kPanelW - 10, h);
        };

        auto draw_circle_toggle = [&](int cx, int cy, bool checked) {
            // Outer sunken groove
            Gdiplus::Pen p_groove(Gdiplus::Color(255, 5, 4, 4), 2.2f);
            g.DrawEllipse(&p_groove, cx - 1, cy - 1, 24, 24);

            // Concave dark well
            Gdiplus::LinearGradientBrush well(
                Gdiplus::Point(cx, cy), Gdiplus::Point(cx, cy + 22),
                Gdiplus::Color(255, 10, 9, 8), Gdiplus::Color(255, 24, 22, 19));
            g.FillEllipse(&well, cx, cy, 22, 22);

            // Directional metallic bronze ring
            Gdiplus::LinearGradientBrush ring_br(
                Gdiplus::Point(cx, cy), Gdiplus::Point(cx + 22, cy + 22),
                checked ? Gdiplus::Color(255, 184, 152, 86) : Gdiplus::Color(255, 104, 90, 64),
                checked ? Gdiplus::Color(255, 92, 74, 38) : Gdiplus::Color(255, 44, 38, 28));
            Gdiplus::Pen ring_pen(&ring_br, 1.8f);
            g.DrawEllipse(&ring_pen, cx, cy, 22, 22);

            if (checked) {
                Gdiplus::GraphicsPath orb;
                orb.AddEllipse(static_cast<float>(cx + 4), static_cast<float>(cy + 4), 14.0f, 14.0f);
                Gdiplus::PathGradientBrush pgb(&orb);
                pgb.SetCenterPoint(Gdiplus::PointF(static_cast<float>(cx + 9), static_cast<float>(cy + 9)));
                pgb.SetCenterColor(Gdiplus::Color(255, 238, 206, 122));
                Gdiplus::Color sur[1] = {Gdiplus::Color(255, 108, 82, 34)};
                int cnt = 1;
                pgb.SetSurroundColors(sur, &cnt);
                g.FillPath(&pgb, &orb);
            }
        };

        auto draw_pill_slider = [&](int x, int cy, int w, float t, const wchar_t* val_text) {
            t = std::clamp(t, 0.0f, 1.0f);
            float fx = static_cast<float>(x);
            float fy = static_cast<float>(cy - 5);
            float fw = static_cast<float>(w);
            float fh = 10.0f;

            // Sunken rounded pill track
            Gdiplus::GraphicsPath track;
            add_pill_path(track, fx, fy, fw, fh);
            Gdiplus::SolidBrush tr_bg(Gdiplus::Color(255, 9, 8, 7));
            Gdiplus::Pen tr_bd(Gdiplus::Color(255, 66, 58, 44), 1.2f);
            g.FillPath(&tr_bg, &track);

            // Muted olive-brass gradient fill
            float fill_w = std::max(0.0f, t * (fw - 4.0f));
            if (fill_w > 4.0f) {
                Gdiplus::GraphicsPath fp;
                add_pill_path(fp, fx + 2.0f, fy + 2.0f, std::max(6.0f, fill_w), fh - 4.0f);
                Gdiplus::LinearGradientBrush fbr(
                    Gdiplus::PointF(fx, fy), Gdiplus::PointF(fx, fy + fh),
                    Gdiplus::Color(255, 142, 120, 68), Gdiplus::Color(255, 76, 62, 33));
                g.FillPath(&fbr, &fp);
            }
            g.DrawPath(&tr_bd, &track);

            // 4-facet 3D bronze diamond thumb
            float tx = fx + t * fw;
            float fcy = static_cast<float>(cy);
            float r = 10.0f;
            Gdiplus::PointF top{tx, fcy - r}, right{tx + r, fcy}, bot{tx, fcy + r}, left{tx - r, fcy}, ctr{tx, fcy};

            // Drop shadow
            Gdiplus::PointF sh_pts[4] = {{tx + 1.0f, fcy - r + 2.0f}, {tx + r + 1.0f, fcy + 2.0f},
                                         {tx + 1.0f, fcy + r + 2.0f}, {tx - r + 1.0f, fcy + 2.0f}};
            Gdiplus::SolidBrush sh_br(Gdiplus::Color(150, 0, 0, 0));
            g.FillPolygon(&sh_br, sh_pts, 4);

            // 4 shaded facets
            Gdiplus::SolidBrush f_tl(Gdiplus::Color(255, 194, 166, 108));
            Gdiplus::SolidBrush f_tr(Gdiplus::Color(255, 142, 118, 70));
            Gdiplus::SolidBrush f_bl(Gdiplus::Color(255, 98, 80, 46));
            Gdiplus::SolidBrush f_br(Gdiplus::Color(255, 58, 46, 26));
            Gdiplus::PointF t1[3] = {ctr, left, top};
            Gdiplus::PointF t2[3] = {ctr, top, right};
            Gdiplus::PointF t3[3] = {ctr, left, bot};
            Gdiplus::PointF t4[3] = {ctr, right, bot};
            g.FillPolygon(&f_tl, t1, 3);
            g.FillPolygon(&f_tr, t2, 3);
            g.FillPolygon(&f_bl, t3, 3);
            g.FillPolygon(&f_br, t4, 3);

            // Inner dark diamond core
            float ir = 4.2f;
            Gdiplus::PointF in_pts[4] = {{tx, fcy - ir}, {tx + ir, fcy}, {tx, fcy + ir}, {tx - ir, fcy}};
            Gdiplus::SolidBrush in_br(Gdiplus::Color(255, 44, 36, 22));
            g.FillPolygon(&in_br, in_pts, 4);

            Gdiplus::PointF out_pts[4] = {top, right, bot, left};
            Gdiplus::Pen th_bd(Gdiplus::Color(235, 30, 24, 14), 1.2f);
            g.DrawPolygon(&th_bd, out_pts, 4);

            draw_poe_string(g, val_text, f_val,
                            Gdiplus::RectF(fx + fw + 14.0f, fcy - 11.0f, 62.0f, 22.0f), fmt_l, col_val, 1.1f);
        };

        auto draw_recessed_box = [&](int x, int y, int w, int h, const wchar_t* txt, bool active) {
            Gdiplus::SolidBrush bg(active ? Gdiplus::Color(255, 36, 29, 19) : Gdiplus::Color(255, 11, 10, 9));
            Gdiplus::Pen bd(active ? Gdiplus::Color(255, 176, 144, 78) : Gdiplus::Color(255, 64, 56, 44), active ? 1.4f : 1.0f);
            g.FillRectangle(&bg, x, y, w, h);
            g.DrawRectangle(&bd, x, y, w, h);
            draw_poe_string(g, txt, f_val,
                            Gdiplus::RectF(static_cast<float>(x), static_cast<float>(y),
                                           static_cast<float>(w), static_cast<float>(h)),
                            fmt_c, active ? Gdiplus::Color(245, 226, 192, 112) : col_val, 1.0f);
        };

        // --- TAB CONTENT ---
        if (active_tab_ == 0) {
            int y = kPanelY + 18;
            draw_poe_string(g, L"Overlay Settings", f_sec,
                            Gdiplus::RectF(kPanelX + 20.0f, static_cast<float>(y), 320.0f, 26.0f), fmt_l, col_sec, 1.2f);
            y += 38;

            // Row 0: Opacity
            draw_row_band(0, y, 44);
            draw_poe_string(g, L"Opacity", f_lbl, Gdiplus::RectF(kPanelX + 22.0f, static_cast<float>(y), 210.0f, 44.0f), fmt_l, col_lbl);
            wchar_t obuf[16];
            swprintf(obuf, 16, L"%d%%", cfg_.opacity);
            draw_pill_slider(kCtrlX, y + 22, kSliderW, (cfg_.opacity - 10) / 90.0f, obuf);
            y += 46;

            // Row 1: Match Threshold
            draw_row_band(1, y, 44);
            draw_poe_string(g, L"Match Threshold", f_lbl, Gdiplus::RectF(kPanelX + 22.0f, static_cast<float>(y), 210.0f, 44.0f), fmt_l, col_lbl);
            wchar_t tbuf[16];
            swprintf(tbuf, 16, L"%.2f", cfg_.match_threshold);
            draw_pill_slider(kCtrlX, y + 22, kSliderW, (cfg_.match_threshold - 0.50f) / 0.40f, tbuf);
            y += 46;

            // Row 2: Always-On
            draw_row_band(2, y, 44);
            draw_poe_string(g, L"Always-On", f_lbl, Gdiplus::RectF(kPanelX + 22.0f, static_cast<float>(y), 210.0f, 44.0f), fmt_l, col_lbl);
            draw_circle_toggle(kCtrlX, y + 11, cfg_.always_on);
            y += 62;

            // Section 2: Updates & Icon Database
            draw_poe_string(g, L"Updates & Icon Sync", f_sec,
                            Gdiplus::RectF(kPanelX + 20.0f, static_cast<float>(y), 340.0f, 26.0f), fmt_l, col_sec, 1.2f);
            y += 38;

            draw_row_band(3, y, 44);
            draw_poe_string(g, L"Auto-Check On Startup", f_lbl, Gdiplus::RectF(kPanelX + 22.0f, static_cast<float>(y), 220.0f, 44.0f), fmt_l, col_lbl);
            draw_circle_toggle(kCtrlX, y + 11, cfg_.auto_check_updates);
            y += 46;

            draw_row_band(4, y, 44);
            draw_poe_string(g, L"Status", f_lbl, Gdiplus::RectF(kPanelX + 22.0f, static_cast<float>(y), 210.0f, 44.0f), fmt_l, col_lbl);
            draw_poe_string(g, upd_state_.status_text.c_str(), f_val,
                            Gdiplus::RectF(static_cast<float>(kCtrlX), static_cast<float>(y), 250.0f, 44.0f),
                            fmt_l, upd_state_.update_ready ? Gdiplus::Color(245, 232, 198, 114) : col_val, 1.0f);
            y += 46;

            draw_row_band(5, y, 44);
            draw_poe_string(g, L"Software & Icons", f_lbl, Gdiplus::RectF(kPanelX + 22.0f, static_cast<float>(y), 210.0f, 44.0f), fmt_l, col_lbl);
            std::wstring upd_btn = upd_state_.busy
                ? L"Checking..."
                : (upd_state_.update_ready ? (L"Install " + upd_state_.new_version) : L"Check Updates");
            draw_recessed_box(kCtrlX, y + 8, 172, 28, upd_btn.c_str(),
                              upd_state_.update_ready || (hover_btn_ == 4));
        } else if (active_tab_ == 1) {
            int y = kPanelY + 18;
            draw_poe_string(g, L"Keybind Settings", f_sec,
                            Gdiplus::RectF(kPanelX + 20.0f, static_cast<float>(y), 460.0f, 26.0f), fmt_l, col_sec, 1.2f);
            y += 42;

            const std::string* hks[6] = {
                &cfg_.hotkey_settings, &cfg_.hotkey_toggle, &cfg_.hotkey_debug,
                &cfg_.hotkey_freeze, &cfg_.hotkey_calibrate, &cfg_.hotkey_add_icon
            };

            for (int i = 0; i < 6; ++i) {
                draw_row_band(i, y, 50);
                draw_poe_string(g, kHkLabels[i], f_lbl,
                                Gdiplus::RectF(kPanelX + 22.0f, static_cast<float>(y), 220.0f, 50.0f), fmt_l, col_lbl);
                bool cap = (capturing_hk_ == i);
                std::wstring txt = cap ? L"Press key combo..." : to_wide_ui(*hks[i]);
                draw_recessed_box(kCtrlX, y + 10, 220, 30, txt.c_str(), cap);
                y += 52;
            }
        } else if (active_tab_ == 2) {
            int y = kPanelY + 18;
            draw_poe_string(g, L"Highlighted Categories", f_sec,
                            Gdiplus::RectF(kPanelX + 20.0f, static_cast<float>(y), 380.0f, 26.0f), fmt_l, col_sec, 1.2f);
            y += 48;

            for (int i = 0; i < 15; ++i) {
                int col = i % 3;
                int row = i / 3;
                int cx = kPanelX + 24 + col * 168;
                int cy = y + row * 58;
                auto it = cfg_.categories.find(kCatNames[i]);
                bool en = (it != cfg_.categories.end()) && it->second.enabled;
                draw_circle_toggle(cx, cy, en);
                draw_poe_string(g, to_wide_ui(kCatNames[i]).c_str(), f_lbl,
                                Gdiplus::RectF(static_cast<float>(cx + 30), static_cast<float>(cy - 1), 132.0f, 24.0f),
                                fmt_l, en ? col_lbl : col_muted);
            }
        } else {
            // Tab 3: Debug & Calibration
            int y = kPanelY + 18;
            draw_poe_string(g, L"Diagnostics & Calibration", f_sec,
                            Gdiplus::RectF(kPanelX + 20.0f, static_cast<float>(y), 380.0f, 26.0f), fmt_l, col_sec, 1.2f);
            y += 42;

            // Row 0: Auto-Detect Grid
            draw_row_band(0, y, 48);
            draw_poe_string(g, L"Auto-Detect Grid", f_lbl, Gdiplus::RectF(kPanelX + 22.0f, static_cast<float>(y), 220.0f, 48.0f), fmt_l, col_lbl);
            draw_circle_toggle(kCtrlX, y + 13, cfg_.auto_detect_grid);
            y += 50;

            // Row 1: Manual Grid Calibration
            draw_row_band(1, y, 48);
            draw_poe_string(g, L"Manual Calibration", f_lbl, Gdiplus::RectF(kPanelX + 22.0f, static_cast<float>(y), 220.0f, 48.0f), fmt_l, col_lbl);
            draw_recessed_box(kCtrlX, y + 10, 152, 28, L"Calibrate Grid", hover_btn_ == 5);
            y += 50;

            // Row 2: Debug HUD
            draw_row_band(2, y, 48);
            draw_poe_string(g, L"Debug Hud", f_lbl, Gdiplus::RectF(kPanelX + 22.0f, static_cast<float>(y), 220.0f, 48.0f), fmt_l, col_lbl);
            draw_circle_toggle(kCtrlX, y + 13, cfg_.debug_mode);
            y += 50;

            // Row 3: Ignore Right Columns
            draw_row_band(3, y, 48);
            draw_poe_string(g, L"Ignore Right Columns", f_lbl, Gdiplus::RectF(kPanelX + 22.0f, static_cast<float>(y), 220.0f, 48.0f), fmt_l, col_lbl);
            draw_recessed_box(kCtrlX, y + 11, 30, 26, L"-", false);
            wchar_t pbuf[16];
            swprintf(pbuf, 16, L"%d", cfg_.protected_cols_right);
            draw_poe_string(g, pbuf, f_val, Gdiplus::RectF(static_cast<float>(kCtrlX + 32), static_cast<float>(y + 11), 36.0f, 26.0f), fmt_c, col_val);
            draw_recessed_box(kCtrlX + 70, y + 11, 30, 26, L"+", false);
            y += 50;

            // Row 4: Screenshot Freeze
            draw_row_band(4, y, 48);
            draw_poe_string(g, L"Screenshot Freeze", f_lbl, Gdiplus::RectF(kPanelX + 22.0f, static_cast<float>(y), 220.0f, 48.0f), fmt_l, col_lbl);
            draw_recessed_box(kCtrlX, y + 10, 152, 28,
                              frozen_ ? L"Frozen (On)" : L"Toggle Freeze",
                              frozen_ || (hover_btn_ == 4));
            y += 50;

            // Row 5: AppData Folder
            draw_row_band(5, y, 48);
            draw_poe_string(g, L"AppData Directory", f_lbl, Gdiplus::RectF(kPanelX + 22.0f, static_cast<float>(y), 220.0f, 48.0f), fmt_l, col_lbl);
            draw_recessed_box(kCtrlX, y + 10, 152, 28, L"Open Folder", hover_btn_ == 6);
        }

        // 3. PoE2 Bottom Bar (Defaults | Close)
        const wchar_t* btn_labels[2] = {L"Defaults", L"Close"};
        for (int i = 0; i < 2; ++i) {
            bool hov = (hover_btn_ == i);
            int bx = kBtnX[i];

            Gdiplus::SolidBrush sock(Gdiplus::Color(255, 6, 5, 4));
            g.FillRectangle(&sock, bx - 3, kBtnY - 3, kBtnW + 6, kBtnH + 6);

            Gdiplus::LinearGradientBrush bb(
                Gdiplus::Point(bx, kBtnY), Gdiplus::Point(bx, kBtnY + kBtnH),
                hov ? Gdiplus::Color(255, 58, 49, 34) : Gdiplus::Color(255, 34, 30, 24),
                hov ? Gdiplus::Color(255, 86, 66, 36) : Gdiplus::Color(255, 54, 42, 24));
            Gdiplus::Color stops[3] = {
                hov ? Gdiplus::Color(255, 52, 45, 34) : Gdiplus::Color(255, 34, 30, 24),
                hov ? Gdiplus::Color(255, 32, 27, 20) : Gdiplus::Color(255, 20, 18, 15),
                hov ? Gdiplus::Color(255, 90, 69, 36) : Gdiplus::Color(255, 58, 44, 24)
            };
            Gdiplus::REAL pos[3] = {0.0f, 0.55f, 1.0f};
            bb.SetInterpolationColors(stops, pos, 3);
            g.FillRectangle(&bb, bx, kBtnY, kBtnW, kBtnH);

            Gdiplus::Pen bp(hov ? Gdiplus::Color(255, 182, 148, 82) : Gdiplus::Color(255, 102, 85, 54), 1.3f);
            g.DrawRectangle(&bp, bx, kBtnY, kBtnW, kBtnH);

            draw_poe_string(g, btn_labels[i], f_btn,
                            Gdiplus::RectF(static_cast<float>(bx), static_cast<float>(kBtnY),
                                           static_cast<float>(kBtnW), static_cast<float>(kBtnH)),
                            fmt_c, hov ? Gdiplus::Color(245, 240, 224, 186) : Gdiplus::Color(235, 218, 202, 168), 1.2f);
        }
    }

    BitBlt(hdc, 0, 0, kWinW, kWinH, mem, 0, 0, SRCCOPY);
    SelectObject(mem, old);
    DeleteObject(bmp);
    DeleteDC(mem);
}

void SettingsWindow::update_slider_from_x(int slider_id, int x, bool save_disk) {
    float t = std::clamp(static_cast<float>(x - kCtrlX) / kSliderW, 0.0f, 1.0f);
    bool changed = false;
    if (slider_id == 1) {
        int next = std::clamp(10 + static_cast<int>(std::lround(t * 90.0f)), 10, 100);
        if (next != cfg_.opacity) {
            cfg_.opacity = next;
            changed = true;
        }
    } else if (slider_id == 2) {
        float next = std::clamp(0.50f + std::round(t * 40.0f) * 0.01f, 0.50f, 0.90f);
        if (std::fabs(next - cfg_.match_threshold) > 0.001f) {
            cfg_.match_threshold = next;
            changed = true;
        }
    }
    if (changed || save_disk) {
        notify_change(save_disk);
        InvalidateRect(hwnd_, nullptr, FALSE);
    }
}

void SettingsWindow::on_lbutton_down(int x, int y) {
    capturing_hk_ = -1;

    if (pt_in_rect(x, y, kCloseX - 4, kCloseY - 4, kCloseSz + 8, kCloseSz + 8)) {
        close();
        return;
    }

    if (y < kTabY) {
        ReleaseCapture();
        SendMessageW(hwnd_, WM_NCLBUTTONDOWN, HTCAPTION, 0);
        return;
    }

    for (int i = 0; i < 4; ++i) {
        int tx = kTabX0 + i * (kTabW + kTabGap);
        if (pt_in_rect(x, y, tx, kTabY, kTabW, kTabH)) {
            active_tab_ = i;
            InvalidateRect(hwnd_, nullptr, FALSE);
            return;
        }
    }

    // Bottom buttons: Defaults | Close
    if (pt_in_rect(x, y, kBtnX[0], kBtnY, kBtnW, kBtnH)) {
        AppConfig def = default_config();
        def.inv_left = cfg_.inv_left;
        def.inv_top = cfg_.inv_top;
        def.inv_right = cfg_.inv_right;
        def.inv_bottom = cfg_.inv_bottom;
        cfg_ = def;
        notify_change(true);
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }
    if (pt_in_rect(x, y, kBtnX[1], kBtnY, kBtnW, kBtnH)) {
        close();
        return;
    }

    if (active_tab_ == 0) {
        int row_y = kPanelY + 56;
        if (pt_in_rect(x, y, kCtrlX - 10, row_y, kSliderW + 20, 44)) {
            dragging_slider_ = 1;
            SetCapture(hwnd_);
            update_slider_from_x(1, x, false);
            return;
        }
        row_y += 46;
        if (pt_in_rect(x, y, kCtrlX - 10, row_y, kSliderW + 20, 44)) {
            dragging_slider_ = 2;
            SetCapture(hwnd_);
            update_slider_from_x(2, x, false);
            return;
        }
        row_y += 46;
        if (pt_in_rect(x, y, kPanelX + 16, row_y, kPanelW - 32, 44)) {
            cfg_.always_on = !cfg_.always_on;
            notify_change(true);
            InvalidateRect(hwnd_, nullptr, FALSE);
            return;
        }
        row_y += 62 + 38;
        if (pt_in_rect(x, y, kPanelX + 16, row_y, kPanelW - 32, 44)) {
            cfg_.auto_check_updates = !cfg_.auto_check_updates;
            notify_change(true);
            InvalidateRect(hwnd_, nullptr, FALSE);
            return;
        }
        row_y += 46 + 46;
        if (pt_in_rect(x, y, kCtrlX, row_y + 6, 174, 32)) {
            if (!upd_state_.busy && cbs_.on_check_or_install_update) {
                cbs_.on_check_or_install_update();
            }
            return;
        }
    } else if (active_tab_ == 1) {
        int row_y = kPanelY + 60;
        for (int i = 0; i < 6; ++i) {
            if (pt_in_rect(x, y, kCtrlX, row_y + 8, 220, 34)) {
                capturing_hk_ = i;
                InvalidateRect(hwnd_, nullptr, FALSE);
                return;
            }
            row_y += 52;
        }
    } else if (active_tab_ == 2) {
        int base_y = kPanelY + 66;
        for (int i = 0; i < 15; ++i) {
            int col = i % 3;
            int row = i / 3;
            int cx = kPanelX + 20 + col * 168;
            int cy = base_y + row * 58;
            if (pt_in_rect(x, y, cx, cy - 6, 162, 36)) {
                cfg_.categories[kCatNames[i]].enabled = !cfg_.categories[kCatNames[i]].enabled;
                notify_change(true);
                InvalidateRect(hwnd_, nullptr, FALSE);
                return;
            }
        }
    } else {
        // Tab 3: Debug & Calibration
        int row_y = kPanelY + 60;
        if (pt_in_rect(x, y, kPanelX + 16, row_y, kPanelW - 32, 48)) {
            cfg_.auto_detect_grid = !cfg_.auto_detect_grid;
            notify_change(true);
            InvalidateRect(hwnd_, nullptr, FALSE);
            return;
        }
        row_y += 50;
        if (pt_in_rect(x, y, kCtrlX, row_y + 8, 156, 32)) {
            close();
            if (cbs_.on_calibrate) cbs_.on_calibrate();
            return;
        }
        row_y += 50;
        if (pt_in_rect(x, y, kPanelX + 16, row_y, kPanelW - 32, 48)) {
            cfg_.debug_mode = !cfg_.debug_mode;
            notify_change(true);
            InvalidateRect(hwnd_, nullptr, FALSE);
            return;
        }
        row_y += 50;
        if (pt_in_rect(x, y, kCtrlX, row_y + 9, 32, 30)) {
            cfg_.protected_cols_right = std::max(0, cfg_.protected_cols_right - 1);
            notify_change(true);
            InvalidateRect(hwnd_, nullptr, FALSE);
            return;
        }
        if (pt_in_rect(x, y, kCtrlX + 68, row_y + 9, 32, 30)) {
            cfg_.protected_cols_right = std::min(6, cfg_.protected_cols_right + 1);
            notify_change(true);
            InvalidateRect(hwnd_, nullptr, FALSE);
            return;
        }
        row_y += 50;
        if (pt_in_rect(x, y, kCtrlX, row_y + 8, 156, 32)) {
            if (cbs_.on_freeze) {
                frozen_ = cbs_.on_freeze();
                InvalidateRect(hwnd_, nullptr, FALSE);
            }
            return;
        }
        row_y += 50;
        if (pt_in_rect(x, y, kCtrlX, row_y + 8, 156, 32)) {
            if (cbs_.on_open_data_folder) cbs_.on_open_data_folder();
            return;
        }
    }
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void SettingsWindow::on_mouse_move(int x, int y) {
    if (dragging_slider_ != 0) {
        update_slider_from_x(dragging_slider_, x, false);
        return;
    }

    int nh = -1;
    if (pt_in_rect(x, y, kCloseX - 4, kCloseY - 4, kCloseSz + 8, kCloseSz + 8)) nh = 3;
    else if (active_tab_ == 0 && pt_in_rect(x, y, kCtrlX, kPanelY + 56 + 46 + 46 + 100 + 92 + 6, 174, 32)) nh = 4;
    else if (active_tab_ == 3 && pt_in_rect(x, y, kCtrlX, kPanelY + 60 + 50 + 8, 156, 32)) nh = 5;
    else if (active_tab_ == 3 && pt_in_rect(x, y, kCtrlX, kPanelY + 60 + 4 * 50 + 8, 156, 32)) nh = 4;
    else if (active_tab_ == 3 && pt_in_rect(x, y, kCtrlX, kPanelY + 60 + 5 * 50 + 8, 156, 32)) nh = 6;
    else {
        for (int i = 0; i < 2; ++i) {
            if (pt_in_rect(x, y, kBtnX[i], kBtnY, kBtnW, kBtnH)) nh = i;
        }
    }
    if (nh != hover_btn_) {
        hover_btn_ = nh;
        InvalidateRect(hwnd_, nullptr, FALSE);
    }
}

void SettingsWindow::on_lbutton_up() {
    if (dragging_slider_ != 0) {
        dragging_slider_ = 0;
        ReleaseCapture();
        notify_change(true);
    }
}

void SettingsWindow::on_key_down(WPARAM vk) {
    if (capturing_hk_ >= 0) {
        if (vk == VK_ESCAPE) {
            capturing_hk_ = -1;
            InvalidateRect(hwnd_, nullptr, FALSE);
            return;
        }
        std::string bound = vk_to_hotkey_string(vk);
        if (!bound.empty()) {
            std::string* targets[6] = {
                &cfg_.hotkey_settings, &cfg_.hotkey_toggle, &cfg_.hotkey_debug,
                &cfg_.hotkey_freeze, &cfg_.hotkey_calibrate, &cfg_.hotkey_add_icon
            };
            *targets[capturing_hk_] = bound;
            capturing_hk_ = -1;
            notify_change(true);
            InvalidateRect(hwnd_, nullptr, FALSE);
        }
        return;
    }
    if (vk == VK_ESCAPE) {
        close();
    }
}

LRESULT CALLBACK SettingsWindow::wnd_proc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    SettingsWindow* self = reinterpret_cast<SettingsWindow*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (msg == WM_NCCREATE) {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lParam);
        self = reinterpret_cast<SettingsWindow*>(cs->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
        return TRUE;
    }
    if (!self) return DefWindowProcW(hwnd, msg, wParam, lParam);

    switch (msg) {
        case WM_ERASEBKGND:
            return 1;
        case WM_PAINT: {
            PAINTSTRUCT ps;
            HDC hdc = BeginPaint(hwnd, &ps);
            self->paint(hdc);
            EndPaint(hwnd, &ps);
            return 0;
        }
        case WM_LBUTTONDOWN:
            self->on_lbutton_down(static_cast<short>(LOWORD(lParam)), static_cast<short>(HIWORD(lParam)));
            return 0;
        case WM_MOUSEMOVE:
            self->on_mouse_move(static_cast<short>(LOWORD(lParam)), static_cast<short>(HIWORD(lParam)));
            return 0;
        case WM_LBUTTONUP:
            self->on_lbutton_up();
            return 0;
        case WM_KEYDOWN:
        case WM_SYSKEYDOWN:
            self->on_key_down(wParam);
            return 0;
        case WM_DESTROY:
            self->hwnd_ = nullptr;
            self->free_chrome_bitmap();
            return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}
