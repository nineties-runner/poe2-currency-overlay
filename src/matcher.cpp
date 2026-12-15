#include "matcher.h"

#include <windows.h>
#include <gdiplus.h>

#include <algorithm>
#include <cmath>
#include <ctime>
#include <fstream>
#include <sstream>

namespace {

std::wstring utf8_to_wide(const std::string& s) {
    if (s.empty()) return L"";
    int len = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), nullptr, 0);
    if (len <= 0) return L"";
    std::wstring out(len, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), &out[0], len);
    return out;
}

std::string wide_to_utf8(const std::wstring& s) {
    if (s.empty()) return "";
    int len = WideCharToMultiByte(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), nullptr, 0, nullptr, nullptr);
    if (len <= 0) return "";
    std::string out(len, '\0');
    WideCharToMultiByte(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), &out[0], len, nullptr, nullptr);
    return out;
}

inline bool is_active_mask_pixel(int x, int y) {
    if (x < 2 || x >= 30 || y < 2 || y >= 30) return false;
    // Ignore top-left stack count digits region
    if (x < 17 && y < 12) return false;
    // Ignore bottom-right Roman numeral tier badge (II, III, etc.)
    if (x >= 22 && y >= 21) return false;
    return true;
}

// Bilinearly resample a sub-rectangle of a top-down BGRA image into a 32x32 BGRA patch.
void resample_cell_bgra(const uint8_t* src, int src_w, int src_h,
                        float rx0, float ry0, float rx1, float ry1,
                        uint8_t* dst32) {
    constexpr int N = TemplateMatcher::kPatchSize;
    float rw = std::max(1.0f, rx1 - rx0);
    float rh = std::max(1.0f, ry1 - ry0);

    for (int dy = 0; dy < N; ++dy) {
        float sy = ry0 + (dy + 0.5f) * rh / N - 0.5f;
        sy = std::clamp(sy, 0.0f, static_cast<float>(src_h - 1));
        int y0 = static_cast<int>(sy);
        int y1 = std::min(y0 + 1, src_h - 1);
        float fy = sy - y0;

        for (int dx = 0; dx < N; ++dx) {
            float sx = rx0 + (dx + 0.5f) * rw / N - 0.5f;
            sx = std::clamp(sx, 0.0f, static_cast<float>(src_w - 1));
            int x0 = static_cast<int>(sx);
            int x1 = std::min(x0 + 1, src_w - 1);
            float fx = sx - x0;

            const uint8_t* p00 = src + (y0 * src_w + x0) * 4;
            const uint8_t* p10 = src + (y0 * src_w + x1) * 4;
            const uint8_t* p01 = src + (y1 * src_w + x0) * 4;
            const uint8_t* p11 = src + (y1 * src_w + x1) * 4;

            float w00 = (1.0f - fx) * (1.0f - fy);
            float w10 = fx * (1.0f - fy);
            float w01 = (1.0f - fx) * fy;
            float w11 = fx * fy;

            uint8_t* out = dst32 + (dy * N + dx) * 4;
            for (int c = 0; c < 3; ++c) {
                float val = p00[c] * w00 + p10[c] * w10 + p01[c] * w01 + p11[c] * w11;
                out[c] = static_cast<uint8_t>(std::clamp(val + 0.5f, 0.0f, 255.0f));
            }
            out[3] = 255;
        }
    }
}

float compute_cell_min_border_lum(const uint8_t* bgra, int w, int h,
                                  float rx0, float ry0, float rx1, float ry1) {
    int x0 = std::clamp(static_cast<int>(std::lround(rx0)), 1, w - 2);
    int y0 = std::clamp(static_cast<int>(std::lround(ry0)), 1, h - 2);
    int x1 = std::clamp(static_cast<int>(std::lround(rx1)) - 1, 1, w - 2);
    int y1 = std::clamp(static_cast<int>(std::lround(ry1)) - 1, 1, h - 2);
    if (x1 <= x0 + 6 || y1 <= y0 + 6) return 0.0f;

    auto lum_at = [&](int x, int y) -> float {
        const uint8_t* p = bgra + (y * w + x) * 4;
        return 0.114f * p[0] + 0.587f * p[1] + 0.299f * p[2];
    };

    int mx0 = x0 + (x1 - x0) / 8;
    int mx1 = x1 - (x1 - x0) / 8;
    int my0 = y0 + (y1 - y0) / 8;
    int my1 = y1 - (y1 - y0) / 8;

    auto edge_h = [&](int ye) -> float {
        float sum = 0.0f;
        int cnt = 0;
        for (int x = mx0; x <= mx1; x += 2) {
            float m = std::max({lum_at(x, ye - 1), lum_at(x, ye), lum_at(x, ye + 1)});
            sum += m;
            ++cnt;
        }
        return cnt > 0 ? (sum / cnt) : 0.0f;
    };
    auto edge_v = [&](int xe) -> float {
        float sum = 0.0f;
        int cnt = 0;
        for (int y = my0; y <= my1; y += 2) {
            float m = std::max({lum_at(xe - 1, y), lum_at(xe, y), lum_at(xe + 1, y)});
            sum += m;
            ++cnt;
        }
        return cnt > 0 ? (sum / cnt) : 0.0f;
    };

    return std::min({edge_h(y0), edge_h(y1), edge_v(x0), edge_v(x1)});
}

