#pragma once
#include <algorithm>
#include <cstdint>
#include <cstring>
#include <shellapi.h>
#include <shlobj.h>
#include <string>
#include <tlhelp32.h>
#include <vector>
#include <wincrypt.h>
#include "preferences.hpp"
#include "store.hpp"

namespace star {

inline DWORD pidOf(HWND w) {
    DWORD pid = 0;
    if (w) {
        GetWindowThreadProcessId(w, &pid);
    }
    return pid;
}

inline Str exeOf(DWORD pid) {
    HANDLE p = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!p) {
        return {};
    }
    wchar_t name[2048]{};
    DWORD len = 2048;
    bool ok = QueryFullProcessImageNameW(p, 0, name, &len);
    CloseHandle(p);
    return ok ? Str(name, len) : Str();
}

inline bool battle(const Str &path) {
    if (path.empty()) {
        return false;
    }
    auto slash = path.find_last_of(L"\\/");
    Str base = lower(slash == Str::npos ? path : path.substr(slash + 1));
    return base == L"battle.net.exe";
}

inline bool isBattleNetClientExeName(const wchar_t *exeName) {
    if (!exeName || !exeName[0]) {
        return false;
    }
    Str low = lower(exeName);
    return low.rfind(L"battle.net", 0) == 0;
}

inline bool isBattleNetAgentExeName(const wchar_t *exeName) {
    return exeName && _wcsicmp(exeName, L"Agent.exe") == 0;
}

// ============================================================
// Paths & File/Directory Utilities
// ============================================================

inline Str appDataDir() {
    wchar_t buf[MAX_PATH]{};
    if (FAILED(SHGetFolderPathW(nullptr, CSIDL_APPDATA, nullptr, SHGFP_TYPE_CURRENT, buf))) {
        return {};
    }
    return Str(buf);
}

inline Str localAppDataDir() {
    wchar_t buf[MAX_PATH]{};
    if (FAILED(SHGetFolderPathW(nullptr, CSIDL_LOCAL_APPDATA, nullptr, SHGFP_TYPE_CURRENT, buf))) {
        return {};
    }
    return Str(buf);
}

inline Str bnetConfigPath() {
    Str d = appDataDir();
    return d.empty() ? Str() : d + L"\\Battle.net\\Battle.net.config";
}

inline Str bnetLocalDir() {
    Str d = localAppDataDir();
    return d.empty() ? Str() : d + L"\\Battle.net";
}

inline Str sessionsRootDir() {
    Str d = storagePath();
    return d.empty() ? Str() : d + L"\\sessions";
}

inline Str sessionDirFor(const Str &id) {
    Str r = sessionsRootDir();
    return (r.empty() || !validId(id)) ? Str() : r + L"\\" + id;
}

inline Str backupsRootDir() {
    Str d = storagePath();
    return d.empty() ? Str() : d + L"\\backups";
}

inline bool fileExists(const Str &path) {
    DWORD attr = GetFileAttributesW(path.c_str());
    return attr != INVALID_FILE_ATTRIBUTES && !(attr & FILE_ATTRIBUTE_DIRECTORY);
}

inline bool dirExists(const Str &path) {
    DWORD attr = GetFileAttributesW(path.c_str());
    return attr != INVALID_FILE_ATTRIBUTES && (attr & FILE_ATTRIBUTE_DIRECTORY);
}

inline bool ensureDir(const Str &dir) {
    if (dir.empty()) {
        return false;
    }
    if (dirExists(dir)) {
        return true;
    }
    auto pos = dir.find_last_of(L"\\/");
    if (pos != Str::npos && pos > 2) {
        ensureDir(dir.substr(0, pos));
    }
    return CreateDirectoryW(dir.c_str(), nullptr) || GetLastError() == ERROR_ALREADY_EXISTS;
}

inline Str parentDir(const Str &path) {
    auto pos = path.find_last_of(L"\\/");
    return pos == Str::npos ? Str() : path.substr(0, pos);
}

