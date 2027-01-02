#pragma once
#include <algorithm>
#include <cmath>
#include <utility>
#include <cstdint>
#include <filesystem>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>
#include "family_cooldowns.h"

namespace lmap {

// Game collectible hash -> progress key of the matching map marker (data/game_items.txt,
// built by scripts/build_game_item_map.py).
struct GameItem {
    uint32_t hash = 0;
    // 'c' collectible (the game can be asked),
    // 'g' gang location (the game can be asked through its "cleared" stat),
    // 'k' weapon kit (the game can be asked through the characters' inventories),
    // 's' member of a set (the game can be asked; progressKey holds the set name),
    // 'p' item matched by position (the game can be asked; progressKey holds the pool name),
    // 'n' game category counter (progressKey holds the pool name; reported without a position
    //     only once the whole category is found),
    // 't' stunt (the game can be asked through its "completionstate" stat; exact marker),
    // 'j' stunt matched by position (same stat; progressKey holds the pool name),
    // 'm' meditation spot matched by position (bool stat 0xA74BEE3D; progressKey holds the pool name),
    // 'r' robbery location (int stat "robbed", robbed at least once; exact marker),
    // 'q' robbery location whose name the map uses twice (same stat; progressKey holds the pool name),
    // 'd' drone route (int stat "completionstate" of its venue, flown at least once; exact marker),
    // 'h' race challenge (int stat "highestmedal", bronze at least; exact marker),
    // 'a' shooting range course (same stat, of its range; progressKey holds the set name: the range's
    //     marker is ticked once every course has a medal),
    // 'v' race circuit (int stat "uniqueraceswon"; progressKey holds the set name: its races are ticked
    //     together once as many different races are won as the circuit has),
    // 'x' counter without places (int stat "robbed", towed ATMs; progressKey holds the pool name): each
    //     rise during play ticks the marker of the pool the player was at; nothing is known at load,
    // 'y' the same with the count of all optional tasks ("sidetaskscompleted"), for the labs: only right at one
    // 'u' the same with the count of standout vehicles in the game's compendium (int stats "studied": all the
    //     vehicles less the base models): each rise ticks the nearest unticked standout vehicle around the player,
    // 'o' opponent pool venue (bool stat 0x68EA5B9F.<venue>, owner story000; exact marker),
    // 'f' adventure mini-golf course (bool stat "coursecompleted", owner = item.hash; exact marker),
    // 'l' free gym without a membership document (bool stat "gymused".<gym>, owner story000; exact marker),
    // 'e' arcade cabinet game (bool stat "started", owner = item.hash; progressKey holds the set name),
    // 'b' discovery content location Done flag (MISC::_IS_STATE_FLAG_OF_CONTENT_LOCATION_SET(locHash, 7u); exact marker),
    // 'M' stranger / side / optional mission medal (int stat "highestmedal", qual=0, owner=missionHash, min=1; exact marker),
    // 'F' permanently exhausted street encounter / random event (Cooldowns.FamilyCooldowns expireTime == 0xFFFFFFFF; exact marker)
    char kind = 'c';
    std::string progressKey;
    // Kinds 'd' and 'a': their statistic owner/qualifier; kinds 'b', 'M', 'F': underlying location/mission/family hash
    // when `hash` is a synthetic distinct key (defaults to `hash`).
    uint32_t statOwner = 0;
    uint32_t statQualifier = 0;
    uint32_t statMinimum = 1;  // kind 'v' only: races of the circuit
    int16_t familyVariation = kFamilyCooldownAnyVariation;  // kind 'F': -1 = any variation, >= 0 = exact stage/loc index
    uint8_t familyCategory = kFamilyCooldownAnyCategory;    // kind 'F': 0 = any category, 1 = StoryVariation, 2 = LocationIndex
};

// Kinds whose markers are ticked together once every member of the set is found.
inline bool isSetKind(char kind) { return kind == 's' || kind == 'a' || kind == 'v' || kind == 'e'; }

// Items the game only numbers, or the courses of a shooting range: their markers are ticked together once every member is found.
struct GameItemSet {
    size_t memberCount = 0;
    std::vector<std::string> progressKeys;
};

class GameItemMap {
public:
    bool load(const std::filesystem::path& path);
    const GameItem* find(uint32_t hash) const;
    const std::vector<GameItem>& items() const { return m_items; }
    const std::unordered_map<std::string, GameItemSet>& sets() const { return m_sets; }
    // Markers ticked with that one: the safes of an illegal operation, cleared only once they are looted.
    const std::vector<std::string>* companions(const std::string& progressKey) const {
        auto it = m_companions.find(progressKey);
        return it == m_companions.end() ? nullptr : &it->second;
    }
    // Markers a 'p' item of that pool can be: the nearest uncollected one around the player is ticked.
    const std::vector<std::string>* pool(const std::string& name) const {
        auto it = m_pools.find(name);
        return it == m_pools.end() ? nullptr : &it->second;
    }
    // Markers a category counter ('n', e.g. F00DFD81 -> "reading") can match: `pool(name)` plus any sub-pool
    // `<name>_*` (such as `reading_conspiracy_prepper`) belonging to the same game collectable category.
    std::vector<std::string> categoryPoolKeys(const std::string& name) const;
    // Names of sub-pools `<name>_*` of a pool `name`: of a category counter, or ticked only with the whole pool (wrecks).
    std::vector<std::string> subPoolNames(const std::string& name) const;
    // Number of position items ('p', 'j', 'm', 'q') of a pool.
    size_t poolItemCount(const std::string& name) const {
        auto it = m_poolItems.find(name);
        return it == m_poolItems.end() ? 0 : it->second;
    }
    // Whether a pool has a category counter (kind 'n') because not every game id of its category is in the table.
    bool hasCategoryCounter(const std::string& name) const {
        return m_countedPools.find(name) != m_countedPools.end();
    }

private:
    std::vector<GameItem> m_items;
    std::unordered_map<std::string, GameItemSet> m_sets;
    std::unordered_map<std::string, std::vector<std::string>> m_pools;
    std::unordered_map<std::string, size_t> m_poolItems;
    std::unordered_set<std::string> m_countedPools;
    std::unordered_map<std::string, std::vector<std::string>> m_companions;
    std::unordered_map<uint32_t, size_t> m_byHash;
};

// Kinds whose markers come from a position pool: the nearest uncollected marker, learnt markers,
// and the whole pool once every id is found.
inline bool isPoolKind(char kind) { return kind == 'p' || kind == 'j' || kind == 'm' || kind == 'q'; }

// Statistic id as the game's STAT_ID_* functions read it: 32-bit fields {base, qualifier, owner}.
// A gang location is the owner of its stats, with no qualifier; stunts and meditation spots are
// qualifiers of the owner story000 (research probe of 1.7, Save Garage's stat tables).
inline void makeStatId(uint32_t base, uint32_t qualifier, uint32_t owner, uint64_t out[4]) {
    out[0] = static_cast<uint64_t>(base) | (static_cast<uint64_t>(qualifier) << 32);
    out[1] = owner;
    out[2] = 0;
    out[3] = 0;
}

// Jenkins one-at-a-time hash of the lower-case text, as the game hashes its names.
inline uint32_t joaat(const std::string& text) {
    uint32_t h = 0;
    for (unsigned char c : text) {
        if (c >= 'A' && c <= 'Z') c = static_cast<unsigned char>(c - 'A' + 'a');
        h += c;
        h += h << 10;
        h ^= h >> 6;
    }
    h += h << 3;
    h ^= h >> 11;
    h += h << 15;
    return h;
}

// Statistic that tells whether an item is done, and from which value on.
struct GameStat {
    uint32_t base = 0;
    uint32_t qualifier = 0;
    uint32_t owner = 0;
    bool isBool = false;
    uint32_t minimum = 1;
    // Not 0: qualifier of a second statistic (same base and owner) whose value is taken off the first one.
    uint32_t lessQualifier = 0;
    bool done(uint32_t value) const { return value >= minimum; }
};
// Counters without places: each rise during play is matched with where the player was.
inline bool isCounterKind(char kind) { return kind == 'x' || kind == 'y' || kind == 'u'; }
// Counters of things found once each: a rise is a new place, never one that is already ticked (an ATM can
// be towed again, a standout vehicle enters the compendium once).
inline bool countsEachPlaceOnce(char kind) { return kind == 'u'; }
// Base models in the compendium (stat studied.<this>, the line BASE MODEL VEHICLES of the 100 % list); the
// standout vehicles are the rest of studied.vehicles (Save Garage, engine/compendium.py).
constexpr uint32_t kStudiedBaseModels = 0x2B12592Fu;
// Value of a counter made of two statistics; false while the game's two answers do not fit together.
inline bool counterDifference(uint32_t all, uint32_t less, uint32_t& out) {
    if (less > all) return false;
    out = all - less;
    return true;
}

// How far a rise may be matched: seconds of path looked at, metres from the player and from that path.
struct CounterReach {
    int seconds;
    double fromPlayer;
    double fromPath;
};
// A towed ATM moves with the player; an optional task counts for a lab only when it ends right there
// (7 and 26 m from the marker in game, up to 42 m during the job; two labs are 66 m apart at least).
// A standout vehicle is parked on its marker: the last seconds of the path are enough.
inline CounterReach counterReach(char kind) {
    if (kind == 'u') return CounterReach{10, 60.0, 60.0};
    return kind == 'y' ? CounterReach{10, 60.0, 45.0} : CounterReach{60, 150.0, 30.0};
}

// How many finds one reading may bring. Two standout vehicles scanned one after the other can reach the
// statistic together (seen in game on 25 December 2026: 29 then 31, nothing ticked); a towed ATM or an
// optional task takes long enough to come one at a time.
inline uint32_t counterMostAtOnce(char kind) { return countsEachPlaceOnce(kind) ? 3u : 1u; }
// Seconds of path given with a rise: several at once were found further back than the last one.
inline int counterTrailSeconds(char kind, uint32_t rise) {
    const int seconds = counterReach(kind).seconds;
    return rise > 1 && seconds < 60 ? 60 : seconds;
}

// Tells the finds from a counter's successive values: a rise of one (or of up to `most`, where several can
// come at once). The first value, and any other change (another save was loaded), is only remembered.
class CounterRise {
public:
    // The number of finds this value brings: 0, or the rise when it is between 1 and most.
    uint32_t rise(uint32_t value, uint32_t most = 1) {
        const uint32_t rose = (m_known && value > m_last && value - m_last <= most) ? value - m_last : 0;
        m_known = true;
        m_last = value;
        return rose;
    }
    bool next(uint32_t value) { return rise(value) == 1; }

private:
    bool m_known = false;
    uint32_t m_last = 0;
};

// Finds that are ticked by the player's position, gathered over one pass of questions to the game. A player
// makes one or two in that time; a crowd at once means another save was loaded: where the player stands
// then says nothing about where they were found.
struct PositionFind {
    uint32_t hash = 0;
    double wx = 0.0;
    double wy = 0.0;
    std::vector<std::pair<double, double>> trail;
};
class PassFinds {
public:
    static constexpr size_t kMostAtOnce = 4;
    void add(PositionFind find) { m_finds.push_back(std::move(find)); }
    bool tooMany() const { return m_finds.size() > kMostAtOnce; }
    std::vector<PositionFind> take() { return std::exchange(m_finds, {}); }

private:
    std::vector<PositionFind> m_finds;
};

// Notices that another save is being played: what it holds must not be taken for finds made just now.
class SaveWatch {
public:
    enum class Sign { None, Gap, Progress };  // Progress: seen after the fact, the finds since are doubtful

