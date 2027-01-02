#pragma once
#include <windows.h>
#include <algorithm>
#include <filesystem>
#include <string>
#include <vector>

#include "badges.h"
#include "game_stats.h"
#include "play_stats.h"
#include "stats_store.h"

namespace lmap {

// Kinds of game items that are taken or opened; the other ones are places where something is done (stunts, robberies,
// meditation, gang locations, encounters...), see GameItem::kind.
inline bool isPickupKind(char kind) { return kind == 'c' || kind == 's' || kind == 'p' || kind == 'k' || kind == 'n'; }

// What the menu shows of the player's game: the overlay thread's, filled from what the script thread reads.
class PlayBoard {
public:
    void load(const std::filesystem::path& baseDir) {
        m_path = baseDir / "stats.json";
        store.load(m_path);
    }

    // saveSerial changes each time a save may have been loaded
    void gameStats(const GameStats& now, uint32_t saveSerial) {
        if (saveSerial != m_saveSerial) {
            session.otherSave();
        } else {  // a record beaten since the last look, in the same save
            for (const auto& line : statLines()) {
                if (line.group != StatGroup::Records || !stats.known(line.id) || now.get(line.id) < stats.get(line.id) + 0.5) continue;
                recordsBefore.try_emplace(line.id, stats.get(line.id));
                if (std::find(recordNews.begin(), recordNews.end(), line.id) == recordNews.end()) recordNews.push_back(line.id);
            }
        }
        m_saveSerial = saveSerial;
        session.update(now);
        stats = now;
    }

    // One thing found while playing, whose marker was not ticked yet. It counts a moment later: a save loaded without
    // the game saying so brings all its finds at once, and a day's record never goes down again.
    static constexpr double kSettleSec = 12.0;  // longer than the game's completion takes to be read again
    static constexpr size_t kMostTogether = 6;
    void found(bool pickup, int day, double nowSec) { m_pending.push_back({pickup, day, nowSec}); }
    void settle(double nowSec) {
        while (!m_pending.empty() && nowSec - m_pending.front().at >= kSettleSec) {
            const double until = m_pending.front().at + kSettleSec;
            const auto end = std::find_if(m_pending.begin(), m_pending.end(), [&](const Find& f) { return f.at > until; });
            if (static_cast<size_t>(end - m_pending.begin()) > kMostTogether) m_crowdUntil = (end - 1)->at + kSettleSec;
            count(end);
        }
    }
    // What came in the last moments was another save's
    void dropPending() { m_pending.clear(); }

    // The stars deserved by now. The first time of all, they say what was done before the mod counted: see firstStars.
    void award(BadgeInput in, int day) {
        in.bestDay = store.days.record();
        in.stats = stats;
        const auto fresh = awardStars(store, in, day);
        if (!store.started) {
            store.started = true;
            m_dirty = true;
            firstStars += static_cast<int>(fresh.size());
            return;
        }
        if (fresh.empty()) return;
        m_dirty = true;
        news.insert(news.end(), fresh.begin(), fresh.end());
    }

    // What the game has told of its achievements. Those won just now go to achievementNews.
    void achievementsTold(const std::vector<AchievementReport>& reports, bool playing, int day, double nowSec) {
        const int before = achievementsWon(store.achievements);
        for (const auto& r : reports) m_dirty = feed.told(store.achievements, r, day, nowSec) || m_dirty;
        if (achievementsWon(store.achievements) != before) m_nextSaveSec = 0.0;  // kept at once, the game may be closed
        bool changed = false;
        for (int id : feed.news(store.achievements, playing, nowSec, &changed)) achievementNews.push_back(id);
        m_dirty = m_dirty || changed;
        foundAgain += feed.takeFoundAgain(nowSec);
    }

    // Every few seconds at most, and when the mod stops
    void saveSoon(double nowSec) {
        if (!m_dirty || nowSec < m_nextSaveSec) return;
        m_nextSaveSec = nowSec + 10.0;
        if (store.save(m_path, 1)) m_dirty = false;
    }
    void saveNow() {
        if (m_pending.size() <= kMostTogether) count(m_pending.end());
        if (m_dirty && store.save(m_path)) m_dirty = false;
    }

    GameStats stats;
    SessionStats session;
    StatsStore store;
    int sessionObjects = 0;
    int sessionPlaces = 0;
    int firstStars = 0;          // to announce together, once
    std::vector<NewStar> news;   // to announce
    AchievementFeed feed;
    std::vector<int> achievementNews;  // to announce
    int foundAgain = 0;                // to announce together
    std::map<StatId, double> recordsBefore;  // the records beaten since the game was started, as they were
    std::vector<StatId> recordNews;          // those to announce

private:
    struct Find { bool pickup; int day; double at; };
    std::vector<Find> m_pending;
    double m_crowdUntil = -1.0;
    void count(std::vector<Find>::const_iterator end) {
        for (auto f = m_pending.cbegin(); f != end; ++f) {
            if (f->at <= m_crowdUntil) continue;
            if (!f->pickup) {
                ++sessionPlaces;
                continue;
            }
            ++sessionObjects;
            store.days.add(f->day, 1);
            m_dirty = true;
        }
        m_pending.erase(m_pending.cbegin(), end);
    }

    std::filesystem::path m_path;
    uint32_t m_saveSerial = 0;
    bool m_dirty = false;
    double m_nextSaveSec = 0.0;
};

inline int localDay() {
    SYSTEMTIME t{};
    GetLocalTime(&t);
    return dayNumber(t.wYear, t.wMonth, t.wDay);
}

}  // namespace lmap
