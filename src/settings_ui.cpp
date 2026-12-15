#include "settings_ui.h"

#include <gdiplus.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>

namespace {

const wchar_t* kSettingsClassName = L"PoE2CurrencyOverlaySettingsClass";

constexpr int kWinW = 560;
constexpr int kWinH = 560;

const char* kCatNames[15] = {
    "Currency", "Essences", "Delirium", "Breach", "Ritual",
    "Expedition", "Runes", "Abyss", "Fragments", "Vaal",
    "Forgemarks", "Verisium", "Custom", "UncutGems", "Waystones"
};

const wchar_t* kHkLabels[6] = {
    L"OPEN SETTINGS", L"PAUSE / RESUME", L"DEBUG HUD",
    L"FREEZE SCREEN", L"MANUAL CALIBRATE", L"ADD CUSTOM ICON"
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

// Geometry constants matching PoE2 Options layout
constexpr int kCloseX = kWinW - 42;
constexpr int kCloseY = 14;
constexpr int kCloseSz = 26;

constexpr int kTabY = 58;
constexpr int kTabH = 30;
constexpr int kTabW = 132;
constexpr int kTabX0 = 82;

constexpr int kPanelX = 24;
constexpr int kPanelY = 92;
constexpr int kPanelW = kWinW - 48;
constexpr int kPanelH = 392;

constexpr int kSliderX = 258;
constexpr int kSliderW = 200;

constexpr int kBtnY = 502;
constexpr int kBtnH = 36;
constexpr int kBtnW = 152;
constexpr int kBtnX[3] = {28, 204, 380};  // SAVE, CALIBRATE, CLOSE

}  // namespace

void SettingsWindow::open(HINSTANCE hInst, const AppConfig& cfg, SettingsCallbacks cbs) {
    if (hwnd_ && IsWindow(hwnd_)) {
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
    cbs_ = std::move(cbs);
    active_tab_ = 0;
    dragging_slider_ = 0;
    capturing_hk_ = -1;
    hover_btn_ = -1;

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
}

void SettingsWindow::paint(HDC hdc) {
    HDC mem = CreateCompatibleDC(hdc);
    HBITMAP bmp = CreateCompatibleBitmap(hdc, kWinW, kWinH);
    HGDIOBJ old = SelectObject(mem, bmp);

    {
        Gdiplus::Graphics g(mem);
        g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
        g.SetTextRenderingHint(Gdiplus::TextRenderingHintClearTypeGridFit);

        // 1. Outer obsidian stone background + double antique-bronze frame
        Gdiplus::LinearGradientBrush bg_grad(
            Gdiplus::Point(0, 0), Gdiplus::Point(0, kWinH),
            Gdiplus::Color(255, 22, 19, 16), Gdiplus::Color(255, 11, 10, 9));
        g.FillRectangle(&bg_grad, 0, 0, kWinW, kWinH);

        Gdiplus::Pen outer_bevel(Gdiplus::Color(255, 76, 62, 42), 2.0f);
        Gdiplus::Pen inner_bevel(Gdiplus::Color(255, 42, 35, 26), 1.0f);
        g.DrawRectangle(&outer_bevel, 1.0f, 1.0f, kWinW - 3.0f, kWinH - 3.0f);
        g.DrawRectangle(&inner_bevel, 5.0f, 5.0f, kWinW - 11.0f, kWinH - 11.0f);

        // 2. Top brushed-gold "OPTIONS" plaque (signature PoE2 header)
        float plq_w = 240.0f, plq_h = 34.0f;
        float plq_x = (kWinW - plq_w) * 0.5f, plq_y = 12.0f;
        Gdiplus::LinearGradientBrush plq_grad(
            Gdiplus::PointF(plq_x, plq_y), Gdiplus::PointF(plq_x, plq_y + plq_h),
            Gdiplus::Color(255, 220, 196, 132), Gdiplus::Color(255, 152, 122, 62));
        Gdiplus::Pen plq_border(Gdiplus::Color(255, 92, 72, 34), 2.0f);
        g.FillRectangle(&plq_grad, plq_x, plq_y, plq_w, plq_h);
        g.DrawRectangle(&plq_border, plq_x, plq_y, plq_w, plq_h);

        Gdiplus::FontFamily serif(L"Georgia");
        Gdiplus::FontFamily sans(L"Segoe UI");
        Gdiplus::Font f_title(&serif, 18.0f, Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
        Gdiplus::Font f_tab(&serif, 12.0f, Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
        Gdiplus::Font f_sec(&serif, 14.0f, Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
        Gdiplus::Font f_lbl(&serif, 12.0f, Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
        Gdiplus::Font f_val(&sans, 12.0f, Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
        Gdiplus::Font f_btn(&serif, 13.0f, Gdiplus::FontStyleBold, Gdiplus::UnitPixel);

        Gdiplus::StringFormat fmt_c;
        fmt_c.SetAlignment(Gdiplus::StringAlignmentCenter);
        fmt_c.SetLineAlignment(Gdiplus::StringAlignmentCenter);

        Gdiplus::StringFormat fmt_l;
        fmt_l.SetAlignment(Gdiplus::StringAlignmentNear);
        fmt_l.SetLineAlignment(Gdiplus::StringAlignmentCenter);

        Gdiplus::SolidBrush br_dark_txt(Gdiplus::Color(255, 24, 18, 10));
        Gdiplus::SolidBrush br_parch(Gdiplus::Color(255, 214, 198, 162));
        Gdiplus::SolidBrush br_gold(Gdiplus::Color(255, 224, 188, 102));
        Gdiplus::SolidBrush br_muted(Gdiplus::Color(255, 145, 134, 114));

        g.DrawString(L"OPTIONS", -1, &f_title, Gdiplus::RectF(plq_x, plq_y, plq_w, plq_h), &fmt_c, &br_dark_txt);

        // Round crimson close button [x]
        Gdiplus::SolidBrush br_close(hover_btn_ == 3 ? Gdiplus::Color(255, 165, 42, 30) : Gdiplus::Color(255, 118, 28, 20));
        Gdiplus::Pen pen_close_ring(Gdiplus::Color(255, 196, 152, 76), 1.6f);
        g.FillEllipse(&br_close, kCloseX, kCloseY, kCloseSz, kCloseSz);
        g.DrawEllipse(&pen_close_ring, kCloseX, kCloseY, kCloseSz, kCloseSz);
        Gdiplus::Pen pen_x(Gdiplus::Color(255, 240, 225, 195), 2.0f);
        g.DrawLine(&pen_x, kCloseX + 8, kCloseY + 8, kCloseX + kCloseSz - 8, kCloseY + kCloseSz - 8);
        g.DrawLine(&pen_x, kCloseX + kCloseSz - 8, kCloseY + 8, kCloseX + 8, kCloseY + kCloseSz - 8);

        // 3. PoE2 Stone Tabs (GENERAL | HOTKEYS | CATEGORIES)
        const wchar_t* tabs[3] = {L"GENERAL", L"HOTKEYS", L"CATEGORIES"};
        for (int i = 0; i < 3; ++i) {
            int tx = kTabX0 + i * (kTabW + 6);
            bool act = (i == active_tab_);
            Gdiplus::SolidBrush tb(act ? Gdiplus::Color(255, 44, 37, 27) : Gdiplus::Color(255, 24, 21, 18));
            Gdiplus::Pen tp(act ? Gdiplus::Color(255, 184, 148, 76) : Gdiplus::Color(255, 72, 60, 44), 1.2f);
            g.FillRectangle(&tb, tx, kTabY, kTabW, kTabH);
            g.DrawRectangle(&tp, tx, kTabY, kTabW, kTabH);
            g.DrawString(tabs[i], -1, &f_tab,
                         Gdiplus::RectF(static_cast<float>(tx), static_cast<float>(kTabY),
                                        static_cast<float>(kTabW), static_cast<float>(kTabH)),
                         &fmt_c, act ? &br_gold : &br_muted);
        }

        // 4. Inner framed panel
        Gdiplus::SolidBrush br_panel(Gdiplus::Color(255, 15, 13, 11));
        Gdiplus::Pen pen_panel(Gdiplus::Color(255, 110, 90, 56), 1.5f);
        g.FillRectangle(&br_panel, kPanelX, kPanelY, kPanelW, kPanelH);
        g.DrawRectangle(&pen_panel, kPanelX, kPanelY, kPanelW, kPanelH);

        // Helpers for PoE2 controls
        auto draw_row_bg = [&](int row_idx, int y, int h) {
            if (row_idx % 2 == 1) {
                Gdiplus::SolidBrush rb(Gdiplus::Color(255, 21, 18, 14));
                g.FillRectangle(&rb, kPanelX + 2, y, kPanelW - 4, h);
            }
        };

        auto draw_circle_toggle = [&](int cx, int cy, bool checked) {
            Gdiplus::SolidBrush bg(Gdiplus::Color(255, 10, 9, 8));
            Gdiplus::Pen ring(checked ? Gdiplus::Color(255, 214, 174, 86) : Gdiplus::Color(255, 110, 92, 62), 1.6f);
            g.FillEllipse(&bg, cx, cy, 20, 20);
            g.DrawEllipse(&ring, cx, cy, 20, 20);
            if (checked) {
                Gdiplus::SolidBrush dot(Gdiplus::Color(255, 224, 184, 92));
                g.FillEllipse(&dot, cx + 5, cy + 5, 10, 10);
            }
        };

        auto draw_diamond_slider = [&](int x, int cy, int w, float t, const wchar_t* val_text) {
            t = std::clamp(t, 0.0f, 1.0f);
            // Track
            Gdiplus::SolidBrush tr_bg(Gdiplus::Color(255, 26, 22, 18));
            Gdiplus::Pen tr_bd(Gdiplus::Color(255, 88, 72, 46), 1.0f);
            g.FillRectangle(&tr_bg, x, cy - 3, w, 6);
            g.DrawRectangle(&tr_bd, x, cy - 3, w, 6);

            // Gold fill
            int fw = static_cast<int>(t * w);
            if (fw > 1) {
                Gdiplus::LinearGradientBrush fl(
                    Gdiplus::Point(x, cy - 3), Gdiplus::Point(x, cy + 3),
                    Gdiplus::Color(255, 198, 162, 82), Gdiplus::Color(255, 128, 98, 42));
                g.FillRectangle(&fl, x + 1, cy - 2, fw - 1, 4);
            }

            // Faceted diamond thumb
            float tx = x + t * w;
            Gdiplus::PointF pts[4] = {
                {tx, static_cast<float>(cy - 8)},
                {tx + 8.0f, static_cast<float>(cy)},
                {tx, static_cast<float>(cy + 8)},
                {tx - 8.0f, static_cast<float>(cy)}
            };
            Gdiplus::SolidBrush th_fill(Gdiplus::Color(255, 188, 152, 78));
            Gdiplus::Pen th_bd(Gdiplus::Color(255, 240, 212, 134), 1.3f);
            g.FillPolygon(&th_fill, pts, 4);
            g.DrawPolygon(&th_bd, pts, 4);

            g.DrawString(val_text, -1, &f_val,
                         Gdiplus::RectF(static_cast<float>(x + w + 10), static_cast<float>(cy - 10), 56.0f, 20.0f),
                         &fmt_l, &br_parch);
        };

        // --- TAB CONTENT ---
        if (active_tab_ == 0) {
            int y = kPanelY + 14;
            g.DrawString(L"OVERLAY SETTINGS", -1, &f_sec,
                         Gdiplus::RectF(kPanelX + 16.0f, static_cast<float>(y), 300.0f, 22.0f), &fmt_l, &br_gold);
            Gdiplus::Pen sep(Gdiplus::Color(160, 110, 90, 56), 1.0f);
            g.DrawLine(&sep, kPanelX + 16, y + 24, kPanelX + kPanelW - 16, y + 24);
            y += 34;

            // Row 0: Opacity slider
            draw_row_bg(0, y, 40);
            g.DrawString(L"OPACITY", -1, &f_lbl, Gdiplus::RectF(kPanelX + 20.0f, static_cast<float>(y), 200.0f, 40.0f), &fmt_l, &br_parch);
            wchar_t obuf[16];
            swprintf(obuf, 16, L"%d%%", cfg_.opacity);
            draw_diamond_slider(kSliderX, y + 20, kSliderW, (cfg_.opacity - 10) / 90.0f, obuf);
            y += 42;

            // Row 1: Match Threshold slider
            draw_row_bg(1, y, 40);
            g.DrawString(L"MATCH THRESHOLD", -1, &f_lbl, Gdiplus::RectF(kPanelX + 20.0f, static_cast<float>(y), 200.0f, 40.0f), &fmt_l, &br_parch);
            wchar_t tbuf[16];
            swprintf(tbuf, 16, L"%.2f", cfg_.match_threshold);
            draw_diamond_slider(kSliderX, y + 20, kSliderW, (cfg_.match_threshold - 0.50f) / 0.40f, tbuf);
            y += 42;

            // Row 2: Always-On
            draw_row_bg(2, y, 40);
            g.DrawString(L"ALWAYS-ON (AUTO SHOW)", -1, &f_lbl, Gdiplus::RectF(kPanelX + 20.0f, static_cast<float>(y), 220.0f, 40.0f), &fmt_l, &br_parch);
            draw_circle_toggle(kSliderX, y + 10, cfg_.always_on);
            y += 42;

            // Row 3: Auto-Detect Grid
            draw_row_bg(3, y, 40);
            g.DrawString(L"AUTO-DETECT GRID", -1, &f_lbl, Gdiplus::RectF(kPanelX + 20.0f, static_cast<float>(y), 220.0f, 40.0f), &fmt_l, &br_parch);
            draw_circle_toggle(kSliderX, y + 10, cfg_.auto_detect_grid);
            y += 42;

            // Row 4: Debug HUD
            draw_row_bg(4, y, 40);
            g.DrawString(L"DEBUG HUD", -1, &f_lbl, Gdiplus::RectF(kPanelX + 20.0f, static_cast<float>(y), 220.0f, 40.0f), &fmt_l, &br_parch);
            draw_circle_toggle(kSliderX, y + 10, cfg_.debug_mode);
            y += 42;

            // Row 5: Ignore Right Columns stepper
            draw_row_bg(5, y, 40);
            g.DrawString(L"IGNORE RIGHT COLS", -1, &f_lbl, Gdiplus::RectF(kPanelX + 20.0f, static_cast<float>(y), 220.0f, 40.0f), &fmt_l, &br_parch);
            Gdiplus::SolidBrush sb_box(Gdiplus::Color(255, 24, 21, 17));
            Gdiplus::Pen pb_box(Gdiplus::Color(255, 118, 96, 58), 1.0f);
            g.FillRectangle(&sb_box, kSliderX, y + 8, 28, 24);
            g.DrawRectangle(&pb_box, kSliderX, y + 8, 28, 24);
            g.DrawString(L"-", -1, &f_btn, Gdiplus::RectF(static_cast<float>(kSliderX), static_cast<float>(y + 8), 28.0f, 24.0f), &fmt_c, &br_gold);
            wchar_t pbuf[16];
            swprintf(pbuf, 16, L"%d", cfg_.protected_cols_right);
            g.DrawString(pbuf, -1, &f_val, Gdiplus::RectF(static_cast<float>(kSliderX + 30), static_cast<float>(y + 8), 36.0f, 24.0f), &fmt_c, &br_parch);
            g.FillRectangle(&sb_box, kSliderX + 68, y + 8, 28, 24);
            g.DrawRectangle(&pb_box, kSliderX + 68, y + 8, 28, 24);
            g.DrawString(L"+", -1, &f_btn, Gdiplus::RectF(static_cast<float>(kSliderX + 68), static_cast<float>(y + 8), 28.0f, 24.0f), &fmt_c, &br_gold);
            y += 48;

            // Freeze button row
            draw_row_bg(6, y, 40);
            g.DrawString(L"SCREENSHOT FREEZE", -1, &f_lbl, Gdiplus::RectF(kPanelX + 20.0f, static_cast<float>(y), 220.0f, 40.0f), &fmt_l, &br_parch);
            g.FillRectangle(&sb_box, kSliderX, y + 7, 130, 26);
            g.DrawRectangle(&pb_box, kSliderX, y + 7, 130, 26);
            g.DrawString(L"TOGGLE FREEZE", -1, &f_tab, Gdiplus::RectF(static_cast<float>(kSliderX), static_cast<float>(y + 7), 130.0f, 26.0f), &fmt_c, &br_parch);
        } else if (active_tab_ == 1) {
            int y = kPanelY + 14;
            g.DrawString(L"KEYBINDS (CLICK TO BIND, BACKSPACE = NONE)", -1, &f_sec,
                         Gdiplus::RectF(kPanelX + 16.0f, static_cast<float>(y), 470.0f, 22.0f), &fmt_l, &br_gold);
            Gdiplus::Pen sep(Gdiplus::Color(160, 110, 90, 56), 1.0f);
            g.DrawLine(&sep, kPanelX + 16, y + 24, kPanelX + kPanelW - 16, y + 24);
            y += 36;

            const std::string* hks[6] = {
                &cfg_.hotkey_settings, &cfg_.hotkey_toggle, &cfg_.hotkey_debug,
                &cfg_.hotkey_freeze, &cfg_.hotkey_calibrate, &cfg_.hotkey_add_icon
            };

            for (int i = 0; i < 6; ++i) {
                draw_row_bg(i, y, 46);
                g.DrawString(kHkLabels[i], -1, &f_lbl,
                             Gdiplus::RectF(kPanelX + 20.0f, static_cast<float>(y), 220.0f, 46.0f), &fmt_l, &br_parch);

                bool cap = (capturing_hk_ == i);
                Gdiplus::SolidBrush kb_bg(cap ? Gdiplus::Color(255, 48, 38, 22) : Gdiplus::Color(255, 22, 19, 15));
                Gdiplus::Pen kb_bd(cap ? Gdiplus::Color(255, 228, 190, 96) : Gdiplus::Color(255, 108, 88, 54), cap ? 1.8f : 1.0f);
                g.FillRectangle(&kb_bg, kSliderX, y + 9, 210, 28);
                g.DrawRectangle(&kb_bd, kSliderX, y + 9, 210, 28);

                std::wstring txt = cap ? L"Press key combo..." : to_wide_ui(*hks[i]);
                g.DrawString(txt.c_str(), -1, &f_val,
                             Gdiplus::RectF(static_cast<float>(kSliderX), static_cast<float>(y + 9), 210.0f, 28.0f),
                             &fmt_c, cap ? &br_gold : &br_parch);
                y += 48;
            }
        } else {
            int y = kPanelY + 14;
            g.DrawString(L"HIGHLIGHTED CATEGORIES", -1, &f_sec,
                         Gdiplus::RectF(kPanelX + 16.0f, static_cast<float>(y), 350.0f, 22.0f), &fmt_l, &br_gold);
            Gdiplus::Pen sep(Gdiplus::Color(160, 110, 90, 56), 1.0f);
            g.DrawLine(&sep, kPanelX + 16, y + 24, kPanelX + kPanelW - 16, y + 24);
            y += 42;

            for (int i = 0; i < 15; ++i) {
                int col = i % 3;
                int row = i / 3;
                int cx = kPanelX + 22 + col * 164;
                int cy = y + row * 52;
                auto it = cfg_.categories.find(kCatNames[i]);
                bool en = (it != cfg_.categories.end()) && it->second.enabled;
                draw_circle_toggle(cx, cy, en);
                g.DrawString(to_wide_ui(kCatNames[i]).c_str(), -1, &f_lbl,
                             Gdiplus::RectF(static_cast<float>(cx + 28), static_cast<float>(cy - 1), 130.0f, 22.0f),
                             &fmt_l, en ? &br_parch : &br_muted);
            }
        }

        // 5. Bottom PoE2 Action Bar (SAVE | CALIBRATE | CLOSE)
        const wchar_t* btn_labels[3] = {L"SAVE", L"CALIBRATE", L"CLOSE"};
        for (int i = 0; i < 3; ++i) {
            bool hov = (hover_btn_ == i);
            bool primary = (i == 0);
            Gdiplus::LinearGradientBrush bb(
                Gdiplus::Point(kBtnX[i], kBtnY), Gdiplus::Point(kBtnX[i], kBtnY + kBtnH),
                hov ? Gdiplus::Color(255, 58, 48, 30) : (primary ? Gdiplus::Color(255, 42, 34, 22) : Gdiplus::Color(255, 28, 24, 19)),
                Gdiplus::Color(255, 16, 14, 11));
            Gdiplus::Pen bp(primary || hov ? Gdiplus::Color(255, 210, 172, 86) : Gdiplus::Color(255, 118, 96, 58), primary ? 1.8f : 1.2f);
            g.FillRectangle(&bb, kBtnX[i], kBtnY, kBtnW, kBtnH);
            g.DrawRectangle(&bp, kBtnX[i], kBtnY, kBtnW, kBtnH);
            g.DrawString(btn_labels[i], -1, &f_btn,
                         Gdiplus::RectF(static_cast<float>(kBtnX[i]), static_cast<float>(kBtnY),
                                        static_cast<float>(kBtnW), static_cast<float>(kBtnH)),
                         &fmt_c, primary ? &br_gold : &br_parch);
        }
    }

    BitBlt(hdc, 0, 0, kWinW, kWinH, mem, 0, 0, SRCCOPY);
    SelectObject(mem, old);
    DeleteObject(bmp);
    DeleteDC(mem);
}

void SettingsWindow::update_slider_from_x(int slider_id, int x) {
    float t = std::clamp(static_cast<float>(x - kSliderX) / kSliderW, 0.0f, 1.0f);
    if (slider_id == 1) {
        cfg_.opacity = std::clamp(10 + static_cast<int>(std::lround(t * 90.0f)), 10, 100);
    } else if (slider_id == 2) {
        cfg_.match_threshold = std::clamp(0.50f + std::round(t * 40.0f) * 0.01f, 0.50f, 0.90f);
    }
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void SettingsWindow::on_lbutton_down(int x, int y) {
    capturing_hk_ = -1;

    // Close [x]
    if (pt_in_rect(x, y, kCloseX - 4, kCloseY - 4, kCloseSz + 8, kCloseSz + 8)) {
        close();
        return;
    }

    // Drag window by top bar
    if (y < kTabY) {
        ReleaseCapture();
        SendMessageW(hwnd_, WM_NCLBUTTONDOWN, HTCAPTION, 0);
        return;
    }

    // Tabs
    for (int i = 0; i < 3; ++i) {
        int tx = kTabX0 + i * (kTabW + 6);
        if (pt_in_rect(x, y, tx, kTabY, kTabW, kTabH)) {
            active_tab_ = i;
            InvalidateRect(hwnd_, nullptr, FALSE);
            return;
        }
    }

    // Bottom buttons
    if (pt_in_rect(x, y, kBtnX[0], kBtnY, kBtnW, kBtnH)) {
        if (cbs_.on_apply) cbs_.on_apply(cfg_);
        return;
    }
    if (pt_in_rect(x, y, kBtnX[1], kBtnY, kBtnW, kBtnH)) {
        close();
        if (cbs_.on_calibrate) cbs_.on_calibrate();
        return;
    }
    if (pt_in_rect(x, y, kBtnX[2], kBtnY, kBtnW, kBtnH)) {
        close();
        return;
    }

    // Tab-specific controls
    if (active_tab_ == 0) {
        int row_y = kPanelY + 48;
        if (pt_in_rect(x, y, kSliderX - 10, row_y, kSliderW + 20, 40)) {
            dragging_slider_ = 1;
            SetCapture(hwnd_);
            update_slider_from_x(1, x);
            return;
        }
        row_y += 42;
        if (pt_in_rect(x, y, kSliderX - 10, row_y, kSliderW + 20, 40)) {
            dragging_slider_ = 2;
            SetCapture(hwnd_);
            update_slider_from_x(2, x);
            return;
        }
        row_y += 42;
        if (pt_in_rect(x, y, kPanelX + 16, row_y, kPanelW - 32, 40)) {
            cfg_.always_on = !cfg_.always_on;
            InvalidateRect(hwnd_, nullptr, FALSE);
            return;
        }
        row_y += 42;
        if (pt_in_rect(x, y, kPanelX + 16, row_y, kPanelW - 32, 40)) {
            cfg_.auto_detect_grid = !cfg_.auto_detect_grid;
            InvalidateRect(hwnd_, nullptr, FALSE);
            return;
        }
        row_y += 42;
        if (pt_in_rect(x, y, kPanelX + 16, row_y, kPanelW - 32, 40)) {
            cfg_.debug_mode = !cfg_.debug_mode;
            InvalidateRect(hwnd_, nullptr, FALSE);
            return;
        }
        row_y += 42;
        if (pt_in_rect(x, y, kSliderX, row_y + 6, 30, 28)) {
            cfg_.protected_cols_right = std::max(0, cfg_.protected_cols_right - 1);
            InvalidateRect(hwnd_, nullptr, FALSE);
            return;
        }
        if (pt_in_rect(x, y, kSliderX + 66, row_y + 6, 30, 28)) {
            cfg_.protected_cols_right = std::min(6, cfg_.protected_cols_right + 1);
            InvalidateRect(hwnd_, nullptr, FALSE);
            return;
        }
        row_y += 48;
        if (pt_in_rect(x, y, kSliderX, row_y + 5, 134, 30)) {
            if (cbs_.on_freeze) cbs_.on_freeze();
            return;
        }
    } else if (active_tab_ == 1) {
        int row_y = kPanelY + 50;
        for (int i = 0; i < 6; ++i) {
            if (pt_in_rect(x, y, kSliderX, row_y + 6, 210, 34)) {
                capturing_hk_ = i;
                InvalidateRect(hwnd_, nullptr, FALSE);
                return;
            }
            row_y += 48;
        }
    } else {
        int base_y = kPanelY + 56;
        for (int i = 0; i < 15; ++i) {
            int col = i % 3;
            int row = i / 3;
            int cx = kPanelX + 20 + col * 164;
            int cy = base_y + row * 52;
            if (pt_in_rect(x, y, cx, cy - 6, 156, 34)) {
                cfg_.categories[kCatNames[i]].enabled = !cfg_.categories[kCatNames[i]].enabled;
                InvalidateRect(hwnd_, nullptr, FALSE);
                return;
            }
        }
    }
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void SettingsWindow::on_mouse_move(int x, int y) {
    if (dragging_slider_ != 0) {
        update_slider_from_x(dragging_slider_, x);
        return;
    }

    int nh = -1;
    if (pt_in_rect(x, y, kCloseX - 4, kCloseY - 4, kCloseSz + 8, kCloseSz + 8)) nh = 3;
    else {
        for (int i = 0; i < 3; ++i) {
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
            return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}
