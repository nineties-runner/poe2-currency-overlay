#include "overlay.h"
#include "ui_font.h"

#include <gdiplus.h>
#include <algorithm>
#include <cmath>
#include <cstdio>

#ifndef WDA_EXCLUDEFROMCAPTURE
#define WDA_EXCLUDEFROMCAPTURE 0x00000011
#endif

namespace {

const wchar_t* kOverlayClassName = L"PoE2CurrencyOverlayClass";

std::wstring utf8_to_wide_ov(const std::string& s) {
    if (s.empty()) return L"";
    int len = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), nullptr, 0);
    if (len <= 0) return L"";
    std::wstring out(len, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), &out[0], len);
    return out;
}

std::wstring shorten_label(const std::string& name, size_t max_chars = 11) {
    std::wstring w = utf8_to_wide_ov(name);
    if (w.size() > max_chars) {
        w.resize(max_chars - 1);
        w.push_back(L'.');
    }
    return w;
}

void add_rounded_rect(Gdiplus::GraphicsPath& path, float x, float y, float w, float h, float r) {
    float d = r * 2.0f;
    if (d > w) d = w;
    if (d > h) d = h;
    path.AddArc(x, y, d, d, 180.0f, 90.0f);
    path.AddArc(x + w - d, y, d, d, 270.0f, 90.0f);
    path.AddArc(x + w - d, y + h - d, d, d, 0.0f, 90.0f);
    path.AddArc(x, y + h - d, d, d, 90.0f, 90.0f);
    path.CloseFigure();
}

LRESULT CALLBACK overlay_wnd_proc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    if (msg == WM_NCHITTEST) {
        return HTTRANSPARENT;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

}  // namespace

bool OverlayWindow::create(HINSTANCE hInst) {
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = overlay_wnd_proc;
    wc.hInstance = hInst;
    wc.lpszClassName = kOverlayClassName;
    RegisterClassExW(&wc);

    hwnd_ = CreateWindowExW(
        WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE,
        kOverlayClassName,
        L"",
        WS_POPUP,
        0, 0, 1, 1,
        nullptr, nullptr, hInst, nullptr);

    if (!hwnd_) return false;

    excluded_from_capture_ = (SetWindowDisplayAffinity(hwnd_, WDA_EXCLUDEFROMCAPTURE) != FALSE);
    return true;
}

void OverlayWindow::free_dib() {
    if (mem_dc_) {
        if (old_bmp_) {
            SelectObject(mem_dc_, old_bmp_);
            old_bmp_ = nullptr;
        }
        DeleteDC(mem_dc_);
        mem_dc_ = nullptr;
    }
    if (dib_bmp_) {
        DeleteObject(dib_bmp_);
        dib_bmp_ = nullptr;
    }
    dib_bits_ = nullptr;
    dib_w_ = 0;
    dib_h_ = 0;
}

void OverlayWindow::destroy() {
    free_dib();
    if (hwnd_) {
        DestroyWindow(hwnd_);
        hwnd_ = nullptr;
    }
    visible_ = false;
    current_alpha_ = 0;
    target_alpha_ = 0;
    anim_cells_.clear();
}

void OverlayWindow::hide() {
    if (hwnd_ && visible_) {
        ShowWindow(hwnd_, SW_HIDE);
        visible_ = false;
    }
    current_alpha_ = 0;
    target_alpha_ = 0;
    anim_cells_.clear();
}

void OverlayWindow::fade_out() {
    if (!hwnd_ || !visible_) {
        current_alpha_ = 0;
        target_alpha_ = 0;
        anim_cells_.clear();
        return;
    }
    target_alpha_ = 0;
    for (auto& c : anim_cells_) {
        c.target = 0.0f;
    }
}

bool OverlayWindow::is_animating() const {
    if (current_alpha_ != target_alpha_) return true;
    for (const auto& c : anim_cells_) {
        if (std::fabs(c.alpha - c.target) > 0.01f) return true;
    }
    return false;
}

