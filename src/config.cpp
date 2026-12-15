#include "config.h"

#include <windows.h>
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <sstream>
#include <vector>

namespace {

std::string trim(const std::string& s) {
    size_t start = 0;
    while (start < s.size() && (s[start] == ' ' || s[start] == '\t' || s[start] == '\r' || s[start] == '\n')) {
        ++start;
    }
    size_t end = s.size();
    while (end > start && (s[end - 1] == ' ' || s[end - 1] == '\t' || s[end - 1] == '\r' || s[end - 1] == '\n')) {
        --end;
    }
    return s.substr(start, end - start);
}

std::string to_lower(std::string s) {
    for (char& c : s) {
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    }
    return s;
}

bool parse_hex_argb(const std::string& val, uint32_t& out) {
    std::string s = trim(val);
    if (s.rfind("0x", 0) == 0 || s.rfind("0X", 0) == 0) {
        s = s.substr(2);
    } else if (!s.empty() && s[0] == '#') {
        s = s.substr(1);
    }
    if (s.empty()) return false;
    try {
        uint32_t parsed = static_cast<uint32_t>(std::stoul(s, nullptr, 16));
        if (s.size() <= 6) {
            parsed |= 0xFF000000u;
        }
        out = parsed;
        return true;
    } catch (...) {
        return false;
    }
}

void parse_exclude_list(const std::string& val, std::unordered_set<std::string>& out) {
    out.clear();
    std::stringstream ss(val);
    std::string item;
    while (std::getline(ss, item, ',')) {
        std::string t = trim(item);
        if (!t.empty()) {
            out.insert(t);
        }
    }
}

const std::vector<std::string>& ordered_categories() {
    static const std::vector<std::string> kCats = {
        "Currency", "Essences", "Delirium", "Breach", "Ritual",
        "Expedition", "Runes", "Abyss", "Fragments", "Vaal",
        "Forgemarks", "Verisium", "Custom", "UncutGems", "Waystones"
    };
    return kCats;
}

}  // namespace

AppConfig default_config() {
    AppConfig cfg;
    cfg.categories["Currency"]   = {true,  0xFFFFD700};
    cfg.categories["Essences"]   = {true,  0xFF00E5FF};
    cfg.categories["Delirium"]   = {true,  0xFFE040FB};
    cfg.categories["Breach"]     = {true,  0xFFB388FF};
    cfg.categories["Ritual"]     = {true,  0xFFFF5252};
    cfg.categories["Expedition"] = {true,  0xFFFFAB40};
    cfg.categories["Runes"]      = {true,  0xFF40C4FF};
    cfg.categories["Abyss"]      = {true,  0xFF76FF03};
    cfg.categories["Fragments"]  = {true,  0xFFFFCA28};
    cfg.categories["Vaal"]       = {true,  0xFFFF6E40};
    cfg.categories["Forgemarks"] = {true,  0xFF64FFDA};
    cfg.categories["Verisium"]   = {true,  0xFF8C9EFF};
    cfg.categories["Custom"]     = {true,  0xFF00FF88};
    cfg.categories["UncutGems"]  = {false, 0xFF80D8FF};
    cfg.categories["Waystones"]  = {false, 0xFFFF80AB};
    return cfg;
}

