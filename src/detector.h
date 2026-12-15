#pragma once

#include <cstdint>
#include <string>
#include <vector>

struct TargetWindowInfo {
    bool found = false;
    bool is_foreground = false;
    int x = 0;
    int y = 0;
    int w = 0;
    int h = 0;
};

struct GridDetectResult {
    bool detected = false;
    int left = 0;
    int top = 0;
    int right = 0;
    int bottom = 0;
    float cell_size = 0.0f;
    float score = 0.0f;
    int roi_x = 0;
    int roi_y = 0;
    int roi_w = 0;
    int roi_h = 0;
};

// Captures a screen rectangle [left, top, right, bottom) into a top-down 32bpp BGRA buffer.
bool capture_screen_bgra(int left, int top, int right, int bottom,
                         std::vector<uint8_t>& out_bgra, int& out_w, int& out_h);

// Finds the visible target window (client area in screen coordinates) on any monitor.
TargetWindowInfo find_target_window(const std::string& title_substr);

// Checks whether a captured top-right header strip contains the PoE2 gold INVENTORY plaque
// flanked by darker INVENTORY / COSMETICS tabs.
bool check_inventory_header_bgra(const uint8_t* bgra, int w, int h);

// Fast (~0.15ms) check whether the PoE2 Inventory panel is currently open on screen.
bool is_inventory_panel_open(const TargetWindowInfo& win);

// Detects a 12x5 inventory grid inside a captured ROI BGRA buffer.
// Requires both vertical and horizontal comb scores >= 4.5 and total >= min_score.
GridDetectResult detect_inventory_grid_in_roi(const uint8_t* roi_bgra, int roi_w, int roi_h,
                                              int roi_origin_x, int roi_origin_y,
                                              int win_h, float min_score);

// Gate 1 (header plaque) + Gate 2 (tight height-anchored 12x5 grid snap).
GridDetectResult auto_detect_inventory_grid(const TargetWindowInfo& win, float min_score);
