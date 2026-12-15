#pragma once

#include <cstdint>
#include <string>
#include <unordered_map>
#include <unordered_set>

struct CategoryConfig {
    bool enabled = true;
    uint32_t argb_color = 0xFFFFD700;
};

struct AppConfig {
    // Calibrated inventory grid rectangle in screen pixels.
    // If all 4 are 0, exact PoE2 height-anchored proportions are used.
    int inv_left = 0;
    int inv_top = 0;
    int inv_right = 0;
    int inv_bottom = 0;

    int cols = 12;
    int rows = 5;
    bool always_on = true;
    bool auto_detect_grid = true;
    float grid_min_score = 18.0f;

    int opacity = 85;  // 10..100 (%)
    bool auto_check_updates = true;

    std::string hotkey_settings = "Ctrl+Shift+O";
    std::string hotkey_toggle = "F6";
    std::string hotkey_debug = "F9";
    std::string hotkey_calibrate = "none";
    std::string hotkey_add_icon = "none";
    std::string hotkey_freeze = "F10";

    float match_threshold = 0.68f;
    float min_cell_stddev = 12.0f;
    int refresh_ms = 90;
    int idle_refresh_ms = 250;

    std::string window_title = "Path of Exile 2";
    int protected_cols_right = 0;
    bool debug_mode = false;

    std::unordered_set<std::string> exclude_ids;
    std::unordered_map<std::string, CategoryConfig> categories;
};

AppConfig default_config();
AppConfig load_config(const std::wstring& path);
bool save_full_config(const std::wstring& path, const AppConfig& cfg);
bool save_grid_rect(const std::wstring& path, int left, int top, int right, int bottom);
bool save_auto_detect_flag(const std::wstring& path, bool enabled);
void resolve_inventory_rect(const AppConfig& cfg, int win_x, int win_y, int win_w, int win_h,
                            int& out_left, int& out_top, int& out_right, int& out_bottom);

// Parses hotkey string like "Ctrl+Shift+O", "F6", "Alt+D", or "none".
// Returns false if disabled ("none"/empty) or invalid.
bool parse_hotkey(const std::string& spec, unsigned int& out_mods, unsigned int& out_vk);
