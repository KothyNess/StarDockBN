#ifndef UNICODE
#define UNICODE
#endif
#define _UNICODE
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#define _WIN32_WINNT 0x0A00
#define WINVER 0x0A00
#include <windows.h>
#include <windowsx.h>
#include <shellapi.h>
#include <shobjidl.h>
#include <dwmapi.h>
#include <objbase.h>
#include <commctrl.h>
#include <memory>
#include "graphics.hpp"
#include "importer.hpp"
#include "updater.hpp"

namespace star {

constexpr const char *APP_VERSION = "0.5.2";
constexpr wchar_t APP_VERSION_W[] = L"0.5.2";

constexpr UINT WM_SYNC = WM_APP + 1;
constexpr UINT WM_TRAY = WM_APP + 2;
constexpr UINT WM_OP_PROGRESS = WM_APP + 3;
constexpr UINT WM_OP_DONE = WM_APP + 4;
constexpr UINT WM_WAKE_INSTANCE = WM_APP + 5;
constexpr UINT WM_UPDATE_DONE = WM_APP + 6;

constexpr UINT_PTR WATCH = 1, NOTE = 3, WARNING = 5, ANIM = 8, LAUNCH_TMO = 9, TRAY_RETRY = 10,
                   ACCOUNT_RETRY = 11, UPDATE_TIMER = 12;
constexpr UINT UPDATE_FIRST_DELAY_MS = 12000;
constexpr UINT UPDATE_PERIOD_MS = 6u * 60u * 60u * 1000u;
constexpr wchar_t PanelClass[] = L"StarDockBN.Dock.1", HubClass[] = L"StarDockBN.Hub.1",
                  GuideClass[] = L"StarDockBN.Guide.1";

HINSTANCE app{};
HWND hub{}, anchor{}, fields[2]{};
HFONT inputFont{};
HBRUSH inputBrush{};
HWINEVENTHOOK foregroundHook{}, moveHook{}, minimizeHook{};
Model model;

NOTIFYICONDATAW tray{};
UINT shellRestart{};
bool paused = false, showFloat = true, launching = false, syncPending = false;
bool trayAdded = false, autostartLaunch = false, autoUpdate = true;
int trayRetries = 0, accountRetries = 0;
DWORD targetPID = 0;
HANDLE opThread = nullptr, updateThread = nullptr;

struct UpdateState {
    bool checking = false;
    bool checked = false;
    bool networkOk = false;
    bool hasUpdate = false;
    Str latestTag;
    Str releaseUrl;
};
UpdateState updateState;

struct AnimState {
    bool active = false;
    bool toDocked = true;
    ULONGLONG startTick = 0;
    ULONGLONG durationMs = 380;
    int sx = 0, sy = 0, sw = 0, sh = 0;
    float startScale = 1.f;
    float progress = 0.f;
    Place fallbackEnd{};
};

struct Dock {
    DockMode mode = DockMode::Launcher;
    bool fold = false, expanded = false, shown = false, tracking = false;
    bool dragging = false;
    bool hasFloatPos = false;
    int floatX = 0, floatY = 0;
    POINT dragOffset{};
    HWND hwnd{};
    Place pos{};
    int hover = 0;
    std::vector<Hot> hits;
    AnimState anim;
};
Dock bar;

struct GuideWnd {
    HWND hwnd{};
    float scale = 1.f;
    int w = 0, h = 0, hover = 0;
    bool tracking = false, dragging = false;
    POINT dragOffset{};
    std::vector<Hot> hits;
};
GuideWnd guide;

void syncSoon() {
    if (!syncPending && hub) {
        syncPending = true;
        PostMessageW(hub, WM_SYNC, 0, 0);
    }
}

void refresh() {
    bar.hover = 0;
    if (bar.shown) {
        InvalidateRect(bar.hwnd, nullptr, FALSE);
        UpdateWindow(bar.hwnd);
    }
}

void note(Str msg, int ms = 6000) {
    model.status = std::move(msg);
    KillTimer(hub, NOTE);
    if (!model.status.empty() && ms) {
        SetTimer(hub, NOTE, ms, nullptr);
    }
    refresh();
}

void warn(Str msg) {
    model.warning = std::move(msg);
    KillTimer(hub, WARNING);
    SetTimer(hub, WARNING, 4000, nullptr);
    refresh();
}

void refreshTrayTip() {
    Str tip = Str(L"星渡 · 战网账号侧栏 ") + APP_VERSION_W;
    if (updateState.hasUpdate && !updateState.latestTag.empty()) {
        tip += L" (发现新版本 " + updateState.latestTag + L") | 右键查看更新";
    } else {
        tip += L" | 右键快速切换或显示浮框";
    }
    lstrcpynW(tray.szTip, tip.c_str(), 128);
    if (trayAdded && hub) {
        Shell_NotifyIconW(NIM_MODIFY, &tray);
    }
}

DWORD WINAPI updateWorkerThread(void *raw) {
    HWND owner = (HWND)raw;
    auto *res = new UpdateResult(checkLatestRelease(APP_VERSION));
    if (!PostMessageW(owner, WM_UPDATE_DONE, 0, (LPARAM)res)) {
        delete res;
    }
    return 0;
}

void beginUpdateCheck() {
    if (updateState.checking || !hub) {
        return;
    }
    if (updateThread) {
        CloseHandle(updateThread);
        updateThread = nullptr;
    }
    updateState.checking = true;
    HANDLE h = CreateThread(nullptr, 0, updateWorkerThread, hub, 0, nullptr);
    if (h) {
        updateThread = h;
    } else {
        updateState.checking = false;
    }
}

void ensureTrayIcon(bool forceVerify = false) {
    if (!hub) {
        return;
    }
    if (trayAdded && forceVerify) {
        if (Shell_NotifyIconW(NIM_MODIFY, &tray)) {
            return;
        }
        trayAdded = false;
    }
    if (!trayAdded) {
        if (Shell_NotifyIconW(NIM_ADD, &tray)) {
            trayAdded = true;
            trayRetries = 0;
            KillTimer(hub, TRAY_RETRY);
        } else if (trayRetries < 60) {
            ++trayRetries;
            SetTimer(hub, TRAY_RETRY, 1500, nullptr);
        } else {
            KillTimer(hub, TRAY_RETRY);
        }
    }
}

void balloon(const Str &text) {
    ensureTrayIcon(false);
    auto data = tray;
    data.uFlags = NIF_INFO;
    data.dwInfoFlags = NIIF_INFO | NIIF_NOSOUND;
    lstrcpynW(data.szInfoTitle, L"星渡 · 战网切换", 64);
    lstrcpynW(data.szInfo, text.c_str(), 256);
    Shell_NotifyIconW(NIM_MODIFY, &data);
}

void syncActivationStyle() {
    if (!bar.hwnd) {
        return;
    }
    // Allow direct click activation in Docked and Launcher modes so the panel is immediately
    // clickable even when Battle.net does not have focus; automatic repositioning still uses SWP_NOACTIVATE.
    bool allowActivate = bar.shown && bar.mode != DockMode::Animating;
    auto ex = GetWindowLongPtrW(bar.hwnd, GWL_EXSTYLE);
    auto next = allowActivate ? (ex & ~LONG_PTR(WS_EX_NOACTIVATE)) : (ex | WS_EX_NOACTIVATE);
    if (ex != next) {
        SetWindowLongPtrW(bar.hwnd, GWL_EXSTYLE, next);
    }
}

void layoutFields(bool rebuild = false) {
    bool visible =
        !model.busy && bar.mode == DockMode::Docked && model.page == Page::Edit && !bar.pos.tab && bar.shown;
    syncActivationStyle();
    float s = bar.pos.scale;
    auto sc = [s](int n) { return (int)std::lround(n * s); };
    if (visible && (rebuild || !inputFont)) {
        HFONT old = inputFont;
        inputFont =
            CreateFontW(-sc(14), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                        CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Microsoft YaHei UI");
        for (auto f : fields) {
            SendMessageW(f, WM_SETFONT, (WPARAM)inputFont, TRUE);
        }
        if (old) {
            DeleteObject(old);
        }
    }
    for (int i = 0; i < 2; ++i) {
        if (visible) {
            SetWindowPos(fields[i], nullptr, sc(24), sc(83 + i * 68), sc(236), sc(22),
                         SWP_NOZORDER | SWP_NOACTIVATE);
        }
        ShowWindow(fields[i], visible ? SW_SHOWNA : SW_HIDE);
    }
}

void leavePage() {
    model.page = Page::List;
    model.warning.clear();
    model.status.clear();
    layoutFields();
    for (auto f : fields) {
        SetWindowTextW(f, L"");
    }
    if (GetForegroundWindow() == bar.hwnd && anchor && IsWindow(anchor)) {
        SetForegroundWindow(anchor);
    }
    refresh();
}

void beginEdit(int i) {
    if (model.locked || model.busy) {
        return;
    }
    if (i < 0 && model.accounts.size() >= MAX_ACCOUNTS) {
        note(L"已达 60 个账号上限");
        return;
    }
    int detected = i < 0 ? detectCurrentBattleNetRegion() : -1;
    model.beginEdit(i, detected);
    Str initLabel = i < 0 ? L"" : model.accounts[i].label;
    Str initLogin = i < 0 ? L"" : model.accounts[i].login;
    if (i < 0) {
        auto saved = detectBattleNetSavedLogins();
        if (!saved.empty()) {
            initLogin = sanitizeLogin(saved[0]);
            initLabel = sanitizeLabel(suggestLabelFromLogin(initLogin, model.defaultRegion), L"战网账号");
        }
    }
    SetWindowTextW(fields[0], initLabel.c_str());
    SetWindowTextW(fields[1], initLogin.c_str());
    layoutFields(true);
    refresh();
    SetForegroundWindow(bar.hwnd);
    SetFocus(fields[0]);
    SendMessageW(fields[0], EM_SETSEL, 0, -1);
}

void openNewLoginPage() {
    if (model.locked || model.busy) {
        return;
    }
    int pref = model.filter >= 0 ? model.filter : detectCurrentBattleNetRegion();
    if (pref < 0) {
        pref = 0;
    }
    model.beginNewLogin(pref);
    layoutFields();
    refresh();
}

void openImportPage() {
    if (model.locked || model.busy) {
        return;
    }
    model.beginImport();
    layoutFields();
    refresh();
}

Str pickImportFolder(HWND owner) {
    IFileOpenDialog *dlg = nullptr;
    HRESULT hr = CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&dlg));
    if (FAILED(hr) || !dlg) {
        return {};
    }
    DWORD opts = 0;
    if (SUCCEEDED(dlg->GetOptions(&opts))) {
        dlg->SetOptions(opts | FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM | FOS_PATHMUSTEXIST);
    }
    dlg->SetTitle(L"选择包含战网账号数据的本地文件夹");
    Str chosen;
    if (SUCCEEDED(dlg->Show(owner))) {
        IShellItem *item = nullptr;
        if (SUCCEEDED(dlg->GetResult(&item)) && item) {
            PWSTR path = nullptr;
            if (SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &path)) && path) {
                chosen = path;
                CoTaskMemFree(path);
            }
            item->Release();
        }
    }
    dlg->Release();
    return chosen;
}