bool OverlayWindow::tick_fade() {
    if (!hwnd_) return false;

    bool cells_changed = false;
    if (!banner_mode_) {
        for (auto& c : anim_cells_) {
            if (c.alpha < c.target) {
                c.alpha = std::min(c.target, c.alpha + 0.13f);
                cells_changed = true;
            } else if (c.alpha > c.target) {
                c.alpha = std::max(c.target, c.alpha - 0.16f);
                cells_changed = true;
            }
        }
        anim_cells_.erase(
            std::remove_if(anim_cells_.begin(), anim_cells_.end(),
                           [](const AnimatedCell& c) { return c.target <= 0.0f && c.alpha <= 0.01f; }),
            anim_cells_.end());
    }

    bool win_alpha_changed = (current_alpha_ != target_alpha_);
    if (current_alpha_ < target_alpha_) {
        int diff = target_alpha_ - current_alpha_;
        int step = std::max(16, diff / 4);
        current_alpha_ = static_cast<uint8_t>(std::min<int>(target_alpha_, current_alpha_ + step));
    } else if (current_alpha_ > target_alpha_) {
        int diff = current_alpha_ - target_alpha_;
        int step = std::max(28, diff / 3);
        current_alpha_ = static_cast<uint8_t>(std::max<int>(target_alpha_, current_alpha_ - step));
    }

    if (cells_changed && !banner_mode_) {
        if (anim_cells_.empty() && !has_debug_) {
            ShowWindow(hwnd_, SW_HIDE);
            visible_ = false;
            current_alpha_ = 0;
            target_alpha_ = 0;
            return false;
        }
        render_current_cells();
    } else if (win_alpha_changed) {
        BLENDFUNCTION bf{};
        bf.BlendOp = AC_SRC_OVER;
        bf.SourceConstantAlpha = current_alpha_;
        bf.AlphaFormat = AC_SRC_ALPHA;
        UpdateLayeredWindow(hwnd_, nullptr, nullptr, nullptr, nullptr, nullptr, 0, &bf, ULW_ALPHA);
    }

    if (current_alpha_ == 0 && target_alpha_ == 0) {
        ShowWindow(hwnd_, SW_HIDE);
        visible_ = false;
        anim_cells_.clear();
        return false;
    }
    return is_animating();
}

void OverlayWindow::set_capture_visible(bool visible_to_capture) {
    if (!hwnd_) return;
    if (visible_to_capture) {
        SetWindowDisplayAffinity(hwnd_, WDA_NONE);
        excluded_from_capture_ = false;
    } else {
        excluded_from_capture_ = (SetWindowDisplayAffinity(hwnd_, WDA_EXCLUDEFROMCAPTURE) != FALSE);
    }
}

bool OverlayWindow::ensure_dib(HDC hdcScreen, int w, int h) {
    if (mem_dc_ && dib_bmp_ && dib_w_ == w && dib_h_ == h) {
        return true;
    }
    free_dib();

    mem_dc_ = CreateCompatibleDC(hdcScreen);
    if (!mem_dc_) return false;

    BITMAPINFO bmi{};
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = w;
    bmi.bmiHeader.biHeight = -h;
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;

    dib_bmp_ = CreateDIBSection(hdcScreen, &bmi, DIB_RGB_COLORS, &dib_bits_, nullptr, 0);
    if (!dib_bmp_ || !dib_bits_) {
        free_dib();
        return false;
    }

    old_bmp_ = SelectObject(mem_dc_, dib_bmp_);
    dib_w_ = w;
    dib_h_ = h;
    return true;
}

