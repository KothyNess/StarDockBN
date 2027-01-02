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
            cleanRaw.push_back((c >= L'A' && c <= L'Z') ? (wchar_t)(c + 32) : c);
        }
    }
    if (cleanRaw.empty()) {
        return generateAccountId();
    }
    Str id = lower(prefix) + cleanRaw;
    if (id.size() > 40) {
        id.resize(40);
    }
    return validId(id) ? id : generateAccountId();
}

inline bool readAllBytesLimited(const Str &path, std::string &out, size_t maxBytes) {
    out.clear();
    if (path.empty() || isReparsePoint(path)) {
        return false;
    }
    HANDLE f = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                           nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL | FILE_FLAG_OPEN_REPARSE_POINT,
                           nullptr);
    if (f == INVALID_HANDLE_VALUE) {
        return false;
    }
    BY_HANDLE_FILE_INFORMATION fi{};
    LARGE_INTEGER sz{};
    if (!GetFileInformationByHandle(f, &fi) || (fi.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) ||
        (fi.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || !GetFileSizeEx(f, &sz) || sz.QuadPart < 0 ||
        (uint64_t)sz.QuadPart > maxBytes) {
        CloseHandle(f);
        return false;
    }
    out.resize((size_t)sz.QuadPart);
    DWORD got = 0;
    bool ok =
        sz.QuadPart == 0 || (ReadFile(f, out.data(), (DWORD)out.size(), &got, nullptr) && got == out.size());
    CloseHandle(f);
    if (!ok) {
        out.clear();
    }
    return ok;
}

inline Str canonicalFullPath(const Str &path) {
    if (path.empty()) {
        return {};
    }
    DWORD need = GetFullPathNameW(path.c_str(), 0, nullptr, nullptr);
    if (need == 0 || need > 32768) {
        return {};
    }
    std::vector<wchar_t> buf(need + 1, L'\0');
    DWORD n = GetFullPathNameW(path.c_str(), need, buf.data(), nullptr);
    if (n == 0 || n >= need) {
        return {};
    }
    Str out(buf.data(), n);
    while (out.size() > 3 && (out.back() == L'\\' || out.back() == L'/')) {
        out.pop_back();
    }
    return out;
}

