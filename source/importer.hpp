#pragma once
#include <algorithm>
#include <cstdint>
#include <string>
#include <vector>
#include <wincrypt.h>
#include "bnet_engine.hpp"

namespace star {

inline Str utf8ToWide(std::string_view s) {
    if (s.empty()) {
        return {};
    }
    int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), nullptr, 0);
    if (n <= 0) {
        return {};
    }
    Str out((size_t)n, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), out.data(), n);
    return out;
}

inline Str sanitizeLabel(Str s, const Str &fallback) {
    Str out;
    for (wchar_t c : s) {
        if (c >= 32 && c != 127 && !(c >= 0x202a && c <= 0x202e) && !(c >= 0x2066 && c <= 0x2069)) {
            out.push_back(c);
        }
    }
    out = trim(out);
    if (out.empty()) {
        out = fallback;
    }
    if (out.size() > 24) {
        out.resize(24);
        out = trim(out);
    }
    return out.empty() ? fallback : out;
}

inline Str sanitizeLogin(Str s) {
    Str out;
    for (wchar_t c : s) {
        if (c >= 32 && c != 127 && !(c >= 0x202a && c <= 0x202e) && !(c >= 0x2066 && c <= 0x2069)) {
            out.push_back(c);
        }
    }
    out = trim(out);
    if (out.size() > 160) {
        out.resize(160);
    }
    return out;
}

inline Str makeSafeImportId(const Str &prefix, const Str &raw) {
    Str cleanRaw;
    for (wchar_t c : raw) {
        if ((c >= L'a' && c <= L'z') || (c >= L'A' && c <= L'Z') || (c >= L'0' && c <= L'9') || c == L'_' ||
            c == L'-') {
            cleanRaw.push_back(c);
        }
    }
    if (cleanRaw.empty()) {
        return generateAccountId();
    }
    Str id = prefix + cleanRaw;
    if (id.size() > 40) {
        id.resize(40);
    }
    return validId(id) ? id : generateAccountId();
}

inline bool decodeBase64(std::string_view b64, std::vector<BYTE> &out) {
    out.clear();
    if (b64.empty()) {
        return true;
    }
    DWORD len = 0;
    if (!CryptStringToBinaryA(b64.data(), (DWORD)b64.size(), CRYPT_STRING_BASE64, nullptr, &len, nullptr,
                              nullptr)) {
        return false;
    }
    out.resize(len);
    if (len == 0) {
        return true;
    }
    if (!CryptStringToBinaryA(b64.data(), (DWORD)b64.size(), CRYPT_STRING_BASE64, out.data(), &len, nullptr,
                              nullptr)) {
        out.clear();
        return false;
    }
    out.resize(len);
    return true;
}

inline bool parseKManagerRegistryJson(std::string_view jsonText, std::vector<RegEntry> &out) {
    out.clear();
    Json arr;
    if (!Json::parse(jsonText, arr) || !arr.isArray()) {
        return false;
    }
    for (const auto &item : arr.arr) {
        if (!item.isObject()) {
            continue;
        }
        const auto *kp = item.find("KeyPath");
        const auto *vn = item.find("ValueName");
        const auto *vk = item.find("ValueKind");
        const auto *dt = item.find("Data");
        if (!kp || !kp->isString() || !vn || !vn->isString() || !vk || !vk->isString()) {
            continue;
        }
        std::string kind = vk->sval;
        std::string dataStr = (dt && dt->isString()) ? dt->sval : std::string();
        RegEntry e;
        e.keyPath = utf8ToWide(kp->sval);
        e.valueName = utf8ToWide(vn->sval);
        if (e.keyPath.empty()) {
            continue;
        }
        // Only allow Blizzard Battle.net registry paths for safety
        if (lower(e.keyPath).find(L"software\\blizzard entertainment\\battle.net\\") != 0) {
            continue;
        }
        if (kind == "Binary" || kind == "3") {
            e.valueType = REG_BINARY;
            if (!decodeBase64(dataStr, e.data)) {
                continue;
            }
        } else if (kind == "String" || kind == "1" || kind == "ExpandString" || kind == "2") {
            e.valueType = (kind == "ExpandString" || kind == "2") ? REG_EXPAND_SZ : REG_SZ;
            Str ws = utf8ToWide(dataStr);
            const BYTE *p = (const BYTE *)ws.c_str();
            e.data.assign(p, p + (ws.size() + 1) * sizeof(wchar_t));
        } else if (kind == "DWord" || kind == "4") {
            e.valueType = REG_DWORD;
            uint32_t v = (uint32_t)strtoul(dataStr.c_str(), nullptr, 10);
            const BYTE *p = (const BYTE *)&v;
            e.data.assign(p, p + 4);
        } else if (kind == "QWord" || kind == "11") {
            e.valueType = REG_QWORD;
            uint64_t v = (uint64_t)strtoull(dataStr.c_str(), nullptr, 10);
            const BYTE *p = (const BYTE *)&v;
            e.data.assign(p, p + 8);
        } else if (kind == "MultiString" || kind == "7") {
            e.valueType = REG_MULTI_SZ;
            Str ws = utf8ToWide(dataStr);
            for (auto &ch : ws) {
                if (ch == L'\n') {
                    ch = L'\0';
                }
            }
            ws.push_back(L'\0');
            ws.push_back(L'\0');
            const BYTE *p = (const BYTE *)ws.data();
            e.data.assign(p, p + ws.size() * sizeof(wchar_t));
        } else {
            continue;
        }
        out.push_back(std::move(e));
    }
    return !out.empty();
}