void compute_patch_stats(const uint8_t* patch32, float& out_mean, float& out_stddev) {
    constexpr int N = TemplateMatcher::kPatchSize;
    double sum = 0.0;
    double sum_sq = 0.0;
    int count = 0;

    for (int y = 0; y < N; ++y) {
        for (int x = 0; x < N; ++x) {
            if (!is_active_mask_pixel(x, y)) continue;
            const uint8_t* p = patch32 + (y * N + x) * 4;
            double lum = 0.114 * p[0] + 0.587 * p[1] + 0.299 * p[2];
            sum += lum;
            sum_sq += lum * lum;
            ++count;
        }
    }
    if (count <= 1) {
        out_mean = 0.0f;
        out_stddev = 0.0f;
        return;
    }
    double mean = sum / count;
    double var = std::max(0.0, (sum_sq / count) - (mean * mean));
    out_mean = static_cast<float>(mean);
    out_stddev = static_cast<float>(std::sqrt(var));
}

inline bool is_coarse_mask_pixel(int x, int y) {
    if (x < 1 || x >= 7 || y < 1 || y >= 7) return false;
    if (x < 4 && y < 3) return false;
    if (x >= 6 && y >= 5) return false;
    return true;
}

void build_coarse_8x8_rgb(const uint8_t* patch32, uint8_t* out8) {
    constexpr int N = TemplateMatcher::kPatchSize;
    constexpr int M = TemplateMatcher::kCoarseSize;
    for (int cy = 0; cy < M; ++cy) {
        for (int cx = 0; cx < M; ++cx) {
            int sb = 0, sg = 0, sr = 0;
            for (int dy = 0; dy < 4; ++dy) {
                const uint8_t* row = patch32 + ((cy * 4 + dy) * N + cx * 4) * 4;
                for (int dx = 0; dx < 4; ++dx) {
                    sb += row[dx * 4 + 0];
                    sg += row[dx * 4 + 1];
                    sr += row[dx * 4 + 2];
                }
            }
            uint8_t* dst = out8 + (cy * M + cx) * 3;
            dst[0] = static_cast<uint8_t>(sb >> 4);
            dst[1] = static_cast<uint8_t>(sg >> 4);
            dst[2] = static_cast<uint8_t>(sr >> 4);
        }
    }
}

float compute_coarse_ncc(const IconTemplate& tmpl, const uint8_t* patch8) {
    const size_t n = tmpl.coarse_samples.size();
    if (n == 0 || tmpl.coarse_inv_norm <= 0.0f) return 1.0f;

    float pb_sum = 0.0f, pg_sum = 0.0f, pr_sum = 0.0f;
    for (const auto& s : tmpl.coarse_samples) {
        const uint8_t* p = patch8 + s.idx * 3;
        pb_sum += p[0];
        pg_sum += p[1];
        pr_sum += p[2];
    }

    float inv_n = 1.0f / static_cast<float>(n);
    float pb_mean = pb_sum * inv_n;
    float pg_mean = pg_sum * inv_n;
    float pr_mean = pr_sum * inv_n;

    float dot = 0.0f;
    float p_norm_sq = 0.0f;
    for (const auto& s : tmpl.coarse_samples) {
        const uint8_t* p = patch8 + s.idx * 3;
        float db = static_cast<float>(p[0]) - pb_mean;
        float dg = static_cast<float>(p[1]) - pg_mean;
        float dr = static_cast<float>(p[2]) - pr_mean;
        dot += db * (s.b - tmpl.coarse_mean_b) +
               dg * (s.g - tmpl.coarse_mean_g) +
               dr * (s.r - tmpl.coarse_mean_r);
        p_norm_sq += db * db + dg * dg + dr * dr;
    }

    if (p_norm_sq < 1e-3f) return -1.0f;
    return dot * tmpl.coarse_inv_norm / std::sqrt(p_norm_sq);
}

