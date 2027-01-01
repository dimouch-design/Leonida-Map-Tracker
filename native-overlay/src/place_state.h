#pragma once
#include <cstdint>
#include <cstdlib>
#include <vector>

namespace lmap {

// A robbery place the game keeps closed now. Bit 13 of its content location is set while it is closed, whatever
// the reason: a robbery, its night hours, trouble around it. It clears when the place opens again (measured).
struct ClosedPlace {
    uint32_t hash = 0;
    int reopenMinute = -1;  // game clock, minutes after midnight; -1: not known
    bool operator==(const ClosedPlace&) const = default;
};

// Told after each look at a place. The game does not say when it opens again: an estimate is given only for a
// closing seen together with the robbery that caused it.
class PlaceWatch {
public:
    static constexpr int kDay = 24 * 60;
    // One shop timed: closed at 15:36, open again at 3:46 of the game's clock
    static constexpr int kClosedAfterRobbery = 12 * 60 + 10;
    static constexpr int kSameEvent = 60;  // the robbery and the closing, at most that far apart
    static constexpr int kLate = 20;       // still closed that long after the estimate: it was wrong, no longer shown
    static constexpr int kRound = 10;

    enum class Change { None, Closed, Opened };

    // robbed: robbed at least once; count: the game's count of its robberies, 0 when it gives none
    Change look(bool closed, bool robbed, uint32_t count, int clockMinute) {
        if (!m_known) {
            m_known = true;
            m_closed = closed;
            m_robbed = robbed;
            m_count = count;
            m_clock = clockMinute;
            return Change::None;
        }
        int passed = ((clockMinute - m_clock) % kDay + kDay) % kDay;
        if (passed > kDay - kSameEvent) passed = 0;  // the clock put back a little, not a day gone by
        m_clock = clockMinute;
        if (m_sinceClosed >= 0) m_sinceClosed += passed;
        if (m_sinceRobbed >= 0) m_sinceRobbed += passed;
        if ((robbed && !m_robbed) || (count > m_count && m_count > 0)) m_sinceRobbed = 0;
        m_robbed = robbed;
        if (count > 0) m_count = count;
        if (closed == m_closed) return Change::None;
        m_closed = closed;
        m_sinceClosed = closed ? 0 : -1;
        m_closedAt = clockMinute;
        if (!closed) m_sinceRobbed = -1;
        return closed ? Change::Closed : Change::Opened;
    }

    bool closed() const { return m_closed; }
    int reopenMinute() const {
        if (!m_closed || m_sinceClosed < 0 || m_sinceRobbed < 0 || std::abs(m_sinceClosed - m_sinceRobbed) > kSameEvent ||
            m_sinceClosed > kClosedAfterRobbery + kLate) return -1;
        return (m_closedAt + kClosedAfterRobbery + kRound / 2) / kRound * kRound % kDay;
    }

private:
    bool m_known = false, m_closed = false, m_robbed = false;
    uint32_t m_count = 0;
    int m_clock = 0, m_closedAt = 0;
    int m_sinceClosed = -1, m_sinceRobbed = -1;  // game minutes; -1: not seen
};

}  // namespace lmap
