#include "stats_store.h"

#include <algorithm>
#include <cstdlib>

#include "json_mini.h"
#include "safe_file.h"

namespace lmap {

std::string StatsStore::text() const {
    std::string out = "{\"format\":" + std::to_string(kFormat) + ",\"started\":" + (started ? "true" : "false") + ",\"days\":{";
    bool first = true;
    for (const auto& [day, n] : days.all()) {
        out += (first ? "\"" : ",\"") + std::to_string(day) + "\":" + std::to_string(n);
        first = false;
    }
    out += "},\"record\":{\"day\":" + std::to_string(days.recordDay()) + ",\"count\":" + std::to_string(days.record()) + "},\"stars\":{";
    first = true;
    for (const auto& [id, won] : stars) {
        out += (first ? "" : ",") + Json::escape(id) + ":[" + std::to_string(won[0]) + ',' + std::to_string(won[1]) + ',' +
               std::to_string(won[2]) + ']';
        first = false;
    }
    out += "},\"achievements\":{";
    first = true;
    for (const auto& [id, m] : achievements) {
        out += (first ? "\"" : ",\"") + std::to_string(id) + "\":[" + std::to_string(m.percent) + ',' + std::to_string(m.day) + ']';
        first = false;
    }
    return out + "}}\n";
}

bool StatsStore::parse(const std::string& text) {
    Json root;
    if (!Json::parse(text, root) || !root.isObject()) return false;
    const int format = static_cast<int>(root.getInt("format"));
    if (format < 1) return false;
    std::map<int, int> read;
    if (const Json* list = root.get("days"); list && list->isObject()) {
        for (const auto& [key, n] : list->obj) {
            const int day = std::atoi(key.c_str());
            if (day >= 20200101 && day <= 99991231 && n.isNumber() && n.num > 0) read[day] = static_cast<int>(std::min(n.num, 1.0e6));
        }
    }
    int record = 0, recordDay = 0;
    if (const Json* best = root.get("record"); best && best->isObject()) {
        record = static_cast<int>(best->getInt("count"));
        recordDay = static_cast<int>(best->getInt("day"));
    }
    std::map<std::string, std::array<int, 3>> won;
    if (const Json* list = root.get("stars"); list && list->isObject()) {
        for (const auto& [id, steps] : list->obj) {
            if (!steps.isArray()) continue;
            auto& star = won[id];
            star = {};
            for (size_t i = 0; i < star.size() && i < steps.arr.size(); ++i) {
                if (steps.arr[i].isNumber()) star[i] = static_cast<int>(steps.arr[i].num);
            }
        }
    }
    AchievementMarks marks;
    if (const Json* list = root.get("achievements"); list && list->isObject()) {
        for (const auto& [key, m] : list->obj) {
            const int id = std::atoi(key.c_str());
            if (id < 1 || id > kAchievements || !m.isArray() || m.arr.size() < 2 || !m.arr[0].isNumber() || !m.arr[1].isNumber()) continue;
            marks[id] = {static_cast<int>(std::clamp(m.arr[0].num, 0.0, 100.0)), static_cast<int>(std::clamp(m.arr[1].num, 0.0, 99991231.0))};
        }
    }
    days.restore(std::move(read), record, recordDay);
    stars = std::move(won);
    achievements = std::move(marks);
    started = root.getBool("started");
    m_newer = format > kFormat;
    return true;
}

void StatsStore::load(const std::filesystem::path& path) {
    std::string content, other;
    const FileRead read = readWholeFile(path, content, 300);
    m_locked = read == FileRead::Locked;
    const auto bak = withSuffix(path, L".bak");
    if (m_locked) {  // something to show meanwhile
        m_unread = path;
        if (readWholeFile(bak, other) == FileRead::Read) parse(other);
        m_shown = days;
        return;
    }
    if (read == FileRead::Read) {
        if (parse(content)) return;
        CopyFileW(path.c_str(), withSuffix(path, L".damaged").c_str(), FALSE);
    }
    const FileRead backup = readWholeFile(bak, other, 300);
    if (backup == FileRead::Read) parse(other);
    if (backup == FileRead::Locked) {  // the next save would put the damaged file in its place
        m_locked = true;
        m_unread = bak;
        m_shown = days;
    }
}

bool StatsStore::save(const std::filesystem::path& path, int tries) {
    if (m_newer) return true;
    if (m_locked) {  // what it holds is taken in first: what was added to each day, the stars of both
        StatsStore disk;
        std::string content;
        const FileRead read = readWholeFile(m_unread, content);
        if (read == FileRead::Locked) return false;
        m_locked = false;
        if (read == FileRead::Read && disk.parse(content)) {
            if (disk.m_newer) {
                m_newer = true;
                return true;
            }
            auto merged = disk.days.all();
            for (const auto& [day, n] : days.all()) merged[day] += std::max(0, n - m_shown.on(day));
            const bool mine = days.record() > disk.days.record();
            days.restore(std::move(merged), mine ? days.record() : disk.days.record(), mine ? days.recordDay() : disk.days.recordDay());
            for (const auto& [id, won] : disk.stars) {
                auto& star = stars[id];
                for (size_t i = 0; i < won.size(); ++i) if (won[i] != 0) star[i] = won[i];
            }
            for (const auto& [id, theirs] : disk.achievements) {  // what the game has told since is the latest; the days are kept
                const auto [it, added] = achievements.try_emplace(id, theirs);
                if (!added && theirs.day > it->second.day && it->second.day <= AchievementMark::kLongAgo) it->second.day = theirs.day;
            }
            started = started || disk.started;
        }
    }
    return writeWholeFile(path, text(), true, tries);
}

}  // namespace lmap