Str getField(int i) {
    wchar_t text[164]{};
    GetWindowTextW(fields[i], text, 164);
    return trim(text);
}

// ============================================================
// Background Worker for Battle.net Operations
// ============================================================

enum class OpKind { Capture, Switch, LoginNew, ImportAuto, ImportFolder };

struct OpTask {
    HWND owner{};
    OpKind kind = OpKind::Switch;
    Str targetId;
    Str targetLabel;
    Str targetLogin;
    int targetRegion = 0;
    Str leavingId;
    Str leavingLogin;
    int leavingRegion = -1;
    Str importDir;
    std::vector<Profile> existingAccounts;
    bool notifyBalloon = false;
};

struct OpResult {
    OpKind kind = OpKind::Switch;
    bool ok = false;
    bool clearActive = false;
    bool hasMergedAccounts = false;
    int importedAdded = 0;
    std::vector<Profile> mergedAccounts;
    Str newActiveId;
    Str message;
    bool notifyBalloon = false;
};

void postProgress(HWND owner, const wchar_t *msg) {
    auto *s = new Str(msg);
    if (!PostMessageW(owner, WM_OP_PROGRESS, 0, (LPARAM)s)) {
        delete s;
    }
}

DWORD WINAPI workerThread(void *raw) {
    std::unique_ptr<OpTask> t((OpTask *)raw);
    auto *res = new OpResult();
    res->kind = t->kind;
    res->notifyBalloon = t->notifyBalloon;

    Str exe = findBattleNetExe();
    auto maybeRefreshLeaving = [&](bool &alreadyStopped) -> bool {
        if (t->leavingId.empty() || t->leavingId == t->targetId || t->leavingRegion < 0) {
            return true;
        }
        int curReg = detectCurrentBattleNetRegion();
        if (curReg != t->leavingRegion) {
            return true;
        }
        // M-09: Verify live Battle.net identity matches leavingLogin before overwriting leavingId's snapshot.
        if (!t->leavingLogin.empty()) {
            auto saved = detectBattleNetSavedLogins();
            if (!saved.empty() && lower(saved[0]) != lower(t->leavingLogin)) {
                return true; // User manually switched accounts in Battle.net; never overwrite wrong slot!
            }
        }
        postProgress(t->owner, L"正在备份当前号登录态…");
        if (!stopAllBattleNet(true)) {
            return false;
        }
        alreadyStopped = true;
        Str capErr;
        if (!captureStoppedSessionTo(t->leavingId, capErr)) {
            // Do not silently destroy unbacked live state if leaving backup failed
            return false;
        }
        return true;
    };

    if (t->kind == OpKind::Capture) {
        bool wasRunning = isBattleNetRunning();
        if (!fileExists(bnetConfigPath())) {
            res->ok = false;
            res->message = L"未找到战网配置，请先登录战网";
        } else {
            postProgress(t->owner, L"正在关闭战网以采集状态…");
            if (!stopAllBattleNet(true)) {
                res->ok = false;
                res->message = L"未能完全关闭战网进程，请重试";
            } else {
                postProgress(t->owner, L"正在保存快照（认证已加密）…");
                Str err;
                if (captureStoppedSessionTo(t->targetId, err)) {
                    res->ok = true;
                    res->newActiveId = t->targetId;
                    res->message = L"已保存「" + t->targetLabel + L"」登录态";
                } else {
                    res->ok = false;
                    res->message = err;
                }
                if (wasRunning) {
                    postProgress(t->owner, L"正在重新打开战网…");
                    launchBattleNet(exe);
                }
            }
        }
    } else if (t->kind == OpKind::Switch) {
        bool stopped = false;
        if (!maybeRefreshLeaving(stopped)) {
            res->ok = false;
            res->message = L"备份当前号失败，已中止切换";
        } else {
            if (!stopped) {
                postProgress(t->owner, L"正在关闭战网…");
                stopped = stopAllBattleNet(false);
            }
            if (!stopped) {
                res->ok = false;
                res->message = L"未能关闭战网进程，请稍后重试";
            } else {
                Str err;
                if (hasUsableSnapshot(t->targetId)) {
                    postProgress(t->owner, L"正在恢复目标账号登录态…");
                    if (restoreSessionFrom(t->targetId, err)) {
                        postProgress(t->owner, L"正在启动战网…");
                        bool launched = launchBattleNet(exe);
                        res->ok = launched;
                        res->newActiveId = t->targetId;
                        res->message = launched ? (L"已切换至「" + t->targetLabel + L"」")
                                                : L"登录态已恢复，但未找到战网程序，请手动打开";
                    } else {
                        res->ok = false;
                        res->message = err;
                    }
                } else {
                    postProgress(t->owner, L"正在打开目标区服登录页…");
                    if (!clearBattleNetLocalState(true) || !clearBattleNetAuthRegistry(true)) {
                        res->ok = false;
                        res->message = L"备份当前状态失败，已中止清理";
                    } else if (writeCleanRegionConfig(t->targetRegion, err, t->targetLogin)) {
                        postProgress(t->owner, L"正在启动战网…");
                        bool launched = launchBattleNet(exe);
                        res->ok = launched;
                        res->newActiveId = t->targetId;
                        res->message =
                            launched
                                ? (L"已打开" + Str(regions[t->targetRegion]) + L"登录页，登录后点「保存当前态」")
                                : L"已重置区服配置，请手动打开战网登录";
                    } else {
                        res->ok = false;
                        res->message = err;
                    }
                }
            }
        }
    } else if (t->kind == OpKind::LoginNew) {
        bool stopped = false;
        if (!maybeRefreshLeaving(stopped)) {
            res->ok = false;
            res->message = L"备份当前号失败，已中止清理";
        } else {
            if (!stopped) {
                postProgress(t->owner, L"正在关闭战网…");
                stopped = stopAllBattleNet(false);
            }
            if (!stopped) {
                res->ok = false;
                res->message = L"未能关闭战网进程，请稍后重试";
            } else {
                postProgress(t->owner, L"正在清空会话并写入区服配置…");
                Str err;
                if (!clearBattleNetLocalState(true) || !clearBattleNetAuthRegistry(true)) {
                    res->ok = false;
                    res->message = L"备份当前状态失败，已中止清理";
                } else if (writeCleanRegionConfig(t->targetRegion, err)) {
                    postProgress(t->owner, L"正在启动战网…");
                    bool launched = launchBattleNet(exe);
                    res->ok = launched;
                    res->clearActive = true;
                    res->message =
                        launched ? (L"已打开" + Str(regions[t->targetRegion]) + L"登录页，登录后点「＋」保存")
                                 : L"已清空登录态，请手动打开战网登录";
                } else {
                    res->ok = false;
                    res->message = err;
                }
            }
        }
    } else if (t->kind == OpKind::ImportAuto) {
        postProgress(t->owner, L"正在读取战网客户端本机账号…");
        auto savedLogins = detectBattleNetSavedLogins();
        int curRegion = detectCurrentBattleNetRegion();
        if (curRegion < 0) {
            curRegion = 0;
        }
        bool hasLive = hasLiveAuthToCapture();
        if (!hasLive && savedLogins.empty()) {
            res->ok = false;
            res->message = L"未检测到战网已登录或记住的账号，请先登录战网";
        } else {
            std::vector<Profile> merged = t->existingAccounts;
            int added = 0, updated = 0, capturedSnaps = 0, histAdded = 0;
            Str activeTargetId;

            auto findByLogin = [&](const Str &login) -> int {
                if (login.empty()) {
                    return -1;
                }
                Str low = lower(login);
                for (int i = 0; i < (int)merged.size(); ++i) {
                    if (!merged[i].login.empty() && lower(merged[i].login) == low) {
                        return i;
                    }
                }
                return -1;
            };
            auto makeUniqueLabel = [&](const Str &base) -> Str {
                Str cand = sanitizeLabel(base, L"战网账号");
                auto exists = [&](const Str &s) {
                    Str low = lower(s);
                    for (const auto &p : merged) {
                        if (lower(p.label) == low) {
                            return true;
                        }
                    }
                    return false;
                };
                if (!exists(cand)) {
                    return cand;
                }
                for (int k = 2; k <= 99; ++k) {
                    Str suf = L" " + std::to_wstring(k);
                    Str cut = cand;
                    if (cut.size() + suf.size() > 24) {
                        cut.resize(24 - suf.size());
                    }
                    if (!exists(cut + suf)) {
                        return cut + suf;
                    }
                }
                return cand;
            };

            // 1. Current active Battle.net account (first MRU entry in SavedAccountNames, or live session)
            if (hasLive) {
                Str curLogin = savedLogins.empty() ? Str() : sanitizeLogin(savedLogins[0]);
                int idx = findByLogin(curLogin);
                if (idx < 0 && !t->leavingId.empty() && curLogin.empty()) {
                    for (int i = 0; i < (int)merged.size(); ++i) {
                        if (merged[i].id == t->leavingId) {
                            idx = i;
                            break;
                        }
                    }
                }
                if (idx < 0) {
                    if ((int)merged.size() < MAX_ACCOUNTS) {
                        Profile p;
                        p.id = generateAccountId();
                        p.login = curLogin;
                        p.region = curRegion;
                        p.label = makeUniqueLabel(suggestLabelFromLogin(curLogin, curRegion));
                        p.art = (int)(merged.size() % 5);
                        idx = (int)merged.size();
                        merged.push_back(std::move(p));
                        ++added;
                    }
                } else {
                    if (merged[idx].login.empty() && !curLogin.empty()) {
                        merged[idx].login = curLogin;
                    }
                    merged[idx].region = curRegion;
                    ++updated;
                }

                if (idx >= 0) {
                    activeTargetId = merged[idx].id;
                    bool wasRunning = isBattleNetRunning();
                    postProgress(t->owner, L"正在关闭战网以采集当前登录态…");
                    if (stopAllBattleNet(true)) {
                        postProgress(t->owner, L"正在保存快照（认证已加密）…");
                        Str err;
                        if (captureStoppedSessionTo(activeTargetId, err)) {
                            capturedSnaps = 1;
                        }
                        if (wasRunning) {
                            postProgress(t->owner, L"正在重新打开战网…");
                            launchBattleNet(exe);
                        }
                    }
                }
            }

            // 2. Remaining remembered accounts in Battle.net.config (pre-filled for one-click login + capture)
            size_t startIdx = (hasLive && !savedLogins.empty()) ? 1 : 0;
            for (size_t k = startIdx; k < savedLogins.size(); ++k) {
                if ((int)merged.size() >= MAX_ACCOUNTS) {
                    break;
                }
                Str login = sanitizeLogin(savedLogins[k]);
                if (login.empty() || findByLogin(login) >= 0) {
                    continue;
                }
                Profile p;
                p.id = generateAccountId();
                p.login = login;
                p.region = curRegion;
                p.label = makeUniqueLabel(suggestLabelFromLogin(login, curRegion));
                p.art = (int)(merged.size() % 5);
                merged.push_back(std::move(p));
                ++added;
                ++histAdded;
            }

            if (added > 0 || updated > 0 || capturedSnaps > 0) {
                res->ok = true;
                res->hasMergedAccounts = true;
                res->importedAdded = added;
                res->mergedAccounts = std::move(merged);
                if (!activeTargetId.empty() && capturedSnaps > 0) {
                    res->newActiveId = activeTargetId;
                }
                if (capturedSnaps > 0 && histAdded > 0) {
                    res->message = L"已采集当前战网号，另导入 " + std::to_wstring(histAdded) +
                                   L" 个历史账号（点「去登录」补采）";
                } else if (capturedSnaps > 0 && added > 0) {
                    res->message = L"已直接导入当前战网账号并采集免密登录态";
                } else if (capturedSnaps > 0) {
                    res->message = L"已用当前战网刷新该账号的免密登录态";
                } else if (histAdded > 0) {
                    res->message = L"已导入 " + std::to_wstring(histAdded) +
                                   L" 个战网历史账号（登录后即可保存免密态）";
                } else {
                    res->message = L"战网账号列表已更新，未能采集登录态，请确认已登录战网主界面";
                }
            } else {
                res->ok = false;
                res->message = L"战网中记住的账号均已存在于列表";
            }
        }
    } else if (t->kind == OpKind::ImportFolder) {
        postProgress(t->owner, L"正在读取并导入所选目录…");
        ImportSummary sum = importFromDirectory(t->importDir, t->existingAccounts);
        if (sum.added > 0 || sum.updated > 0) {
            res->ok = true;
            res->hasMergedAccounts = true;
            res->importedAdded = sum.added;
            res->mergedAccounts = std::move(sum.mergedAccounts);
            Str msg = L"已导入 ";
            if (sum.added > 0) {
                msg += std::to_wstring(sum.added) + L" 个新账号";
            }
            if (sum.updated > 0) {
                if (sum.added > 0) {
                    msg += L"、更新 ";
                }
                msg += std::to_wstring(sum.updated) + L" 个已有账号";
            }
            if (sum.snapshots > 0) {
                msg += L"（含 " + std::to_wstring(sum.snapshots) + L" 份登录态）";
            }
            res->message = msg;
        } else {
            res->ok = false;
            res->message = sum.error.empty() ? L"未发现可导入的账号数据" : sum.error;
        }
    }

    if (!PostMessageW(t->owner, WM_OP_DONE, 0, (LPARAM)res)) {
        delete res;
    }
    return 0;
}

