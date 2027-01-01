#pragma once
#include <windows.h>
#include <bit>
#include <cmath>
#include <cstdint>
#include <limits>
#include <memory>
#include <optional>
#include <string>
#include "game_build.h"
#include "pin_art.h"
#include "seh_guard.h"

namespace lmap {

// Script ticks stop in the pause menu. Retain the game's coordinate blips and
// change only the position and appearance of our own VISE pins. Never call natives
// from the window thread or change a slot's allocation, style or publication.
struct MapPinView {
    static constexpr float anchorLift = .017f; // fraction of screen height, shared with draw and hit testing
    // Full pause-map layer only. Nearby gameplay blips have a separate set.
    bool visible = true;
    double dx = 0, dy = 0;
    float scale = 1;
    bool showCollected = false;
    int fade = 0;
    int atlas = -1;
    bool useOverlayAlpha = false;
    bool pauseMap = false;  // the map can be open with the full marker layer off
    // One height for every pin: interior floor plans and the flat map only. On the 3D map each pin stands at
    // its own (BlipTracker::setHeights): on the plane of the map's centre, they all rose and sank with the
    // ground under it. On the radar each handle keeps its original altitude.
    std::optional<float> mapZ{};
    bool operator==(const MapPinView&) const = default;
};

// A filtered-out handle may temporarily show a different marker. Its ADD,
// ownership checks, original sprite and cleanup identity must stay intact.
struct PausePin {
    uint64_t marker;
    double x, y;
    std::string icon, name;
    bool collected = false;
    float z = std::numeric_limits<float>::quiet_NaN();  // its height on the 3D map; not a number: the map's plane
};

struct LiveMapPool {
    static constexpr uintptr_t rva = 0x7BC6828;
    static constexpr size_t stride = 0x150;
    static constexpr uintptr_t fixedTableRva = 0x66E0090;
    const uint8_t* const volatile* address = nullptr;
    const uint8_t* pool = nullptr;
    uint8_t* slots = nullptr;
    const uint32_t* flags = nullptr;
    uint32_t count = 0, mask = 0;
    uintptr_t fixedTable = 0;

    // On 1.0.2.1, BLIP_ADD_FOR_COORDS constructs a fixed location. Its
    // GET/SET_BLIP_COORDS methods read/write the vector at location + 0x10.
    // Entity and radius blips have different location types.
    static bool fixedLayout(uintptr_t image) {
        const auto table = image + fixedTableRva;
        return *reinterpret_cast<const uintptr_t*>(table + 0x28) == image + 0x427C50 &&
               *reinterpret_cast<const uintptr_t*>(table + 0x60) == image + 0x584A5A0;
    }

    static bool supported(void* image, uint32_t version) {
        if (!image || version != kKnownGameBuild) return false;
        return runGuardedSeh([&]() -> bool {
            const auto* dos = static_cast<const IMAGE_DOS_HEADER*>(image);
            if (dos->e_magic != IMAGE_DOS_SIGNATURE || dos->e_lfanew < 0x40 || dos->e_lfanew > 0x1000) return false;
            const auto* pe = reinterpret_cast<const IMAGE_NT_HEADERS64*>(static_cast<const uint8_t*>(image) + dos->e_lfanew);
            // Vodka Native adds 24 KiB to the end of the 1.0.2.1 image; both renderers share the same fixed-location layout.
            constexpr uint32_t legacySize = 0x0B06D000u, nativeSize = 0x0B073000u;
            const auto size = pe->OptionalHeader.SizeOfImage;
            return pe->Signature == IMAGE_NT_SIGNATURE && pe->FileHeader.Machine == IMAGE_FILE_MACHINE_AMD64 &&
                   pe->FileHeader.TimeDateStamp == 0x6AF783D4u && (size == legacySize || size == nativeSize) &&
                   fixedLayout(reinterpret_cast<uintptr_t>(image));
        });
    }