// Imports a KManager-style account directory (<accDir>\Battle.net.config + optional BattleNetSessionState\)
// into StarDockBN's session directory (re-encrypting registry values with DPAPI).
inline bool importSessionDirectory(const Str &srcAccDir, const Str &targetAccountId) {
    Str dstDir = sessionDirFor(targetAccountId);
    if (dstDir.empty()) {
        return false;
    }
    Str srcCfg = srcAccDir + L"\\Battle.net.config";
    if (!fileExists(srcCfg)) {
        return false;
    }
    // Check for session snapshot subfolder (BattleNetSessionState\), native Registry\auth.dat,
    // or flat LoginCache layout (Account/BrowserCaches/Cache/CachedData.db + optional registry-values.json).
    Str kmState = srcAccDir + L"\\BattleNetSessionState";
    bool hasKmState = dirExists(kmState);
    bool hasNativeAuth = fileExists(srcAccDir + L"\\Registry\\auth.dat");
    bool hasFlatReg = fileExists(srcAccDir + L"\\registry-values.json") ||
                      fileExists(srcAccDir + L"\\Registry\\registry-values.json");

    if (!hasKmState && !hasNativeAuth && !hasFlatReg) {
        return false;
    }

    Str cand = dstDir + L".imp";
    Str bak = dstDir + L".bak";
    deleteDirRecursive(cand);
    ensureDir(cand);

    if (!copyFileBestEffort(srcCfg, cand + L"\\Battle.net.config")) {
        deleteDirRecursive(cand);
        return false;
    }

    Str srcLocal = hasKmState ? (kmState + L"\\Local")
                              : (dirExists(srcAccDir + L"\\Local") ? (srcAccDir + L"\\Local") : srcAccDir);
    Str dstLocal = cand + L"\\Local";
    ensureDir(dstLocal);
    if (dirExists(srcLocal)) {
        copyDirBestEffort(srcLocal + L"\\Account", dstLocal + L"\\Account");
        copyDirBestEffort(srcLocal + L"\\BrowserCaches", dstLocal + L"\\BrowserCaches");
        copyDirBestEffort(srcLocal + L"\\Cache", dstLocal + L"\\Cache");
        copyFileBestEffort(srcLocal + L"\\CachedData.db", dstLocal + L"\\CachedData.db");
        copyFileBestEffort(srcLocal + L"\\CachedData.db-wal", dstLocal + L"\\CachedData.db-wal");
        copyFileBestEffort(srcLocal + L"\\CachedData.db-shm", dstLocal + L"\\CachedData.db-shm");
    }

    bool authOk = false;
    if (hasNativeAuth) {
        authOk = copyFileBestEffort(srcAccDir + L"\\Registry\\auth.dat", cand + L"\\Registry\\auth.dat");
    } else {
        Str regPath = hasKmState ? (kmState + L"\\Registry\\registry-values.json")
                                 : (fileExists(srcAccDir + L"\\Registry\\registry-values.json")
                                        ? (srcAccDir + L"\\Registry\\registry-values.json")
                                        : (srcAccDir + L"\\registry-values.json"));
        std::string regJson;
        std::vector<RegEntry> entries;
        if (readAllBytes(regPath, regJson) && parseKManagerRegistryJson(regJson, entries)) {
            authOk = saveRegEntriesProtected(cand + L"\\Registry\\auth.dat", entries);
        }
    }
    if (!authOk) {
        deleteDirRecursive(cand);
        return false;
    }

    const char okMark[] = "ok\n";
    writeAllBytesAtomic(cand + L"\\captured.ok", okMark, sizeof(okMark) - 1);
    if (!isSessionDirUsable(cand)) {
        deleteDirRecursive(cand);
        return false;
    }

    deleteDirRecursive(bak);
    bool hadOld = dirExists(dstDir);
    if (hadOld && !MoveFileW(dstDir.c_str(), bak.c_str())) {
        deleteDirRecursive(cand);
        return false;
    }
    if (!MoveFileW(cand.c_str(), dstDir.c_str())) {
        if (hadOld) {
            MoveFileW(bak.c_str(), dstDir.c_str());
        }
        deleteDirRecursive(cand);
        return false;
    }
    deleteDirRecursive(bak);
    return true;
}

