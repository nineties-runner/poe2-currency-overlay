#include "updater.h"

#include <windows.h>
#include <winhttp.h>

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <sstream>

namespace {

// --- Minimal RFC-8259 JSON parser ---
class JsonParser {
public:
    explicit JsonParser(const std::string& s) : s_(s) {}

    bool parse(JsonValue& out) {
        skip_ws();
        if (!parse_value(out)) return false;
        skip_ws();
        return pos_ == s_.size();
    }

private:
    void skip_ws() {
        while (pos_ < s_.size() &&
               (s_[pos_] == ' ' || s_[pos_] == '\t' || s_[pos_] == '\r' || s_[pos_] == '\n')) {
            ++pos_;
        }
    }

    bool parse_value(JsonValue& out) {
        skip_ws();
        if (pos_ >= s_.size()) return false;
        char c = s_[pos_];
        if (c == '{') return parse_object(out);
        if (c == '[') return parse_array(out);
        if (c == '"') {
            out.type = JsonValue::String;
            return parse_string(out.str);
        }
        if (c == 't' && s_.compare(pos_, 4, "true") == 0) {
            pos_ += 4;
            out.type = JsonValue::Bool;
            out.b = true;
            return true;
        }
        if (c == 'f' && s_.compare(pos_, 5, "false") == 0) {
            pos_ += 5;
            out.type = JsonValue::Bool;
            out.b = false;
            return true;
        }
        if (c == 'n' && s_.compare(pos_, 4, "null") == 0) {
            pos_ += 4;
            out.type = JsonValue::Null;
            return true;
        }
        if (c == '-' || (c >= '0' && c <= '9')) {
            return parse_number(out);
        }
        return false;
    }

    bool parse_string(std::string& out) {
        if (pos_ >= s_.size() || s_[pos_] != '"') return false;
        ++pos_;
        out.clear();
        while (pos_ < s_.size()) {
            char c = s_[pos_++];
            if (c == '"') return true;
            if (c == '\\') {
                if (pos_ >= s_.size()) return false;
                char e = s_[pos_++];
                switch (e) {
                    case '"': out.push_back('"'); break;
                    case '\\': out.push_back('\\'); break;
                    case '/': out.push_back('/'); break;
                    case 'b': out.push_back('\b'); break;
                    case 'f': out.push_back('\f'); break;
                    case 'n': out.push_back('\n'); break;
                    case 'r': out.push_back('\r'); break;
                    case 't': out.push_back('\t'); break;
                    case 'u': {
                        if (pos_ + 4 > s_.size()) return false;
                        unsigned int cp = 0;
                        for (int i = 0; i < 4; ++i) {
                            char h = s_[pos_++];
                            cp <<= 4;
                            if (h >= '0' && h <= '9') cp |= (h - '0');
                            else if (h >= 'a' && h <= 'f') cp |= (10 + h - 'a');
                            else if (h >= 'A' && h <= 'F') cp |= (10 + h - 'A');
                            else return false;
                        }
                        if (cp < 0x80) {
                            out.push_back(static_cast<char>(cp));
                        } else if (cp < 0x800) {
                            out.push_back(static_cast<char>(0xC0 | (cp >> 6)));
                            out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
                        } else {
                            out.push_back(static_cast<char>(0xE0 | (cp >> 12)));
                            out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
                            out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
                        }
                        break;
                    }
                    default:
                        return false;
                }
            } else {
                out.push_back(c);
            }
        }
        return false;
    }