void startOp(OpTask *task, const wchar_t *initialStatus) {
    if (model.busy) {
        delete task;
        return;
    }
    if (opThread) {
        CloseHandle(opThread);
        opThread = nullptr;
    }
    model.busy = true;
    layoutFields();
    note(initialStatus, 0);
    HANDLE h = CreateThread(nullptr, 0, workerThread, task, 0, nullptr);
    if (h) {
        opThread = h;
    } else {
        delete task;
        model.busy = false;
        layoutFields();
        note(L"启动后台任务失败，请重试");
    }
}

void beginCapture(int idx, bool notifyBalloon = false) {
    if (model.busy || idx < 0 || idx >= (int)model.accounts.size()) {
        return;
    }
    if (!hasLiveAuthToCapture()) {
        note(L"未检测到已登录态，请先登录战网主界面");
        return;
    }
    auto *task = new OpTask();
    task->owner = hub;
    task->kind = OpKind::Capture;
    task->targetId = model.accounts[idx].id;
    task->targetLabel = model.accounts[idx].label;
    task->targetRegion = model.accounts[idx].region;
    task->notifyBalloon = notifyBalloon;
    startOp(task, L"正在采集登录态…");
}

void beginSwitch(int idx, bool notifyBalloon = false) {
    if (model.busy || idx < 0 || idx >= (int)model.accounts.size()) {
        return;
    }
    if (idx == model.active && model.snapped[idx]) {
        if (isBattleNetClientRunning()) {
            note(L"当前已登录「" + model.accounts[idx].label + L"」", 2400);
            return;
        }
        if (launchBattleNet()) {
            launching = true;
            SetTimer(hub, LAUNCH_TMO, 15000, nullptr);
            SetTimer(hub, WATCH, 150, nullptr);
            note(L"正在启动战网…", 2400);
            return;
        }
    }
    auto *task = new OpTask();
    task->owner = hub;
    task->kind = OpKind::Switch;
    task->targetId = model.accounts[idx].id;
    task->targetLabel = model.accounts[idx].label;
    task->targetLogin = model.accounts[idx].login;
    task->targetRegion = model.accounts[idx].region;
    if (model.active >= 0 && model.active < (int)model.accounts.size()) {
        task->leavingId = model.accounts[model.active].id;
        task->leavingLogin = model.accounts[model.active].login;
        task->leavingRegion = model.accounts[model.active].region;
    }
    task->notifyBalloon = notifyBalloon;
    if (model.page != Page::List) {
        leavePage();
    }
    startOp(task, L"正在切换账号…");
}

void beginLoginNew(int targetRegion, bool notifyBalloon = false) {
    if (model.busy || model.locked || targetRegion < 0 || targetRegion > 3) {
        return;
    }
    auto *task = new OpTask();
    task->owner = hub;
    task->kind = OpKind::LoginNew;
    task->targetRegion = targetRegion;
    if (model.active >= 0 && model.active < (int)model.accounts.size()) {
        task->leavingId = model.accounts[model.active].id;
        task->leavingLogin = model.accounts[model.active].login;
        task->leavingRegion = model.accounts[model.active].region;
    }
    task->notifyBalloon = notifyBalloon;
    if (model.page != Page::List) {
        leavePage();
    }
    startOp(task, L"正在准备新号登录页…");
}

void beginImport(bool autoScan, const Str &dir = L"", bool notifyBalloon = false) {
    if (model.busy || model.locked) {
        return;
    }
    if (model.page != Page::List && model.page != Page::Import) {
        leavePage();
    }
    auto *task = new OpTask();
    task->owner = hub;
    task->kind = autoScan ? OpKind::ImportAuto : OpKind::ImportFolder;
    task->importDir = dir;
    task->existingAccounts = model.accounts;
    if (model.active >= 0 && model.active < (int)model.accounts.size()) {
        task->leavingId = model.accounts[model.active].id;
        task->leavingLogin = model.accounts[model.active].login;
    }
    task->notifyBalloon = notifyBalloon;
    startOp(task, autoScan ? L"正在读取战网已登录账号…" : L"正在导入备份目录…");
}

void beginImportFolderDialog(bool notifyBalloon = false) {
    if (model.busy || model.locked) {
        return;
    }
    Str dir = pickImportFolder(bar.shown ? bar.hwnd : hub);
    if (!dir.empty()) {
        beginImport(false, dir, notifyBalloon);
    }
}

