#include "settings_ui.h"

#include <commctrl.h>
#include <dwmapi.h>

#include <algorithm>
#include <cstdio>
#include <string>

#ifndef DWMWA_USE_IMMERSIVE_DARK_MODE
#define DWMWA_USE_IMMERSIVE_DARK_MODE 20
#endif

namespace {

const wchar_t* kSettingsClassName = L"PoE2CurrencyOverlaySettingsClass";

constexpr int ID_BTN_APPLY = 2001;
constexpr int ID_BTN_CLOSE = 2002;
constexpr int ID_BTN_CALIB = 2003;
constexpr int ID_BTN_FREEZE = 2004;
constexpr int ID_SEC_HEADER = 2100;

constexpr COLORREF kColBg        = RGB(18, 16, 14);     // PoE2 obsidian
constexpr COLORREF kColEditBg    = RGB(28, 25, 21);     // Dark slate input
constexpr COLORREF kColBtnBg     = RGB(30, 26, 20);     // Dark bronze button
constexpr COLORREF kColBtnPress  = RGB(48, 40, 26);     // Pressed bronze
constexpr COLORREF kColText      = RGB(230, 222, 200);  // Warm parchment
constexpr COLORREF kColGold      = RGB(212, 175, 85);   // Antique gold
constexpr COLORREF kColGoldDim   = RGB(130, 104, 48);   // Dim gold border

const char* kCatNames[15] = {
    "Currency", "Essences", "Delirium", "Breach", "Ritual",
    "Expedition", "Runes", "Abyss", "Fragments", "Vaal",
    "Forgemarks", "Verisium", "Custom", "UncutGems", "Waystones"
};

std::wstring to_wide(const std::string& s) {
    if (s.empty()) return L"";
    int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), nullptr, 0);
    std::wstring out(n, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), &out[0], n);
    return out;
}

std::string get_edit_text(HWND hEdit) {
    wchar_t buf[128]{};
    GetWindowTextW(hEdit, buf, 128);
    int n = WideCharToMultiByte(CP_UTF8, 0, buf, -1, nullptr, 0, nullptr, nullptr);
    if (n <= 1) return "";
    std::string out(n - 1, '\0');
    WideCharToMultiByte(CP_UTF8, 0, buf, -1, &out[0], n, nullptr, nullptr);
    return out;
}

void set_font_rec(HWND hwnd, HFONT font) {
    SendMessageW(hwnd, WM_SETFONT, reinterpret_cast<WPARAM>(font), TRUE);
}

}  // namespace

void SettingsWindow::open(HINSTANCE hInst, const AppConfig& cfg, SettingsCallbacks cbs) {
    if (hwnd_ && IsWindow(hwnd_)) {
        SetForegroundWindow(hwnd_);
        return;
    }

    INITCOMMONCONTROLSEX icc{sizeof(icc), ICC_BAR_CLASSES};
    InitCommonControlsEx(&icc);

    br_bg_ = CreateSolidBrush(kColBg);
    br_edit_ = CreateSolidBrush(kColEditBg);

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = wnd_proc;
    wc.hInstance = hInst;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hbrBackground = br_bg_;
    wc.lpszClassName = kSettingsClassName;
    wc.hIcon = LoadIconW(hInst, MAKEINTRESOURCEW(101));
    RegisterClassExW(&wc);

    initial_cfg_ = cfg;
    cbs_ = std::move(cbs);

    int win_w = 500;
    int win_h = 605;
    int sx = (GetSystemMetrics(SM_CXSCREEN) - win_w) / 2;
    int sy = (GetSystemMetrics(SM_CYSCREEN) - win_h) / 2;

    hwnd_ = CreateWindowExW(
        WS_EX_TOPMOST,
        kSettingsClassName,
        L"PoE2 Currency Overlay — Settings",
        WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU,
        sx, sy, win_w, win_h,
        nullptr, nullptr, hInst, this);

    if (!hwnd_) return;

    BOOL dark = TRUE;
    DwmSetWindowAttribute(hwnd_, DWMWA_USE_IMMERSIVE_DARK_MODE, &dark, sizeof(dark));

    font_ = CreateFontW(-13, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                        CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE, L"Segoe UI");
    font_title_ = CreateFontW(-18, 0, 0, 0, FW_BOLD, FALSE, FALSE, FALSE,
                              DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                              CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE, L"Georgia");
    font_sec_ = CreateFontW(-13, 0, 0, 0, FW_BOLD, FALSE, FALSE, FALSE,
                            DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                            CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE, L"Georgia");

    build_controls(cfg);
    ShowWindow(hwnd_, SW_SHOW);
    UpdateWindow(hwnd_);
    SetForegroundWindow(hwnd_);
}