inline bool readAllBytes(const Str &path, std::string &out) {
    out.clear();
    HANDLE f = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                           nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (f == INVALID_HANDLE_VALUE) {
        return false;
    }
    LARGE_INTEGER sz{};
    if (!GetFileSizeEx(f, &sz) || sz.QuadPart < 0 || sz.QuadPart > 16 * 1024 * 1024) {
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

inline bool writeAllBytesAtomic(const Str &path, const void *data, size_t size) {
    ensureDir(parentDir(path));
    Str tmp =
        path + L".tmp." + std::to_wstring(GetCurrentProcessId()) + L"." + std::to_wstring(GetTickCount64());
    HANDLE f =
        CreateFileW(tmp.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (f == INVALID_HANDLE_VALUE) {
        return false;
    }
    DWORD written = 0;
    bool ok = size == 0 || (WriteFile(f, data, (DWORD)size, &written, nullptr) && written == size);
    if (ok) {
        FlushFileBuffers(f);
    }
    CloseHandle(f);
    if (ok) {
        ok = MoveFileExW(tmp.c_str(), path.c_str(), MOVEFILE_WRITE_THROUGH | MOVEFILE_REPLACE_EXISTING) != 0;
    }
    if (!ok) {
        DeleteFileW(tmp.c_str());
    }
    return ok;
}

inline bool copyFileBestEffort(const Str &src, const Str &dst) {
    if (!fileExists(src)) {
        return false;
    }
    ensureDir(parentDir(dst));
    if (CopyFileW(src.c_str(), dst.c_str(), FALSE)) {
        return true;
    }
    // Fallback read/write with permissive share mode in case a file is still shared-read open.
    HANDLE in = CreateFileW(src.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                            nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (in == INVALID_HANDLE_VALUE) {
        return false;
    }
    HANDLE out =
        CreateFileW(dst.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (out == INVALID_HANDLE_VALUE) {
        CloseHandle(in);
        return false;
    }
    BYTE buf[65536];
    DWORD r = 0, w = 0;
    bool ok = true;
    while (ReadFile(in, buf, sizeof(buf), &r, nullptr) && r > 0) {
        if (!WriteFile(out, buf, r, &w, nullptr) || w != r) {
            ok = false;
            break;
        }
    }
    CloseHandle(out);
    CloseHandle(in);
    if (!ok) {
        DeleteFileW(dst.c_str());
    }
    return ok;
}

inline bool deleteFileBestEffort(const Str &path) {
    if (!fileExists(path)) {
        return true;
    }
    SetFileAttributesW(path.c_str(), FILE_ATTRIBUTE_NORMAL);
    return DeleteFileW(path.c_str()) != 0;
}

inline bool deleteDirRecursive(const Str &dir) {
    if (!dirExists(dir)) {
        return true;
    }
    WIN32_FIND_DATAW fd{};
    HANDLE h = FindFirstFileW((dir + L"\\*").c_str(), &fd);
    if (h != INVALID_HANDLE_VALUE) {
        do {
            if (!wcscmp(fd.cFileName, L".") || !wcscmp(fd.cFileName, L"..")) {
                continue;
            }
            Str child = dir + L"\\" + fd.cFileName;
            if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
                if (fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) {
                    RemoveDirectoryW(child.c_str());
                } else {
                    deleteDirRecursive(child);
                }
            } else {
                SetFileAttributesW(child.c_str(), FILE_ATTRIBUTE_NORMAL);
                DeleteFileW(child.c_str());
            }
        } while (FindNextFileW(h, &fd));
        FindClose(h);
    }
    SetFileAttributesW(dir.c_str(), FILE_ATTRIBUTE_NORMAL);
    return RemoveDirectoryW(dir.c_str()) != 0;
}

inline void copyDirBestEffort(const Str &src, const Str &dst) {
    if (!dirExists(src)) {
        return;
    }
    ensureDir(dst);
    WIN32_FIND_DATAW fd{};
    HANDLE h = FindFirstFileW((src + L"\\*").c_str(), &fd);
    if (h == INVALID_HANDLE_VALUE) {
        return;
    }
    do {
        if (!wcscmp(fd.cFileName, L".") || !wcscmp(fd.cFileName, L"..")) {
            continue;
        }
        Str s = src + L"\\" + fd.cFileName;
        Str d = dst + L"\\" + fd.cFileName;
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
            if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT)) {
                copyDirBestEffort(s, d);
            }
        } else {
            copyFileBestEffort(s, d);
        }
    } while (FindNextFileW(h, &fd));
    FindClose(h);
}

inline bool hasAnyFile(const Str &dir) {
    if (!dirExists(dir)) {
        return false;
    }
    WIN32_FIND_DATAW fd{};
    HANDLE h = FindFirstFileW((dir + L"\\*").c_str(), &fd);
    if (h == INVALID_HANDLE_VALUE) {
        return false;
    }
    bool found = false;
    do {
        if (!wcscmp(fd.cFileName, L".") || !wcscmp(fd.cFileName, L"..")) {
            continue;
        }
        Str child = dir + L"\\" + fd.cFileName;
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
            if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) && hasAnyFile(child)) {
                found = true;
                break;
            }
        } else {
            found = true;
            break;
        }
    } while (FindNextFileW(h, &fd));
    FindClose(h);
    return found;
}

