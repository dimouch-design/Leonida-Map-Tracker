#pragma once
#include <windows.h>
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include "game_build.h"

namespace lmap {

// Budget for the game's own blip handles, shared by other scripts and
// missions. This is separate from the number of pictures VISE can register.
struct WorldBlipPool {
    size_t capacity = 0, used = 0;
    static constexpr size_t batch = 24;
    static constexpr size_t fallback = 40;
    bool includeCompleted = false;
    bool valid() const { return capacity != 0 && used > 0 && used <= capacity; }
    // Native completion states share a handle. Allow a little more room for
    // retained hidden pins, while leaving 550/3300 slots for other scripts.
    size_t reserve() const { return std::max<size_t>(128, capacity / (includeCompleted ? 6 : 5)); }

    // Include handles already held by us when deciding how many targets to
    // retain. Don't spend their slots until owner-scoped removal succeeds.
    size_t allowance(size_t owned) const {
        if (!valid()) return fallback;
        const auto room = capacity - used + std::min(owned, used);
        return room > reserve() ? room - reserve() : 0;
    }

    template<class Targets>
    size_t fit(const Targets& targets, size_t owned, bool circles) const {
        size_t available = allowance(owned), count = 0;
        for (const auto& t : targets) {
            const size_t cost = (circles && t.radius > 0.0f) ? 2 : 1;
            if (cost > available) break;
            available -= cost;
            ++count;
        }
        return count;
    }

    static WorldBlipPool countFlags(const uint32_t* flags, uint32_t n, uint32_t mask) {
        if (!flags || n == 0 || n > 65536) return {};
        size_t occupied = 0;
        for (uint32_t i = 0; i < n; ++i) {
            const uint32_t f = flags[i];
            if (!(f >> 31) && !(mask & ~f)) ++occupied;
        }
        return {n, occupied};
    }

    // Read-only, 1.0.2.1 only. Same pool header and allocation bits used by
    // VISE core/src/game_ui.cpp (map_blip_handles_in_category).
    // All additions/removals use the normal natives. Display updates are separate.
    static WorldBlipPool read(void* image, uint32_t version) {
#ifdef _WIN32
        if (!image || version != kKnownGameBuild) return {};
        constexpr uintptr_t poolRva = 0x7BC6828;
        __try {
            const auto base = reinterpret_cast<uintptr_t>(image);
            const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
            if (dos->e_magic != IMAGE_DOS_SIGNATURE) return {};
            const auto* pe = reinterpret_cast<const IMAGE_NT_HEADERS64*>(base + dos->e_lfanew);
            if (pe->Signature != IMAGE_NT_SIGNATURE || pe->OptionalHeader.SizeOfImage < poolRva + 8) return {};
            const auto* address = reinterpret_cast<const uint8_t* const volatile*>(base + poolRva);
            const uint8_t* p = *address;
            if (!p) return {};
            const auto word = [p](size_t off) { return *reinterpret_cast<const uint32_t*>(p + off); };
            if (!*reinterpret_cast<const uintptr_t*>(p) || word(8) != 0x150) return {};
            auto flags = *reinterpret_cast<const uint32_t* const*>(p + 0x28);
            const auto result = countFlags(flags, word(0x0C), word(0x30));
            if (p == *address) return result;
        } __except (EXCEPTION_EXECUTE_HANDLER) {
            return {};
        }
#endif
        return {};
    }
};

}  // namespace lmap
