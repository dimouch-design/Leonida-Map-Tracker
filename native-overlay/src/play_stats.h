#pragma once
#include <algorithm>
#include <array>
#include <chrono>
#include <ctime>
#include <map>

#include "game_stats.h"

namespace lmap {

// What was done since the game was started: the game's figures now less those at the start. Another save, or a figure
// that went down, starts from there again and keeps what was won before.
class SessionStats {
public:
    void update(const GameStats& now) {
        for (size_t i = 0; i < kStats; ++i) {
            const double v = now.value[i];
            if (v < 0.0) continue;
            if (m_last[i] >= 0.0 && v > m_last[i] && !m_restart[i]) m_won[i] += v - m_last[i];
            m_restart[i] = false;
            m_seen[i] = true;
            m_last[i] = v;
        }
    }
    void otherSave() { m_restart.fill(true); }
    // -1: the game never told it
    double gained(StatId id) const {
        const size_t i = static_cast<size_t>(id);
        return m_seen[i] ? m_won[i] : -1.0;
    }

private:
    static std::array<double, kStats> none() {
        std::array<double, kStats> a;
        a.fill(-1.0);
        return a;
    }
    std::array<double, kStats> m_last = none();
    std::array<double, kStats> m_won{};
    std::array<bool, kStats> m_seen{};
    std::array<bool, kStats> m_restart{};
};

// A day as YYYYMMDD, by the clock of the PC
inline int dayNumber(int year, int month, int day) { return year * 10000 + month * 100 + day; }

inline int dayBefore(int day, int days) {
    using namespace std::chrono;
    const year_month_day from{year{day / 10000}, month{static_cast<unsigned>(day / 100 % 100)}, std::chrono::day{static_cast<unsigned>(day % 100)}};
    if (!from.ok()) return 0;
    const year_month_day to{sys_days{from} - std::chrono::days{days}};
    return dayNumber(static_cast<int>(to.year()), static_cast<int>(static_cast<unsigned>(to.month())), static_cast<int>(static_cast<unsigned>(to.day())));
}

// 0: Sunday
inline int weekday(int day) {
    using namespace std::chrono;
    const year_month_day d{year{day / 10000}, month{static_cast<unsigned>(day / 100 % 100)}, std::chrono::day{static_cast<unsigned>(day % 100)}};
    return d.ok() ? static_cast<int>(std::chrono::weekday{sys_days{d}}.c_encoding()) : 0;
}

// The things picked up, day by day, and the best day, which never goes down.
class DayCounts {
public:
    void add(int day, int n) {
        if (day <= 0 || n <= 0) return;
        const int total = m_days[day] += n;
        if (total > m_record) {
            m_record = total;
            m_recordDay = day;
        }
    }
    int on(int day) const {
        const auto it = m_days.find(day);
        return it == m_days.end() ? 0 : it->second;
    }
    int record() const { return m_record; }
    int recordDay() const { return m_recordDay; }
    // The seven days that end today, the oldest first
    std::array<int, 7> lastWeek(int today) const {
        std::array<int, 7> out{};
        for (int i = 0; i < 7; ++i) out[i] = on(dayBefore(today, 6 - i));
        return out;
    }
    const std::map<int, int>& all() const { return m_days; }
    // As a file says: a record below its own days is the days' own
    void restore(std::map<int, int> days, int record, int recordDay) {
        m_days = std::move(days);
        m_record = std::max(0, record);
        m_recordDay = recordDay;
        for (const auto& [day, n] : m_days) {
            if (n > m_record) {
                m_record = n;
                m_recordDay = day;
            }
        }
    }

private:
    std::map<int, int> m_days;
    int m_record = 0;
    int m_recordDay = 0;
};

}  // namespace lmap
