#include "config.h"
#include "detector.h"
#include "matcher.h"
#include "overlay.h"
#include "settings_ui.h"
#include "ui_font.h"
#include "updater.h"

#include <windows.h>
#include <gdiplus.h>
#include <shellapi.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

namespace {

constexpr UINT WM_TRAYICON = WM_APP + 1;
constexpr UINT WM_APPLY_FRAME = WM_APP + 2;
constexpr UINT WM_UPDATE_STATUS = WM_APP + 3;
constexpr UINT_PTR TIMER_TOAST = 2;
constexpr UINT_PTR TIMER_ANIM = 3;

constexpr int HK_TOGGLE = 1;
constexpr int HK_CALIBRATE = 2;
constexpr int HK_CAPTURE_CUSTOM = 3;
constexpr int HK_ESC = 4;
constexpr int HK_DEBUG = 5;
constexpr int HK_FREEZE = 6;
constexpr int HK_SETTINGS = 7;

constexpr UINT ID_TRAY_SETTINGS = 1001;
constexpr UINT ID_TRAY_EXIT = 1002;

struct RenderSnapshot {
    bool visible = false;
    int inv_left = 0;
    int inv_top = 0;
    int inv_right = 0;
    int inv_bottom = 0;
    int cols = 12;
    int rows = 5;
    float opacity = 0.85f;
    std::vector<CellMatch> matches;
    bool debug_mode = false;
    DebugOverlayData dbg;
};

struct AppState {
    HINSTANCE hInst = nullptr;
    HWND msg_hwnd = nullptr;
    NOTIFYICONDATAW nid{};

    std::wstring exe_dir;
    std::wstring data_dir;
    std::wstring config_path;

    std::mutex data_mutex;
    AppConfig cfg;
    TemplateMatcher matcher;

    std::mutex snap_mutex;
    RenderSnapshot pending_snap;
    RenderSnapshot last_ui_snap;

    std::mutex upd_mutex;
    UiUpdateState upd_state;
    std::string pending_exe_url;
    std::atomic<bool> upd_busy{false};
    std::thread updater_thread;

    OverlayWindow overlay;
    SettingsWindow settings_ui;

    std::atomic<bool> worker_stop{false};
    std::atomic<bool> highlight_enabled{true};
    std::atomic<bool> debug_enabled{false};
    std::atomic<bool> frozen{false};
    std::atomic<bool> calibrating{false};
    std::atomic<uint64_t> config_gen{1};

    int calib_step = 0;
    POINT calib_p1{};
    bool esc_registered = false;

    std::thread worker_thread;
};

AppState g_app;

std::wstring get_exe_dir() {
    wchar_t buf[MAX_PATH]{};
    DWORD len = GetModuleFileNameW(nullptr, buf, MAX_PATH);
    std::wstring p(buf, len);
    size_t pos = p.find_last_of(L"\\/");
    return (pos == std::wstring::npos) ? L"." : p.substr(0, pos);
}

std::wstring get_appdata_dir(const std::wstring& fallback_dir) {
    wchar_t buf[MAX_PATH]{};
    DWORD n = GetEnvironmentVariableW(L"LOCALAPPDATA", buf, MAX_PATH);
    if (n > 0 && n < MAX_PATH) {
        std::wstring base(buf, n);
        std::wstring dir = base + L"\\PoE2CurrencyOverlay";
        CreateDirectoryW(dir.c_str(), nullptr);
        CreateDirectoryW((dir + L"\\icons").c_str(), nullptr);
        CreateDirectoryW((dir + L"\\icons\\Custom").c_str(), nullptr);
        return dir;
    }
    CreateDirectoryW((fallback_dir + L"\\icons").c_str(), nullptr);
    CreateDirectoryW((fallback_dir + L"\\icons\\Custom").c_str(), nullptr);
    return fallback_dir;
}

std::wstring utf8_to_w(const std::string& s) {
    if (s.empty()) return L"";
    int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), nullptr, 0);
    if (n <= 0) return L"";
    std::wstring out(n, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), &out[0], n);
    return out;
}

void push_update_state(const UiUpdateState& st, bool show_banner = false, const std::wstring& banner_msg = L"") {
    {
        std::lock_guard<std::mutex> lk(g_app.upd_mutex);
        g_app.upd_state = st;
    }
    if (g_app.msg_hwnd) {
        PostMessageW(g_app.msg_hwnd, WM_UPDATE_STATUS, show_banner ? 1 : 0, 0);
    }
    (void)banner_msg;
}

