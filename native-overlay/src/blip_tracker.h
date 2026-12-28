#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>
#include "shared_state.h"
#include "vicehook_dyn.h"

namespace lmap {

// Script-thread only. VISE can dispatch successive ticks under different game scripts.
// As in VISE's game_ui.luau, GET_BLIP_COORDS works across scripts but both
// DOES_BLIP_EXIST and REMOVE_BLIP are scoped to the script that created the blip.
class BlipTracker {
    struct Handle {
        int id = 0;
        bool missed = false;
        bool deferred = false;
    };
    struct Entry {
        uint64_t marker, appearance;
        float x, y;
        Handle pin, area;
        bool leaving;
        uint32_t style;  // the mod's own (vise_icons.h), or 0
    };
    std::vector<Entry> entries;
    unsigned deferredLogs = 0, clearedLogs = 0, reusedLogs = 0;

    // A nonzero handle is still reserved on an inconclusive read. Only a
    // confirmed match may be removed. These are stationary coordinate blips.
    bool locate(Handle& h, const Entry& e) {
        if (!h.id) return false;
        const auto id = static_cast<uint64_t>(static_cast<uint32_t>(h.id));
        const auto pos = vh::invoke<vh::Vector3>(vh::natives::ID_GET_BLIP_COORDS, id);
        if (!std::isfinite(pos.x) || !std::isfinite(pos.y) || !std::isfinite(pos.z)) {
            h.missed = false;
            return false;
        }
        if (pos.x == 0 && pos.y == 0 && pos.z == 0) {
            if (vh::invoke<bool>(vh::natives::ID_DOES_BLIP_EXIST, id)) {
                h.missed = false;
                // A failed coordinate call may also return the origin. Keep
                // a known live pin until its position can be verified.
                return e.x == 0 && e.y == 0;
            }
            // ViceHook also returns zeros on a failed native call. Confirm
            // absence on a second tick before releasing the marker slot.
            if (h.missed) h.id = 0;
            h.missed = true;
            return false;
        }
        h.missed = false;
        if (std::abs(pos.x - e.x) > 1.0f || std::abs(pos.y - e.y) > 1.0f) {
            if (reusedLogs++ < 2)
                vh::log("Minimap blips: handle %d changed XY (%.1f, %.1f) -> (%.1f, %.1f), leaving it alone",
                        h.id, e.x, e.y, pos.x, pos.y);
            h.id = 0;  // handle reassigned elsewhere, never remove its new owner
            return false;
        }
        return true;
    }

    void remove(Handle& h, const Entry& e) {
        if (!locate(h, e)) return;
        alignas(16) int32_t slot[4] = {h.id};
        vh::invoke<void>(vh::natives::ID_REMOVE_BLIP, reinterpret_cast<uint64_t>(slot));
        if (slot[0] == 0) {
            if (h.deferred && clearedLogs++ < 3)
                vh::log("Minimap blips: removal of %d succeeded on retry", h.id);
            h.id = 0;
        } else if (!h.deferred) {
            if (deferredLogs++ < 3)
                vh::log("Minimap blips: removal of %d deferred until owner runs", h.id);
            h.deferred = true;
        }
    }

public:
    void track(uint64_t marker, uint64_t appearance, const vh::Vector3& pos, int pin, int area = 0,
               uint32_t ownStyle = 0) {
        if (!pin && !area) return;
        // ADD can recycle a handle during a save change. Cancel obsolete
        // removals even when the new marker happens to be at the same spot.
        for (auto& e : entries) {
            if (e.pin.id && (e.pin.id == pin || e.pin.id == area)) {
                e.pin = {};
                e.leaving = true;
            }
            if (e.area.id == pin || e.area.id == area) e.area = {};
        }
        entries.push_back({marker, appearance, pos.x, pos.y, {pin}, {area}, !pin, ownStyle});
    }

    void retireAll() {
        for (auto& e : entries) e.leaving = true;
    }

    // Once per publication, including the empty list sent when switched off.
    // When `moveCoords` is provided (MAP::SET_BLIP_COORDS), a live pin whose appearance changed only because
    // its coordinates moved (e.g. Path-3 runtime 3D snap) is moved in place immediately on the same tick!
    template <class MoveFn>
    void refresh(const std::vector<SharedBridge::MinimapTarget>& targets, MoveFn&& moveCoords) {
        for (auto& e : entries) {
            if (e.leaving) continue;
            const auto exact = std::find_if(targets.begin(), targets.end(), [&](const auto& t) {
                return t.markerId == e.marker && t.id == e.appearance;
            });
            if (exact != targets.end()) {
                locate(e.pin, e);
                if (!e.pin.id) e.leaving = true;  // e.g. the game loaded another save
                continue;
            }
            const auto sameMarker = std::find_if(targets.begin(), targets.end(), [&](const auto& t) {
                return t.markerId == e.marker;
            });
            if (sameMarker != targets.end() && e.pin.id && !e.area.id && sameMarker->radius <= 0.0f &&
                locate(e.pin, e) && moveCoords(e.pin.id, *sameMarker, e.style)) {
                e.x = static_cast<float>(sameMarker->wx);
                e.y = static_cast<float>(sameMarker->wy);
                e.appearance = sameMarker->id;
                continue;
            }
            e.leaving = true;
        }
    }

    void refresh(const std::vector<SharedBridge::MinimapTarget>& targets) {
        refresh(targets, [](int, const SharedBridge::MinimapTarget&, uint32_t) { return false; });
    }

    // Run every valid tick, even with no new list, in catalog mode or after
    // creation was disabled. A search circle has its own removal result.
    void retryRemovals() {
        for (auto& e : entries) {
            if (!e.leaving) continue;
            remove(e.pin, e);
            remove(e.area, e);
        }
        std::erase_if(entries, [](const Entry& e) { return !e.pin.id && !e.area.id; });
    }

    bool occupied(uint64_t marker) const {
        // A pending removal blocks re-creation even across theme changes.
        return std::any_of(entries.begin(), entries.end(), [marker](const Entry& e) { return e.marker == marker; });
    }

    // A pin that draws this style may still be on the map, even one waiting for its removal.
    bool usesStyle(uint32_t style) const {
        return style && std::any_of(entries.begin(), entries.end(), [style](const Entry& e) { return e.pin.id && e.style == style; });
    }

    // The pause map only hides its own icons when the game has active pins.
    int liveCount() const {
        return static_cast<int>(std::count_if(entries.begin(), entries.end(), [](const Entry& e) {
            return !e.leaving && e.pin.id != 0;
        }));
    }

    bool empty() const { return entries.empty(); }
};

}  // namespace lmap
