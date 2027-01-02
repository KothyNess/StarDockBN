#pragma once
#include <oleauto.h>
#include <sddl.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <taskschd.h>
#include <wincrypt.h>
#include "model.hpp"
#include "preferences.hpp"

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

inline void applyPrivateUserDacl(const Str &dir) {
    if (dir.empty()) {
        return;
    }
    HANDLE tok = nullptr;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &tok)) {
        return;
    }
    DWORD need = 0;
    GetTokenInformation(tok, TokenUser, nullptr, 0, &need);
    if (need > 0 && need < 4096) {
        std::vector<BYTE> buf(need);
        if (GetTokenInformation(tok, TokenUser, buf.data(), need, &need)) {
            auto *tu = (TOKEN_USER *)buf.data();
            LPWSTR sidStr = nullptr;
            if (ConvertSidToStringSidW(tu->User.Sid, &sidStr) && sidStr) {
                Str sddl = L"D:PAI(A;OICI;FA;;;SY)(A;OICI;FA;;;BA)(A;OICI;FA;;;" + Str(sidStr) + L")";
                PSECURITY_DESCRIPTOR sd = nullptr;
                if (ConvertStringSecurityDescriptorToSecurityDescriptorW(sddl.c_str(), SDDL_REVISION_1, &sd,
                                                                       nullptr) &&
                    sd) {
                    SetFileSecurityW(dir.c_str(), DACL_SECURITY_INFORMATION, sd);
                    LocalFree(sd);
                }
                LocalFree(sidStr);
            }
        }
    }
    CloseHandle(tok);
}

inline bool writeAccounts(const std::vector<Profile> &a, const Str &activeId = L"") {
    Str dir = storagePath();
    if (dir.empty() || (!CreateDirectoryW(dir.c_str(), nullptr) && GetLastError() != ERROR_ALREADY_EXISTS)) {
        return false;
    }
    applyPrivateUserDacl(dir);
    static uint32_t seq = 0;
    Str path = dir + L"\\profiles.dat";
    Str tmp = path + L".tmp." + std::to_wstring(GetCurrentProcessId()) + L"." +
              std::to_wstring(GetTickCount64()) + L"." + std::to_wstring(++seq);
    Str buf;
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
        // Keep a rolling backup of the previous valid profiles.dat before replacing
        DWORD oldAttr = GetFileAttributesW(path.c_str());
        if (oldAttr != INVALID_FILE_ATTRIBUTES && !(oldAttr & FILE_ATTRIBUTE_DIRECTORY) &&
            !(oldAttr & FILE_ATTRIBUTE_REPARSE_POINT)) {
            CopyFileW(path.c_str(), (path + L".bak").c_str(), FALSE);
        }
        ok = MoveFileExW(tmp.c_str(), path.c_str(), MOVEFILE_WRITE_THROUGH | MOVEFILE_REPLACE_EXISTING);
    }
    if (!ok) {
        DeleteFileW(tmp.c_str());
    }
    return ok;
}

inline bool readAccountsFromFile(const Str &path, Model &m, bool &notFound) {
    notFound = false;
    HANDLE f = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING,
                           FILE_ATTRIBUTE_NORMAL, nullptr);
    if (f == INVALID_HANDLE_VALUE) {
        DWORD err = GetLastError();
        notFound = (err == ERROR_FILE_NOT_FOUND || err == ERROR_PATH_NOT_FOUND);
        return false;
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
    bool validFile = false;
    if (dst.cbData % sizeof(wchar_t) == 0) {
        Str buf((wchar_t *)dst.pbData, dst.cbData / sizeof(wchar_t));
        validFile = decode(buf, m);
        SecureZeroMemory(buf.data(), buf.size() * sizeof(wchar_t));
    }
    SecureZeroMemory(dst.pbData, dst.cbData);
    LocalFree(dst.pbData);
    return validFile;
}

