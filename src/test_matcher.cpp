#include "config.h"
#include "matcher.h"
#include "updater.h"

#include <windows.h>
#include <gdiplus.h>

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

namespace {

std::wstring utf8_to_wide(const std::string& s) {
    if (s.empty()) return L"";
    int len = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), nullptr, 0);
    std::wstring out(len, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), &out[0], len);
    return out;
}

void composite_icon(std::vector<uint8_t>& bgra, int img_w,
                    int cell_x, int cell_y, int cell_w, int cell_h,
                    const std::wstring& png_path,
                    bool add_stack_digits,
                    float brightness_scale) {
    Gdiplus::Bitmap src(png_path.c_str());
    if (src.GetLastStatus() != Gdiplus::Ok) return;

    Gdiplus::Bitmap scaled(cell_w, cell_h, PixelFormat32bppARGB);
    {
        Gdiplus::Graphics g(&scaled);
        g.SetInterpolationMode(Gdiplus::InterpolationModeHighQualityBicubic);
        g.Clear(Gdiplus::Color(0, 0, 0, 0));
        g.DrawImage(&src, 0, 0, cell_w, cell_h);
    }

    Gdiplus::Rect rect(0, 0, cell_w, cell_h);
    Gdiplus::BitmapData bd;
    if (scaled.LockBits(&rect, Gdiplus::ImageLockModeRead, PixelFormat32bppARGB, &bd) != Gdiplus::Ok) {
        return;
    }

    const uint8_t* base = static_cast<const uint8_t*>(bd.Scan0);
    for (int y = 0; y < cell_h; ++y) {
        const uint8_t* srow = base + y * bd.Stride;
        for (int x = 0; x < cell_w; ++x) {
            const uint8_t* sp = srow + x * 4;
            float a = sp[3] / 255.0f;
            if (a <= 0.01f) continue;

            uint8_t* dp = bgra.data() + ((cell_y + y) * img_w + (cell_x + x)) * 4;
            for (int c = 0; c < 3; ++c) {
                float fg = std::clamp(sp[c] * brightness_scale, 0.0f, 255.0f);
                float blended = fg * a + dp[c] * (1.0f - a);
                dp[c] = static_cast<uint8_t>(std::clamp(blended, 0.0f, 255.0f));
            }
        }
    }
    scaled.UnlockBits(&bd);

    if (add_stack_digits) {
        // Simulate bright white stack count digits in top-left corner
        for (int y = 3; y < 14; ++y) {
            for (int x = 3; x < 18; ++x) {
                if ((x + y) % 2 == 0) {
                    uint8_t* dp = bgra.data() + ((cell_y + y) * img_w + (cell_x + x)) * 4;
                    dp[0] = 245;
                    dp[1] = 245;
                    dp[2] = 245;
                }
            }
        }
    }
}

}  // namespace

