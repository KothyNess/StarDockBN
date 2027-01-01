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

} // namespace star
