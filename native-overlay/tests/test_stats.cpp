// Statistics, session, days, badges and stats.json: no game, no window.
#include <windows.h>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <set>
#include <sstream>

#include "../src/achievements.h"
#include "../src/badges.h"
#include "../src/game_notice.h"
#include "../src/game_stats.h"
#include "../src/play_stats.h"
#include "../src/stats_store.h"
#include "../src/play_board.h"
#include "../src/opened_list.h"

#define CHECK(expr) do { if (!(expr)) { std::fprintf(stderr, "[FAIL] Line %d: %s\n", __LINE__, #expr); std::exit(1); } } while (0)

using namespace lmap;
namespace fs = std::filesystem;

namespace {
std::string slurp(const fs::path& p) {
    std::ifstream f(p, std::ios::binary);
    std::ostringstream s;
    s << f.rdbuf();
    return s.str();
}
void spill(const fs::path& p, const std::string& text) { std::ofstream(p, std::ios::binary) << text; }

GameStats with(StatId id, double v) {
    GameStats g;
    g.set(id, v);
    return g;
}

void texts() {
    StatFormat fr, en;
    en.decimalComma = false;
    en.miles = true;
    CHECK(statText(StatKind::Metres, 999.9, fr) == L"999\x00A0m");
    CHECK(statText(StatKind::Metres, 295.68, fr) == L"295\x00A0m");
    CHECK(statText(StatKind::Metres, 6400, fr) == L"6,4\x00A0km");
    CHECK(statText(StatKind::Metres, 814004, fr) == L"814\x00A0km");
    CHECK(statText(StatKind::Metres, 100, en) == L"328\x00A0" L"ft");
    CHECK(statText(StatKind::Metres, 16093.44, en) == L"10\x00A0mi");
    CHECK(statText(StatKind::Milliseconds, 788776, fr) == L"13\x00A0min");
    CHECK(statText(StatKind::Milliseconds, 24203, fr) == L"24\x00A0s");
    CHECK(statText(StatKind::Milliseconds, 268936886, fr) == L"74\x00A0h\x00A0" L"42");
    CHECK(statText(StatKind::Milliseconds, 3900000, fr) == L"1\x00A0h\x00A0" L"05");
    CHECK(statText(StatKind::Percent, 48.07, fr) == L"48\x00A0%");
    CHECK(statText(StatKind::Percent, 48.51, fr) == L"48,5\x00A0%");
    CHECK(statText(StatKind::Dollars, 1493458, fr) == L"1\x202F" L"493\x202F" L"458\x00A0$");
    CHECK(statText(StatKind::Dollars, 1493458, en) == L"$1,493,458");
    CHECK(statText(StatKind::Count, 4609, fr) == L"4\x202F" L"609");
    CHECK(statText(StatKind::Count, -1, fr) == L"-" && statText(StatKind::Metres, std::nan(""), fr) == L"-");
    std::puts("[PASS] Statistics written in metric and English units, unknown ones as a dash");
}

void table() {
    std::set<std::string> keys, ids;
    for (size_t i = 0; i < kStats; ++i) {
        const auto& line = statLines()[i];
        CHECK(static_cast<size_t>(line.id) == i);
        CHECK(keys.insert(line.textKey).second);
        CHECK(ids.insert(std::string(line.base) + '|' + line.qualifier).second);
    }
    CHECK(checkedStat(false, 5) == -1 && checkedStat(true, -3) == -1 && checkedStat(true, INFINITY) == -1 && checkedStat(true, 0) == 0);
    GameStats g;
    CHECK(!g.any() && g.travelled() == -1);
    for (StatId id : {StatId::Driven, StatId::Walked, StatId::Run, StatId::Swum, StatId::Sailed, StatId::Flown}) g.set(id, 10);
    CHECK(g.travelled() == -1);
    g.set(StatId::Parachuted, 5);
    CHECK(g.any() && g.travelled() == 65);
    std::puts("[PASS] Table of statistics: in order, no name twice, distances added only when all are known");
}

void session() {
    SessionStats s;
    CHECK(s.gained(StatId::Shots) == -1);
    s.update(with(StatId::Shots, 100));
    CHECK(s.gained(StatId::Shots) == 0);
    s.update(with(StatId::Shots, 130));
    CHECK(s.gained(StatId::Shots) == 30);
    s.update(GameStats{});  // no answer: nothing moves
    CHECK(s.gained(StatId::Shots) == 30);
    s.otherSave();
    s.update(with(StatId::Shots, 500));  // another save further on: no leap
    CHECK(s.gained(StatId::Shots) == 30);
    s.update(with(StatId::Shots, 504));
    CHECK(s.gained(StatId::Shots) == 34);
    s.update(with(StatId::Shots, 50));  // went down without a word
    s.update(with(StatId::Shots, 51));
    CHECK(s.gained(StatId::Shots) == 35);
    std::puts("[PASS] Session: gains kept over another save, no leap, a figure gone down starts again");
}

void days() {
    CHECK(dayBefore(20270101, 1) == 20261231 && dayBefore(20280301, 1) == 20280229 && dayBefore(20270230, 1) == 0);
    CHECK(weekday(20270101) == 5);
    DayCounts d;
    d.add(20261228, 41);
    d.add(20270101, 30);
    d.add(20270101, 2);
    CHECK(d.on(20270101) == 32 && d.record() == 41 && d.recordDay() == 20261228);
    d.add(20261220, 3);  // the clock of the PC put back
    CHECK(d.record() == 41 && d.on(20261220) == 3);
    d.add(0, 5);
    d.add(20270101, 0);
    const auto week = d.lastWeek(20270101);
    CHECK(week[6] == 32 && week[2] == 41 && week[0] == 0);
    d.add(20270102, 42);
    CHECK(d.record() == 42 && d.recordDay() == 20270102);
    DayCounts r;
    r.restore({{20270101, 50}}, 41, 20261228);
    CHECK(r.record() == 50 && r.recordDay() == 20270101);
    std::puts("[PASS] Days: week over two months, clock put back, the record never goes down");
}

void store() {
    const fs::path dir = fs::temp_directory_path() / ("leonida-stats-" + std::to_string(GetCurrentProcessId()));
    fs::remove_all(dir);
    fs::create_directories(dir);
    const fs::path file = dir / "stats.json";
    {
        StatsStore s;
        s.load(file);
        CHECK(s.days.record() == 0 && s.stars.empty() && !s.started);
        s.days.add(20270101, 32);
        s.stars["endless"] = {20270102, 0, 0};
        s.started = true;
        CHECK(s.save(file));
        s.days.add(20270102, 7);
        CHECK(s.save(file));
    }
    {
        StatsStore s;
        s.load(file);
        CHECK(s.started && s.days.on(20270102) == 7 && s.days.record() == 32 && starsWon(s, "endless") == 1);
    }
    const std::string good = slurp(file);
    spill(file, good.substr(0, good.size() / 2));
    {
        StatsStore s;
        s.load(file);  // its backup: the save before
        CHECK(s.days.on(20270101) == 32 && s.days.on(20270102) == 0 && fs::exists(dir / "stats.json.damaged"));
    }
    spill(file, "{\"format\":");
    spill(dir / "stats.json.bak", "nothing");
    {
        StatsStore s;
        s.load(file);
        CHECK(s.days.record() == 0 && s.stars.empty());
        CHECK(s.save(file) && StatsStore().parse(slurp(file)));
    }
    const std::string newer = "{\"format\":9,\"days\":{\"20270101\":12},\"later\":1}";
    spill(file, newer);
    {
        StatsStore s;
        s.load(file);
        CHECK(s.days.on(20270101) == 12);
        s.days.add(20270101, 1);
        CHECK(s.save(file) && slurp(file) == newer);
    }
    // Held by another program at the start: nothing is lost on either side
    spill(file, "{\"format\":1,\"days\":{\"20270101\":12},\"record\":{\"day\":20261201,\"count\":60},\"stars\":{\"zen\":[20261201,0,0]}}");
    const HANDLE held = CreateFileW(file.c_str(), GENERIC_READ, 0, nullptr, OPEN_EXISTING, 0, nullptr);
    CHECK(held != INVALID_HANDLE_VALUE);
    {
        StatsStore s;
        s.load(file);
        s.days.add(20270101, 3);
        s.stars["pilot"] = {20270101, 0, 0};
        CHECK(!s.save(file, 1));
        CloseHandle(held);
        CHECK(s.save(file));
        StatsStore again;
        again.load(file);
        CHECK(again.days.on(20270101) == 15 && again.days.record() == 60 && starsWon(again, "zen") == 1 && starsWon(again, "pilot") == 1);
    }
    // Damaged, and its backup held: what the backup has is still there after the next save
    spill(file, "{");
    spill(dir / "stats.json.bak", "{\"format\":1,\"days\":{\"20270101\":9},\"stars\":{\"zen\":[20261201,0,0]}}");
    {
        const HANDLE bak = CreateFileW((dir / "stats.json.bak").c_str(), GENERIC_READ, 0, nullptr, OPEN_EXISTING, 0, nullptr);
        CHECK(bak != INVALID_HANDLE_VALUE);
        StatsStore s;
        s.load(file);
        s.days.add(20270101, 2);
        CHECK(!s.save(file, 1));
        CloseHandle(bak);
        CHECK(s.save(file));
        StatsStore again;
        again.load(file);
        CHECK(again.days.on(20270101) == 11 && starsWon(again, "zen") == 1);
    }
    CHECK(!StatsStore().parse("[]") && !StatsStore().parse("{\"days\":{}}"));
    StatsStore odd;
    CHECK(odd.parse("{\"format\":1,\"days\":{\"x\":4,\"20270101\":-5,\"20270102\":\"a\"},\"stars\":{\"zen\":7}}") && odd.days.all().empty() && odd.stars.empty());
    fs::remove_all(dir);
    std::puts("[PASS] stats.json: round trip, damaged, held, from a later version");
}

void badgeRules() {
    CHECK(badges().size() == 33 && static_cast<int>(badges().size()) * 3 + 1 == kAllStars);
    std::set<std::string> ids;
    std::array<int, kBadgeFamilies> perFamily{};
    for (const auto& b : badges()) {
        CHECK(ids.insert(b.id).second);
        CHECK(b.steps[0] > 0 && b.steps[0] < b.steps[1] && b.steps[1] < b.steps[2]);
        CHECK((b.source == BadgeSource::Stat) == (b.stat != StatId::Count));
        if (b.source == BadgeSource::Stat) CHECK(statLine(b.stat).kind == b.kind);
        CHECK(b.icon.col >= 0 && b.icon.col < 12 && b.icon.row >= 0 && b.icon.row < 8);
        ++perFamily[static_cast<size_t>(b.family)];
    }
    for (int n : perFamily) CHECK(n == 5 || n == 6);
    const auto of = [](const char* id) -> const Badge& {
        for (const auto& b : badges()) if (std::string(b.id) == id) return b;
        std::abort();
    };
    BadgeInput in;
    CHECK(starsFor(of("endless"), in) == 0);
    in.stats.set(StatId::WheelieLongest, 99.9);
    CHECK(starsFor(of("endless"), in) == 0);
    in.stats.set(StatId::WheelieLongest, 100);
    CHECK(starsFor(of("endless"), in) == 1);
    in.stats.set(StatId::WheelieLongest, 1000);
    CHECK(starsFor(of("endless"), in) == 3);
    in.stats.set(StatId::Accuracy, 90);
    CHECK(starsFor(of("lynx_eye"), in) == 0);
    in.stats.set(StatId::Shots, 999);
    CHECK(starsFor(of("lynx_eye"), in) == 0);
    in.stats.set(StatId::Shots, 1000);
    CHECK(starsFor(of("lynx_eye"), in) == 3);

    StatsStore s;
    auto fresh = awardStars(s, in, 20270101);
    CHECK(fresh.size() == 7 && totalStars(s) == 7);  // endless 3, lynx_eye 3, trigger_happy 1
    CHECK(awardStars(s, in, 20270102).empty());
    in.stats.set(StatId::WheelieLongest, 10);  // another save
    CHECK(awardStars(s, in, 20270102).empty() && starsWon(s, "endless") == 3);
    CHECK(awardStars(s, in, 0).empty());

    for (size_t i = 0; i < kStats; ++i) in.stats.value[i] = 1.0e9;
    in.found = 99;
    in.bestDay = 25;
    in.districtsDone = in.categoriesDone = 1;
    in.gameTotal = 48.5;
    awardStars(s, in, 20270103);
    CHECK(starsWon(s, "hunter") == 0 && starsWon(s, kHiddenBadge) == 0);
    in.found = 100;
    fresh = awardStars(s, in, 20270104);
    CHECK(fresh.size() == 2 && fresh.back().id == kHiddenBadge);
    CHECK(latestBadge(s) == "hunter" || latestBadge(s) == kHiddenBadge);
    in.found = 2000;
    in.bestDay = 100;
    in.districtsDone = 29;
    in.categoriesDone = 50;
    in.gameTotal = 100;
    awardStars(s, in, 20270105);
    CHECK(totalStars(s) == kAllStars);
    CHECK(latestBadge(StatsStore{}).empty());
    {  // the nearest stars
        StatsStore s2;
        BadgeInput near2;
        near2.stats.set(StatId::WheelieLongest, 295.7);
        near2.stats.set(StatId::StarsLost, 244);
        near2.stats.set(StatId::Fish, 4);
        near2.stats.set(StatId::Shots, 2000);
        near2.stats.set(StatId::Accuracy, 49.9);
        near2.gameTotal = 49.9;
        awardStars(s2, near2, 20270101);
        const auto stars = nearestStars(s2, near2, 2);
        CHECK(stars.size() == 2 && std::string(badges()[stars[0].badge].id) == "endless" && std::string(badges()[stars[1].badge].id) == "slippery");
        CHECK(leftTo(StatKind::Metres, stars[0].value, stars[0].step) == 5 && leftTo(StatKind::Count, 244, 250) == 6);
        CHECK(leftTo(StatKind::Metres, 299.99, 300) == 1 && leftTo(StatKind::Metres, 28345, 50000) == 21700 && leftTo(StatKind::Milliseconds, 1522113, 1800000) == 300000);
        CHECK(nearestStars(StatsStore{}, BadgeInput{}, 2).empty());
    }
    std::puts("[PASS] Badges: 33 of three stars and a hidden one, exact steps, nothing taken back");
}

void board() {
    const fs::path dir = fs::temp_directory_path() / ("leonida-board-" + std::to_string(GetCurrentProcessId()));
    fs::remove_all(dir);
    fs::create_directories(dir);
    for (char kind : {'c', 's', 'p', 'k', 'n'}) CHECK(isPickupKind(kind));
    for (char kind : {'t', 'j', 'm', 'r', 'q', 'd', 'h', 'a', 'v', 'x', 'y', 'u', 'o', 'f', 'l', 'e', 'b', 'M', 'F', 'g'}) CHECK(!isPickupKind(kind));
    {
        PlayBoard b;
        b.load(dir);
        GameStats g;
        g.set(StatId::WheelieLongest, 295);
        g.set(StatId::Shots, 4599);
        b.gameStats(g, 0);
        BadgeInput in;
        in.found = 774;
        b.award(in, 20270101);
        CHECK(b.news.empty() && b.firstStars == 4);  // endless 1, trigger_happy 1, hunter 2
        b.award(in, 20270101);
        CHECK(b.news.empty() && b.firstStars == 4);
        g.set(StatId::WheelieLongest, 301);
        g.set(StatId::Shots, 4609);
        b.gameStats(g, 0);
        b.award(in, 20270102);
        CHECK(b.news.size() == 1 && b.news[0].id == "endless" && b.news[0].star == 2);
        CHECK(b.session.gained(StatId::Shots) == 10);
        CHECK(b.recordNews == std::vector<StatId>{StatId::WheelieLongest} && b.recordsBefore.at(StatId::WheelieLongest) == 295);
        g.set(StatId::WheelieLongest, 320);
        b.gameStats(g, 0);
        CHECK(b.recordNews.size() == 1 && b.recordsBefore.at(StatId::WheelieLongest) == 295);  // said once, from where it stood
        g.set(StatId::Shots, 9000);
        g.set(StatId::WheelieLongest, 900);
        b.recordNews.clear();
        b.gameStats(g, 1);  // another save
        CHECK(b.recordNews.empty());
        CHECK(b.session.gained(StatId::Shots) == 10);
        b.found(true, 20270102, 100.0);
        b.found(false, 20270102, 101.0);
        b.settle(105.0);
        CHECK(b.sessionObjects == 0);  // a moment first: a crowd would mean another save
        b.settle(114.0);
        CHECK(b.sessionObjects == 1 && b.sessionPlaces == 1 && b.store.days.on(20270102) == 1);
        // A save loaded without a word: everything it holds comes at once, and nothing of it is counted
        for (int i = 0; i < 30; ++i) b.found(true, 20270102, 200.0 + i * 0.5);
        b.settle(211.0);
        b.settle(213.0);
        b.found(true, 20270102, 216.0);
        b.settle(240.0);
        CHECK(b.sessionObjects == 1 && b.store.days.on(20270102) == 1 && b.store.days.record() == 1);
        b.found(true, 20270102, 300.0);
        b.dropPending();  // the game's completion says so
        b.settle(400.0);
        CHECK(b.sessionObjects == 1);
        for (int i = 0; i < 6; ++i) b.found(true, 20270102, 500.0 + i);  // a good moment is one all the same
        b.settle(520.0);
        CHECK(b.sessionObjects == 7 && b.store.days.on(20270102) == 7);
        b.found(true, 20270102, 600.0);
        b.saveNow();  // the game closes at once
    }
    {
        PlayBoard b;
        b.load(dir);
        CHECK(b.store.started && b.store.days.on(20270102) == 8 && b.sessionObjects == 0 && starsWon(b.store, "endless") == 2);
        BadgeInput in;
        in.found = 774;
        b.award(in, 20270103);
        CHECK(b.news.empty() && b.firstStars == 0);
    }
    fs::remove_all(dir);

    // The game's list of what was opened: the one of the load is from before, what comes later is live
    OpenedThings opened;
    const OpenedThing old{1, 1.0f, 2.0f, 3.0f}, fresh{1, 9.0f, 2.0f, 3.0f};
    CHECK(opened.look({old}).empty() && opened.look({old}).empty());
    auto told = opened.look({old, fresh});
    CHECK(told.size() == 1 && !told[0].live);
    CHECK(opened.look({old, fresh}).empty());
    told = opened.look({old, fresh});
    CHECK(told.size() == 1 && told[0].live);
    opened.restart();
    const OpenedThing other{1, 20.0f, 2.0f, 3.0f};
    opened.look({old, other});
    opened.look({old, other});
    told = opened.look({old, other});
    CHECK(told.size() == 1 && !told[0].live);
    std::puts("[PASS] Board: first stars together, one message a star, objects and places apart, finds of a load not counted");
}

std::vector<std::pair<int, int>> reports(std::string_view body) {
    std::vector<std::pair<int, int>> out;
    readAchievementBody(body, [&](AchievementReport r) { out.push_back({r.id, r.percent}); });
    return out;
}

void achievementBodies() {
    using V = std::vector<std::pair<int, int>>;
    CHECK(reports(R"({"action":"progressUpdate","serviceConfigId":"x","titleId":1,"userId":"2","achievements":[{"id":"34","percentComplete":74}]})") == (V{{34, 74}}));
    CHECK(reports(R"({"action":"progressUpdate","achievements":[{"id":"1","percentComplete":100},{"percentComplete": 3, "id": 50}]})") == (V{{1, 100}, {50, 3}}));
    CHECK(reports(R"({"action":"progressUpdate","achievements":[{"id":"2","percentComplete":250}]})") == (V{{2, 100}}));
    CHECK(reports(R"({"id":"1","percentComplete":100})").empty());
    CHECK(reports(R"({"action":"other","achievements":[{"id":"1","percentComplete":100}]})").empty());
    CHECK(reports(R"({"action":"progressUpdate","achievements":[{"id":"0","percentComplete":100},{"id":"55","percentComplete":1},{"id":"x"},{"id":"9"}]})").empty());
    CHECK(reports(R"({"action":"progressUpdate","achievements":[{"id":"99999999999999","percentComplete":1}]})").empty());
    CHECK(reports(R"({"action":"progressUpdate","achievements":[{"id":"7","percentComplete":10)").empty());
    CHECK(reports("").empty() && reports(std::string_view("\0\xFF", 2)).empty());

    AchievementInbox inbox;
    for (size_t i = 0; i < AchievementInbox::kMost + 5; ++i) inbox.put({1, 2});
    CHECK(inbox.take().size() == AchievementInbox::kMost && inbox.take().empty());
    std::puts("[PASS] Achievements: the reports of the game read, any other request ignored");
}

void achievementList() {
    std::set<int> ids;
    for (const auto& a : achievements()) {
        ids.insert(a.id);
        CHECK(achievement(a.id).id == a.id && a.icon.col >= 0 && a.icon.col < 12 && a.icon.row >= 0 && a.icon.row < 8);
    }
    CHECK(gameFontHas("fr") && gameFontHas("pt-BR") && !gameFontHas("zh") && !gameFontHas("ru") && !gameFontHas(""));
    CHECK(ids.size() == 54 && *ids.begin() == 1 && *ids.rbegin() == 54);

    // At the start the game tells everything: nothing is new, nothing is dated
    AchievementFeed feed;
    AchievementMarks marks;
    const int today = 20270102, later = 20270103;
    using Ids = std::vector<int>;
    for (int i = 0; i < 20; ++i) {
        CHECK(feed.told(marks, {i + 1, i < 8 ? 100 : i}, today, 10.0 + i));
        CHECK(feed.news(marks, true, 10.5 + i).empty());
    }
    CHECK(!feed.settled() && feed.takeFoundAgain(40.0) == 0 && feed.news(marks, true, 45.0).empty() && feed.settled());
    CHECK(feed.takeFoundAgain(45.0) == 8 && feed.takeFoundAgain(46.0) == 0);
    CHECK(achievementsWon(marks) == 8 && marks[3].day == AchievementMark::kLongAgo && !marks[12].won());
    // One won while playing: told once, a few seconds later
    CHECK(feed.told(marks, {12, 100}, later, 100.0) && marks[12].day == later);
    CHECK(feed.news(marks, true, 103.0).empty() && feed.news(marks, true, 105.5) == Ids{12} && feed.news(marks, true, 200.0).empty());
    // The end of a chapter: two won at once while four others move
    for (const auto& r : {AchievementReport{15, 100}, {16, 100}, {13, 50}, {17, 60}, {18, 61}, {19, 62}}) CHECK(feed.told(marks, r, later, 250.0));
    CHECK(feed.news(marks, true, 256.0) == (Ids{15, 16}) && marks[15].day == later);
    // Another save loaded, where others are won too: no message, none dated, but told together
    feed.saveLoaded(300.0);
    for (int i = 0; i < 10; ++i) {
        feed.told(marks, {30 + i, 100}, later, 310.0 + i);
        CHECK(feed.news(marks, true, 310.5 + i).empty());
    }
    bool changed = false;
    CHECK(feed.news(marks, true, 330.0, &changed).empty() && changed && marks[30].day == 1 && marks[39].day == 1 && feed.takeFoundAgain(340.0) == 10);
    // The same without having seen the load: those already won are told again around it
    for (const auto& r : {AchievementReport{1, 100}, {2, 100}, {50, 100}, {3, 100}}) feed.told(marks, r, later, 400.0);
    CHECK(feed.news(marks, true, 410.0).empty() && marks[50].day == 1);
    // Won just after a load (a death, a mission again), alone: new
    feed.saveLoaded(500.0);
    feed.told(marks, {51, 100}, later, 520.0);
    CHECK(feed.news(marks, true, 526.0) == Ids{51});
    // What is won stays won when the other save is behind
    feed.told(marks, {12, 40}, later, 600.0);
    CHECK(marks[12].won() && marks[12].percent == 40);
    // A new game has nothing to tell: its first achievement is new. The time at the title does not count.
    AchievementFeed fresh;
    AchievementMarks none;
    CHECK(fresh.news(none, false, 0.0).empty() && fresh.news(none, false, 500.0).empty() && !fresh.settled());
    CHECK(fresh.news(none, true, 501.0).empty() && !fresh.settled() && fresh.news(none, true, 592.0).empty() && fresh.settled());
    fresh.told(none, {1, 100}, today, 700.0);
    CHECK(fresh.news(none, true, 706.0) == Ids{1} && fresh.takeFoundAgain(800.0) == 0);

    AchievementMarks some = {{13, {80, 0}}, {20, {30, 0}}, {21, {60, 0}}, {1, {100, 1}}, {2, {100, 20270105}}, {5, {0, 0}}};
    CHECK(nearestAchievements(some, 2) == (std::vector<int>{21, 20}));
    const auto groups = groupAchievements(some);
    CHECK(groups.begun == (std::vector<int>{13, 21, 20}) && groups.won == (std::vector<int>{2, 1}) && groups.todo.size() == 49);

    StatsStore store, read;
    store.achievements = some;
    CHECK(read.parse(store.text()) && read.achievements.size() == some.size() && read.achievements[2].day == 20270105 && read.achievements[21].percent == 60);
    CHECK(read.parse(R"({"format":1,"achievements":{"0":[1,1],"55":[1,1],"7":[400,-3],"8":"x","9":[1]}})") && read.achievements.size() == 1 &&
          read.achievements[7].percent == 100 && !read.achievements[7].won());
    CHECK(read.parse(R"({"format":1})") && read.achievements.empty());  // a file of the 1.55
    std::puts("[PASS] Achievements: told again at a load, won while playing, kept, in their order");
}

// An image as the game's is in memory, whose list of imports asks for the two functions
struct FakeImage {
    std::vector<uint8_t> bytes = std::vector<uint8_t>(0x1000);
    void put32(size_t at, uint32_t v) { std::memcpy(&bytes[at], &v, 4); }
    void put64(size_t at, uint64_t v) { std::memcpy(&bytes[at], &v, 8); }
    void text(size_t at, const char* s) { std::memcpy(&bytes[at], s, std::strlen(s) + 1); }
    explicit FakeImage(const char* dll) {
        bytes[0] = 'M';
        bytes[1] = 'Z';
        put32(0x3C, 0x80);
        put32(0x80, 0x4550);
        put32(0x80 + 24, 0x20B);
        put32(0x80 + 24 + 56, 0x1000);
        put32(0x80 + 24 + 108, 16);
        put32(0x80 + 24 + 112 + 8, 0x300);
        put32(0x300, 0x400);  // another library first
        put32(0x300 + 12, 0x500);
        put32(0x300 + 16, 0x480);
        text(0x500, "other.dll");
        put32(0x314, 0x440);
        put32(0x314 + 12, 0x520);
        put32(0x314 + 16, 0x4C0);
        text(0x520, dll);
        put64(0x440, 0x8000000000000007ull);  // by number
        put64(0x448, 0x600);
        put64(0x450, 0x700);
        text(0x602, "HCHttpCallRequestSetRequestBodyString");
        text(0x702, "HCHttpCallRequestSetRequestBodyBytes");
    }
};

std::string g_passed;
HRESULT __stdcall nextBytes(void*, const uint8_t* body, uint32_t size) {
    g_passed = "bytes:" + std::string(reinterpret_cast<const char*>(body), size);
    return 11;
}
HRESULT __stdcall nextString(void*, const char* body) {
    g_passed = body ? "string:" + std::string(body) : "string:null";
    return 22;
}

void achievementWatch() {
    FakeImage image("LIBHTTPCLIENT.gdk.dll");
    const auto find = [](const FakeImage& i, size_t size) {
        return findImportSlots(i.bytes.data(), size, 0, "libHttpClient.GDK.dll", "HCHttpCallRequestSetRequestBodyBytes", "HCHttpCallRequestSetRequestBodyString");
    };
    const uintptr_t base = reinterpret_cast<uintptr_t>(image.bytes.data());
    CHECK(find(image, 0x1000).first == base + 0x4D0 && find(image, 0x1000).second == base + 0x4C8);
    for (size_t cut = 0; cut < 0x702 + 37; ++cut) CHECK(!find(image, cut).both());  // never read past the end
    FakeImage emptied("libHttpClient.GDK.dll");  // as Larp leaves it: an empty list in the header, the real one elsewhere
    emptied.put32(0x80 + 24 + 112 + 8, 0x900);
    CHECK(!find(emptied, 0x1000).both());
    CHECK(findImportSlots(emptied.bytes.data(), 0x1000, 0x300, "libHttpClient.GDK.dll", "HCHttpCallRequestSetRequestBodyBytes",
                          "HCHttpCallRequestSetRequestBodyString").both());
    FakeImage other("someother.dll");
    CHECK(find(other, 0x1000).first == 0 && find(other, 0x1000).second == 0);

    AchievementInbox inbox;
    const auto callBytes = [&](const std::string& s) {
        auto fn = *reinterpret_cast<HRESULT(__stdcall**)(void*, const uint8_t*, uint32_t)>(base + 0x4D0);
        return fn(nullptr, reinterpret_cast<const uint8_t*>(s.data()), static_cast<uint32_t>(s.size()));
    };
    const auto callString = [&](const char* s) { return (*reinterpret_cast<HRESULT(__stdcall**)(void*, const char*)>(base + 0x4C8))(nullptr, s); };
    using S = AchievementWatch::State;
    CHECK(AchievementWatch::tryStart(image.bytes.data(), inbox) == S::Waiting);  // the addresses are not there yet
    const uint64_t first = reinterpret_cast<uint64_t>(&nextBytes), second = reinterpret_cast<uint64_t>(&nextString);
    image.put64(0x4D0, first);
    image.put64(0x4C8, second);
    CHECK(AchievementWatch::tryStart(image.bytes.data(), inbox) == S::Listening);
    const std::string body = R"({"action":"progressUpdate","achievements":[{"id":"7","percentComplete":100}]})";
    CHECK(callString(body.c_str()) == 22 && g_passed == "string:" + body);
    CHECK(callBytes(body) == 11 && g_passed == "bytes:" + body);
    CHECK(callString(nullptr) == 22 && g_passed == "string:null" && callString("other") == 22);
    const std::string huge(70000, 'x');
    CHECK(callString(huge.c_str()) == 22 && g_passed.size() == huge.size() + 7);
    const auto got = inbox.take();
    CHECK(got.size() == 2 && got[0].id == 7 && got[1].percent == 100);
    AchievementWatch::stop();
    uint64_t back[2];
    std::memcpy(&back[0], &image.bytes[0x4D0], 8);
    std::memcpy(&back[1], &image.bytes[0x4C8], 8);
    CHECK(back[0] == first && back[1] == second);
    CHECK(callString(body.c_str()) == 22 && inbox.take().empty());
    std::puts("[PASS] Achievements: the game's calls go on unchanged, and its addresses are given back");
}
}  // namespace

int main() {
    achievementBodies();
    achievementWatch();
    achievementList();
    texts();
    table();
    session();
    days();
    store();
    badgeRules();
    board();
    return 0;
}
