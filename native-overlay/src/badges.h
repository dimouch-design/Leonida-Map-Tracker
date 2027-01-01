#pragma once
#include <algorithm>
#include <array>
#include <string>
#include <vector>

#include "game_stats.h"
#include "stats_store.h"

namespace lmap {

// A picture of the theme atlases (icons/<theme>_atlas.png): 12 columns of 8 rows, one layout for all
struct MenuIcon { int col = 0, row = 0; };
constexpr float kAtlasCell = 176.0f;

// The mod's own badges: 33 with three stars each, and one that stays hidden until it is won: a hundred stars.
enum class BadgeFamily : int { Collection, Road, Shooting, Stunts, Police, Life, Count };
constexpr int kBadgeFamilies = static_cast<int>(BadgeFamily::Count);

enum class BadgeSource : int { Stat, Found, BestDay, Districts, Categories, GameTotal, Travelled };

struct Badge {
    const char* id;  // in stats.json and the texts ("badge.<id>", "badge.<id>.about"): never changed once published
    BadgeFamily family;
    MenuIcon icon;
    std::array<double, 3> steps;
    StatKind kind;
    BadgeSource source;
    StatId stat = StatId::Count;
};

inline const std::vector<Badge>& badges() {
    using F = BadgeFamily;
    using K = StatKind;
    using S = BadgeSource;
    using I = StatId;
    constexpr double minute = 60000.0;
    static const std::vector<Badge> list = {
        {"hunter", F::Collection, {11, 1}, {100, 500, 2000}, K::Count, S::Found},
        {"big_day", F::Collection, {9, 6}, {25, 50, 100}, K::Count, S::BestDay},
        {"mayor", F::Collection, {3, 4}, {1, 5, 29}, K::Count, S::Districts},
        {"full_set", F::Collection, {8, 1}, {1, 10, 50}, K::Count, S::Categories},
        {"to_the_end", F::Collection, {0, 7}, {25, 50, 100}, K::Percent, S::GameTotal},

        {"wheelie_king", F::Road, {1, 6}, {1000, 10000, 50000}, K::Metres, S::Stat, I::WheelieTotal},
        {"endless", F::Road, {3, 3}, {100, 300, 1000}, K::Metres, S::Stat, I::WheelieLongest},
        {"on_the_nose", F::Road, {8, 7}, {25, 50, 100}, K::Metres, S::Stat, I::StoppieLongest},
        {"two_wheels", F::Road, {7, 1}, {25, 50, 100}, K::Metres, S::Stat, I::TwoWheelsLongest},
        {"bad_driver", F::Road, {3, 2}, {50, 250, 1000}, K::Count, S::Stat, I::Accidents},
        {"globetrotter", F::Road, {2, 5}, {100000, 1000000, 5000000}, K::Metres, S::Travelled},

        {"trigger_happy", F::Shooting, {9, 3}, {1000, 10000, 50000}, K::Count, S::Stat, I::Shots},
        {"lynx_eye", F::Shooting, {0, 7}, {30, 50, 70}, K::Percent, S::Stat, I::Accuracy},
        {"headhunter", F::Shooting, {7, 6}, {50, 500, 2000}, K::Count, S::Stat, I::Headshots},
        {"flat_tires", F::Shooting, {2, 7}, {10, 50, 200}, K::Count, S::Stat, I::Tires},
        {"glazier", F::Shooting, {4, 2}, {5, 25, 100}, K::Count, S::Stat, I::Windows},

        {"daredevil", F::Stunts, {0, 6}, {10, 50, 180}, K::Count, S::Stat, I::Jumps},
        {"upside_down", F::Stunts, {6, 6}, {1, 3, 5}, K::Count, S::Stat, I::FlipsInJump},
        {"spinning_top", F::Stunts, {7, 2}, {1, 3, 5}, K::Count, S::Stat, I::SpinsInJump},
        {"free_fall", F::Stunts, {4, 5}, {100, 500, 1500}, K::Metres, S::Stat, I::SkydiveLongest},
        {"still_standing", F::Stunts, {0, 4}, {25, 50, 100}, K::Metres, S::Stat, I::FallSurvived},
        {"pilot", F::Stunts, {10, 5}, {5, 25, 100}, K::Count, S::Stat, I::PlaneLandings},

        {"slippery", F::Police, {10, 4}, {50, 250, 1000}, K::Count, S::Stat, I::StarsLost},
        {"on_the_run", F::Police, {7, 7}, {5 * minute, 15 * minute, 30 * minute}, K::Milliseconds, S::Stat, I::LongestWanted},
        {"colleague", F::Police, {6, 4}, {5, 25, 100}, K::Count, S::Stat, I::CopCars},
        {"no_witness", F::Police, {5, 7}, {10, 50, 200}, K::Count, S::Stat, I::Cameras},
        {"fresh_paint", F::Police, {8, 6}, {5, 25, 100}, K::Count, S::Stat, I::Sprayed},

        {"fisher", F::Life, {2, 3}, {25, 100, 500}, K::Count, S::Stat, I::Fish},
        {"swish", F::Life, {2, 4}, {50, 250, 1000}, K::Count, S::Stat, I::Hoops},
        {"zen", F::Life, {11, 7}, {5, 15, 50}, K::Count, S::Stat, I::Meditations},
        {"gym_rat", F::Life, {10, 2}, {10, 50, 200}, K::Count, S::Stat, I::Workouts},
        {"foodie", F::Life, {4, 1}, {25, 100, 500}, K::Count, S::Stat, I::Meals},
        {"hand_in_hand", F::Life, {8, 5}, {5 * minute, 30 * minute, 120 * minute}, K::Milliseconds, S::Stat, I::HandHolding},
    };
    return list;
}

// Won with at least one star on every other badge; not shown before
constexpr const char* kHiddenBadge = "true_leonidan";
constexpr int kAllStars = 100;
constexpr double kShotsForAccuracy = 1000.0;

struct BadgeInput {
    int found = -1;       // markers ticked on MapGenie's map, whatever source is shown; -1: not known
    int bestDay = 0;
    int districtsDone = -1;
    int categoriesDone = -1;
    double gameTotal = -1.0;
    GameStats stats;
};

inline double badgeValue(const Badge& b, const BadgeInput& in) {
    switch (b.source) {
        case BadgeSource::Found: return in.found;
        case BadgeSource::BestDay: return in.bestDay;
        case BadgeSource::Districts: return in.districtsDone;
        case BadgeSource::Categories: return in.categoriesDone;
        case BadgeSource::GameTotal: return in.gameTotal;
        case BadgeSource::Travelled: return in.stats.travelled();
        case BadgeSource::Stat: break;
    }
    return in.stats.get(b.stat);
}

inline int starsFor(const Badge& b, const BadgeInput& in) {
    const double v = badgeValue(b, in);
    if (v < 0.0) return 0;
    if (b.stat == StatId::Accuracy && in.stats.get(StatId::Shots) < kShotsForAccuracy) return 0;
    int n = 0;
    while (n < 3 && v >= b.steps[static_cast<size_t>(n)]) ++n;
    return n;
}

inline int starsWon(const StatsStore& store, const std::string& id) {
    const auto it = store.stars.find(id);
    if (it == store.stars.end()) return 0;
    return static_cast<int>(std::count_if(it->second.begin(), it->second.end(), [](int day) { return day != 0; }));
}

inline int totalStars(const StatsStore& store) {
    int n = starsWon(store, kHiddenBadge) > 0 ? 1 : 0;
    for (const auto& b : badges()) n += starsWon(store, b.id);
    return n;
}

struct NewStar { std::string id; int star = 0; };  // star: 1 to 3

// Writes the stars deserved and not won yet; none is ever taken back. While nothing of the save is known yet, the
// store is not marked as started, so that the first real answer still counts as the first time.
inline std::vector<NewStar> awardStars(StatsStore& store, const BadgeInput& in, int today) {
    std::vector<NewStar> fresh;
    if (today <= 0) return fresh;
    bool every = true;
    for (const auto& b : badges()) {
        const int deserved = starsFor(b, in);
        for (int s = 0; s < deserved; ++s) {
            int& day = store.stars[b.id][static_cast<size_t>(s)];
            if (day != 0) continue;
            day = today;
            fresh.push_back({b.id, s + 1});
        }
        every = every && starsWon(store, b.id) > 0;
    }
    if (every && starsWon(store, kHiddenBadge) == 0) {
        store.stars[kHiddenBadge] = {today, 0, 0};
        fresh.push_back({kHiddenBadge, 1});
    }
    return fresh;
}

// The stars nearest to be won: among the badges begun, the largest share of the next step first. Shares of something
// (accuracy, the whole game) are left out: a point of them is no small step.
struct NearStar { int badge = 0; double value = 0.0, step = 0.0; };
inline std::vector<NearStar> nearestStars(const StatsStore& store, const BadgeInput& in, size_t most) {
    std::vector<NearStar> out;
    for (size_t i = 0; i < badges().size(); ++i) {
        const Badge& b = badges()[i];
        const int won = starsWon(store, b.id);
        if (won >= 3 || b.kind == StatKind::Percent) continue;
        const double v = badgeValue(b, in), step = b.steps[static_cast<size_t>(won)];
        if (v > 0.0 && v < step) out.push_back({static_cast<int>(i), v, step});
    }
    std::stable_sort(out.begin(), out.end(), [](const NearStar& a, const NearStar& b) { return a.value / a.step > b.value / b.step; });
    if (out.size() > most) out.resize(most);
    return out;
}

// What is left to a step, never written as nothing while there is some
inline double leftTo(StatKind kind, double value, double step) {
    const double unit = kind == StatKind::Milliseconds ? (step - value >= 60000.0 ? 60000.0 : 1000.0) : kind == StatKind::Metres && step - value >= 1000.0 ? 100.0 : 1.0;
    return std::ceil((step - value) / unit - 1e-9) * unit;
}

// The badge of the latest star: the newest day, then the most stars. Empty: none.
inline std::string latestBadge(const StatsStore& store) {
    std::string best;
    int bestDay = 0, bestStar = 0;
    for (const auto& [id, won] : store.stars) {
        for (int s = 0; s < 3; ++s) {
            const int day = won[static_cast<size_t>(s)];
            if (day == 0 || day < bestDay || (day == bestDay && s + 1 <= bestStar)) continue;
            best = id;
            bestDay = day;
            bestStar = s + 1;
        }
    }
    return best;
}

}  // namespace lmap