void save(bool del) {
    if (model.busy || model.locked) {
        return;
    }
    auto a = model.accounts;
    int i = model.editing;
    bool isNew = !del && i < 0;
    Str removedId;
    if (del) {
        if (i < 0 || i >= (int)a.size()) {
            return;
        }
        removedId = a[i].id;
        if (!removedId.empty() && !deleteAccountSnapshot(removedId)) {
            warn(L"快照文件被占用，删除失败");
            return;
        }
        a.erase(a.begin() + i);
    } else {
        Str id = isNew ? generateAccountId() : a[i].id;
        Profile p{id, getField(0), getField(1), model.defaultRegion, model.art};
        if (p.label.empty() || !clean(p.label)) {
            warn(L"请填写一个简短的备注名");
            SetFocus(fields[0]);
            return;
        }
        if (!valid(p)) {
            warn(L"备注或账号含不支持字符（勿含逗号）");
            SetFocus(fields[1]);
            return;
        }
        if (isNew && !p.login.empty()) {
            Str lowLogin = lower(p.login);
            for (const auto &existing : a) {
                if (!existing.login.empty() && lower(existing.login) == lowLogin) {
                    warn(L"该账号已在列表中，可直接更新");
                    SetFocus(fields[1]);
                    return;
                }
            }
        }
        if (isNew && !hasLiveAuthToCapture()) {
            warn(L"请先在战网登录成功后再保存");
            return;
        }
        if (isNew) {
            i = (int)a.size();
            a.push_back(std::move(p));
        } else {
            a[i] = std::move(p);
        }
    }
    Str nextActive = model.activeId;
    if (del && nextActive == removedId) {
        nextActive.clear();
    }
    if (!writeAccounts(a, nextActive)) {
        warn(L"无法写入本地文件，记录未更改");
        return;
    }
    model.accounts.swap(a);
    model.activeId = nextActive;
    model.syncActiveIndex();
    refreshSnapshotFlags(model);
    if (del) {
        model.clampSelection();
    } else {
        model.select(i);
    }
    leavePage();
    if (del) {
        note(L"账号记录与快照已删除", 2500);
    } else if (isNew) {
        beginCapture(i, true);
    } else {
        note(L"账号信息已保存", 2300);
    }
}

void triggerLaunchFromFloat() {
    if (model.busy || launching) {
        return;
    }
    if (launchBattleNet()) {
        launching = true;
        SetTimer(hub, LAUNCH_TMO, 15000, nullptr);
        SetTimer(hub, WATCH, 150, nullptr);
        note(L"正在启动战网…", 0);
    } else {
        note(L"未找到战网程序，请手动打开", 5000);
    }
}

void action(int id, bool dbl) {
    if (bar.mode == DockMode::Launcher) {
        if (id == LaunchBNet) {
            triggerLaunchFromFloat();
            return;
        }
        if (id == HideFloat) {
            showFloat = false;
            setShowFloat(false);
            syncSoon();
            return;
        }
        return;
    }
    if (id == Toggle) {
        if (bar.pos.tab) {
            bar.fold = false;
            bar.expanded = true;
        } else {
            bar.fold = true;
            bar.expanded = false;
        }
        syncSoon();
        return;
    }
    if (model.busy || bar.mode != DockMode::Docked) {
        return;
    }
    if (model.page == Page::Edit) {
        if (id >= EditRegion) {
            model.warning.clear();
            KillTimer(hub, WARNING);
        }
        if (id == Back) {
            leavePage();
        } else if (id == TabNewLogin) {
            openNewLoginPage();
        } else if (id == TabImport) {
            openImportPage();
        } else if (id == Save) {
            save(false);
        } else if (id == Delete) {
            model.page = Page::Remove;
            model.warning.clear();
            layoutFields();
            refresh();
        } else if (id == CaptureEditing && model.editing >= 0) {
            if (!hasLiveAuthToCapture()) {
                warn(L"请先在战网登录成功后再更新");
                return;
            }
            int idx = model.editing;
            leavePage();
            beginCapture(idx, true);
        } else if (id >= EditRegion && id < EditRegion + 4) {
            model.defaultRegion = id - EditRegion;
            refresh();
        } else if (id >= Art && id < Art + 5) {
            model.art = id - Art;
            refresh();
        }
        return;
    }
    if (model.page == Page::NewLogin) {
        if (id == Back) {
            leavePage();
        } else if (id == TabSave) {
            beginEdit(-1);
        } else if (id == TabImport) {
            openImportPage();
        } else if (id >= NewRegion && id < NewRegion + 4) {
            model.newLoginRegion = id - NewRegion;
            refresh();
            if (dbl) {
                int r = model.newLoginRegion;
                leavePage();
                beginLoginNew(r, true);
            }
        } else if (id == DoNewLogin) {
            int r = model.newLoginRegion;
            leavePage();
            beginLoginNew(r, true);
        }
        return;
    }
    if (model.page == Page::Import) {
        if (id == Back) {
            leavePage();
        } else if (id == TabSave) {
            beginEdit(-1);
        } else if (id == TabNewLogin) {
            openNewLoginPage();
        } else if (id == ImportAuto) {
            beginImport(true, L"", true);
        } else if (id == ImportFolder) {
            beginImportFolderDialog(true);
        }
        return;
    }
    if (model.page == Page::Remove) {
        if (id == Back) {
            model.page = Page::Edit;
            model.warning.clear();
            layoutFields();
            refresh();
            SetFocus(fields[0]);
        } else if (id == YesDelete) {
            save(true);
        }
        return;
    }
    if (id >= Filter && id < Filter + 5) {
        model.setFilter(id - Filter - 1);
        refresh();
        return;
    }
    if (id >= Row && id < Row + VISIBLE_ROWS) {
        auto vis = model.filtered();
        int k = model.first + (id - Row);
        if (k < 0 || k >= (int)vis.size()) {
            return;
        }
        int idx = vis[k];
        if (model.selected != idx) {
            model.selected = idx;
            model.clampSelection();
        }
        note(L"");
        if (dbl) {
            beginSwitch(idx, true);
        }
        return;
    }
    if (id >= More && id < More + VISIBLE_ROWS) {
        auto vis = model.filtered();
        int k = model.first + (id - More);
        if (k >= 0 && k < (int)vis.size()) {
            beginEdit(vis[k]);
        }
        return;
    }
    switch (id) {
    case Add:
        beginEdit(-1);
        break;
    case OpenNewLogin:
        openNewLoginPage();
        break;
    case Next:
    case Prev:
        model.scroll(id == Next ? 1 : -1);
        note(L"");
        break;
    case Switch:
        if (model.has()) {
            beginSwitch(model.selected, true);
        }
        break;
    case Capture:
        if (model.has()) {
            beginCapture(model.selected, true);
        }
        break;
    default:
        break;
    }
}

void paint() {
    PAINTSTRUCT ps;
    HDC dc = BeginPaint(bar.hwnd, &ps);
    const auto &p = bar.pos;
    if (p.w > 0 && p.h > 0 && p.scale > 0.f) {
        HDC mem = CreateCompatibleDC(dc);
        auto bmp = CreateCompatibleBitmap(dc, p.w, p.h);
        auto old = SelectObject(mem, bmp);
        {
            GraphicsCanvas c(mem, p.scale);
            Draw draw{c, model, p.tab, p.onLeft, bar.hover, {}};
            if (bar.mode == DockMode::Launcher) {
                draw.launcher(launching);
            } else if (bar.mode == DockMode::Animating) {
                draw.morphing(p.w / p.scale, p.h / p.scale, bar.anim.progress, bar.anim.toDocked);
            } else {
                draw.root();
            }
            bar.hits.swap(draw.hits);
        }
        BitBlt(dc, 0, 0, p.w, p.h, mem, 0, 0, SRCCOPY);
        SelectObject(mem, old);
        DeleteObject(bmp);
        DeleteDC(mem);
    }
    EndPaint(bar.hwnd, &ps);
}

int hit(LPARAM lp) {
    if (bar.pos.scale <= 0) {
        return 0;
    }
    int x = (int)std::floor(GET_X_LPARAM(lp) / bar.pos.scale),
        y = (int)std::floor(GET_Y_LPARAM(lp) / bar.pos.scale);
    for (auto &h : bar.hits) {
        if (h.b.has(x, y)) {
            return h.id;
        }
    }
    return 0;
}

LRESULT CALLBACK dockProc(HWND w, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == WM_NCCREATE) {
        bar.hwnd = w;
    }
    switch (msg) {
    case WM_MOUSEACTIVATE:
        return bar.mode == DockMode::Animating ? MA_NOACTIVATEANDEAT : MA_ACTIVATE;
    case WM_ERASEBKGND:
        return 1;
    case WM_PAINT:
        paint();
        return 0;
    case WM_MOUSEMOVE: {
        if (bar.dragging && bar.mode == DockMode::Launcher) {
            POINT pt{};
            GetCursorPos(&pt);
            int nx = pt.x - bar.dragOffset.x;
            int ny = pt.y - bar.dragOffset.y;
            bar.hasFloatPos = true;
            bar.floatX = nx;
            bar.floatY = ny;
            bar.pos.x = nx;
            bar.pos.y = ny;
            SetWindowPos(w, nullptr, nx, ny, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
            return 0;
        }
        if (!bar.tracking) {
            TRACKMOUSEEVENT t{sizeof(t), TME_LEAVE, w, 0};
            TrackMouseEvent(&t);
            bar.tracking = true;
        }
        int over = hit(lp);
        if (over != bar.hover) {
            bar.hover = over;
            InvalidateRect(w, nullptr, FALSE);
        }
        SetCursor(LoadCursorW(nullptr,
                              over ? IDC_HAND : (bar.mode == DockMode::Launcher ? IDC_SIZEALL : IDC_ARROW)));
        return 0;
    }
    case WM_MOUSELEAVE:
        bar.tracking = false;
        bar.hover = 0;
        InvalidateRect(w, nullptr, FALSE);
        return 0;
    case WM_LBUTTONDOWN:
    case WM_LBUTTONDBLCLK: {
        int h = hit(lp);
        bool dbl = msg == WM_LBUTTONDBLCLK;
        if (!h && !dbl && bar.mode == DockMode::Launcher) {
            POINT pt{};
            GetCursorPos(&pt);
            bar.dragging = true;
            bar.dragOffset.x = pt.x - bar.pos.x;
            bar.dragOffset.y = pt.y - bar.pos.y;
            SetCapture(w);
            return 0;
        }
        if (h && (!dbl || (h >= Row && h < Row + VISIBLE_ROWS) || (h >= NewRegion && h < NewRegion + 4))) {
            action(h, dbl);
        }
        return 0;
    }
    case WM_LBUTTONUP:
    case WM_CAPTURECHANGED:
        if (bar.dragging) {
            bar.dragging = false;
            if (bar.hasFloatPos) {
                saveFloatPos(bar.floatX, bar.floatY);
            }
            if (msg == WM_LBUTTONUP) {
                ReleaseCapture();
            }
        }
        return 0;
    case WM_MOUSEWHEEL:
        if (bar.mode == DockMode::Docked && !bar.pos.tab && model.page == Page::List && !model.busy) {
            model.scroll(GET_WHEEL_DELTA_WPARAM(wp) < 0 ? 1 : -1);
            note(L"");
        }
        return 0;
    case WM_CTLCOLOREDIT:
        SetTextColor((HDC)wp, RGB(238, 245, 255));
        SetBkColor((HDC)wp, RGB(16, 17, 22));
        return (LRESULT)inputBrush;
    case WM_DPICHANGED:
    case WM_DISPLAYCHANGE:
        syncSoon();
        break;
    case WM_ACTIVATE:
        if (LOWORD(wp) != WA_INACTIVE && bar.mode == DockMode::Docked && anchor && IsWindow(anchor) &&
            IsWindowVisible(anchor) && !IsIconic(anchor)) {
            SetWindowPos(anchor, bar.hwnd, 0, 0, 0, 0,
                         SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_NOOWNERZORDER);
        }
        syncSoon();
        break;
    case WM_CLOSE:
        if (bar.mode == DockMode::Launcher) {
            showFloat = false;
            setShowFloat(false);
            syncSoon();
        } else if (model.page != Page::List) {
            leavePage();
        } else {
            action(Toggle, false);
        }
        return 0;
    }
    return DefWindowProcW(w, msg, wp, lp);
}

