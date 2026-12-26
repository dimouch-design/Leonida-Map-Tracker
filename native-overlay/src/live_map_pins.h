#pragma once
#include <windows.h>
#include <bit>
#include <cmath>
#include <cstdint>
#include <memory>
#include "game_build.h"
#include "pin_art.h"

namespace lmap {

// Script ticks stop in the pause menu. Retain the game's coordinate blips and
// change only display fields of our own VISE pins. Never call natives
// from the window thread or change a slot's allocation, style or publication.
struct MapPinView {
    // Full pause-map layer only. Nearby gameplay blips have a separate set.
    bool visible = true;
    double dx = 0, dy = 0;
    float scale = 1;
    bool showCollected = false;
    int fade = 0;
    int atlas = -1;
    bool useOverlayAlpha = false;
    bool operator==(const MapPinView&) const = default;
};

#ifdef _WIN32
struct LiveMapPool {
    static constexpr uintptr_t rva = 0x7BC6828;
    static constexpr size_t stride = 0x150;
    const uint8_t* const volatile* address = nullptr;
    const uint8_t* pool = nullptr;
    uint8_t* slots = nullptr;
    const uint32_t* flags = nullptr;
    uint32_t count = 0, mask = 0;

    static bool supported(void* image, uint32_t version) {
        if (!image || version != kKnownGameBuild) return false;
        __try {
            const auto* dos = static_cast<const IMAGE_DOS_HEADER*>(image);
            if (dos->e_magic != IMAGE_DOS_SIGNATURE || dos->e_lfanew < 0x40 || dos->e_lfanew > 0x1000) return false;
            const auto* pe = reinterpret_cast<const IMAGE_NT_HEADERS64*>(static_cast<const uint8_t*>(image) + dos->e_lfanew);
            return pe->Signature == IMAGE_NT_SIGNATURE && pe->FileHeader.Machine == IMAGE_FILE_MACHINE_AMD64 &&
                   pe->FileHeader.TimeDateStamp == 0x6AF783D4 && pe->OptionalHeader.SizeOfImage == 184995840;
        } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
    }

    // Same handle generation and publication checks as VISE
    // map_blip_handles_in_category. Re-resolve the pool for every update.
    static LiveMapPool open(void* image, uint32_t version) {
        if (!supported(image, version)) return {};
        __try {
            LiveMapPool a;
            a.address = reinterpret_cast<const uint8_t* const volatile*>(static_cast<uint8_t*>(image) + rva);
            a.pool = *a.address;
            if (!a.pool || *reinterpret_cast<const uint32_t*>(a.pool + 8) != stride) return {};
            a.slots = *reinterpret_cast<uint8_t* const*>(a.pool);
            a.count = *reinterpret_cast<const uint32_t*>(a.pool + 0x0C);
            a.flags = *reinterpret_cast<const uint32_t* const*>(a.pool + 0x28);
            a.mask = *reinterpret_cast<const uint32_t*>(a.pool + 0x30);
            if (a.slots && a.flags && a.count == 3300 && *a.address == a.pool) return a;
        } __except (EXCEPTION_EXECUTE_HANDLER) {}
        return {};
    }

