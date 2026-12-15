#include "detector.h"

#include <windows.h>

#include <algorithm>
#include <cmath>
#include <cstring>

namespace {

std::wstring utf8_to_wide_det(const std::string& s) {
    if (s.empty()) return L"";
    int len = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), nullptr, 0);
    if (len <= 0) return L"";
    std::wstring out(len, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), &out[0], len);
    return out;
}

}  // namespace

bool capture_screen_bgra(int left, int top, int right, int bottom,
                         std::vector<uint8_t>& out_bgra, int& out_w, int& out_h) {
    int w = right - left;
    int h = bottom - top;
    if (w <= 0 || h <= 0) return false;

    HDC hdcScreen = GetDC(nullptr);
    if (!hdcScreen) return false;

    HDC hdcMem = CreateCompatibleDC(hdcScreen);
    if (!hdcMem) {
        ReleaseDC(nullptr, hdcScreen);
        return false;
    }

    BITMAPINFO bmi{};
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = w;
    bmi.bmiHeader.biHeight = -h;  // top-down
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;

    void* bits = nullptr;
    HBITMAP hBmp = CreateDIBSection(hdcScreen, &bmi, DIB_RGB_COLORS, &bits, nullptr, 0);
    if (!hBmp || !bits) {
        if (hBmp) DeleteObject(hBmp);
        DeleteDC(hdcMem);
        ReleaseDC(nullptr, hdcScreen);
        return false;
    }

    HGDIOBJ oldObj = SelectObject(hdcMem, hBmp);
    BOOL ok = BitBlt(hdcMem, 0, 0, w, h, hdcScreen, left, top, SRCCOPY);
    SelectObject(hdcMem, oldObj);

    if (ok) {
        out_w = w;
        out_h = h;
        out_bgra.resize(static_cast<size_t>(w) * h * 4);
        std::memcpy(out_bgra.data(), bits, out_bgra.size());
    }

    DeleteObject(hBmp);
    DeleteDC(hdcMem);
    ReleaseDC(nullptr, hdcScreen);
    return ok != FALSE;
}

TargetWindowInfo find_target_window(const std::string& title_substr) {
    struct EnumCtx {
        std::wstring needle;
        HWND fg;
        TargetWindowInfo result;
    } ctx{utf8_to_wide_det(title_substr), GetForegroundWindow(), {}};

    if (ctx.needle.empty()) {
        ctx.result.found = true;
        ctx.result.is_foreground = true;
        ctx.result.x = 0;
        ctx.result.y = 0;
        ctx.result.w = GetSystemMetrics(SM_CXSCREEN);
        ctx.result.h = GetSystemMetrics(SM_CYSCREEN);
        return ctx.result;
    }

    EnumWindows(
        [](HWND hwnd, LPARAM lparam) -> BOOL {
            if (!IsWindowVisible(hwnd) || IsIconic(hwnd)) return TRUE;
            int len = GetWindowTextLengthW(hwnd);
            if (len <= 0) return TRUE;

            std::wstring title(len, L'\0');
            GetWindowTextW(hwnd, &title[0], len + 1);

            auto* c = reinterpret_cast<EnumCtx*>(lparam);
            if (title.find(c->needle) == std::wstring::npos) return TRUE;

            RECT cr{};
            if (!GetClientRect(hwnd, &cr)) return TRUE;
            int cw = cr.right - cr.left;
            int ch = cr.bottom - cr.top;
            if (cw < 320 || ch < 240) return TRUE;

            POINT pt{0, 0};
            ClientToScreen(hwnd, &pt);

            DWORD fg_pid = 0;
            if (c->fg) GetWindowThreadProcessId(c->fg, &fg_pid);
            bool own_fg = (fg_pid == GetCurrentProcessId());

            c->result.found = true;
            c->result.is_foreground = (hwnd == c->fg) || own_fg;
            c->result.x = pt.x;
            c->result.y = pt.y;
            c->result.w = cw;
            c->result.h = ch;
            return FALSE;
        },
        reinterpret_cast<LPARAM>(&ctx));

    return ctx.result;
}

