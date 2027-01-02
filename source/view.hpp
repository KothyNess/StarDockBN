#pragma once
#include "model.hpp"

namespace star {
using Color = unsigned int;
constexpr Color fg = 0xf4f5f7, muted = 0xa8adb8, sub = 0xd3d6dc, edge = 0x373c45, blue = 0x159cff,
                panel = 0x1c1f25, dark = 0x101116;

struct P {
    float x, y;
};

struct Canvas {
    virtual void box(float x, float y, float w, float h, float r, Color fill, Color outline = 0,
                     Color end = 0, bool vert = false) = 0;
    virtual void line(float x, float y, float u, float v, Color color, float width = 1.5f) = 0;
    virtual void circle(float x, float y, float r, Color c, Color end = 0) = 0;
    virtual void ring(float x, float y, float r, Color c, float width = 1.5f) = 0;
    virtual void poly(std::initializer_list<P> pts, Color c) = 0;
    virtual void clip(float x, float y, float r) = 0;
    virtual void unclip() = 0;
    virtual void text(float x, float cy, float width, const Str &s, float size, Color color,
                      bool bold = false, int align = 0) = 0;
    virtual ~Canvas() = default;
};

inline void globe(Canvas &c, float x, float y, Color col) {
    c.ring(x, y, 8.5f, col, 1.4f);
    c.line(x - 8.5f, y, x + 8.5f, y, col, 1.2f);
    for (float d : {-1.f, 1.f}) {
        c.line(x - 6.5f, y + 4.8f * d, x + 6.5f, y + 4.8f * d, col, 1.1f);
        c.line(x, y - 8.5f, x + d * 3.f, y - 4.5f, col, 1.25f);
        c.line(x + d * 3.f, y - 4.5f, x + d * 3.8f, y, col, 1.25f);
        c.line(x + d * 3.8f, y, x + d * 3.f, y + 4.5f, col, 1.25f);
        c.line(x + d * 3.f, y + 4.5f, x, y + 8.5f, col, 1.25f);
    }
}

inline void avatar(Canvas &c, float x, float y, int i, float r) {
    static const Color p[][3] = {{0x196caa, 0x0b2448, 0x86deff},
                                 {0xab6925, 0x411d15, 0xffd485},
                                 {0x7639ac, 0x281952, 0xe1b7ff},
                                 {0x137864, 0x122e33, 0x8af2cf},
                                 {0xb53b43, 0x3e131f, 0xffb197}};
    auto a = p[i % 5];
    c.circle(x, y, r, a[0], a[1]);
    c.ring(x, y, r - .5f, a[0], 1);
    auto at = [&](float u, float v) { return P{x + u * r / 16, y + v * r / 16}; };
    Color f = a[2];
    if (i == 0) {
        for (float k : {-1.f, 1.f}) {
            c.poly({at(k, -5), at(k * 12, -8), at(k * 8, -3), at(k * 4, -2), at(k * 2, 2)}, f);
            c.poly({at(k * 3, 3), at(k * 9, -1), at(k * 6, 4), at(k * 2, 6)}, f);
        }
        c.poly({at(0, -11), at(2, -5), at(0, 10), at(-2, -5)}, 0xe7f7ff);
    } else if (i == 1) {
        c.poly({at(0, -11), at(9, -7), at(7, 4), at(0, 11), at(-7, 4), at(-9, -7)}, f);
        c.poly({at(0, -8), at(6, -5), at(5, 3), at(0, 8), at(-5, 3), at(-6, -5)}, a[1]);
        c.poly({at(0, -6), at(2, 1), at(0, 6), at(-2, 1)}, f);
    } else if (i == 2) {
        for (float k : {-1.f, 1.f}) {
            c.poly({at(0, -12), at(10 * k, 0), at(k, 10), at(6 * k, 0)}, f);
        }
        c.poly({at(0, -6), at(3, 0), at(0, 8), at(-3, 0)}, 0xffeaff);
    } else if (i == 3) {
        c.poly({at(-10, 7), at(-7, -4), at(9, -10), at(6, 3), at(-5, 8), at(5, -5)}, f);
    } else {
        c.poly({at(-9, 0), at(-6, -6), at(-4, -2), at(2, -12), at(9, 0), at(6, 7), at(1, 10), at(3, 2),
                at(-1, -1), at(-5, 8)},
               f);
    }
}

inline void icon(Canvas &c, int id, float x, float y, Color col) {
    auto L = [&](int a, int b, int d, int e) { c.line(x + a, y + b, x + d, y + e, col, 1.7f); };
    switch (id) {
    case 1:
        c.ring(x, y - 4, 3.4f, col);
        L(-7, 7, -6, 4);
        L(-6, 4, -3, 2);
        L(-3, 2, 3, 2);
        L(3, 2, 6, 4);
        L(6, 4, 7, 7);
        break;
    case 2:
        L(-2, -4, 2, 0);
        L(2, 0, -2, 4);
        break;
    case 3:
        L(2, -4, -2, 0);
        L(-2, 0, 2, 4);
        break;
    case 4:
        L(-5, 0, 5, 0);
        L(0, -5, 0, 5);
        break;
    case 5:
        L(-5, 0, -2, 3);
        L(-2, 3, 5, -4);
        break;
    case 6:
        for (int i : {-4, 0, 4}) {
            c.circle(x + i, y, 1.15f, col);
        }
        break;
    case 7:
        L(-7, -3, 6, -3);
        L(6, -3, 3, -6);
        L(6, 3, -7, 3);
        L(-7, 3, -4, 6);
        break;
    case 9:
        L(-4, -4, 4, 4);
        L(-4, 4, 4, -4);
        break;
    case 11:
        L(0, 6, 0, -6);
        L(0, -6, -3, -3);
        L(0, -6, 3, -3);
        break;
    case 12:
        L(0, -6, 0, 6);
        L(0, 6, -3, 3);
        L(0, 6, 3, 3);
        break;
    case 13: // Launch play triangle
        c.poly({{x - 4, y - 5.5f}, {x + 6, y}, {x - 4, y + 5.5f}}, col);
        break;
    case 14: // Minimize dash
        L(-5, 0, 5, 0);
        break;
    case 15: // Import tray arrow
        L(0, -6, 0, 2);
        L(0, 2, -3, -1);
        L(0, 2, 3, -1);
        L(-6, 3, -6, 6);
        L(-6, 6, 6, 6);
        L(6, 6, 6, 3);
        break;
    }
}

inline void regionTagColors(int region, Color &bg, Color &border, Color &txt) {
    switch (region) {
    case 0: // 国服 CN
        bg = 0x2a2f3a;
        border = 0x4b5568;
        txt = 0xdde3ee;
        break;
    case 1: // 亚洲 AS
        bg = 0x14333d;
        border = 0x246b7d;
        txt = 0x8be9ff;
        break;
    case 2: // 美洲 US
        bg = 0x162d47;
        border = 0x2863a3;
        txt = 0x8cc8ff;
        break;
    default: // 欧洲 EU
        bg = 0x262147;
        border = 0x5549a6;
        txt = 0xc6baff;
        break;
    }
}

struct Draw {
    Canvas &c;
    const Model &m;
    bool tab, onLeft;
    int hover;
    std::vector<Hot> hits;

