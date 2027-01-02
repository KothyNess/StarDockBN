// Native model/geometry, filter, JSON/config rewriting and hit-map tests.
#include "view.hpp"
#include "preferences.hpp"
#include <cassert>
#include <iostream>

using namespace star;

struct NullCanvas : Canvas {
    void box(float, float, float, float, float, Color, Color, Color, bool) override {}
    void line(float, float, float, float, Color, float) override {}
    void circle(float, float, float, Color, Color) override {}
    void ring(float, float, float, Color, float) override {}
    void poly(std::initializer_list<P>, Color) override {}
    void clip(float, float, float) override {}
    void unclip() override {}
    void text(float, float, float, const Str &, float, Color, bool, int) override {}
};

int main() {
    // 1. Focus/visibility state machine
    assert(decide(Focus::Other, true, 0) == Visibility::Hide);
    assert(decide(Focus::Dock, true, 0) == Visibility::Keep);
    assert(decide(Focus::Dock, false, 1) == Visibility::Hide);
    assert(decide(Focus::Client, false, 0) == Visibility::Attach);
    assert(decide(Focus::Transient, true, 549) == Visibility::Keep);
    assert(decide(Focus::Transient, true, 550) == Visibility::Hide);

    // 2. Real Battle.net.config JSON parsing, region inference & cross-region rewrite
    std::string realCfg = R"({
        "Client": {
            "LoginSettings": {
                "AllowedRegions": "CN",
                "AllowedLocales": "zhCN"
            },
            "AutoLogin": true,
            "AutoLoginCN": true,
            "RememberAccountName": true,
            "SavedAccountNames": "foo@example.com,bar@example.com",
            "Version": { "FirstRun": "false" }
        },
        "Services": {
            "LastLoginAddress": "cn.actual.battlenet.com.cn",
            "LastLoginRegion": "CN",
            "LastLoginTassadar": "account.battlenet.com.cn"
        },
        "5a61123b37cafce1": {
            "Client": {
                "Language": "zhCN",
                "LoginSettings": { "AllowedRegions": "", "AllowedLocales": "" }
            },
            "Path": "C:\\Program Files (x86)\\Battle.net",
            "Services": {
                "LastLoginRegion": "CN",
                "LastLoginAddress": "cn.actual.battlenet.com.cn",
                "LastLoginTassadar": "account.battlenet.com.cn"
            }
        },
        "Games": {
            "hs_beta": { "ServerUid": "hs_beta" }
        }
    })";
    assert(inferRegionFromConfig(realCfg) == 0);
    std::string toAsia;
    assert(buildCrossRegionLoginConfig(realCfg, 1, toAsia));
    assert(inferRegionFromConfig(toAsia) == 1);
    Json parsedAsia;
    assert(Json::parse(toAsia, parsedAsia));
    assert(parsedAsia.find("Client")->find("AutoLogin") == nullptr);
    assert(parsedAsia.find("Games")->find("hs_beta") != nullptr);
    assert(parsedAsia.find("5a61123b37cafce1")->find("Services")->find("LastLoginRegion")->sval == "KR");

    // 2b. Autostart command-line & path normalization checks
    assert(samePath(extractCommandExe(L"\"C:\\Users\\Demo\\StarDockBN.exe\" --autostart"),
                    L"c:/Users/Demo/StarDockBN.exe"));
    assert(samePath(extractCommandExe(L"C:\\Program Files\\Star Dock\\StarDockBN.exe --autostart"),
                    L"C:\\Program Files\\Star Dock\\StarDockBN.exe"));
    assert(hasAutostartArg(L"--autostart"));
    assert(hasAutostartArg(L"\"C:\\Path\\StarDockBN.exe\" --AutoStart"));
    assert(!hasAutostartArg(L"\"C:\\Path\\StarDockBN.exe\" --other"));
    assert(!hasAutostartArg(L""));

    // 2c. Semantic version & GitHub update URL checks
    assert(isNewerVersion("0.5.1", "v0.5.2"));
    assert(isNewerVersion("0.5.1", "v0.6.0"));
    assert(isNewerVersion("0.5.1", "1.0.0"));
    assert(!isNewerVersion("0.5.1", "v0.5.1"));
    assert(!isNewerVersion("0.5.1", "v0.5.0"));
    assert(!isNewerVersion("0.5.1", "invalid"));
    assert(isSafeReleaseUrl("https://github.com/KothyNess/StarDockBN/releases/tag/v0.5.2",
                            "https://github.com/KothyNess/StarDockBN/"));
    assert(!isSafeReleaseUrl("https://evil.example/v0.5.2", "https://github.com/KothyNess/StarDockBN/"));

    // 3. Profile model, filtering, v1/v2 serialization
    Model legacy;
    assert(decode(L"StarDock/1\n大号\tdemo@example.com\t0\t1\n小号\talt@example.org\t2\t3\n", legacy));
    assert(legacy.accounts.size() == 2 && validId(legacy.accounts[0].id));

    Model m;
    for (int i = 0; i < 10; ++i) {
        m.accounts.push_back({L"acc_" + std::to_wstring(i), L"账号" + std::to_wstring(i),
                              i % 2 ? L"" : L"Player#1234", i % 4, i % 5});
    }
    m.activeId = L"acc_4";
    m.syncActiveIndex();
    assert(m.active == 4);
    m.setFilter(0); // regions 0: indices 0, 4, 8
    assert(m.filtered().size() == 3 && m.selected == 0);
    m.setFilter(-1);
    assert(m.filtered().size() == 10);

    Str wire;
    Model fresh;
    assert(encode(m.accounts, m.activeId, wire) && decode(wire, fresh));
    assert(fresh.accounts.size() == 10 && fresh.activeId == L"acc_4" && fresh.active == 4);

    // 4. Smart single-sidebar placement (prefers right -> falls back to left -> folds when maximized)
    Rect work{0, 0, 1920, 1040};
    Rect centered{740, 176, 1180, 864};
    auto pRight = placeSingle(centered, work, 1.f, false, false);
    assert(!pRight.tab && !pRight.onLeft && pRight.x == centered.r + 10);

    Rect nearRight{1450, 176, 1900, 864};
    auto pLeft = placeSingle(nearRight, work, 1.f, false, false);
    assert(!pLeft.tab && pLeft.onLeft && pLeft.x + pLeft.w == nearRight.l - 10);

    auto pMax = placeSingle(work, work, 1.f, false, false);
    assert(pMax.tab);
    auto pMaxExp = placeSingle(work, work, 1.f, false, true);
    assert(!pMaxExp.tab);

    // 4b. Floating launcher placement & easing curve
    auto pFloat = placeLauncher(work, 1.f, false, 0, 0);
    assert(pFloat.w == LAUNCHER_W && pFloat.h == LAUNCHER_H && pFloat.x + pFloat.w <= work.r &&
           pFloat.y + pFloat.h <= work.b);
    auto pFloatDragged = placeLauncher(work, 1.f, true, 120, 240);
    assert(pFloatDragged.x == 120 && pFloatDragged.y == 240);
    assert(easeOutCubic(0.f) == 0.f && easeOutCubic(1.f) == 1.f && easeOutCubic(0.5f) > 0.8f);

    // 5. Non-overlapping hit-map checks across all pages, launcher & morphing states
    NullCanvas c;
    for (bool launchingState : {false, true}) {
        Draw dl{c, m, false, false, 0, {}};
        dl.launcher(launchingState);
        for (auto &h : dl.hits) {
            assert(h.id > 0);
            auto b = h.b;
            assert(b.x >= 0 && b.y >= 0 && b.x + b.w <= LAUNCHER_W && b.y + b.h <= LAUNCHER_H);
            for (auto &k : dl.hits) {
                if (&k != &h) {
                    auto z = k.b;
                    assert(z.x + z.w <= b.x || b.x + b.w <= z.x || z.y + z.h <= b.y || b.y + b.h <= z.y);
                }
            }
        }
    }
    for (float prog : {0.f, 0.3f, 0.6f, 1.f}) {
        Draw dm{c, m, false, false, 0, {}};
        dm.morphing(240.f, 300.f, prog, true);
        assert(dm.hits.empty());
    }
    {
        Draw dg{c, m, false, false, 0, {}};
        dg.guide();
        assert(dg.hits.size() == 2);
        for (auto &h : dg.hits) {
            assert(h.id == GuideOk || h.id == GuideClose);
            auto b = h.b;
            assert(b.x >= 0 && b.y >= 0 && b.x + b.w <= GUIDE_W && b.y + b.h <= GUIDE_H);
            for (auto &k : dg.hits) {
                if (&k != &h) {
                    auto z = k.b;
                    assert(z.x + z.w <= b.x || b.x + b.w <= z.x || z.y + z.h <= b.y || b.y + b.h <= z.y);
                }
            }
        }
    }
    int views = 0;
    for (bool emptyAcc : {false, true}) {
        Model vm = emptyAcc ? Model{} : m;
        if (!vm.accounts.empty()) {
            vm.select(0);
            vm.snapped[0] = true;
            vm.active = 0;
            vm.editing = 0;
        }
        for (auto page : {Page::List, Page::Edit, Page::NewLogin, Page::Import, Page::Remove}) {
            if (emptyAcc && page == Page::Remove) {
                continue;
            }
            for (int editIdx : {-1, 0}) {
                if (page != Page::Edit && editIdx == -1) {
                    continue;
                }
                if (emptyAcc && editIdx == 0) {
                    continue;
                }
                vm.editing = editIdx;
                for (int filt : {-1, 0, 3}) {
                    if (page != Page::List && filt != -1) {
                        continue;
                    }
                    vm.filter = filt;
                    for (bool tab : {false, true}) {
                        for (bool busy : {false, true}) {
                            vm.busy = busy;
                            vm.page = page;
                            Draw d{c, vm, tab, false, 0, {}};
                            d.root();
                            ++views;
                            for (auto &h : d.hits) {
                                assert(h.id > 0);
                                auto b = h.b;
                                assert(b.x >= 0 && b.y >= 0 && b.x + b.w <= (tab ? TAB_W : PANEL_W) &&
                                       b.y + b.h <= (tab ? TAB_H : PANEL_H));
                                for (auto &k : d.hits) {
                                    if (&k != &h) {
                                        auto z = k.b;
                                        assert(z.x + z.w <= b.x || b.x + b.w <= z.x || z.y + z.h <= b.y ||
                                               b.y + b.h <= z.y);
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }
    }
    std::cout << "PASS: " << views << " unified-panel hit maps, smart placement, filter and config checks.\n";
    return 0;
}