    // Every tick. The player is missing while a save loads; a mere jump (fast travel) is the same save.
    Sign player(bool valid) {
        const bool gap = m_hadPlayer && !valid;
        m_hadPlayer = valid;
        return gap ? Sign::Gap : Sign::None;
    }
    // The game's completion figure: it never goes down in a save, nor up by leaps.
    Sign completion(float total) {
        if (total < 0.0f) return Sign::None;
        const bool other = m_total >= 0.0f && (total < m_total - 0.001f || total > m_total + 3.0f);
        m_total = total;
        return other ? Sign::Progress : Sign::None;
    }

private:
    bool m_hadPlayer = false;
    float m_total = -1.0f;
};

// False for the kinds the game is asked about in another way.
bool gameStatOf(const GameItem& item, GameStat& out);

// Minimap blip look per map category or group (data/minimap_icons.txt), one rule per line:
//   <style name> <sprite name or -> <MapGenie category or group name>
// A category rule wins over a group rule; anything else gets the default style and no sprite.
// Lines "label <kind or *> item|0xHEX" choose the text of the game's card when its map selector is
// on the blip: "item" uses the item's own id as the text key (the weapon kits' names), a hex value a
// fixed text key. Default: "label k item" and "label * 0x33E2E9FD" (the text "Pick-up").
struct MinimapIconRule {
    std::string name;
    std::string style;
    std::string sprite;  // empty: the style's own icon
    uint32_t styleHash = 0;
    uint32_t spriteHash = 0;
};

class MinimapIconRules {
public:
    bool load(const std::filesystem::path& path);
    void loadDefaults();  // the weapon rule only, when the file is missing
    const MinimapIconRule* match(const std::string& category, const std::string& group) const;
    const std::vector<MinimapIconRule>& rules() const { return m_rules; }
    // Text key for a blip on a marker whose game item is (kind, itemHash); kind 0 when it has none.
    uint32_t labelFor(char kind, uint32_t itemHash) const;

private:
    void defaultLabels();
    std::vector<MinimapIconRule> m_rules;
    std::unordered_map<char, uint32_t> m_labelFixed;  // kind ('*': any) -> fixed text key, 0: the item's id
};

// Marker of each 'p' item, learnt in play when a pickup was matched by position: lets later
// sessions tick the right marker from the game's answer alone, even after progress was lost.
// File learned_items.txt beside progress.json, one "<8 hex digits> <progress key>" line each.
class LearnedItems {
public:
    // Reads the file if there is one and remembers its path for add().
    void load(const std::filesystem::path& path);
    const std::string* find(uint32_t hash) const;
    // Keeps the pair and appends it to the file; false if the id was already known.
    bool add(uint32_t hash, const std::string& key);
    size_t size() const { return m_keys.size(); }

private:
    std::filesystem::path m_path;
    std::unordered_map<uint32_t, std::string> m_keys;
};

// One line of data/stat_probe.txt (research, stat_probe=1): "<label> <int|bool> <base 0xHEX> <qualifier 0xHEX>
// [<owner 0xHEX>]", written by scripts/make_stat_probe.py. Without an owner, 0 and story000 are both tried.
// False for comments, blank or malformed lines.
struct StatProbeEntry {
    std::string label;
    bool isBool = false;
    uint32_t base = 0;
    uint32_t qualifier = 0;
    uint32_t owner = 0;
    bool hasOwner = false;
};
bool parseStatProbeLine(const std::string& line, StatProbeEntry& out);
// The label without its last ".<8 hex digits>" part, to sum results per family ("stunt.jump");
// the first two parts of an activity's label ("act.drone_route").
std::string statProbeGroup(const std::string& label);

// Research: the activities ("act.…") are read again while playing, to see what a race or a round changes.
class StatWatch {
public:
    static bool watched(const std::string& label) { return label.rfind("act.", 0) == 0; }
    // True when this statistic was read before with another value, given in before.
    bool changed(size_t index, int value, int& before);

private:
    std::unordered_map<size_t, int> m_last;
};

// Turns hashes the game reports as found into progress keys: one key per plain item, the keys
// of a set once all its members have been seen, the learnt marker of a 'p' item, every marker of
// a pool once the game reports all of it ('p' pools with as many ids as markers, or an 'n'
// category reported as complete). Remembers set and pool members across calls.
class GameSyncResolver {
public:
    void resolve(const GameItemMap& map, const std::vector<uint32_t>& foundHashes,
                 std::vector<std::string>& outKeys, const LearnedItems* learned = nullptr);

private:
    void completePool(const GameItemMap& map, const std::string& pool, std::vector<std::string>& outKeys);
    std::unordered_map<std::string, std::vector<uint32_t>> m_seenMembers;
    std::unordered_map<std::string, std::vector<uint32_t>> m_seenPoolItems;
    std::vector<std::string> m_completedPools;
};

// Resync to the loaded save (#26): the markers to untick, from one full pass of questions to the game.
// found: every id the game says is found; notFound: those it was asked about, answered, and are not.
// keep: the markers `found` gives through a new GameSyncResolver; none of them is ever unticked.
// Only what the game can tell marker by marker: a plain item and the markers ticked with it, the markers of
// a set with a member missing, the learnt marker of a position item, a whole position pool with no id
// found at all (unless a counter can tick its markers too), and with one missing the markers of its sub-pools
// that have no id (the wrecks, ticked with all their treasures). Counters and weapon kits are left alone: a
// count does not say which, and a kit may be in an inventory the mod cannot read.
std::vector<std::string> resyncUnticks(const GameItemMap& map, const std::vector<uint32_t>& found,
                                       const std::vector<uint32_t>& notFound, const LearnedItems* learned,
                                       const std::vector<std::string>& keep);

// Persistent character inventory ids in GTA 6 (Save Garage engine/guns.py, verified in game_scarlett_master.exe).
// Passing 0..2 to _INVENTORY_GET_CHARACTER_INVENTORY_ID returns -1 because RAGE9 expects 0xC0000000-prefixed ids.
constexpr uint32_t kLuciaInventoryId = 0xC0000002u;
constexpr uint32_t kJasonInventoryId = 0xC0000003u;
constexpr uint32_t kVirtualCharacterInventorySlots[3] = {0xC0000006u, 0xC0000007u, 0xC0000008u};

// Deduplicated list of usable inventory ids for weapon-kit / gym-membership scanning across both protagonists.
template <typename ValidFn>
inline std::vector<uint32_t> collectInventoryIds(uint64_t pedInventoryRaw,
                                                 const std::vector<uint64_t>& extraRaws,
                                                 bool hasValidator, ValidFn&& isValid) {
    std::vector<uint32_t> ids;
    auto tryAdd = [&](uint64_t raw, bool validate) {
        const uint32_t id = static_cast<uint32_t>(raw & 0xFFFFFFFFull);
        if (id == 0 || id == 0xFFFFFFFFu) return;
        if (std::find(ids.begin(), ids.end(), id) != ids.end()) return;
        if (validate && hasValidator && !isValid(id)) return;
        ids.push_back(id);
    };
    tryAdd(pedInventoryRaw, false);
    tryAdd(kLuciaInventoryId, true);
    tryAdd(kJasonInventoryId, true);
    for (uint64_t raw : extraRaws) tryAdd(raw, true);
    return ids;
}

// Script-side per-save scan cursors and flags, reset together whenever another save loads. What was already told
// to the overlay is not among them: a marker the player unticked must not come back at every load.
struct SyncSessionFlags {
    bool scanBaselineDone = false;
    bool statBaselineDone = false;
    size_t scanCursor = 0;
    size_t statCursor = 0;
    size_t opCursor = 0;
    size_t kitCursor = 0;
    size_t discCursor = 0;
    uint64_t scanResumeMs = 0;
    uint64_t statResumeMs = 0;
    uint64_t extraResumeMs = 0;
    bool extraSummaryLogged = false;
    size_t extraLastTotal = 0;
    size_t statLastLogged = static_cast<size_t>(-1);

    void reset(std::vector<bool>& scanReported,
               std::vector<bool>& opReported, std::vector<bool>& opAnswered,
               std::vector<bool>& kitReported,
               std::vector<bool>* discReported = nullptr, std::vector<bool>* discAnswered = nullptr,
               std::vector<bool>* famReported = nullptr) {
        scanBaselineDone = statBaselineDone = false;
        scanCursor = statCursor = opCursor = kitCursor = discCursor = 0;
        scanResumeMs = statResumeMs = extraResumeMs = 0;
        extraSummaryLogged = false;
        extraLastTotal = 0;
        statLastLogged = static_cast<size_t>(-1);
        std::fill(scanReported.begin(), scanReported.end(), false);
        std::fill(opReported.begin(), opReported.end(), false);
        std::fill(opAnswered.begin(), opAnswered.end(), false);
        std::fill(kitReported.begin(), kitReported.end(), false);
        if (discReported) std::fill(discReported->begin(), discReported->end(), false);
        if (discAnswered) std::fill(discAnswered->begin(), discAnswered->end(), false);
        if (famReported) std::fill(famReported->begin(), famReported->end(), false);
    }
};

}  // namespace lmap
