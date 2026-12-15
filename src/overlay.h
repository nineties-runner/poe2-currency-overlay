#pragma once

#include "config.h"
#include "matcher.h"

#include <windows.h>
#include <functional>
#include <string>
#include <vector>

struct DebugOverlayData {
    TargetWindowInfo win;
    bool auto_grid = true;
    bool frozen = false;
    GridDetectResult grid;
    uint64_t frame_num = 0;
    double capture_ms = 0.0;
    double grid_ms = 0.0;
    double match_ms = 0.0;
    size_t template_count = 0;
    int protected_cols_right = 0;
    std::vector<CellDebugInfo> cells;
};

struct AnimatedCell {
    int col = 0;
    int row = 0;
    uint32_t argb_color = 0xFFFFD700;
    float alpha = 0.0f;
    float target = 0.0f;
};

class OverlayWindow {
public:
    bool create(HINSTANCE hInst);
    void destroy();

    void show_matches(int inv_left, int inv_top, int inv_right, int inv_bottom,
                      int cols, int rows,
                      const std::vector<CellMatch>& matches,
                      float opacity_01,
                      const DebugOverlayData* debug = nullptr);
    void show_banner(const std::wstring& text, int anchor_x = 0, int anchor_y = 0, int anchor_w = 0);
    void set_opacity(float opacity_01);
    void hide();
    void fade_out();
    bool tick_fade();
    bool is_animating() const;

    bool is_visible() const { return visible_; }
    bool is_excluded_from_capture() const { return excluded_from_capture_; }
    void set_capture_visible(bool visible_to_capture);
    HWND hwnd() const { return hwnd_; }

private:
    bool ensure_dib(HDC hdcScreen, int w, int h);
    void free_dib();
    void render_current_cells();
    bool update_layered_bitmap(int dst_x, int dst_y, int dst_w, int dst_h,
                               const std::function<void(void* gfx, int ox, int oy, int w, int h)>& draw_fn);

    HWND hwnd_ = nullptr;
    HDC mem_dc_ = nullptr;
    HBITMAP dib_bmp_ = nullptr;
    HGDIOBJ old_bmp_ = nullptr;
    void* dib_bits_ = nullptr;
    int dib_w_ = 0;
    int dib_h_ = 0;

    bool visible_ = false;
    bool excluded_from_capture_ = false;
    uint8_t current_alpha_ = 0;
    uint8_t target_alpha_ = 0;

    // Cached state for per-cell fade-in / fade-out animation
    bool banner_mode_ = false;
    bool has_debug_ = false;
    DebugOverlayData cached_debug_{};
    int inv_left_ = 0, inv_top_ = 0, inv_right_ = 0, inv_bottom_ = 0;
    int cols_ = 12, rows_ = 5;
    float opacity_scale_ = 0.85f;
    std::vector<AnimatedCell> anim_cells_;
};