    bool parse_number(JsonValue& out) {
        size_t start = pos_;
        if (s_[pos_] == '-') ++pos_;
        while (pos_ < s_.size() && s_[pos_] >= '0' && s_[pos_] <= '9') ++pos_;
        if (pos_ < s_.size() && s_[pos_] == '.') {
            ++pos_;
            while (pos_ < s_.size() && s_[pos_] >= '0' && s_[pos_] <= '9') ++pos_;
        }
        if (pos_ < s_.size() && (s_[pos_] == 'e' || s_[pos_] == 'E')) {
            ++pos_;
            if (pos_ < s_.size() && (s_[pos_] == '+' || s_[pos_] == '-')) ++pos_;
            while (pos_ < s_.size() && s_[pos_] >= '0' && s_[pos_] <= '9') ++pos_;
        }
        try {
            out.type = JsonValue::Number;
            out.num = std::stod(s_.substr(start, pos_ - start));
            return true;
        } catch (...) {
            return false;
        }
    }

    bool parse_array(JsonValue& out) {
        ++pos_;
        out.type = JsonValue::Array;
        out.arr.clear();
        skip_ws();
        if (pos_ < s_.size() && s_[pos_] == ']') {
            ++pos_;
            return true;
        }
        while (pos_ < s_.size()) {
            JsonValue elem;
            if (!parse_value(elem)) return false;
            out.arr.push_back(std::move(elem));
            skip_ws();
            if (pos_ >= s_.size()) return false;
            if (s_[pos_] == ']') {
                ++pos_;
                return true;
            }
            if (s_[pos_] != ',') return false;
            ++pos_;
        }
        return false;
    }

    bool parse_object(JsonValue& out) {
        ++pos_;
        out.type = JsonValue::Object;
        out.obj.clear();
        skip_ws();
        if (pos_ < s_.size() && s_[pos_] == '}') {
            ++pos_;
            return true;
        }
        while (pos_ < s_.size()) {
            skip_ws();
            std::string key;
            if (!parse_string(key)) return false;
            skip_ws();
            if (pos_ >= s_.size() || s_[pos_] != ':') return false;
            ++pos_;
            JsonValue val;
            if (!parse_value(val)) return false;
            out.obj[std::move(key)] = std::move(val);
            skip_ws();
            if (pos_ >= s_.size()) return false;
            if (s_[pos_] == '}') {
                ++pos_;
                return true;
            }
            if (s_[pos_] != ',') return false;
            ++pos_;
        }
        return false;
    }

    const std::string& s_;
    size_t pos_ = 0;
};

std::wstring utf8_to_wide_u(const std::string& s) {
    if (s.empty()) return L"";
    int len = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), nullptr, 0);
    if (len <= 0) return L"";
    std::wstring out(len, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), &out[0], len);
    return out;
}

std::string safe_filename_u(const std::string& id) {
    std::string out;
    for (char c : id) {
        if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
            (c >= '0' && c <= '9') || c == '.' || c == '_' || c == '-') {
            out.push_back(c);
        } else {
            out.push_back('_');
        }
    }
    return out.empty() ? "item" : out;
}

