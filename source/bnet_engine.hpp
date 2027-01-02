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

inline bool isReparsePoint(const Str &path) {
    if (path.empty()) {
        return false;
    }
    DWORD attr = GetFileAttributesW(path.c_str());
    return attr != INVALID_FILE_ATTRIBUTES && (attr & FILE_ATTRIBUTE_REPARSE_POINT) != 0;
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
    if (dir.empty() || isReparsePoint(dir)) {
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
    if (path.empty() || isReparsePoint(path)) {
        return false;
    }
    if (!ensureDir(parentDir(path))) {
        return false;
    }
    static uint32_t seq = 0;
    Str tmp = path + L".tmp." + std::to_wstring(GetCurrentProcessId()) + L"." +
              std::to_wstring(GetTickCount64()) + L"." + std::to_wstring(++seq);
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
    if (src.empty() || dst.empty() || isReparsePoint(src) || isReparsePoint(dst)) {
        return false;
    }
    if (!fileExists(src)) {
        return false;
    }
    if (!ensureDir(parentDir(dst))) {
        return false;
    }
    // Always copy through a unique temporary file and atomically swap into dst so failures never erase dst.
    static uint32_t seq = 0;
    Str tmp = dst + L".tmp." + std::to_wstring(GetCurrentProcessId()) + L"." +
              std::to_wstring(GetTickCount64()) + L"." + std::to_wstring(++seq);
    bool ok = CopyFileW(src.c_str(), tmp.c_str(), FALSE) != 0;
    if (!ok) {
        HANDLE in = CreateFileW(src.c_str(), GENERIC_READ,
                                FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
                                OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL | FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
        if (in == INVALID_HANDLE_VALUE) {
            return false;
        }
        BY_HANDLE_FILE_INFORMATION fi{};
        if (!GetFileInformationByHandle(in, &fi) || (fi.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) ||
            (fi.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) {
            CloseHandle(in);
            return false;
        }
        HANDLE out = CreateFileW(tmp.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL,
                                 nullptr);
        if (out == INVALID_HANDLE_VALUE) {
            CloseHandle(in);
            return false;
        }
        BYTE buf[65536];
        DWORD r = 0, w = 0;
        ok = true;
        for (;;) {
            if (!ReadFile(in, buf, sizeof(buf), &r, nullptr)) {
                ok = false;
                break;
            }
            if (r == 0) {
                break;
            }
            if (!WriteFile(out, buf, r, &w, nullptr) || w != r) {
                ok = false;
                break;
            }
        }
        if (ok) {
            ok = FlushFileBuffers(out) != 0;
        }
        CloseHandle(out);
        CloseHandle(in);
    }
    if (ok) {
        SetFileAttributesW(tmp.c_str(), FILE_ATTRIBUTE_NORMAL);
        ok = MoveFileExW(tmp.c_str(), dst.c_str(), MOVEFILE_WRITE_THROUGH | MOVEFILE_REPLACE_EXISTING) != 0;
    }
    if (!ok) {
        DeleteFileW(tmp.c_str());
    }
    return ok;
}

inline bool deleteFileBestEffort(const Str &path) {
    DWORD attr = GetFileAttributesW(path.c_str());
    if (attr == INVALID_FILE_ATTRIBUTES) {
        return true;
    }
    if (!(attr & FILE_ATTRIBUTE_REPARSE_POINT)) {
        SetFileAttributesW(path.c_str(), FILE_ATTRIBUTE_NORMAL);
    }
    return DeleteFileW(path.c_str()) != 0;
}

inline bool deleteDirRecursive(const Str &dir) {
    if (dir.empty()) {
        return false;
    }
    DWORD attr = GetFileAttributesW(dir.c_str());
    if (attr == INVALID_FILE_ATTRIBUTES) {
        return true;
    }
    // Critical (H-01): never traverse a top-level junction/symlink; remove only the link itself.
    if (attr & FILE_ATTRIBUTE_REPARSE_POINT) {
        return RemoveDirectoryW(dir.c_str()) != 0;
    }
    if (!(attr & FILE_ATTRIBUTE_DIRECTORY)) {
        return false;
    }
    bool allOk = true;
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
                    if (!RemoveDirectoryW(child.c_str())) {
                        allOk = false;
                    }
                } else if (!deleteDirRecursive(child)) {
                    allOk = false;
                }
            } else {
                if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT)) {
                    SetFileAttributesW(child.c_str(), FILE_ATTRIBUTE_NORMAL);
                }
                if (!DeleteFileW(child.c_str())) {
                    allOk = false;
                }
            }
        } while (FindNextFileW(h, &fd));
        FindClose(h);
    }
    SetFileAttributesW(dir.c_str(), FILE_ATTRIBUTE_NORMAL);
    return RemoveDirectoryW(dir.c_str()) != 0 && allOk;
}