    bool stillCurrent() const {
        return address && *address == pool &&
               *reinterpret_cast<uint8_t* const volatile*>(pool) == slots &&
               *reinterpret_cast<const uint32_t* const volatile*>(pool + 0x28) == flags;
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
    using Bits = LONG64;
    static Bits bits(float a, float b) { return std::bit_cast<Bits>(Pair{a, b}); }
    static Bits load(uint8_t* p) { return *reinterpret_cast<volatile Bits*>(p); }
    static bool replace(uint8_t* p, Bits from, Bits to) {
        if (from == to) return load(p) == from;
        return InterlockedCompareExchange64(reinterpret_cast<volatile Bits*>(p), to, from) == from;
    }

    double baseX = 0, baseY = 0;
    uint32_t style = 0;
    uintptr_t slot = 0, sprite = 0;
    uintptr_t originalSprite = 0;
    uint32_t imageKey = 0, originalKey = 0;
    std::shared_ptr<const PinArt> art;
    Bits original = 0, current = 0;
    Bits registeredXY = 0;
    float requested = 1;

    static LiveMapPin pending(uint32_t ourStyle, double wx, double wy, float iconScale) {
        LiveMapPin pin;
        pin.style = ourStyle;
        pin.baseX = wx;
        pin.baseY = wy;
        pin.requested = iconScale;
        return pin;
    }

    // Only the custom style returned by this plugin for this ADD is eligible.
    // 1.0.2.1 holds world XY at +D0 and the map/radar scales at +E8.
    bool bind(const LiveMapPool& pool, int handle, uint32_t ourStyle, float x, float y,
              double wx, double wy, float iconScale) {
        __try {
            auto* p = pool.owned(handle, ourStyle);
            if (!p || load(p + 0xD0) != bits(x, y) || !std::isfinite(wx) || !std::isfinite(wy) ||
                !(iconScale >= 0.5f && iconScale <= 2.0f)) return false;
            const auto scales = load(p + 0xE8);
            const auto s = std::bit_cast<Pair>(scales);
            if (!(s.a > 0 && s.a <= 8 && s.b > 0 && s.b <= 8)) return false;
            baseX = wx;
            baseY = wy;
            slot = reinterpret_cast<uintptr_t>(p);
            sprite = originalSprite = *reinterpret_cast<const uintptr_t*>(p + 0xE0);
            imageKey = originalKey = *reinterpret_cast<const uint32_t*>(p + 0x100);
            original = current = scales;
            registeredXY = bits(x, y);
            requested = iconScale;
            style = ourStyle;
            return true;
        } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
    }

    // The title's primary record carries the secondary key at +5C. A
    // variant's key comes from VISE, independently of its revision number.
    static bool matches(uintptr_t record, uint32_t key) {
        if (!record || (record & 15) || !key) return false;
        __try {
            return *reinterpret_cast<const uint32_t*>(record + 0x5C) == key;
        } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
    }

    // Only the ordinary, named sprite uses VISE 1.0's standard revision bank.
    static bool validBase(uintptr_t record, uint32_t revision) {
        return revision && revision <= 256 && matches(record, 0x4D535092u + revision - 1);
    }

    // On resume the engine can publish the original position again. Accept
    // exactly that pair or the last edit, never a partial or arbitrary move.
    bool knownXY(Bits actual, float x, float y) const {
        return actual == bits(x, y) || (slot && actual == registeredXY);
    }

    bool validView(const MapPinView& view) const {
        return style && std::isfinite(view.dx) && std::isfinite(view.dy) &&
               std::abs(view.dx) <= 500 && std::abs(view.dy) <= 500 && view.scale > 0 && view.scale <= 4;
    }

    struct Display {
        uintptr_t picture;
        uint32_t key;
        Bits scales;
    };

    // Both fields identify the same image. Never substitute another theme
    // or leak a collected marker onto the radar if a variant is missing.
    bool selectPicture(const MapPinView& view, bool done, bool verified, Display& next, bool& checked) const {
        if (!verified || view.atlas >= IconFamily::sheets) return false;
        const int index = 2 * std::clamp(view.fade, 0, 3) + int(done);
        if (view.atlas == art->initial && !index) return true;
        const auto& choice = art->pictureFor(view.atlas, index);
        if (!choice.revision || !matches(choice.record, choice.key)) return false;
        next.picture = choice.record;
        next.key = choice.key;
        checked = done;
        return true;
    }

    // A single handle can belong to both layers. The radar always shows
    // the uncollected selection, even when the pause overlay is disabled.
    static bool visibleOnEitherMap(const MapPinView& view, bool done, bool nearest) {
        return done ? (view.visible && view.showCollected) : (view.visible || nearest);
    }

    bool hasValidArt() const {
        return art && art->baseKey == originalKey && originalKey - 0x4D535052u < 64 &&
               validBase(originalSprite, art->pictures[0].revision);
    }

    bool prepareDisplay(MapPinView view, bool done, bool nearest, Display& next, const char** why) const {
        const auto size = std::bit_cast<Pair>(original);
        const bool full = view.visible;
        if (!full) view.fade = 0;
        view.visible = visibleOnEitherMap(view, done, nearest);
        next.picture = originalSprite;
        next.key = originalKey;
        bool checked = false;
        const bool verified = hasValidArt();
        if (why) *why = "art";
        if (sprite != originalSprite && !verified) return false;
        if (view.visible && full && view.useOverlayAlpha) {
            view.visible = false;
        } else if (view.visible && view.atlas >= 0) {
            view.visible = selectPicture(view, done, verified, next, checked);
        }
        const float ratio = view.scale / requested * (done && !checked ? .65f : 1.f);
        next.scales = view.visible ? bits(size.a * ratio, size.b * ratio) : bits(0, 0);
        return true;
    }

    // Called within applyDisplay's exception guard. Recheck ownership around
    // writes because the game may recycle a handle between operations.
    uint8_t* checkedSlot(const LiveMapPool& pool, int handle, const char** why) const {
        if (why) *why = "ownership";
        auto* p = pool.owned(handle, style);
        if (!p || reinterpret_cast<uintptr_t>(p) != slot) return nullptr;
        if (why) *why = "image";
        if (*reinterpret_cast<const uintptr_t*>(p + 0xE0) != sprite ||
            *reinterpret_cast<const uint32_t*>(p + 0x100) != imageKey) return nullptr;
        if (why) *why = "scale";
        if (load(p + 0xE8) != current) return nullptr;
        return p;
    }

    bool updatePicture(const LiveMapPool& pool, int handle, uint8_t* p, Bits xy, const Display& next) {
        // The game stores both the image ID (+100) and the resolved
        // picture (+E0). Changing just the latter leaves the old ID live.
        if (sprite == next.picture && next.key == imageKey) return true;
        auto* key = reinterpret_cast<volatile LONG*>(p + 0x100);
        if (pool.owned(handle, style) != p || load(p + 0xD0) != xy ||
            !replace(p + 0xE0, static_cast<Bits>(sprite), static_cast<Bits>(next.picture))) return false;
        if (pool.owned(handle, style) != p) return false;
        if (uint32_t(InterlockedCompareExchange(key, LONG(next.key), LONG(imageKey))) != imageKey) {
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

    bool applyDisplay(const LiveMapPool& pool, int handle, float& x, float& y, float nx, float ny,
                      const Display& next, const char** why) {
        __try {
            auto* p = checkedSlot(pool, handle, why);
            if (!p) return false;
            if (why) *why = "position";
            const auto prior = load(p + 0xD0);
            const auto xy = bits(nx, ny);
            if (!knownXY(prior, x, y) || !replace(p + 0xD0, prior, xy)) return false;
            if (why) *why = "concurrent edit";
            // Keep the tracker in sync even if a separate scale change was rejected.
            x = nx;
            y = ny;
            if (!updatePicture(pool, handle, p, xy, next)) return false;
            if (!updateScales(pool, handle, p, xy, next.scales)) return false;
            if (why) *why = nullptr;
            return true;
        } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
    }

    bool update(const LiveMapPool& pool, int handle, float& x, float& y, MapPinView view,
                bool done = false, bool nearest = false, const char** why = nullptr) {
        if (why) *why = "view";
        if (!validView(view)) return false;
        // ADD can return before the entry is published. Only retry the exact
        // original registration, never rebind a previously accepted pin.
        if (why) *why = "publication";
        if (!slot && !bind(pool, handle, style, x, y, baseX, baseY, requested)) return false;
        const float nx = static_cast<float>(baseX + view.dx), ny = static_cast<float>(baseY + view.dy);
        Display next;
        if (!prepareDisplay(view, done, nearest, next, why)) return false;
        return applyDisplay(pool, handle, x, y, nx, ny, next, why);
    }
};
#else
// PengVIn has no Windows variant export or compatible title record layout.
struct LiveMapPool {
    static bool supported(void*, uint32_t) { return false; }
    static LiveMapPool open(void*, uint32_t) { return {}; }
};
struct LiveMapPin {
    uint32_t style = 0, imageKey = 0, originalKey = 0;
    uintptr_t slot = 0, current = 0;
    std::shared_ptr<const PinArt> art;
    static LiveMapPin pending(uint32_t, double, double, float) { return {}; }
    bool update(const LiveMapPool&, int, float&, float&, MapPinView, bool, bool, const char** = nullptr) {
        return false;
    }
};
#endif
} // namespace lmap