AppConfig load_config(const std::wstring& path) {
    AppConfig cfg = default_config();

    std::ifstream in(path.c_str());
    if (!in.is_open()) {
        return cfg;
    }

    std::string section;
    std::string line;
    while (std::getline(in, line)) {
        std::string t = trim(line);
        if (t.empty() || t[0] == ';' || t[0] == '#') {
            continue;
        }
        if (t.front() == '[' && t.back() == ']') {
            section = to_lower(trim(t.substr(1, t.size() - 2)));
            continue;
        }
        size_t eq = t.find('=');
        if (eq == std::string::npos) {
            continue;
        }
        std::string key = trim(t.substr(0, eq));
        std::string val = trim(t.substr(eq + 1));
        std::string lkey = to_lower(key);

        try {
            if (section == "grid") {
                if (lkey == "inv_left") cfg.inv_left = std::stoi(val);
                else if (lkey == "inv_top") cfg.inv_top = std::stoi(val);
                else if (lkey == "inv_right") cfg.inv_right = std::stoi(val);
                else if (lkey == "inv_bottom") cfg.inv_bottom = std::stoi(val);
                else if (lkey == "cols") cfg.cols = std::max(1, std::stoi(val));
                else if (lkey == "rows") cfg.rows = std::max(1, std::stoi(val));
                else if (lkey == "always_on") cfg.always_on = (std::stoi(val) != 0);
                else if (lkey == "auto_detect_grid") cfg.auto_detect_grid = (std::stoi(val) != 0);
                else if (lkey == "grid_min_score") cfg.grid_min_score = std::stof(val);
                else if (lkey == "protected_cols_right") cfg.protected_cols_right = std::clamp(std::stoi(val), 0, 11);
            } else if (section == "appearance") {
                if (lkey == "opacity") cfg.opacity = std::clamp(std::stoi(val), 10, 100);
                else if (lkey == "auto_check_updates") cfg.auto_check_updates = (std::stoi(val) != 0);
            } else if (section == "hotkeys") {
                if (lkey == "settings") cfg.hotkey_settings = val;
                else if (lkey == "toggle") cfg.hotkey_toggle = val;
                else if (lkey == "debug") cfg.hotkey_debug = val;
                else if (lkey == "calibrate") cfg.hotkey_calibrate = val;
                else if (lkey == "add_icon") cfg.hotkey_add_icon = val;
                else if (lkey == "freeze") cfg.hotkey_freeze = val;
            } else if (section == "debug") {
                if (lkey == "debug_mode") cfg.debug_mode = (std::stoi(val) != 0);
            } else if (section == "matcher") {
                if (lkey == "match_threshold") cfg.match_threshold = std::clamp(std::stof(val), 0.30f, 0.98f);
                else if (lkey == "min_cell_stddev") cfg.min_cell_stddev = std::stof(val);
                else if (lkey == "refresh_ms") cfg.refresh_ms = std::max(50, std::stoi(val));
                else if (lkey == "idle_refresh_ms") cfg.idle_refresh_ms = std::max(100, std::stoi(val));
                else if (lkey == "window_title") cfg.window_title = val;
                else if (lkey == "exclude_ids") parse_exclude_list(val, cfg.exclude_ids);
            } else if (section == "categories") {
                cfg.categories[key].enabled = (std::stoi(val) != 0);
            } else if (section == "colors") {
                uint32_t argb = 0;
                if (parse_hex_argb(val, argb)) {
                    cfg.categories[key].argb_color = argb;
                }
            }
        } catch (...) {
            // Ignore malformed numeric values
        }
    }

    return cfg;
}

bool save_full_config(const std::wstring& path, const AppConfig& cfg) {
    std::ofstream out(path.c_str(), std::ios::trunc);
    if (!out.is_open()) return false;

    out << "[Grid]\n";
    out << "; 1 = automatically highlight whenever Inventory / Guild Stash is open\n";
    out << "always_on=" << (cfg.always_on ? 1 : 0) << "\n";
    out << "; 1 = adaptive 12x5 inventory grid auto-detection, 0 = manual coordinates below\n";
    out << "auto_detect_grid=" << (cfg.auto_detect_grid ? 1 : 0) << "\n";
    out << "grid_min_score=" << cfg.grid_min_score << "\n";
    out << "inv_left=" << cfg.inv_left << "\n";
    out << "inv_top=" << cfg.inv_top << "\n";
    out << "inv_right=" << cfg.inv_right << "\n";
    out << "inv_bottom=" << cfg.inv_bottom << "\n";
    out << "cols=" << cfg.cols << "\n";
    out << "rows=" << cfg.rows << "\n";
    out << "; Number of rightmost inventory columns to ignore\n";
    out << "protected_cols_right=" << cfg.protected_cols_right << "\n\n";

    out << "[Appearance]\n";
    out << "; Overlay highlight opacity (10 - 100)\n";
    out << "opacity=" << std::clamp(cfg.opacity, 10, 100) << "\n";
    out << "auto_check_updates=" << (cfg.auto_check_updates ? 1 : 0) << "\n\n";

    out << "[Hotkeys]\n";
    out << "; Format: Ctrl+Shift+O, F6, Alt+D, or none to disable\n";
    out << "settings=" << cfg.hotkey_settings << "\n";
    out << "toggle=" << cfg.hotkey_toggle << "\n";
    out << "debug=" << cfg.hotkey_debug << "\n";
    out << "calibrate=" << cfg.hotkey_calibrate << "\n";
    out << "add_icon=" << cfg.hotkey_add_icon << "\n";
    out << "freeze=" << cfg.hotkey_freeze << "\n\n";

    out << "[Matcher]\n";
    out << "match_threshold=" << cfg.match_threshold << "\n";
    out << "min_cell_stddev=" << cfg.min_cell_stddev << "\n";
    out << "refresh_ms=" << cfg.refresh_ms << "\n";
    out << "idle_refresh_ms=" << cfg.idle_refresh_ms << "\n";
    out << "window_title=" << cfg.window_title << "\n";
    out << "exclude_ids=";
    bool first = true;
    for (const auto& id : cfg.exclude_ids) {
        if (!first) out << ",";
        out << id;
        first = false;
    }
    out << "\n\n";

    out << "[Debug]\n";
    out << "debug_mode=" << (cfg.debug_mode ? 1 : 0) << "\n\n";

    out << "[Categories]\n";
    for (const auto& cat : ordered_categories()) {
        auto it = cfg.categories.find(cat);
        bool en = (it != cfg.categories.end()) ? it->second.enabled : false;
        out << cat << "=" << (en ? 1 : 0) << "\n";
    }
    out << "\n[Colors]\n";
    for (const auto& cat : ordered_categories()) {
        auto it = cfg.categories.find(cat);
        uint32_t col = (it != cfg.categories.end()) ? it->second.argb_color : 0xFFFFD700u;
        char hex[16];
        std::snprintf(hex, sizeof(hex), "0x%08X", col);
        out << cat << "=" << hex << "\n";
    }
    return true;
}

