#pragma once

#include "config.h"

#include <windows.h>
#include <functional>
#include <string>

namespace Gdiplus {
class Bitmap;
}

struct UiUpdateState {
    std::wstring status_text = L"v1.1.0";
    bool update_ready = false;
    bool busy = false;
    std::wstring new_version;
};

struct SettingsCallbacks {
    std::function<void(const AppConfig& cfg, bool save_disk)> on_change;
    std::function<void()> on_calibrate;
    std::function<bool()> on_freeze;
    std::function<void()> on_check_or_install_update;
    std::function<void()> on_open_data_folder;
};

class SettingsWindow {
public:
    void open(HINSTANCE hInst, const AppConfig& cfg, bool initial_frozen,
              const UiUpdateState& initial_upd, SettingsCallbacks cbs);
    void close();
    void set_frozen(bool frozen);
    void set_update_state(const UiUpdateState& st);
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
    void notify_change(bool save_disk);

    HWND hwnd_ = nullptr;
    Gdiplus::Bitmap* chrome_bmp_ = nullptr;
    AppConfig cfg_;
    UiUpdateState upd_state_;
    SettingsCallbacks cbs_;

    int active_tab_ = 0;         // 0 = General, 1 = Hotkeys, 2 = Categories, 3 = Debug
    int dragging_slider_ = 0;    // 0 = none, 1 = opacity, 2 = threshold
    int capturing_hk_ = -1;      // -1 = none, 0..5 = hotkey row index
    int hover_btn_ = -1;         // -1 = none, 0 = Defaults, 1 = Close, 3 = X, 4 = action box
    bool frozen_ = false;
};
