#pragma once
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <iterator>
#include <list>
#include <unordered_map>
#include <vector>
#include "shared_state.h"
#include "vicehook_dyn.h"

namespace lmap {

// Only present() may run on the overlay thread, serialized with the script's
// blip section. VISE can dispatch successive ticks under different game scripts.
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
        // Keep ADD's coordinates separate from the current calibrated pair.
        const float addX, addY;
        float displayX, displayY;
        Handle pin, area;
        bool leaving = false;
        bool areaFirst = false;
        LiveMapPin live;
        uint32_t style = 0;
    };
    // Keep references stable across additions and removals. The two indexes
    // avoid a scan per ADD, even when replacing a full map's worth of pins.
    using Iterator = std::list<Entry>::iterator;
    std::list<Entry> entries;
    Iterator nextCheck = entries.end();
    std::deque<Iterator> pending;
    std::unordered_map<int, Iterator> handles;
    std::unordered_map<uint64_t, size_t> reservations;
    LiveMapPool lastPool{};
    unsigned deferredLogs = 0, clearedLogs = 0, reusedLogs = 0;

    void retire(Iterator it) {
        if (it->leaving) return;
        pending.push_back(it);
        it->leaving = true;
    }

    void release(Handle& h) {
        handles.erase(h.id);
        h.id = 0;
    }

    // ADD can recycle a handle during a save change, even at the same XY.
    // Cancel only that handle. The other half may still need removal.
    void detachReused(int id) {
        auto found = handles.find(id);
        if (found == handles.end()) return;
        auto it = found->second;
        if (it->pin.id == id) {
            release(it->pin);
            retire(it);
        } else {
            release(it->area);
        }
    }

#ifdef _WIN32
    // Called inside confirmMovedPin's exception guard. A missing pool or
    // interrupted publication is not positive evidence of handle reuse.
    static bool slotReused(const LiveMapPool& pool, uint32_t id, const Entry& e) {
        const auto i = id >> 8;
        if (!pool.address || *pool.address != pool.pool || i >= pool.count ||
            *reinterpret_cast<uint8_t* const volatile*>(pool.pool) != pool.slots ||
            *reinterpret_cast<const uint32_t* const volatile*>(pool.pool + 0x28) != pool.flags) return false;
        const auto flags = static_cast<const volatile uint32_t*>(pool.flags)[i];
        if ((flags >> 31) || (pool.mask & ~flags)) return false;
        const auto* p = pool.slots + i * LiveMapPool::stride;
        const auto style = *reinterpret_cast<const volatile uint32_t*>(p + 0x88);
        return (flags >> 24) != (id & 255) || (style != e.live.style && pool.owned(id, style));
    }
#endif

    // Either XY is plausible after a display edit, but only for the same
    // published pin. The cached pool may have gone away since present().
    bool confirmMovedPin(Handle& h, const Entry& e) {
        if (!e.live.slot) return true;
#ifdef _WIN32
        const auto id = static_cast<uint32_t>(h.id);
        const auto& pool = lastPool;
        __try {
            if (auto* p = pool.owned(id, e.live.style)) {
                return reinterpret_cast<uintptr_t>(p) == e.live.slot &&
                       e.live.sameLocation(pool, p, e.displayX, e.displayY) &&
                       e.live.knownXY(LiveMapPin::load(p + 0xD0), e.displayX, e.displayY);
            }
            if (slotReused(pool, id, e)) release(h);
        } __except (EXCEPTION_EXECUTE_HANDLER) {}
#endif
        return false;
    }

    bool locateAtOrigin(Handle& h, const Entry& e, uint64_t id) {
        if (vh::invoke<bool>(vh::natives::ID_DOES_BLIP_EXIST, id)) {
            h.missed = false;
            // A failed coordinate call may also return the origin. Keep
            // a known live pin until its position can be verified.
            return e.addX == 0 && e.addY == 0 && confirmMovedPin(h, e);
        }
        // ViceHook also returns zeros on a failed native call. Confirm
        // absence on a second tick before releasing the marker slot.
        if (h.missed) release(h);
        h.missed = true;
        return false;
    }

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
        if (pos.x == 0 && pos.y == 0 && pos.z == 0) return locateAtOrigin(h, e, id);
        h.missed = false;
        const auto matches = [&](float x, float y) {
            return std::abs(pos.x - x) <= 1.0f && std::abs(pos.y - y) <= 1.0f;
        };
        if (!matches(e.addX, e.addY) && !matches(e.displayX, e.displayY)) {
            if (reusedLogs++ < 2)
                vh::log("Minimap blips: handle %d changed XY (%.1f, %.1f) -> (%.1f, %.1f), leaving it alone",
                        h.id, e.addX, e.addY, pos.x, pos.y);
            release(h);  // handle reassigned elsewhere, never remove its new owner
            return false;
        }
        return confirmMovedPin(h, e);
    }

    void remove(Handle& h, const Entry& e) {
        if (!locate(h, e)) return;
        alignas(16) int32_t slot[4] = {h.id};
        vh::invoke<void>(vh::natives::ID_REMOVE_BLIP, reinterpret_cast<uint64_t>(slot));
        if (slot[0] == 0) {
            if (h.deferred && clearedLogs++ < 3)
                vh::log("Minimap blips: removal of %d succeeded on retry", h.id);
            release(h);
        } else if (!h.deferred) {
            if (deferredLogs++ < 3)
                vh::log("Minimap blips: removal of %d deferred until owner runs", h.id);
            h.deferred = true;
        }
    }