// Ensures seg is a single safe path segment and resolves to a direct non-reparse-point child of rootDir.
inline Str resolveDirectChildDir(const Str &rootDir, const Str &seg) {
    if (!isSafeSinglePathSegment(seg) || isReparsePoint(rootDir)) {
        return {};
    }
    Str rootFull = canonicalFullPath(rootDir);
    if (rootFull.empty()) {
        return {};
    }
    Str candidate = rootFull + L"\\" + seg;
    if (!dirExists(candidate) || isReparsePoint(candidate)) {
        return {};
    }
    Str candFull = canonicalFullPath(candidate);
    if (candFull.empty()) {
        return {};
    }
    Str rootLow = lower(rootFull);
    if (rootLow.back() != L'\\') {
        rootLow.push_back(L'\\');
    }
    Str candLow = lower(candFull);
    if (candLow.size() <= rootLow.size() || candLow.compare(0, rootLow.size(), rootLow) != 0) {
        return {};
    }
    // Must be a direct child (no extra backslash after rootLow)
    if (candLow.find(L'\\', rootLow.size()) != Str::npos) {
        return {};
    }
    return candFull;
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
        // Only allow Blizzard Battle.net registry paths for safety (M-02)
        if (!isAllowedBattleNetRegKey(e.keyPath) || e.valueName.size() > 512) {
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
    if (!validateRegEntries(out)) {
        out.clear();
        return false;
    }
    return true;
}

// Imports a session snapshot directory (<accDir>\Battle.net.config + auth/local state)
// into StarDockBN's session directory, strictly validating and re-encrypting registry auth with DPAPI.
inline bool importSessionDirectory(const Str &srcAccDir, const Str &targetAccountId) {
    if (srcAccDir.empty() || !dirExists(srcAccDir) || isReparsePoint(srcAccDir)) {
        return false;
    }
    Str dstDir = sessionDirFor(targetAccountId);
    if (dstDir.empty()) {
        return false;
    }
    Str srcCfg = srcAccDir + L"\\Battle.net.config";
    if (!fileExists(srcCfg) || isReparsePoint(srcCfg)) {
        return false;
    }
    std::string cfgText;
    Json parsedCfg;
    if (!readAllBytesLimited(srcCfg, cfgText, 2 * 1024 * 1024) || !Json::parse(cfgText, parsedCfg) ||
        !parsedCfg.isObject()) {
        return false;
    }
    // Check for session snapshot subfolder (BattleNetSessionState\), native Registry\auth.dat,
    // or flat LoginCache layout (Account/BrowserCaches/Cache/CachedData.db + optional registry-values.json).
    Str kmState = srcAccDir + L"\\BattleNetSessionState";
    bool hasKmState = dirExists(kmState) && !isReparsePoint(kmState);
    Str nativeAuthPath = srcAccDir + L"\\Registry\\auth.dat";
    bool hasNativeAuth =
        !isReparsePoint(srcAccDir + L"\\Registry") && fileExists(nativeAuthPath) && !isReparsePoint(nativeAuthPath);
    bool hasFlatReg = (!isReparsePoint(srcAccDir + L"\\Registry") &&
                       fileExists(srcAccDir + L"\\Registry\\registry-values.json")) ||
                      fileExists(srcAccDir + L"\\registry-values.json");

    if (!hasKmState && !hasNativeAuth && !hasFlatReg) {
        return false;
    }

    Str cand = dstDir + L".imp";
    Str bak = dstDir + L".bak";
    deleteDirRecursive(cand);
    if (!ensureDir(cand)) {
        return false;
    }

    if (!writeAllBytesAtomic(cand + L"\\Battle.net.config", cfgText.data(), cfgText.size())) {
        deleteDirRecursive(cand);
        return false;
    }

    Str srcLocal = hasKmState ? (kmState + L"\\Local")
                              : (dirExists(srcAccDir + L"\\Local") ? (srcAccDir + L"\\Local") : srcAccDir);
    Str dstLocal = cand + L"\\Local";
    ensureDir(dstLocal);
    CopyBudget budget;
    if (dirExists(srcLocal) && !isReparsePoint(srcLocal)) {
        copyDirBestEffort(srcLocal + L"\\Account", dstLocal + L"\\Account", &budget);
        if (!budget.exceeded) {
            copyDirBestEffort(srcLocal + L"\\BrowserCaches", dstLocal + L"\\BrowserCaches", &budget);
        }
        if (!budget.exceeded) {
            copyDirBestEffort(srcLocal + L"\\Cache", dstLocal + L"\\Cache", &budget);
        }
        if (!budget.exceeded) {
            copyFileBestEffort(srcLocal + L"\\CachedData.db", dstLocal + L"\\CachedData.db");
            copyFileBestEffort(srcLocal + L"\\CachedData.db-wal", dstLocal + L"\\CachedData.db-wal");
            copyFileBestEffort(srcLocal + L"\\CachedData.db-shm", dstLocal + L"\\CachedData.db-shm");
        }
    }
    if (budget.exceeded) {
        deleteDirRecursive(cand);
        return false;
    }

    bool authOk = false;
    if (hasNativeAuth) {
        // Never blindly copy native auth.dat: decrypt, validate schema/whitelist/limits, and re-encrypt!
        std::vector<RegEntry> entries;
        if (loadRegEntriesProtected(nativeAuthPath, entries)) {
            authOk = saveRegEntriesProtected(cand + L"\\Registry\\auth.dat", entries);
        }
    } else {
        Str regPath = hasKmState ? (kmState + L"\\Registry\\registry-values.json")
                                 : (fileExists(srcAccDir + L"\\Registry\\registry-values.json")
                                        ? (srcAccDir + L"\\Registry\\registry-values.json")
                                        : (srcAccDir + L"\\registry-values.json"));
        std::string regJson;
        std::vector<RegEntry> entries;
        if (readAllBytesLimited(regPath, regJson, 2 * 1024 * 1024) &&
            parseKManagerRegistryJson(regJson, entries)) {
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

inline int findExistingByIdOrLogin(const std::vector<Profile> &list, const Str &id, const Str &login = L"") {
    Str lowId = lower(id);
    Str lowLogin = login.empty() ? Str() : lower(login);
    for (int i = 0; i < (int)list.size(); ++i) {
        if (lower(list[i].id) == lowId) {
            return i;
        }
        if (!lowLogin.empty() && !list[i].login.empty() && lower(list[i].login) == lowLogin) {
            return i;
        }
    }
    return -1;
}

// Discovers existing local Battle.net account data directories on this machine (excluding our own store
// and skipping reparse points). Used for read-only consolidation into %LOCALAPPDATA%\StarDockBN.
inline std::vector<Str> discoverLocalAccountDataDirs() {
    std::vector<Str> dirs;
    Str selfDir = lower(canonicalFullPath(storagePath()));
    auto pushUnique = [&](const Str &d) {
        if (d.empty() || !dirExists(d) || isReparsePoint(d)) {
            return;
        }
        Str full = canonicalFullPath(d);
        if (full.empty() || isReparsePoint(full)) {
            return;
        }
        Str low = lower(full);
        if (!selfDir.empty() && low == selfDir) {
            return;
        }
        for (const auto &e : dirs) {
            if (lower(e) == low) {
                return;
            }
        }
        dirs.push_back(full);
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

// Imports accounts and session snapshots from a chosen backup folder (StarDockBN backup dir,
// accounts.json/battletags.json directory, or a folder containing Battle.net.config subfolders).
inline ImportSummary importFromDirectory(const Str &rawDir, const std::vector<Profile> &existing) {
    ImportSummary sum;
    sum.mergedAccounts = existing;

    Str dir = rawDir;
    while (dir.size() > 3 && (dir.back() == L'\\' || dir.back() == L'/')) {
        dir.pop_back();
    }
    if (dir.empty() || !dirExists(dir) || isReparsePoint(dir)) {
        sum.error = L"所选目录不存在或为异常链接";
        return sum;
    }

    // Descend into standard subfolders if user picked a backup root directory (reject reparse points).
    if (!fileExists(dir + L"\\accounts.json") && !fileExists(dir + L"\\battletags.json")) {
        Str dataChild = resolveDirectChildDir(dir, L"Data");
        if (!dataChild.empty() && fileExists(dataChild + L"\\accounts.json")) {
            dir = dataChild;
        } else {
            Str lcChild = resolveDirectChildDir(dir, L"LoginCache");
            if (!lcChild.empty()) {
                Str b1 = resolveDirectChildDir(lcChild, L"BattleNet");
                Str b2 = resolveDirectChildDir(lcChild, L"Battle.net");
                if (!b1.empty()) {
                    dir = b1;
                } else if (!b2.empty()) {
                    dir = b2;
                }
            }
        }
    }
    sum.sourceUsed = dir;

    auto mergeOne = [&](const Str &rawCandidateId, const Str &label, const Str &login, int region,
                        const Str &accDir) {
        Str cleanLogin = sanitizeLogin(login);
        int idx = findExistingByIdOrLogin(sum.mergedAccounts, rawCandidateId, cleanLogin);
        if (idx >= 0) {
            // Never silently overwrite an existing usable snapshot during import (H-02).
            const Str &existingId = sum.mergedAccounts[idx].id;
            if (!hasUsableSnapshot(existingId) && !accDir.empty() &&
                importSessionDirectory(accDir, existingId)) {
                ++sum.snapshots;
                ++sum.updated;
            }
            return;
        }
        if ((int)sum.mergedAccounts.size() >= MAX_ACCOUNTS) {
            return;
        }
        // Guard against NTFS case-alias or orphan session directory collisions.
        Str id = lower(rawCandidateId);
        if (!validId(id) || dirExists(sessionDirFor(id))) {
            id = generateAccountId();
        }
        Profile p;
        p.id = id;
        p.label = sanitizeLabel(label, L"导入账号");
        p.login = cleanLogin;
        p.region = (region >= 0 && region < 4) ? region : inferRegionFromAccountDir(accDir);
        p.art = (int)(sum.mergedAccounts.size() % 5);
        if (!valid(p)) {
            return;
        }
        sum.mergedAccounts.push_back(p);
        ++sum.added;
        if (!accDir.empty() && importSessionDirectory(accDir, p.id)) {
            ++sum.snapshots;
        }
    };

    // Format 1: accounts.json / battletags.json (+ optional per-account direct subdirectories)
    Str listJsonPath =
        fileExists(dir + L"\\accounts.json") ? (dir + L"\\accounts.json") : (dir + L"\\battletags.json");
    if (fileExists(listJsonPath) && !isReparsePoint(listJsonPath)) {
        std::string rawJson;
        Json parsed;
        if (readAllBytesLimited(listJsonPath, rawJson, 2 * 1024 * 1024) && Json::parse(rawJson, parsed)) {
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
                    Str accDir = resolveDirectChildDir(dir, rawId);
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
                    if (reg < 0 && !accDir.empty()) {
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
                for (const auto &kv : parsed.obj) {
                    if (!kv.second.isString()) {
                        continue;
                    }
                    Str user = utf8ToWide(kv.first);
                    Str remark = utf8ToWide(kv.second.sval);
                    Str importId =
                        makeSafeImportId(L"imp_", legacyId(remark, user, 0, sum.mergedAccounts.size()));
                    Str accDir = resolveDirectChildDir(dir, user);
                    mergeOne(importId, remark, user, 0, accDir);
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
    Str profilesPath = dir + L"\\profiles.dat";
    if (fileExists(profilesPath) && !isReparsePoint(profilesPath)) {
        std::string enc;
        if (readAllBytesLimited(profilesPath, enc, 262144) && !enc.empty()) {
            DATA_BLOB src{(DWORD)enc.size(), (BYTE *)enc.data()}, dst{};
            if (CryptUnprotectData(&src, nullptr, nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN,
                                   &dst)) {
                bool ok = false;
                Model tmp;
                if (dst.cbData % sizeof(wchar_t) == 0) {
                    Str buf((wchar_t *)dst.pbData, dst.cbData / sizeof(wchar_t));
                    ok = decode(buf, tmp);
                    SecureZeroMemory(buf.data(), buf.size() * sizeof(wchar_t));
                }
                SecureZeroMemory(dst.pbData, dst.cbData);
                LocalFree(dst.pbData);
                if (ok) {
                    Str sessRoot = resolveDirectChildDir(dir, L"sessions");
                    for (const auto &p : tmp.accounts) {
                        Str accDir = sessRoot.empty() ? Str() : resolveDirectChildDir(sessRoot, p.id);
                        mergeOne(p.id, p.label, p.login, p.region, accDir);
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
    if (fileExists(dir + L"\\Battle.net.config") && !isReparsePoint(dir + L"\\Battle.net.config")) {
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

    // Format 4: Generic folder whose direct non-reparse-point subdirectories contain Battle.net.config
    WIN32_FIND_DATAW fd{};
    HANDLE h = FindFirstFileW((dir + L"\\*").c_str(), &fd);
    if (h != INVALID_HANDLE_VALUE) {
        do {
            if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) ||
                (fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) || !wcscmp(fd.cFileName, L".") ||
                !wcscmp(fd.cFileName, L"..")) {
                continue;
            }
            Str name = fd.cFileName;
            Str sub = resolveDirectChildDir(dir, name);
            if (!sub.empty() && fileExists(sub + L"\\Battle.net.config") &&
                !isReparsePoint(sub + L"\\Battle.net.config")) {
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

// Read-only scan and import of all discovered local account directories into %LOCALAPPDATA%\StarDockBN.
inline ImportSummary importAllDiscoveredLocalDirs(const std::vector<Profile> &existing) {
    ImportSummary total;
    total.mergedAccounts = existing;
    auto dirs = discoverLocalAccountDataDirs();
    if (dirs.empty()) {
        return total;
    }
    total.sourceUsed = dirs[0];
    for (const auto &d : dirs) {
        auto r = importFromDirectory(d, total.mergedAccounts);
        total.mergedAccounts = std::move(r.mergedAccounts);
        total.added += r.added;
        total.updated += r.updated;
        total.snapshots += r.snapshots;
    }
    return total;
}

} // namespace star
