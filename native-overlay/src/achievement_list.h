#pragma once
// The 54 achievements of the game, in its own order, and what the mod remembers of them.
// The names are the game's, in English as it is known by everywhere; what each one asks is in the texts of each
// language ("ach.7.about"). The list and what each one asks were checked against SumoNoir Achievements,
// Copyright (c) 2026 SumoNoir (github.com/Sumo1433/SumoNoir-Achievements), MIT License.
#include <algorithm>
#include <array>
#include <cmath>
#include <map>
#include <string>
#include <utility>
#include <vector>

#include "achievements.h"
#include "menu_icon.h"

namespace lmap {

struct Achievement {
    int id;
    const wchar_t* name;
    MenuIcon icon;
    bool secret = false;
    std::vector<int> categories = {};  // MapGenie's, where it is done; empty: nothing on the map
};

inline const std::array<Achievement, kAchievements>& achievements() {
    static const std::array<Achievement, kAchievements> list = {{
        {1, L"Just Like Paradise", {2, 3}},
        {2, L"Paradise Lost", {11, 0}},
        {3, L"T**s Ass Drug Money", {9, 4}},
        {4, L"Vice City, Baby!", {4, 6}},
        {5, L"Top Of The World, Ma", {2, 5}},
        {6, L"You Gotta Know When to Get Off", {3, 7}},
        {7, L"Trust", {0, 4}},
        {8, L"Break the Bank", {2, 6}},
        {9, L"Family Matters", {3, 4}},
        {10, L"DWNFALL", {9, 5}},
        {11, L"Hi-Jacked", {10, 5}},
        {12, L"Snow Storm", {7, 4}},
        {13, L"A Long Road", {1, 1}},
        {14, L"Cunning Stunts", {0, 6}, false, {29019, 29057, 29059, 29060}},
        {15, L"Master of None", {2, 4}},
        {16, L"The Shootist", {0, 7}, false, {29017}},
        {17, L"Top Fun", {9, 2}, false, {29142}},
        {18, L"Earn Cash, Not Kudos", {3, 3}, false, {29086, 29087, 29088, 29089, 29090, 29091}},
        {19, L"Baited My Tackle", {2, 3}},
        {20, L"Stick Fiddler", {1, 0}, false, {29028}},
        {21, L"Road to Rehabilitation", {8, 0}},
        {22, L"This Was No Boat Accident", {9, 7}},
        {23, L"The Lone Rider", {8, 7}},
        {24, L"Strangers & Freaks", {8, 5}},
        {25, L"Supply & Demand", {10, 6}},
        {26, L"Spin On This!", {1, 6}},
        {27, L"Positive Mental Attitude", {11, 7}, false, {29196}},
        {28, L"Fair Game", {5, 2}, false, {10374}},
        {29, L"Don't Touch My Deck", {8, 1}, false,
         {29167, 29168, 29169, 29170, 29171, 29172, 29173, 29174, 29175, 29176, 29177, 29178, 29112, 29113, 29114, 29179, 29180, 29181}},
        {30, L"You WAiNKer!", {6, 1}, false, {29065, 29066, 29067, 29152, 29153}},
        {31, L"One Last Thing", {9, 6}},
        {32, L"Hot Together", {0, 0}},
        {33, L"Retail Therapy", {6, 0}, false, {29051, 29052, 29054}},
        {34, L"Whip It Good", {7, 1}},
        {35, L"Gunslinger", {9, 3}},
        {36, L"Catch Me If You Can", {10, 5}},
        {37, L"Challenging Tank", {4, 2}, true},
        {38, L"Sneakthief", {6, 2}, false, {29025, 29026}},
        {39, L"Maximum Withdrawal", {5, 0}, false, {29022, 29023}},
        {40, L"A Classic Blitz Play", {3, 2}},
        {41, L"The Goodtime State", {8, 4}},
        {42, L"Pest Control", {10, 4}, false, {29133, 29134, 29135, 29136, 29137, 29138, 29139, 29140, 29141}},
        {43, L"In The Beginning…", {0, 2}},
        {44, L"Capital Offense", {6, 4}},
        {45, L"Let's Go Bowling", {7, 2}, true},
        {46, L"Personal Best", {0, 4}, true},
        {47, L"Actions Speak Louder", {0, 5}},
        {48, L"Bad Luck, I Guess", {7, 6}, true},
        {49, L"The Truth Is Out There", {1, 5}, true},
        {50, L"Ten Pin", {10, 7}},
        {51, L"Dime on the Dollar", {9, 4}},
        {52, L"Treat Yo Self", {11, 3}},
        {53, L"Little Boxes", {6, 3}, false, {29062}},
        {54, L"On the Spot", {5, 1}},
    }};
    return list;
}

inline const Achievement& achievement(int id) { return achievements()[static_cast<size_t>(id - 1)]; }

// What is kept of one (stats.json)
struct AchievementMark {
    static constexpr int kLongAgo = 1;  // won, the day is not known: before the mod looked
    int percent = 0;
    int day = 0;  // 20270102; 0: not won
    bool won() const { return day != 0; }
};
using AchievementMarks = std::map<int, AchievementMark>;

inline int achievementsWon(const AchievementMarks& marks) {
    return static_cast<int>(std::count_if(marks.begin(), marks.end(), [](const auto& m) { return m.second.won(); }));
}

// Those begun and not won, the nearest to its end first. The whole game's own is left to the 100% figure.
inline std::vector<int> nearestAchievements(const AchievementMarks& marks, size_t most) {
    std::vector<int> ids;
    for (const auto& [id, m] : marks) if (!m.won() && m.percent > 0 && id != 13) ids.push_back(id);
    std::stable_sort(ids.begin(), ids.end(), [&](int a, int b) { return marks.at(a).percent > marks.at(b).percent; });
    if (ids.size() > most) ids.resize(most);
    return ids;
}

// The three parts of the page, each in its order
struct AchievementGroups {
    std::vector<int> begun, todo, won;
};
inline AchievementGroups groupAchievements(const AchievementMarks& marks) {
    AchievementGroups g;
    const auto mark = [&](int id) {
        const auto it = marks.find(id);
        return it == marks.end() ? AchievementMark{} : it->second;
    };
    for (const auto& a : achievements()) {
        const AchievementMark m = mark(a.id);
        (m.won() ? g.won : m.percent > 0 ? g.begun : g.todo).push_back(a.id);
    }
    std::stable_sort(g.begun.begin(), g.begun.end(), [&](int a, int b) { return mark(a).percent > mark(b).percent; });
    std::stable_sort(g.won.begin(), g.won.end(), [&](int a, int b) { return mark(a).day > mark(b).day; });
    return g;
}

// Tells an achievement won just now from those the game tells again: at each load it tells everything, about one a
// second, those already won too. While playing it only tells what has just moved. So nothing is new before the first
// telling is over, and later on a win is not new when it comes among others that had not moved, or among too many.
class AchievementFeed {
public:
    static constexpr double kQuietSec = 15.0;        // a telling is over
    static constexpr double kNothingToldSec = 90.0;  // of play: a new game has nothing to tell
    static constexpr double kAroundSec = 5.0;
    static constexpr int kStill = 2, kCrowd = 8;     // that many others within kAroundSec, unmoved or in all: a load
    static constexpr int kStillLoaded = 1, kCrowdLoaded = 3;  // the same just after a save may have been loaded

