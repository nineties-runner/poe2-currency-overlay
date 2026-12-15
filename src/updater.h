#pragma once

#include <atomic>
#include <cstdint>
#include <map>
#include <string>
#include <unordered_set>
#include <vector>

inline constexpr const char* kAppVersion = "1.1.0";

struct JsonValue {
    enum Type { Null, Bool, Number, String, Array, Object } type = Null;
    bool b = false;
    double num = 0.0;
    std::string str;
    std::vector<JsonValue> arr;
    std::map<std::string, JsonValue> obj;

    const JsonValue* get(const std::string& key) const {
        if (type != Object) return nullptr;
        auto it = obj.find(key);
        return (it != obj.end()) ? &it->second : nullptr;
    }
    std::string as_string(const std::string& def = "") const {
        return (type == String) ? str : def;
    }
};

bool parse_json(const std::string& text, JsonValue& out);
bool compare_semver_newer(const std::string& remote_tag, const std::string& local_ver);

struct IconSyncResult {
    bool ok = false;
    int new_icons = 0;
    std::string error;
};

struct ReleaseCheckResult {
    bool ok = false;
    bool update_available = false;
    std::string latest_tag;
    std::string exe_download_url;
    std::string error;
};

// Syncs new PoE2 currency/stackable icons & manifest directly from GGG's official trade2 static API
// into data_dir/icons/ without touching existing embedded or cached icons.
IconSyncResult sync_icons_from_poe2_api(const std::wstring& data_dir,
                                        const std::unordered_set<std::string>& existing_keys,
                                        const std::atomic<bool>& stop_flag);

// Checks GitHub Releases API for a newer standalone poe2-currency-overlay.exe release.
ReleaseCheckResult check_github_latest_release(const std::atomic<bool>& stop_flag);

// Downloads new exe, renames running exe to .old, launches new exe, and returns true on success.
bool download_and_apply_exe_update(const std::string& download_url,
                                   const std::atomic<bool>& stop_flag,
                                   std::string& out_err);

// Deletes leftover <current_exe>.old from a previous self-update.
void cleanup_old_exe_on_startup();
