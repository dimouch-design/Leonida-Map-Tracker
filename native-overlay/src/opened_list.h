#pragma once
// The list the game keeps, with the save, of what was opened all over the map: each thing by its model and its place.
// So the yellow boxes opened before the mod are known, and those the game's count leaves out (a box with a card alone,
// the phone boxes): seen in game 2027-01-01, each one at the very place of its marker. Only read, never written.
// The game forgets the oldest ones: what is not in it says nothing, and nothing is unticked from it.
//
// That there is such a list, and where (build 1794606036), was learnt from Local-Interactive by Kindeeer (GPL-3.0,
// github.com/Kindeeer/Local-Interactive). None of its code is used here.
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <functional>
#include <map>
#include <set>
#include <vector>
#include "box_watch.h"

namespace lmap {

inline constexpr uintptr_t kRvaOpenedList = 0x076D47D8ull;
inline constexpr uint32_t kOpenedListMost = 1u << 16;
inline constexpr size_t kOpenedRowBytes = 24;  // model, x, y, z, and four bytes of no use here

struct OpenedThing {
    uint64_t model = 0;
    float x = 0.0f, y = 0.0f, z = 0.0f;
    bool live = false;  // opened while the mod looked on, not before
    using Id = std::array<int64_t, 4>;
    // The same thing keeps its model and place, to the centimetre
    Id id() const {
        return {static_cast<int64_t>(model), std::llround(x * 100.0), std::llround(y * 100.0), std::llround(z * 100.0)};
    }
};

using CopyMemory = std::function<bool(uintptr_t from, void* to, size_t bytes)>;

// False when what is there does not look like the list
inline bool readOpenedList(uintptr_t at, const CopyMemory& copy, std::vector<OpenedThing>& out) {
    out.clear();
    struct Head { uint32_t room, count; uint64_t rows; } head{};
    static_assert(sizeof(Head) == 16);
    if (!copy(at, &head, sizeof(head)) || head.count > head.room || head.room > kOpenedListMost) return false;
    if (head.count == 0) return true;
    std::vector<uint8_t> raw(head.count * kOpenedRowBytes);
    if (!copy(static_cast<uintptr_t>(head.rows), raw.data(), raw.size())) return false;
    out.reserve(head.count);
    for (size_t i = 0; i < head.count; ++i) {
        const uint8_t* row = raw.data() + i * kOpenedRowBytes;
        OpenedThing t;
        std::memcpy(&t.model, row, 8);
        std::memcpy(&t.x, row + 8, 4);
        std::memcpy(&t.y, row + 12, 4);
        std::memcpy(&t.z, row + 16, 4);
        for (const float v : {t.x, t.y, t.z}) {
            if (!std::isfinite(v) || std::fabs(v) > 50000.0f) {  // larger than the map
                out.clear();
                return false;
            }
        }
        out.push_back(t);
    }
    return true;
}

// Tells each thing of the list once. Only after several looks in a row: while a save comes in, the list may
// still be another's.
class OpenedThings {
public:
    static constexpr uint64_t kEveryMs = 3000;
    static constexpr int kLooks = 3;

    bool due(uint64_t nowMs) {
        if (nowMs < m_nextMs) return false;
        m_nextMs = nowMs + kEveryMs;
        return true;
    }
    // Another save may be coming in: the looks start again. What was told stays so, a marker unticked by hand with it
    void restart() {
        m_seen.clear();
        m_looks = 0;
    }
    // Everything is told again (resync asked by the player)
    void forget() {
        restart();
        m_told.clear();
    }
    std::vector<OpenedThing> look(const std::vector<OpenedThing>& list) {
        std::vector<OpenedThing> fresh;
        // What is there from the first look on is told at the kLooks-th: later ones were opened since
        const bool live = ++m_looks > kLooks;
        std::map<OpenedThing::Id, int> seen;
        for (const auto& t : list) {
            const auto id = t.id();
            if (m_told.count(id) || seen.count(id)) continue;
            const auto before = m_seen.find(id);
            const int looks = (before == m_seen.end() ? 0 : before->second) + 1;
            seen[id] = looks;
            if (looks < kLooks) continue;
            m_told.insert(id);
            fresh.push_back(t);
            fresh.back().live = live;
        }
        m_seen = std::move(seen);
        return fresh;
    }

private:
    uint64_t m_nextMs = 0;
    int m_looks = 0;
    std::map<OpenedThing::Id, int> m_seen;  // in how many looks in a row
    std::set<OpenedThing::Id> m_told;
};

}  // namespace lmap