bool https_get_url(const std::wstring& full_url,
                   const std::wstring& extra_headers,
                   std::vector<uint8_t>& out_bytes,
                   const std::atomic<bool>& stop_flag,
                   std::string& out_err) {
    URL_COMPONENTSW uc{};
    uc.dwStructSize = sizeof(uc);
    wchar_t host[256]{};
    wchar_t path[2048]{};
    uc.lpszHostName = host;
    uc.dwHostNameLength = 256;
    uc.lpszUrlPath = path;
    uc.dwUrlPathLength = 2048;

    if (!WinHttpCrackUrl(full_url.c_str(), 0, 0, &uc)) {
        out_err = "Invalid URL";
        return false;
    }

    std::wstring ua = L"poe2-currency-overlay/" + utf8_to_wide_u(kAppVersion);
    HINTERNET hSession = WinHttpOpen(ua.c_str(), WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
                                     WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    if (!hSession) {
        out_err = "WinHttpOpen failed";
        return false;
    }
    WinHttpSetTimeouts(hSession, 5000, 5000, 10000, 15000);

    HINTERNET hConnect = WinHttpConnect(hSession, host, uc.nPort, 0);
    if (!hConnect) {
        WinHttpCloseHandle(hSession);
        out_err = "WinHttpConnect failed";
        return false;
    }

    DWORD flags = (uc.nScheme == INTERNET_SCHEME_HTTPS) ? WINHTTP_FLAG_SECURE : 0;
    HINTERNET hReq = WinHttpOpenRequest(hConnect, L"GET", path, nullptr,
                                        WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, flags);
    if (!hReq) {
        WinHttpCloseHandle(hConnect);
        WinHttpCloseHandle(hSession);
        out_err = "WinHttpOpenRequest failed";
        return false;
    }

    BOOL ok = WinHttpSendRequest(hReq,
                                 extra_headers.empty() ? WINHTTP_NO_ADDITIONAL_HEADERS : extra_headers.c_str(),
                                 extra_headers.empty() ? 0 : static_cast<DWORD>(extra_headers.size()),
                                 WINHTTP_NO_REQUEST_DATA, 0, 0, 0);
    if (ok) ok = WinHttpReceiveResponse(hReq, nullptr);

    DWORD status = 0;
    DWORD status_sz = sizeof(status);
    if (ok) {
        WinHttpQueryHeaders(hReq, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                            WINHTTP_HEADER_NAME_BY_INDEX, &status, &status_sz, WINHTTP_NO_HEADER_INDEX);
    }

    if (!ok || status < 200 || status >= 300) {
        out_err = "HTTP " + std::to_string(status);
        WinHttpCloseHandle(hReq);
        WinHttpCloseHandle(hConnect);
        WinHttpCloseHandle(hSession);
        return false;
    }

    out_bytes.clear();
    uint8_t buf[16384];
    DWORD avail = 0;
    while (!stop_flag.load()) {
        if (!WinHttpQueryDataAvailable(hReq, &avail) || avail == 0) break;
        DWORD to_read = std::min<DWORD>(avail, sizeof(buf));
        DWORD read_n = 0;
        if (!WinHttpReadData(hReq, buf, to_read, &read_n) || read_n == 0) break;
        out_bytes.insert(out_bytes.end(), buf, buf + read_n);
    }

    WinHttpCloseHandle(hReq);
    WinHttpCloseHandle(hConnect);
    WinHttpCloseHandle(hSession);
    return !stop_flag.load() && !out_bytes.empty();
}

std::string map_poe2_category(const std::string& api_cat) {
    static const std::unordered_set<std::string> kKnown = {
        "Currency", "Fragments", "Forgemarks", "Verisium", "Runes",
        "Expedition", "Vaal", "Delirium", "Breach", "Ritual",
        "Abyss", "Essences", "UncutGems", "Waystones"
    };
    if (kKnown.count(api_cat) > 0) return api_cat;

    // Ignore non-currency misc/gem/map groups; map any brand-new league currency group to Currency!
    std::string low = api_cat;
    for (char& c : low) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    if (low.find("misc") != std::string::npos || low.find("gem") != std::string::npos ||
        low.find("waystone") != std::string::npos || low.find("map") != std::string::npos) {
        return "";
    }
    return "Currency";
}

void parse_semver(const std::string& s, int& maj, int& min, int& pat) {
    maj = min = pat = 0;
    size_t i = 0;
    while (i < s.size() && (s[i] == 'v' || s[i] == 'V' || s[i] == ' ')) ++i;
    std::sscanf(s.c_str() + i, "%d.%d.%d", &maj, &min, &pat);
}

}  // namespace

bool parse_json(const std::string& text, JsonValue& out) {
    JsonParser p(text);
    return p.parse(out);
}

bool compare_semver_newer(const std::string& remote_tag, const std::string& local_ver) {
    int r1, r2, r3, l1, l2, l3;
    parse_semver(remote_tag, r1, r2, r3);
    parse_semver(local_ver, l1, l2, l3);
    if (r1 != l1) return r1 > l1;
    if (r2 != l2) return r2 > l2;
    return r3 > l3;
}