inline bool readAccounts(Model &m) {
    Str dir = storagePath();
    if (dir.empty()) {
        return false;
    }
    Str path = dir + L"\\profiles.dat";
    bool notFound = false;
    if (readAccountsFromFile(path, m, notFound)) {
        return true;
    }
    if (notFound) {
        return true;
    }
    // Primary file exists but failed to read/decrypt; try rolling backup without overwriting original
    bool bakMissing = false;
    return readAccountsFromFile(path + L".bak", m, bakMissing);
}

constexpr auto RUNKEY = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
constexpr auto APPROVED_RUNKEY =
    L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\StartupApproved\\Run";
constexpr auto APPROVED_STARTUPKEY =
    L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\StartupApproved\\StartupFolder";
constexpr auto PREFKEY = L"Software\\StarDockBN";
constexpr auto START_NAME = L"StarDockBN";
constexpr auto START_LNK_NAME = L"StarDockBN.lnk";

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

inline bool autoUpdateEnabled() {
    DWORD v = 1;
    return !readPrefDword(L"AutoUpdate", v) || v != 0;
}

inline void setAutoUpdate(bool on) {
    writePrefDword(L"AutoUpdate", on ? 1u : 0u);
}

inline Str exePath() {
    wchar_t name[2048]{};
    DWORD n = GetModuleFileNameW(nullptr, name, 2048);
    return Str(name, n);
}

inline Str exeDir() {
    Str p = exePath();
    size_t pos = p.find_last_of(L"\\/");
    return pos == Str::npos ? Str{} : p.substr(0, pos);
}

inline Str cmdLine() {
    return L"\"" + exePath() + L"\" --autostart";
}

inline Str startupLinkPath() {
    wchar_t dir[MAX_PATH]{};
    if (FAILED(SHGetFolderPathW(nullptr, CSIDL_STARTUP, nullptr, SHGFP_TYPE_CURRENT, dir))) {
        return {};
    }
    return Str(dir) + L"\\" + START_LNK_NAME;
}

inline bool isStartupApprovedDisabled() {
    BYTE buf[32]{};
    DWORD sz = sizeof(buf);
    if (RegGetValueW(HKEY_CURRENT_USER, APPROVED_RUNKEY, START_NAME, RRF_RT_REG_BINARY, nullptr, buf, &sz) ==
            ERROR_SUCCESS &&
        sz >= 1) {
        return (buf[0] & 1u) != 0;
    }
    // Also honor Task Manager disable flag for the StartupFolder fallback shortcut
    sz = sizeof(buf);
    if (RegGetValueW(HKEY_CURRENT_USER, APPROVED_STARTUPKEY, START_LNK_NAME, RRF_RT_REG_BINARY, nullptr, buf,
                     &sz) == ERROR_SUCCESS &&
        sz >= 1) {
        return (buf[0] & 1u) != 0;
    }
    return false;
}

inline void setStartupApprovedState(bool enable) {
    if (enable) {
        BYTE approved[12]{0x02, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0};
        RegSetKeyValueW(HKEY_CURRENT_USER, APPROVED_RUNKEY, START_NAME, REG_BINARY, approved,
                        sizeof(approved));
    } else {
        RegDeleteKeyValueW(HKEY_CURRENT_USER, APPROVED_RUNKEY, START_NAME);
        RegDeleteKeyValueW(HKEY_CURRENT_USER, APPROVED_STARTUPKEY, START_LNK_NAME);
    }
}

inline bool readRunValue(Str &out) {
    wchar_t value[2048]{};
    DWORD n = sizeof(value);
    if (RegGetValueW(HKEY_CURRENT_USER, RUNKEY, START_NAME, RRF_RT_REG_SZ, nullptr, value, &n) !=
        ERROR_SUCCESS) {
        return false;
    }
    out = value;
    return !out.empty();
}