    void hotspot(int id, int x, int y, int w, int h) {
        if (id) {
            hits.push_back({{x, y, w, h}, id});
        }
    }

    void small(int id, int glyph, int x, int y, Color col = muted) {
        hotspot(id, x - 13, y - 13, 26, 26);
        if (id && hover == id) {
            c.box((float)(x - 12), (float)(y - 12), 24, 24, 3, 0x393f48);
        }
        icon(c, glyph, (float)x, (float)y, id && hover == id ? fg : col);
    }

    void button(int id, int x, int y, int w, int h, Str text, bool main = false, int glyph = -1) {
        bool over = id && hover == id;
        Color bg = !id ? 0x272b32 : main ? (over ? 0x158cf5 : 0x0074e0) : (over ? 0x414751 : 0x30353e);
        c.box((float)x, (float)y, (float)w, (float)h, 4, bg);
        Color f = id ? fg : 0x828691;
        if (glyph >= 0) {
            icon(c, glyph, (float)(x + w / 2 - (int)text.size() * 7 - 5), (float)(y + h / 2), f);
        }
        c.text((float)(x + (glyph >= 0 ? 10 : 0)), y + h * .5f, (float)w, text, 13.f, f, true, 1);
        hotspot(id, x, y, w, h);
    }

    void addTabs(int activeTab) { // 0 = Save, 1 = NewLogin, 2 = Import
        c.box(10, 10, 224, 28, 4, dark, 0x2f343e);
        static const wchar_t *labels[3] = {L"保存当前", L"登录新号", L"导入数据"};
        static const int ids[3] = {TabSave, TabNewLogin, TabImport};
        for (int k = 0; k < 3; ++k) {
            int x = 12 + k * 74;
            bool cur = k == activeTab;
            int id = cur ? 0 : ids[k];
            Color bg = cur ? 0x19395c : (id && hover == id ? 0x2a2f38 : dark);
            c.box((float)x, 12, 72, 24, 3, bg, cur ? 0x158dfa : 0);
            c.text((float)x, 24, 72, labels[k], 11.5f, cur ? fg : sub, cur, 1);
            hotspot(id, x, 12, 72, 24);
        }
        small(Back, 9, 260, 24);
        c.line(1, 48, PANEL_W - 1, 48, 0x363a42, 1);
    }