IconSyncResult sync_icons_from_poe2_api(const std::wstring& data_dir,
                                        const std::unordered_set<std::string>& existing_keys,
                                        const std::atomic<bool>& stop_flag) {
    IconSyncResult res;
    std::vector<uint8_t> body;
    if (!https_get_url(L"https://www.pathofexile.com/api/trade2/data/static", L"", body, stop_flag, res.error)) {
        return res;
    }

    JsonValue root;
    std::string text(reinterpret_cast<const char*>(body.data()), body.size());
    if (!parse_json(text, root)) {
        res.error = "Invalid JSON from PoE2 API";
        return res;
    }

    const JsonValue* groups = root.get("result");
    if (!groups || groups->type != JsonValue::Array) {
        res.error = "Missing result array";
        return res;
    }

    std::wstring icons_root = data_dir + L"\\icons";
    CreateDirectoryW(icons_root.c_str(), nullptr);

    std::unordered_set<std::string> seen_urls;
    std::vector<std::string> new_manifest_lines;
    static const uint8_t kPngSig[8] = {0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A};

    for (const auto& grp : groups->arr) {
        if (stop_flag.load()) break;
        const JsonValue* gid = grp.get("id");
        const JsonValue* entries = grp.get("entries");
        if (!gid || !entries || entries->type != JsonValue::Array) continue;

        std::string cat = map_poe2_category(gid->as_string());
        if (cat.empty()) continue;

        for (const auto& entry : entries->arr) {
            if (stop_flag.load()) break;
            const JsonValue* eid = entry.get("id");
            const JsonValue* etext = entry.get("text");
            const JsonValue* eimg = entry.get("image");
            if (!eid || !eimg) continue;

            std::string item_id = eid->as_string();
            std::string img_path = eimg->as_string();
            std::string name = etext ? etext->as_string(item_id) : item_id;
            if (item_id.empty() || img_path.empty()) continue;
            if (!seen_urls.insert(img_path).second) continue;

            std::string key = cat + "/" + item_id;
            if (existing_keys.count(key) > 0) continue;

            std::string fname = safe_filename_u(item_id) + ".png";
            std::wstring cat_dir = icons_root + L"\\" + utf8_to_wide_u(cat);
            CreateDirectoryW(cat_dir.c_str(), nullptr);
            std::wstring out_file = cat_dir + L"\\" + utf8_to_wide_u(fname);

            std::string url = (img_path.rfind("http", 0) == 0) ? img_path : ("https://web.poecdn.com" + img_path);
            std::vector<uint8_t> png_bytes;
            std::string dl_err;
            if (!https_get_url(utf8_to_wide_u(url), L"", png_bytes, stop_flag, dl_err)) {
                continue;
            }
            if (png_bytes.size() < 32 || std::memcmp(png_bytes.data(), kPngSig, 8) != 0) {
                continue;
            }

            std::ofstream fout(out_file.c_str(), std::ios::binary | std::ios::trunc);
            if (!fout.is_open()) continue;
            fout.write(reinterpret_cast<const char*>(png_bytes.data()), static_cast<std::streamsize>(png_bytes.size()));
            fout.close();

            for (char& c : name) {
                if (c == '\t' || c == '\r' || c == '\n') c = ' ';
            }
            new_manifest_lines.push_back(cat + "\t" + item_id + "\t" + name + "\ticons/" + cat + "/" + fname + "\n");
            ++res.new_icons;
        }
    }

    if (!new_manifest_lines.empty()) {
        std::wstring mpath = icons_root + L"\\manifest.tsv";
        std::ofstream mout(mpath.c_str(), std::ios::app);
        for (const auto& l : new_manifest_lines) {
            mout << l;
        }
    }

    res.ok = !stop_flag.load();
    return res;
}