inline Str currentUserAccount() {
    HANDLE tok = nullptr;
    if (OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &tok)) {
        DWORD need = 0;
        GetTokenInformation(tok, TokenUser, nullptr, 0, &need);
        if (need > 0 && need < 4096) {
            std::vector<BYTE> buf(need);
            if (GetTokenInformation(tok, TokenUser, buf.data(), need, &need)) {
                auto *tu = (TOKEN_USER *)buf.data();
                wchar_t name[256]{}, dom[256]{};
                DWORD nl = 256, dl = 256;
                SID_NAME_USE use{};
                if (LookupAccountSidW(nullptr, tu->User.Sid, name, &nl, dom, &dl, &use)) {
                    CloseHandle(tok);
                    return dl > 0 ? (Str(dom) + L"\\" + Str(name)) : Str(name);
                }
            }
        }
        CloseHandle(tok);
    }
    wchar_t user[256]{};
    DWORD ul = 256;
    if (GetUserNameW(user, &ul) && ul > 1) {
        return Str(user);
    }
    return {};
}

namespace detail {

template <class T> struct ComPtr {
    T *p = nullptr;
    ~ComPtr() { reset(); }
    void reset() {
        if (p) {
            p->Release();
            p = nullptr;
        }
    }
    T **put() {
        reset();
        return &p;
    }
    T *operator->() const { return p; }
    explicit operator bool() const { return p != nullptr; }
};

struct Bstr {
    BSTR s = nullptr;
    explicit Bstr(const wchar_t *v) : s(v ? SysAllocString(v) : nullptr) {}
    explicit Bstr(const Str &v) : s(SysAllocString(v.c_str())) {}
    ~Bstr() {
        if (s) {
            SysFreeString(s);
        }
    }
    operator BSTR() const { return s; }
};

struct Variant {
    VARIANT v{};
    Variant() { VariantInit(&v); }
    ~Variant() { VariantClear(&v); }
};

inline bool connectTaskRoot(ComPtr<ITaskService> &svc, ComPtr<ITaskFolder> &root) {
    if (FAILED(CoCreateInstance(CLSID_TaskScheduler, nullptr, CLSCTX_INPROC_SERVER, IID_ITaskService,
                                (void **)svc.put()))) {
        return false;
    }
    Variant empty;
    if (FAILED(svc->Connect(empty.v, empty.v, empty.v, empty.v))) {
        return false;
    }
    Bstr slash(L"\\");
    return SUCCEEDED(svc->GetFolder(slash, root.put())) && root;
}

} // namespace detail

// Fast non-elevated per-user logon task (starts ~2s after logon, avoiding HKCU\Run serial queue delays).
inline bool startTaskMatches(const Str &expectedExe) {
    detail::ComPtr<ITaskService> svc;
    detail::ComPtr<ITaskFolder> root;
    if (!detail::connectTaskRoot(svc, root)) {
        return false;
    }
    detail::ComPtr<IRegisteredTask> task;
    detail::Bstr taskName(START_NAME);
    if (FAILED(root->GetTask(taskName, task.put())) || !task) {
        return false;
    }
    VARIANT_BOOL enabled = VARIANT_FALSE;
    if (FAILED(task->get_Enabled(&enabled)) || enabled == VARIANT_FALSE) {
        return false;
    }
    detail::ComPtr<ITaskDefinition> def;
    if (FAILED(task->get_Definition(def.put())) || !def) {
        return false;
    }
    detail::ComPtr<IActionCollection> actions;
    if (FAILED(def->get_Actions(actions.put())) || !actions) {
        return false;
    }
    detail::ComPtr<IAction> act;
    if (FAILED(actions->get_Item(1, act.put())) || !act) {
        return false;
    }
    detail::ComPtr<IExecAction> exec;
    if (FAILED(act->QueryInterface(IID_IExecAction, (void **)exec.put())) || !exec) {
        return false;
    }
    BSTR path = nullptr;
    if (FAILED(exec->get_Path(&path)) || !path) {
        return false;
    }
    Str actual(path);
    SysFreeString(path);
    return samePath(actual, expectedExe);
}