bool OverlayWindow::update_layered_bitmap(
    int dst_x, int dst_y, int dst_w, int dst_h,
    const std::function<void(void* gfx, int ox, int oy, int w, int h)>& draw_fn) {
    if (!hwnd_ || dst_w <= 0 || dst_h <= 0) return false;

    HDC hdcScreen = GetDC(nullptr);
    if (!hdcScreen) return false;

    if (!ensure_dib(hdcScreen, dst_w, dst_h)) {
        ReleaseDC(nullptr, hdcScreen);
        return false;
    }

    {
        Gdiplus::Graphics g(mem_dc_);
        g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
        g.SetTextRenderingHint(Gdiplus::TextRenderingHintAntiAlias);
        g.Clear(Gdiplus::Color(0, 0, 0, 0));
        draw_fn(&g, dst_x, dst_y, dst_w, dst_h);
    }

    if (!visible_) {
        current_alpha_ = 24;
    }
    if (target_alpha_ == 0 && (has_debug_ || banner_mode_ || !anim_cells_.empty())) {
        target_alpha_ = 255;
    }

    POINT ptSrc{0, 0};
    POINT ptDst{dst_x, dst_y};
    SIZE sz{dst_w, dst_h};
    BLENDFUNCTION bf{};
    bf.BlendOp = AC_SRC_OVER;
    bf.SourceConstantAlpha = current_alpha_;
    bf.AlphaFormat = AC_SRC_ALPHA;

    UpdateLayeredWindow(hwnd_, hdcScreen, &ptDst, &sz, mem_dc_, &ptSrc, 0, &bf, ULW_ALPHA);
    ReleaseDC(nullptr, hdcScreen);

    if (!visible_) {
        ShowWindow(hwnd_, SW_SHOWNOACTIVATE);
        visible_ = true;
    }
    return true;
}

