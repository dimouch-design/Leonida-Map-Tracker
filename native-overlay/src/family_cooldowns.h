#pragma once
// Read-only snapshot of the game's Cooldowns.FamilyCooldowns (save block 0x749DFFA7) SwissTable on
// build 1794606036 (v1.0.2.1). Permanently exhausted street encounters / random events carry
// expireTime == 0xFFFFFFFFu ("never expires") and have no Discovery or Stats native.
#include <cstdint>
#include <vector>

namespace lmap {

inline constexpr int16_t kFamilyCooldownAnyVariation = -1;
inline constexpr uint8_t kFamilyCooldownAnyCategory  = 0u;
inline constexpr uint32_t kFamilyCooldownNever       = 0xFFFFFFFFu;

struct FamilyCooldownEntry {
    uint32_t familyHash = 0;
    int8_t variation = 0;
    uint8_t category = 0;
};

// Fault-guarded, read-only scan of the in-memory FamilyCooldowns SwissTable on build 1794606036.
// Appends all entries whose expireTime == 0xFFFFFFFFu to `out` (cleared first) and returns true when
// the build matches and the table header is valid and readable (including when empty).
bool readExhaustedFamilyCooldowns(const void* gameBase, uint32_t gameVersion,
                                  std::vector<FamilyCooldownEntry>& out);

#ifdef LMAP_RESEARCH
// Research: the same table with what will expire, and when, as the game keeps it
struct TimedFamilyCooldown {
    uint64_t key = 0;
    uint32_t expire = 0;
    uint32_t rest = 0;
};
bool readTimedFamilyCooldowns(const void* gameBase, uint32_t gameVersion, std::vector<TimedFamilyCooldown>& out);
#endif

// categoryFilter: 0 = accept any category (0..2); 1 = StoryVariation stage index; 2 = LocationIndex.
// variationFilter: -1 (kFamilyCooldownAnyVariation) = accept any variation; >= 0 = exact int8 match.
inline bool matchesFamilyCooldown(const std::vector<FamilyCooldownEntry>& exhausted,
                                  uint32_t familyHash, int16_t variationFilter,
                                  uint8_t categoryFilter = kFamilyCooldownAnyCategory) {
    if (familyHash == 0) return false;
    for (const auto& e : exhausted) {
        if (e.familyHash != familyHash) continue;
        if (categoryFilter != kFamilyCooldownAnyCategory && e.category != categoryFilter) continue;
        if (variationFilter == kFamilyCooldownAnyVariation ||
            static_cast<int16_t>(e.variation) == variationFilter) {
            return true;
        }
    }
    return false;
}

}  // namespace lmap