    // Same handle generation and publication checks as VISE
    // map_blip_handles_in_category. Re-resolve the pool for every update.
    static LiveMapPool open(void* image, uint32_t version) {
        if (!supported(image, version)) return {};
        return runGuardedSeh([&]() -> LiveMapPool {
            LiveMapPool a;
            a.fixedTable = reinterpret_cast<uintptr_t>(image) + fixedTableRva;
            a.address = reinterpret_cast<const uint8_t* const volatile*>(static_cast<uint8_t*>(image) + rva);
            a.pool = *a.address;
            if (!a.pool || *reinterpret_cast<const uint32_t*>(a.pool + 8) != stride) return {};
            a.slots = *reinterpret_cast<uint8_t* const*>(a.pool);
            a.count = *reinterpret_cast<const uint32_t*>(a.pool + 0x0C);
            a.flags = *reinterpret_cast<const uint32_t* const*>(a.pool + 0x28);
            a.mask = *reinterpret_cast<const uint32_t*>(a.pool + 0x30);
            if (a.slots && a.flags && a.count == 3300 && *a.address == a.pool) return a;
            return {};
        });
    }

    bool stillCurrent() const {
        return address && *address == pool &&
               *reinterpret_cast<uint8_t* const volatile*>(pool) == slots &&
               *reinterpret_cast<const uint32_t* const volatile*>(pool + 0x28) == flags;
    }

    // Called only for an owned slot, inside the caller's exception guard.
    uint8_t* fixedXY(uint8_t* p) const {
        auto* loc = *reinterpret_cast<uint8_t* const volatile*>(p + 0xB0);
        if (!fixedTable || !loc || (reinterpret_cast<uintptr_t>(loc) & 15)) return nullptr;
        return *reinterpret_cast<const volatile uintptr_t*>(loc) == fixedTable ? loc + 0x10 : nullptr;
    }

    uint8_t* owned(uint32_t handle, uint32_t style) const {
        const uint32_t i = handle >> 8;
        if (!handle || !style || i >= count || !stillCurrent()) return nullptr;
        const uint32_t f = static_cast<const volatile uint32_t*>(flags)[i];
        if ((mask & ~f) || (f >> 31) || (f >> 24) != (handle & 255)) return nullptr;
        auto* p = slots + stride * i;
        if ((reinterpret_cast<uintptr_t>(p) & 7) || *reinterpret_cast<volatile uint32_t*>(p + 0x140) != handle ||
            p[0x14A] || !(p[0x114] & 1) ||
            *reinterpret_cast<const uint32_t*>(p + 0x88) != style) return nullptr;
        return p;
    }
};

struct LiveMapPin {
    struct Pair { float a, b; };
    using Bits = int64_t;
    using Word32 = int32_t;
    static_assert(sizeof(Bits) == sizeof(Pair), "Bits must be 64-bit to match two floats");
    static_assert(sizeof(Word32) == sizeof(float), "Word32 must be 32-bit to match one float");

    // Cross-platform 32/64-bit atomic compare-exchange so Linux LP64 writes exact 4/8-byte game slots.
    static Word32 cas32(volatile Word32* p, Word32 next, Word32 expected) {
#ifdef _WIN32
        static_assert(sizeof(LONG) == sizeof(Word32), "Windows LONG must be 32-bit");
        return static_cast<Word32>(InterlockedCompareExchange(
            reinterpret_cast<volatile LONG*>(p), static_cast<LONG>(next), static_cast<LONG>(expected)));
#else
        __atomic_compare_exchange_n(p, &expected, next, false, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST);
        return expected;
#endif
    }
    static Bits cas64(volatile Bits* p, Bits next, Bits expected) {
#ifdef _WIN32
        static_assert(sizeof(LONG64) == sizeof(Bits), "Windows LONG64 must be 64-bit");
        return static_cast<Bits>(InterlockedCompareExchange64(
            reinterpret_cast<volatile LONG64*>(p), static_cast<LONG64>(next), static_cast<LONG64>(expected)));
#else
        __atomic_compare_exchange_n(p, &expected, next, false, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST);
        return expected;
#endif
    }