void start_async_update_or_install(bool allow_install) {
    if (g_app.upd_busy.exchange(true)) return;
    if (g_app.updater_thread.joinable()) {
        g_app.updater_thread.join();
    }

    std::string dl_url;
    bool ready = false;
    {
        std::lock_guard<std::mutex> lk(g_app.upd_mutex);
        ready = g_app.upd_state.update_ready;
        dl_url = g_app.pending_exe_url;
    }

    if (allow_install && ready && !dl_url.empty()) {
        g_app.updater_thread = std::thread([dl_url]() {
            UiUpdateState st;
            st.busy = true;
            st.status_text = L"Downloading update...";
            push_update_state(st);

            std::string err;
            if (download_and_apply_exe_update(dl_url, g_app.worker_stop, err)) {
                if (g_app.msg_hwnd) PostMessageW(g_app.msg_hwnd, WM_CLOSE, 0, 0);
                g_app.upd_busy.store(false);
                return;
            }
            st.busy = false;
            st.update_ready = true;
            st.status_text = L"Update failed: " + utf8_to_w(err);
            push_update_state(st);
            g_app.upd_busy.store(false);
        });
        return;
    }

    g_app.updater_thread = std::thread([]() {
        UiUpdateState st;
        st.busy = true;
        st.status_text = L"Syncing PoE2 icons & checking release...";
        push_update_state(st);

        std::unordered_set<std::string> keys;
        {
            std::lock_guard<std::mutex> lk(g_app.data_mutex);
            keys = g_app.matcher.existing_keys();
        }

        IconSyncResult isync = sync_icons_from_poe2_api(g_app.data_dir, keys, g_app.worker_stop);
        size_t total_tmpls = keys.size();
        if (isync.new_icons > 0 && !g_app.worker_stop.load()) {
            std::lock_guard<std::mutex> lk(g_app.data_mutex);
            g_app.matcher.load_templates(g_app.data_dir, g_app.hInst);
            total_tmpls = g_app.matcher.template_count();
            g_app.config_gen.fetch_add(1);
        }

        ReleaseCheckResult rel = check_github_latest_release(g_app.worker_stop);
        st.busy = false;
        if (rel.ok && rel.update_available) {
            st.update_ready = true;
            st.new_version = utf8_to_w(rel.latest_tag);
            st.status_text = L"Update " + st.new_version + L" available!";
            {
                std::lock_guard<std::mutex> lk(g_app.upd_mutex);
                g_app.pending_exe_url = rel.exe_download_url;
            }
            push_update_state(st, true);
        } else {
            wchar_t buf[128]{};
            if (isync.new_icons > 0) {
                swprintf(buf, 128, L"v%hs · +%d new icons (%zu total)", kAppVersion, isync.new_icons, total_tmpls);
            } else {
                swprintf(buf, 128, L"Up to date (v%hs) · %zu icons", kAppVersion, total_tmpls);
            }
            st.status_text = buf;
            push_update_state(st, false);
        }
        g_app.upd_busy.store(false);
    });
}

void ensure_anim_timer() {
    if (g_app.overlay.is_animating()) {
        SetTimer(g_app.msg_hwnd, TIMER_ANIM, 16, nullptr);
    }
}

void unregister_all_hotkeys() {
    if (!g_app.msg_hwnd) return;
    UnregisterHotKey(g_app.msg_hwnd, HK_SETTINGS);
    UnregisterHotKey(g_app.msg_hwnd, HK_TOGGLE);
    UnregisterHotKey(g_app.msg_hwnd, HK_DEBUG);
    UnregisterHotKey(g_app.msg_hwnd, HK_CALIBRATE);
    UnregisterHotKey(g_app.msg_hwnd, HK_CAPTURE_CUSTOM);
    UnregisterHotKey(g_app.msg_hwnd, HK_FREEZE);
}

void register_configured_hotkeys(const AppConfig& cfg) {
    unregister_all_hotkeys();
    auto reg = [&](int id, const std::string& spec) {
        unsigned int mods = 0, vk = 0;
        if (parse_hotkey(spec, mods, vk)) {
            RegisterHotKey(g_app.msg_hwnd, id, mods, vk);
        }
    };
    reg(HK_SETTINGS, cfg.hotkey_settings);
    reg(HK_TOGGLE, cfg.hotkey_toggle);
    reg(HK_DEBUG, cfg.hotkey_debug);
    reg(HK_CALIBRATE, cfg.hotkey_calibrate);
    reg(HK_CAPTURE_CUSTOM, cfg.hotkey_add_icon);
    reg(HK_FREEZE, cfg.hotkey_freeze);
}

void update_esc_hotkey() {
    bool need_esc = (g_app.calib_step != 0) || g_app.frozen.load();
    if (need_esc && !g_app.esc_registered) {
        g_app.esc_registered = (RegisterHotKey(g_app.msg_hwnd, HK_ESC, 0, VK_ESCAPE) != FALSE);
    } else if (!need_esc && g_app.esc_registered) {
        UnregisterHotKey(g_app.msg_hwnd, HK_ESC);
        g_app.esc_registered = false;
    }
}

void show_toast(const std::wstring& msg, UINT duration_ms = 2200) {
    TargetWindowInfo win;
    {
        std::lock_guard<std::mutex> lk(g_app.data_mutex);
        win = find_target_window(g_app.cfg.window_title);
    }
    if (win.found) {
        g_app.overlay.show_banner(msg, win.x, win.y, win.w);
    } else {
        g_app.overlay.show_banner(msg);
    }
    ensure_anim_timer();
    SetTimer(g_app.msg_hwnd, TIMER_TOAST, duration_ms, nullptr);
}