bool check_inventory_header_bgra(const uint8_t* bgra, int w, int h) {
    if (!bgra || w < 32 || h < 6) return false;

    int lx0 = static_cast<int>(0.04f * w);
    int lx1 = static_cast<int>(0.24f * w);
    int gx0 = static_cast<int>(0.37f * w);
    int gx1 = static_cast<int>(0.63f * w);
    int rx0 = static_cast<int>(0.76f * w);
    int rx1 = static_cast<int>(0.96f * w);

    int band_h = std::max(4, h / 3);
    int step = std::max(1, band_h / 3);

    auto zone_rgb = [&](int x0, int x1, int y0, int y1, float& out_r, float& out_g, float& out_b) {
        double sr = 0.0, sg = 0.0, sb = 0.0;
        int cnt = 0;
        for (int y = y0; y < y1; ++y) {
            const uint8_t* row = bgra + y * w * 4;
            for (int x = x0; x < x1; x += 2) {
                const uint8_t* p = row + x * 4;
                sb += p[0];
                sg += p[1];
                sr += p[2];
                ++cnt;
            }
        }
        if (cnt <= 0) {
            out_r = out_g = out_b = 0.0f;
            return;
        }
        out_r = static_cast<float>(sr / cnt);
        out_g = static_cast<float>(sg / cnt);
        out_b = static_cast<float>(sb / cnt);
    };

    for (int y0 = 0; y0 <= h - band_h; y0 += step) {
        int y1 = y0 + band_h;
        float lr, lg, lb, gr, gg, gb, rr, rg, rb;
        zone_rgb(lx0, lx1, y0, y1, lr, lg, lb);
        zone_rgb(gx0, gx1, y0, y1, gr, gg, gb);
        zone_rgb(rx0, rx1, y0, y1, rr, rg, rb);

        float llum = 0.299f * lr + 0.587f * lg + 0.114f * lb;
        float glum = 0.299f * gr + 0.587f * gg + 0.114f * gb;
        float rlum = 0.299f * rr + 0.587f * rg + 0.114f * rb;

        if (gr > 135.0f && gg > 115.0f && (gr - gb) > 40.0f &&
            (glum - llum) > 48.0f && (glum - rlum) > 48.0f) {
            return true;
        }
    }
    return false;
}

bool is_inventory_panel_open(const TargetWindowInfo& win) {
    if (!win.found || win.w < 320 || win.h < 240) return false;

    int x0 = std::max(win.x, win.x + win.w - static_cast<int>(std::lround(0.54f * win.h)));
    int x1 = win.x + win.w - static_cast<int>(std::lround(0.08f * win.h));
    int y0 = win.y + static_cast<int>(std::lround(0.042f * win.h));
    int y1 = win.y + static_cast<int>(std::lround(0.072f * win.h));
    if (x1 <= x0 + 32 || y1 <= y0 + 6) return false;

    std::vector<uint8_t> bgra;
    int rw = 0, rh = 0;
    if (!capture_screen_bgra(x0, y0, x1, y1, bgra, rw, rh)) {
        return false;
    }
    return check_inventory_header_bgra(bgra.data(), rw, rh);
}