    static Bits bits(float a, float b) { return std::bit_cast<Bits>(Pair{a, b}); }
    static Bits load(uint8_t* p) { return *reinterpret_cast<volatile Bits*>(p); }
    static bool replace(uint8_t* p, Bits from, Bits to) {
        if (from == to) return load(p) == from;
        return cas64(reinterpret_cast<volatile Bits*>(p), to, from) == from;
    }

    double baseX = 0, baseY = 0;
    uint32_t style = 0;
    uintptr_t slot = 0, sprite = 0;
    uint8_t* sourceXY = nullptr;
    uintptr_t originalSprite = 0;
    uint32_t imageKey = 0, originalKey = 0;
    std::shared_ptr<const PinArt> art;
    Bits original = 0, current = 0;
    Bits registeredXY = 0;
    float registeredZ = 0;
    Word32 sourceZ = 0, cachedZ = 0;
    float requested = 1;

    static LiveMapPin pending(uint32_t ourStyle, double wx, double wy, float iconScale, float z) {
        LiveMapPin pin;
        pin.style = ourStyle;
        pin.baseX = wx;
        pin.baseY = wy;
        pin.requested = iconScale;
        pin.registeredZ = z;
        return pin;
    }

    static Word32 heightBits(const uint8_t* xyz) {
        return *reinterpret_cast<const volatile Word32*>(xyz + 8);
    }

    static bool validScales(Bits scales) {
        const auto s = std::bit_cast<Pair>(scales);
        return s.a > 0 && s.a <= 8 && s.b > 0 && s.b <= 8;
    }

    // Only the custom style returned by this plugin for this ADD is eligible.
    // Check both the fixed location and the map's cached XYZ against ADD.
    bool bind(const LiveMapPool& pool, int handle, uint32_t ourStyle, float x, float y,
              double wx, double wy, float iconScale, float z) {
        return runGuardedSeh([&]() -> bool {
            auto* p = pool.owned(handle, ourStyle);
            if (!p || load(p + 0xD0) != bits(x, y) || !std::isfinite(wx) || !std::isfinite(wy) ||
                !(iconScale >= 0.5f && iconScale <= 2.0f)) return false;
            auto* source = pool.fixedXY(p);
            const auto height = std::bit_cast<Word32>(z);
            if (!source || load(source) != bits(x, y) || !std::isfinite(z) ||
                heightBits(source) != height || heightBits(p + 0xD0) != height) return false;
            const auto scales = load(p + 0xE8);
            if (!validScales(scales)) return false;
            baseX = wx;
            baseY = wy;
            slot = reinterpret_cast<uintptr_t>(p);
            sourceXY = source;
            sprite = originalSprite = *reinterpret_cast<const uintptr_t*>(p + 0xE0);
            imageKey = originalKey = *reinterpret_cast<const uint32_t*>(p + 0x100);
            original = current = scales;
            registeredXY = bits(x, y);
            registeredZ = z;
            sourceZ = cachedZ = height;
            requested = iconScale;
            style = ourStyle;
            return true;
        });
    }

    // The title's primary record carries the secondary key at +5C. A
    // variant's key comes from VISE, independently of its revision number.
    static bool matches(uintptr_t record, uint32_t key) {
        if (!record || (record & 15) || !key) return false;
        return runGuardedSeh([&]() -> bool {
            return *reinterpret_cast<const uint32_t*>(record + 0x5C) == key;
        });
    }

    // Only the ordinary, named sprite uses VISE 1.0's standard revision bank.
    static bool validBase(uintptr_t record, uint32_t revision) {
        return revision && revision <= 256 && matches(record, 0x4D535092u + revision - 1);
    }