bool matches_equal(const std::vector<CellMatch>& a, const std::vector<CellMatch>& b) {
    if (a.size() != b.size()) return false;
    for (size_t i = 0; i < a.size(); ++i) {
        if (a[i].col != b[i].col || a[i].row != b[i].row || a[i].argb_color != b[i].argb_color) {
            return false;
        }
    }
    return true;
}

void post_snapshot(RenderSnapshot&& snap) {
    {
        std::lock_guard<std::mutex> lk(g_app.snap_mutex);
        g_app.pending_snap = std::move(snap);
    }
    if (g_app.msg_hwnd) {
        PostMessageW(g_app.msg_hwnd, WM_APPLY_FRAME, 0, 0);
    }
}

void scanner_worker_loop() {
    GridDetectResult locked_grid{};
    TargetWindowInfo prev_win{};
    CellCache cell_cache;
    std::vector<std::optional<CellMatch>> sticky;
    std::vector<CellDebugInfo> last_cells;
    bool have_initial_scan = false;
    bool prev_cursor_in_inv = false;
    bool prev_lmb_down = false;
    bool pending_click_scan = false;
    bool pending_click_full = false;
    std::chrono::steady_clock::time_point click_scan_due{};
    int click_col = -1;
    int click_row = -1;
    uint64_t frame_num = 0;
    double last_grid_ms = 0.0;
    double last_cap_ms = 0.0;
    double last_match_ms = 0.0;
    uint64_t seen_gen = 0;
    bool grid_icon_snapped = false;

    bool last_sent_visible = false;
    float last_sent_opacity = -1.0f;
    std::vector<CellMatch> last_sent_matches;
    int last_sent_l = 0, last_sent_t = 0, last_sent_r = 0, last_sent_b = 0;

    auto reset_state = [&](int cols, int rows) {
        locked_grid = GridDetectResult{};
        grid_icon_snapped = false;
        have_initial_scan = false;
        pending_click_scan = false;
        pending_click_full = false;
        cell_cache.clear();
        sticky.assign(static_cast<size_t>(cols * rows), std::nullopt);
        last_cells.clear();
    };

    auto sleep_ms = [](int ms) {
        int slept = 0;
        while (slept < ms && !g_app.worker_stop.load()) {
            int chunk = std::min(25, ms - slept);
            std::this_thread::sleep_for(std::chrono::milliseconds(chunk));
            slept += chunk;
        }
    };

    while (!g_app.worker_stop.load()) {
        if (!g_app.highlight_enabled.load() || g_app.frozen.load() || g_app.calibrating.load()) {
            if (last_sent_visible && !g_app.frozen.load() && !g_app.calibrating.load()) {
                RenderSnapshot s;
                s.visible = false;
                post_snapshot(std::move(s));
                last_sent_visible = false;
                last_sent_matches.clear();
            }
            sleep_ms(100);
            continue;
        }

        AppConfig cfg_copy;
        size_t tmpl_count = 0;
        {
            std::lock_guard<std::mutex> lk(g_app.data_mutex);
            cfg_copy = g_app.cfg;
            tmpl_count = g_app.matcher.template_count();
        }

        uint64_t cur_gen = g_app.config_gen.load();
        if (cur_gen != seen_gen) {
            seen_gen = cur_gen;
            reset_state(cfg_copy.cols, cfg_copy.rows);
            last_sent_matches.clear();
            last_sent_opacity = -1.0f;
        }

        bool dbg_on = g_app.debug_enabled.load();
        TargetWindowInfo win = find_target_window(cfg_copy.window_title);

        if (!cfg_copy.window_title.empty()) {
            if (!win.found || (!dbg_on && !win.is_foreground)) {
                if (locked_grid.detected) {
                    reset_state(cfg_copy.cols, cfg_copy.rows);
                }
                if (last_sent_visible) {
                    RenderSnapshot s;
                    s.visible = false;
                    post_snapshot(std::move(s));
                    last_sent_visible = false;
                    last_sent_matches.clear();
                }
                sleep_ms(cfg_copy.idle_refresh_ms);
                continue;
            }
        }

        ++frame_num;

        if (win.x != prev_win.x || win.y != prev_win.y || win.w != prev_win.w || win.h != prev_win.h) {
            prev_win = win;
            reset_state(cfg_copy.cols, cfg_copy.rows);
        }

        int left = 0, top = 0, right = 0, bottom = 0;
        bool have_grid = false;

        if (cfg_copy.auto_detect_grid) {
            if (!locked_grid.detected) {
                auto tg0 = std::chrono::steady_clock::now();
                locked_grid = auto_detect_inventory_grid(win, cfg_copy.grid_min_score);
                auto tg1 = std::chrono::steady_clock::now();
                last_grid_ms = std::chrono::duration<double, std::milli>(tg1 - tg0).count();
            } else {
                if (!is_inventory_panel_open(win)) {
                    reset_state(cfg_copy.cols, cfg_copy.rows);
                }
            }

            if (locked_grid.detected) {
                left = locked_grid.left;
                top = locked_grid.top;
                right = locked_grid.right;
                bottom = locked_grid.bottom;
                have_grid = true;
            }
        } else {
            bool panel_open = !cfg_copy.always_on || is_inventory_panel_open(win);
            if (panel_open) {
                resolve_inventory_rect(cfg_copy, win.x, win.y, win.w, win.h, left, top, right, bottom);
                have_grid = (right > left && bottom > top);
            } else {
                reset_state(cfg_copy.cols, cfg_copy.rows);
            }
        }

        if (!have_grid) {
            if (dbg_on) {
                RenderSnapshot s;
                s.visible = true;
                s.debug_mode = true;
                s.opacity = cfg_copy.opacity / 100.0f;
                s.cols = cfg_copy.cols;
                s.rows = cfg_copy.rows;
                s.dbg.win = win;
                s.dbg.auto_grid = cfg_copy.auto_detect_grid;
                s.dbg.grid = locked_grid;
                s.dbg.frame_num = frame_num;
                s.dbg.grid_ms = last_grid_ms;
                s.dbg.template_count = tmpl_count;
                post_snapshot(std::move(s));
                last_sent_visible = true;
            } else if (last_sent_visible) {
                RenderSnapshot s;
                s.visible = false;
                post_snapshot(std::move(s));
                last_sent_visible = false;
                last_sent_matches.clear();
            }
            sleep_ms(cfg_copy.idle_refresh_ms);
            continue;
        }

        const size_t total_cells = static_cast<size_t>(cfg_copy.cols * cfg_copy.rows);
        if (sticky.size() != total_cells) {
            sticky.assign(total_cells, std::nullopt);
            have_initial_scan = false;
        }

        POINT pt{};
        GetCursorPos(&pt);
        bool lmb_down = (GetAsyncKeyState(VK_LBUTTON) & 0x8000) != 0;
        bool cursor_in_inv = (pt.x >= left && pt.x < right && pt.y >= top && pt.y < bottom);
        int cursor_col = -1, cursor_row = -1;
        if (cursor_in_inv) {
            cursor_col = std::clamp(static_cast<int>((pt.x - left) * cfg_copy.cols / std::max(1, right - left)),
                                    0, cfg_copy.cols - 1);
            cursor_row = std::clamp(static_cast<int>((pt.y - top) * cfg_copy.rows / std::max(1, bottom - top)),
                                    0, cfg_copy.rows - 1);
        }

        auto now_tp = std::chrono::steady_clock::now();
        bool just_left_inv = (prev_cursor_in_inv && !cursor_in_inv);
        bool lmb_released = (prev_lmb_down && !lmb_down);
        if (lmb_released) {
            pending_click_scan = true;
            click_scan_due = now_tp + std::chrono::milliseconds(90);
            pending_click_full = !cursor_in_inv;
            click_col = cursor_col;
            click_row = cursor_row;
        }
        prev_cursor_in_inv = cursor_in_inv;
        prev_lmb_down = lmb_down;

        bool do_full_scan = (!have_initial_scan) || just_left_inv ||
                            (pending_click_scan && (pending_click_full || !cursor_in_inv) && now_tp >= click_scan_due);
        bool do_cell_scan = (!do_full_scan) && pending_click_scan && !pending_click_full &&
                            cursor_in_inv && now_tp >= click_scan_due;

        if (do_full_scan || do_cell_scan) {
            pending_click_scan = false;
            std::vector<uint8_t> bgra;
            int w = 0, h = 0;
            auto tc0 = std::chrono::steady_clock::now();
            bool ok = capture_screen_bgra(left, top, right, bottom, bgra, w, h);
            auto tc1 = std::chrono::steady_clock::now();
            last_cap_ms = std::chrono::duration<double, std::milli>(tc1 - tc0).count();

            if (ok) {
                std::vector<CellDebugInfo> cells;
                std::vector<CellMatch> raw_matches;
                {
                    std::lock_guard<std::mutex> lk(g_app.data_mutex);
                    auto tm0 = std::chrono::steady_clock::now();
                    raw_matches = g_app.matcher.match_inventory(bgra.data(), w, h, cfg_copy, &cells, &cell_cache);
                    auto tm1 = std::chrono::steady_clock::now();
                    last_match_ms = std::chrono::duration<double, std::milli>(tm1 - tm0).count();
                }

                // One-time icon-driven sub-cell micro-calibration when 2+ items agree on an offset
                if (do_full_scan && cfg_copy.auto_detect_grid && locked_grid.detected && !grid_icon_snapped && raw_matches.size() >= 2) {
                    int sum_ox = 0, sum_oy = 0, nz_x = 0, nz_y = 0;
                    for (const auto& m : raw_matches) {
                        if (m.best_ox != 0) { sum_ox += m.best_ox; ++nz_x; }
                        if (m.best_oy != 0) { sum_oy += m.best_oy; ++nz_y; }
                    }
                    float cell_w = static_cast<float>(right - left) / std::max(1, cfg_copy.cols);
                    float cell_h = static_cast<float>(bottom - top) / std::max(1, cfg_copy.rows);
                    int dx = (nz_x >= 2) ? std::clamp(static_cast<int>(std::lround((static_cast<float>(sum_ox) / nz_x) * cell_w / 32.0f)), -4, 4) : 0;
                    int dy = (nz_y >= 2) ? std::clamp(static_cast<int>(std::lround((static_cast<float>(sum_oy) / nz_y) * cell_h / 32.0f)), -4, 4) : 0;
                    if (dx != 0 || dy != 0) {
                        locked_grid.left += dx;
                        locked_grid.right += dx;
                        locked_grid.top += dy;
                        locked_grid.bottom += dy;
                        cell_cache.clear();
                    }
                    grid_icon_snapped = true;
                }

                std::vector<std::optional<CellMatch>> raw_by_cell(total_cells, std::nullopt);
                for (const auto& m : raw_matches) {
                    size_t idx = static_cast<size_t>(m.row * cfg_copy.cols + m.col);
                    if (idx < total_cells) raw_by_cell[idx] = m;
                }

                if (do_full_scan) {
                    sticky = std::move(raw_by_cell);
                    last_cells = std::move(cells);
                    have_initial_scan = true;
                } else if (click_col >= 0 && click_row >= 0) {
                    // Only update the clicked cell so tooltips over other cells never pollute matches
                    size_t cidx = static_cast<size_t>(click_row * cfg_copy.cols + click_col);
                    if (cidx < total_cells) {
                        sticky[cidx] = raw_by_cell[cidx];
                    }
                    for (const auto& cd : cells) {
                        if (cd.col == click_col && cd.row == click_row) {
                            bool replaced = false;
                            for (auto& lc : last_cells) {
                                if (lc.col == click_col && lc.row == click_row) {
                                    lc = cd;
                                    replaced = true;
                                    break;
                                }
                            }
                            if (!replaced) last_cells.push_back(cd);
                            break;
                        }
                    }
                }
            }
        }

        std::vector<CellMatch> display_matches;
        display_matches.reserve(total_cells);
        for (const auto& sm : sticky) {
            if (sm.has_value()) display_matches.push_back(*sm);
        }

        float opacity_01 = cfg_copy.opacity / 100.0f;
        bool want_visible = dbg_on || !display_matches.empty();
        bool rect_changed = (left != last_sent_l || top != last_sent_t ||
                             right != last_sent_r || bottom != last_sent_b);
        bool opacity_changed = (opacity_01 != last_sent_opacity);
        bool need_post = (dbg_on && (do_full_scan || do_cell_scan || !last_sent_visible)) ||
                         (want_visible != last_sent_visible) ||
                         rect_changed || opacity_changed ||
                         !matches_equal(display_matches, last_sent_matches);

        if (need_post) {
            RenderSnapshot s;
            s.visible = want_visible;
            s.inv_left = left;
            s.inv_top = top;
            s.inv_right = right;
            s.inv_bottom = bottom;
            s.cols = cfg_copy.cols;
            s.rows = cfg_copy.rows;
            s.opacity = opacity_01;
            s.matches = display_matches;
            s.debug_mode = dbg_on;
            if (dbg_on) {
                s.dbg.win = win;
                s.dbg.auto_grid = cfg_copy.auto_detect_grid;
                s.dbg.grid = locked_grid;
                s.dbg.frame_num = frame_num;
                s.dbg.capture_ms = last_cap_ms;
                s.dbg.grid_ms = last_grid_ms;
                s.dbg.match_ms = last_match_ms;
                s.dbg.template_count = tmpl_count;
                s.dbg.protected_cols_right = cfg_copy.protected_cols_right;
                s.dbg.cells = last_cells;
            }
            post_snapshot(std::move(s));

            last_sent_visible = want_visible;
            last_sent_opacity = opacity_01;
            last_sent_matches = std::move(display_matches);
            last_sent_l = left;
            last_sent_t = top;
            last_sent_r = right;
            last_sent_b = bottom;
        }

        sleep_ms(30);
    }
}