    void launcher(bool launching) {
        c.box(.5f, .5f, LAUNCHER_W - 1.f, LAUNCHER_H - 1.f, 8, panel, 0x454d5a);
        // Subtle glowing Battle.net accent bar along top edge
        c.box(16, 1, LAUNCHER_W - 32.f, 2.5f, 1, blue, 0, 0x49c3ff);
        // Header row (draggable area)
        c.circle(20, 21, 5.f, launching ? 0xf5a623 : blue);
        c.text(32, 21, 134, L"星渡 · 战网", 13.f, fg, true);
        small(HideFloat, 14, LAUNCHER_W - 20, 21, muted);

        // Primary launch button
        Str btnText = m.busy ? L"正在切换…" : (launching ? L"正在启动战网…" : L"打开战网");
        int btnId = (m.busy || launching) ? 0 : LaunchBNet;
        button(btnId, 14, 38, LAUNCHER_W - 28, 38, btnText, true, btnId ? 13 : -1);

        // Footer hint showing active account or count
        Str foot = m.status;
        if (foot.empty()) {
            if (launching) {
                foot = L"等待战网窗口出现并自动吸附…";
            } else if (m.active >= 0 && m.active < (int)m.accounts.size()) {
                foot = L"上次：" + m.accounts[m.active].label + L" (" +
                       regions[m.active < (int)m.accounts.size() ? m.accounts[m.active].region : 0] + L")";
            } else if (!m.accounts.empty()) {
                foot = L"已存 " + std::to_wstring(m.accounts.size()) + L" 个账号 · 拖动可移动";
            } else {
                foot = L"启动后自动吸附至战网侧边";
            }
        }
        c.text(14, 91, LAUNCHER_W - 28.f, foot, 11.f, m.status.empty() ? muted : 0x8acfff, false, 1);
    }

    // Smooth morph frame rendered during the glide animation between floating launcher & docked panel.
    void morphing(float logW, float logH, float progress, bool toDocked) {
        c.box(.5f, .5f, logW - 1.f, logH - 1.f, 6, panel, 0x4b93d6);
        // Subtle glowing magnetic edge facing the Battle.net client
        if (toDocked) {
            float edgeX = onLeft ? (logW - 3.5f) : 1.f;
            c.box(edgeX, 14.f, 2.5f, max(12.f, logH - 28.f), 1, blue, 0, 0x6cd0ff, true);
        } else {
            c.box(16.f, 1.f, max(16.f, logW - 32.f), 2.5f, 1, blue, 0, 0x49c3ff);
        }
        if (toDocked && progress >= 0.48f && logW >= 220.f && logH >= 280.f) {
            // Reveal full docked UI cleanly as the panel completes expanding
            root();
            hits.clear();
            return;
        }
        if (!toDocked && progress >= 0.55f && logW <= 230.f && logH <= 145.f) {
            launcher(false);
            hits.clear();
            return;
        }
        float cx = logW * .5f, cy = logH * .5f;
        icon(c, 1, cx, cy - 12.f, blue);
        c.text(8, cy + 16.f, max(40.f, logW - 16.f), toDocked ? L"正在吸附至战网…" : L"星渡 · 战网", 13.f, fg,
               true, 1);
    }

