#pragma once
#include <shlobj.h>
#include <wincrypt.h>
#include "model.hpp"

namespace star {

inline Str storagePath() {
    wchar_t root[MAX_PATH]{};
    if (FAILED(SHGetFolderPathW(nullptr, CSIDL_LOCAL_APPDATA, nullptr, SHGFP_TYPE_CURRENT, root))) {
        return {};
    }
    return Str(root) + L"\\StarDockBN";
}

inline Str generateAccountId() {
    uint64_t r = 0;
    HCRYPTPROV prov = 0;
    if (CryptAcquireContextW(&prov, nullptr, nullptr, PROV_RSA_FULL, CRYPT_VERIFYCONTEXT | CRYPT_SILENT)) {
        CryptGenRandom(prov, sizeof(r), (BYTE *)&r);
        CryptReleaseContext(prov, 0);
    }
    if (!r) {
        static uint64_t seq = 1;
        r = GetTickCount64() ^ ((uint64_t)GetCurrentProcessId() << 32) ^ (++seq * 0x9e3779b97f4a7c15ull);
    }
    static const wchar_t hex[] = L"0123456789abcdef";
    Str out = L"acc_";
    for (int i = 15; i >= 0; --i) {
        out.push_back(hex[(r >> (i * 4)) & 0xf]);
    }
    return out;
}

inline bool writeAccounts(const std::vector<Profile> &a, const Str &activeId = L"") {
    Str dir = storagePath();
    if (dir.empty() || (!CreateDirectoryW(dir.c_str(), nullptr) && GetLastError() != ERROR_ALREADY_EXISTS)) {
        return false;
    }
    Str path = dir + L"\\profiles.dat", tmp = path + L".new", buf;
    if (!encode(a, activeId, buf)) {
        return false;
    }
    DATA_BLOB src{(DWORD)(buf.size() * sizeof(wchar_t)), (BYTE *)buf.data()}, dst{};
    bool done =
        CryptProtectData(&src, L"StarDockBN", nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &dst);
    SecureZeroMemory(buf.data(), src.cbData);
    if (!done) {
        return false;
    }
    HANDLE f =
        CreateFileW(tmp.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    bool ok = false;
    if (f != INVALID_HANDLE_VALUE) {
        DWORD n = 0;
        ok = WriteFile(f, dst.pbData, dst.cbData, &n, nullptr) && n == dst.cbData && FlushFileBuffers(f);
        CloseHandle(f);
    }
    LocalFree(dst.pbData);
    if (ok) {
        ok = MoveFileExW(tmp.c_str(), path.c_str(), MOVEFILE_WRITE_THROUGH | MOVEFILE_REPLACE_EXISTING);
    }
    if (!ok) {
        DeleteFileW(tmp.c_str());
    }
    return ok;
}

inline bool readAccounts(Model &m) {
    Str dir = storagePath();
    if (dir.empty()) {
        return false;
    }
    Str path = dir + L"\\profiles.dat";
    HANDLE f = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING,
                           FILE_ATTRIBUTE_NORMAL, nullptr);
    if (f == INVALID_HANDLE_VALUE) {
        DWORD err = GetLastError();
        return err == ERROR_FILE_NOT_FOUND || err == ERROR_PATH_NOT_FOUND;
    }
    LARGE_INTEGER len{};
    if (!GetFileSizeEx(f, &len) || len.QuadPart < 1 || len.QuadPart > 262144) {
        CloseHandle(f);
        return false;
    }
    std::vector<BYTE> data((size_t)len.QuadPart);
    DWORD n = 0;
    bool ok = ReadFile(f, data.data(), (DWORD)data.size(), &n, nullptr) && n == data.size();
    CloseHandle(f);
    if (!ok) {
        return false;
    }
    DATA_BLOB src{n, data.data()}, dst{};
    if (!CryptUnprotectData(&src, nullptr, nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &dst)) {
        return false;
    }
    Str buf((wchar_t *)dst.pbData, dst.cbData / sizeof(wchar_t));
    SecureZeroMemory(dst.pbData, dst.cbData);
    LocalFree(dst.pbData);
    bool validFile = dst.cbData % sizeof(wchar_t) == 0 && decode(buf, m);
    SecureZeroMemory(buf.data(), buf.size() * sizeof(wchar_t));
    return validFile;
}

constexpr auto RUNKEY = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
constexpr auto PREFKEY = L"Software\\StarDockBN";

inline bool readPrefDword(const wchar_t *name, DWORD &out) {
    DWORD sz = sizeof(out);
    return RegGetValueW(HKEY_CURRENT_USER, PREFKEY, name, RRF_RT_REG_DWORD, nullptr, &out, &sz) ==
           ERROR_SUCCESS;
}

inline void writePrefDword(const wchar_t *name, DWORD val) {
    RegSetKeyValueW(HKEY_CURRENT_USER, PREFKEY, name, REG_DWORD, &val, sizeof(val));
}

inline bool showFloatEnabled() {
    DWORD v = 1;
    return !readPrefDword(L"ShowFloat", v) || v != 0;
}

inline void setShowFloat(bool on) {
    writePrefDword(L"ShowFloat", on ? 1u : 0u);
}

inline bool loadFloatPos(int &x, int &y) {
    DWORD dx = 0, dy = 0;
    if (!readPrefDword(L"FloatX", dx) || !readPrefDword(L"FloatY", dy)) {
        return false;
    }
    x = (int)dx;
    y = (int)dy;
    return true;
}

inline void saveFloatPos(int x, int y) {
    writePrefDword(L"FloatX", (DWORD)x);
    writePrefDword(L"FloatY", (DWORD)y);
}

inline bool guideSeen() {
    DWORD v = 0;
    return readPrefDword(L"GuideSeen", v) && v != 0;
}

inline void setGuideSeen(bool seen) {
    writePrefDword(L"GuideSeen", seen ? 1u : 0u);
}

inline Str cmdLine() {
    wchar_t name[2048]{};
    DWORD n = GetModuleFileNameW(nullptr, name, 2048);
    return L"\"" + Str(name, n) + L"\"";
}

inline bool startEnabled() {
    wchar_t value[2048]{};
    DWORD n = sizeof(value);
    return RegGetValueW(HKEY_CURRENT_USER, RUNKEY, L"StarDockBN", RRF_RT_REG_SZ, nullptr, value, &n) ==
               ERROR_SUCCESS &&
           cmdLine() == value;
}

inline bool setStart(bool on) {
    Str cmd = cmdLine();
    if (on) {
        return RegSetKeyValueW(HKEY_CURRENT_USER, RUNKEY, L"StarDockBN", REG_SZ, cmd.c_str(),
                               (DWORD)((cmd.size() + 1) * sizeof(wchar_t))) == ERROR_SUCCESS;
    }
    return RegDeleteKeyValueW(HKEY_CURRENT_USER, RUNKEY, L"StarDockBN") == ERROR_SUCCESS;
}

} // namespace star