bool is_cell_cache_hit(const CellCacheEntry& entry, const uint8_t* patch8) {
    if (!entry.valid) return false;
    int diff_sum = 0;
    int count = 0;
    for (int y = 1; y < 7; ++y) {
        for (int x = 1; x < 7; ++x) {
            int idx = (y * 8 + x) * 3;
            diff_sum += std::abs(static_cast<int>(patch8[idx + 0]) - static_cast<int>(entry.patch8[idx + 0]));
            diff_sum += std::abs(static_cast<int>(patch8[idx + 1]) - static_cast<int>(entry.patch8[idx + 1]));
            diff_sum += std::abs(static_cast<int>(patch8[idx + 2]) - static_cast<int>(entry.patch8[idx + 2]));
            count += 3;
        }
    }
    return (static_cast<float>(diff_sum) / count) < 3.0f;
}

float compute_ncc(const IconTemplate& tmpl, const uint8_t* patch32, int ox = 0, int oy = 0) {
    constexpr int N = TemplateMatcher::kPatchSize;
    const size_t n = tmpl.samples.size();
    if (n == 0 || tmpl.inv_norm <= 0.0f) return -1.0f;

    float pb_sum = 0.0f, pg_sum = 0.0f, pr_sum = 0.0f;
    if (ox == 0 && oy == 0) {
        for (const auto& s : tmpl.samples) {
            const uint8_t* p = patch32 + s.idx * 4;
            pb_sum += p[0];
            pg_sum += p[1];
            pr_sum += p[2];
        }
    } else {
        for (const auto& s : tmpl.samples) {
            int x = std::clamp(static_cast<int>(s.idx % N) + ox, 0, N - 1);
            int y = std::clamp(static_cast<int>(s.idx / N) + oy, 0, N - 1);
            const uint8_t* p = patch32 + (y * N + x) * 4;
            pb_sum += p[0];
            pg_sum += p[1];
            pr_sum += p[2];
        }
    }

    float inv_n = 1.0f / static_cast<float>(n);
    float pb_mean = pb_sum * inv_n;
    float pg_mean = pg_sum * inv_n;
    float pr_mean = pr_sum * inv_n;

    float dot = 0.0f;
    float p_norm_sq = 0.0f;

    if (ox == 0 && oy == 0) {
        for (const auto& s : tmpl.samples) {
            const uint8_t* p = patch32 + s.idx * 4;
            float db = static_cast<float>(p[0]) - pb_mean;
            float dg = static_cast<float>(p[1]) - pg_mean;
            float dr = static_cast<float>(p[2]) - pr_mean;
            dot += db * (s.b - tmpl.mean_b) + dg * (s.g - tmpl.mean_g) + dr * (s.r - tmpl.mean_r);
            p_norm_sq += db * db + dg * dg + dr * dr;
        }
    } else {
        for (const auto& s : tmpl.samples) {
            int x = std::clamp(static_cast<int>(s.idx % N) + ox, 0, N - 1);
            int y = std::clamp(static_cast<int>(s.idx / N) + oy, 0, N - 1);
            const uint8_t* p = patch32 + (y * N + x) * 4;
            float db = static_cast<float>(p[0]) - pb_mean;
            float dg = static_cast<float>(p[1]) - pg_mean;
            float dr = static_cast<float>(p[2]) - pr_mean;
            dot += db * (s.b - tmpl.mean_b) + dg * (s.g - tmpl.mean_g) + dr * (s.r - tmpl.mean_r);
            p_norm_sq += db * db + dg * dg + dr * dr;
        }
    }

    if (p_norm_sq < 1e-3f) return -1.0f;
    float rgb_ncc = dot * tmpl.inv_norm / std::sqrt(p_norm_sq);

    // Color/chroma consistency penalty: rejects gray UI buttons matching colored icons
    float p_lum = std::max(1.0f, 0.114f * pb_mean + 0.587f * pg_mean + 0.299f * pr_mean);
    float t_lum = std::max(1.0f, 0.114f * tmpl.mean_b + 0.587f * tmpl.mean_g + 0.299f * tmpl.mean_r);
    float d_rg = (pr_mean - pg_mean) / p_lum - (tmpl.mean_r - tmpl.mean_g) / t_lum;
    float d_gb = (pg_mean - pb_mean) / p_lum - (tmpl.mean_g - tmpl.mean_b) / t_lum;
    float chroma_dist = std::sqrt(d_rg * d_rg + d_gb * d_gb);
    float color_pen = std::max(0.0f, (chroma_dist - 0.22f) * 0.45f);

    if (tmpl.grad_samples.empty() || tmpl.grad_inv_norm <= 0.0f) {
        return rgb_ncc - color_pen;
    }

    auto patch_lum = [&](int x, int y) -> float {
        x = std::clamp(x, 0, N - 1);
        y = std::clamp(y, 0, N - 1);
        const uint8_t* p = patch32 + (y * N + x) * 4;
        return 0.114f * p[0] + 0.587f * p[1] + 0.299f * p[2];
    };

    float g_dot = 0.0f;
    float pg_norm_sq = 0.0f;
    for (const auto& gs : tmpl.grad_samples) {
        int x = static_cast<int>(gs.idx % N) + ox;
        int y = static_cast<int>(gs.idx / N) + oy;
        float pgx = patch_lum(x + 1, y) - patch_lum(x - 1, y);
        float pgy = patch_lum(x, y + 1) - patch_lum(x, y - 1);
        g_dot += pgx * gs.gx + pgy * gs.gy;
        pg_norm_sq += pgx * pgx + pgy * pgy;
    }
    float grad_ncc = (pg_norm_sq > 1e-3f) ? (g_dot * tmpl.grad_inv_norm / std::sqrt(pg_norm_sq)) : 0.0f;
    return 0.65f * rgb_ncc + 0.35f * grad_ncc - color_pen;
}