    void guide() {
        c.box(.5f, .5f, GUIDE_W - 1.f, GUIDE_H - 1.f, 8, panel, 0x454d5a);
        c.box(24, 1, GUIDE_W - 48.f, 2.5f, 1, blue, 0, 0x49c3ff);

        // Header
        c.circle(36, 33, 15.f, 0x158cf5, 0x0a3970);
        icon(c, 7, 36, 33, fg);
        c.text(60, 24, 170, L"星渡 · 战网账号侧栏", 16.f, fg, true);
        c.box(224, 15, 42, 18, 4, 0x19395c, 0x2278d4);
        c.text(224, 24, 42, L"0.5.2", 11.f, 0x8cc8ff, true, 1);
        c.text(60, 44, 320, L"欢迎使用！以下 4 步帮你快速上手全部功能", 12.f, muted);
        small(GuideClose, 9, GUIDE_W - 28, 28);
        c.line(1, 64, GUIDE_W - 1, 64, 0x363a42, 1);

        struct StepCard {
            Color cTop, cBot, iconCol;
            int glyph; // -1 = globe
            const wchar_t *title;
            const wchar_t *line1;
            const wchar_t *line2;
        };
        static const StepCard cards[4] = {
            {0x16538f, 0x0d2647, 0x7fd4ff, 13, L"桌面小浮框 · 启动战网自动吸附",
             L"战网未打开时展示「打开战网」小浮框，按住空白处可自由拖动。",
             L"战网打开后以动画自动吸附至侧边，且切到其他窗口时保持显示。"},
            {0x146949, 0x0e2f24, 0x7bf0b8, 4, L"保存当前登录态 · 认证加密保护",
             L"先在战网登录你的账号，点侧栏「保存当前号」或右上角「＋」。",
             L"自动退出并保存配置与缓存快照（认证值经 DPAPI 加密保护）。"},
            {0x136878, 0x0c2c36, 0x8be9ff, 7, L"双击一键切换 · 免密跨区切号",
             L"双击列表账号或点「一键切换」，自动备份当前号并关闭全部战网进程。",
             L"自动恢复目标号完整登录态与区服配置并重启，无需手动退出托盘。"},
            {0x4d388f, 0x221947, 0xc9b8ff, -1, L"直接导入战网账号 · 托盘快捷管理",
             L"点「＋」可直接导入当前战网已登录账号，或切四区登录新号。",
             L"右键系统托盘可快速切号、开关浮框、检查更新或设置开机自启。"}};

        for (int i = 0; i < 4; ++i) {
            int y = 78 + i * 76;
            c.box(20, (float)y, GUIDE_W - 40.f, 66, 6, 0x232730, 0x333945);
            c.circle(50, (float)(y + 33), 16.f, cards[i].cTop, cards[i].cBot);
            if (cards[i].glyph < 0) {
                globe(c, 50, (float)(y + 33), cards[i].iconCol);
            } else {
                icon(c, cards[i].glyph, 50, (float)(y + 33), cards[i].iconCol);
            }
            c.text(78, (float)(y + 19), GUIDE_W - 110.f, cards[i].title, 13.5f, fg, true);
            c.text(78, (float)(y + 38), GUIDE_W - 110.f, cards[i].line1, 11.5f, sub);
            c.text(78, (float)(y + 53), GUIDE_W - 110.f, cards[i].line2, 11.5f, muted);
        }

        // Footer
        c.line(1, 384, GUIDE_W - 1, 384, 0x363a42, 1);
        c.text(20, 415, 290, L"提示：可随时右键托盘「使用说明」再次查看", 11.5f, muted);
        button(GuideOk, GUIDE_W - 144, 396, 124, 38, L"开始使用", true);
    }