// ============================================================
// Unfocused Battle.net Discovery, Fullscreen Check & Animation
// ============================================================

struct BNetMatch {
    HWND hwnd{};
    DWORD pid = 0;
    Rect frame{};
    Rect work{};
    float scale = 1.f;
};

bool inspectBattleNetWindow(HWND w, BNetMatch &out) {
    if (!w || !IsWindow(w) || !IsWindowVisible(w) || IsIconic(w)) {
        return false;
    }
    DWORD style = (DWORD)GetWindowLongPtrW(w, GWL_EXSTYLE);
    if (style & WS_EX_TOOLWINDOW) {
        return false;
    }
    DWORD cloaked = 0;
    DwmGetWindowAttribute(w, DWMWA_CLOAKED, &cloaked, sizeof(cloaked));
    if (cloaked) {
        return false;
    }
    RECT r{};
    if (FAILED(DwmGetWindowAttribute(w, DWMWA_EXTENDED_FRAME_BOUNDS, &r, sizeof(r)))) {
        GetWindowRect(w, &r);
    }
    float scale = max(96u, GetDpiForWindow(w)) / 96.f;
    if (r.right - r.left < 300 * scale || r.bottom - r.top < 320 * scale) {
        return false;
    }
    DWORD pid = pidOf(w);
    if (!pid || pid == GetCurrentProcessId() || !battle(exeOf(pid))) {
        return false;
    }
    wchar_t cls[128]{};
    GetClassNameW(w, cls, 128);
    if (!wcscmp(cls, L"#32770") || !wcscmp(cls, L"#32768")) {
        return false;
    }
    wchar_t title[256]{};
    GetWindowTextW(w, title, 256);
    if (auxiliary(title)) {
        return false;
    }
    HMONITOR mon = MonitorFromWindow(w, MONITOR_DEFAULTTONULL);
    MONITORINFO mi{};
    mi.cbSize = sizeof(mi);
    if (!mon || !GetMonitorInfoW(mon, &mi)) {
        return false;
    }
    auto a = mi.rcWork;
    if (r.right <= a.left || r.bottom <= a.top || r.left >= a.right || r.top >= a.bottom) {
        return false;
    }
    out.hwnd = w;
    out.pid = pid;
    out.frame = {(int)r.left, (int)r.top, (int)r.right, (int)r.bottom};
    out.work = {(int)a.left, (int)a.top, (int)a.right, (int)a.bottom};
    out.scale = scale;
    return true;
}

struct EnumBNetCtx {
    bool found = false;
    BNetMatch match;
};

BOOL CALLBACK enumBattleNetProc(HWND w, LPARAM lp) {
    auto *ctx = (EnumBNetCtx *)lp;
    if (inspectBattleNetWindow(w, ctx->match)) {
        ctx->found = true;
        return FALSE; // Topmost in Z-order wins
    }
    return TRUE;
}

bool findBattleNetWindow(BNetMatch &out) {
    // Prefer foreground Battle.net window if Battle.net currently has focus
    if (inspectBattleNetWindow(GetForegroundWindow(), out)) {
        return true;
    }
    // Otherwise find the highest Z-order visible Battle.net window even when unfocused!
    EnumBNetCtx ctx;
    EnumWindows(enumBattleNetProc, (LPARAM)&ctx);
    if (ctx.found) {
        out = ctx.match;
        return true;
    }
    return false;
}

bool isForegroundFullscreen(HMONITOR mon) {
    HWND fg = GetForegroundWindow();
    if (!fg || pidOf(fg) == GetCurrentProcessId() || !IsWindowVisible(fg) || IsIconic(fg)) {
        return false;
    }
    DWORD cloaked = 0;
    if (SUCCEEDED(DwmGetWindowAttribute(fg, DWMWA_CLOAKED, &cloaked, sizeof(cloaked))) && cloaked != 0) {
        return false;
    }
    wchar_t cls[64]{};
    GetClassNameW(fg, cls, 64);
    if (!wcscmp(cls, L"Progman") || !wcscmp(cls, L"WorkerW") || !wcscmp(cls, L"Shell_TrayWnd") ||
        !wcscmp(cls, L"Shell_SecondaryTrayWnd") || !wcscmp(cls, L"NotifyIconOverflowWindow") ||
        !wcscmp(cls, L"Windows.UI.Core.CoreWindow") || !wcscmp(cls, L"TaskListThumbnailWnd")) {
        return false;
    }
    MONITORINFO mi{};
    mi.cbSize = sizeof(mi);
    if (!GetMonitorInfoW(mon, &mi)) {
        return false;
    }
    RECT fr{};
    if (!GetWindowRect(fg, &fr)) {
        return false;
    }
    return fr.left <= mi.rcMonitor.left && fr.top <= mi.rcMonitor.top && fr.right >= mi.rcMonitor.right &&
           fr.bottom >= mi.rcMonitor.bottom;
}

Place computeDockedPlace(const BNetMatch &m) {
    auto p = placeSingle(m.frame, m.work, m.scale, bar.fold, false);
    if (!p.tab) {
        bar.expanded = false;
    } else if (!bar.fold && (bar.expanded || model.page != Page::List)) {
        p = placeSingle(m.frame, m.work, m.scale, false, true);
    }
    return p;
}

Place computeLauncherPlace(HMONITOR *outMon = nullptr) {
    POINT refPt = bar.hasFloatPos ? POINT{bar.floatX + 20, bar.floatY + 20} : POINT{0, 0};
    HMONITOR mon = MonitorFromPoint(refPt, MONITOR_DEFAULTTOPRIMARY);
    if (outMon) {
        *outMon = mon;
    }
    MONITORINFO mi{};
    mi.cbSize = sizeof(mi);
    GetMonitorInfoW(mon, &mi);
    float dpi = max(96u, GetDpiForWindow(bar.hwnd)) / 96.f;
    Rect work{(int)mi.rcWork.left, (int)mi.rcWork.top, (int)mi.rcWork.right, (int)mi.rcWork.bottom};
    return placeLauncher(work, dpi, bar.hasFloatPos, bar.floatX, bar.floatY);
}

void applyWindowGeometry(Place p, bool topmost, HWND alignAbove, bool forceRepaint = false) {
    auto old = bar.pos;
    bool shape =
        old.w != p.w || old.h != p.h || old.tab != p.tab || old.scale != p.scale || old.onLeft != p.onLeft;
    bool reveal = !bar.shown;
    bar.pos = p;
    bar.shown = true;

    if (shape || reveal) {
        int rad = bar.mode == DockMode::Launcher ? 16 : 10;
        int diameter = (int)std::lround(rad * p.scale);
        auto r = CreateRoundRectRgn(0, 0, p.w + 1, p.h + 1, diameter, diameter);
        if (!SetWindowRgn(bar.hwnd, r, FALSE)) {
            DeleteObject(r);
        }
        bar.hover = 0;
    }

    bool isCurrentlyTopmost = (GetWindowLongPtrW(bar.hwnd, GWL_EXSTYLE) & WS_EX_TOPMOST) != 0;
    UINT flags = SWP_NOACTIVATE | SWP_SHOWWINDOW | SWP_NOOWNERZORDER;
    HWND insertAfter = HWND_TOPMOST;

    if (topmost) {
        insertAfter = HWND_TOPMOST;
    } else {
        if (isCurrentlyTopmost) {
            SetWindowPos(bar.hwnd, HWND_NOTOPMOST, 0, 0, 0, 0,
                         SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_NOOWNERZORDER);
        }
        if (alignAbove && IsWindow(alignAbove)) {
            if (GetForegroundWindow() == bar.hwnd) {
                flags |= SWP_NOZORDER;
            } else {
                HWND prev = GetWindow(alignAbove, GW_HWNDPREV);
                if (prev == bar.hwnd) {
                    flags |= SWP_NOZORDER;
                } else {
                    insertAfter = prev ? prev : HWND_TOP;
                }
            }
        } else {
            flags |= SWP_NOZORDER;
        }
    }

    syncActivationStyle();
    SetWindowPos(bar.hwnd, insertAfter, p.x, p.y, p.w, p.h, flags);
    if (shape || reveal || forceRepaint) {
        layoutFields(shape);
        InvalidateRect(bar.hwnd, nullptr, FALSE);
        UpdateWindow(bar.hwnd);
    }
}