int get_png_encoder_clsid(CLSID* pClsid) {
    UINT num = 0, size = 0;
    Gdiplus::GetImageEncodersSize(&num, &size);
    if (size == 0) return -1;
    std::vector<uint8_t> buf(size);
    auto* pImageCodecInfo = reinterpret_cast<Gdiplus::ImageCodecInfo*>(buf.data());
    Gdiplus::GetImageEncoders(num, size, pImageCodecInfo);
    for (UINT j = 0; j < num; ++j) {
        if (wcscmp(pImageCodecInfo[j].MimeType, L"image/png") == 0) {
            *pClsid = pImageCodecInfo[j].Clsid;
            return static_cast<int>(j);
        }
    }
    return -1;
}

}  // namespace

bool TemplateMatcher::build_template_from_bgra32(const uint8_t* base, int stride,
                                                 const std::string& category,
                                                 const std::string& id,
                                                 const std::string& name) {
    IconTemplate tmpl;
    tmpl.category = category;
    tmpl.id = id;
    tmpl.name = name;
    tmpl.argb_color = 0xFFFFD700;

    double sum_b = 0.0, sum_g = 0.0, sum_r = 0.0;
    for (int y = 0; y < kPatchSize; ++y) {
        const uint8_t* row = base + y * stride;
        for (int x = 0; x < kPatchSize; ++x) {
            if (!is_active_mask_pixel(x, y)) continue;
            const uint8_t* px = row + x * 4;
            if (px[3] < 128) continue;

            TemplateSample s;
            s.idx = static_cast<uint16_t>(y * kPatchSize + x);
            s.b = static_cast<float>(px[0]);
            s.g = static_cast<float>(px[1]);
            s.r = static_cast<float>(px[2]);
            tmpl.samples.push_back(s);
            sum_b += s.b;
            sum_g += s.g;
            sum_r += s.r;
        }
    }

    double c_sum_b = 0.0, c_sum_g = 0.0, c_sum_r = 0.0;
    for (int cy = 0; cy < kCoarseSize; ++cy) {
        for (int cx = 0; cx < kCoarseSize; ++cx) {
            if (!is_coarse_mask_pixel(cx, cy)) continue;
            int sb = 0, sg = 0, sr = 0, sa = 0;
            for (int dy = 0; dy < 4; ++dy) {
                const uint8_t* row = base + (cy * 4 + dy) * stride + cx * 4 * 4;
                for (int dx = 0; dx < 4; ++dx) {
                    sb += row[dx * 4 + 0];
                    sg += row[dx * 4 + 1];
                    sr += row[dx * 4 + 2];
                    sa += row[dx * 4 + 3];
                }
            }
            if ((sa >> 4) < 96) continue;
            TemplateSample cs;
            cs.idx = static_cast<uint16_t>(cy * kCoarseSize + cx);
            cs.b = static_cast<float>(sb >> 4);
            cs.g = static_cast<float>(sg >> 4);
            cs.r = static_cast<float>(sr >> 4);
            tmpl.coarse_samples.push_back(cs);
            c_sum_b += cs.b;
            c_sum_g += cs.g;
            c_sum_r += cs.r;
        }
    }
    if (tmpl.coarse_samples.size() >= 6) {
        double c_inv_n = 1.0 / static_cast<double>(tmpl.coarse_samples.size());
        tmpl.coarse_mean_b = static_cast<float>(c_sum_b * c_inv_n);
        tmpl.coarse_mean_g = static_cast<float>(c_sum_g * c_inv_n);
        tmpl.coarse_mean_r = static_cast<float>(c_sum_r * c_inv_n);
        double c_norm_sq = 0.0;
        for (const auto& cs : tmpl.coarse_samples) {
            double db = cs.b - tmpl.coarse_mean_b;
            double dg = cs.g - tmpl.coarse_mean_g;
            double dr = cs.r - tmpl.coarse_mean_r;
            c_norm_sq += db * db + dg * dg + dr * dr;
        }
        if (c_norm_sq >= 1.0) {
            tmpl.coarse_inv_norm = static_cast<float>(1.0 / std::sqrt(c_norm_sq));
        } else {
            tmpl.coarse_samples.clear();
        }
    } else {
        tmpl.coarse_samples.clear();
    }

    if (tmpl.samples.size() < 20) return false;

    double inv_n = 1.0 / static_cast<double>(tmpl.samples.size());
    tmpl.mean_b = static_cast<float>(sum_b * inv_n);
    tmpl.mean_g = static_cast<float>(sum_g * inv_n);
    tmpl.mean_r = static_cast<float>(sum_r * inv_n);

    double norm_sq = 0.0;
    for (const auto& s : tmpl.samples) {
        double db = s.b - tmpl.mean_b;
        double dg = s.g - tmpl.mean_g;
        double dr = s.r - tmpl.mean_r;
        norm_sq += db * db + dg * dg + dr * dr;
    }
    if (norm_sq < 1.0) return false;
    tmpl.inv_norm = static_cast<float>(1.0 / std::sqrt(norm_sq));

    // Precompute luminance gradient samples (central differences) for shape/edge matching
    float lum_grid[kPatchSize * kPatchSize]{};
    uint8_t alpha_grid[kPatchSize * kPatchSize]{};
    for (int y = 0; y < kPatchSize; ++y) {
        const uint8_t* row = base + y * stride;
        for (int x = 0; x < kPatchSize; ++x) {
            const uint8_t* px = row + x * 4;
            float a = px[3] / 255.0f;
            lum_grid[y * kPatchSize + x] = (0.114f * px[0] + 0.587f * px[1] + 0.299f * px[2]) * a;
            alpha_grid[y * kPatchSize + x] = px[3];
        }
    }
    double g_norm_sq = 0.0;
    for (int y = 2; y < kPatchSize - 2; ++y) {
        for (int x = 2; x < kPatchSize - 2; ++x) {
            if (!is_active_mask_pixel(x, y)) continue;
            if (alpha_grid[y * kPatchSize + x] < 96) continue;
            float gx = lum_grid[y * kPatchSize + (x + 1)] - lum_grid[y * kPatchSize + (x - 1)];
            float gy = lum_grid[(y + 1) * kPatchSize + x] - lum_grid[(y - 1) * kPatchSize + x];
            if (gx * gx + gy * gy < 16.0f) continue;
            tmpl.grad_samples.push_back({static_cast<uint16_t>(y * kPatchSize + x), gx, gy});
            g_norm_sq += static_cast<double>(gx * gx + gy * gy);
        }
    }
    if (tmpl.grad_samples.size() >= 12 && g_norm_sq >= 1.0) {
        tmpl.grad_inv_norm = static_cast<float>(1.0 / std::sqrt(g_norm_sq));
    } else {
        tmpl.grad_samples.clear();
    }

    templates_.push_back(std::move(tmpl));
    return true;
}