struct ImportedAccount {
    Profile profile;
    bool snapshotImported = false;
    bool updatedExisting = false;
};

struct ImportSummary {
    int added = 0;
    int updated = 0;
    int snapshots = 0;
    Str sourceUsed;
    std::vector<Profile> mergedAccounts;
    Str error;
};

inline int inferRegionFromAccountDir(const Str &accDir) {
    std::string cfg;
    if (readAllBytes(accDir + L"\\Battle.net.config", cfg)) {
        int r = inferRegionFromConfig(cfg);
        if (r >= 0) {
            return r;
        }
    }
    return 0;
}

inline int findExistingByIdOrLabel(const std::vector<Profile> &list, const Str &id) {
    for (int i = 0; i < (int)list.size(); ++i) {
        if (list[i].id == id) {
            return i;
        }
    }
    return -1;
}

inline std::vector<Str> discoverLocalSwitcherDataDirs() {
    std::vector<Str> dirs;
    auto pushUnique = [&](const Str &d) {
        if (d.empty() || !dirExists(d)) {
            return;
        }
        Str low = lower(d);
        for (const auto &e : dirs) {
            if (lower(e) == low) {
                return;
            }
        }
        dirs.push_back(d);
    };
    Str local = localAppDataDir();
    Str roaming = appDataDir();
    if (!local.empty()) {
        pushUnique(local + L"\\KManager\\Data");
        pushUnique(local + L"\\Programs\\KManager\\Data");
        pushUnique(local + L"\\KManager-RegionSwitch-Test\\Data");
        pushUnique(local + L"\\Programs\\KManager Beta\\Data");
        pushUnique(local + L"\\TcNo Account Switcher\\LoginCache\\BattleNet");
        pushUnique(local + L"\\TcNo Account Switcher\\LoginCache\\Battle.net");
    }
    if (!roaming.empty()) {
        pushUnique(roaming + L"\\KManager\\Data");
        pushUnique(roaming + L"\\TcNo Account Switcher\\LoginCache\\BattleNet");
        pushUnique(roaming + L"\\TcNo Account Switcher\\LoginCache\\Battle.net");
        pushUnique(roaming + L"\\BNetSwitcher");
    }
    const wchar_t *uninstallKeys[] = {
        L"Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\KManager_is1",
        L"Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\KManagerRegionSwitchBeta_is1"};
    for (const wchar_t *k : uninstallKeys) {
        wchar_t loc[1024]{};
        DWORD sz = sizeof(loc);
        if (RegGetValueW(HKEY_CURRENT_USER, k, L"InstallLocation", RRF_RT_REG_SZ, nullptr, loc, &sz) ==
                ERROR_SUCCESS ||
            RegGetValueW(HKEY_LOCAL_MACHINE, k, L"InstallLocation", RRF_RT_REG_SZ, nullptr, loc, &sz) ==
                ERROR_SUCCESS) {
            Str base = loc;
            while (!base.empty() && (base.back() == L'\\' || base.back() == L'/')) {
                base.pop_back();
            }
            pushUnique(base + L"\\Data");
        }
    }
    return dirs;
}