struct CopyBudget {
    size_t maxFiles = 10000;
    uint64_t maxBytes = 512ull * 1024 * 1024;
    uint64_t maxSingleFile = 64ull * 1024 * 1024;
    size_t files = 0;
    uint64_t bytes = 0;
    bool exceeded = false;
};

inline bool copyDirBestEffort(const Str &src, const Str &dst, CopyBudget *budget = nullptr) {
    if (src.empty() || dst.empty() || isReparsePoint(src) || isReparsePoint(dst)) {
        return false;
    }
    if (!dirExists(src)) {
        return false;
    }
    if (!ensureDir(dst)) {
        return false;
    }
    bool allOk = true;
    WIN32_FIND_DATAW fd{};
    HANDLE h = FindFirstFileW((src + L"\\*").c_str(), &fd);
    if (h == INVALID_HANDLE_VALUE) {
        return false;
    }
    do {
        if (!wcscmp(fd.cFileName, L".") || !wcscmp(fd.cFileName, L"..")) {
            continue;
        }
        // Skip all reparse points (both directories and file symlinks).
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) {
            continue;
        }
        Str s = src + L"\\" + fd.cFileName;
        Str d = dst + L"\\" + fd.cFileName;
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
            if (!copyDirBestEffort(s, d, budget)) {
                allOk = false;
                if (budget && budget->exceeded) {
                    break;
                }
            }
        } else {
            uint64_t fsz = ((uint64_t)fd.nFileSizeHigh << 32) | fd.nFileSizeLow;
            if (budget) {
                if (fsz > budget->maxSingleFile) {
                    continue;
                }
                if (budget->files + 1 > budget->maxFiles || budget->bytes + fsz > budget->maxBytes) {
                    budget->exceeded = true;
                    allOk = false;
                    break;
                }
            }
            if (copyFileBestEffort(s, d)) {
                if (budget) {
                    ++budget->files;
                    budget->bytes += fsz;
                }
            } else {
                allOk = false;
            }
        }
    } while (FindNextFileW(h, &fd));
    FindClose(h);
    return allOk;
}

