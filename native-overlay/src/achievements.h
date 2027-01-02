#pragma once
// The game's own achievements. The game tells the achievements service how far each one is, in the body of a request
// it makes through libHttpClient: {"action":"progressUpdate",...,"achievements":[{"id":"7","percentComplete":100}]}.
// It tells them all again at each load of a save, then each one as it moves.
// What the game sends and where was learnt from SumoNoir Achievements, Copyright (c) 2026 SumoNoir
// (github.com/Sumo1433/SumoNoir-Achievements), MIT License.
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <mutex>
#include <string_view>
#include <vector>

namespace lmap {

constexpr int kAchievements = 54;

struct AchievementReport {
    int id = 0;  // 1..kAchievements
    int percent = 0;
};

// A number of a flat JSON object, written 12 or "12"; -1: none.
inline int achievementField(std::string_view item, std::string_view key) {
    size_t at = item.find(key);
    if (at == std::string_view::npos) return -1;
    at += key.size();
    const auto space = [&] { while (at < item.size() && (item[at] == ' ' || item[at] == '\t' || item[at] == '\n' || item[at] == '\r')) ++at; };
    space();
    if (at >= item.size() || item[at] != ':') return -1;
    ++at;
    space();
    if (at < item.size() && item[at] == '"') ++at;
    int n = -1;
    for (; at < item.size() && item[at] >= '0' && item[at] <= '9'; ++at) {
        n = (n < 0 ? 0 : n) * 10 + (item[at] - '0');
        if (n > 1000000) return -1;
    }
    return n;
}

// The achievements in a request's body; none for any other request. Nothing else of the body is kept: it also holds
// the player's id.
template <class Each>
void readAchievementBody(std::string_view body, Each&& each) {
    if (body.find("\"progressUpdate\"") == std::string_view::npos) return;
    size_t at = body.find("\"achievements\"");
    if (at == std::string_view::npos) return;
    for (;;) {
        const size_t open = body.find('{', at);
        if (open == std::string_view::npos) return;
        const size_t close = body.find('}', open);
        if (close == std::string_view::npos) return;
        const std::string_view item = body.substr(open + 1, close - open - 1);
        const int id = achievementField(item, "\"id\"");
        const int percent = achievementField(item, "\"percentComplete\"");
        if (id >= 1 && id <= kAchievements && percent >= 0) each(AchievementReport{id, percent > 100 ? 100 : percent});
        at = close + 1;
    }
}

// From the game's thread that sends the request to the mod's
class AchievementInbox {
public:
    static constexpr size_t kMost = 1024;
    void put(AchievementReport r) noexcept {
        try {
            std::lock_guard<std::mutex> lk(m_mtx);
            if (m_list.size() < kMost) m_list.push_back(r);
        } catch (...) {  // no memory: this one is missed, the game goes on
        }
    }
    std::vector<AchievementReport> take() {
        std::lock_guard<std::mutex> lk(m_mtx);
        std::vector<AchievementReport> out;
        out.swap(m_list);
        return out;
    }

private:
    std::mutex m_mtx;
    std::vector<AchievementReport> m_list;
};

// Where a loaded module keeps the addresses of two functions it imports, 0 when it does not import them by these
// names. base/size: the image as it is in memory. Reads stay within size; the caller guards against unreadable pages.
struct ImportSlots {
    uintptr_t first = 0, second = 0;
    bool both() const { return first != 0 && second != 0; }
};

inline bool sameDllName(const char* a, size_t room, const char* b) {
    const auto low = [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c + 32) : c; };
    for (size_t i = 0; i < room; ++i) {
        if (low(a[i]) != low(b[i])) return false;
        if (a[i] == '\0') return true;
    }
    return false;
}

// The launchers based on Larp (VODKA is one) empty the import directory of the image's header, and bind the functions
// themselves. The list stays where the game's file has it: at this place in the one build the mod knows.
constexpr uint32_t kGameImportList = 0x6791AB4;

// list: where the list of imports starts, 0 for what the header says.
inline ImportSlots findImportSlots(const uint8_t* base, size_t size, uint32_t list, const char* dll, const char* first, const char* second) {
    ImportSlots out;
    const auto inside = [&](uint64_t rva, uint64_t len) { return rva <= size && len <= size - rva; };
    const auto u32 = [&](uint64_t rva) {
        uint32_t v = 0;
        if (inside(rva, 4)) std::memcpy(&v, base + rva, 4);
        return v;
    };
    const auto u64 = [&](uint64_t rva) {
        uint64_t v = 0;
        if (inside(rva, 8)) std::memcpy(&v, base + rva, 8);
        return v;
    };
    if (!base || !inside(0, 0x40) || base[0] != 'M' || base[1] != 'Z') return out;
    const uint64_t pe = u32(0x3C);
    if (u32(pe) != 0x00004550u || (u32(pe + 24) & 0xFFFFu) != 0x20Bu) return out;  // "PE", 64 bits
    const uint64_t table = list != 0 ? list : u32(pe + 24 + 108) < 2 ? 0 : u32(pe + 24 + 112 + 8);
    if (table == 0) return out;
    for (uint64_t d = table, n = 0; n < 512 && inside(d, 20); d += 20, ++n) {
        const uint64_t names = u32(d), dllName = u32(d + 12), slots = u32(d + 16);
        if (dllName == 0 || slots == 0) break;
        if (!inside(dllName, 1) || !sameDllName(reinterpret_cast<const char*>(base + dllName), size - dllName, dll)) continue;
        if (names == 0) continue;  // bound addresses only, no name to look for
        for (uint64_t i = 0; i < 4096; ++i) {
            const uint64_t entry = u64(names + i * 8);
            if (entry == 0) break;
            if (entry >> 63) continue;  // by number
            const uint64_t name = entry + 2;
            if (!inside(name, 1) || !inside(slots + i * 8, 8)) continue;
            const auto is = [&](const char* wanted) {
                const size_t len = std::strlen(wanted) + 1;
                return inside(name, len) && std::memcmp(base + name, wanted, len) == 0;
            };
            if (is(first)) out.first = reinterpret_cast<uintptr_t>(base) + slots + i * 8;
            else if (is(second)) out.second = reinterpret_cast<uintptr_t>(base) + slots + i * 8;
        }
    }
    return out;
}

// Listens to what the game sends, which goes on to libHttpClient (or to the achievements mod that was there before)
// unchanged. One per process. Windows only: on PengVIn it never listens.
class AchievementWatch {
public:
    enum class State { Waiting, Listening, Refused };
    // From the start of the game, on a thread of its own: the mod's script only runs 70 s later or more, when the game
    // may already be telling its achievements. The module must stay in memory from then on.
    static void startEarly(AchievementInbox& inbox);
    // One try, for startEarly and the tests. Nothing is changed unless everything is as expected.
    static State tryStart(void* gameBase, AchievementInbox& inbox);
    static State state();
    // Another mod listens too: it is left to announce them
    static bool others();
    // The two addresses are given back, unless another mod has put its own after: the calls then only pass through.
    static void stop();
    static const char* detail();  // for the log
};

}  // namespace lmap