inline Str timestampTag() {
    SYSTEMTIME st{};
    GetLocalTime(&st);
    wchar_t buf[32]{};
    wsprintfW(buf, L"%04u%02u%02u_%02u%02u%02u", st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute,
              st.wSecond);
    return buf;
}

inline void pruneBackups(const Str &parent, const Str &prefix, size_t keepMax = 5) {
    if (!dirExists(parent)) {
        return;
    }
    std::vector<Str> names;
    WIN32_FIND_DATAW fd{};
    HANDLE h = FindFirstFileW((parent + L"\\" + prefix + L"*").c_str(), &fd);
    if (h == INVALID_HANDLE_VALUE) {
        return;
    }
    do {
        if ((fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) && wcscmp(fd.cFileName, L".") &&
            wcscmp(fd.cFileName, L"..")) {
            names.push_back(fd.cFileName);
        }
    } while (FindNextFileW(h, &fd));
    FindClose(h);
    std::sort(names.begin(), names.end());
    if (names.size() > keepMax) {
        for (size_t i = 0; i + keepMax < names.size(); ++i) {
            deleteDirRecursive(parent + L"\\" + names[i]);
        }
    }
}

// ============================================================
// Battle.net Process Management & Launching
// ============================================================

struct ProcInfo {
    DWORD pid = 0;
    bool isClient = false;
    bool isAgent = false;
    Str exePath;
};

inline std::vector<ProcInfo> listBattleNetProcesses() {
    std::vector<ProcInfo> out;
    DWORD mine = 0;
    if (!ProcessIdToSessionId(GetCurrentProcessId(), &mine)) {
        return out;
    }
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap == INVALID_HANDLE_VALUE) {
        return out;
    }
    PROCESSENTRY32W pe{};
    pe.dwSize = sizeof(pe);
    for (BOOL ok = Process32FirstW(snap, &pe); ok; ok = Process32NextW(snap, &pe)) {
        bool cli = isBattleNetClientExeName(pe.szExeFile);
        bool ag = isBattleNetAgentExeName(pe.szExeFile);
        if (!cli && !ag) {
            continue;
        }
        DWORD sess = 0;
        if (!ProcessIdToSessionId(pe.th32ProcessID, &sess) || sess != mine) {
            continue;
        }
        out.push_back({pe.th32ProcessID, cli, ag, cli ? exeOf(pe.th32ProcessID) : Str()});
    }
    CloseHandle(snap);
    return out;
}

inline bool isBattleNetRunning() {
    return !listBattleNetProcesses().empty();
}

inline bool isBattleNetClientRunning() {
    for (const auto &p : listBattleNetProcesses()) {
        if (p.isClient) {
            return true;
        }
    }
    return false;
}