void CALLBACK notify(HWINEVENTHOOK, DWORD ev, HWND w, LONG obj, LONG child, DWORD, DWORD) {
    if (ev == EVENT_SYSTEM_FOREGROUND || ev == EVENT_SYSTEM_MINIMIZESTART || ev == EVENT_SYSTEM_MINIMIZEEND ||
        (w == anchor && obj == OBJID_WINDOW && child == CHILDID_SELF)) {
        syncSoon();
    }
}

void attach(HWND w, DWORD pid) {
    if (w == anchor && targetPID == pid) {
        return;
    }
    if (moveHook) {
        UnhookWinEvent(moveHook);
        moveHook = nullptr;
    }
    anchor = w;
    targetPID = pid;
    if (w) {
        moveHook = SetWinEventHook(EVENT_OBJECT_LOCATIONCHANGE, EVENT_OBJECT_LOCATIONCHANGE, nullptr, notify,
                                   pid, 0, WINEVENT_OUTOFCONTEXT | WINEVENT_SKIPOWNPROCESS);
    }
    SetTimer(hub, WATCH, w ? 220 : (launching ? 150 : 450), nullptr);
}

void hideBar() {
    KillTimer(hub, ANIM);
    bar.anim.active = false;
    if (bar.mode == DockMode::Animating) {
        bar.mode = DockMode::Launcher;
    }
    if (bar.shown) {
        ShowWindow(bar.hwnd, SW_HIDE);
        bar.shown = false;
        bar.hover = 0;
    }
    layoutFields();
}

void startMorphAnimation(bool toDocked, Place endTarget) {
    if (!bar.shown) {
        // Not currently on screen, snap straight to destination mode
        bar.mode = toDocked ? DockMode::Docked : DockMode::Launcher;
        bar.anim.active = false;
        return;
    }
    bar.mode = DockMode::Animating;
    bar.anim.active = true;
    bar.anim.toDocked = toDocked;
    bar.anim.startTick = GetTickCount64();
    bar.anim.durationMs = toDocked ? 380 : 260;
    bar.anim.sx = bar.pos.x;
    bar.anim.sy = bar.pos.y;
    bar.anim.sw = bar.pos.w;
    bar.anim.sh = bar.pos.h;
    bar.anim.startScale = bar.pos.scale > 0.f ? bar.pos.scale : 1.f;
    bar.anim.progress = 0.f;
    bar.anim.fallbackEnd = endTarget;
    layoutFields(); // Hide EDIT fields while morphing
    SetTimer(hub, ANIM, 16, nullptr);
}

void stepAnimation() {
    if (!bar.anim.active || bar.mode != DockMode::Animating) {
        KillTimer(hub, ANIM);
        return;
    }
    ULONGLONG elapsed = GetTickCount64() - bar.anim.startTick;
    float t = bar.anim.durationMs ? min(1.f, (float)elapsed / (float)bar.anim.durationMs) : 1.f;
    float e = easeOutCubic(t);
    bar.anim.progress = e;

    Place endP = bar.anim.fallbackEnd;
    if (bar.anim.toDocked) {
        BNetMatch liveMatch;
        if (findBattleNetWindow(liveMatch)) {
            attach(liveMatch.hwnd, liveMatch.pid);
            endP = computeDockedPlace(liveMatch);
            bar.anim.fallbackEnd = endP;
        }
    } else {
        endP = computeLauncherPlace();
        bar.anim.fallbackEnd = endP;
    }

    auto lerpI = [e](int a, int b) { return a + (int)std::lround((b - a) * e); };
    Place cur{};
    cur.x = lerpI(bar.anim.sx, endP.x);
    cur.y = lerpI(bar.anim.sy, endP.y);
    cur.w = max(24, lerpI(bar.anim.sw, endP.w));
    cur.h = max(24, lerpI(bar.anim.sh, endP.h));
    cur.scale = bar.anim.startScale + (endP.scale - bar.anim.startScale) * e;
    cur.tab = endP.tab;
    cur.onLeft = endP.onLeft;

    applyWindowGeometry(cur, true, nullptr, true);

    if (t >= 1.f) {
        KillTimer(hub, ANIM);
        bar.anim.active = false;
        bar.mode = bar.anim.toDocked ? DockMode::Docked : DockMode::Launcher;
        syncActivationStyle();
        refresh();
        syncSoon();
    }
}

void sync() {
    if (paused) {
        hideBar();
        attach(nullptr, 0);
        return;
    }
    if (bar.mode == DockMode::Animating) {
        return;
    }

    BNetMatch match;
    if (findBattleNetWindow(match)) {
        // Battle.net is visible on screen (focused OR unfocused)!
        if (launching) {
            launching = false;
            KillTimer(hub, LAUNCH_TMO);
            if (model.status == L"正在启动战网…") {
                model.status.clear();
            }
        }
        attach(match.hwnd, match.pid);
        Place dest = computeDockedPlace(match);

        if (bar.mode == DockMode::Launcher && bar.shown) {
            // Smooth magnetic glide + morph from the small floating launcher to Battle.net's side!
            startMorphAnimation(true, dest);
            stepAnimation();
            return;
        }
        bar.mode = DockMode::Docked;
        applyWindowGeometry(dest, false, match.hwnd, false);
        return;
    }

    // Battle.net is NOT open or is minimized / hidden to tray -> show floating launcher box if enabled!
    attach(nullptr, 0);
    if (model.page != Page::List) {
        leavePage();
    }
    if (!showFloat) {
        hideBar();
        bar.mode = DockMode::Launcher;
        return;
    }
    HMONITOR mon = nullptr;
    Place lp = computeLauncherPlace(&mon);
    if (mon && isForegroundFullscreen(mon)) {
        hideBar();
        return;
    }
    if (bar.mode == DockMode::Docked && bar.shown) {
        // Smooth morph back to compact floating launcher
        startMorphAnimation(false, lp);
        stepAnimation();
        return;
    }
    bar.mode = DockMode::Launcher;
    if (!bar.dragging) {
        applyWindowGeometry(lp, true, nullptr, false);
    }
}

void closeGuide() {
    setGuideSeen(true);
    if (guide.hwnd && IsWindow(guide.hwnd)) {
        DestroyWindow(guide.hwnd);
    }
    guide = {};
}

LRESULT CALLBACK guideProc(HWND w, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
    case WM_ERASEBKGND:
        return 1;
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC dc = BeginPaint(w, &ps);
        if (guide.w > 0 && guide.h > 0 && guide.scale > 0.f) {
            HDC mem = CreateCompatibleDC(dc);
            auto bmp = CreateCompatibleBitmap(dc, guide.w, guide.h);
            auto old = SelectObject(mem, bmp);
            {
                GraphicsCanvas c(mem, guide.scale);
                Draw draw{c, model, false, false, guide.hover, {}};
                draw.guide();
                guide.hits.swap(draw.hits);
            }
            BitBlt(dc, 0, 0, guide.w, guide.h, mem, 0, 0, SRCCOPY);
            SelectObject(mem, old);
            DeleteObject(bmp);
            DeleteDC(mem);
        }
        EndPaint(w, &ps);
        return 0;
    }
    case WM_MOUSEMOVE: {
        if (guide.dragging) {
            POINT pt{};
            GetCursorPos(&pt);
            SetWindowPos(w, nullptr, pt.x - guide.dragOffset.x, pt.y - guide.dragOffset.y, 0, 0,
                         SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
            return 0;
        }
        if (!guide.tracking) {
            TRACKMOUSEEVENT t{sizeof(t), TME_LEAVE, w, 0};
            TrackMouseEvent(&t);
            guide.tracking = true;
        }
        int x = (int)std::floor(GET_X_LPARAM(lp) / guide.scale),
            y = (int)std::floor(GET_Y_LPARAM(lp) / guide.scale);
        int over = 0;
        for (const auto &h : guide.hits) {
            if (h.b.has(x, y)) {
                over = h.id;
                break;
            }
        }
        if (over != guide.hover) {
            guide.hover = over;
            InvalidateRect(w, nullptr, FALSE);
        }
        SetCursor(LoadCursorW(nullptr, over ? IDC_HAND : IDC_ARROW));
        return 0;
    }
    case WM_MOUSELEAVE:
        guide.tracking = false;
        guide.hover = 0;
        InvalidateRect(w, nullptr, FALSE);
        return 0;
    case WM_LBUTTONDOWN: {
        int x = (int)std::floor(GET_X_LPARAM(lp) / guide.scale),
            y = (int)std::floor(GET_Y_LPARAM(lp) / guide.scale);
        int clicked = 0;
        for (const auto &h : guide.hits) {
            if (h.b.has(x, y)) {
                clicked = h.id;
                break;
            }
        }
        if (clicked == GuideOk || clicked == GuideClose) {
            closeGuide();
            return 0;
        }
        POINT pt{};
        GetCursorPos(&pt);
        RECT wr{};
        GetWindowRect(w, &wr);
        guide.dragging = true;
        guide.dragOffset.x = pt.x - wr.left;
        guide.dragOffset.y = pt.y - wr.top;
        SetCapture(w);
        return 0;
    }
    case WM_LBUTTONUP:
    case WM_CAPTURECHANGED:
        if (guide.dragging) {
            guide.dragging = false;
            if (msg == WM_LBUTTONUP) {
                ReleaseCapture();
            }
        }
        return 0;
    case WM_KEYDOWN:
        if (wp == VK_ESCAPE || wp == VK_RETURN) {
            closeGuide();
            return 0;
        }
        break;
    case WM_CLOSE:
        closeGuide();
        return 0;
    case WM_DESTROY:
        guide.hwnd = nullptr;
        return 0;
    }
    return DefWindowProcW(w, msg, wp, lp);
}