void SettingsWindow::close() {
    if (hwnd_ && IsWindow(hwnd_)) {
        DestroyWindow(hwnd_);
    }
    hwnd_ = nullptr;
    if (font_) { DeleteObject(font_); font_ = nullptr; }
    if (font_title_) { DeleteObject(font_title_); font_title_ = nullptr; }
    if (font_sec_) { DeleteObject(font_sec_); font_sec_ = nullptr; }
    if (br_bg_) { DeleteObject(br_bg_); br_bg_ = nullptr; }
    if (br_edit_) { DeleteObject(br_edit_); br_edit_ = nullptr; }
}

void SettingsWindow::build_controls(const AppConfig& cfg) {
    HINSTANCE hInst = GetModuleHandleW(nullptr);
    auto make_ctrl = [&](const wchar_t* cls, const wchar_t* text, DWORD style,
                         int x, int y, int w, int h, int id = 0, HFONT f = nullptr) -> HWND {
        HWND c = CreateWindowExW(0, cls, text, WS_CHILD | WS_VISIBLE | style,
                                 x, y, w, h, hwnd_, reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), hInst, nullptr);
        set_font_rec(c, f ? f : font_);
        return c;
    };

    // PoE2 Serif Header
    make_ctrl(L"STATIC", L"POE2 CURRENCY OVERLAY", SS_CENTER, 16, 12, 452, 26, ID_SEC_HEADER, font_title_);

    int y = 50;
    // --- General & Appearance ---
    make_ctrl(L"STATIC", L"GENERAL & APPEARANCE", 0, 20, y, 260, 18, ID_SEC_HEADER, font_sec_);
    y += 24;

    make_ctrl(L"STATIC", L"Opacity:", 0, 24, y + 3, 60, 20);
    slider_opacity_ = make_ctrl(TRACKBAR_CLASSW, L"", TBS_HORZ | TBS_AUTOTICKS, 90, y, 315, 24);
    SendMessageW(slider_opacity_, TBM_SETRANGE, TRUE, MAKELPARAM(10, 100));
    SendMessageW(slider_opacity_, TBM_SETTICFREQ, 10, 0);
    SendMessageW(slider_opacity_, TBM_SETPOS, TRUE, std::clamp(cfg.opacity, 10, 100));
    lbl_opacity_ = make_ctrl(L"STATIC", L"85%", SS_RIGHT, 412, y + 3, 46, 20, ID_SEC_HEADER);
    update_opacity_label();
    y += 30;

    chk_always_on_ = make_ctrl(L"BUTTON", L"Always-On (auto-show with Inventory)", BS_AUTOCHECKBOX, 24, y, 250, 22);
    chk_auto_grid_ = make_ctrl(L"BUTTON", L"Auto-Detect Grid", BS_AUTOCHECKBOX, 285, y, 170, 22);
    SendMessageW(chk_always_on_, BM_SETCHECK, cfg.always_on ? BST_CHECKED : BST_UNCHECKED, 0);
    SendMessageW(chk_auto_grid_, BM_SETCHECK, cfg.auto_detect_grid ? BST_CHECKED : BST_UNCHECKED, 0);
    y += 26;

    chk_debug_ = make_ctrl(L"BUTTON", L"Debug HUD", BS_AUTOCHECKBOX, 24, y, 110, 22);
    SendMessageW(chk_debug_, BM_SETCHECK, cfg.debug_mode ? BST_CHECKED : BST_UNCHECKED, 0);

    make_ctrl(L"STATIC", L"Threshold:", 0, 148, y + 3, 65, 20);
    wchar_t tbuf[32];
    swprintf(tbuf, 32, L"%.2f", cfg.match_threshold);
    edit_threshold_ = make_ctrl(L"EDIT", tbuf, WS_BORDER | ES_AUTOHSCROLL, 216, y, 52, 22);

    make_ctrl(L"STATIC", L"Ignore Right Cols:", 0, 285, y + 3, 112, 20);
    wchar_t pbuf[16];
    swprintf(pbuf, 16, L"%d", cfg.protected_cols_right);
    edit_prot_cols_ = make_ctrl(L"EDIT", pbuf, WS_BORDER | ES_NUMBER, 404, y, 48, 22);

    y += 38;
    // --- Hotkeys ---
    make_ctrl(L"STATIC", L"HOTKEYS (Ctrl+Shift+O, F6, or none)", 0, 20, y, 360, 18, ID_SEC_HEADER, font_sec_);
    y += 24;

    auto add_hk = [&](const wchar_t* label, const std::string& val, int col, int row) -> HWND {
        int lx = (col == 0) ? 24 : 254;
        int ex = lx + 92;
        int ry = y + row * 28;
        make_ctrl(L"STATIC", label, 0, lx, ry + 3, 90, 20);
        return make_ctrl(L"EDIT", to_wide(val).c_str(), WS_BORDER | ES_AUTOHSCROLL, ex, ry, 110, 22);
    };

    edit_hk_settings_ = add_hk(L"Settings:",  cfg.hotkey_settings,  0, 0);
    edit_hk_toggle_   = add_hk(L"Pause/On:",  cfg.hotkey_toggle,    1, 0);
    edit_hk_debug_    = add_hk(L"Debug HUD:", cfg.hotkey_debug,     0, 1);
    edit_hk_freeze_   = add_hk(L"Freeze:",    cfg.hotkey_freeze,    1, 1);
    edit_hk_calib_    = add_hk(L"Calibrate:", cfg.hotkey_calibrate, 0, 2);
    edit_hk_add_icon_ = add_hk(L"Add Icon:",  cfg.hotkey_add_icon,  1, 2);

    y += 96;
    // --- Categories ---
    make_ctrl(L"STATIC", L"HIGHLIGHTED CATEGORIES", 0, 20, y, 300, 18, ID_SEC_HEADER, font_sec_);
    y += 24;
    for (int i = 0; i < 15; ++i) {
        int col = i % 3;
        int row = i / 3;
        int cx = 24 + col * 148;
        int cy = y + row * 24;
        chk_cats_[i] = make_ctrl(L"BUTTON", to_wide(kCatNames[i]).c_str(), BS_AUTOCHECKBOX, cx, cy, 138, 22);
        auto it = cfg.categories.find(kCatNames[i]);
        bool en = (it != cfg.categories.end()) && it->second.enabled;
        SendMessageW(chk_cats_[i], BM_SETCHECK, en ? BST_CHECKED : BST_UNCHECKED, 0);
    }

    y += 136;
    // --- Owner-drawn PoE2 Action Buttons ---
    make_ctrl(L"BUTTON", L"Calibrate Grid", BS_OWNERDRAW, 20, y, 108, 32, ID_BTN_CALIB);
    make_ctrl(L"BUTTON", L"Freeze Screen",  BS_OWNERDRAW, 136, y, 108, 32, ID_BTN_FREEZE);
    make_ctrl(L"BUTTON", L"Save & Apply",   BS_OWNERDRAW, 266, y, 112, 32, ID_BTN_APPLY);
    make_ctrl(L"BUTTON", L"Close",          BS_OWNERDRAW, 386, y, 82, 32, ID_BTN_CLOSE);
}