bool TemplateMatcher::load_pack_bytes(const uint8_t* data, size_t size,
                                      std::unordered_set<std::string>& loaded_keys) {
    if (!data || size < 12 || memcmp(data, "POE2ICN1", 8) != 0) return false;
    uint32_t count = 0;
    memcpy(&count, data + 8, 4);
    size_t pos = 12;

    auto read_str = [&](std::string& out) -> bool {
        if (pos + 2 > size) return false;
        uint16_t len = 0;
        memcpy(&len, data + pos, 2);
        pos += 2;
        if (pos + len > size) return false;
        out.assign(reinterpret_cast<const char*>(data + pos), len);
        pos += len;
        return true;
    };

    for (uint32_t i = 0; i < count; ++i) {
        std::string cat, id, name;
        if (!read_str(cat) || !read_str(id) || !read_str(name)) break;
        if (pos + 4096 > size) break;
        const uint8_t* bgra = data + pos;
        pos += 4096;

        std::string key = cat + "/" + id;
        if (loaded_keys.insert(key).second) {
            build_template_from_bgra32(bgra, kPatchSize * 4, cat, id, name);
        }
    }
    return !templates_.empty();
}

bool TemplateMatcher::load_png_template(const std::wstring& png_path,
                                        const std::string& category,
                                        const std::string& id,
                                        const std::string& name) {
    Gdiplus::Bitmap src(png_path.c_str());
    if (src.GetLastStatus() != Gdiplus::Ok || src.GetWidth() == 0 || src.GetHeight() == 0) {
        return false;
    }

    Gdiplus::Bitmap scaled(kPatchSize, kPatchSize, PixelFormat32bppARGB);
    {
        Gdiplus::Graphics g(&scaled);
        g.SetInterpolationMode(Gdiplus::InterpolationModeHighQualityBicubic);
        g.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHalf);
        g.Clear(Gdiplus::Color(0, 0, 0, 0));
        g.DrawImage(&src, 0, 0, kPatchSize, kPatchSize);
    }

    Gdiplus::Rect rect(0, 0, kPatchSize, kPatchSize);
    Gdiplus::BitmapData bd;
    if (scaled.LockBits(&rect, Gdiplus::ImageLockModeRead, PixelFormat32bppARGB, &bd) != Gdiplus::Ok) {
        return false;
    }
    bool ok = build_template_from_bgra32(static_cast<const uint8_t*>(bd.Scan0), bd.Stride, category, id, name);
    scaled.UnlockBits(&bd);
    return ok;
}