// Imports accounts and session snapshots from a chosen folder (KManager root or Data dir,
// StarDockBN backup dir, or a folder containing Battle.net.config subfolders / single account folder).
inline ImportSummary importFromDirectory(const Str &rawDir, const std::vector<Profile> &existing) {
    ImportSummary sum;
    sum.mergedAccounts = existing;

    Str dir = rawDir;
    while (dir.size() > 3 && (dir.back() == L'\\' || dir.back() == L'/')) {
        dir.pop_back();
    }
    if (dir.empty() || !dirExists(dir)) {
        sum.error = L"所选目录不存在";
        return sum;
    }

    // Descend into standard subfolders if user picked an app root directory.
    if (!fileExists(dir + L"\\accounts.json") && !fileExists(dir + L"\\battletags.json")) {
        if (fileExists(dir + L"\\Data\\accounts.json")) {
            dir += L"\\Data";
        } else if (dirExists(dir + L"\\LoginCache\\BattleNet")) {
            dir += L"\\LoginCache\\BattleNet";
        } else if (dirExists(dir + L"\\LoginCache\\Battle.net")) {
            dir += L"\\LoginCache\\Battle.net";
        }
    }
    sum.sourceUsed = dir;

    auto mergeOne = [&](const Str &id, const Str &label, const Str &login, int region, const Str &accDir) {
        int idx = findExistingByIdOrLabel(sum.mergedAccounts, id);
        if (idx >= 0) {
            if (importSessionDirectory(accDir, id)) {
                ++sum.snapshots;
                ++sum.updated;
            }
            return;
        }
        if ((int)sum.mergedAccounts.size() >= MAX_ACCOUNTS) {
            return;
        }
        Profile p;
        p.id = id;
        p.label = sanitizeLabel(label, L"导入账号");
        p.login = sanitizeLogin(login);
        p.region = (region >= 0 && region < 4) ? region : inferRegionFromAccountDir(accDir);
        p.art = (int)(sum.mergedAccounts.size() % 5);
        if (!valid(p)) {
            return;
        }
        sum.mergedAccounts.push_back(p);
        ++sum.added;
        if (importSessionDirectory(accDir, p.id)) {
            ++sum.snapshots;
        }
    };

    // Format 1: accounts.json / battletags.json (+ optional per-account subfolders)
    Str listJsonPath =
        fileExists(dir + L"\\accounts.json") ? (dir + L"\\accounts.json") : (dir + L"\\battletags.json");
    if (fileExists(listJsonPath)) {
        std::string rawJson;
        Json parsed;
        if (readAllBytes(listJsonPath, rawJson) && Json::parse(rawJson, parsed)) {
            auto pickStr = [](const Json &obj, std::initializer_list<const char *> keys) -> Str {
                for (const char *k : keys) {
                    if (const auto *n = obj.find(k); n && n->isString() && !n->sval.empty()) {
                        return utf8ToWide(n->sval);
                    }
                }
                return {};
            };
            if (parsed.isArray()) {
                for (size_t idx = 0; idx < parsed.arr.size(); ++idx) {
                    const auto &item = parsed.arr[idx];
                    if (!item.isObject()) {
                        continue;
                    }
                    Str rawId = pickStr(item, {"Id", "id", "AccountId"});
                    Str remark =
                        pickStr(item, {"Remark", "remark", "Name", "name", "Alias", "Label", "BattleTag"});
                    Str user = pickStr(
                        item, {"Username", "username", "Email", "email", "Account", "Login", "BattleTag"});
                    if (rawId.empty()) {
                        rawId = !user.empty() ? user : (!remark.empty() ? remark : std::to_wstring(idx + 1));
                    }
                    if (remark.empty()) {
                        remark = !user.empty() ? user : L"导入账号";
                    }
                    Str accDir = dir + L"\\" + rawId;
                    int reg = -1;
                    Str regStr = pickStr(item, {"Region", "region"});
                    if (!regStr.empty()) {
                        std::string asciiReg;
                        for (wchar_t ch : regStr) {
                            if (ch < 128) {
                                asciiReg.push_back((char)ch);
                            }
                        }
                        reg = mapRegionCode(asciiReg);
                    }
                    if (reg < 0) {
                        reg = inferRegionFromAccountDir(accDir);
                    }
                    Str importId = makeSafeImportId(L"imp_", rawId);
                    mergeOne(importId, remark, user, reg, accDir);
                }
                if (sum.added > 0 || sum.updated > 0) {
                    return sum;
                }
                sum.error = L"账号已全部存在，无需重复导入";
                return sum;
            } else if (parsed.isObject()) {
                // Map format: { "email@example.com": "BattleTag#1234", ... }
                for (const auto &kv : parsed.obj) {
                    if (!kv.second.isString()) {
                        continue;
                    }
                    Str user = utf8ToWide(kv.first);
                    Str remark = utf8ToWide(kv.second.sval);
                    Str importId =
                        makeSafeImportId(L"imp_", legacyId(remark, user, 0, sum.mergedAccounts.size()));
                    mergeOne(importId, remark, user, 0, dir + L"\\" + user);
                }
                if (sum.added > 0 || sum.updated > 0) {
                    return sum;
                }
                sum.error = L"账号已全部存在，无需重复导入";
                return sum;
            }
        }
    }

    // Format 2: StarDockBN backup folder (profiles.dat + sessions\)
    if (fileExists(dir + L"\\profiles.dat")) {
        std::string enc;
        if (readAllBytes(dir + L"\\profiles.dat", enc) && !enc.empty()) {
            DATA_BLOB src{(DWORD)enc.size(), (BYTE *)enc.data()}, dst{};
            if (CryptUnprotectData(&src, nullptr, nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN,
                                   &dst)) {
                Str buf((wchar_t *)dst.pbData, dst.cbData / sizeof(wchar_t));
                SecureZeroMemory(dst.pbData, dst.cbData);
                LocalFree(dst.pbData);
                Model tmp;
                bool ok = dst.cbData % sizeof(wchar_t) == 0 && decode(buf, tmp);
                SecureZeroMemory(buf.data(), buf.size() * sizeof(wchar_t));
                if (ok) {
                    for (const auto &p : tmp.accounts) {
                        mergeOne(p.id, p.label, p.login, p.region, dir + L"\\sessions\\" + p.id);
                    }
                    if (sum.added > 0 || sum.updated > 0) {
                        return sum;
                    }
                    sum.error = L"备份中的账号已全部存在";
                    return sum;
                }
            }
        }
    }

    // Format 3: Single account directory containing Battle.net.config directly
    if (fileExists(dir + L"\\Battle.net.config")) {
        auto slash = dir.find_last_of(L"\\/");
        Str folderName = slash == Str::npos ? L"导入账号" : dir.substr(slash + 1);
        Str importId = makeSafeImportId(L"imp_", folderName);
        mergeOne(importId, folderName, L"", inferRegionFromAccountDir(dir), dir);
        if (sum.added > 0 || sum.updated > 0) {
            return sum;
        }
        sum.error = L"该目录中的账号已存在";
        return sum;
    }

    // Format 4: Generic folder whose subdirectories each contain Battle.net.config
    WIN32_FIND_DATAW fd{};
    HANDLE h = FindFirstFileW((dir + L"\\*").c_str(), &fd);
    if (h != INVALID_HANDLE_VALUE) {
        do {
            if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || !wcscmp(fd.cFileName, L".") ||
                !wcscmp(fd.cFileName, L"..")) {
                continue;
            }
            Str sub = dir + L"\\" + fd.cFileName;
            if (fileExists(sub + L"\\Battle.net.config")) {
                Str name = fd.cFileName;
                Str importId = makeSafeImportId(L"imp_", name);
                mergeOne(importId, name, L"", inferRegionFromAccountDir(sub), sub);
            }
        } while (FindNextFileW(h, &fd));
        FindClose(h);
    }

    if (sum.added == 0 && sum.updated == 0) {
        sum.error = L"未在该目录发现可导入的账号数据";
    }
    return sum;
}

inline ImportSummary autoImportLocalData(const std::vector<Profile> &existing) {
    auto dirs = discoverLocalSwitcherDataDirs();
    if (dirs.empty()) {
        ImportSummary s;
        s.mergedAccounts = existing;
        s.error = L"未自动检测到本机已有数据，请点下方手动选目录";
        return s;
    }
    ImportSummary total;
    total.mergedAccounts = existing;
    total.sourceUsed = dirs[0];
    for (const auto &d : dirs) {
        auto r = importFromDirectory(d, total.mergedAccounts);
        total.mergedAccounts = std::move(r.mergedAccounts);
        total.added += r.added;
        total.updated += r.updated;
        total.snapshots += r.snapshots;
    }
    if (total.added == 0 && total.updated == 0) {
        total.error = L"本机已有账号已全部导入，无需重复操作";
    }
    return total;
}

} // namespace star