    // The display cache may still hold ADD's XY. The fixed location must
    // match our last edit exactly, even if the cached pair looks right.
    bool knownXY(Bits actual, float x, float y) const {
        return actual == bits(x, y) || (slot && actual == registeredXY);
    }

    bool sameLocation(const LiveMapPool& pool, uint8_t* p, float x, float y) const {
        return sourceXY && pool.fixedXY(p) == sourceXY && load(sourceXY) == bits(x, y) &&
               heightBits(sourceXY) == sourceZ;
    }

    static bool validReplacement(const PausePin& pin, const PinArt* art, const MapPinView& view) {
        return art && view.pauseMap && view.visible && std::isfinite(pin.x) && std::isfinite(pin.y) &&
               std::abs(pin.x) <= 22000 && std::abs(pin.y) <= 22000;
    }

    bool validView(const MapPinView& view) const {
        return style && (!view.mapZ || (view.pauseMap && std::isfinite(*view.mapZ))) &&
               std::isfinite(view.dx) && std::isfinite(view.dy) &&
               std::abs(view.dx) <= 500 && std::abs(view.dy) <= 500 && view.scale > 0 && view.scale <= 4;
    }

    struct Display {
        uintptr_t picture;
        uint32_t key;
        Bits scales;
        bool park;
    };

    // Scale zero hides the artwork but leaves the game's named selector
    // target at the same XY. While the map is open, keep hidden targets
    // beyond the calibrated map tile. Use distinct finite points per slot.
    static Pair hiddenPosition(uint32_t handle) {
        const auto index = handle >> 8;
        return {24576.f + 32.f * (index % 64), 24576.f + 32.f * (index / 64)};
    }

    static const PinArt::Picture& displayPicture(const PinArt& images, const MapPinView& view,
                                                 int index, bool replacement) {
        const bool done = (index & 1) != 0;
        int selected = index;
        if ((replacement || images.parentRevision) && !images.pictureFor(view.atlas, index).record) {
            // Fade steps are optional. Stay on this exact category, sheet
            // and collection state, even while the remaining pictures load.
            const int rest = 6 + int(done);
            selected = index >= 4 && images.pictureFor(view.atlas, rest).record ? rest : int(done);
        }
        return images.pictureFor(view.atlas, selected);
    }

    // Both fields identify the same image. Never substitute another theme
    // or leak a collected marker onto the radar if a variant is missing.
    bool selectPicture(const MapPinView& view, bool done, bool verified, Display& next, bool& checked,
                       const PinArt* replacement) const {
        if (!verified || view.atlas >= IconFamily::sheets) return false;
        const int index = 2 * std::clamp(view.fade, 0, 3) + int(done);
        if (!replacement && !art->parentRevision && view.atlas == art->initial && !index) return true;
        const auto& images = replacement ? *replacement : *art;
        const auto& choice = displayPicture(images, view, index, replacement != nullptr);
        if (!choice.revision || !matches(choice.record, choice.key)) return false;
        next.picture = choice.record;
        next.key = choice.key;
        checked = done;
        return true;
    }

    // A single handle can belong to both layers. The radar always shows
    // the uncollected selection (or a waypoint-targeted pin), even when the pause overlay is disabled.
    static bool visibleOnEitherMap(const MapPinView& view, bool done, bool nearest, bool targeted = false) {
        return targeted || (done ? (view.visible && view.showCollected) : (view.visible || nearest));
    }

    bool hasValidArt() const {
        return art && art->baseKey == originalKey && originalKey - 0x4D535052u < 64 &&
               validBase(originalSprite, art->parentRevision ? art->parentRevision : art->pictures[0].revision);
    }