public:
    BlipTracker() = default;
    BlipTracker(const BlipTracker&) = delete;
    BlipTracker& operator=(const BlipTracker&) = delete;

    void track(uint64_t marker, uint64_t appearance, const vh::Vector3& pos, int pin, int area = 0,
               uint32_t ownStyle = 0, LiveMapPin live = {}) {
        if (!pin && !area) return;
        if (area == pin) area = 0;
        if (pin) detachReused(pin);
        if (area) detachReused(area);
        // A live pin can already be hidden on its first update. The native
        // coordinate query can still return the original ADD position.
        float addX = pos.x, addY = pos.y;
#ifdef _WIN32
        if (pin && !area && live.slot) {
            const auto added = std::bit_cast<LiveMapPin::Pair>(live.registeredXY);
            addX = added.a;
            addY = added.b;
        }
#endif
        entries.push_back({marker, appearance, addX, addY, pos.x, pos.y, {pin}, {area}});
        const auto it = std::prev(entries.end());
        it->style = ownStyle;
        if (pin && !area) it->live = live;
        ++reservations[marker];
        if (pin) handles.emplace(pin, it);
        if (area) handles.emplace(area, it);
        if (!pin) retire(it);
    }

    // A pin can be moved or hidden at ADD, before the first present().
    void rememberPool(const LiveMapPool& pool) {
#ifdef _WIN32
        if (pool.address && pool.pool && pool.flags && pool.slots) lastPool = pool;
#endif
    }

    // No script calls, allocation or changes to the handle lists.
    struct DisplayCounts {
        size_t visible = 0, checks = 0, alternate = 0;
        const char* firstMiss = nullptr;
    };
    size_t present(const LiveMapPool& pool, MapPinView view, size_t& skipped,
                   const std::unordered_set<uint64_t>& collected = {},
                   const std::unordered_set<uint64_t>& nearest = {},
                   DisplayCounts* counts = nullptr,
                   const std::unordered_set<uint64_t>* filtered = nullptr) {
        size_t updated = 0;
        skipped = 0;
        rememberPool(pool);
        for (auto& e : entries) {
            if (!e.pin.id || !e.live.style) continue;
            const bool done = collected.contains(e.marker);
            if (presentPin(e, pool, view, done, nearest, counts, filtered)) {
                ++updated;
                if (counts && e.live.current) {
                    ++counts->visible;
                    if (e.live.imageKey != e.live.originalKey) {
                        ++counts->alternate;
                        if (done) ++counts->checks;
                    }
                }
            } else ++skipped;
        }
        return updated;
    }

    // Both callers hold liveMapMtx. In gameplay only the script applies edits.
    // If publication is delayed or the pool is rebuilding, retry without an
    // extra click. Never relax the handle or data checks on a retry.
    bool flushView(SharedBridge& bridge, uint64_t now) {
        if (!bridge.livePending.load() || now < bridge.liveRetryMs) return false;
        const auto pool = LiveMapPool::open(bridge.gameBase, bridge.gameVersion);
        const auto view = bridge.liveView;
        size_t skipped = 0;
        DisplayCounts counts;
        const auto changed = present(pool, view, skipped, bridge.liveCollected, bridge.liveNearest, &counts,
                                     &bridge.liveFiltered);
        if (shouldLogView(bridge, view, changed, skipped, now)) {
            vh::log("World map: full %s, nearest %zu, visible %zu, checked IDs %zu, alternate IDs %zu, fade %d, skipped %zu, sheet %d%s%s",
                    view.visible ? "on" : "off", bridge.liveNearest.size(), counts.visible, counts.checks,
                    counts.alternate, view.fade, skipped, view.atlas,
                    counts.firstMiss ? ", first miss: " : "", counts.firstMiss ? counts.firstMiss : "");
            nextViewLog = now + (view.visible ? 500 : 3000);
        }
        bridge.liveRetryMs = skipped ? now + (bridge.liveRetryMs ? 1000 : 100) : 0;
        bridge.livePending.store(skipped != 0);
        return changed != 0;
    }

    void retireAll() {
        for (auto it = entries.begin(); it != entries.end(); ++it) retire(it);
    }

    // Once per publication, including the empty list sent when switched off.
    void refresh(const std::vector<SharedBridge::MinimapTarget>& targets, size_t maxChecks = SIZE_MAX) {
        if (targets.empty()) return retireAll();
        std::unordered_multimap<uint64_t, uint64_t> wanted;
        wanted.reserve(targets.size());
        for (const auto& t : targets) wanted.emplace(t.markerId, t.id);
        for (auto it = entries.begin(); it != entries.end(); ++it) {
            if (it->leaving) continue;
            const auto [first, last] = wanted.equal_range(it->marker);
            if (std::none_of(first, last, [&](const auto& t) { return t.second == it->appearance; })) retire(it);
        }
        validateSome(maxChecks);
    }

    // The cursor survives publications. Visit each live pin at most once per
    // call so one failed coordinate read never counts as two misses.
    bool validateSome(size_t maxChecks) {
        size_t remaining = std::min(maxChecks, entries.size() - pending.size());
        bool lost = false;
        while (remaining) {
            if (nextCheck == entries.end()) nextCheck = entries.begin();
            const auto it = nextCheck++;
            if (it->leaving) continue;
            --remaining;
            locate(it->pin, *it);
            if (!it->pin.id) {
                retire(it);
                lost = true;
            }
        }
        return lost;
    }

    // Run every valid tick, even with no new list. Budget individual handles.
    // Cycle blocked owners to the back, without retrying twice on one tick.
    bool retryRemovals(size_t limit = SIZE_MAX) {
        bool pinCleared = false;
        for (size_t left = pending.size(); left && limit; --left) {
            const auto it = pending.front();
            pending.pop_front();
            auto attempt = [&](Handle& h) {
                if (!h.id || !limit) return;
                --limit;
                remove(h, *it);
            };
            const bool hadPin = it->pin.id != 0;
            attempt(it->areaFirst ? it->area : it->pin);
            attempt(it->areaFirst ? it->pin : it->area);
            if (hadPin && !it->pin.id) pinCleared = true;
            if (it->pin.id || it->area.id) {
                it->areaFirst = !it->areaFirst;
                pending.push_back(it);
            } else {
                const auto r = reservations.find(it->marker);
                if (--r->second == 0) reservations.erase(r);
                if (nextCheck == it) ++nextCheck;
                entries.erase(it);
            }
        }
        return pinCleared;
    }

    bool occupied(uint64_t marker) const {
        // A pending removal blocks re-creation even across theme changes.
        return reservations.contains(marker);
    }

    size_t handleCount() const { return handles.size(); }

    // Include pending removal until the pin disappears, but never a lone area.
    std::vector<SharedBridge::GamePin> gamePins() const {
        std::vector<SharedBridge::GamePin> pins;
        pins.reserve(entries.size());
        for (const auto& e : entries) {
            if (e.pin.id && !(e.live.slot && !e.live.current)) pins.push_back({e.marker, e.displayX, e.displayY});
        }
        return pins;
    }

    // A pin that draws this style may still be on the map, even one waiting for its removal.
    bool usesStyle(uint32_t style) const {
        return style && std::any_of(entries.begin(), entries.end(), [style](const Entry& e) { return e.pin.id && e.style == style; });
    }

    // The pause map only hides its own icons when the game has active pins.
    int liveCount() const {
        return static_cast<int>(entries.size() - pending.size());
    }

    bool empty() const { return entries.empty(); }

private:
    uint64_t nextViewLog = 0;

    static bool presentPin(Entry& e, const LiveMapPool& pool, const MapPinView& view, bool done,
                           const std::unordered_set<uint64_t>& nearest, DisplayCounts* counts,
                           const std::unordered_set<uint64_t>* filtered) {
        auto selected = view;
        if (e.leaving || (view.visible && filtered && !filtered->contains(e.marker))) selected.visible = false;
        const bool nearby = !e.leaving && !view.visible && nearest.contains(e.marker);
        return e.live.update(pool, e.pin.id, e.displayX, e.displayY, selected, done, nearby,
                             counts && !counts->firstMiss ? &counts->firstMiss : nullptr);
    }

    bool shouldLogView(const SharedBridge& bridge, const MapPinView& view, size_t changed,
                       size_t skipped, uint64_t now) const {
        return (changed || skipped) && (!skipped || !bridge.liveRetryMs) &&
               (view.fade == 0 || view.fade == 3) && now >= nextViewLog;
    }
};

}  // namespace lmap