inline Str findBattleNetExe() {
    // 1. Prefer currently running Battle.net.exe path
    for (const auto &p : listBattleNetProcesses()) {
        if (p.isClient && battle(p.exePath) && fileExists(p.exePath)) {
            return p.exePath;
        }
    }
    // 2. Check uninstall registry (WOW6432Node & native)
    const wchar_t *keys[] = {
        L"SOFTWARE\\WOW6432Node\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\Battle.net",
        L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\Battle.net"};
    for (const wchar_t *k : keys) {
        wchar_t loc[1024]{};
        DWORD sz = sizeof(loc);
        if (RegGetValueW(HKEY_LOCAL_MACHINE, k, L"InstallLocation", RRF_RT_REG_SZ, nullptr, loc, &sz) ==
            ERROR_SUCCESS) {
            Str dir = loc;
            while (!dir.empty() && (dir.back() == L'\\' || dir.back() == L'/')) {
                dir.pop_back();
            }
            Str exe = dir + L"\\Battle.net.exe";
            if (fileExists(exe)) {
                return exe;
            }
        }
    }
    // 3. Default install location
    Str def = L"C:\\Program Files (x86)\\Battle.net\\Battle.net.exe";
    if (fileExists(def)) {
        return def;
    }
    return {};
}

struct CloseCtx {
    std::vector<DWORD> pids;
};

inline BOOL CALLBACK closeBattleNetWindowsProc(HWND hwnd, LPARAM lp) {
    auto *ctx = (CloseCtx *)lp;
    if (!IsWindowVisible(hwnd)) {
        return TRUE;
    }
    DWORD pid = pidOf(hwnd);
    if (std::find(ctx->pids.begin(), ctx->pids.end(), pid) != ctx->pids.end()) {
        PostMessageW(hwnd, WM_CLOSE, 0, 0);
    }
    return TRUE;
}

// Gracefully asks Battle.net to close (giving it a moment to flush if configured to exit),
// then automatically terminates remaining Battle.net* and Agent.exe processes so the user
// never has to manually exit from the system tray.
inline bool stopAllBattleNet(bool gracefulFirst) {
    auto procs = listBattleNetProcesses();
    if (procs.empty()) {
        return true;
    }
    if (gracefulFirst) {
        CloseCtx ctx;
        for (const auto &p : procs) {
            if (p.isClient) {
                ctx.pids.push_back(p.pid);
            }
        }
        if (!ctx.pids.empty()) {
            EnumWindows(closeBattleNetWindowsProc, (LPARAM)&ctx);
            ULONGLONG deadline = GetTickCount64() + 2000;
            while (GetTickCount64() < deadline) {
                if (!isBattleNetClientRunning()) {
                    break;
                }
                Sleep(100);
            }
        }
    }
    for (int pass = 0; pass < 5; ++pass) {
        procs = listBattleNetProcesses();
        if (procs.empty()) {
            break;
        }
        std::vector<HANDLE> handles;
        for (const auto &p : procs) {
            HANDLE h = OpenProcess(PROCESS_TERMINATE | SYNCHRONIZE, FALSE, p.pid);
            if (h) {
                TerminateProcess(h, 0);
                handles.push_back(h);
            }
        }
        for (HANDLE h : handles) {
            WaitForSingleObject(h, 3000);
            CloseHandle(h);
        }
        Sleep(250);
    }
    bool clean = !isBattleNetRunning();
    if (clean) {
        Sleep(700); // Allow Windows to finish releasing SQLite/cache file handles
    }
    return clean;
}

inline bool launchBattleNet(const Str &preferredExe = L"") {
    Str exe = !preferredExe.empty() && fileExists(preferredExe) ? preferredExe : findBattleNetExe();
    if (exe.empty()) {
        return false;
    }
    Str dir = parentDir(exe);
    HINSTANCE res = ShellExecuteW(nullptr, L"open", exe.c_str(), nullptr, dir.c_str(), SW_SHOWNORMAL);
    return (INT_PTR)res > 32;
}

// ============================================================
// Auth Registry Snapshot / Restore / Clear (DPAPI-protected)
// ============================================================

struct RegEntry {
    Str keyPath;
    Str valueName;
    DWORD valueType = REG_NONE;
    std::vector<BYTE> data;
};

constexpr const wchar_t *AUTH_FULL_KEYS[] = {L"Software\\Blizzard Entertainment\\Battle.net\\UnifiedAuth",
                                             L"Software\\Blizzard Entertainment\\Battle.net\\Identity",
                                             L"Software\\Blizzard Entertainment\\Battle.net\\EncryptionKey"};
constexpr const wchar_t *LAUNCH_OPTIONS_KEY = L"Software\\Blizzard Entertainment\\Battle.net\\Launch Options";
constexpr const wchar_t *LAUNCH_TOKEN_VALUE = L"URI_TOKEN";

inline void collectRegValues(const wchar_t *keyPath, const wchar_t *onlyValue, std::vector<RegEntry> &out) {
    HKEY hk = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, keyPath, 0, KEY_READ, &hk) != ERROR_SUCCESS) {
        return;
    }
    if (onlyValue) {
        DWORD type = 0, cb = 0;
        if (RegQueryValueExW(hk, onlyValue, nullptr, &type, nullptr, &cb) == ERROR_SUCCESS) {
            std::vector<BYTE> data(cb);
            if (cb == 0 ||
                RegQueryValueExW(hk, onlyValue, nullptr, &type, data.data(), &cb) == ERROR_SUCCESS) {
                data.resize(cb);
                out.push_back({keyPath, onlyValue, type, std::move(data)});
            }
        }
        RegCloseKey(hk);
        return;
    }
    DWORD valCount = 0, maxName = 0, maxData = 0;
    if (RegQueryInfoKeyW(hk, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, &valCount, &maxName,
                         &maxData, nullptr, nullptr) == ERROR_SUCCESS) {
        std::vector<wchar_t> nameBuf(maxName + 2);
        std::vector<BYTE> dataBuf(maxData + 2);
        for (DWORD i = 0; i < valCount; ++i) {
            DWORD nl = maxName + 1;
            DWORD dl = maxData + 1;
            DWORD type = 0;
            if (RegEnumValueW(hk, i, nameBuf.data(), &nl, nullptr, &type, dataBuf.data(), &dl) ==
                ERROR_SUCCESS) {
                RegEntry e;
                e.keyPath = keyPath;
                e.valueName.assign(nameBuf.data(), nl);
                e.valueType = type;
                e.data.assign(dataBuf.data(), dataBuf.data() + dl);
                out.push_back(std::move(e));
            }
        }
    }
    RegCloseKey(hk);
}

