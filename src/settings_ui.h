#pragma once

#include "config.h"

#include <windows.h>
#include <functional>

struct SettingsCallbacks {
    std::function<void(const AppConfig&)> on_apply;
    std::function<void()> on_calibrate;
    std::function<void()> on_freeze;
};

class SettingsWindow {
public:
    void open(HINSTANCE hInst, const AppConfig& cfg, SettingsCallbacks cbs);
    void close();
    bool is_open() const { return hwnd_ != nullptr && IsWindow(hwnd_); }

private:
    static LRESULT CALLBACK wnd_proc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);
    void build_controls(const AppConfig& cfg);
    AppConfig read_controls() const;
    void update_opacity_label();
    void draw_owner_button(const DRAWITEMSTRUCT* dis);

    HWND hwnd_ = nullptr;
    HFONT font_ = nullptr;
    HFONT font_title_ = nullptr;
    HFONT font_sec_ = nullptr;
    HBRUSH br_bg_ = nullptr;
    HBRUSH br_edit_ = nullptr;
    AppConfig initial_cfg_;
    SettingsCallbacks cbs_;

    HWND slider_opacity_ = nullptr;
    HWND lbl_opacity_ = nullptr;
    HWND chk_always_on_ = nullptr;
    HWND chk_auto_grid_ = nullptr;
    HWND chk_debug_ = nullptr;
    HWND edit_threshold_ = nullptr;
    HWND edit_prot_cols_ = nullptr;

    HWND edit_hk_settings_ = nullptr;
    HWND edit_hk_toggle_ = nullptr;
    HWND edit_hk_debug_ = nullptr;
    HWND edit_hk_calib_ = nullptr;
    HWND edit_hk_add_icon_ = nullptr;
    HWND edit_hk_freeze_ = nullptr;

    HWND chk_cats_[15]{};
};
