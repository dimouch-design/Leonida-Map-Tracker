#pragma once
#include <ctime>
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
        if (saveSerial != m_saveSerial) session.otherSave();
        m_saveSerial = saveSerial;
        session.update(now);
        stats = now;
    }

    // One thing found while playing, whose marker was not ticked yet
    void found(bool pickup, int day) {
        if (!pickup) {
            ++sessionPlaces;
            return;
        }
        ++sessionObjects;
        store.days.add(day, 1);
        m_dirty = true;
    }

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

    // Every few seconds at most, and when the mod stops
    void saveSoon(double nowSec) {
        if (!m_dirty || nowSec < m_nextSaveSec) return;
        m_nextSaveSec = nowSec + 10.0;
        if (store.save(m_path, 1)) m_dirty = false;
    }
    void saveNow() {
        if (m_dirty && store.save(m_path)) m_dirty = false;
    }

    GameStats stats;
    SessionStats session;
    StatsStore store;
    int sessionObjects = 0;
    int sessionPlaces = 0;
    int firstStars = 0;          // to announce together, once
    std::vector<NewStar> news;   // to announce

private:
    std::filesystem::path m_path;
    uint32_t m_saveSerial = 0;
    bool m_dirty = false;
    double m_nextSaveSec = 0.0;
};

inline int localDay() {
    const std::time_t now = std::time(nullptr);
    std::tm t{};
    localtime_s(&t, &now);
    return dayNumber(t.tm_year + 1900, t.tm_mon + 1, t.tm_mday);
}

}  // namespace lmap