int main() {
    Gdiplus::GdiplusStartupInput gdiplusStartupInput;
    ULONG_PTR gdiplusToken = 0;
    if (Gdiplus::GdiplusStartup(&gdiplusToken, &gdiplusStartupInput, nullptr) != Gdiplus::Ok) {
        std::cerr << "Failed to initialize GDI+\n";
        return 1;
    }

    std::wstring root = L".";
    AppConfig cfg = load_config(L"config.ini");
    TemplateMatcher matcher;
    auto tl0 = std::chrono::steady_clock::now();
    if (!matcher.load_templates(root)) {
        std::cerr << "Failed to load templates from assets/icons_pack.bin / icons/manifest.tsv\n";
        Gdiplus::GdiplusShutdown(gdiplusToken);
        return 1;
    }
    auto tl1 = std::chrono::steady_clock::now();
    double load_ms = std::chrono::duration<double, std::milli>(tl1 - tl0).count();

    std::cout << "Loaded templates: " << matcher.template_count()
              << " in " << load_ms << " ms\n";
    if (matcher.template_count() < 580) {
        std::cerr << "Expected >= 580 templates, got " << matcher.template_count() << "\n";
        Gdiplus::GdiplusShutdown(gdiplusToken);
        return 1;
    }

    // Collect first 10 Currency items from manifest.tsv
    struct TestItem {
        std::string id;
        std::wstring path;
        int col;
        int row;
    };
    std::vector<TestItem> test_items;
    {
        std::ifstream in("icons/manifest.tsv");
        std::string line;
        int idx = 0;
        while (std::getline(in, line) && test_items.size() < 10) {
            if (!line.empty() && line.back() == '\r') line.pop_back();
            std::stringstream ss(line);
            std::string cat, id, name, rel_path;
            std::getline(ss, cat, '\t');
            std::getline(ss, id, '\t');
            std::getline(ss, name, '\t');
            std::getline(ss, rel_path, '\t');
            if (cat == "Currency") {
                int col = (idx * 2) % 12;
                int row = (idx * 2) / 12;
                test_items.push_back({id, utf8_to_wide(rel_path), col, row});
                ++idx;
            }
        }
    }

    if (test_items.size() < 10) {
        std::cerr << "Expected at least 10 Currency items in manifest.tsv\n";
        Gdiplus::GdiplusShutdown(gdiplusToken);
        return 1;
    }

    constexpr int kCols = 12;
    constexpr int kRows = 5;
    constexpr int kCellW = 50;
    constexpr int kCellH = 50;
    constexpr int kImgW = kCols * kCellW;
    constexpr int kImgH = kRows * kCellH;

    std::vector<uint8_t> bgra(kImgW * kImgH * 4, 0);
    for (int y = 0; y < kImgH; ++y) {
        for (int x = 0; x < kImgW; ++x) {
            uint8_t* p = bgra.data() + (y * kImgW + x) * 4;
            bool border = (x % kCellW == 0) || (y % kCellH == 0);
            p[0] = border ? 38 : 15;
            p[1] = border ? 36 : 16;
            p[2] = border ? 35 : 18;
            p[3] = 255;
        }
    }

    for (size_t i = 0; i < test_items.size(); ++i) {
        const auto& ti = test_items[i];
        bool stack = (i % 2 == 0);
        float bright = (i % 3 == 0) ? 1.10f : ((i % 3 == 1) ? 0.90f : 1.0f);
        composite_icon(bgra, kImgW, ti.col * kCellW, ti.row * kCellH, kCellW, kCellH,
                       ti.path, stack, bright);
    }

    // Add 2 distractor non-matching cells (solid/gradient blocks)
    for (int d = 0; d < 2; ++d) {
        int dc = 10 + d;
        int dr = 4;
        for (int y = 6; y < kCellH - 6; ++y) {
            for (int x = 6; x < kCellW - 6; ++x) {
                uint8_t* p = bgra.data() + ((dr * kCellH + y) * kImgW + (dc * kCellW + x)) * 4;
                p[0] = static_cast<uint8_t>(40 + x * 2);
                p[1] = static_cast<uint8_t>(40 + y * 2);
                p[2] = static_cast<uint8_t>(80 + d * 40);
            }
        }
    }

    auto t0 = std::chrono::steady_clock::now();
    auto matches = matcher.match_inventory(bgra.data(), kImgW, kImgH, cfg);
    auto t1 = std::chrono::steady_clock::now();
    double ms = std::chrono::duration<double, std::milli>(t1 - t0).count();

    std::cout << "Matched " << matches.size() << " cells in " << ms << " ms\n";

    int found_expected = 0;
    for (const auto& ti : test_items) {
        bool ok = false;
        for (const auto& m : matches) {
            if (m.col == ti.col && m.row == ti.row && m.category == "Currency") {
                ok = true;
                std::cout << "  [OK] (" << m.col << "," << m.row << ") " << m.id
                          << " score=" << m.score << "\n";
                break;
            }
        }
        if (!ok) {
            std::cerr << "  [MISS] (" << ti.col << "," << ti.row << ") expected " << ti.id << "\n";
        } else {
            ++found_expected;
        }
    }

    bool passed = (found_expected == 10) && (matches.size() == 10) && (ms < 200.0);
    if (!passed) {
        std::cerr << "TEST 1 FAILED: found=" << found_expected << "/10, total_matches="
                  << matches.size() << ", time=" << ms << "ms\n";
        Gdiplus::GdiplusShutdown(gdiplusToken);
        return 1;
    }
    std::cout << "TEST 1 PASSED!\n\n";

    // --- TEST 2: Adaptive 2K (win_h=1440) tight grid auto-detection + matching ---
    constexpr int kCell2K = 70;
    constexpr int kGridW = 12 * kCell2K;
    constexpr int kGridH = 5 * kCell2K;
    constexpr int kRoiW = kGridW + 68;
    constexpr int kRoiH = kGridH + 68;
    constexpr int kGridX0 = 31;
    constexpr int kGridY0 = 37;

    std::vector<uint8_t> roi(kRoiW * kRoiH * 4, 0);
    for (int y = 0; y < kRoiH; ++y) {
        for (int x = 0; x < kRoiW; ++x) {
            uint8_t* p = roi.data() + (y * kRoiW + x) * 4;
            p[0] = 18;
            p[1] = 19;
            p[2] = 22;
            p[3] = 255;
        }
    }

    // Draw 12x5 PoE2-style grid lines
    for (int y = kGridY0; y <= kGridY0 + kGridH; ++y) {
        for (int x = kGridX0; x <= kGridX0 + kGridW; ++x) {
            int lx = x - kGridX0;
            int ly = y - kGridY0;
            bool on_v = (lx % kCell2K == 0) || (lx % kCell2K == 1);
            bool on_h = (ly % kCell2K == 0) || (ly % kCell2K == 1);
            uint8_t* p = roi.data() + (y * kRoiW + x) * 4;
            if (on_v || on_h) {
                p[0] = 48;
                p[1] = 46;
                p[2] = 44;
            } else {
                p[0] = 12;
                p[1] = 13;
                p[2] = 15;
            }
        }
    }

    for (size_t i = 0; i < test_items.size(); ++i) {
        const auto& ti = test_items[i];
        composite_icon(roi, kRoiW, kGridX0 + ti.col * kCell2K, kGridY0 + ti.row * kCell2K,
                       kCell2K, kCell2K, ti.path, (i % 2 == 0), 1.0f);
    }

    auto tg0 = std::chrono::steady_clock::now();
    GridDetectResult gres = detect_inventory_grid_in_roi(roi.data(), kRoiW, kRoiH, 1000, 500, 1440, 4.0f);
    auto tg1 = std::chrono::steady_clock::now();
    double grid_ms = std::chrono::duration<double, std::milli>(tg1 - tg0).count();

    std::cout << "Grid detect: detected=" << gres.detected
              << " rect=[" << gres.left << "," << gres.top << "-" << gres.right << "," << gres.bottom << "]"
              << " cell=" << gres.cell_size << " score=" << gres.score << " time=" << grid_ms << "ms\n";

    if (!gres.detected ||
        std::abs((gres.left - 1000) - kGridX0) > 4 ||
        std::abs((gres.top - 500) - kGridY0) > 4 ||
        std::abs((gres.right - 1000) - (kGridX0 + kGridW)) > 5 ||
        std::abs((gres.bottom - 500) - (kGridY0 + kGridH)) > 5 ||
        grid_ms > 50.0) {
        std::cerr << "TEST 2 FAILED: grid detection out of tolerance\n";
        Gdiplus::GdiplusShutdown(gdiplusToken);
        return 1;
    }

    // Crop detected rect and match
    int cw = gres.right - gres.left;
    int ch = gres.bottom - gres.top;
    int cx0 = gres.left - 1000;
    int cy0 = gres.top - 500;
    std::vector<uint8_t> cropped(cw * ch * 4);
    for (int y = 0; y < ch; ++y) {
        memcpy(cropped.data() + y * cw * 4, roi.data() + ((cy0 + y) * kRoiW + cx0) * 4, cw * 4);
    }
    auto matches2 = matcher.match_inventory(cropped.data(), cw, ch, cfg);
    if (matches2.size() != 10) {
        std::cerr << "TEST 2 FAILED: expected 10 matches on auto-detected grid, got " << matches2.size() << "\n";
        Gdiplus::GdiplusShutdown(gdiplusToken);
        return 1;
    }
    std::cout << "TEST 2 PASSED!\n\n";

    // --- TEST 3: Negative grid test on non-grid noisy ROI ---
    std::vector<uint8_t> noise_roi(kRoiW * kRoiH * 4, 0);
    for (size_t i = 0; i < noise_roi.size(); i += 4) {
        uint8_t v = static_cast<uint8_t>((i * 2654435761u) >> 24);
        noise_roi[i] = v;
        noise_roi[i + 1] = v;
        noise_roi[i + 2] = v;
        noise_roi[i + 3] = 255;
    }
    GridDetectResult neg = detect_inventory_grid_in_roi(noise_roi.data(), kRoiW, kRoiH, 0, 0, 1440, 18.0f);
    std::cout << "Negative noise grid test: detected=" << neg.detected << " score=" << neg.score << "\n";
    if (neg.detected) {
        std::cerr << "TEST 3a FAILED: false positive grid on noise\n";
        Gdiplus::GdiplusShutdown(gdiplusToken);
        return 1;
    }

    // Synthetic 1D horizontal wooden-plank stripes (simulating gameplay floorboards)
    std::vector<uint8_t> planks_roi(kRoiW * kRoiH * 4, 0);
    for (int y = 0; y < kRoiH; ++y) {
        uint8_t v = (y % 24 < 3) ? 70 : 25;
        for (int x = 0; x < kRoiW; ++x) {
            uint8_t* p = planks_roi.data() + (y * kRoiW + x) * 4;
            p[0] = v;
            p[1] = v;
            p[2] = v;
            p[3] = 255;
        }
    }
    GridDetectResult neg_planks = detect_inventory_grid_in_roi(planks_roi.data(), kRoiW, kRoiH, 0, 0, 1440, 18.0f);
    std::cout << "Negative planks grid test: detected=" << neg_planks.detected << " score=" << neg_planks.score << "\n";
    if (neg_planks.detected) {
        std::cerr << "TEST 3b FAILED: false positive grid on 1D planks\n";
        Gdiplus::GdiplusShutdown(gdiplusToken);
        return 1;
    }

    // --- TEST 4: Inventory gold header plaque check ---
    constexpr int kHdrW = 300;
    constexpr int kHdrH = 30;
    std::vector<uint8_t> hdr(kHdrW * kHdrH * 4, 0);
    for (int y = 0; y < kHdrH; ++y) {
        for (int x = 0; x < kHdrW; ++x) {
            uint8_t* p = hdr.data() + (y * kHdrW + x) * 4;
            bool in_gold = (x >= 110 && x <= 190 && y >= 8 && y <= 20);
            p[0] = in_gold ? 118 : 42;  // B
            p[1] = in_gold ? 175 : 46;  // G
            p[2] = in_gold ? 192 : 50;  // R
            p[3] = 255;
        }
    }
    bool hdr_pos = check_inventory_header_bgra(hdr.data(), kHdrW, kHdrH);
    std::vector<uint8_t> hdr_dark(kHdrW * kHdrH * 4, 30);
    bool hdr_neg = check_inventory_header_bgra(hdr_dark.data(), kHdrW, kHdrH);
    std::cout << "Header test: pos=" << hdr_pos << " neg=" << hdr_neg << "\n";
    if (!hdr_pos || hdr_neg) {
        std::cerr << "TEST 4 FAILED: header plaque check\n";
        Gdiplus::GdiplusShutdown(gdiplusToken);
        return 1;
    }

    // --- TEST 5: Updater JSON parser, semver & 0ms dynamic category filtering ---
    {
        const std::string sample_poe =
            R"({"result":[{"id":"Currency","entries":[{"id":"exalted","text":"Exalted Orb","image":"/gen/image/exalted.png"}]}]})";
        JsonValue jpoe;
        if (!parse_json(sample_poe, jpoe) || !jpoe.get("result") ||
            jpoe.get("result")->arr.size() != 1 ||
            !jpoe.get("result")->arr[0].get("id") ||
            jpoe.get("result")->arr[0].get("id")->as_string() != "Currency" ||
            !jpoe.get("result")->arr[0].get("entries") ||
            jpoe.get("result")->arr[0].get("entries")->arr[0].get("id")->as_string() != "exalted") {
            std::cerr << "TEST 5a FAILED: PoE2 trade2 JSON parse\n";
            Gdiplus::GdiplusShutdown(gdiplusToken);
            return 1;
        }

        const std::string sample_gh =
            R"({"tag_name":"v1.2.0","html_url":"https://github.com/test/rel","assets":[{"name":"poe2-currency-overlay.exe","browser_download_url":"https://example.com/app.exe"}]})";
        JsonValue jgh;
        if (!parse_json(sample_gh, jgh) ||
            !jgh.get("tag_name") || jgh.get("tag_name")->as_string() != "v1.2.0" ||
            !jgh.get("assets") ||
            jgh.get("assets")->arr[0].get("name")->as_string() != "poe2-currency-overlay.exe") {
            std::cerr << "TEST 5b FAILED: GitHub release JSON parse\n";
            Gdiplus::GdiplusShutdown(gdiplusToken);
            return 1;
        }

        if (!compare_semver_newer("v1.1.1", "1.1.0") ||
            compare_semver_newer("v1.1.0", "1.1.0") ||
            compare_semver_newer("v1.0.9", "1.1.0")) {
            std::cerr << "TEST 5c FAILED: semver comparison\n";
            Gdiplus::GdiplusShutdown(gdiplusToken);
            return 1;
        }

        AppConfig cfg_no_curr = cfg;
        cfg_no_curr.categories["Currency"].enabled = false;
        auto matches_disabled = matcher.match_inventory(bgra.data(), kImgW, kImgH, cfg_no_curr);
        if (!matches_disabled.empty()) {
            std::cerr << "TEST 5d FAILED: expected 0 matches with Currency disabled, got "
                      << matches_disabled.size() << "\n";
            Gdiplus::GdiplusShutdown(gdiplusToken);
            return 1;
        }
        std::cout << "TEST 5 PASSED! (JSON, semver, 0ms category filter)\n\n";
    }

    std::cout << "ALL 5 TESTS PASSED!\n";

    Gdiplus::GdiplusShutdown(gdiplusToken);
    return 0;
}
