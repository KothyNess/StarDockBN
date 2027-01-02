// Native model/geometry, filter, JSON/config rewriting and hit-map tests.
#include "view.hpp"
#include "preferences.hpp"
#include <cstdlib>
#include <iostream>

#define CHECK(expr)                                                                                          \
    do {                                                                                                     \
        if (!(expr)) {                                                                                       \
            std::cerr << "CHECK FAILED at line " << __LINE__ << ": " #expr "\n";                             \
            std::exit(1);                                                                                    \
        }                                                                                                    \
    } while (0)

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
    CHECK(decide(Focus::Other, true, 0) == Visibility::Hide);
    CHECK(decide(Focus::Dock, true, 0) == Visibility::Keep);
    CHECK(decide(Focus::Dock, false, 1) == Visibility::Hide);
    CHECK(decide(Focus::Client, false, 0) == Visibility::Attach);
    CHECK(decide(Focus::Transient, true, 549) == Visibility::Keep);
    CHECK(decide(Focus::Transient, true, 550) == Visibility::Hide);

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
    CHECK(inferRegionFromConfig(realCfg) == 0);
    std::string toAsia;
    CHECK(buildCrossRegionLoginConfig(realCfg, 1, toAsia));
    CHECK(inferRegionFromConfig(toAsia) == 1);
    Json parsedAsia;
    CHECK(Json::parse(toAsia, parsedAsia));
    CHECK(parsedAsia.find("Client")->find("AutoLogin") == nullptr);
    CHECK(parsedAsia.find("Games")->find("hs_beta") != nullptr);
    CHECK(parsedAsia.find("5a61123b37cafce1")->find("Services")->find("LastLoginRegion")->sval == "KR");

    // 2a. Battle.net native saved account extraction, label suggestion & login prefill
    auto savedAccs = extractBattleNetSavedAccounts(realCfg);
    CHECK(savedAccs.size() == 2 && savedAccs[0] == "foo@example.com" && savedAccs[1] == "bar@example.com");
    CHECK(suggestLabelFromLogin(L"alice@qq.com", 0) == L"alice");
    CHECK(suggestLabelFromLogin(L"13800138000", 0) == L"138****8000");
    CHECK(suggestLabelFromLogin(L"", 1) == L"战网账号·亚洲");
    std::string prefilled;
    CHECK(buildCrossRegionLoginConfig(realCfg, 2, prefilled, "alt@example.org"));
    Json parsedPrefill;
    CHECK(Json::parse(prefilled, parsedPrefill));
    CHECK(parsedPrefill.find("Client")->find("SavedAccountNames")->sval == "alt@example.org");
    CHECK(parsedPrefill.find("Client")->find("RememberAccountName")->bval == true);
    CHECK(inferRegionFromConfig(prefilled) == 2);

    // 2a-sec. Malformed config must fail instead of wiping Games; CSV commas stripped; phone masking
    std::string badOut;
    CHECK(!buildCrossRegionLoginConfig("{broken json", 1, badOut));
    std::string csvOut;
    CHECK(buildCrossRegionLoginConfig(realCfg, 0, csvOut, "a@x.com,b@x.com"));
    Json csvParsed;
    CHECK(Json::parse(csvOut, csvParsed));
    CHECK(csvParsed.find("Client")->find("SavedAccountNames")->sval.find(',') == std::string::npos);
    CHECK(suggestLabelFromLogin(L"+86-138-0013-8000", 0) == L"861****8000");
    CHECK(suggestLabelFromLogin(L"1234567", 0) == L"12***67");
    CHECK(suggestLabelFromLogin(L"123456", 0) == L"12***56");
    CHECK(!validLogin(L"a@x.com,b@x.com"));

    // 2a-json. JSON DoS / UTF-8 / surrogate regression checks (M-08, L-11)
    {
        Json tmp;
        CHECK(!Json::parse("\"\\uDC00\"", tmp));          // lone low surrogate
        CHECK(!Json::parse("\"\xC0\xAF\"", tmp));         // overlong UTF-8
        CHECK(!Json::parse("\"\xED\xA0\x80\"", tmp));     // UTF-8 encoded surrogate
        CHECK(!Json::parse("\"\xF4\x90\x80\x80\"", tmp)); // > U+10FFFF
        std::string manyKeys = "{";
        for (int i = 0; i < 4097; ++i) {
            if (i) {
                manyKeys += ",";
            }
            manyKeys += "\"k" + std::to_string(i) + "\":1";
        }
        manyKeys += "}";
        CHECK(!Json::parse(manyKeys, tmp));
        std::string deep(70, '[');
        deep.append(70, ']');
        CHECK(!Json::parse(deep, tmp));
    }

    // 2a-sec2. Verified Battle.net process path, import segment, and registry key checks (H-03, M-01, M-02)
    CHECK(isVerifiedBattleNetClientPath(L"C:\\Program Files (x86)\\Battle.net\\Battle.net.exe"));
    CHECK(isVerifiedBattleNetClientPath(L"D:\\Games\\Battle.net\\Battle.net Launcher.exe"));
    CHECK(!isVerifiedBattleNetClientPath(L"C:\\Temp\\battle.net-evil.exe"));
    CHECK(!isVerifiedBattleNetClientPath(L"C:\\Temp\\Battle.net.exe"));
    CHECK(isVerifiedBattleNetAgentPath(L"C:\\ProgramData\\Battle.net\\Agent\\Agent.8901\\Agent.exe"));
    CHECK(!isVerifiedBattleNetAgentPath(L"C:\\Windows\\Temp\\Agent.exe"));
    CHECK(!isVerifiedBattleNetAgentPath(L"C:\\Program Files\\OtherApp\\Agent.exe"));
    CHECK(isSafeSinglePathSegment(L"acc_1234"));
    CHECK(!isSafeSinglePathSegment(L".."));
    CHECK(!isSafeSinglePathSegment(L"..\\outside"));
    CHECK(!isSafeSinglePathSegment(L"a/b"));
    CHECK(!isSafeSinglePathSegment(L"bad."));
    CHECK(isAllowedBattleNetRegKey(L"Software\\Blizzard Entertainment\\Battle.net\\UnifiedAuth"));
    CHECK(!isAllowedBattleNetRegKey(L"Software\\Microsoft\\Windows\\CurrentVersion\\Run"));
    CHECK(!isAllowedBattleNetRegKey(L"Software\\Blizzard Entertainment\\Battle.net\\..\\Run"));
    CHECK(!isAllowedBattleNetRegKey(L"Software\\Blizzard Entertainment\\Battle.net2\\Foo"));

    // 2b. Autostart command-line & path normalization checks
    CHECK(samePath(extractCommandExe(L"\"C:\\Users\\Demo\\StarDockBN.exe\" --autostart"),
                   L"c:/Users/Demo/StarDockBN.exe"));
    CHECK(samePath(extractCommandExe(L"C:\\Program Files\\Star Dock\\StarDockBN.exe --autostart"),
                   L"C:\\Program Files\\Star Dock\\StarDockBN.exe"));
    CHECK(hasAutostartArg(L"--autostart"));
    CHECK(hasAutostartArg(L"\"C:\\Path\\StarDockBN.exe\" --AutoStart"));
    CHECK(!hasAutostartArg(L"\"C:\\Path\\StarDockBN.exe\" --other"));
    CHECK(!hasAutostartArg(L""));

    // 2c. Semantic version & GitHub update URL checks (L-11)
    CHECK(isNewerVersion("0.5.1", "v0.5.2"));
    CHECK(isNewerVersion("0.5.1", "v0.6.0"));
    CHECK(isNewerVersion("0.5.1", "1.0.0"));
    CHECK(!isNewerVersion("0.5.1", "v0.5.1"));
    CHECK(!isNewerVersion("0.5.1", "v0.5.0"));
    CHECK(!isNewerVersion("0.5.1", "v0.5.1.9")); // 4-part rejected
    CHECK(!isNewerVersion("0.5.1", "invalid"));
    CHECK(isSafeReleaseUrl("https://github.com/KothyNess/StarDockBN/releases/tag/v0.5.2",
                           "https://github.com/KothyNess/StarDockBN/"));
    CHECK(!isSafeReleaseUrl("https://github.com/KothyNess/StarDockBN/../other",
                            "https://github.com/KothyNess/StarDockBN/"));
    CHECK(!isSafeReleaseUrl("https://evil.example/v0.5.2", "https://github.com/KothyNess/StarDockBN/"));
    CHECK(sanitizeReleaseTag("v0.5.2\r\n<script>") == "v0.5.2script");

    // 2d. Action enum IDs must be strictly disjoint (regression check for Filter vs HideFloat collision)
    CHECK(HideFloat != Filter && GuideOk != Filter + 1 && GuideClose != Filter + 2);
    CHECK(Filter + 5 <= Row && Row + VISIBLE_ROWS <= More && More + VISIBLE_ROWS <= EditRegion);
    CHECK(EditRegion + 4 <= Art && Art + 5 <= NewRegion);

    // 2e. Duplicate case-insensitive IDs must be rejected by decode (H-02, L-09)
    Model dupTest;
    CHECK(!decode(L"StarDock/2\nimp_work\tA\t\t0\t0\nimp_WORK\tB\t\t0\t1\n", dupTest));

    // 2f. High-DPI compact workspace placement check (L-08)
    auto pSmallDpi = placeSingle({100, 50, 420, 450}, {0, 0, 800, 500}, 1.5f, false, false);
    CHECK(!pSmallDpi.tab);

    // 3. Profile model, filtering, v1/v2 serialization
    Model legacy;
    CHECK(decode(L"StarDock/1\n大号\tdemo@example.com\t0\t1\n小号\talt@example.org\t2\t3\n", legacy));
    CHECK(legacy.accounts.size() == 2 && validId(legacy.accounts[0].id));

    Model m;
    for (int i = 0; i < 10; ++i) {
        m.accounts.push_back({L"acc_" + std::to_wstring(i), L"账号" + std::to_wstring(i),
                              i % 2 ? L"" : L"Player#1234", i % 4, i % 5});
    }
    m.activeId = L"acc_4";
    m.syncActiveIndex();
    CHECK(m.active == 4);
    m.setFilter(0); // regions 0: indices 0, 4, 8
    CHECK(m.filtered().size() == 3 && m.selected == 0);
    m.setFilter(-1);
    CHECK(m.filtered().size() == 10);

    Str wire;
    Model fresh;
    CHECK(encode(m.accounts, m.activeId, wire) && decode(wire, fresh));
    CHECK(fresh.accounts.size() == 10 && fresh.activeId == L"acc_4" && fresh.active == 4);

    // 4. Smart single-sidebar placement (prefers right -> falls back to left -> folds when maximized)
    Rect work{0, 0, 1920, 1040};
    Rect centered{740, 176, 1180, 864};
    auto pRight = placeSingle(centered, work, 1.f, false, false);
    CHECK(!pRight.tab && !pRight.onLeft && pRight.x == centered.r + 10);

    Rect nearRight{1450, 176, 1900, 864};
    auto pLeft = placeSingle(nearRight, work, 1.f, false, false);
    CHECK(!pLeft.tab && pLeft.onLeft && pLeft.x + pLeft.w == nearRight.l - 10);

    auto pMax = placeSingle(work, work, 1.f, false, false);
    CHECK(pMax.tab);
    auto pMaxExp = placeSingle(work, work, 1.f, false, true);
    CHECK(!pMaxExp.tab);

    // 4b. Floating launcher placement & easing curve
    auto pFloat = placeLauncher(work, 1.f, false, 0, 0);
    CHECK(pFloat.w == LAUNCHER_W && pFloat.h == LAUNCHER_H && pFloat.x + pFloat.w <= work.r &&
           pFloat.y + pFloat.h <= work.b);
    auto pFloatDragged = placeLauncher(work, 1.f, true, 120, 240);
    CHECK(pFloatDragged.x == 120 && pFloatDragged.y == 240);
    CHECK(easeOutCubic(0.f) == 0.f && easeOutCubic(1.f) == 1.f && easeOutCubic(0.5f) > 0.8f);

    // 5. Non-overlapping hit-map checks across all pages, launcher & morphing states
    NullCanvas c;
    for (bool launchingState : {false, true}) {
        Draw dl{c, m, false, false, 0, {}};
        dl.launcher(launchingState);
        for (auto &h : dl.hits) {
            CHECK(h.id > 0);
            auto b = h.b;
            CHECK(b.x >= 0 && b.y >= 0 && b.x + b.w <= LAUNCHER_W && b.y + b.h <= LAUNCHER_H);
            for (auto &k : dl.hits) {
                if (&k != &h) {
                    auto z = k.b;
                    CHECK(z.x + z.w <= b.x || b.x + b.w <= z.x || z.y + z.h <= b.y || b.y + b.h <= z.y);
                }
            }
        }
    }
    for (float prog : {0.f, 0.3f, 0.6f, 1.f}) {
        Draw dm{c, m, false, false, 0, {}};
        dm.morphing(240.f, 300.f, prog, true);
        CHECK(dm.hits.empty());
    }
    {
        Draw dg{c, m, false, false, 0, {}};
        dg.guide();
        CHECK(dg.hits.size() == 2);
        for (auto &h : dg.hits) {
            CHECK(h.id == GuideOk || h.id == GuideClose);
            auto b = h.b;
            CHECK(b.x >= 0 && b.y >= 0 && b.x + b.w <= GUIDE_W && b.y + b.h <= GUIDE_H);
            for (auto &k : dg.hits) {
                if (&k != &h) {
                    auto z = k.b;
                    CHECK(z.x + z.w <= b.x || b.x + b.w <= z.x || z.y + z.h <= b.y || b.y + b.h <= z.y);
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
                                CHECK(h.id > 0);
                                auto b = h.b;
                                CHECK(b.x >= 0 && b.y >= 0 && b.x + b.w <= (tab ? TAB_W : PANEL_W) &&
                                       b.y + b.h <= (tab ? TAB_H : PANEL_H));
                                for (auto &k : d.hits) {
                                    if (&k != &h) {
                                        auto z = k.b;
                                        CHECK(z.x + z.w <= b.x || b.x + b.w <= z.x || z.y + z.h <= b.y ||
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
