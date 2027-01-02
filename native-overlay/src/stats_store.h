#pragma once
#include <array>
#include <filesystem>
#include <map>
#include <string>

#include "achievement_list.h"
#include "play_stats.h"

namespace lmap {

// LeonidaMap\stats.json: what the menu counts for itself, apart from progress.json so that the progress is never at
// stake. The things picked up each day, the day each star of a badge was won (0: not won), and the game's achievements.
class StatsStore {
public:
    static constexpr int kFormat = 1;

    // Always usable afterwards. A damaged file is put aside (".damaged") and its backup read, else it starts empty.
    void load(const std::filesystem::path& path);
    // False: the file is as it was, to be tried again.
    bool save(const std::filesystem::path& path, int tries = 3);

    std::string text() const;
    // False: not such a file, nothing changed
    bool parse(const std::string& text);

    DayCounts days;
    std::map<std::string, std::array<int, 3>> stars;
    AchievementMarks achievements;
    bool started = false;  // the stars already deserved were given once

private:
    bool m_newer = false;   // written by a later version: read, never written over
    bool m_locked = false;  // could not be read: nothing is written before it is
    std::filesystem::path m_unread;  // the file that could not be: itself, or its backup when it is damaged
    DayCounts m_shown;       // what was there when it was read, to tell what was added since
};

}  // namespace lmap