void SettingsWindow::draw_owner_button(const DRAWITEMSTRUCT* dis) {
    bool pressed = (dis->itemState & ODS_SELECTED) != 0;
    bool primary = (dis->CtlID == ID_BTN_APPLY);

    HBRUSH fill = CreateSolidBrush(pressed ? kColBtnPress : kColBtnBg);
    FillRect(dis->hDC, &dis->rcItem, fill);
    DeleteObject(fill);

    HPEN pen = CreatePen(PS_SOLID, primary ? 2 : 1, primary ? kColGold : kColGoldDim);
    HGDIOBJ old_pen = SelectObject(dis->hDC, pen);
    HGDIOBJ old_br = SelectObject(dis->hDC, GetStockObject(NULL_BRUSH));
    Rectangle(dis->hDC, dis->rcItem.left, dis->rcItem.top, dis->rcItem.right, dis->rcItem.bottom);
    SelectObject(dis->hDC, old_pen);
    SelectObject(dis->hDC, old_br);
    DeleteObject(pen);

    wchar_t text[64]{};
    GetWindowTextW(dis->hwndItem, text, 64);
    SetBkMode(dis->hDC, TRANSPARENT);
    SetTextColor(dis->hDC, primary ? kColGold : kColText);
    HGDIOBJ old_font = SelectObject(dis->hDC, primary ? font_sec_ : font_);
    RECT rc = dis->rcItem;
    DrawTextW(dis->hDC, text, -1, &rc, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    SelectObject(dis->hDC, old_font);
}

void SettingsWindow::update_opacity_label() {
    if (!slider_opacity_ || !lbl_opacity_) return;
    int pos = static_cast<int>(SendMessageW(slider_opacity_, TBM_GETPOS, 0, 0));
    wchar_t buf[16];
    swprintf(buf, 16, L"%d%%", pos);
    SetWindowTextW(lbl_opacity_, buf);
}

AppConfig SettingsWindow::read_controls() const {
    AppConfig cfg = initial_cfg_;
    cfg.opacity = std::clamp(static_cast<int>(SendMessageW(slider_opacity_, TBM_GETPOS, 0, 0)), 10, 100);
    cfg.always_on = (SendMessageW(chk_always_on_, BM_GETCHECK, 0, 0) == BST_CHECKED);
    cfg.auto_detect_grid = (SendMessageW(chk_auto_grid_, BM_GETCHECK, 0, 0) == BST_CHECKED);
    cfg.debug_mode = (SendMessageW(chk_debug_, BM_GETCHECK, 0, 0) == BST_CHECKED);

    try {
        cfg.match_threshold = std::clamp(std::stof(get_edit_text(edit_threshold_)), 0.30f, 0.98f);
    } catch (...) {}
    try {
        cfg.protected_cols_right = std::clamp(std::stoi(get_edit_text(edit_prot_cols_)), 0, 11);
    } catch (...) {}

    cfg.hotkey_settings  = get_edit_text(edit_hk_settings_);
    cfg.hotkey_toggle    = get_edit_text(edit_hk_toggle_);
    cfg.hotkey_debug     = get_edit_text(edit_hk_debug_);
    cfg.hotkey_freeze    = get_edit_text(edit_hk_freeze_);
    cfg.hotkey_calibrate = get_edit_text(edit_hk_calib_);
    cfg.hotkey_add_icon  = get_edit_text(edit_hk_add_icon_);

    for (int i = 0; i < 15; ++i) {
        bool en = (SendMessageW(chk_cats_[i], BM_GETCHECK, 0, 0) == BST_CHECKED);
        cfg.categories[kCatNames[i]].enabled = en;
    }
    return cfg;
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
        case WM_PAINT: {
            PAINTSTRUCT ps;
            HDC hdc = BeginPaint(hwnd, &ps);
            HPEN pen = CreatePen(PS_SOLID, 1, kColGoldDim);
            HGDIOBJ old = SelectObject(hdc, pen);
            // Subtle antique gold divider lines under header and sections
            MoveToEx(hdc, 20, 42, nullptr); LineTo(hdc, 468, 42);
            MoveToEx(hdc, 20, 162, nullptr); LineTo(hdc, 468, 162);
            MoveToEx(hdc, 20, 282, nullptr); LineTo(hdc, 468, 282);
            MoveToEx(hdc, 20, 444, nullptr); LineTo(hdc, 468, 444);
            SelectObject(hdc, old);
            DeleteObject(pen);
            EndPaint(hwnd, &ps);
            return 0;
        }

        case WM_CTLCOLORSTATIC:
        case WM_CTLCOLORBTN: {
            HDC hdc = reinterpret_cast<HDC>(wParam);
            HWND ctrl = reinterpret_cast<HWND>(lParam);
            int id = GetDlgCtrlID(ctrl);
            SetBkColor(hdc, kColBg);
            SetTextColor(hdc, (id == ID_SEC_HEADER) ? kColGold : kColText);
            return reinterpret_cast<LRESULT>(self->br_bg_);
        }

        case WM_CTLCOLOREDIT: {
            HDC hdc = reinterpret_cast<HDC>(wParam);
            SetBkColor(hdc, kColEditBg);
            SetTextColor(hdc, kColText);
            return reinterpret_cast<LRESULT>(self->br_edit_);
        }

        case WM_DRAWITEM:
            self->draw_owner_button(reinterpret_cast<const DRAWITEMSTRUCT*>(lParam));
            return TRUE;

        case WM_HSCROLL:
            if (reinterpret_cast<HWND>(lParam) == self->slider_opacity_) {
                self->update_opacity_label();
            }
            return 0;

        case WM_COMMAND:
            switch (LOWORD(wParam)) {
                case ID_BTN_APPLY: {
                    AppConfig updated = self->read_controls();
                    self->initial_cfg_ = updated;
                    if (self->cbs_.on_apply) self->cbs_.on_apply(updated);
                    return 0;
                }
                case ID_BTN_CALIB:
                    self->close();
                    if (self->cbs_.on_calibrate) self->cbs_.on_calibrate();
                    return 0;
                case ID_BTN_FREEZE:
                    if (self->cbs_.on_freeze) self->cbs_.on_freeze();
                    return 0;
                case ID_BTN_CLOSE:
                    self->close();
                    return 0;
            }
            break;

        case WM_CLOSE:
            self->close();
            return 0;

        case WM_DESTROY:
            self->hwnd_ = nullptr;
            return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}
