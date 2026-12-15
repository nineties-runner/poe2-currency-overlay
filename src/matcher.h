#pragma once

#include "config.h"
#include "detector.h"

#include <windows.h>
#include <cstdint>
#include <string>
#include <unordered_set>
#include <vector>

struct TemplateSample {
    uint16_t idx;
    float b;
    float g;
    float r;
};

struct GradSample {
    uint16_t idx;
    float gx;
    float gy;
};

struct IconTemplate {
    std::string category;
    std::string id;
    std::string name;
    uint32_t argb_color = 0xFFFFD700;

    std::vector<TemplateSample> samples;
    float mean_b = 0.0f;
    float mean_g = 0.0f;
    float mean_r = 0.0f;
    float inv_norm = 0.0f;

    std::vector<GradSample> grad_samples;
    float grad_inv_norm = 0.0f;

    std::vector<TemplateSample> coarse_samples;
    float coarse_mean_b = 0.0f;
    float coarse_mean_g = 0.0f;
    float coarse_mean_r = 0.0f;
    float coarse_inv_norm = 0.0f;
};

struct CellMatch {
    int col = 0;
    int row = 0;
    int best_ox = 0;
    int best_oy = 0;
    std::string category;
    std::string id;
    std::string name;
    float score = 0.0f;
    uint32_t argb_color = 0xFFFFD700;
};

struct CellDebugInfo {
    int col = 0;
    int row = 0;
    bool is_empty = true;
    bool is_uncovered_empty = false;
    bool matched = false;
    float mean_lum = 0.0f;
    float stddev = 0.0f;
    float min_border_lum = 0.0f;
    float best_score = 0.0f;
    std::string best_id;
    std::string best_name;
    std::string best_category;
    uint32_t argb_color = 0;
};

struct CellCacheEntry {
    bool valid = false;
    uint8_t patch8[8 * 8 * 3]{};
    CellDebugInfo dbg;
    bool has_match = false;
    CellMatch match;
};

struct CellCache {
    int cols = 0;
    int rows = 0;
    std::vector<CellCacheEntry> entries;

    void clear() {
        cols = 0;
        rows = 0;
        entries.clear();
    }
};

class TemplateMatcher {
public:
    static constexpr int kPatchSize = 32;
    static constexpr int kCoarseSize = 8;

    bool load_templates(const std::wstring& data_dir, HINSTANCE hInst = nullptr);
    size_t template_count() const { return templates_.size(); }
    std::unordered_set<std::string> existing_keys() const;

    std::vector<CellMatch> match_inventory(const uint8_t* bgra, int width, int height,
                                           const AppConfig& cfg,
                                           std::vector<CellDebugInfo>* out_debug = nullptr,
                                           CellCache* cache = nullptr) const;

private:
    bool build_template_from_bgra32(const uint8_t* bgra32, int stride,
                                    const std::string& category,
                                    const std::string& id,
                                    const std::string& name);
    bool load_pack_bytes(const uint8_t* data, size_t size, std::unordered_set<std::string>& loaded_keys);
    bool load_png_template(const std::wstring& png_path,
                           const std::string& category,
                           const std::string& id,
                           const std::string& name);

    std::vector<IconTemplate> templates_;
};

// Captures the inventory cell under (cursor_x, cursor_y) as a 32x32 PNG into icons/Custom/.
bool capture_custom_icon_at_cursor(const std::wstring& root_dir,
                                   int inv_left, int inv_top, int inv_right, int inv_bottom,
                                   int cols, int rows,
                                   int cursor_x, int cursor_y,
                                   std::wstring& out_saved_path);
