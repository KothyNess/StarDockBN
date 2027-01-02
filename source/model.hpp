#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cwctype>
#include <initializer_list>
#include <string>
#include <vector>

namespace star {
using Str = std::wstring;
using std::max;
using std::min;

constexpr const wchar_t *regions[] = {L"国服", L"亚洲", L"美洲", L"欧洲"};
constexpr const wchar_t *regionSubs[] = {L"中国大陆战网", L"亚服 · KR / TW", L"美服 · Americas",
                                         L"欧服 · Europe"};
constexpr const wchar_t *codes[] = {L"CN", L"AS", L"US", L"EU"};
constexpr int MAX_ACCOUNTS = 60, PANEL_W = 284, PANEL_H = 420, TAB_W = 34, TAB_H = 90, VISIBLE_ROWS = 4;
constexpr int LAUNCHER_W = 204, LAUNCHER_H = 108;
constexpr int GUIDE_W = 468, GUIDE_H = 446;

struct Profile {
    Str id;
    Str label;
    Str login;
    int region = 0; // 0=CN, 1=AS(KR), 2=US, 3=EU
    int art = 0;    // 0..4
};

inline Str trim(const Str &s) {
    auto a = s.find_first_not_of(L" \t\r\n　");
    return a == Str::npos ? L"" : s.substr(a, s.find_last_not_of(L" \t\r\n　") - a + 1);
}

inline Str lower(Str s) {
    for (auto &c : s) {
        c = (wchar_t)towlower(c);
    }
    return s;
}

inline bool clean(const Str &s) {
    for (auto c : s) {
        if (c < 32 || c == 127 || (c >= 0x202a && c <= 0x202e) || (c >= 0x2066 && c <= 0x2069)) {
            return false;
        }
    }
    return true;
}

inline bool validId(const Str &s) {
    if (s.empty() || s.size() > 40) {
        return false;
    }
    for (auto c : s) {
        bool ok = (c >= L'a' && c <= L'z') || (c >= L'A' && c <= L'Z') || (c >= L'0' && c <= L'9') ||
                  c == L'_' || c == L'-';
        if (!ok) {
            return false;
        }
    }
    return true;
}

inline Str legacyId(const Str &label, const Str &login, int region, size_t idx) {
    uint64_t h = 14695981039346656037ull;
    auto mix = [&](uint64_t v) {
        h ^= v;
        h *= 1099511628211ull;
    };
    for (auto c : label) {
        mix((uint64_t)c);
    }
    mix(0xff);
    for (auto c : lower(login)) {
        mix((uint64_t)c);
    }
    mix((uint64_t)region + 1);
    mix((uint64_t)idx + 17);
    static const wchar_t hex[] = L"0123456789abcdef";
    Str out = L"acc_";
    for (int i = 15; i >= 0; --i) {
        out.push_back(hex[(h >> (i * 4)) & 0xf]);
    }
    return out;
}

inline bool validLogin(const Str &s) {
    return s.size() <= 160 && clean(s) && s.find(L',') == Str::npos;
}

inline bool valid(const Profile &p) {
    return validId(p.id) && clean(p.label) && !trim(p.label).empty() && p.label.size() <= 24 &&
           validLogin(p.login) && p.region >= 0 && p.region < 4 && p.art >= 0 && p.art < 5;
}

inline Str mask(const Str &s) {
    if (s.empty()) {
        return L"";
    }
    auto a = s.find(L'@');
    if (a != Str::npos) {
        auto n = min<size_t>(a > 2 ? 2 : (a > 1 ? 1 : 0), a);
        if (n && s[n - 1] >= 0xd800 && s[n - 1] <= 0xdbff) {
            --n;
        }
        return s.substr(0, n) + L"•••" + s.substr(a);
    }
    auto p = s[0] == L'+' ? 1u : 0u;
    if (s.size() - p >= 6 && s.size() - p <= 15 && s.find_first_not_of(L"0123456789", p) == Str::npos) {
        return s.substr(0, 2) + L"••••" + s.substr(s.size() - 3);
    }
    return s;
}

enum class Page { List, Edit, NewLogin, Import, Remove };
enum class DockMode { Launcher, Animating, Docked };

enum Action {
    Nothing,
    Toggle,
    Add,
    OpenNewLogin,
    Back,
    Save,
    Delete,
    YesDelete,
    Switch,
    Capture,
    CaptureEditing,
    DoNewLogin,
    Prev,
    Next,
    TabSave,
    TabNewLogin,
    TabImport,
    ImportAuto,
    ImportFolder,
    LaunchBNet,
    HideFloat,
    GuideOk,
    GuideClose,
    Filter = 100,     // 100 = All, 101..104 = CN/AS/US/EU
    Row = 110,        // 110..113
    More = 120,       // 120..123
    EditRegion = 130, // 130..133
    Art = 140,        // 140..144
    NewRegion = 150   // 150..153
};
static_assert(GuideClose < Filter, "Action enum IDs must not overlap");

struct Box {
    int x = 0, y = 0, w = 0, h = 0;
    bool has(int px, int py) const { return px >= x && px < x + w && py >= y && py < y + h; }
};

struct Hot {
    Box b;
    int id;
};

struct Model {
    std::vector<Profile> accounts;
    Str activeId;
    int filter = -1; // -1 = All, 0..3 = CN/AS/US/EU
    int selected = -1, first = 0, editing = -1, defaultRegion = 0, newLoginRegion = 0, art = 0;
    Page page = Page::List;
    Str status, warning;
    int active = -1;
    bool snapped[MAX_ACCOUNTS]{};
    bool busy = false, locked = false;