inline bool hasAnyFile(const Str &dir) {
    if (!dirExists(dir) || isReparsePoint(dir)) {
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
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) {
            continue;
        }
        Str child = dir + L"\\" + fd.cFileName;
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
            if (hasAnyFile(child)) {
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
    static uint32_t seq = 0;
    SYSTEMTIME st{};
    GetLocalTime(&st);
    wchar_t buf[64]{};
    wsprintfW(buf, L"%04u%02u%02u_%02u%02u%02u_%03u_%u", st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute,
              st.wSecond, st.wMilliseconds, ++seq);
    return buf;
}

inline void pruneBackups(const Str &parent, const Str &prefix, size_t keepMax = 5) {
    if (!dirExists(parent) || isReparsePoint(parent)) {
        return;
    }
    std::vector<Str> names;
    WIN32_FIND_DATAW fd{};
    HANDLE h = FindFirstFileW((parent + L"\\" + prefix + L"*").c_str(), &fd);
    if (h == INVALID_HANDLE_VALUE) {
        return;
    }
    do {
        if ((fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) &&
            !(fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) && wcscmp(fd.cFileName, L".") &&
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
    FILETIME createTime{};
    bool hasCreateTime = false;
};

inline bool getProcessCreateTime(HANDLE hProc, FILETIME &out) {
    FILETIME exitT{}, kernelT{}, userT{};
    return hProc && GetProcessTimes(hProc, &out, &exitT, &kernelT, &userT) != 0;
}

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
        bool maybeCli = isBattleNetClientExeName(pe.szExeFile);
        bool maybeAg = isBattleNetAgentExeName(pe.szExeFile);
        if (!maybeCli && !maybeAg) {
            continue;
        }
        DWORD sess = 0;
        if (!ProcessIdToSessionId(pe.th32ProcessID, &sess) || sess != mine) {
            continue;
        }
        // Critical (H-03): always inspect full image path so unrelated Agent.exe / battle.net* are never killed.
        Str fullPath = exeOf(pe.th32ProcessID);
        bool cli = maybeCli && isVerifiedBattleNetClientPath(fullPath);
        bool ag = maybeAg && isVerifiedBattleNetAgentPath(fullPath);
        if (!cli && !ag) {
            continue;
        }
        ProcInfo info{pe.th32ProcessID, cli, ag, fullPath, {}, false};
        HANDLE hp = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pe.th32ProcessID);
        if (hp) {
            info.hasCreateTime = getProcessCreateTime(hp, info.createTime);
            CloseHandle(hp);
        }
        out.push_back(std::move(info));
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
    // 1. Prefer currently running verified Battle.net.exe path
    for (const auto &p : listBattleNetProcesses()) {
        if (p.isClient && battle(p.exePath) && fileExists(p.exePath) && !isReparsePoint(p.exePath)) {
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
            if (fileExists(exe) && !isReparsePoint(exe) && isVerifiedBattleNetClientPath(exe)) {
                return exe;
            }
        }
    }
    // 3. Default install location
    Str def = L"C:\\Program Files (x86)\\Battle.net\\Battle.net.exe";
    if (fileExists(def) && !isReparsePoint(def) && isVerifiedBattleNetClientPath(def)) {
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
            ULONGLONG deadline = GetTickCount64() + 2500;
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
            HANDLE h = OpenProcess(PROCESS_TERMINATE | SYNCHRONIZE | PROCESS_QUERY_LIMITED_INFORMATION, FALSE,
                                   p.pid);
            if (h) {
                FILETIME curCt{};
                if (p.hasCreateTime && getProcessCreateTime(h, curCt) &&
                    (curCt.dwLowDateTime != p.createTime.dwLowDateTime ||
                     curCt.dwHighDateTime != p.createTime.dwHighDateTime)) {
                    CloseHandle(h); // PID reused by another process; skip!
                    continue;
                }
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

inline bool isValidRegValueType(DWORD t) {
    return t == REG_SZ || t == REG_EXPAND_SZ || t == REG_BINARY || t == REG_DWORD || t == REG_QWORD ||
           t == REG_MULTI_SZ;
}

inline bool validateRegEntries(const std::vector<RegEntry> &entries) {
    if (entries.empty() || entries.size() > 512) {
        return false;
    }
    for (const auto &e : entries) {
        if (!isAllowedBattleNetRegKey(e.keyPath) || e.valueName.size() > 512 ||
            !isValidRegValueType(e.valueType) || e.data.size() > 4 * 1024 * 1024) {
            return false;
        }
    }
    return true;
}

inline bool saveRegEntriesProtected(const Str &path, const std::vector<RegEntry> &entries) {
    if (!validateRegEntries(entries)) {
        return false;
    }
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
    if (isReparsePoint(path)) {
        return false;
    }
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
    if (!ok || !validateRegEntries(out)) {
        out.clear();
        return false;
    }
    return true;
}

inline bool writeRegEntriesStrict(const std::vector<RegEntry> &entries) {
    if (!validateRegEntries(entries)) {
        return false;
    }
    for (const auto &e : entries) {
        HKEY hk = nullptr;
        if (RegCreateKeyExW(HKEY_CURRENT_USER, e.keyPath.c_str(), 0, nullptr, 0, KEY_SET_VALUE, nullptr, &hk,
                            nullptr) != ERROR_SUCCESS) {
            return false;
        }
        LSTATUS st = RegSetValueExW(hk, e.valueName.c_str(), 0, e.valueType,
                                    e.data.empty() ? nullptr : e.data.data(), (DWORD)e.data.size());
        RegCloseKey(hk);
        if (st != ERROR_SUCCESS) {
            return false;
        }
    }
    return true;
}

inline bool clearBattleNetAuthRegistry(bool backup) {
    if (backup) {
        auto entries = collectAllAuthReg();
        if (!entries.empty()) {
            Str bRoot = backupsRootDir();
            if (bRoot.empty()) {
                return false;
            }
            Str bDir = bRoot + L"\\reg_" + timestampTag();
            if (!saveRegEntriesProtected(bDir + L"\\auth.dat", entries)) {
                return false; // Never wipe live auth when backup fails (M-03)
            }
            pruneBackups(bRoot, L"reg_", 5);
        }
    }
    for (const wchar_t *k : AUTH_FULL_KEYS) {
        deleteRegValues(k, nullptr);
    }
    deleteRegValues(LAUNCH_OPTIONS_KEY, LAUNCH_TOKEN_VALUE);
    return true;
}

inline bool restoreBattleNetAuthRegistry(const Str &authPath) {
    std::vector<RegEntry> entries;
    if (!loadRegEntriesProtected(authPath, entries) || !validateRegEntries(entries)) {
        return false;
    }
    std::vector<RegEntry> prevEntries = collectAllAuthReg();
    if (!clearBattleNetAuthRegistry(true)) {
        return false;
    }
    if (!writeRegEntriesStrict(entries)) {
        // Best-effort rollback to previous live auth entries
        for (const wchar_t *k : AUTH_FULL_KEYS) {
            deleteRegValues(k, nullptr);
        }
        deleteRegValues(LAUNCH_OPTIONS_KEY, LAUNCH_TOKEN_VALUE);
        if (!prevEntries.empty()) {
            writeRegEntriesStrict(prevEntries);
        }
        return false;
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
    if (dir.empty() || !dirExists(dir) || isReparsePoint(dir)) {
        return false;
    }
    if (!fileExists(dir + L"\\captured.ok") || !fileExists(dir + L"\\Battle.net.config")) {
        return false;
    }
    Str authPath = dir + L"\\Registry\\auth.dat";
    std::vector<RegEntry> entries;
    if (!fileExists(authPath) || !loadRegEntriesProtected(authPath, entries)) {
        return false;
    }
    Str local = dir + L"\\Local";
    if (isReparsePoint(local)) {
        return false;
    }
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

inline bool deleteAccountSnapshot(const Str &id) {
    Str dir = sessionDirFor(id);
    if (dir.empty()) {
        return false;
    }
    bool ok = deleteDirRecursive(dir);
    deleteDirRecursive(dir + L".cand");
    deleteDirRecursive(dir + L".bak");
    deleteDirRecursive(dir + L".imp");
    return ok && !dirExists(dir);
}

// Restores any half-committed <id>.bak snapshot left behind by a crash between rename steps.
inline void recoverHalfCommittedSessions() {
    Str root = sessionsRootDir();
    if (root.empty() || !dirExists(root) || isReparsePoint(root)) {
        return;
    }
    WIN32_FIND_DATAW fd{};
    HANDLE h = FindFirstFileW((root + L"\\*").c_str(), &fd);
    if (h == INVALID_HANDLE_VALUE) {
        return;
    }
    do {
        if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) ||
            (fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) || !wcscmp(fd.cFileName, L".") ||
            !wcscmp(fd.cFileName, L"..")) {
            continue;
        }
        Str name = fd.cFileName;
        if (name.size() > 4 && name.substr(name.size() - 4) == L".bak") {
            Str base = name.substr(0, name.size() - 4);
            Str mainDir = root + L"\\" + base;
            Str bakDir = root + L"\\" + name;
            if (!dirExists(mainDir) && isSessionDirUsable(bakDir)) {
                MoveFileW(bakDir.c_str(), mainDir.c_str());
            } else if (dirExists(mainDir) && isSessionDirUsable(mainDir)) {
                deleteDirRecursive(bakDir);
            }
        } else if ((name.size() > 5 && name.substr(name.size() - 5) == L".cand") ||
                   (name.size() > 4 && name.substr(name.size() - 4) == L".imp")) {
            deleteDirRecursive(root + L"\\" + name);
        }
    } while (FindNextFileW(h, &fd));
    FindClose(h);
}

inline bool clearBattleNetLocalState(bool backupAccount) {
    Str local = bnetLocalDir();
    if (local.empty()) {
        return false;
    }
    if (backupAccount && (dirExists(local + L"\\Account") || fileExists(local + L"\\CachedData.db") ||
                          fileExists(bnetConfigPath()))) {
        Str bRoot = backupsRootDir();
        if (bRoot.empty()) {
            return false;
        }
        Str bDir = bRoot + L"\\local_" + timestampTag();
        bool bakOk = true;
        if (dirExists(local + L"\\Account") && !isReparsePoint(local + L"\\Account")) {
            bakOk = copyDirBestEffort(local + L"\\Account", bDir + L"\\Account") && bakOk;
        }
        if (fileExists(local + L"\\CachedData.db") && !isReparsePoint(local + L"\\CachedData.db")) {
            bakOk = copyFileBestEffort(local + L"\\CachedData.db", bDir + L"\\CachedData.db") && bakOk;
        }
        if (fileExists(bnetConfigPath()) && !isReparsePoint(bnetConfigPath())) {
            bakOk = copyFileBestEffort(bnetConfigPath(), bDir + L"\\Battle.net.config") && bakOk;
        }
        if (!bakOk) {
            deleteDirRecursive(bDir);
            return false; // Never wipe live state if backup failed (M-03)
        }
        pruneBackups(bRoot, L"local_", 5);
    }
    deleteDirRecursive(local + L"\\Account");
    deleteDirRecursive(local + L"\\BrowserCaches");
    deleteDirRecursive(local + L"\\Cache");
    deleteFileBestEffort(local + L"\\CachedData.db");
    deleteFileBestEffort(local + L"\\CachedData.db-wal");
    deleteFileBestEffort(local + L"\\CachedData.db-shm");
    return true;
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
    std::string targetCfg;
    Json parsedCfg;
    if (!readAllBytes(srcDir + L"\\Battle.net.config", targetCfg) || !Json::parse(targetCfg, parsedCfg) ||
        !parsedCfg.isObject()) {
        errOut = L"快照配置文件损坏，已中止切换";
        return false;
    }
    std::vector<RegEntry> targetAuth;
    if (!loadRegEntriesProtected(srcDir + L"\\Registry\\auth.dat", targetAuth)) {
        errOut = L"快照认证无效或已损坏，已中止切换";
        return false;
    }

    Str local = bnetLocalDir();
    Str srcLocal = srcDir + L"\\Local";
    Str cfgPath = bnetConfigPath();
    Str rbDir = backupsRootDir() + L"\\rollback_" + timestampTag();
    bool hasLiveCfg = fileExists(cfgPath) && !isReparsePoint(cfgPath);
    std::vector<RegEntry> prevAuth = collectAllAuthReg();
    bool hasRollbackLocal = false;
    if (ensureDir(rbDir)) {
        if (hasLiveCfg) {
            copyFileBestEffort(cfgPath, rbDir + L"\\Battle.net.config");
        }
        if (!local.empty() && dirExists(local + L"\\Account") && !isReparsePoint(local + L"\\Account")) {
            hasRollbackLocal = copyDirBestEffort(local + L"\\Account", rbDir + L"\\Account");
        }
        if (!local.empty() && fileExists(local + L"\\CachedData.db") &&
            !isReparsePoint(local + L"\\CachedData.db")) {
            copyFileBestEffort(local + L"\\CachedData.db", rbDir + L"\\CachedData.db");
        }
    }

    auto rollback = [&]() {
        if (!local.empty() && hasRollbackLocal) {
            deleteDirRecursive(local + L"\\Account");
            copyDirBestEffort(rbDir + L"\\Account", local + L"\\Account");
            if (fileExists(rbDir + L"\\CachedData.db")) {
                copyFileBestEffort(rbDir + L"\\CachedData.db", local + L"\\CachedData.db");
            }
        }
        if (!prevAuth.empty()) {
            for (const wchar_t *k : AUTH_FULL_KEYS) {
                deleteRegValues(k, nullptr);
            }
            deleteRegValues(LAUNCH_OPTIONS_KEY, LAUNCH_TOKEN_VALUE);
            writeRegEntriesStrict(prevAuth);
        }
        if (hasLiveCfg && fileExists(rbDir + L"\\Battle.net.config")) {
            copyFileBestEffort(rbDir + L"\\Battle.net.config", cfgPath);
        }
    };

    if (!clearBattleNetLocalState(true)) {
        deleteDirRecursive(rbDir);
        errOut = L"备份当前本地状态失败，已中止切换";
        return false;
    }

    bool localOk = true;
    if (!local.empty()) {
        if (dirExists(srcLocal + L"\\Account")) {
            localOk = copyDirBestEffort(srcLocal + L"\\Account", local + L"\\Account") && localOk;
        }
        if (dirExists(srcLocal + L"\\BrowserCaches")) {
            copyDirBestEffort(srcLocal + L"\\BrowserCaches", local + L"\\BrowserCaches");
        }
        if (dirExists(srcLocal + L"\\Cache")) {
            copyDirBestEffort(srcLocal + L"\\Cache", local + L"\\Cache");
        }
        if (fileExists(srcLocal + L"\\CachedData.db")) {
            localOk =
                copyFileBestEffort(srcLocal + L"\\CachedData.db", local + L"\\CachedData.db") && localOk;
        }
        copyFileBestEffort(srcLocal + L"\\CachedData.db-wal", local + L"\\CachedData.db-wal");
        copyFileBestEffort(srcLocal + L"\\CachedData.db-shm", local + L"\\CachedData.db-shm");
    }
    if (!localOk) {
        rollback();
        deleteDirRecursive(rbDir);
        errOut = L"恢复本地状态失败，已回滚原账号";
        return false;
    }
    if (!restoreBattleNetAuthRegistry(srcDir + L"\\Registry\\auth.dat")) {
        rollback();
        deleteDirRecursive(rbDir);
        errOut = L"恢复登录认证失败，已回滚原账号";
        return false;
    }
    if (!writeAllBytesAtomic(cfgPath, targetCfg.data(), targetCfg.size())) {
        rollback();
        deleteDirRecursive(rbDir);
        errOut = L"恢复战网配置失败，已回滚原账号";
        return false;
    }
    deleteDirRecursive(rbDir);
    return true;
}

inline std::string wideToUtf8(const Str &w) {
    if (w.empty()) {
        return {};
    }
    int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), nullptr, 0, nullptr, nullptr);
    if (n <= 0) {
        return {};
    }
    std::string out((size_t)n, '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), out.data(), n, nullptr, nullptr);
    return out;
}

inline std::vector<Str> detectBattleNetSavedLogins() {
    std::vector<Str> out;
    std::string cfg;
    if (!readAllBytes(bnetConfigPath(), cfg) || cfg.empty()) {
        return out;
    }
    auto names = extractBattleNetSavedAccounts(cfg);
    out.reserve(names.size());
    for (const auto &s : names) {
        int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), nullptr, 0);
        if (n > 0) {
            Str w((size_t)n, L'\0');
            MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), w.data(), n);
            out.push_back(std::move(w));
        }
    }
    return out;
}