std::unordered_set<std::string> TemplateMatcher::existing_keys() const {
    std::unordered_set<std::string> keys;
    keys.reserve(templates_.size());
    for (const auto& t : templates_) {
        keys.insert(t.category + "/" + t.id);
    }
    return keys;
}

bool TemplateMatcher::load_templates(const std::wstring& data_dir, HINSTANCE hInst) {
    templates_.clear();
    std::unordered_set<std::string> loaded_keys;

    // 1. Fast load from embedded icons_pack.bin resource (ID 203)
    bool loaded_pack = false;
    if (hInst) {
        HRSRC hRes = FindResourceW(hInst, MAKEINTRESOURCEW(203), RT_RCDATA);
        if (hRes) {
            HGLOBAL hMem = LoadResource(hInst, hRes);
            if (hMem) {
                const uint8_t* ptr = static_cast<const uint8_t*>(LockResource(hMem));
                DWORD sz = SizeofResource(hInst, hRes);
                loaded_pack = load_pack_bytes(ptr, sz, loaded_keys);
            }
        }
    }

    // 2. Fallback: load assets/icons_pack.bin from disk (e.g. in test_matcher.exe)
    if (!loaded_pack) {
        std::wstring pack_path = data_dir + L"\\assets\\icons_pack.bin";
        std::ifstream pin(pack_path.c_str(), std::ios::binary | std::ios::ate);
        if (pin.is_open()) {
            auto sz = pin.tellg();
            if (sz > 12) {
                std::vector<uint8_t> buf(static_cast<size_t>(sz));
                pin.seekg(0);
                pin.read(reinterpret_cast<char*>(buf.data()), sz);
                loaded_pack = load_pack_bytes(buf.data(), buf.size(), loaded_keys);
            }
        }
    }

    // 3. Overlay any OTA delta icons from data_dir/icons/manifest.tsv
    std::wstring manifest_path = data_dir + L"\\icons\\manifest.tsv";
    std::ifstream in(manifest_path.c_str());
    if (in.is_open()) {
        std::string line;
        while (std::getline(in, line)) {
            if (line.empty()) continue;
            if (!line.empty() && line.back() == '\r') line.pop_back();

            std::stringstream ss(line);
            std::string cat, id, name, rel_path;
            if (!std::getline(ss, cat, '\t')) continue;
            if (!std::getline(ss, id, '\t')) continue;
            if (!std::getline(ss, name, '\t')) continue;
            if (!std::getline(ss, rel_path, '\t')) continue;

            std::string key = cat + "/" + id;
            if (loaded_keys.count(key) > 0) continue;

            std::wstring wrel = utf8_to_wide(rel_path);
            for (wchar_t& ch : wrel) {
                if (ch == L'/') ch = L'\\';
            }
            std::wstring full_path = data_dir + L"\\" + wrel;
            if (load_png_template(full_path, cat, id, name)) {
                loaded_keys.insert(key);
            }
        }
    }

    // 4. Load any custom user-captured icons from data_dir/icons/Custom/*.png
    std::wstring custom_glob = data_dir + L"\\icons\\Custom\\*.png";
    WIN32_FIND_DATAW fd{};
    HANDLE hFind = FindFirstFileW(custom_glob.c_str(), &fd);
    if (hFind != INVALID_HANDLE_VALUE) {
        do {
            if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
            std::wstring fname = fd.cFileName;
            std::wstring full_path = data_dir + L"\\icons\\Custom\\" + fname;
            std::string id = wide_to_utf8(fname);
            std::string key = "Custom/" + id;
            if (loaded_keys.insert(key).second) {
                load_png_template(full_path, "Custom", id, id);
            }
        } while (FindNextFileW(hFind, &fd));
        FindClose(hFind);
    }

    return !templates_.empty();
}