GridDetectResult detect_inventory_grid_in_roi(const uint8_t* roi_bgra, int roi_w, int roi_h,
                                              int roi_origin_x, int roi_origin_y,
                                              int win_h, float min_score) {
    GridDetectResult res;
    res.roi_x = roi_origin_x;
    res.roi_y = roi_origin_y;
    res.roi_w = roi_w;
    res.roi_h = roi_h;

    if (!roi_bgra || roi_w < 64 || roi_h < 64 || win_h < 240) {
        return res;
    }

    // 1. Luminance map
    std::vector<uint8_t> lum(static_cast<size_t>(roi_w) * roi_h);
    for (int y = 0; y < roi_h; ++y) {
        const uint8_t* row = roi_bgra + y * roi_w * 4;
        uint8_t* lrow = lum.data() + y * roi_w;
        for (int x = 0; x < roi_w; ++x) {
            const uint8_t* p = row + x * 4;
            lrow[x] = static_cast<uint8_t>((29 * p[0] + 150 * p[1] + 77 * p[2]) >> 8);
        }
    }

    // 2. Full-res clipped edge prefix sums
    const int vh_stride = roi_h + 1;
    const int hw_stride = roi_w + 1;
    std::vector<int32_t> v_pref(static_cast<size_t>(roi_w) * vh_stride, 0);
    std::vector<int32_t> h_pref(static_cast<size_t>(roi_h) * hw_stride, 0);

    for (int y = 1; y < roi_h - 1; ++y) {
        const uint8_t* l_prev = lum.data() + (y - 1) * roi_w;
        const uint8_t* l_curr = lum.data() + y * roi_w;
        const uint8_t* l_next = lum.data() + (y + 1) * roi_w;
        int32_t* h_row = h_pref.data() + y * hw_stride;

        for (int x = 1; x < roi_w - 1; ++x) {
            int dv = std::min(35, std::abs(static_cast<int>(l_curr[x + 1]) - static_cast<int>(l_curr[x - 1])));
            int dh = std::min(35, std::abs(static_cast<int>(l_next[x]) - static_cast<int>(l_prev[x])));
            v_pref[x * vh_stride + y + 1] = dv;
            h_row[x + 1] = h_row[x] + dh;
        }
        h_row[roi_w] = h_row[roi_w - 1];
    }
    for (int x = 0; x < roi_w; ++x) {
        int32_t* col = v_pref.data() + x * vh_stride;
        for (int y = 1; y <= roi_h; ++y) col[y] += col[y - 1];
    }

    auto eval_grid = [&](int x0, int y0, float cell, float& out_v, float& out_h) -> float {
        int W = static_cast<int>(std::lround(12.0f * cell));
        int H = static_cast<int>(std::lround(5.0f * cell));
        if (x0 < 2 || y0 < 2 || x0 + W >= roi_w - 2 || y0 + H >= roi_h - 2 || W <= 0 || H <= 0) {
            out_v = out_h = -1e9f;
            return -1e9f;
        }

        double v_lines = 0.0, v_mids = 0.0, h_lines = 0.0, h_mids = 0.0;
        for (int k = 0; k <= 12; ++k) {
            int x = x0 + static_cast<int>(std::lround(k * cell));
            const int32_t* col = v_pref.data() + x * vh_stride;
            v_lines += static_cast<double>(col[y0 + H] - col[y0]);
        }
        for (int k = 0; k < 12; ++k) {
            int x = x0 + static_cast<int>(std::lround((k + 0.5f) * cell));
            const int32_t* col = v_pref.data() + x * vh_stride;
            v_mids += static_cast<double>(col[y0 + H] - col[y0]);
        }
        for (int j = 0; j <= 5; ++j) {
            int y = y0 + static_cast<int>(std::lround(j * cell));
            const int32_t* row = h_pref.data() + y * hw_stride;
            h_lines += static_cast<double>(row[x0 + W] - row[x0]);
        }
        for (int j = 0; j < 5; ++j) {
            int y = y0 + static_cast<int>(std::lround((j + 0.5f) * cell));
            const int32_t* row = h_pref.data() + y * hw_stride;
            h_mids += static_cast<double>(row[x0 + W] - row[x0]);
        }

        out_v = static_cast<float>(v_lines / (13.0 * H) - v_mids / (12.0 * H));
        out_h = static_cast<float>(h_lines / (6.0 * W) - h_mids / (5.0 * W));
        return out_v + out_h;
    };

    // Coarse search (tight cell range around PoE2's 0.04865 * win_h)
    float cell_min = std::max(16.0f, 0.0465f * win_h);
    float cell_max = std::max(cell_min + 1.0f, 0.0508f * win_h);

    float best_score = -1e9f;
    float best_v = -1e9f, best_h = -1e9f;
    int best_x0 = 2, best_y0 = 2;
    float best_cell = cell_min;

    for (float cell = cell_min; cell <= cell_max; cell += 0.5f) {
        int max_x0 = roi_w - static_cast<int>(std::lround(12.0f * cell)) - 2;
        int max_y0 = roi_h - static_cast<int>(std::lround(5.0f * cell)) - 2;
        for (int y0 = 2; y0 <= max_y0; y0 += 2) {
            for (int x0 = 2; x0 <= max_x0; x0 += 2) {
                float vd, hd;
                float s = eval_grid(x0, y0, cell, vd, hd);
                if (s > best_score) {
                    best_score = s;
                    best_v = vd;
                    best_h = hd;
                    best_x0 = x0;
                    best_y0 = y0;
                    best_cell = cell;
                }
            }
        }
    }

    // Fine refinement
    int c_x0 = best_x0, c_y0 = best_y0;
    float c_cell = best_cell;
    for (float cell = c_cell - 0.8f; cell <= c_cell + 0.8f; cell += 0.2f) {
        for (int y0 = c_y0 - 3; y0 <= c_y0 + 3; ++y0) {
            for (int x0 = c_x0 - 3; x0 <= c_x0 + 3; ++x0) {
                float vd, hd;
                float s = eval_grid(x0, y0, cell, vd, hd);
                if (s > best_score) {
                    best_score = s;
                    best_v = vd;
                    best_h = hd;
                    best_x0 = x0;
                    best_y0 = y0;
                    best_cell = cell;
                }
            }
        }
    }

    res.score = best_score;
    res.cell_size = best_cell;
    if (best_v >= 4.5f && best_h >= 4.5f && best_score >= min_score) {
        res.detected = true;
        res.left = roi_origin_x + best_x0;
        res.top = roi_origin_y + best_y0;
        res.right = res.left + static_cast<int>(std::lround(12.0f * best_cell));
        res.bottom = res.top + static_cast<int>(std::lround(5.0f * best_cell));
    }
    return res;
}

