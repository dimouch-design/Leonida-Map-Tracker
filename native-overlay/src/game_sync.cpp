#include "game_sync.h"
#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <sstream>
#include <unordered_set>

namespace lmap {

namespace {

bool parseOptionalHexHash(std::istringstream& in, uint32_t& outHash) {
    std::string targetHex;
    if (!(in >> targetHex)) return true;
    char* tend = nullptr;
    const unsigned long th = std::strtoul(targetHex.c_str(), &tend, 16);
    if (tend == nullptr || *tend != '\0' || th == 0) return false;
    outHash = static_cast<uint32_t>(th);
    return true;
}

bool parseFamilyFilters(std::istringstream& in, GameItem& item) {
    std::string tok1;
    if (!(in >> tok1)) return true;
    if (tok1 == "*") {
        item.familyVariation = kFamilyCooldownAnyVariation;
    } else {
        char* end1 = nullptr;
        const long v1 = std::strtol(tok1.c_str(), &end1, 10);
        if (end1 == nullptr || *end1 != '\0' || v1 < -1 || v1 > 127) return false;
        item.familyVariation = static_cast<int16_t>(v1);
    }
    std::string tok2;
    if (!(in >> tok2)) return true;
    char* end2 = nullptr;
    const long c2 = std::strtol(tok2.c_str(), &end2, 10);
    if (end2 == nullptr || *end2 != '\0' || c2 < 0 || c2 > 2) return false;
    item.familyCategory = static_cast<uint8_t>(c2);
    return true;
}

bool parseItemExtraFields(std::istringstream& in, GameItem& item,
                          const std::unordered_map<uint32_t, size_t>& byHash) {
    if (item.kind == 'd' || item.kind == 'a') {  // "<id> <kind> <key or set> <owner> <qualifier>"
        std::string owner, qualifier;
        if (!(in >> owner >> qualifier)) return false;
        item.statOwner = static_cast<uint32_t>(std::strtoul(owner.c_str(), nullptr, 16));
        item.statQualifier = static_cast<uint32_t>(std::strtoul(qualifier.c_str(), nullptr, 16));
        return item.statOwner != 0 && item.statQualifier != 0;
    }
    if (item.kind == 'v') {  // "<id> v <set> <races of the circuit>"
        return static_cast<bool>(in >> item.statMinimum) && item.statMinimum != 0;
    }
    if (item.kind == 'b' || item.kind == 'M') {  // "<id> <b|M> <key> [<locOrMissionHash>]"
        item.statOwner = item.hash;
        return parseOptionalHexHash(in, item.statOwner);
    }
    if (item.kind == 'F') {  // "<familyHash> F <key> [<variationIndex> [<categoryFilter>]]"
        item.statOwner = item.hash;
        item.familyVariation = kFamilyCooldownAnyVariation;
        item.familyCategory = kFamilyCooldownAnyCategory;
        if (!parseFamilyFilters(in, item)) return false;
        if (item.familyVariation != kFamilyCooldownAnyVariation ||
            item.familyCategory != kFamilyCooldownAnyCategory ||
            byHash.find(item.hash) != byHash.end()) {
            char syn[64];
            std::snprintf(syn, sizeof(syn), "%08X:F:%d:%u:%s",
                          item.statOwner, static_cast<int>(item.familyVariation),
                          static_cast<unsigned>(item.familyCategory), item.progressKey.c_str());
            item.hash = joaat(syn);
        }
    }
    return true;
}

}  // namespace

bool GameItemMap::load(const std::filesystem::path& path) {
    m_items.clear();
    m_byHash.clear();
    m_sets.clear();
    m_pools.clear();
    m_poolItems.clear();
    m_countedPools.clear();
    m_companions.clear();
    std::ifstream f(path);
    if (!f.is_open()) return false;
    std::string line;
    while (std::getline(f, line)) {
        std::istringstream in(line);
        std::string hashHex, kind, key;
        if (!(in >> hashHex >> kind >> key)) continue;
        if (hashHex == "=") {  // "= <set name> <progress key>"
            m_sets[kind].progressKeys.push_back(key);
            continue;
        }
        if (hashHex == "@") {  // "@ <pool name> <progress key>"
            m_pools[kind].push_back(key);
            continue;
        }
        if (hashHex == "+") {  // "+ <progress key> <progress key ticked with it>"
            m_companions[kind].push_back(key);
            continue;
        }
        if (hashHex.size() != 8 || kind.size() != 1) continue;
        char* end = nullptr;
        const unsigned long hash = std::strtoul(hashHex.c_str(), &end, 16);
        if (end == nullptr || *end != '\0') continue;
        GameItem item;
        item.hash = static_cast<uint32_t>(hash);
        item.kind = kind[0];
        item.progressKey = key;
        if (!parseItemExtraFields(in, item, m_byHash)) continue;
        if (m_byHash.emplace(item.hash, m_items.size()).second) {
            if (isSetKind(item.kind)) m_sets[item.progressKey].memberCount++;
            if (isPoolKind(item.kind)) m_poolItems[item.progressKey]++;
            if (item.kind == 'n') m_countedPools.insert(item.progressKey);
            m_items.push_back(std::move(item));
        }
    }
    return !m_items.empty();
}

bool gameStatOf(const GameItem& item, GameStat& out) {
    GameStat stat;
    stat.qualifier = item.hash;
    stat.owner = joaat("story000");
    switch (item.kind) {
        case 't':
        case 'j':
            stat.base = joaat("completionstate");
            break;
        case 'm':
            stat.base = 0xA74BEE3Du;
            stat.isBool = true;
            break;
        case 'r':
        case 'q':
        case 'x':
            stat.base = joaat("robbed");
            break;
        case 'd':  // 1 flown, 3 flown under the par time
            stat.base = joaat("completionstate");
            stat.owner = item.statOwner;
            stat.qualifier = item.statQualifier;
            break;
        case 'h':  // 1 finished without a medal, 2 bronze, 3 silver, 4 gold
            stat.base = joaat("highestmedal");
            stat.minimum = 2;
            break;
        case 'a':
            stat.base = joaat("highestmedal");
            stat.owner = item.statOwner;
            stat.qualifier = item.statQualifier;
            stat.minimum = 2;
            break;
        case 'y':  // all optional tasks together
            stat.base = item.hash;
            stat.qualifier = 0;
            break;
        case 'u':  // studied.vehicles less studied.<base models>
            stat.base = joaat("studied");
            stat.lessQualifier = kStudiedBaseModels;
            break;
        case 'v':
            stat.base = joaat("uniqueraceswon");
            stat.minimum = item.statMinimum;
            break;
        case 'o':  // opponent pool defeated at venue
            stat.base = 0x68EA5B9Fu;
            stat.isBool = true;
            break;
        case 'f':  // adventure mini-golf course completed (owner = course)
            stat.base = joaat("coursecompleted");
            stat.owner = item.hash;
            stat.qualifier = 0;
            stat.isBool = true;
            break;
        case 'l':  // free gym used (Muscle Sands)
            stat.base = joaat("gymused");
            stat.isBool = true;
            break;
        case 'e':  // arcade game started (owner = game, 1-member set of its cabinet markers)
            stat.base = joaat("started");
            stat.owner = item.hash;
            stat.qualifier = 0;
            stat.isBool = true;
            break;
        case 'M':  // stranger / side / optional mission medal (qual = 0, owner = missionHash, passed >= 1)
            stat.base = joaat("highestmedal");
            stat.owner = item.statOwner != 0 ? item.statOwner : item.hash;
            stat.qualifier = 0;
            stat.minimum = 1;
            break;
        default:
            return false;
    }
    out = stat;
    return true;
}

void MinimapIconRules::defaultLabels() {
    m_labelFixed.clear();
    m_labelFixed['k'] = 0;            // weapon kits: the game's text uses the kit id as key
    m_labelFixed['*'] = 0x33E2E9FDu;  // "Pick-up"
}

uint32_t MinimapIconRules::labelFor(char kind, uint32_t itemHash) const {
    auto it = kind != 0 ? m_labelFixed.find(kind) : m_labelFixed.end();
    if (it == m_labelFixed.end()) it = m_labelFixed.find('*');
    if (it == m_labelFixed.end()) return 0;
    if (it->second != 0) return it->second;
    if (itemHash != 0) return itemHash;
    auto any = m_labelFixed.find('*');
    return any != m_labelFixed.end() ? any->second : 0;
}

bool MinimapIconRules::load(const std::filesystem::path& path) {
    m_rules.clear();
    defaultLabels();
    std::ifstream f(path);
    if (!f.is_open()) return false;
    std::string line;
    while (std::getline(f, line)) {
        while (!line.empty() && (line.back() == '\r' || line.back() == ' ' || line.back() == '\t')) line.pop_back();
        if (line.empty() || line[0] == '#') continue;
        std::istringstream in(line);
        if (line.rfind("label ", 0) == 0) {
            std::string word, kind, value;
            in >> word >> kind >> value;
            if (kind.size() == 1 && value == "item") {
                m_labelFixed[kind[0]] = 0;
            } else if (kind.size() == 1 && value.rfind("0x", 0) == 0) {
                m_labelFixed[kind[0]] = static_cast<uint32_t>(std::strtoul(value.c_str(), nullptr, 16));
            }
            continue;
        }
        MinimapIconRule rule;
        if (!(in >> rule.style >> rule.sprite)) continue;
        std::getline(in >> std::ws, rule.name);
        if (rule.name.empty()) continue;
        if (rule.sprite == "-") rule.sprite.clear();
        rule.styleHash = joaat(rule.style);
        rule.spriteHash = rule.sprite.empty() ? 0u : joaat(rule.sprite);
        m_rules.push_back(std::move(rule));
    }
    return !m_rules.empty();
}

void MinimapIconRules::loadDefaults() {
    m_rules.clear();
    defaultLabels();
    MinimapIconRule weapon;
    weapon.name = "Unique Weapon Variant";
    weapon.style = "blip_style_pickup_weapon";
    weapon.sprite = "blip_weapon_pistol";
    weapon.styleHash = joaat(weapon.style);
    weapon.spriteHash = joaat(weapon.sprite);
    m_rules.push_back(weapon);
}

const MinimapIconRule* MinimapIconRules::match(const std::string& category, const std::string& group) const {
    for (const auto& rule : m_rules) {
        if (rule.name == category) return &rule;
    }
    for (const auto& rule : m_rules) {
        if (rule.name == group) return &rule;
    }
    return nullptr;
}

bool parseStatProbeLine(const std::string& line, StatProbeEntry& out) {
    std::istringstream in(line);
    std::string label, type, base, qual;
    if (!(in >> label >> type >> base >> qual) || label.empty() || label[0] == '#') return false;
    if (type != "int" && type != "bool") return false;
    auto hex = [](const std::string& text, uint32_t& value) {
        if (text.size() < 3 || text.rfind("0x", 0) != 0) return false;
        char* end = nullptr;
        const unsigned long v = std::strtoul(text.c_str() + 2, &end, 16);
        if (end == nullptr || *end != '\0') return false;
        value = static_cast<uint32_t>(v);
        return true;
    };
    StatProbeEntry e;
    e.label = label;
    e.isBool = type == "bool";
    if (!hex(base, e.base) || !hex(qual, e.qualifier)) return false;
    if (std::string owner; in >> owner) {
        if (!hex(owner, e.owner)) return false;
        e.hasOwner = true;
    }
    out = e;
    return true;
}

bool StatWatch::changed(size_t index, int value, int& before) {
    const auto [it, first] = m_last.emplace(index, value);
    if (first || it->second == value) return false;
    before = it->second;
    it->second = value;
    return true;
}

std::string statProbeGroup(const std::string& label) {
    if (StatWatch::watched(label)) return label.substr(0, label.find('.', 4));
    const size_t dot = label.rfind('.');
    if (dot == std::string::npos || label.size() - dot - 1 != 8) return label;
    for (size_t i = dot + 1; i < label.size(); ++i) {
        if (!std::isxdigit(static_cast<unsigned char>(label[i]))) return label;
    }
    return label.substr(0, dot);
}

void LearnedItems::load(const std::filesystem::path& path) {
    m_path = path;
    m_keys.clear();
    std::ifstream f(path);
    std::string line;
    while (f.is_open() && std::getline(f, line)) {
        if (line.empty() || line[0] == '#') continue;
        std::istringstream in(line);
        std::string hashHex, key;
        if (!(in >> hashHex >> key) || hashHex.size() != 8) continue;
        char* end = nullptr;
        const unsigned long hash = std::strtoul(hashHex.c_str(), &end, 16);
        if (end == nullptr || *end != '\0') continue;
        m_keys.emplace(static_cast<uint32_t>(hash), key);
    }
}

const std::string* LearnedItems::find(uint32_t hash) const {
    auto it = m_keys.find(hash);
    return it == m_keys.end() ? nullptr : &it->second;
}

bool LearnedItems::add(uint32_t hash, const std::string& key) {
    if (key.empty() || !m_keys.emplace(hash, key).second) return false;
    if (m_path.empty()) return true;
    std::error_code ec;
    const bool fresh = !std::filesystem::exists(m_path, ec);
    std::ofstream f(m_path, std::ios::app);
    if (!f.is_open()) return true;
    if (fresh) {
        f << "# Learnt by LeonidaNativeMap: game id of a collectible matched by position -> its map marker.\n"
             "# A wrong line can be deleted; the pair is learnt again at the next pickup of that item.\n";
    }
    char hex[9];
    std::snprintf(hex, sizeof(hex), "%08X", hash);
    f << hex << ' ' << key << '\n';
    return true;
}

std::vector<std::string> GameItemMap::subPoolNames(const std::string& name) const {
    std::vector<std::string> names;
    if (name.empty()) return names;
    const std::string prefix = name + "_";
    for (const auto& [poolName, keys] : m_pools) {
        if (poolName.size() > prefix.size() && poolName.rfind(prefix, 0) == 0 && !keys.empty()) {
            names.push_back(poolName);
        }
    }
    std::sort(names.begin(), names.end());
    return names;
}

std::vector<std::string> GameItemMap::categoryPoolKeys(const std::string& name) const {
    std::vector<std::string> merged;
    std::unordered_set<std::string> seen;
    auto appendPool = [&](const std::string& pName) {
        const auto* keys = pool(pName);
        if (!keys) return;
        for (const auto& k : *keys) {
            if (seen.insert(k).second) merged.push_back(k);
        }
    };
    appendPool(name);
    for (const auto& sub : subPoolNames(name)) appendPool(sub);
    return merged;
}

void GameSyncResolver::completePool(const GameItemMap& map, const std::string& pool,
                                    std::vector<std::string>& outKeys) {
    auto completeOne = [&](const std::string& pName) {
        if (std::find(m_completedPools.begin(), m_completedPools.end(), pName) != m_completedPools.end()) return;
        const auto* keys = map.pool(pName);
        if (!keys) return;
        m_completedPools.push_back(pName);
        outKeys.insert(outKeys.end(), keys->begin(), keys->end());
    };
    completeOne(pool);
    for (const auto& sub : map.subPoolNames(pool)) completeOne(sub);
}

void GameSyncResolver::resolve(const GameItemMap& map, const std::vector<uint32_t>& foundHashes,
                               std::vector<std::string>& outKeys, const LearnedItems* learned) {
    for (uint32_t hash : foundHashes) {
        const GameItem* item = map.find(hash);
        if (!item) continue;
        if (item->kind == 'n') {  // only ever reported once the whole category is found
            completePool(map, item->progressKey, outKeys);
            continue;
        }
        if (isCounterKind(item->kind)) continue;  // a count says nothing about the place
        if (isPoolKind(item->kind)) {
            const auto* pool = map.pool(item->progressKey);
            const std::string* key = learned ? learned->find(hash) : nullptr;
            if (key && pool && std::find(pool->begin(), pool->end(), *key) != pool->end()) {
                outKeys.push_back(*key);
            }
            auto& seen = m_seenPoolItems[item->progressKey];
            if (std::find(seen.begin(), seen.end(), hash) != seen.end()) continue;
            seen.push_back(hash);
            const size_t count = map.poolItemCount(item->progressKey);
            if (pool && count > 0 && seen.size() == count && !map.hasCategoryCounter(item->progressKey)) {
                completePool(map, item->progressKey, outKeys);
            }
            continue;
        }
        if (!isSetKind(item->kind)) {
            outKeys.push_back(item->progressKey);
            if (const auto* with = map.companions(item->progressKey)) {
                outKeys.insert(outKeys.end(), with->begin(), with->end());
            }
            continue;
        }
        auto setIt = map.sets().find(item->progressKey);
        if (setIt == map.sets().end() || setIt->second.memberCount == 0) continue;
        auto& seen = m_seenMembers[item->progressKey];
        if (std::find(seen.begin(), seen.end(), hash) != seen.end()) continue;
        seen.push_back(hash);
        if (seen.size() == setIt->second.memberCount) {
            outKeys.insert(outKeys.end(), setIt->second.progressKeys.begin(), setIt->second.progressKeys.end());
        }
    }
}

std::vector<std::string> resyncUnticks(const GameItemMap& map, const std::vector<uint32_t>& found,
                                       const std::vector<uint32_t>& notFound, const LearnedItems* learned,
                                       const std::vector<std::string>& keep) {
    const std::unordered_set<uint32_t> foundSet(found.begin(), found.end());
    const std::unordered_set<uint32_t> missing(notFound.begin(), notFound.end());
    std::unordered_set<std::string> kept(keep.begin(), keep.end());
    {
        GameSyncResolver confirmed;
        std::vector<std::string> confirmedKeys;
        confirmed.resolve(map, found, confirmedKeys, learned);
        kept.insert(confirmedKeys.begin(), confirmedKeys.end());
    }
    std::unordered_set<std::string> out;
    auto untick = [&](const std::string& key) {
        if (!key.empty() && kept.find(key) == kept.end()) out.insert(key);
    };
    for (uint32_t hash : notFound) {
        if (foundSet.count(hash)) continue;  // asked twice, found once: found
        const GameItem* item = map.find(hash);
        if (!item || item->kind == 'n' || item->kind == 'k' || isCounterKind(item->kind)) continue;
        if (isPoolKind(item->kind)) {
            const auto* pool = map.pool(item->progressKey);
            const std::string* key = learned ? learned->find(hash) : nullptr;
            if (key && pool && std::find(pool->begin(), pool->end(), *key) != pool->end()) untick(*key);
            continue;
        }
        if (isSetKind(item->kind)) {
            auto setIt = map.sets().find(item->progressKey);
            if (setIt != map.sets().end()) for (const auto& key : setIt->second.progressKeys) untick(key);
            continue;
        }
        untick(item->progressKey);
        if (const auto* with = map.companions(item->progressKey)) for (const auto& key : *with) untick(key);
    }
    // Position pools: every id answered, none found, and nothing else that could tick their markers
    struct PoolState { size_t items = 0, answeredMissing = 0; bool other = false; };
    std::unordered_map<std::string, PoolState> pools;
    for (const auto& item : map.items()) {
        if (isPoolKind(item.kind)) {
            PoolState& p = pools[item.progressKey];
            ++p.items;
            if (!foundSet.count(item.hash) && missing.count(item.hash)) ++p.answeredMissing;
        } else if (item.kind == 'n' || isCounterKind(item.kind)) {
            pools[item.progressKey].other = true;
        }
    }
    for (const auto& [name, p] : pools) {
        if (p.other || p.items == 0 || p.answeredMissing == 0) continue;
        // One missing is enough for what only the whole pool ticks: a wreck, with all its treasures
        for (const auto& sub : map.subPoolNames(name)) {
            if (map.poolItemCount(sub) == 0) for (const auto& key : *map.pool(sub)) untick(key);
        }
        if (p.answeredMissing != p.items) continue;
        if (const auto* markers = map.pool(name)) for (const auto& key : *markers) untick(key);
    }
    std::vector<std::string> keys(out.begin(), out.end());
    std::sort(keys.begin(), keys.end());
    return keys;
}

const GameItem* GameItemMap::find(uint32_t hash) const {
    auto it = m_byHash.find(hash);
    return it == m_byHash.end() ? nullptr : &m_items[it->second];
}

}  // namespace lmap
