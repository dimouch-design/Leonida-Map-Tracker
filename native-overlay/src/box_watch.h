#pragma once
// Yellow boxes: the game says how many were opened ("LOCKBOXES ROBBED"), not which. The one opened is the box the
// player stands at when that number goes up (seen in game 2026-12-31: 22 -> 23, less than a metre from it).
// Its phone-like cousins are not counted: those are ticked from the list of what was opened (opened_list.h).
#include <cstdint>

namespace lmap {

constexpr uint64_t kYellowBoxModel64 = 0x1BEED6BAC0323AC3ull;
constexpr uint64_t kYellowPhoneBoxModel64 = 0xF10697740C0407BDull;  // not in the count, in the list only (opened_list.h)
constexpr uint32_t kLockboxesRobbedStat = 0x79F58149u;  // one of the story's statistics
constexpr int kYellowBoxCategory = 10296;               // MapGenie's
constexpr int kFirstExtraGroup = 900004;                // the group it is in, Loot, and More Places after it (scripts/add_yellow_boxes.py): off at first
constexpr int64_t kLootIdBase = 10000000000;             // the ids of its markers that no source gave, and above
constexpr float kBoxReachM = 4.0f;       // from the player to the box
constexpr double kBoxMarkerM = 3.0;      // from the box to its marker: no other known box is that close to one of them

class BoxWatch {
public:
    static constexpr uint64_t kEveryMs = 250;
    void reset() { m_count = -1; }
    bool due(uint64_t nowMs) {
        if (nowMs < m_nextMs) return false;
        m_nextMs = nowMs + kEveryMs;
        return true;
    }
    // True when one box was just opened. COUNT: -1 when the game does not answer. PLAYING: false behind a black
    // screen, where a save may be coming in. More than one at once, or fewer than before: another save.
    bool opened(int count, bool playing) {
        const bool one = playing && m_count >= 0 && count == m_count + 1;
        m_count = count;
        return one;
    }

private:
    uint64_t m_nextMs = 0;
    int m_count = -1;
};

}  // namespace lmap