    void root() {
        int w = tab ? TAB_W : PANEL_W, h = tab ? TAB_H : PANEL_H;
        c.box(.5f, .5f, (float)(w - 1), (float)(h - 1), 5, tab && hover == Toggle ? 0x313843 : panel,
              0x3d424c);
        if (tab) {
            icon(c, 1, 17, 19, blue);
            c.text(0, 43, (float)w, L"账", 12, fg, true, 1);
            c.text(0, 60, (float)w, L"号", 12, fg, true, 1);
            icon(c, onLeft ? 2 : 3, 17, 76, muted);
            hotspot(Toggle, 0, 0, w, h);
            return;
        }
        if (m.page == Page::Edit) {
            editor();
            return;
        }
        if (m.page == Page::NewLogin) {
            newLogin();
            return;
        }
        if (m.page == Page::Import) {
            importView();
            return;
        }
        icon(c, 1, 23, 24, sub);
        c.text(42, 24, 92, L"我的账号", 15, fg, true);
        c.text(111, 24, 52, L"(" + std::to_wstring(m.accounts.size()) + L")", 13, muted);
        if (m.page == Page::List && !m.busy && !m.locked) {
            small(Add, 4, 226, 24, sub);
        }
        small(Toggle, onLeft ? 3 : 2, 260, 24);
        c.line(1, 48, PANEL_W - 1, 48, 0x363a42, 1);

        if (m.page == Page::Remove) {
            removeView();
            return;
        }
        if (m.locked || m.accounts.empty()) {
            empty();
            return;
        }
        list();
    }

    void list() {
        // Region filter pills
        static const wchar_t *filterLabels[] = {L"全部", L"国服", L"亚洲", L"美洲", L"欧洲"};
        for (int k = 0; k < 5; ++k) {
            int fVal = k - 1;
            int x = 10 + k * 53;
            bool cur = m.filter == fVal;
            int id = m.busy ? 0 : (Filter + k);
            Color bg = cur ? 0x19395c : (id && hover == id ? 0x323742 : 0x242830);
            c.box((float)x, 56, 50, 24, 4, bg, cur ? 0x158dfa : 0);
            c.text((float)x, 68, 50, filterLabels[k], 11.5f, cur ? fg : muted, cur, 1);
            hotspot(id, x, 56, 50, 24);
        }

        auto vis = m.filtered();
        int count = (int)vis.size();
        if (count == 0) {
            c.text(16, 174, 252, L"该区服暂无已保存账号", 14, sub, true, 1);
            c.text(16, 198, 252, L"可点击下方登录新号，或切回全部查看", 12, muted, false, 1);
            button(!m.busy ? Filter : 0, 62, 224, 160, 36, L"显示全部账号");
        } else {
            for (int j = 0; j < VISIBLE_ROWS && m.first + j < count; ++j) {
                int i = vis[m.first + j];
                int y = 88 + j * 60;
                const auto &p = m.accounts[i];
                bool sel = i == m.selected;
                bool over = hover == Row + j || hover == More + j;
                if (sel || over) {
                    c.box(8, (float)y, 268, 54, 4, sel ? (over ? 0x244569 : 0x1b3856) : 0x292e36);
                }
                if (sel) {
                    c.box(8, (float)y, 3, 54, 1, blue);
                }
                avatar(c, 38, (float)(y + 27), p.art, 17);
                if (m.snapped[i] || m.active == i) {
                    c.circle(50, (float)(y + 39), 5.5f, sel ? 0x1b3856 : panel);
                    Color dot = m.active == i ? (m.snapped[i] ? 0x66d542 : 0xf5a623) : 0x29a8ff;
                    c.circle(50, (float)(y + 39), 3.6f, dot);
                }
                c.text(64, (float)(y + 18), 124, p.label, 13.5f, sel ? 0x68c4ff : fg, true);
                Color tb = 0, te = 0, tt = 0;
                regionTagColors(p.region, tb, te, tt);
                c.box(192, (float)(y + 9), 40, 18, 3, tb, te);
                c.text(192, (float)(y + 18), 40, regions[p.region], 10.5f, tt, false, 1);

                Str subText = p.login.empty() ? (m.active == i && m.snapped[i] ? L"当前活跃 · 已保存登录态"
                                                 : m.snapped[i]                ? L"已保存登录态"
                                                                               : L"未保存登录态")
                                              : mask(p.login);
                c.text(64, (float)(y + 38), 168, subText, 11.5f, muted);
                if (!m.busy) {
                    hotspot(Row + j, 8, y, 232, 54);
                    small(More + j, 6, 256, y + 27);
                }
            }
        }

        c.line(1, 330, PANEL_W - 1, 330, edge, 1);
        Str msg = m.status;
        if (msg.empty()) {
            if (!m.has()) {
                msg = L"点击「登录新号」或切换筛选查看";
            } else if (m.selectedActive() && m.selectedSnapped()) {
                msg = L"当前已登录此账号";
            } else if (m.selectedSnapped()) {
                msg = L"已保存登录态 · 双击即可一键切换";
            } else {
                msg = L"未采集登录态 · 登录后点保存当前态";
            }
        }
        bool showPager = count > VISIBLE_ROWS && m.status.empty() && !m.busy;
        if (showPager) {
            small(m.first ? Prev : 0, 11, 230, 349, m.first ? sub : edge);
            small(m.first < m.lastFor(count) ? Next : 0, 12, 260, 349,
                  m.first < m.lastFor(count) ? sub : edge);
        }
        c.text(14, 349, showPager ? 200.f : 256.f, msg, 12, m.status.empty() ? muted : 0x8acfff);

        // Context-aware bottom buttons: eliminates accidental snapshot overwrite on other accounts!
        if (!m.has()) {
            button(!m.busy ? OpenNewLogin : 0, 12, 366, 260, 42,
                   m.busy ? L"正在处理…" : L"登录新号 / 切区登录", true);
        } else if (m.selectedActive() && m.selectedSnapped()) {
            button(!m.busy ? Capture : 0, 12, 366, 152, 42, m.busy ? L"正在处理…" : L"更新登录态", true);
            button(!m.busy ? OpenNewLogin : 0, 172, 366, 100, 42, L"登录新号");
        } else if (m.selectedSnapped()) {
            button(!m.busy ? Switch : 0, 12, 366, 152, 42, m.busy ? L"正在切换…" : L"一键切换", true,
                   m.busy ? -1 : 7);
            button(!m.busy ? OpenNewLogin : 0, 172, 366, 100, 42, L"登录新号");
        } else {
            button(!m.busy ? Capture : 0, 12, 366, 152, 42, m.busy ? L"正在处理…" : L"保存当前态", true);
            button(!m.busy ? Switch : 0, 172, 366, 100, 42, L"去登录");
        }
    }