void apply_pending_snapshot() {
    if (g_app.calibrating.load() || g_app.frozen.load()) return;

    RenderSnapshot snap;
    {
        std::lock_guard<std::mutex> lk(g_app.snap_mutex);
        snap = g_app.pending_snap;
    }
    g_app.last_ui_snap = snap;

    if (!snap.visible) {
        g_app.overlay.fade_out();
        ensure_anim_timer();
        return;
    }

    g_app.overlay.show_matches(snap.inv_left, snap.inv_top, snap.inv_right, snap.inv_bottom,
                               snap.cols, snap.rows, snap.matches, snap.opacity,
                               snap.debug_mode ? &snap.dbg : nullptr);
    if (g_app.settings_ui.is_open()) {
        SetWindowPos(g_app.settings_ui.hwnd(), HWND_TOPMOST, 0, 0, 0, 0,
                     SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    }
    ensure_anim_timer();
}

void toggle_highlight() {
    if (g_app.calib_step != 0) {
        g_app.calib_step = 0;
        g_app.calibrating.store(false);
    }
    if (g_app.frozen.load()) {
        g_app.frozen.store(false);
        g_app.overlay.set_capture_visible(false);
    }
    KillTimer(g_app.msg_hwnd, TIMER_TOAST);

    bool next = !g_app.highlight_enabled.load();
    g_app.highlight_enabled.store(next);
    update_esc_hotkey();
    if (!next) {
        g_app.overlay.fade_out();
        ensure_anim_timer();
    } else {
        g_app.config_gen.fetch_add(1);
    }
}

void toggle_debug() {
    bool next = !g_app.debug_enabled.load();
    g_app.debug_enabled.store(next);
    if (next && !g_app.highlight_enabled.load()) {
        g_app.highlight_enabled.store(true);
    }
    g_app.config_gen.fetch_add(1);
}

void toggle_freeze() {
    bool next = !g_app.frozen.load();
    g_app.frozen.store(next);
    g_app.settings_ui.set_frozen(next);
    update_esc_hotkey();

    if (next) {
        g_app.overlay.set_capture_visible(true);
        auto snap = g_app.last_ui_snap;
        snap.dbg.frozen = true;
        g_app.overlay.show_matches(snap.inv_left, snap.inv_top, snap.inv_right, snap.inv_bottom,
                                   snap.cols, snap.rows, snap.matches, snap.opacity,
                                   snap.debug_mode ? &snap.dbg : nullptr);
        ensure_anim_timer();
    } else {
        g_app.overlay.set_capture_visible(false);
        g_app.config_gen.fetch_add(1);
    }
}

void handle_calibration() {
    KillTimer(g_app.msg_hwnd, TIMER_TOAST);
    if (g_app.frozen.load()) {
        g_app.frozen.store(false);
        g_app.overlay.set_capture_visible(false);
    }

    if (g_app.calib_step == 0) {
        g_app.calib_step = 1;
        g_app.calibrating.store(true);
        update_esc_hotkey();
        show_toast(L"Calibration (1/2): Hover TOP-LEFT corner of slot (0,0) and press your Calibrate hotkey (Esc to cancel)", 60000);
    } else if (g_app.calib_step == 1) {
        GetCursorPos(&g_app.calib_p1);
        g_app.calib_step = 2;
        show_toast(L"Calibration (2/2): Hover BOTTOM-RIGHT corner of slot (11,4) and press your Calibrate hotkey", 60000);
    } else if (g_app.calib_step == 2) {
        POINT p2{};
        GetCursorPos(&p2);
        g_app.calib_step = 0;
        g_app.calibrating.store(false);
        update_esc_hotkey();

        if (p2.x > g_app.calib_p1.x + 50 && p2.y > g_app.calib_p1.y + 30) {
            {
                std::lock_guard<std::mutex> lk(g_app.data_mutex);
                g_app.cfg.inv_left = g_app.calib_p1.x;
                g_app.cfg.inv_top = g_app.calib_p1.y;
                g_app.cfg.inv_right = p2.x;
                g_app.cfg.inv_bottom = p2.y;
                g_app.cfg.auto_detect_grid = false;
                save_full_config(g_app.config_path, g_app.cfg);
            }
            g_app.config_gen.fetch_add(1);
            show_toast(L"Inventory grid saved (Manual mode). Re-enable Auto-Detect in Settings anytime.");
        } else {
            show_toast(L"Calibration failed: selected area too small.");
        }
    }
}

void handle_capture_custom() {
    if (g_app.calib_step != 0) return;

    POINT pt{};
    GetCursorPos(&pt);

    int left = g_app.last_ui_snap.inv_left;
    int top = g_app.last_ui_snap.inv_top;
    int right = g_app.last_ui_snap.inv_right;
    int bottom = g_app.last_ui_snap.inv_bottom;
    int cols = 12, rows = 5;

    {
        std::lock_guard<std::mutex> lk(g_app.data_mutex);
        cols = g_app.cfg.cols;
        rows = g_app.cfg.rows;
        if (right <= left || bottom <= top) {
            TargetWindowInfo win = find_target_window(g_app.cfg.window_title);
            if (!win.found) {
                win.x = 0;
                win.y = 0;
                win.w = GetSystemMetrics(SM_CXSCREEN);
                win.h = GetSystemMetrics(SM_CYSCREEN);
            }
            resolve_inventory_rect(g_app.cfg, win.x, win.y, win.w, win.h, left, top, right, bottom);
        }
    }

    std::wstring saved_path;
    if (capture_custom_icon_at_cursor(g_app.data_dir, left, top, right, bottom,
                                      cols, rows, pt.x, pt.y, saved_path)) {
        {
            std::lock_guard<std::mutex> lk(g_app.data_mutex);
            g_app.matcher.load_templates(g_app.data_dir, g_app.hInst);
        }
        g_app.config_gen.fetch_add(1);
        show_toast(L"Custom icon added!");
    } else {
        show_toast(L"Cursor is outside the inventory grid.");
    }
}

void open_settings_window() {
    AppConfig cfg_copy;
    UiUpdateState upd_copy;
    {
        std::lock_guard<std::mutex> lk(g_app.data_mutex);
        cfg_copy = g_app.cfg;
        cfg_copy.debug_mode = g_app.debug_enabled.load();
    }
    {
        std::lock_guard<std::mutex> lk(g_app.upd_mutex);
        upd_copy = g_app.upd_state;
    }

    SettingsCallbacks cbs;
    cbs.on_change = [](const AppConfig& updated, bool save_disk) {
        {
            std::lock_guard<std::mutex> lk(g_app.data_mutex);
            g_app.cfg = updated;
            if (save_disk) {
                save_full_config(g_app.config_path, g_app.cfg);
            }
        }
        g_app.highlight_enabled.store(updated.always_on);
        g_app.debug_enabled.store(updated.debug_mode);
        g_app.last_ui_snap.opacity = updated.opacity / 100.0f;
        g_app.overlay.set_opacity(updated.opacity / 100.0f);
        if (g_app.settings_ui.is_open()) {
            SetWindowPos(g_app.settings_ui.hwnd(), HWND_TOPMOST, 0, 0, 0, 0,
                         SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
        }
        if (save_disk) {
            register_configured_hotkeys(updated);
        }
        g_app.config_gen.fetch_add(1);
    };
    cbs.on_calibrate = []() {
        handle_calibration();
    };
    cbs.on_freeze = []() -> bool {
        toggle_freeze();
        return g_app.frozen.load();
    };
    cbs.on_check_or_install_update = []() {
        start_async_update_or_install(true);
    };
    cbs.on_open_data_folder = []() {
        ShellExecuteW(nullptr, L"open", g_app.data_dir.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
    };

    g_app.settings_ui.open(g_app.hInst, cfg_copy, g_app.frozen.load(), upd_copy, std::move(cbs));
}

void show_tray_menu(HWND hwnd) {
    POINT pt{};
    GetCursorPos(&pt);

    HMENU menu = CreatePopupMenu();
    AppendMenuW(menu, MF_STRING, ID_TRAY_SETTINGS, L"Settings");
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING, ID_TRAY_EXIT, L"Exit");

    SetForegroundWindow(hwnd);
    TrackPopupMenu(menu, TPM_RIGHTBUTTON, pt.x, pt.y, 0, hwnd, nullptr);
    DestroyMenu(menu);
}

LRESULT CALLBACK msg_wnd_proc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
        case WM_APPLY_FRAME:
            apply_pending_snapshot();
            return 0;

        case WM_UPDATE_STATUS: {
            UiUpdateState st;
            {
                std::lock_guard<std::mutex> lk(g_app.upd_mutex);
                st = g_app.upd_state;
            }
            g_app.settings_ui.set_update_state(st);
            if (wParam == 1 && st.update_ready) {
                show_toast(L"PoE2 Currency Overlay " + st.new_version + L" is available in Options!", 3500);
            }
            return 0;
        }

        case WM_HOTKEY:
            if (wParam == HK_SETTINGS) {
                open_settings_window();
            } else if (wParam == HK_TOGGLE) {
                toggle_highlight();
            } else if (wParam == HK_CALIBRATE) {
                handle_calibration();
            } else if (wParam == HK_CAPTURE_CUSTOM) {
                handle_capture_custom();
            } else if (wParam == HK_DEBUG) {
                toggle_debug();
            } else if (wParam == HK_FREEZE) {
                toggle_freeze();
            } else if (wParam == HK_ESC) {
                if (g_app.calib_step != 0) {
                    g_app.calib_step = 0;
                    g_app.calibrating.store(false);
                    g_app.overlay.hide();
                    update_esc_hotkey();
                } else if (g_app.frozen.load()) {
                    toggle_freeze();
                }
            }
            return 0;

        case WM_TIMER:
            if (wParam == TIMER_ANIM) {
                if (!g_app.overlay.tick_fade()) {
                    KillTimer(hwnd, TIMER_ANIM);
                }
            } else if (wParam == TIMER_TOAST) {
                KillTimer(hwnd, TIMER_TOAST);
                if (!g_app.calibrating.load() && !g_app.frozen.load()) {
                    g_app.overlay.fade_out();
                    ensure_anim_timer();
                }
            }
            return 0;

        case WM_TRAYICON:
            if (lParam == WM_RBUTTONUP || lParam == WM_CONTEXTMENU) {
                show_tray_menu(hwnd);
            } else if (lParam == WM_LBUTTONDBLCLK) {
                open_settings_window();
            }
            return 0;

        case WM_COMMAND:
            switch (LOWORD(wParam)) {
                case ID_TRAY_SETTINGS: open_settings_window(); break;
                case ID_TRAY_EXIT: PostQuitMessage(0); break;
            }
            return 0;

        case WM_DESTROY:
            PostQuitMessage(0);
            return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

}  // namespace

int WINAPI wWinMain(HINSTANCE hInst, HINSTANCE, PWSTR, int) {
    using SetDpiCtxFn = BOOL(WINAPI*)(HANDLE);
    if (HMODULE u32 = GetModuleHandleW(L"user32.dll")) {
        auto fn = reinterpret_cast<SetDpiCtxFn>(
            reinterpret_cast<void*>(GetProcAddress(u32, "SetProcessDpiAwarenessContext")));
        if (fn) {
            fn(reinterpret_cast<HANDLE>(-4));
        } else {
            SetProcessDPIAware();
        }
    }

    Gdiplus::GdiplusStartupInput gdiplusStartupInput;
    ULONG_PTR gdiplusToken = 0;
    if (Gdiplus::GdiplusStartup(&gdiplusToken, &gdiplusStartupInput, nullptr) != Gdiplus::Ok) {
        return 1;
    }
    UiFonts::init(hInst);

    cleanup_old_exe_on_startup();

    g_app.hInst = hInst;
    g_app.exe_dir = get_exe_dir();
    g_app.data_dir = get_appdata_dir(g_app.exe_dir);
    g_app.config_path = g_app.data_dir + L"\\config.ini";

    // Auto-migrate legacy config.ini next to .exe on first run if AppData config doesn't exist yet
    if (GetFileAttributesW(g_app.config_path.c_str()) == INVALID_FILE_ATTRIBUTES) {
        std::wstring legacy_cfg = g_app.exe_dir + L"\\config.ini";
        if (GetFileAttributesW(legacy_cfg.c_str()) != INVALID_FILE_ATTRIBUTES) {
            CopyFileW(legacy_cfg.c_str(), g_app.config_path.c_str(), TRUE);
        } else {
            save_full_config(g_app.config_path, default_config());
        }
    }

    g_app.cfg = load_config(g_app.config_path);
    g_app.highlight_enabled.store(g_app.cfg.always_on);
    g_app.debug_enabled.store(g_app.cfg.debug_mode);
    g_app.matcher.load_templates(g_app.data_dir, hInst);

    {
        wchar_t sbuf[96]{};
        swprintf(sbuf, 96, L"v%hs · %zu icons ready", kAppVersion, g_app.matcher.template_count());
        g_app.upd_state.status_text = sbuf;
    }

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = msg_wnd_proc;
    wc.hInstance = hInst;
    wc.lpszClassName = L"PoE2CurrencyOverlayMsgClass";
    RegisterClassExW(&wc);

    g_app.msg_hwnd = CreateWindowExW(0, wc.lpszClassName, L"PoE2OverlayMsg", 0,
                                     0, 0, 0, 0, HWND_MESSAGE, nullptr, hInst, nullptr);
    if (!g_app.msg_hwnd || !g_app.overlay.create(hInst)) {
        Gdiplus::GdiplusShutdown(gdiplusToken);
        return 1;
    }

    g_app.nid.cbSize = sizeof(NOTIFYICONDATAW);
    g_app.nid.hWnd = g_app.msg_hwnd;
    g_app.nid.uID = 1;
    g_app.nid.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP;
    g_app.nid.uCallbackMessage = WM_TRAYICON;
    HICON app_icon = LoadIconW(hInst, MAKEINTRESOURCEW(101));
    g_app.nid.hIcon = app_icon ? app_icon : LoadIconW(nullptr, IDI_APPLICATION);
    wcscpy_s(g_app.nid.szTip, L"PoE2 Currency Overlay");
    Shell_NotifyIconW(NIM_ADD, &g_app.nid);

    register_configured_hotkeys(g_app.cfg);

    g_app.worker_thread = std::thread(scanner_worker_loop);

    if (g_app.cfg.auto_check_updates) {
        start_async_update_or_install(false);
    }

    MSG msg{};
    while (GetMessageW(&msg, nullptr, 0, 0)) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }

    g_app.worker_stop.store(true);
    if (g_app.worker_thread.joinable()) {
        g_app.worker_thread.join();
    }
    if (g_app.updater_thread.joinable()) {
        g_app.updater_thread.join();
    }

    g_app.settings_ui.close();
    unregister_all_hotkeys();
    if (g_app.esc_registered) {
        UnregisterHotKey(g_app.msg_hwnd, HK_ESC);
    }

    Shell_NotifyIconW(NIM_DELETE, &g_app.nid);
    g_app.overlay.destroy();
    DestroyWindow(g_app.msg_hwnd);
    UiFonts::shutdown();
    Gdiplus::GdiplusShutdown(gdiplusToken);
    return 0;
}