inline void deleteRegValues(const wchar_t *keyPath, const wchar_t *onlyValue) {
    HKEY hk = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, keyPath, 0, KEY_READ | KEY_SET_VALUE, &hk) != ERROR_SUCCESS) {
        return;
    }
    if (onlyValue) {
        RegDeleteValueW(hk, onlyValue);
        RegCloseKey(hk);
        return;
    }
    std::vector<Str> names;
    DWORD valCount = 0, maxName = 0;
    if (RegQueryInfoKeyW(hk, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, &valCount, &maxName,
                         nullptr, nullptr, nullptr) == ERROR_SUCCESS) {
        std::vector<wchar_t> nameBuf(maxName + 2);
        for (DWORD i = 0; i < valCount; ++i) {
            DWORD nl = maxName + 1;
            if (RegEnumValueW(hk, i, nameBuf.data(), &nl, nullptr, nullptr, nullptr, nullptr) ==
                ERROR_SUCCESS) {
                names.emplace_back(nameBuf.data(), nl);
            }
        }
    }
    for (const auto &n : names) {
        RegDeleteValueW(hk, n.c_str());
    }
    RegCloseKey(hk);
}

inline std::vector<RegEntry> collectAllAuthReg() {
    std::vector<RegEntry> entries;
    for (const wchar_t *k : AUTH_FULL_KEYS) {
        collectRegValues(k, nullptr, entries);
    }
    collectRegValues(LAUNCH_OPTIONS_KEY, LAUNCH_TOKEN_VALUE, entries);
    return entries;
}