    bool prepareDisplay(MapPinView view, bool done, bool nearest, Display& next,
                        const PinArt* replacement = nullptr, bool targeted = false) const {
        const auto size = std::bit_cast<Pair>(original);
        const bool full = view.visible;
        if (!full) view.fade = 0;
        view.visible = visibleOnEitherMap(view, done, nearest, targeted);
        next.picture = originalSprite;
        next.key = originalKey;
        bool checked = false;
        const bool verified = hasValidArt();
        if (sprite != originalSprite && !verified) return false;
        const bool overlayDrawn = view.visible && full && view.useOverlayAlpha;
        if (overlayDrawn) {
            view.visible = false;
        } else if (view.visible && view.atlas >= 0) {
            view.visible = selectPicture(view, done, verified, next, checked, replacement);
        }
        const float ratio = view.scale / requested * (done && !checked ? .65f : 1.f);
        next.scales = view.visible ? bits(size.a * ratio, size.b * ratio) : bits(0, 0);
        next.park = view.pauseMap && !view.visible && !overlayDrawn;
        return true;
    }

    // Called within applyDisplay's exception guard. Recheck ownership around
    // writes because the game may recycle a handle between operations.
    uint8_t* checkedSlot(const LiveMapPool& pool, int handle) const {
        auto* p = pool.owned(handle, style);
        if (!p || reinterpret_cast<uintptr_t>(p) != slot) return nullptr;
        if (*reinterpret_cast<const uintptr_t*>(p + 0xE0) != sprite ||
            *reinterpret_cast<const uint32_t*>(p + 0x100) != imageKey) return nullptr;
        if (load(p + 0xE8) != current) return nullptr;
        return p;
    }

    bool updatePicture(const LiveMapPool& pool, int handle, uint8_t* p, Bits xy, const Display& next) {
        // The game stores both the image ID (+100) and the resolved
        // picture (+E0). Changing just the latter leaves the old ID live.
        if (sprite == next.picture && next.key == imageKey) return true;
        auto* key = reinterpret_cast<volatile Word32*>(p + 0x100);
        if (pool.owned(handle, style) != p || load(p + 0xD0) != xy ||
            !replace(p + 0xE0, static_cast<Bits>(sprite), static_cast<Bits>(next.picture))) return false;
        if (pool.owned(handle, style) != p) return false;
        if (uint32_t(cas32(key, Word32(next.key), Word32(imageKey))) != imageKey) {
            if (pool.owned(handle, style) == p)
                replace(p + 0xE0, static_cast<Bits>(next.picture), static_cast<Bits>(sprite));
            return false;
        }
        sprite = next.picture;
        imageKey = next.key;
        return true;
    }

    bool updateScales(const LiveMapPool& pool, int handle, uint8_t* p, Bits xy, Bits next) {
        if (pool.owned(handle, style) != p || load(p + 0xD0) != xy ||
            *reinterpret_cast<const uintptr_t*>(p + 0xE0) != sprite ||
            *reinterpret_cast<const uint32_t*>(p + 0x100) != imageKey || !replace(p + 0xE8, current, next)) return false;
        current = next;
        return true;
    }

    // A coordinate pin is created at the player's altitude for the radar. On
    // the tilted map that puts distant icons in the air. Change just Z in both
    // copies, never W. Remember each successful write if a refresh interrupts us.
    bool moveHeight(const LiveMapPool& pool, int handle, uint8_t* p, float x, float y, Word32 height) {
        const auto cached = heightBits(p + 0xD0);
        // movePin also validates the fixed XYZ before any XY or artwork change.
        if (height == sourceZ && height == cachedZ) return cached == height;
        if ((cached != cachedZ && cached != sourceZ) || !knownXY(load(p + 0xD0), x, y) ||
            pool.owned(handle, style) != p || !sameLocation(pool, p, x, y)) return false;
        auto* fixed = reinterpret_cast<volatile Word32*>(sourceXY + 8);
        if (cas32(fixed, height, sourceZ) != sourceZ) return false;
        sourceZ = height;
        if (pool.owned(handle, style) != p || !sameLocation(pool, p, x, y)) return false;
        auto* display = reinterpret_cast<volatile Word32*>(p + 0xD8);
        const auto before = cas32(display, height, cached);
        if (before != cached && before != height) return false;
        cachedZ = height;
        return true;
    }