GridDetectResult auto_detect_inventory_grid(const TargetWindowInfo& win, float min_score) {
    GridDetectResult res;
    if (!win.found || win.w < 320 || win.h < 240) {
        return res;
    }

    // Gate 1: fast top-right INVENTORY gold plaque check
    if (!is_inventory_panel_open(win)) {
        return res;
    }

    // Gate 2: tight height-anchored ROI around PoE2's 12x5 inventory grid
    int exp_right = win.x + win.w - static_cast<int>(std::lround(0.0160f * win.h));
    int exp_left = win.x + win.w - static_cast<int>(std::lround(0.6025f * win.h));
    int exp_top = win.y + static_cast<int>(std::lround(0.5458f * win.h));
    int exp_bot = win.y + static_cast<int>(std::lround(0.7883f * win.h));

    int pad = std::max(16, static_cast<int>(std::lround(0.024f * win.h)));
    int roi_x0 = std::max(win.x, exp_left - pad);
    int roi_x1 = std::min(win.x + win.w, exp_right + pad);
    int roi_y0 = std::max(win.y, exp_top - pad);
    int roi_y1 = std::min(win.y + win.h, exp_bot + pad);

    std::vector<uint8_t> bgra;
    int rw = 0, rh = 0;
    if (!capture_screen_bgra(roi_x0, roi_y0, roi_x1, roi_y1, bgra, rw, rh)) {
        return res;
    }

    return detect_inventory_grid_in_roi(bgra.data(), rw, rh, roi_x0, roi_y0, win.h, min_score);
}