inline bool saveRegEntriesProtected(const Str &path, const std::vector<RegEntry> &entries) {
    std::vector<BYTE> plain;
    auto pushU32 = [&](uint32_t v) {
        const BYTE *p = (const BYTE *)&v;
        plain.insert(plain.end(), p, p + 4);
    };
    const char magic[8] = {'S', 'D', 'B', 'N', 'R', 'E', 'G', '1'};
    plain.insert(plain.end(), (const BYTE *)magic, (const BYTE *)magic + 8);
    pushU32((uint32_t)entries.size());
    for (const auto &e : entries) {
        pushU32((uint32_t)e.keyPath.size());
        const BYTE *kp = (const BYTE *)e.keyPath.data();
        plain.insert(plain.end(), kp, kp + e.keyPath.size() * sizeof(wchar_t));
        pushU32((uint32_t)e.valueName.size());
        const BYTE *vn = (const BYTE *)e.valueName.data();
        plain.insert(plain.end(), vn, vn + e.valueName.size() * sizeof(wchar_t));
        pushU32((uint32_t)e.valueType);
        pushU32((uint32_t)e.data.size());
        plain.insert(plain.end(), e.data.begin(), e.data.end());
    }
    DATA_BLOB src{(DWORD)plain.size(), plain.data()}, dst{};
    bool ok = CryptProtectData(&src, L"StarDockBN.Auth", nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN,
                               &dst);
    SecureZeroMemory(plain.data(), plain.size());
    if (!ok) {
        return false;
    }
    bool wrote = writeAllBytesAtomic(path, dst.pbData, dst.cbData);
    LocalFree(dst.pbData);
    return wrote;
}

inline bool loadRegEntriesProtected(const Str &path, std::vector<RegEntry> &out) {
    out.clear();
    std::string raw;
    if (!readAllBytes(path, raw) || raw.empty()) {
        return false;
    }
    DATA_BLOB src{(DWORD)raw.size(), (BYTE *)raw.data()}, dst{};
    if (!CryptUnprotectData(&src, nullptr, nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &dst)) {
        return false;
    }
    const BYTE *p = dst.pbData;
    size_t sz = dst.cbData, off = 0;
    auto readU32 = [&](uint32_t &v) -> bool {
        if (off + 4 > sz) {
            return false;
        }
        memcpy(&v, p + off, 4);
        off += 4;
        return true;
    };
    bool ok = sz >= 12 && memcmp(p, "SDBNREG1", 8) == 0;
    off = 8;
    uint32_t count = 0;
    ok = ok && readU32(count) && count <= 512;
    for (uint32_t i = 0; ok && i < count; ++i) {
        uint32_t kl = 0, vl = 0, type = 0, dl = 0;
        if (!readU32(kl) || kl > 512 || off + kl * sizeof(wchar_t) > sz) {
            ok = false;
            break;
        }
        RegEntry e;
        e.keyPath.assign((const wchar_t *)(p + off), kl);
        off += kl * sizeof(wchar_t);
        if (!readU32(vl) || vl > 512 || off + vl * sizeof(wchar_t) > sz) {
            ok = false;
            break;
        }
        e.valueName.assign((const wchar_t *)(p + off), vl);
        off += vl * sizeof(wchar_t);
        if (!readU32(type) || !readU32(dl) || dl > 4 * 1024 * 1024 || off + dl > sz) {
            ok = false;
            break;
        }
        e.valueType = type;
        e.data.assign(p + off, p + off + dl);
        off += dl;
        out.push_back(std::move(e));
    }
    SecureZeroMemory(dst.pbData, dst.cbData);
    LocalFree(dst.pbData);
    if (!ok) {
        out.clear();
    }
    return ok;
}

inline void clearBattleNetAuthRegistry(bool backup) {
    if (backup) {
        auto entries = collectAllAuthReg();
        if (!entries.empty()) {
            Str bRoot = backupsRootDir();
            if (!bRoot.empty()) {
                Str bDir = bRoot + L"\\reg_" + timestampTag();
                saveRegEntriesProtected(bDir + L"\\auth.dat", entries);
                pruneBackups(bRoot, L"reg_", 5);
            }
        }
    }
    for (const wchar_t *k : AUTH_FULL_KEYS) {
        deleteRegValues(k, nullptr);
    }
    deleteRegValues(LAUNCH_OPTIONS_KEY, LAUNCH_TOKEN_VALUE);
}

inline bool restoreBattleNetAuthRegistry(const Str &authPath) {
    std::vector<RegEntry> entries;
    if (!loadRegEntriesProtected(authPath, entries) || entries.empty()) {
        return false;
    }
    clearBattleNetAuthRegistry(true);
    for (const auto &e : entries) {
        HKEY hk = nullptr;
        if (RegCreateKeyExW(HKEY_CURRENT_USER, e.keyPath.c_str(), 0, nullptr, 0, KEY_SET_VALUE, nullptr, &hk,
                            nullptr) == ERROR_SUCCESS) {
            RegSetValueExW(hk, e.valueName.c_str(), 0, e.valueType, e.data.empty() ? nullptr : e.data.data(),
                           (DWORD)e.data.size());
            RegCloseKey(hk);
        }
    }
    return true;
}