    // The game refreshes +D0 from the fixed location even in pause. Move
    // the source first, then catch the cache up if needed.
    bool movePin(const LiveMapPool& pool, int handle, uint8_t* p, float& x, float& y, float nx, float ny) {
        const auto cached = load(p + 0xD0);
        const auto xy = bits(nx, ny);
        if (!knownXY(cached, x, y) || !sameLocation(pool, p, x, y)) return false;
        if (cached == xy && xy == bits(x, y)) return true;
        if (pool.owned(handle, style) != p || pool.fixedXY(p) != sourceXY ||
            !replace(sourceXY, bits(x, y), xy)) return false;
        // GET_BLIP_COORDS now returns this pair, even if the cache or an
        // artwork change needs a retry. Keep validation and cleanup in sync.
        x = nx;
        y = ny;
        if (pool.owned(handle, style) != p || !sameLocation(pool, p, x, y)) return false;
        return replace(p + 0xD0, cached, xy) || load(p + 0xD0) == xy;
    }

    bool applyDisplay(const LiveMapPool& pool, int handle, float& x, float& y, float nx, float ny, float nz,
                      const Display& next) {
        return runGuardedSeh([&]() -> bool {
            auto* p = checkedSlot(pool, handle);
            if (!p) return false;
            if (!moveHeight(pool, handle, p, x, y, std::bit_cast<Word32>(nz))) return false;
            if (!movePin(pool, handle, p, x, y, nx, ny)) return false;
            const auto xy = bits(nx, ny);
            if (!updatePicture(pool, handle, p, xy, next)) return false;
            if (!updateScales(pool, handle, p, xy, next.scales)) return false;
            return true;
        });
    }

    // A fade never moves a pin or changes its size. Check the same ownership,
    // image, scale and fixed-location invariants as a regular display update.
    bool fadePicture(const LiveMapPool& pool, int handle, float x, float y, const MapPinView& view,
                     bool done, const PinArt* replacement) {
        if (!current || !slot || !validView(view) || !view.visible || !view.pauseMap ||
            view.useOverlayAlpha || view.atlas < 0 || (done && !view.showCollected)) return false;
        Display next{originalSprite, originalKey, current, false};
        bool checked = false;
        if (!selectPicture(view, done, hasValidArt(), next, checked, replacement)) return false;
        return runGuardedSeh([&]() -> bool {
            auto* p = checkedSlot(pool, handle);
            if (!p || !sameLocation(pool, p, x, y)) return false;
            const auto xy = load(p + 0xD0);
            if (!knownXY(xy, x, y)) return false;
            return updatePicture(pool, handle, p, xy, next);
        });
    }

    bool update(const LiveMapPool& pool, int handle, float& x, float& y, MapPinView view,
                bool done = false, bool nearest = false,
                const PausePin* shown = nullptr, const PinArt* replacement = nullptr,
                bool targeted = false) {
        if (!validView(view)) return false;
        if (shown && !validReplacement(*shown, replacement, view)) return false;
        // ADD can return before the entry is published. Only retry the exact
        // original registration, never rebind a previously accepted pin.
        if (!slot && !bind(pool, handle, style, x, y, baseX, baseY, requested, registeredZ)) return false;
        Display next;
        if (!prepareDisplay(view, done, nearest, next, replacement, targeted)) return false;
        const Pair xy = next.park ? hiddenPosition(handle)
                                  : Pair{static_cast<float>((shown ? shown->x : baseX) + view.dx),
                                         static_cast<float>((shown ? shown->y : baseY) + view.dy)};
        return applyDisplay(pool, handle, x, y, xy.a, xy.b, view.mapZ.value_or(registeredZ), next);
    }
};
} // namespace lmap
