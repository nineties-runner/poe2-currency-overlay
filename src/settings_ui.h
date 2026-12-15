#pragma once

#include "config.h"

#include <windows.h>
#include <functional>

namespace Gdiplus {
class Bitmap;
}

struct SettingsCallbacks {
    std::function<void(const AppConfig& cfg, bool reload_templates, bool save_disk)> on_change;
    std::function<void()> on_calibrate;
    std::function<bool()> on_freeze;
};

class SettingsWindow {
public:
    void open(HINSTANCE hInst, const AppConfig& cfg, bool initial_frozen, SettingsCallbacks cbs);
    void close();
    void set_frozen(bool frozen);
    bool is_open() const { return hwnd_ != nullptr && IsWindow(hwnd_); }
    HWND hwnd() const { return hwnd_; }

private:
    static LRESULT CALLBACK wnd_proc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);
    void build_chrome_bitmap();
    void free_chrome_bitmap();
    void paint(HDC hdc);
    void on_lbutton_down(int x, int y);
    void on_mouse_move(int x, int y);
    void on_lbutton_up();
    void on_key_down(WPARAM vk);

    void update_slider_from_x(int slider_id, int x, bool save_disk);
    void notify_change(bool reload_templates, bool save_disk);

    HWND hwnd_ = nullptr;
    Gdiplus::Bitmap* chrome_bmp_ = nullptr;
    AppConfig cfg_;
    SettingsCallbacks cbs_;

    int active_tab_ = 0;         // 0 = General, 1 = Hotkeys, 2 = Categories
    int dragging_slider_ = 0;    // 0 = none, 1 = opacity, 2 = threshold
    int capturing_hk_ = -1;      // -1 = none, 0..5 = hotkey row index
    int hover_btn_ = -1;         // -1 = none, 0..2 = bottom btns, 3 = X, 4 = freeze
    bool frozen_ = false;
};