// ============================================================
// Battle.net Session Snapshot & Switch Engine
// ============================================================

inline int detectCurrentBattleNetRegion() {
    std::string cfg;
    if (!readAllBytes(bnetConfigPath(), cfg)) {
        return -1;
    }
    return inferRegionFromConfig(cfg);
}

inline bool hasLiveAuthToCapture() {
    return fileExists(bnetConfigPath()) && !collectAllAuthReg().empty();
}

inline bool isSessionDirUsable(const Str &dir) {
    if (dir.empty() || !dirExists(dir)) {
        return false;
    }
    if (!fileExists(dir + L"\\captured.ok") || !fileExists(dir + L"\\Battle.net.config")) {
        return false;
    }
    Str authPath = dir + L"\\Registry\\auth.dat";
    if (!fileExists(authPath)) {
        return false;
    }
    Str local = dir + L"\\Local";
    return hasAnyFile(local + L"\\Account") || hasAnyFile(local + L"\\BrowserCaches") ||
           hasAnyFile(local + L"\\Cache") || fileExists(local + L"\\CachedData.db");
}

inline bool hasUsableSnapshot(const Str &id) {
    return isSessionDirUsable(sessionDirFor(id));
}

inline void refreshSnapshotFlags(Model &m) {
    for (int i = 0; i < MAX_ACCOUNTS; ++i) {
        m.snapped[i] = i < (int)m.accounts.size() && hasUsableSnapshot(m.accounts[i].id);
    }
}

inline void deleteAccountSnapshot(const Str &id) {
    Str dir = sessionDirFor(id);
    if (!dir.empty()) {
        deleteDirRecursive(dir);
    }
}

inline void clearBattleNetLocalState(bool backupAccount) {
    Str local = bnetLocalDir();
    if (local.empty()) {
        return;
    }
    if (backupAccount && dirExists(local + L"\\Account")) {
        Str bRoot = backupsRootDir();
        if (!bRoot.empty()) {
            copyDirBestEffort(local + L"\\Account", bRoot + L"\\local_" + timestampTag() + L"\\Account");
            pruneBackups(bRoot, L"local_", 5);
        }
    }
    deleteDirRecursive(local + L"\\Account");
    deleteDirRecursive(local + L"\\BrowserCaches");
    deleteDirRecursive(local + L"\\Cache");
    deleteFileBestEffort(local + L"\\CachedData.db");
    deleteFileBestEffort(local + L"\\CachedData.db-wal");
    deleteFileBestEffort(local + L"\\CachedData.db-shm");
}