std::vector<CellMatch> TemplateMatcher::match_inventory(const uint8_t* bgra, int width, int height,
                                                      const AppConfig& cfg,
                                                      std::vector<CellDebugInfo>* out_debug,
                                                      CellCache* cache) const {
    std::vector<CellMatch> matches;
    if (out_debug) out_debug->clear();
    if (!bgra || width <= 0 || height <= 0 || templates_.empty()) {
        return matches;
    }

    const int cols = cfg.cols;
    const int rows = cfg.rows;
    const int active_cols = std::max(0, cols - cfg.protected_cols_right);
    const float cell_w = static_cast<float>(width) / cols;
    const float cell_h = static_cast<float>(height) / rows;

    if (cache && (cache->cols != cols || cache->rows != rows)) {
        cache->cols = cols;
        cache->rows = rows;
        cache->entries.assign(static_cast<size_t>(cols * rows), CellCacheEntry{});
    }

    std::vector<size_t> active_indices;
    active_indices.reserve(templates_.size());
    for (size_t i = 0; i < templates_.size(); ++i) {
        const auto& t = templates_[i];
        if (cfg.exclude_ids.count(t.id) > 0) continue;
        auto it = cfg.categories.find(t.category);
        if (it == cfg.categories.end() || !it->second.enabled) continue;
        active_indices.push_back(i);
    }
    if (active_indices.empty()) {
        return matches;
    }

    uint8_t patch32[kPatchSize * kPatchSize * 4];
    uint8_t patch8[kCoarseSize * kCoarseSize * 3];
    struct Cand {
        size_t idx;
        float score;
    };
    std::vector<Cand> coarse_cands;
    std::vector<Cand> fine_cands;
    coarse_cands.reserve(active_indices.size());
    fine_cands.reserve(24);

    for (int r = 0; r < rows; ++r) {
        float ry0 = r * cell_h;
        float ry1 = (r + 1) * cell_h;

        for (int c = 0; c < active_cols; ++c) {
            float rx0 = c * cell_w;
            float rx1 = (c + 1) * cell_w;

            resample_cell_bgra(bgra, width, height, rx0, ry0, rx1, ry1, patch32);
            build_coarse_8x8_rgb(patch32, patch8);

            size_t cell_idx = static_cast<size_t>(r * cols + c);
            if (cache && is_cell_cache_hit(cache->entries[cell_idx], patch8)) {
                const auto& ce = cache->entries[cell_idx];
                if (out_debug) out_debug->push_back(ce.dbg);
                if (ce.has_match) matches.push_back(ce.match);
                continue;
            }

            float mean_lum = 0.0f, stddev = 0.0f;
            compute_patch_stats(patch32, mean_lum, stddev);
            float min_border_lum = compute_cell_min_border_lum(bgra, width, height, rx0, ry0, rx1, ry1);
            bool uncovered_empty = (stddev < 8.0f) && (mean_lum >= 1.8f && mean_lum <= 20.0f) &&
                                   (min_border_lum >= 5.5f);

            if (stddev < cfg.min_cell_stddev) {
                CellDebugInfo dbg;
                dbg.col = c;
                dbg.row = r;
                dbg.is_empty = true;
                dbg.is_uncovered_empty = uncovered_empty;
                dbg.mean_lum = mean_lum;
                dbg.stddev = stddev;
                dbg.min_border_lum = min_border_lum;
                if (out_debug) out_debug->push_back(dbg);
                if (cache) {
                    auto& ce = cache->entries[cell_idx];
                    ce.valid = true;
                    memcpy(ce.patch8, patch8, sizeof(patch8));
                    ce.dbg = std::move(dbg);
                    ce.has_match = false;
                }
                continue;
            }

            // Stage 1: Coarse 8x8 NCC across active templates -> top 24
            coarse_cands.clear();
            for (size_t idx : active_indices) {
                coarse_cands.push_back({idx, compute_coarse_ncc(templates_[idx], patch8)});
            }
            size_t coarse_limit = std::min<size_t>(24, coarse_cands.size());
            std::partial_sort(coarse_cands.begin(), coarse_cands.begin() + coarse_limit, coarse_cands.end(),
                              [](const Cand& a, const Cand& b) { return a.score > b.score; });

            // Stage 2: Fine 32x32 NCC on top 24
            float best_score = -1.0f;
            size_t best_idx = coarse_cands[0].idx;
            int best_ox = 0, best_oy = 0;
            fine_cands.clear();
            for (size_t k = 0; k < coarse_limit; ++k) {
                size_t tidx = coarse_cands[k].idx;
                float s = compute_ncc(templates_[tidx], patch32, 0, 0);
                if (s > best_score) {
                    best_score = s;
                    best_idx = tidx;
                }
                fine_cands.push_back({tidx, s});
            }

            // Stage 3: +-2px shift refinement on top 12 if below 0.85 (improves recall & feeds icon auto-snap)
            if (best_score < 0.85f && !fine_cands.empty()) {
                size_t shift_limit = std::min<size_t>(12, fine_cands.size());
                std::partial_sort(fine_cands.begin(), fine_cands.begin() + shift_limit, fine_cands.end(),
                                  [](const Cand& a, const Cand& b) { return a.score > b.score; });
                for (size_t k = 0; k < shift_limit; ++k) {
                    size_t tidx = fine_cands[k].idx;
                    for (int oy = -2; oy <= 2; ++oy) {
                        for (int ox = -2; ox <= 2; ++ox) {
                            if (ox == 0 && oy == 0) continue;
                            float s = compute_ncc(templates_[tidx], patch32, ox, oy);
                            if (s > best_score) {
                                best_score = s;
                                best_idx = tidx;
                                best_ox = ox;
                                best_oy = oy;
                            }
                        }
                    }
                }
            }

            bool matched = (best_score >= cfg.match_threshold);
            const auto& t = templates_[best_idx];
            auto cat_it = cfg.categories.find(t.category);
            uint32_t color = (cat_it != cfg.categories.end()) ? cat_it->second.argb_color : t.argb_color;

            CellDebugInfo dbg;
            dbg.col = c;
            dbg.row = r;
            dbg.is_empty = false;
            dbg.is_uncovered_empty = false;
            dbg.matched = matched;
            dbg.mean_lum = mean_lum;
            dbg.stddev = stddev;
            dbg.min_border_lum = min_border_lum;
            dbg.best_score = best_score;
            dbg.best_id = t.id;
            dbg.best_name = t.name;
            dbg.best_category = t.category;
            dbg.argb_color = color;
            if (out_debug) out_debug->push_back(dbg);

            CellMatch m;
            if (matched) {
                m.col = c;
                m.row = r;
                m.best_ox = best_ox;
                m.best_oy = best_oy;
                m.category = t.category;
                m.id = t.id;
                m.name = t.name;
                m.score = best_score;
                m.argb_color = color;
                matches.push_back(m);
            }

            if (cache) {
                auto& ce = cache->entries[cell_idx];
                ce.valid = true;
                memcpy(ce.patch8, patch8, sizeof(patch8));
                ce.dbg = std::move(dbg);
                ce.has_match = matched;
                if (matched) ce.match = m;
            }
        }
    }

    return matches;
}