    std::vector<int> filtered() const {
        std::vector<int> idx;
        idx.reserve(accounts.size());
        for (int i = 0; i < (int)accounts.size(); ++i) {
            if (filter < 0 || accounts[i].region == filter) {
                idx.push_back(i);
            }
        }
        return idx;
    }

    bool has() const { return selected >= 0 && selected < (int)accounts.size(); }
    bool selectedSnapped() const { return has() && snapped[selected]; }
    bool selectedActive() const { return has() && selected == active; }

    int filteredPos(const std::vector<int> &vis) const {
        for (int k = 0; k < (int)vis.size(); ++k) {
            if (vis[k] == selected) {
                return k;
            }
        }
        return -1;
    }

    int lastFor(int count) const { return max(0, count - VISIBLE_ROWS); }

    void syncActiveIndex() {
        active = -1;
        if (activeId.empty()) {
            return;
        }
        for (int i = 0; i < (int)accounts.size(); ++i) {
            if (accounts[i].id == activeId) {
                active = i;
                break;
            }
        }
    }

    void clampSelection() {
        auto vis = filtered();
        if (vis.empty()) {
            selected = -1;
            first = 0;
            return;
        }
        int pos = filteredPos(vis);
        if (pos < 0) {
            pos = 0;
            selected = vis[0];
        }
        first = std::clamp(first, 0, lastFor((int)vis.size()));
        if (pos < first) {
            first = pos;
        } else if (pos >= first + VISIBLE_ROWS) {
            first = pos - VISIBLE_ROWS + 1;
        }
    }

    void setFilter(int f) {
        filter = (f >= 0 && f < 4) ? f : -1;
        first = 0;
        clampSelection();
        status.clear();
    }

    void scroll(int diff) {
        auto vis = filtered();
        if (vis.empty()) {
            first = 0;
            selected = -1;
            return;
        }
        first = std::clamp(first + diff, 0, lastFor((int)vis.size()));
        int pos = filteredPos(vis);
        if (pos < first || pos >= first + VISIBLE_ROWS) {
            selected = vis[first];
        }
    }

    void select(int accountIndex) {
        if (accounts.empty()) {
            selected = -1;
            first = 0;
            status.clear();
            return;
        }
        selected = std::clamp(accountIndex, 0, (int)accounts.size() - 1);
        if (filter >= 0 && accounts[selected].region != filter) {
            filter = -1;
        }
        clampSelection();
        status.clear();
    }

    void beginEdit(int i, int detectedRegion = -1) {
        editing = i;
        warning.clear();
        page = Page::Edit;
        if (i < 0) {
            defaultRegion =
                (detectedRegion >= 0 && detectedRegion < 4) ? detectedRegion : (filter >= 0 ? filter : 0);
            art = int(accounts.size() % 5);
        } else {
            defaultRegion = accounts[i].region;
            art = accounts[i].art;
        }
    }