    void empty() {
        icon(c, 1, 142, 134, blue);
        c.text(14, 172, 256, m.locked ? L"无法读取账号文件" : L"保存第一个战网账号", 16, fg, true, 1);
        c.text(12, 204, 260, m.locked ? L"文件未覆盖，请检查本地配置" : L"先在战网登录，再点右下角保存当前号",
               12, sub, false, 1);
        if (!m.locked) {
            c.text(12, 228, 260, L"保存后即可自动重启并跨区免密切换", 12, muted, false, 1);
        }
        c.text(14, 344, 256, m.status, 12, 0x81c8ff, false, 1);
        button(m.locked || m.busy ? 0 : OpenNewLogin, 12, 366, 100, 42, L"登录新号");
        button(m.locked || m.busy ? 0 : Add, 120, 366, 152, 42, L"保存当前号", true, 4);
    }

    void editor() {
        if (m.editing < 0) {
            addTabs(0);
        } else {
            c.text(16, 24, 204, L"编辑账号", 15, fg, true);
            small(Back, 9, 260, 24);
            c.line(1, 48, PANEL_W - 1, 48, 0x363a42, 1);
        }
        c.text(17, 62, 252, L"备注名", 12, sub);
        c.box(16, 76, 252, 36, 3, dark, edge);
        c.text(17, 130, 252, L"账号 / 战网ID（选填）", 12, sub);
        c.box(16, 144, 252, 36, 3, dark, edge);
        c.text(17, 198, 252, L"所属地区", 12, sub);
        for (int i = 0; i < 4; i++) {
            int x = 16 + 64 * i;
            bool cur = i == m.defaultRegion;
            c.box((float)x, 212, 60, 32, 3, cur ? 0x19395c : (hover == EditRegion + i ? 0x363b46 : 0x292d34),
                  cur ? 0x158dfa : edge);
            c.text((float)x, 228, 60, regions[i], 12.5f, cur ? fg : sub, cur, 1);
            hotspot(EditRegion + i, x, 212, 60, 32);
        }
        if (m.warning.empty()) {
            c.text(17, 276, 56, L"头像", 12, sub);
            for (int i = 0; i < 5; i++) {
                int x = 84 + i * 42;
                avatar(c, (float)x, 276, i, 12);
                if (i == m.art) {
                    c.ring((float)x, 276, 15, blue);
                }
                hotspot(Art + i, x - 18, 258, 36, 36);
            }
        } else {
            c.text(16, 276, 252, m.warning, 12, 0xffb990);
        }
        if (m.editing >= 0) {
            button(CaptureEditing, 16, 314, 252, 36, L"用当前战网更新此号登录态");
            button(Delete, 16, 364, 78, 42, L"删除");
            button(Save, 102, 364, 166, 42, L"保存修改", true);
        } else {
            c.text(16, 330, 252, L"将重启战网保存快照（认证经 DPAPI 加密）", 11.5f, muted, false, 1);
            button(Save, 16, 364, 252, 42, L"保存并采集登录态", true);
        }
    }

