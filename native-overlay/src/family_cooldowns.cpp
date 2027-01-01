// Read-only snapshot of Cooldowns.FamilyCooldowns (0x749DFFA7) on build 1794606036.
// PengVIn build: leonida-map-tracker/include/lmap_seh.h comes in first (-include) for files with __try.
// Keep standard headers limited to those pre-included in lmap_seh.h.
#include "family_cooldowns.h"
#include "game_build.h"
#include <windows.h>
#include <cstdint>
#include <cstring>

namespace lmap {

namespace {

constexpr uintptr_t kRvaFamilyCooldownGroupCount = 0x07BD6130ull;
constexpr uintptr_t kRvaFamilyCooldownEntryCount = 0x07BD6134ull;
constexpr uintptr_t kRvaFamilyCooldownGroupsPtr  = 0x07BD6138ull;
constexpr size_t    kFamilyCooldownGroupStride   = 0x110u;
constexpr uint32_t  kMaxFamilyCooldownGroups     = 4096u;

inline bool ptrReadable(uint64_t p) {
    return p >= 0x10000ull && (p >> 47) == 0 && (p & 3ull) == 0;
}

bool readFamilyCooldownHeaderSeh(uintptr_t base, uint32_t* outGroups, uint32_t* outEntries, uint64_t* outPtr) {
    __try {
        const uint32_t groupCount = *reinterpret_cast<const uint32_t*>(base + kRvaFamilyCooldownGroupCount);
        const uint32_t entryCount = *reinterpret_cast<const uint32_t*>(base + kRvaFamilyCooldownEntryCount);
        const uint64_t groupsPtr  = *reinterpret_cast<const uint64_t*>(base + kRvaFamilyCooldownGroupsPtr);
        *outGroups = groupCount;
        *outEntries = entryCount;
        *outPtr = groupsPtr;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool readFamilyCooldownGroupSeh(uintptr_t grpAddr, uint8_t ctrlOut[16], uint8_t entriesOut[16 * 16]) {
    __try {
        std::memcpy(ctrlOut, reinterpret_cast<const void*>(grpAddr), 16u);
        std::memcpy(entriesOut, reinterpret_cast<const void*>(grpAddr + 0x10u), 16u * 16u);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

enum class CooldownHeaderStatus : uint8_t { Invalid = 0, Empty = 1, NonEmpty = 2 };

CooldownHeaderStatus classifyCooldownHeader(uint32_t groupCount, uint32_t entryCount, uint64_t groupsPtr) {
    if (groupCount > kMaxFamilyCooldownGroups) return CooldownHeaderStatus::Invalid;
    if (groupCount == 0 || entryCount == 0 || groupsPtr == 0) {
        return entryCount == 0 ? CooldownHeaderStatus::Empty : CooldownHeaderStatus::Invalid;
    }
    if (entryCount > groupCount * 16u || !ptrReadable(groupsPtr)) return CooldownHeaderStatus::Invalid;
    return CooldownHeaderStatus::NonEmpty;
}

void appendExhaustedGroupSlots(const uint8_t ctrl[16], const uint8_t rawEntries[16 * 16],
                               std::vector<FamilyCooldownEntry>& out) {
    for (uint32_t s = 0; s < 16u; ++s) {
        if ((ctrl[s] & 0x80u) != 0u) continue;  // RAGE9 SwissTable: 0x80 = empty, 0x00..0x7F = occupied H2 tag
        const uint8_t* ent = rawEntries + static_cast<size_t>(s) * 0x10u;
        uint64_t key64 = 0;
        uint32_t expire = 0;
        std::memcpy(&key64, ent, sizeof(key64));
        std::memcpy(&expire, ent + 8u, sizeof(expire));
        if (expire != kFamilyCooldownNever) continue;
        const uint8_t category = static_cast<uint8_t>((key64 >> 8) & 0xFFu);
        const uint32_t familyHash = static_cast<uint32_t>((key64 >> 16) & 0xFFFFFFFFu);
        if (category < 3u && familyHash != 0u) {
            out.push_back({familyHash, static_cast<int8_t>(key64 & 0xFFu), category});
        }
    }
}

}  // namespace

bool readExhaustedFamilyCooldowns(const void* gameBase, uint32_t gameVersion,
                                  std::vector<FamilyCooldownEntry>& out) {
    out.clear();
    if (!gameBase || gameVersion != kKnownGameBuild) return false;
    const uintptr_t base = reinterpret_cast<uintptr_t>(gameBase);
    uint32_t groupCount = 0, entryCount = 0;
    uint64_t groupsPtr = 0;
    if (!readFamilyCooldownHeaderSeh(base, &groupCount, &entryCount, &groupsPtr)) return false;
    const CooldownHeaderStatus status = classifyCooldownHeader(groupCount, entryCount, groupsPtr);
    if (status != CooldownHeaderStatus::NonEmpty) {
        return status == CooldownHeaderStatus::Empty;
    }
    uint8_t ctrl[16];
    uint8_t rawEntries[16 * 16];
    for (uint32_t g = 0; g < groupCount; ++g) {
        const uintptr_t grpAddr = static_cast<uintptr_t>(groupsPtr) + static_cast<size_t>(g) * kFamilyCooldownGroupStride;
        if (!readFamilyCooldownGroupSeh(grpAddr, ctrl, rawEntries)) return false;
        appendExhaustedGroupSlots(ctrl, rawEntries, out);
    }
    return true;
}

#ifdef LMAP_RESEARCH
bool readTimedFamilyCooldowns(const void* gameBase, uint32_t gameVersion, std::vector<TimedFamilyCooldown>& out) {
    out.clear();
    if (!gameBase || gameVersion != kKnownGameBuild) return false;
    uint32_t groupCount = 0, entryCount = 0;
    uint64_t groupsPtr = 0;
    if (!readFamilyCooldownHeaderSeh(reinterpret_cast<uintptr_t>(gameBase), &groupCount, &entryCount, &groupsPtr)) return false;
    if (classifyCooldownHeader(groupCount, entryCount, groupsPtr) != CooldownHeaderStatus::NonEmpty) return false;
    uint8_t ctrl[16];
    uint8_t rawEntries[16 * 16];
    for (uint32_t g = 0; g < groupCount; ++g) {
        if (!readFamilyCooldownGroupSeh(static_cast<uintptr_t>(groupsPtr) + static_cast<size_t>(g) * kFamilyCooldownGroupStride, ctrl, rawEntries)) return false;
        for (uint32_t s = 0; s < 16u; ++s) {
            if ((ctrl[s] & 0x80u) != 0u) continue;
            TimedFamilyCooldown e;
            std::memcpy(&e.key, rawEntries + s * 0x10u, 8u);
            std::memcpy(&e.expire, rawEntries + s * 0x10u + 8u, 4u);
            std::memcpy(&e.rest, rawEntries + s * 0x10u + 12u, 4u);
            if (e.expire != kFamilyCooldownNever) out.push_back(e);
        }
    }
    return true;
}
#endif

}  // namespace lmap