    void beginNewLogin(int preferredRegion = -1) {
        warning.clear();
        page = Page::NewLogin;
        if (preferredRegion >= 0 && preferredRegion < 4) {
            newLoginRegion = preferredRegion;
        } else if (filter >= 0 && filter < 4) {
            newLoginRegion = filter;
        }
    }

    void beginImport() {
        warning.clear();
        page = Page::Import;
    }
};

inline bool encode(const std::vector<Profile> &a, const Str &activeId, Str &buf) {
    if (a.size() > MAX_ACCOUNTS) {
        return false;
    }
    if (!activeId.empty() && !validId(activeId)) {
        return false;
    }
    buf = L"StarDock/2\n";
    buf += L"active\t" + activeId + L"\n";
    for (const auto &p : a) {
        if (!valid(p)) {
            return false;
        }
        buf += p.id + L"\t" + p.label + L"\t" + p.login + L"\t" + std::to_wstring(p.region) + L"\t" +
               std::to_wstring(p.art) + L"\n";
    }
    return true;
}

inline bool decode(const Str &buf, Model &m) {
    const Str h1 = L"StarDock/1\n";
    const Str h2 = L"StarDock/2\n";
    if (!buf.compare(0, h1.size(), h1)) {
        std::vector<Profile> records;
        for (size_t pos = h1.size(); pos < buf.size();) {
            size_t a = buf.find(L'\t', pos);
            if (a == Str::npos) {
                return false;
            }
            size_t b = buf.find(L'\t', a + 1);
            if (b == Str::npos || b + 4 >= buf.size() || buf[b + 2] != L'\t' || buf[b + 4] != L'\n') {
                return false;
            }
            Str lbl = buf.substr(pos, a - pos);
            Str log = buf.substr(a + 1, b - a - 1);
            int reg = buf[b + 1] - L'0';
            int art = buf[b + 3] - L'0';
            Profile p{legacyId(lbl, log, reg, records.size()), lbl, log, reg, art};
            if (!valid(p) || records.size() >= MAX_ACCOUNTS) {
                return false;
            }
            records.push_back(std::move(p));
            pos = b + 5;
        }
        m.accounts.swap(records);
        m.activeId.clear();
        m.syncActiveIndex();
        m.select(0);
        return true;
    }
    if (!buf.compare(0, h2.size(), h2)) {
        size_t pos = h2.size();
        Str act;
        if (buf.compare(pos, 7, L"active\t") == 0) {
            size_t nl = buf.find(L'\n', pos + 7);
            if (nl == Str::npos) {
                return false;
            }
            act = buf.substr(pos + 7, nl - (pos + 7));
            if (!act.empty() && !validId(act)) {
                return false;
            }
            pos = nl + 1;
        }
        std::vector<Profile> records;
        std::vector<Str> seenIds;
        while (pos < buf.size()) {
            size_t nl = buf.find(L'\n', pos);
            if (nl == Str::npos) {
                return false;
            }
            Str line = buf.substr(pos, nl - pos);
            pos = nl + 1;
            size_t t1 = line.find(L'\t');
            size_t t2 = t1 == Str::npos ? Str::npos : line.find(L'\t', t1 + 1);
            size_t t3 = t2 == Str::npos ? Str::npos : line.find(L'\t', t2 + 1);
            size_t t4 = t3 == Str::npos ? Str::npos : line.find(L'\t', t3 + 1);
            if (t4 == Str::npos || line.find(L'\t', t4 + 1) != Str::npos) {
                return false;
            }
            if (t4 - t3 != 2 || line.size() - t4 != 2) {
                return false;
            }
            Profile p{line.substr(0, t1), line.substr(t1 + 1, t2 - t1 - 1), line.substr(t2 + 1, t3 - t2 - 1),
                      line[t3 + 1] - L'0', line[t4 + 1] - L'0'};
            if (!valid(p) || records.size() >= MAX_ACCOUNTS) {
                return false;
            }
            Str lowId = lower(p.id);
            for (const auto &seen : seenIds) {
                if (seen == lowId) {
                    return false;
                }
            }
            seenIds.push_back(std::move(lowId));
            records.push_back(std::move(p));
        }
        m.accounts.swap(records);
        m.activeId = act;
        m.syncActiveIndex();
        m.select(m.active >= 0 ? m.active : 0);
        return true;
    }
    return false;
}

enum class Focus { Client, Dock, Transient, Other };
enum class Visibility { Attach, Keep, Hide };

inline Visibility decide(Focus f, bool validAnchor, uint64_t transientMs) {
    if (f == Focus::Client) {
        return Visibility::Attach;
    }
    if (!validAnchor || f == Focus::Other) {
        return Visibility::Hide;
    }
    if (f == Focus::Dock || transientMs < 550) {
        return Visibility::Keep;
    }
    return Visibility::Hide;
}

struct Rect {
    int l, t, r, b;
    int width() const { return r - l; }
    int height() const { return b - t; }
};

struct Place {
    int x, y, w, h;
    float scale;
    bool tab;
    bool onLeft; // true when automatically docked to Battle.net's left side
};

// Smart single-sidebar placement: prefers right of Battle.net; falls back to left if right is clipped;
// folds into a compact right-edge tab when neither side has room (e.g. maximized) or user folded it.
inline Place placeSingle(Rect a, Rect work, float dpi, bool folded, bool expanded) {
    auto px = [&](int n) { return (int)std::lround(n * dpi); };
    int gap = px(10), margin = px(5);
    float panelScale = min(dpi, min((work.height() - margin * 2) / (float)PANEL_H,
                                    (work.width() - margin * 2) / (float)PANEL_W));
    int panelW = (int)std::lround(PANEL_W * panelScale);
    const bool fitsRight = a.r + gap + panelW <= work.r - margin;
    const bool fitsLeft = !fitsRight && (a.l - gap - panelW >= work.l + margin);
    const bool fitsOutside = fitsRight || fitsLeft;
    bool tab = folded || (!fitsOutside && !expanded);
    int dw = tab ? TAB_W : PANEL_W, dh = tab ? TAB_H : PANEL_H;
    float scale = tab ? min(dpi, min((work.height() - margin * 2) / (float)dh,
                                     (work.width() - margin * 2) / (float)dw))
                      : panelScale;
    int w = (int)std::lround(dw * scale), h = (int)std::lround(dh * scale);
    bool onLeft = fitsLeft && !tab;
    int x = onLeft ? a.l - gap - w : fitsRight ? (tab ? a.r + gap : a.r + gap) : a.r - w - margin;
    if (tab && fitsLeft) {
        x = a.l - gap - w;
        onLeft = true;
    }
    int upper = max(a.t, work.t), lower = min(a.b, work.b);
    int y = upper + (lower - upper - h) / 2;
    return {std::clamp(x, work.l + margin, work.r - margin - w),
            std::clamp(y, work.t + margin, work.b - margin - h),
            w,
            h,
            scale,
            tab,
            onLeft};
}

inline float easeOutCubic(float t) {
    float c = std::clamp(t, 0.f, 1.f);
    float inv = 1.f - c;
    return 1.f - inv * inv * inv;
}

inline Place placeLauncher(Rect work, float dpi, bool hasSavedPos, int savedX, int savedY) {
    auto px = [&](int n) { return (int)std::lround(n * dpi); };
    int margin = px(18);
    float scale = min(dpi, min((work.height() - margin * 2) / (float)LAUNCHER_H,
                               (work.width() - margin * 2) / (float)LAUNCHER_W));
    int w = (int)std::lround(LAUNCHER_W * scale), h = (int)std::lround(LAUNCHER_H * scale);
    int x = hasSavedPos ? savedX : (work.r - w - margin);
    int y = hasSavedPos ? savedY : (work.b - h - margin);
    return {std::clamp(x, work.l + 6, work.r - 6 - w),
            std::clamp(y, work.t + 6, work.b - 6 - h),
            w,
            h,
            scale,
            false,
            false};
}

inline bool auxiliary(const Str &title) {
    const Str s = lower(title);
    for (auto word :
         {L"好友列表", L"聊天", L"游戏设置", L"战网设置", L"啟動器設定", L"偏好设置", L"friends list",
          L"settings", L"chat window", L"patch notes", L"更新说明", L"补丁说明"}) {
        if (s.find(word) != Str::npos) {
            return true;
        }
    }
    return false;
}

} // namespace star