// Saves current Battle.net config + local state + auth registry into sessions\<id>.
// Assumes Battle.net processes are ALREADY stopped!
inline bool captureStoppedSessionTo(const Str &id, Str &errOut) {
    Str dstDir = sessionDirFor(id);
    if (dstDir.empty()) {
        errOut = L"账号目录无效";
        return false;
    }
    Str cfgPath = bnetConfigPath();
    if (!fileExists(cfgPath)) {
        errOut = L"未找到战网配置文件，请先登录战网";
        return false;
    }
    Str cand = dstDir + L".cand";
    Str bak = dstDir + L".bak";
    deleteDirRecursive(cand);
    ensureDir(cand);

    // 1. Copy Battle.net.config
    if (!copyFileBestEffort(cfgPath, cand + L"\\Battle.net.config")) {
        deleteDirRecursive(cand);
        errOut = L"复制战网配置失败";
        return false;
    }

    // 2. Copy Local state
    Str srcLocal = bnetLocalDir();
    Str dstLocal = cand + L"\\Local";
    ensureDir(dstLocal);
    if (!srcLocal.empty()) {
        copyDirBestEffort(srcLocal + L"\\Account", dstLocal + L"\\Account");
        copyDirBestEffort(srcLocal + L"\\BrowserCaches", dstLocal + L"\\BrowserCaches");
        copyDirBestEffort(srcLocal + L"\\Cache", dstLocal + L"\\Cache");
        copyFileBestEffort(srcLocal + L"\\CachedData.db", dstLocal + L"\\CachedData.db");
        copyFileBestEffort(srcLocal + L"\\CachedData.db-wal", dstLocal + L"\\CachedData.db-wal");
        copyFileBestEffort(srcLocal + L"\\CachedData.db-shm", dstLocal + L"\\CachedData.db-shm");
    }

    // 3. Save DPAPI-encrypted auth registry snapshot
    auto regEntries = collectAllAuthReg();
    if (regEntries.empty() || !saveRegEntriesProtected(cand + L"\\Registry\\auth.dat", regEntries)) {
        deleteDirRecursive(cand);
        errOut = L"未检测到有效登录认证，请先登录到战网主界面";
        return false;
    }

    // 4. Write marker & verify
    const char okMark[] = "ok\n";
    writeAllBytesAtomic(cand + L"\\captured.ok", okMark, sizeof(okMark) - 1);
    if (!isSessionDirUsable(cand)) {
        deleteDirRecursive(cand);
        errOut = L"登录状态不完整，请先登录到战网主界面";
        return false;
    }

    // 5. Atomic commit: swap cand -> dstDir
    deleteDirRecursive(bak);
    bool hadOld = dirExists(dstDir);
    if (hadOld && !MoveFileW(dstDir.c_str(), bak.c_str())) {
        deleteDirRecursive(cand);
        errOut = L"替换旧快照目录失败";
        return false;
    }
    if (!MoveFileW(cand.c_str(), dstDir.c_str())) {
        if (hadOld) {
            MoveFileW(bak.c_str(), dstDir.c_str());
        }
        deleteDirRecursive(cand);
        errOut = L"提交快照目录失败";
        return false;
    }
    deleteDirRecursive(bak);
    return true;
}

inline bool restoreSessionFrom(const Str &id, Str &errOut) {
    Str srcDir = sessionDirFor(id);
    if (!isSessionDirUsable(srcDir)) {
        errOut = L"缺少有效登录态快照";
        return false;
    }
    Str local = bnetLocalDir();
    Str srcLocal = srcDir + L"\\Local";
    clearBattleNetLocalState(true);
    if (!local.empty()) {
        if (dirExists(srcLocal + L"\\Account")) {
            copyDirBestEffort(srcLocal + L"\\Account", local + L"\\Account");
        }
        if (dirExists(srcLocal + L"\\BrowserCaches")) {
            copyDirBestEffort(srcLocal + L"\\BrowserCaches", local + L"\\BrowserCaches");
        }
        if (dirExists(srcLocal + L"\\Cache")) {
            copyDirBestEffort(srcLocal + L"\\Cache", local + L"\\Cache");
        }
        copyFileBestEffort(srcLocal + L"\\CachedData.db", local + L"\\CachedData.db");
        copyFileBestEffort(srcLocal + L"\\CachedData.db-wal", local + L"\\CachedData.db-wal");
        copyFileBestEffort(srcLocal + L"\\CachedData.db-shm", local + L"\\CachedData.db-shm");
    }
    if (!restoreBattleNetAuthRegistry(srcDir + L"\\Registry\\auth.dat")) {
        errOut = L"恢复登录认证失败";
        return false;
    }
    if (!copyFileBestEffort(srcDir + L"\\Battle.net.config", bnetConfigPath())) {
        errOut = L"恢复战网配置失败";
        return false;
    }
    return true;
}

inline bool writeCleanRegionConfig(int targetRegion, Str &errOut) {
    Str cfgPath = bnetConfigPath();
    if (cfgPath.empty()) {
        errOut = L"无法定位战网配置路径";
        return false;
    }
    std::string existing, updated;
    readAllBytes(cfgPath, existing);
    if (!buildCrossRegionLoginConfig(existing, targetRegion, updated)) {
        errOut = L"生成目标地区配置失败";
        return false;
    }
    if (!writeAllBytesAtomic(cfgPath, updated.data(), updated.size())) {
        errOut = L"写入战网配置失败";
        return false;
    }
    return true;
}

} // namespace star