    void saveLoaded(double nowSec) { m_loaded = nowSec; }

    // True when something changed. today: the day a win is given at once; taken back if it was not new
    bool told(AchievementMarks& marks, AchievementReport r, int today, double nowSec) {
        m_last = nowSec;
        m_heard = true;
        AchievementMark& m = marks[r.id];
        const AchievementMark before = m;
        m.percent = r.percent;
        if (r.percent >= 100 && !m.won()) {
            m.day = m_settled ? today : AchievementMark::kLongAgo;
            if (m_settled) m_fresh.push_back({r.id, nowSec});
            else ++m_foundAgain;
        }
        const bool moved = m.percent != before.percent || m.day != before.day;
        m_seen.push_back({nowSec, moved});
        return moved;
    }

    // Those won while playing, a few seconds after. changed: a day was taken back.
    std::vector<int> news(AchievementMarks& marks, bool playing, double nowSec, bool* changed = nullptr) {
        if (playing && m_since < 0.0) m_since = nowSec;
        if (!m_settled && (m_heard ? nowSec - m_last >= kQuietSec : m_since >= 0.0 && nowSec - m_since >= kNothingToldSec)) m_settled = true;
        std::vector<int> out;
        while (!m_fresh.empty() && nowSec - m_fresh.front().second >= kAroundSec) {
            const auto [id, at] = m_fresh.front();
            m_fresh.erase(m_fresh.begin());
            int still = 0, all = -1;  // itself left out
            for (const auto& s : m_seen) {
                if (std::abs(s.at - at) > kAroundSec) continue;
                ++all;
                still += s.moved ? 0 : 1;
            }
            const bool loaded = m_loaded >= 0.0 && at >= m_loaded - kAroundSec && at - m_loaded <= kNothingToldSec;
            if (still >= (loaded ? kStillLoaded : kStill) || all >= (loaded ? kCrowdLoaded : kCrowd)) {
                marks[id].day = AchievementMark::kLongAgo;
                ++m_foundAgain;
                if (changed) *changed = true;
                continue;
            }
            out.push_back(id);
        }
        std::erase_if(m_seen, [&](const Seen& s) { return nowSec - s.at > 3.0 * kAroundSec; });
        return out;
    }
    bool settled() const { return m_settled; }
    // Won before, and not known until now: how many, once the telling is over, and only once
    int takeFoundAgain(double nowSec) {
        if (!m_settled || !m_fresh.empty() || nowSec - m_last < kQuietSec) return 0;
        return std::exchange(m_foundAgain, 0);
    }

private:
    struct Seen { double at; bool moved; };
    double m_since = -1.0, m_last = 0.0, m_loaded = -1.0;
    bool m_settled = false, m_heard = false;
    int m_foundAgain = 0;
    std::vector<Seen> m_seen;
    std::vector<std::pair<int, double>> m_fresh;
};

}  // namespace lmap