    void newLogin() {
        addTabs(1);
        c.text(16, 68, 252, L"选择目标区服，打开全新登录页：", 12.5f, sub);
        for (int i = 0; i < 4; ++i) {
            int y = 90 + i * 54;
            bool cur = m.newLoginRegion == i;
            int id = m.busy ? 0 : (NewRegion + i);
            c.box(16, (float)y, 252, 46, 4,
                  cur ? (hover == id ? 0x224466 : 0x193652) : (hover == id ? 0x2c323c : 0x242830),
                  cur ? 0x158dfa : 0x343943);
            globe(c, 40, (float)(y + 23), cur ? 0x49b9ff : muted);
            c.text(62, (float)(y + 16), 120, regions[i], 13.5f, cur ? fg : sub, cur);
            c.text(62, (float)(y + 33), 130, regionSubs[i], 11.f, muted);
            c.text(200, (float)(y + 23), 30, codes[i], 11.5f, cur ? 0x79caff : muted, false, 1);
            if (cur) {
                icon(c, 5, 248, (float)(y + 23), 0x43b9ff);
            }
            hotspot(id, 16, y, 252, 46);
        }
        c.text(16, 330, 252, L"当前已保存账号会自动备份，不会丢失", 11.5f, muted, false, 1);
        button(!m.busy ? DoNewLogin : 0, 16, 364, 252, 42, L"清空状态并打开登录页", true);
    }

    void importView() {
        addTabs(2);
        icon(c, 15, 142, 86, blue);
        c.text(14, 116, 256, L"直接导入战网客户端账号", 14.5f, fg, true, 1);
        c.text(16, 140, 252, L"读取当前战网登录态与已记住的历史账号", 11.5f, sub, false, 1);
        c.text(16, 158, 252, L"认证注册表经 DPAPI 加密，配置为本地私有", 11.5f, muted, false, 1);

        c.box(16, 182, 252, 68, 5, 0x232730, 0x333945);
        c.text(26, 200, 232, L"导入说明", 12.f, fg, true);
        c.text(26, 219, 232, L"• 当前已登录账号：自动识别区服并免密采集", 11.f, sub);
        c.text(26, 236, 232, L"• 历史记住账号：预填列表，点去登录即可补采", 11.f, muted);

        c.text(16, 274, 252, m.status.empty() ? L"采集当前号时会自动重启一次战网客户端" : m.status, 11.5f,
               m.status.empty() ? muted : 0x8acfff, false, 1);

        button(!m.busy ? ImportAuto : 0, 16, 304, 252, 44, m.busy ? L"正在导入…" : L"一键导入战网已登录账号",
               true, m.busy ? -1 : 15);
        button(!m.busy ? ImportFolder : 0, 16, 358, 252, 42, L"手动选择本地备份文件夹…");
    }

    void removeView() {
        c.text(16, 114, 252, L"删除本机账号记录？", 16, fg, true, 1);
        Str name = (m.editing >= 0 && m.editing < (int)m.accounts.size()) ? m.accounts[m.editing].label : L"";
        c.text(16, 152, 252, name, 15, blue, true, 1);
        c.text(16, 190, 252, L"将同时清除该账号的本地登录态快照。", 12, sub, false, 1);
        c.text(14, 232, 256, m.warning, 12, 0xffb990, false, 1);
        button(YesDelete, 16, 304, 252, 42, L"确认删除", true);
        button(Back, 16, 360, 252, 42, L"取消");
    }
};
} // namespace star