inline bool writeCleanRegionConfig(int targetRegion, Str &errOut, const Str &prefillLogin = L"") {
    Str cfgPath = bnetConfigPath();
    if (cfgPath.empty()) {
        errOut = L"无法定位战网配置路径";
        return false;
    }
    if (isReparsePoint(cfgPath)) {
        errOut = L"战网配置文件异常，已中止写入";
        return false;
    }
    std::string existing, updated;
    if (fileExists(cfgPath)) {
        if (!readAllBytes(cfgPath, existing)) {
            errOut = L"读取原战网配置失败，已中止";
            return false;
        }
        Str bRoot = backupsRootDir();
        if (!bRoot.empty()) {
            Str bDir = bRoot + L"\\cfg_" + timestampTag();
            if (copyFileBestEffort(cfgPath, bDir + L"\\Battle.net.config")) {
                pruneBackups(bRoot, L"cfg_", 5);
            }
        }
    }
    std::string prefillUtf8 = wideToUtf8(prefillLogin);
    if (!buildCrossRegionLoginConfig(existing, targetRegion, updated, prefillUtf8)) {
        errOut = L"战网配置文件损坏，已中止以免丢失游戏配置";
        return false;
    }
    if (!writeAllBytesAtomic(cfgPath, updated.data(), updated.size())) {
        errOut = L"写入战网配置失败";
        return false;
    }
    return true;
}

} // namespace star