void openGuide() {
    if (guide.hwnd && IsWindow(guide.hwnd)) {
        ShowWindow(guide.hwnd, SW_SHOW);
        SetForegroundWindow(guide.hwnd);
        return;
    }
    HMONITOR mon = MonitorFromPoint({0, 0}, MONITOR_DEFAULTTOPRIMARY);
    MONITORINFO mi{};
    mi.cbSize = sizeof(mi);
    GetMonitorInfoW(mon, &mi);
    HWND tmp = CreateWindowExW(WS_EX_TOPMOST, GuideClass, L"星渡 · 使用说明", WS_POPUP, 0, 0, 1, 1, nullptr,
                               nullptr, app, nullptr);
    if (!tmp) {
        return;
    }
    float dpi = max(96u, GetDpiForWindow(tmp)) / 96.f;
    auto wk = mi.rcWork;
    float scale =
        min(dpi, min((wk.bottom - wk.top - 40) / (float)GUIDE_H, (wk.right - wk.left - 40) / (float)GUIDE_W));
    int w = (int)std::lround(GUIDE_W * scale), h = (int)std::lround(GUIDE_H * scale);
    int x = wk.left + (wk.right - wk.left - w) / 2;
    int y = wk.top + (wk.bottom - wk.top - h) / 2;
    guide = {};
    guide.hwnd = tmp;
    guide.scale = scale;
    guide.w = w;
    guide.h = h;
    int diameter = (int)std::lround(16 * scale);
    auto rgn = CreateRoundRectRgn(0, 0, w + 1, h + 1, diameter, diameter);
    if (!SetWindowRgn(tmp, rgn, FALSE)) {
        DeleteObject(rgn);
    }
    SetWindowPos(tmp, HWND_TOPMOST, x, y, w, h, SWP_SHOWWINDOW);
    SetForegroundWindow(tmp);
    InvalidateRect(tmp, nullptr, FALSE);
    UpdateWindow(tmp);
}

void trayMenu() {
    HMENU menu = CreatePopupMenu();
    bool start = startEnabled();
    AppendMenuW(menu, MF_STRING | MF_DISABLED, 10, (Str(L"星渡  ·  战网账号侧栏   ") + APP_VERSION_W).c_str());
    if (updateState.hasUpdate && !updateState.latestTag.empty()) {
        Str upText = L"● 发现新版本 " + updateState.latestTag + L"（点击前往下载）";
        AppendMenuW(menu, MF_STRING, 11, upText.c_str());
    }
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING, 7, L"启动战网");
    if (!model.accounts.empty() && !model.busy) {
        HMENU sub = CreatePopupMenu();
        for (int i = 0; i < (int)model.accounts.size(); ++i) {
            const auto &acc = model.accounts[i];
            Str item = acc.label + L"  [" + regions[acc.region] + L"]";
            if (!model.snapped[i]) {
                item += L" (未采集)";
            }
            UINT flags = MF_STRING | (model.active == i ? MF_CHECKED : 0);
            AppendMenuW(sub, flags, 100 + i, item.c_str());
        }
        AppendMenuW(menu, MF_POPUP, (UINT_PTR)sub, L"快速切换账号");
    }
    if (!model.busy && !model.locked) {
        HMENU regSub = CreatePopupMenu();
        for (int r = 0; r < 4; ++r) {
            Str item = Str(regions[r]) + L" (" + codes[r] + L")";
            AppendMenuW(regSub, MF_STRING, 200 + r, item.c_str());
        }
        AppendMenuW(menu, MF_POPUP, (UINT_PTR)regSub, L"登录新号 / 切区");
        HMENU impSub = CreatePopupMenu();
        AppendMenuW(impSub, MF_STRING, 300, L"一键导入战网已登录账号");
        AppendMenuW(impSub, MF_STRING, 301, L"手动选择本地备份文件夹…");
        AppendMenuW(menu, MF_POPUP, (UINT_PTR)impSub, L"导入战网 / 备份数据");
    }
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING | (showFloat ? MF_CHECKED : 0), 8, L"未打开战网时显示浮框");
    AppendMenuW(menu, MF_STRING, 1, paused ? L"恢复全部显示" : L"暂停全部显示");
    AppendMenuW(menu, MF_STRING, 2, L"展开账号侧栏");
    AppendMenuW(menu, MF_STRING | (start ? MF_CHECKED : 0), 3, L"登录 Windows 时启动");
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING | (autoUpdate ? MF_CHECKED : 0), 13, L"自动检查更新");
    if (updateState.checking) {
        AppendMenuW(menu, MF_STRING | MF_DISABLED, 12, L"正在检查更新…");
    } else if (updateState.hasUpdate && !updateState.latestTag.empty()) {
        AppendMenuW(menu, MF_STRING, 12, L"重新检查更新");
    } else if (updateState.checked && updateState.networkOk) {
        AppendMenuW(menu, MF_STRING, 12, L"检查更新（已是最新）");
    } else if (updateState.checked && !updateState.networkOk) {
        AppendMenuW(menu, MF_STRING, 12, L"检查更新（暂未连上，点此重试）");
    } else {
        AppendMenuW(menu, MF_STRING, 12, L"检查更新");
    }
    AppendMenuW(menu, MF_STRING, 9, L"使用说明");
    AppendMenuW(menu, MF_STRING | (model.busy ? MF_DISABLED : 0), 4,
                model.busy ? L"退出星渡（操作进行中…）" : L"退出星渡");

    POINT p;
    GetCursorPos(&p);
    SetForegroundWindow(hub);
    int id = TrackPopupMenu(menu, TPM_RIGHTBUTTON | TPM_RETURNCMD | TPM_NONOTIFY, p.x, p.y, 0, hub, nullptr);
    DestroyMenu(menu);
    PostMessageW(hub, WM_NULL, 0, 0);

    if (id >= 100 && id < 100 + (int)model.accounts.size()) {
        int idx = id - 100;
        model.select(idx);
        beginSwitch(idx, true);
        return;
    }
    if (id >= 200 && id < 204) {
        beginLoginNew(id - 200, true);
        return;
    }
    if (id == 300) {
        beginImport(true, L"", true);
        return;
    }
    if (id == 301) {
        beginImportFolderDialog(true);
        return;
    }
    if (id == 7) {
        triggerLaunchFromFloat();
        return;
    }
    if (id == 8) {
        showFloat = !showFloat;
        setShowFloat(showFloat);
        if (showFloat) {
            paused = false;
        }
    }
    if (id == 1) {
        paused = !paused;
    }
    if (id == 2) {
        paused = false;
        bar.fold = false;
        bar.expanded = true;
    }
    if (id == 3 && !setStart(!start)) {
        MessageBoxW(hub, L"无法更改登录启动设置。", L"星渡", MB_ICONWARNING);
    }
    if (id == 11) {
        Str url = updateState.releaseUrl.empty() ? utf8ToWideUpdate(UPDATE_FALLBACK_URL)
                                                 : updateState.releaseUrl;
        ShellExecuteW(nullptr, L"open", url.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
        return;
    }
    if (id == 13) {
        autoUpdate = !autoUpdate;
        setAutoUpdate(autoUpdate);
        if (autoUpdate) {
            SetTimer(hub, UPDATE_TIMER, UPDATE_PERIOD_MS, nullptr);
        } else {
            KillTimer(hub, UPDATE_TIMER);
        }
        return;
    }
    if (id == 12) {
        beginUpdateCheck();
        return;
    }
    if (id == 9) {
        openGuide();
        return;
    }
    if (id == 4) {
        if (!model.busy) {
            DestroyWindow(hub);
        }
    } else {
        syncSoon();
    }
}