bool save_grid_rect(const std::wstring& path, int left, int top, int right, int bottom) {
    AppConfig cfg = load_config(path);
    cfg.inv_left = left;
    cfg.inv_top = top;
    cfg.inv_right = right;
    cfg.inv_bottom = bottom;
    return save_full_config(path, cfg);
}

bool save_auto_detect_flag(const std::wstring& path, bool enabled) {
    AppConfig cfg = load_config(path);
    cfg.auto_detect_grid = enabled;
    return save_full_config(path, cfg);
}

void resolve_inventory_rect(const AppConfig& cfg, int win_x, int win_y, int win_w, int win_h,
                            int& out_left, int& out_top, int& out_right, int& out_bottom) {
    if (cfg.inv_right > cfg.inv_left && cfg.inv_bottom > cfg.inv_top) {
        out_left = cfg.inv_left;
        out_top = cfg.inv_top;
        out_right = cfg.inv_right;
        out_bottom = cfg.inv_bottom;
        return;
    }

    out_right  = win_x + win_w - static_cast<int>(std::lround(0.0160f * win_h));
    out_left   = win_x + win_w - static_cast<int>(std::lround(0.6025f * win_h));
    out_top    = win_y + static_cast<int>(std::lround(0.5458f * win_h));
    out_bottom = win_y + static_cast<int>(std::lround(0.7883f * win_h));
}

bool parse_hotkey(const std::string& spec, unsigned int& out_mods, unsigned int& out_vk) {
    out_mods = 0;
    out_vk = 0;
    std::string s = to_lower(trim(spec));
    if (s.empty() || s == "none" || s == "off" || s == "disabled") {
        return false;
    }

    std::stringstream ss(s);
    std::string tok;
    while (std::getline(ss, tok, '+')) {
        std::string t = trim(tok);
        if (t.empty()) continue;
        if (t == "ctrl" || t == "control") {
            out_mods |= MOD_CONTROL;
        } else if (t == "alt") {
            out_mods |= MOD_ALT;
        } else if (t == "shift") {
            out_mods |= MOD_SHIFT;
        } else if (t == "win") {
            out_mods |= MOD_WIN;
        } else if (t.size() == 1 && t[0] >= 'a' && t[0] <= 'z') {
            out_vk = static_cast<unsigned int>('A' + (t[0] - 'a'));
        } else if (t.size() == 1 && t[0] >= '0' && t[0] <= '9') {
            out_vk = static_cast<unsigned int>(t[0]);
        } else if (t.size() >= 2 && t[0] == 'f') {
            try {
                int fnum = std::stoi(t.substr(1));
                if (fnum >= 1 && fnum <= 12) {
                    out_vk = static_cast<unsigned int>(VK_F1 + (fnum - 1));
                }
            } catch (...) {}
        } else if (t == "insert" || t == "ins") {
            out_vk = VK_INSERT;
        } else if (t == "home") {
            out_vk = VK_HOME;
        } else if (t == "end") {
            out_vk = VK_END;
        } else if (t == "pgup" || t == "pageup") {
            out_vk = VK_PRIOR;
        } else if (t == "pgdn" || t == "pagedown") {
            out_vk = VK_NEXT;
        }
    }

    return out_vk != 0;
}