bool capture_custom_icon_at_cursor(const std::wstring& root_dir,
                                   int left, int top, int right, int bottom,
                                   int cols, int rows,
                                   int cursor_x, int cursor_y,
                                   std::wstring& out_saved_path) {
    if (right <= left || bottom <= top || cols <= 0 || rows <= 0) {
        return false;
    }
    if (cursor_x < left || cursor_x >= right || cursor_y < top || cursor_y >= bottom) {
        return false;
    }

    float cell_w = static_cast<float>(right - left) / cols;
    float cell_h = static_cast<float>(bottom - top) / rows;
    int col = std::clamp(static_cast<int>((cursor_x - left) / cell_w), 0, cols - 1);
    int row = std::clamp(static_cast<int>((cursor_y - top) / cell_h), 0, rows - 1);

    int cx0 = static_cast<int>(left + col * cell_w);
    int cy0 = static_cast<int>(top + row * cell_h);
    int cx1 = static_cast<int>(left + (col + 1) * cell_w);
    int cy1 = static_cast<int>(top + (row + 1) * cell_h);

    std::vector<uint8_t> bgra;
    int w = 0, h = 0;
    if (!capture_screen_bgra(cx0, cy0, cx1, cy1, bgra, w, h)) {
        return false;
    }

    std::wstring custom_dir = root_dir + L"\\icons\\Custom";
    CreateDirectoryW(custom_dir.c_str(), nullptr);

    wchar_t fname[64];
    swprintf(fname, 64, L"custom_%llu.png", static_cast<unsigned long long>(std::time(nullptr)));
    out_saved_path = custom_dir + L"\\" + fname;

    Gdiplus::Bitmap src(w, h, w * 4, PixelFormat32bppRGB, bgra.data());
    Gdiplus::Bitmap dst(TemplateMatcher::kPatchSize, TemplateMatcher::kPatchSize, PixelFormat32bppARGB);
    {
        Gdiplus::Graphics g(&dst);
        g.SetInterpolationMode(Gdiplus::InterpolationModeHighQualityBicubic);
        g.DrawImage(&src, 0, 0, TemplateMatcher::kPatchSize, TemplateMatcher::kPatchSize);
    }

    CLSID png_clsid{};
    if (get_png_encoder_clsid(&png_clsid) < 0) {
        return false;
    }
    return dst.Save(out_saved_path.c_str(), &png_clsid, nullptr) == Gdiplus::Ok;
}
