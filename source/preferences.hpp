#pragma once
#include <string>
#include <string_view>
#include <vector>
#include "json.hpp"
#include "model.hpp"

namespace star {

struct RegionSettings {
    const char *allowedRegions;
    const char *allowedLocales;
    const char *loginAddress;
    const char *loginRegion;
    const char *tassadarHost;
};

// Matches real Battle.net client config structure (0=CN, 1=AS/KR, 2=US, 3=EU).
inline RegionSettings regionSettingsFor(int region) {
    switch (region) {
    case 0: // 国服 (CN)
        return {"CN", "zhCN", "cn.actual.battlenet.com.cn", "CN", "account.battlenet.com.cn"};
    case 2: // 美洲 (US)
        return {"US", "", "us.actual.battle.net", "US", "account.battle.net"};
    case 3: // 欧洲 (EU)
        return {"EU", "", "eu.actual.battle.net", "EU", "account.battle.net"};
    case 1: // 亚洲 (KR/TW/SG)
    default:
        return {"", "", "kr.actual.battle.net", "KR", "account.battle.net"};
    }
}

inline int mapRegionCode(std::string_view raw) {
    while (!raw.empty() && (raw.front() == ' ' || raw.front() == '\t')) {
        raw.remove_prefix(1);
    }
    while (!raw.empty() && (raw.back() == ' ' || raw.back() == '\t')) {
        raw.remove_suffix(1);
    }
    std::string up;
    up.reserve(raw.size());
    for (char c : raw) {
        if (c >= 'a' && c <= 'z') {
            up.push_back((char)(c - 32));
        } else {
            up.push_back(c);
        }
    }
    if (up == "CN") {
        return 0;
    }
    if (up == "KR" || up == "TW" || up == "SG" || up == "AS" || up == "ASIA") {
        return 1;
    }
    if (up == "US" || up == "AMERICAS") {
        return 2;
    }
    if (up == "EU" || up == "EUROPE") {
        return 3;
    }
    return -1;
}

inline void collectRegionValues(const Json &node, std::vector<std::string> &out) {
    if (node.isObject()) {
        for (const auto &kv : node.obj) {
            if (kv.first.find("Region") != std::string::npos && kv.second.isString() &&
                !kv.second.sval.empty()) {
                out.push_back(kv.second.sval);
            }
            collectRegionValues(kv.second, out);
        }
    } else if (node.isArray()) {
        for (const auto &item : node.arr) {
            collectRegionValues(item, out);
        }
    }
}

inline int inferRegionFromConfig(std::string_view jsonText) {
    Json root;
    if (!Json::parse(jsonText, root) || !root.isObject()) {
        return -1;
    }
    // Priority 1: root Services.LastLoginRegion
    if (const auto *svc = root.find("Services")) {
        if (const auto *lr = svc->find("LastLoginRegion"); lr && lr->isString()) {
            int r = mapRegionCode(lr->sval);
            if (r >= 0) {
                return r;
            }
        }
    }
    // Priority 2: per-install hash child Services.LastLoginRegion
    for (const auto &kv : root.obj) {
        if (kv.second.isObject()) {
            if (const auto *svc = kv.second.find("Services")) {
                if (const auto *lr = svc->find("LastLoginRegion"); lr && lr->isString()) {
                    int r = mapRegionCode(lr->sval);
                    if (r >= 0) {
                        return r;
                    }
                }
            }
        }
    }
    // Priority 3: any *Region* field in config
    std::vector<std::string> vals;
    collectRegionValues(root, vals);
    for (const auto &v : vals) {
        int r = mapRegionCode(v);
        if (r >= 0) {
            return r;
        }
    }
    return -1;
}

inline void applyRegionSettings(Json &obj, int region) {
    auto rs = regionSettingsFor(region);
    auto &client = obj.ensureObject("Client");
    auto &loginSettings = client.ensureObject("LoginSettings");
    loginSettings.set("AllowedRegions", Json::makeString(rs.allowedRegions));
    loginSettings.set("AllowedLocales", Json::makeString(rs.allowedLocales));

    auto &services = obj.ensureObject("Services");
    services.set("LastLoginAddress", Json::makeString(rs.loginAddress));
    services.set("LastLoginRegion", Json::makeString(rs.loginRegion));
    services.set("LastLoginTassadar", Json::makeString(rs.tassadarHost));
}

inline std::string buildMinimalLoginConfig(int region) {
    Json root = Json::makeObject();
    applyRegionSettings(root, region);
    return root.dump(4);
}

// Rewrites Battle.net.config for switching to a target region or clean login,
// preserving existing Games/Version/Toasts/install paths while resetting auth fields.
inline bool buildCrossRegionLoginConfig(std::string_view existingJson, int targetRegion,
                                        std::string &outJson) {
    if (targetRegion < 0 || targetRegion > 3) {
        return false;
    }
    Json root;
    if (existingJson.empty() || !Json::parse(existingJson, root) || !root.isObject()) {
        outJson = buildMinimalLoginConfig(targetRegion);
        return true;
    }
    auto stripAuth = [](Json &node) {
        if (auto *client = node.find("Client"); client && client->isObject()) {
            client->erase("AutoLogin");
            client->erase("AutoLoginCN");
            client->erase("RememberAccountName");
            client->erase("SavedAccountNames");
        }
    };
    stripAuth(root);
    applyRegionSettings(root, targetRegion);
    for (auto &kv : root.obj) {
        if (kv.first == "Client" || kv.first == "Services" || kv.first == "Games") {
            continue;
        }
        if (kv.second.isObject() &&
            (kv.second.find("Client") || kv.second.find("Services") || kv.second.find("Path"))) {
            stripAuth(kv.second);
            applyRegionSettings(kv.second, targetRegion);
        }
    }
    outJson = root.dump(4);
    return true;
}

// Extracts the executable path from a Windows Run command line (quoted or unquoted, with optional args).
inline Str extractCommandExe(std::wstring_view raw) {
    while (!raw.empty() && (raw.front() == L' ' || raw.front() == L'\t')) {
        raw.remove_prefix(1);
    }
    if (raw.empty()) {
        return {};
    }
    if (raw.front() == L'"') {
        raw.remove_prefix(1);
        size_t close = raw.find(L'"');
        return Str(close == std::wstring_view::npos ? raw : raw.substr(0, close));
    }
    // Unquoted: stop before " --" or " /" or whitespace if followed by args
    size_t sp = raw.find_first_of(L" \t");
    if (sp != std::wstring_view::npos) {
        // Handle unquoted paths with spaces ending in .exe
        std::wstring low(raw);
        for (auto &ch : low) {
            if (ch >= L'A' && ch <= L'Z') {
                ch = (wchar_t)(ch + 32);
            }
        }
        size_t exePos = low.find(L".exe");
        if (exePos != std::wstring::npos) {
            return Str(raw.substr(0, exePos + 4));
        }
        return Str(raw.substr(0, sp));
    }
    return Str(raw);
}

inline bool samePath(std::wstring_view a, std::wstring_view b) {
    auto norm = [](std::wstring_view s) {
        while (!s.empty() && (s.front() == L' ' || s.front() == L'"')) {
            s.remove_prefix(1);
        }
        while (!s.empty() && (s.back() == L' ' || s.back() == L'"')) {
            s.remove_suffix(1);
        }
        Str out;
        out.reserve(s.size());
        for (wchar_t ch : s) {
            if (ch == L'/') {
                ch = L'\\';
            } else if (ch >= L'A' && ch <= L'Z') {
                ch = (wchar_t)(ch + 32);
            }
            out.push_back(ch);
        }
        while (out.size() > 3 && out.back() == L'\\') {
            out.pop_back();
        }
        return out;
    };
    Str na = norm(a), nb = norm(b);
    return !na.empty() && na == nb;
}

inline bool hasAutostartArg(std::wstring_view cmdLine) {
    size_t pos = 0;
    while (pos < cmdLine.size()) {
        while (pos < cmdLine.size() && (cmdLine[pos] == L' ' || cmdLine[pos] == L'\t')) {
            ++pos;
        }
        if (pos >= cmdLine.size()) {
            break;
        }
        size_t start = pos;
        if (cmdLine[pos] == L'"') {
            ++pos;
            while (pos < cmdLine.size() && cmdLine[pos] != L'"') {
                ++pos;
            }
            if (pos < cmdLine.size()) {
                ++pos;
            }
        } else {
            while (pos < cmdLine.size() && cmdLine[pos] != L' ' && cmdLine[pos] != L'\t') {
                ++pos;
            }
        }
        std::wstring_view tok = cmdLine.substr(start, pos - start);
        if (tok.size() == 11) {
            bool eq = true;
            const wchar_t *ref = L"--autostart";
            for (size_t i = 0; i < 11; ++i) {
                wchar_t c = tok[i];
                if (c >= L'A' && c <= L'Z') {
                    c = (wchar_t)(c + 32);
                }
                if (c != ref[i]) {
                    eq = false;
                    break;
                }
            }
            if (eq) {
                return true;
            }
        }
    }
    return false;
}

inline bool parseSemVer(std::string_view raw, int &maj, int &min, int &pat) {
    while (!raw.empty() && (raw.front() == ' ' || raw.front() == '\t')) {
        raw.remove_prefix(1);
    }
    if (!raw.empty() && (raw.front() == 'v' || raw.front() == 'V')) {
        raw.remove_prefix(1);
    }
    int parts[3]{0, 0, 0};
    int idx = 0;
    size_t pos = 0;
    bool anyDigit = false;
    while (pos < raw.size() && idx < 3) {
        if (raw[pos] < '0' || raw[pos] > '9') {
            return false;
        }
        int val = 0;
        while (pos < raw.size() && raw[pos] >= '0' && raw[pos] <= '9') {
            if (val > 100000) {
                return false;
            }
            val = val * 10 + (raw[pos] - '0');
            ++pos;
            anyDigit = true;
        }
        parts[idx++] = val;
        if (pos < raw.size()) {
            if (raw[pos] == '.') {
                ++pos;
            } else if (raw[pos] == '-' || raw[pos] == '+' || raw[pos] == ' ') {
                break;
            } else {
                return false;
            }
        }
    }
    if (!anyDigit) {
        return false;
    }
    maj = parts[0];
    min = parts[1];
    pat = parts[2];
    return true;
}

inline bool isNewerVersion(std::string_view current, std::string_view remote) {
    int c0 = 0, c1 = 0, c2 = 0;
    int r0 = 0, r1 = 0, r2 = 0;
    if (!parseSemVer(current, c0, c1, c2) || !parseSemVer(remote, r0, r1, r2)) {
        return false;
    }
    if (r0 != c0) {
        return r0 > c0;
    }
    if (r1 != c1) {
        return r1 > c1;
    }
    return r2 > c2;
}

inline bool isSafeReleaseUrl(std::string_view url, std::string_view expectedPrefix) {
    return url.size() >= expectedPrefix.size() && url.substr(0, expectedPrefix.size()) == expectedPrefix;
}

} // namespace star
