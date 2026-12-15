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
    void paint(HDC hdc);
    void on_lbutton_down(int x, int y);
    void on_mouse_move(int x, int y);
    void on_lbutton_up();
    void on_key_down(WPARAM vk);

    void update_slider_from_x(int slider_id, int x);

    HWND hwnd_ = nullptr;
    AppConfig cfg_;
    SettingsCallbacks cbs_;

    int active_tab_ = 0;         // 0 = GENERAL, 1 = HOTKEYS, 2 = CATEGORIES
    int dragging_slider_ = 0;    // 0 = none, 1 = opacity, 2 = threshold
    int capturing_hk_ = -1;      // -1 = none, 0..5 = hotkey row index
    int hover_btn_ = -1;         // -1 = none, 0 = SAVE, 1 = CALIBRATE, 2 = CLOSE, 3 = X
};