inline bool setStartTask(bool on, const Str &exe, const Str &workDir) {
    detail::ComPtr<ITaskService> svc;
    detail::ComPtr<ITaskFolder> root;
    if (!detail::connectTaskRoot(svc, root)) {
        return false;
    }
    detail::Bstr taskName(START_NAME);
    if (!on) {
        HRESULT hr = root->DeleteTask(taskName, 0);
        return SUCCEEDED(hr) || hr == HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND) ||
               hr == HRESULT_FROM_WIN32(ERROR_PATH_NOT_FOUND);
    }

    Str user = currentUserAccount();
    if (user.empty()) {
        return false;
    }
    detail::ComPtr<ITaskDefinition> def;
    if (FAILED(svc->NewTask(0, def.put())) || !def) {
        return false;
    }
    {
        detail::ComPtr<IRegistrationInfo> info;
        if (SUCCEEDED(def->get_RegistrationInfo(info.put())) && info) {
            detail::Bstr desc(L"StarDockBN Battle.net Account Switcher Autostart");
            info->put_Description(desc);
        }
    }
    {
        detail::ComPtr<IPrincipal> principal;
        if (FAILED(def->get_Principal(principal.put())) || !principal) {
            return false;
        }
        detail::Bstr bUser(user);
        principal->put_UserId(bUser);
        principal->put_LogonType(TASK_LOGON_INTERACTIVE_TOKEN);
        principal->put_RunLevel(TASK_RUNLEVEL_LUA);
    }
    {
        detail::ComPtr<ITaskSettings> settings;
        if (FAILED(def->get_Settings(settings.put())) || !settings) {
            return false;
        }
        settings->put_Enabled(VARIANT_TRUE);
        settings->put_DisallowStartIfOnBatteries(VARIANT_FALSE);
        settings->put_StopIfGoingOnBatteries(VARIANT_FALSE);
        settings->put_StartWhenAvailable(VARIANT_TRUE);
        settings->put_MultipleInstances(TASK_INSTANCES_IGNORE_NEW);
        detail::Bstr noLimit(L"PT0S");
        settings->put_ExecutionTimeLimit(noLimit);
    }
    {
        detail::ComPtr<ITriggerCollection> triggers;
        if (FAILED(def->get_Triggers(triggers.put())) || !triggers) {
            return false;
        }
        detail::ComPtr<ITrigger> trigger;
        if (FAILED(triggers->Create(TASK_TRIGGER_LOGON, trigger.put())) || !trigger) {
            return false;
        }
        detail::ComPtr<ILogonTrigger> logon;
        if (FAILED(trigger->QueryInterface(IID_ILogonTrigger, (void **)logon.put())) || !logon) {
            return false;
        }
        detail::Bstr bUser(user);
        detail::Bstr bDelay(L"PT2S");
        logon->put_UserId(bUser);
        logon->put_Delay(bDelay);
        logon->put_Enabled(VARIANT_TRUE);
    }
    {
        detail::ComPtr<IActionCollection> actions;
        if (FAILED(def->get_Actions(actions.put())) || !actions) {
            return false;
        }
        detail::ComPtr<IAction> act;
        if (FAILED(actions->Create(TASK_ACTION_EXEC, act.put())) || !act) {
            return false;
        }
        detail::ComPtr<IExecAction> exec;
        if (FAILED(act->QueryInterface(IID_IExecAction, (void **)exec.put())) || !exec) {
            return false;
        }
        detail::Bstr bExe(exe);
        detail::Bstr bArgs(L"--autostart");
        detail::Bstr bDir(workDir);
        exec->put_Path(bExe);
        exec->put_Arguments(bArgs);
        if (!workDir.empty()) {
            exec->put_WorkingDirectory(bDir);
        }
    }

    detail::Variant empty;
    detail::ComPtr<IRegisteredTask> registered;
    HRESULT hr = root->RegisterTaskDefinition(taskName, def.p, TASK_CREATE_OR_UPDATE, empty.v, empty.v,
                                              TASK_LOGON_INTERACTIVE_TOKEN, empty.v, registered.put());
    return SUCCEEDED(hr);
}