LRESULT CALLBACK hubProc(HWND w, UINT msg, WPARAM wp, LPARAM lp) {
    if (shellRestart && msg == shellRestart) {
        trayAdded = false;
        trayRetries = 0;
        ensureTrayIcon(false);
        syncSoon();
        return 0;
    }
    switch (msg) {
    case WM_WAKE_INSTANCE:
        ensureTrayIcon(true);
        paused = false;
        bar.fold = false;
        bar.expanded = true;
        syncSoon();
        if (!showFloat) {
            BNetMatch live;
            if (!findBattleNetWindow(live)) {
                balloon(L"星渡已在右下角托盘运行，右键托盘图标可快速切换或显示浮框");
            }
        }
        return 0;
    case WM_DISPLAYCHANGE:
    case WM_SETTINGCHANGE:
        syncSoon();
        return 0;
    case WM_TRAY:
        if (lp == WM_LBUTTONDBLCLK) {
            paused = false;
            showFloat = true;
            setShowFloat(true);
            bar.fold = false;
            bar.expanded = true;
            syncSoon();
        } else if (lp == WM_RBUTTONUP || lp == WM_CONTEXTMENU) {
            trayMenu();
        }
        return 0;
    case WM_SYNC:
        syncPending = false;
        sync();
        return 0;
    case WM_OP_PROGRESS: {
        std::unique_ptr<Str> s((Str *)lp);
        if (s && model.busy) {
            note(*s, 0);
        }
        return 0;
    }
    case WM_OP_DONE: {
        std::unique_ptr<OpResult> res((OpResult *)lp);
        model.busy = false;
        if (res) {
            std::vector<Profile> oldAccounts = model.accounts;
            Str oldActiveId = model.activeId;
            if (res->hasMergedAccounts) {
                int prevCount = (int)model.accounts.size();
                model.accounts.swap(res->mergedAccounts);
                if (!res->newActiveId.empty()) {
                    model.activeId = res->newActiveId;
                }
                model.syncActiveIndex();
                refreshSnapshotFlags(model);
                if (!res->newActiveId.empty() && model.active >= 0) {
                    model.select(model.active);
                } else if (res->importedAdded > 0 && prevCount < (int)model.accounts.size()) {
                    model.select(prevCount);
                } else {
                    model.clampSelection();
                }
                if (model.page == Page::Import) {
                    model.page = Page::List;
                    layoutFields();
                }
            } else {
                if (res->clearActive) {
                    model.activeId.clear();
                } else if (!res->newActiveId.empty()) {
                    model.activeId = res->newActiveId;
                }
                model.syncActiveIndex();
                refreshSnapshotFlags(model);
            }
            bool persisted = true;
            if (!model.locked) {
                persisted = writeAccounts(model.accounts, model.activeId);
                if (!persisted) {
                    model.accounts.swap(oldAccounts);
                    model.activeId = oldActiveId;
                    model.syncActiveIndex();
                    refreshSnapshotFlags(model);
                    model.clampSelection();
                }
            }
            Str finalMsg = persisted ? res->message : L"账号文件写入失败，变更未保存";
            note(finalMsg, 8000);
            if (res->notifyBalloon && !bar.shown) {
                balloon(finalMsg);
            }
        }
        layoutFields();
        syncSoon();
        return 0;
    }
    case WM_UPDATE_DONE: {
        std::unique_ptr<UpdateResult> res((UpdateResult *)lp);
        updateState.checking = false;
        updateState.checked = true;
        if (res && res->networkOk) {
            updateState.networkOk = true;
            updateState.hasUpdate = res->hasUpdate;
            updateState.latestTag = res->latestTag;
            updateState.releaseUrl = res->releaseUrl;
        } else {
            updateState.networkOk = false;
        }
        refreshTrayTip();
        return 0;
    }
    case WM_TIMER:
        switch (wp) {
        case ANIM:
            stepAnimation();
            break;
        case WATCH:
            syncSoon();
            break;
        case LAUNCH_TMO:
            KillTimer(hub, LAUNCH_TMO);
            if (launching) {
                launching = false;
                note(L"战网启动较慢，打开后会自动吸附", 4000);
                SetTimer(hub, WATCH, 450, nullptr);
            }
            break;
        case NOTE:
            note(L"");
            break;
        case WARNING:
            model.warning.clear();
            KillTimer(hub, WARNING);
            refresh();
            break;
        case TRAY_RETRY:
            ensureTrayIcon(false);
            if (trayAdded) {
                syncSoon();
            }
            break;
        case ACCOUNT_RETRY:
            if (model.locked && accountRetries < 5) {
                ++accountRetries;
                model.locked = !readAccounts(model);
                if (!model.locked) {
                    refreshSnapshotFlags(model);
                    KillTimer(hub, ACCOUNT_RETRY);
                    refresh();
                }
            } else {
                KillTimer(hub, ACCOUNT_RETRY);
            }
            break;
        case UPDATE_TIMER:
            if (autoUpdate) {
                SetTimer(hub, UPDATE_TIMER, UPDATE_PERIOD_MS, nullptr);
                beginUpdateCheck();
            } else {
                KillTimer(hub, UPDATE_TIMER);
            }
            break;
        }
        return 0;
    case WM_QUERYENDSESSION:
        if (opThread) {
            WaitForSingleObject(opThread, 5000);
        }
        return TRUE;
    case WM_DESTROY:
        KillTimer(hub, ANIM);
        KillTimer(hub, TRAY_RETRY);
        KillTimer(hub, ACCOUNT_RETRY);
        KillTimer(hub, UPDATE_TIMER);
        if (trayAdded) {
            Shell_NotifyIconW(NIM_DELETE, &tray);
            trayAdded = false;
        }
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(w, msg, wp, lp);
}

int run() {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    WNDCLASSW wc{};
    wc.hInstance = app;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.lpszClassName = HubClass;
    wc.lpfnWndProc = hubProc;
    if (!RegisterClassW(&wc)) {
        return 1;
    }
    wc.lpszClassName = PanelClass;
    wc.lpfnWndProc = dockProc;
    wc.style = CS_DBLCLKS;
    if (!RegisterClassW(&wc)) {
        return 1;
    }
    wc.lpszClassName = GuideClass;
    wc.lpfnWndProc = guideProc;
    wc.style = 0;
    if (!RegisterClassW(&wc)) {
        return 1;
    }
    hub = CreateWindowExW(WS_EX_TOOLWINDOW, HubClass, L"星渡 · 战网账号侧栏", WS_POPUP, 0, 0, 0, 0, nullptr,
                          nullptr, app, nullptr);
    if (!hub) {
        return 1;
    }
    inputBrush = CreateSolidBrush(RGB(16, 17, 22));
    if (!CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_TOPMOST | WS_EX_NOACTIVATE, PanelClass, L"星渡 · 我的账号",
                         WS_POPUP | WS_CLIPCHILDREN, 0, 0, 1, 1, nullptr, nullptr, app, nullptr)) {
        return 1;
    }
    for (int i = 0; i < 2; ++i) {
        fields[i] = CreateWindowExW(0, L"EDIT", L"", WS_CHILD | WS_TABSTOP | ES_AUTOHSCROLL, 0, 0, 1, 1,
                                    bar.hwnd, (HMENU)(INT_PTR)(100 + i), app, nullptr);
        if (!fields[i]) {
            return 1;
        }
        SendMessageW(fields[i], EM_SETLIMITTEXT, i ? 160 : 24, 0);
        SendMessageW(fields[i], EM_SETMARGINS, EC_LEFTMARGIN | EC_RIGHTMARGIN, 0);
    }
    applyPrivateUserDacl(storagePath());
    recoverHalfCommittedSessions();
    model.locked = !readAccounts(model);
    refreshSnapshotFlags(model);
    if (model.locked && autostartLaunch) {
        accountRetries = 0;
        SetTimer(hub, ACCOUNT_RETRY, 2000, nullptr);
    }
    reconcileAutostart();
    showFloat = showFloatEnabled();
    autoUpdate = autoUpdateEnabled();
    bar.hasFloatPos = loadFloatPos(bar.floatX, bar.floatY);

    tray.cbSize = sizeof(tray);
    tray.hWnd = hub;
    tray.uID = 1;
    tray.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP;
    tray.uCallbackMessage = WM_TRAY;
    tray.hIcon = (HICON)LoadImageW(app, MAKEINTRESOURCEW(101), IMAGE_ICON, GetSystemMetrics(SM_CXSMICON),
                                   GetSystemMetrics(SM_CYSMICON), LR_SHARED);
    refreshTrayTip();
    shellRestart = RegisterWindowMessageW(L"TaskbarCreated");
    ensureTrayIcon(false);
    foregroundHook = SetWinEventHook(EVENT_SYSTEM_FOREGROUND, EVENT_SYSTEM_FOREGROUND, nullptr, notify, 0, 0,
                                     WINEVENT_OUTOFCONTEXT);
    minimizeHook = SetWinEventHook(EVENT_SYSTEM_MINIMIZESTART, EVENT_SYSTEM_MINIMIZEEND, nullptr, notify, 0,
                                   0, WINEVENT_OUTOFCONTEXT);
    SetTimer(hub, WATCH, 450, nullptr);
    if (autoUpdate) {
        SetTimer(hub, UPDATE_TIMER, UPDATE_FIRST_DELAY_MS, nullptr);
    }
    syncSoon();
    if (!guideSeen() && !autostartLaunch) {
        openGuide();
    }

    MSG msg{};
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        if (msg.message == WM_KEYDOWN &&
            (msg.hwnd == fields[0] || msg.hwnd == fields[1] || msg.hwnd == bar.hwnd)) {
            if (model.busy) {
                continue;
            }
            if (msg.wParam == VK_ESCAPE) {
                if (model.page != Page::List) {
                    action(Back, false);
                }
                continue;
            }
            if (model.page == Page::Edit) {
                if (msg.wParam == VK_RETURN) {
                    save(false);
                    continue;
                }
                if (msg.wParam == VK_TAB) {
                    SetFocus(msg.hwnd == fields[0] ? fields[1] : fields[0]);
                    continue;
                }
                if (msg.wParam == 'A' && (GetKeyState(VK_CONTROL) & 0x8000)) {
                    SendMessageW(msg.hwnd, EM_SETSEL, 0, -1);
                    continue;
                }
            }
        }
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    if (opThread) {
        WaitForSingleObject(opThread, 5000);
        CloseHandle(opThread);
        opThread = nullptr;
    }
    if (updateThread) {
        WaitForSingleObject(updateThread, 3000);
        CloseHandle(updateThread);
        updateThread = nullptr;
    }
    if (moveHook) {
        UnhookWinEvent(moveHook);
    }
    if (minimizeHook) {
        UnhookWinEvent(minimizeHook);
    }
    if (foregroundHook) {
        UnhookWinEvent(foregroundHook);
    }
    if (guide.hwnd && IsWindow(guide.hwnd)) {
        DestroyWindow(guide.hwnd);
    }
    DestroyWindow(bar.hwnd);
    if (inputFont) {
        DeleteObject(inputFont);
    }
    DeleteObject(inputBrush);
    return 0;
}
} // namespace star

int WINAPI wWinMain(HINSTANCE h, HINSTANCE, PWSTR cmd, int) {
    bool isAutostart = cmd && star::hasAutostartArg(cmd);
    if (isAutostart && star::isStartupApprovedDisabled()) {
        return 0;
    }
    HANDLE lock = CreateMutexW(nullptr, FALSE, L"Local\\StarDockBN.single.1");
    if (!lock || GetLastError() == ERROR_ALREADY_EXISTS) {
        if (!isAutostart) {
            if (HWND existing = FindWindowW(star::HubClass, nullptr)) {
                PostMessageW(existing, star::WM_WAKE_INSTANCE, 0, 0);
            }
        }
        if (lock) {
            CloseHandle(lock);
        }
        return 0;
    }
    star::autostartLaunch = isAutostart;
    star::Str dir = star::exeDir();
    if (!dir.empty()) {
        SetCurrentDirectoryW(dir.c_str());
    }
    star::app = h;
    HRESULT comHr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    Gdiplus::GdiplusStartupInput in;
    ULONG_PTR token = 0;
    if (Gdiplus::GdiplusStartup(&token, &in, nullptr) != Gdiplus::Ok) {
        if (SUCCEEDED(comHr)) {
            CoUninitialize();
        }
        CloseHandle(lock);
        return 1;
    }
    int code = star::run();
    Gdiplus::GdiplusShutdown(token);
    if (SUCCEEDED(comHr)) {
        CoUninitialize();
    }
    CloseHandle(lock);
    return code;
}