ReleaseCheckResult check_github_latest_release(const std::atomic<bool>& stop_flag) {
    ReleaseCheckResult res;
    std::vector<uint8_t> body;
    if (!https_get_url(
            L"https://api.github.com/repos/nineties-runner/poe2-currency-overlay/releases/latest",
            L"Accept: application/vnd.github+json\r\n", body, stop_flag, res.error)) {
        return res;
    }

    JsonValue root;
    std::string text(reinterpret_cast<const char*>(body.data()), body.size());
    if (!parse_json(text, root)) {
        res.error = "Invalid GitHub JSON";
        return res;
    }

    const JsonValue* tag = root.get("tag_name");
    if (!tag || tag->type != JsonValue::String) {
        res.error = "Missing tag_name";
        return res;
    }
    res.latest_tag = tag->str;

    const JsonValue* assets = root.get("assets");
    if (assets && assets->type == JsonValue::Array) {
        for (const auto& a : assets->arr) {
            const JsonValue* aname = a.get("name");
            const JsonValue* aurl = a.get("browser_download_url");
            if (aname && aurl && aname->as_string() == "poe2-currency-overlay.exe") {
                res.exe_download_url = aurl->as_string();
                break;
            }
        }
    }

    res.ok = true;
    res.update_available = !res.exe_download_url.empty() && compare_semver_newer(res.latest_tag, kAppVersion);
    return res;
}

bool download_and_apply_exe_update(const std::string& download_url,
                                   const std::atomic<bool>& stop_flag,
                                   std::string& out_err) {
    std::vector<uint8_t> exe_bytes;
    if (!https_get_url(utf8_to_wide_u(download_url), L"", exe_bytes, stop_flag, out_err)) {
        return false;
    }
    if (exe_bytes.size() < 512 * 1024 || exe_bytes[0] != 'M' || exe_bytes[1] != 'Z') {
        out_err = "Downloaded file is not a valid Windows executable";
        return false;
    }

    wchar_t cur_path[MAX_PATH]{};
    if (GetModuleFileNameW(nullptr, cur_path, MAX_PATH) == 0) {
        out_err = "GetModuleFileNameW failed";
        return false;
    }

    std::wstring cur_exe(cur_path);
    std::wstring new_exe = cur_exe + L".new";
    std::wstring old_exe = cur_exe + L".old";

    {
        std::ofstream fout(new_exe.c_str(), std::ios::binary | std::ios::trunc);
        if (!fout.is_open()) {
            out_err = "Failed to write .new executable";
            return false;
        }
        fout.write(reinterpret_cast<const char*>(exe_bytes.data()), static_cast<std::streamsize>(exe_bytes.size()));
    }

    DeleteFileW(old_exe.c_str());
    if (!MoveFileExW(cur_exe.c_str(), old_exe.c_str(), MOVEFILE_REPLACE_EXISTING)) {
        DeleteFileW(new_exe.c_str());
        out_err = "Failed to rename running executable";
        return false;
    }
    if (!MoveFileExW(new_exe.c_str(), cur_exe.c_str(), MOVEFILE_REPLACE_EXISTING)) {
        MoveFileExW(old_exe.c_str(), cur_exe.c_str(), MOVEFILE_REPLACE_EXISTING);
        out_err = "Failed to place new executable";
        return false;
    }

    STARTUPINFOW si{};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi{};
    if (CreateProcessW(cur_exe.c_str(), nullptr, nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, &pi)) {
        CloseHandle(pi.hProcess);
        CloseHandle(pi.hThread);
        return true;
    }

    out_err = "Failed to launch updated executable";
    return false;
}

void cleanup_old_exe_on_startup() {
    wchar_t cur_path[MAX_PATH]{};
    if (GetModuleFileNameW(nullptr, cur_path, MAX_PATH) > 0) {
        std::wstring old_exe = std::wstring(cur_path) + L".old";
        DeleteFileW(old_exe.c_str());
    }
}