inline bool setStartupShortcut(bool on, const Str &exe, const Str &workDir) {
    Str lnk = startupLinkPath();
    if (lnk.empty()) {
        return false;
    }
    if (!on) {
        return DeleteFileW(lnk.c_str()) != 0 || GetLastError() == ERROR_FILE_NOT_FOUND;
    }
    detail::ComPtr<IShellLinkW> sl;
    if (FAILED(CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER, IID_IShellLinkW,
                                (void **)sl.put())) ||
        !sl) {
        return false;
    }
    sl->SetPath(exe.c_str());
    sl->SetArguments(L"--autostart");
    if (!workDir.empty()) {
        sl->SetWorkingDirectory(workDir.c_str());
    }
    sl->SetDescription(L"星渡 · 战网账号侧栏");
    detail::ComPtr<IPersistFile> pf;
    if (FAILED(sl->QueryInterface(IID_IPersistFile, (void **)pf.put())) || !pf) {
        return false;
    }
    return SUCCEEDED(pf->Save(lnk.c_str(), TRUE));
}

inline bool hasStartupShortcut() {
    Str lnk = startupLinkPath();
    return !lnk.empty() && GetFileAttributesW(lnk.c_str()) != INVALID_FILE_ATTRIBUTES;
}

inline bool startEnabled() {
    if (isStartupApprovedDisabled()) {
        return false;
    }
    Str curExe = exePath();
    Str runVal;
    if (readRunValue(runVal) && samePath(extractCommandExe(runVal), curExe)) {
        return true;
    }
    if (startTaskMatches(curExe)) {
        return true;
    }
    return hasStartupShortcut();
}

inline bool setStart(bool on) {
    Str curExe = exePath();
    Str curDir = exeDir();
    Str cmd = cmdLine();

    if (on) {
        bool regOk = RegSetKeyValueW(HKEY_CURRENT_USER, RUNKEY, START_NAME, REG_SZ, cmd.c_str(),
                                     (DWORD)((cmd.size() + 1) * sizeof(wchar_t))) == ERROR_SUCCESS;
        if (regOk) {
            // Verify value actually persisted (guards against silent security-tool virtualization)
            Str check;
            regOk = readRunValue(check) && samePath(extractCommandExe(check), curExe);
        }
        if (regOk) {
            setStartupApprovedState(true);
        }
        bool taskOk = setStartTask(true, curExe, curDir);
        bool lnkOk = false;
        if (regOk || taskOk) {
            // Avoid duplicate entries in Startup Apps when primary methods succeeded
            setStartupShortcut(false, curExe, curDir);
        } else {
            // Fallback to user Startup folder shortcut if both Run and Task Scheduler were blocked
            lnkOk = setStartupShortcut(true, curExe, curDir);
        }
        bool ok = regOk || taskOk || lnkOk;
        if (ok) {
            writePrefDword(L"AutoStart", 1u);
        }
        return ok;
    }

    LSTATUS delRun = RegDeleteKeyValueW(HKEY_CURRENT_USER, RUNKEY, START_NAME);
    bool regCleared = delRun == ERROR_SUCCESS || delRun == ERROR_FILE_NOT_FOUND ||
                      delRun == ERROR_PATH_NOT_FOUND;
    setStartupApprovedState(false);
    bool taskCleared = setStartTask(false, curExe, curDir);
    bool lnkCleared = setStartupShortcut(false, curExe, curDir);
    bool ok = regCleared && taskCleared && lnkCleared;
    if (ok) {
        writePrefDword(L"AutoStart", 0u);
    }
    return ok;
}

// Self-heals stale paths or upgrades legacy Run-only entries to the fast logon task + Run pair.
inline void reconcileAutostart() {
    if (isStartupApprovedDisabled()) {
        return;
    }
    DWORD pref = 0;
    bool hasPref = readPrefDword(L"AutoStart", pref);
    Str runVal;
    bool hasRun = readRunValue(runVal);
    bool shouldEnable = (hasPref && pref != 0) || (!hasPref && hasRun);
    if (!shouldEnable) {
        return;
    }
    Str curExe = exePath();
    bool runCurrent = hasRun && samePath(extractCommandExe(runVal), curExe) && hasAutostartArg(runVal);
    bool taskCurrent = startTaskMatches(curExe);
    if (!runCurrent || !taskCurrent) {
        setStart(true);
    }
}

} // namespace star