void OverlayWindow::render_current_cells() {
    bool have_grid = (inv_right_ > inv_left_ && inv_bottom_ > inv_top_ && cols_ > 0 && rows_ > 0);

    auto draw_boxes = [&](Gdiplus::Graphics* g, int ox, int oy) {
        if (!have_grid) return;
        float cell_w = static_cast<float>(inv_right_ - inv_left_) / cols_;
        float cell_h = static_cast<float>(inv_bottom_ - inv_top_) / rows_;

        for (const auto& ac : anim_cells_) {
            float k = std::clamp(ac.alpha * opacity_scale_, 0.0f, 1.0f);
            if (k <= 0.01f) continue;

            float x = (inv_left_ - ox) + ac.col * cell_w + 2.0f;
            float y = (inv_top_ - oy) + ac.row * cell_h + 2.0f;
            float w = std::max(4.0f, cell_w - 4.0f);
            float h = std::max(4.0f, cell_h - 4.0f);

            uint8_t r = static_cast<uint8_t>((ac.argb_color >> 16) & 0xFF);
            uint8_t gr = static_cast<uint8_t>((ac.argb_color >> 8) & 0xFF);
            uint8_t b = static_cast<uint8_t>(ac.argb_color & 0xFF);

            uint8_t a_center = static_cast<uint8_t>(std::lround(8.0f * k));
            uint8_t a_edge = static_cast<uint8_t>(std::lround(76.0f * k));
            uint8_t a_glow = static_cast<uint8_t>(std::lround(68.0f * k));
            uint8_t a_line = static_cast<uint8_t>(std::lround(215.0f * k));

            Gdiplus::GraphicsPath path;
            add_rounded_rect(path, x, y, w, h, 4.0f);

            Gdiplus::PathGradientBrush pgb(&path);
            pgb.SetCenterColor(Gdiplus::Color(a_center, r, gr, b));
            Gdiplus::Color surround_colors[1] = {Gdiplus::Color(a_edge, r, gr, b)};
            int count = 1;
            pgb.SetSurroundColors(surround_colors, &count);
            g->FillPath(&pgb, &path);

            Gdiplus::Pen outer_glow(Gdiplus::Color(a_glow, r, gr, b), 3.5f);
            Gdiplus::Pen inner_pen(Gdiplus::Color(a_line, r, gr, b), 1.6f);
            g->DrawPath(&outer_glow, &path);
            g->DrawPath(&inner_pen, &path);
        }
    };

    if (!has_debug_) {
        if (!have_grid || anim_cells_.empty()) {
            fade_out();
            return;
        }
        int dst_x = inv_left_ - 6;
        int dst_y = inv_top_ - 6;
        int dst_w = (inv_right_ - inv_left_) + 12;
        int dst_h = (inv_bottom_ - inv_top_) + 12;
        update_layered_bitmap(dst_x, dst_y, dst_w, dst_h,
                              [&](void* gfx_ptr, int ox, int oy, int, int) {
            draw_boxes(static_cast<Gdiplus::Graphics*>(gfx_ptr), ox, oy);
        });
        return;
    }

    int dst_x = cached_debug_.win.found ? cached_debug_.win.x : 0;
    int dst_y = cached_debug_.win.found ? cached_debug_.win.y : 0;
    int dst_w = cached_debug_.win.found ? cached_debug_.win.w : GetSystemMetrics(SM_CXSCREEN);
    int dst_h = cached_debug_.win.found ? cached_debug_.win.h : GetSystemMetrics(SM_CYSCREEN);

    update_layered_bitmap(dst_x, dst_y, dst_w, dst_h,
                          [&](void* gfx_ptr, int ox, int oy, int w, int) {
        auto* g = static_cast<Gdiplus::Graphics*>(gfx_ptr);

        if (have_grid) {
            float cell_w = static_cast<float>(inv_right_ - inv_left_) / cols_;
            float cell_h = static_cast<float>(inv_bottom_ - inv_top_) / rows_;

            Gdiplus::Pen grid_pen(Gdiplus::Color(135, 0, 229, 255), 1.0f);
            for (int c = 0; c <= cols_; ++c) {
                float x = (inv_left_ - ox) + c * cell_w;
                g->DrawLine(&grid_pen, x, static_cast<float>(inv_top_ - oy),
                            x, static_cast<float>(inv_bottom_ - oy));
            }
            for (int r = 0; r <= rows_; ++r) {
                float y = (inv_top_ - oy) + r * cell_h;
                g->DrawLine(&grid_pen, static_cast<float>(inv_left_ - ox), y,
                            static_cast<float>(inv_right_ - ox), y);
            }

            if (cached_debug_.protected_cols_right > 0) {
                int pcols = std::min(cols_, cached_debug_.protected_cols_right);
                float px = (inv_left_ - ox) + (cols_ - pcols) * cell_w;
                float pw = pcols * cell_w;
                float ph = static_cast<float>(inv_bottom_ - inv_top_);
                Gdiplus::SolidBrush prot_brush(Gdiplus::Color(65, 120, 120, 120));
                g->FillRectangle(&prot_brush, px, static_cast<float>(inv_top_ - oy), pw, ph);
            }

            draw_boxes(g, ox, oy);

            Gdiplus::FontFamily family(L"Consolas");
            Gdiplus::Font cell_font(&family, 10.0f, Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
            Gdiplus::StringFormat fmt;
            fmt.SetAlignment(Gdiplus::StringAlignmentCenter);
            fmt.SetLineAlignment(Gdiplus::StringAlignmentCenter);

            Gdiplus::SolidBrush pill_bg(Gdiplus::Color(195, 12, 14, 18));
            Gdiplus::SolidBrush txt_match(Gdiplus::Color(255, 255, 255, 255));
            Gdiplus::SolidBrush txt_miss(Gdiplus::Color(220, 200, 200, 200));
            Gdiplus::Pen miss_pen(Gdiplus::Color(110, 180, 180, 180), 1.0f);
            miss_pen.SetDashStyle(Gdiplus::DashStyleDash);

            for (const auto& cd : cached_debug_.cells) {
                if (cd.is_empty) continue;
                float x = (inv_left_ - ox) + cd.col * cell_w;
                float y = (inv_top_ - oy) + cd.row * cell_h;

                wchar_t buf[64]{};
                if (cd.matched) {
                    std::wstring sname = shorten_label(cd.best_name, 9);
                    swprintf(buf, 64, L"%ls %.2f", sname.c_str(), cd.best_score);
                    Gdiplus::RectF pill(x + 2.0f, y + cell_h - 15.0f, std::max(10.0f, cell_w - 4.0f), 13.0f);
                    g->FillRectangle(&pill_bg, pill);
                    g->DrawString(buf, -1, &cell_font, pill, &fmt, &txt_match);
                } else {
                    g->DrawRectangle(&miss_pen, x + 2.0f, y + 2.0f,
                                     std::max(4.0f, cell_w - 4.0f), std::max(4.0f, cell_h - 4.0f));
                    swprintf(buf, 64, L"%.2f s:%.0f", cd.best_score, cd.stddev);
                    Gdiplus::RectF pill(x + 2.0f, y + cell_h - 15.0f, std::max(10.0f, cell_w - 4.0f), 13.0f);
                    g->FillRectangle(&pill_bg, pill);
                    g->DrawString(buf, -1, &cell_font, pill, &fmt, &txt_miss);
                }
            }
        }

        // Top Debug HUD Panel
        float hud_w = std::min(880.0f, static_cast<float>(w) - 24.0f);
        float hud_h = 66.0f;
        float hud_x = (w - hud_w) * 0.5f;
        float hud_y = 10.0f;

        Gdiplus::SolidBrush bg(Gdiplus::Color(225, 18, 16, 14));
        Gdiplus::Pen border(Gdiplus::Color(235, 212, 175, 85), 1.5f);
        g->FillRectangle(&bg, hud_x, hud_y, hud_w, hud_h);
        g->DrawRectangle(&border, hud_x, hud_y, hud_w, hud_h);

        Gdiplus::FontFamily family(L"Consolas");
        Gdiplus::Font font(&family, 12.0f, Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
        Gdiplus::SolidBrush fg_title(Gdiplus::Color(255, 212, 175, 85));
        Gdiplus::SolidBrush fg_text(Gdiplus::Color(255, 230, 222, 200));
        Gdiplus::SolidBrush fg_hint(Gdiplus::Color(220, 168, 156, 134));

        size_t active_matches = 0;
        for (const auto& ac : anim_cells_) {
            if (ac.target > 0.5f) ++active_matches;
        }

        wchar_t line1[256]{};
        swprintf(line1, 256,
                 L"PoE2 Currency Overlay [%ls] | Win: %dx%d @ (%d,%d) | FG: %ls | Frame #%llu",
                 cached_debug_.frozen ? L"DEBUG | FROZEN" : L"DEBUG",
                 cached_debug_.win.w, cached_debug_.win.h, cached_debug_.win.x, cached_debug_.win.y,
                 cached_debug_.win.is_foreground ? L"YES" : L"NO",
                 static_cast<unsigned long long>(cached_debug_.frame_num));

        wchar_t line2[256]{};
        if (have_grid) {
            swprintf(line2, 256,
                     L"Grid: %ls [%d,%d - %d,%d] cell=%.1fpx score=%.1f | Cap:%.1fms Grid:%.1fms Match:%.1fms | Found:%zu Tmpl:%zu",
                     cached_debug_.auto_grid ? L"AUTO" : L"MANUAL",
                     inv_left_, inv_top_, inv_right_, inv_bottom_,
                     cached_debug_.auto_grid ? cached_debug_.grid.cell_size : (static_cast<float>(inv_right_ - inv_left_) / std::max(1, cols_)),
                     cached_debug_.auto_grid ? cached_debug_.grid.score : 0.0f,
                     cached_debug_.capture_ms, cached_debug_.grid_ms, cached_debug_.match_ms,
                     active_matches, cached_debug_.template_count);
        } else {
            swprintf(line2, 256,
                     L"Grid: %ls [INVENTORY CLOSED] | Grid:%.1fms | Tmpl:%zu",
                     cached_debug_.auto_grid ? L"AUTO" : L"MANUAL",
                     cached_debug_.grid_ms, cached_debug_.template_count);
        }

        const wchar_t* line3 = L"Open Settings via tray or configured hotkey | Debug HUD active";
        g->DrawString(line1, -1, &font, Gdiplus::PointF(hud_x + 10.0f, hud_y + 7.0f), &fg_title);
        g->DrawString(line2, -1, &font, Gdiplus::PointF(hud_x + 10.0f, hud_y + 26.0f), &fg_text);
        g->DrawString(line3, -1, &font, Gdiplus::PointF(hud_x + 10.0f, hud_y + 45.0f), &fg_hint);
    });
}

void OverlayWindow::show_matches(int inv_left, int inv_top, int inv_right, int inv_bottom,
                                 int cols, int rows,
                                 const std::vector<CellMatch>& matches,
                                 float opacity_01,
                                 const DebugOverlayData* debug) {
    banner_mode_ = false;
    inv_left_ = inv_left;
    inv_top_ = inv_top;
    inv_right_ = inv_right;
    inv_bottom_ = inv_bottom;
    cols_ = cols;
    rows_ = rows;
    opacity_scale_ = std::clamp(opacity_01, 0.1f, 1.0f);
    has_debug_ = (debug != nullptr);
    if (debug) cached_debug_ = *debug;

    // Mark all existing cells as fading out unless present in `matches`
    for (auto& ac : anim_cells_) {
        ac.target = 0.0f;
    }
    for (const auto& m : matches) {
        bool found = false;
        for (auto& ac : anim_cells_) {
            if (ac.col == m.col && ac.row == m.row) {
                ac.argb_color = m.argb_color;
                ac.target = 1.0f;
                found = true;
                break;
            }
        }
        if (!found) {
            AnimatedCell ac;
            ac.col = m.col;
            ac.row = m.row;
            ac.argb_color = m.argb_color;
            ac.alpha = 0.12f;  // start gently visible on first frame
            ac.target = 1.0f;
            anim_cells_.push_back(ac);
        }
    }

    target_alpha_ = (has_debug_ || !anim_cells_.empty()) ? 255 : 0;
    render_current_cells();
}

void OverlayWindow::set_opacity(float opacity_01) {
    opacity_scale_ = std::clamp(opacity_01, 0.1f, 1.0f);
    if (visible_ && !banner_mode_) {
        render_current_cells();
    }
}

void OverlayWindow::show_banner(const std::wstring& text, int anchor_x, int anchor_y, int anchor_w) {
    banner_mode_ = true;
    has_debug_ = false;
    if (anchor_w <= 0) {
        anchor_x = 0;
        anchor_y = 0;
        anchor_w = GetSystemMetrics(SM_CXSCREEN);
    }
    int box_w = std::min(760, std::max(200, anchor_w - 40));
    int box_h = 46;
    int dst_x = anchor_x + (anchor_w - box_w) / 2 - 4;
    int dst_y = anchor_y + 20;
    int dst_w = box_w + 8;
    int dst_h = box_h + 8;

    target_alpha_ = 255;
    update_layered_bitmap(dst_x, dst_y, dst_w, dst_h,
                          [&](void* gfx_ptr, int, int, int w, int h) {
        auto* g = static_cast<Gdiplus::Graphics*>(gfx_ptr);
        Gdiplus::Font font(UiFonts::smallcaps(), 15.5f, Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
        Gdiplus::StringFormat fmt;
        fmt.SetAlignment(Gdiplus::StringAlignmentCenter);
        fmt.SetLineAlignment(Gdiplus::StringAlignmentCenter);

        Gdiplus::SolidBrush bg(Gdiplus::Color(232, 16, 14, 12));
        Gdiplus::Pen border(Gdiplus::Color(235, 166, 136, 74), 1.6f);

        g->FillRectangle(&bg, 4.0f, 4.0f, static_cast<float>(w - 8), static_cast<float>(h - 8));
        g->DrawRectangle(&border, 4.0f, 4.0f, static_cast<float>(w - 8), static_cast<float>(h - 8));

        Gdiplus::RectF rect(10.0f, 4.0f, static_cast<float>(w - 20), static_cast<float>(h - 8));
        draw_poe_string(*g, text.c_str(), font, rect, fmt, Gdiplus::Color(235, 224, 212, 184), 1.2f);
    });
}
