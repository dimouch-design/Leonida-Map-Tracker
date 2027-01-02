#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <iterator>
#include <list>
#include <unordered_map>
#include <vector>
#include "shared_state.h"
#include "pause_pin_selection.h"
#include "seh_guard.h"
#include "vicehook_dyn.h"
#include "vise_icons.h"

namespace lmap {

// Live presentation and label staging run under liveMapMtx, serialized with the script's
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
        uint64_t displayed = 0; // the selector follows the marker currently shown
        size_t loan = SIZE_MAX; // index in filterPins, verified against displayed before reuse
        uint32_t labelKey = 0;
        std::string label;           // home title, also kept current while this slot is on loan
        std::string publishedLabel;  // last successful write to the VISE key
        bool spare = false;
        bool dot = false;  // SharedBridge::GamePin

        void initLabel(uint32_t key, const std::string& name) {
            labelKey = key;
            label = name;
            if (key) publishedLabel = name;
        }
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
    std::vector<SharedBridge::PinEdit> edits;
    ViseMapIcons* icons = nullptr; // protected by liveMapMtx
    std::vector<uint8_t> retained;
    std::unordered_map<uint64_t, float> heights;  // marker -> its height on the 3D pause map, under liveMapMtx
    unsigned deferredLogs = 0, clearedLogs = 0, reusedLogs = 0;

    // In a full map each published choice occupies exactly one live slot.
    // These are display assignments, never the underlying ADD identities.
    // All access is under liveMapMtx. Invalidate before changing the list.
    struct PanSlot {
        Entry* entry = nullptr;
        size_t ordinal = 0;
    };
    struct PanMove {
        uint32_t choice = 0;
        const PinArt* art = nullptr;
        int source = -1;
    };
    struct FreeSlot {
        PanSlot slot;
        int next = -1;
        bool taken = false;
    };
    struct PanCache {
        const PausePinSelection* selection = nullptr;
        const PausePin* choices = nullptr;
        uint64_t revision = 0;
        MapPinView view{};
        LiveMapPool pool{};
        std::vector<PanSlot> assigned;
        std::vector<PanMove> moves;
        std::vector<FreeSlot> free;
        std::vector<PanSlot> idle;
        // Exact matches are an optimization only. Collisions just take a
        // free slot in the second pass. No dependency on VISE key ranges.
        std::array<int, ViseMapIcons::kVariantCapacity> first{};
    } pan;

    // Only the display pass walks this cursor. Pan moves keep list iterators
    // valid. A rebuild, retirement, or full refresh cancels the walk.
    Iterator fadeCursor = entries.end();
    size_t fadeLeft = 0;
    double nextFade = 0;
    void invalidatePan() {
        pan.selection = nullptr;
        fadeCursor = entries.end();
        fadeLeft = 0;
        nextFade = 0;
    }

    void retire(Iterator it) {
        invalidatePan();
        if (it->leaving) return;
        pending.push_back(it);
        it->leaving = true;
    }

    void release(Handle& h) {
        invalidatePan();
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

    // Either XY is plausible after a display edit, but only for the same
    // published pin. The cached pool may have gone away since present().
    bool confirmMovedPin(Handle& h, const Entry& e) {
        if (!e.live.slot) return true;
        const auto id = static_cast<uint32_t>(h.id);
        const auto& pool = lastPool;
        enum class PinCheck { Unknown, Owned, Reused };
        // Read game memory inside the guarded block and keep slot release outside for exception safety.
        const auto check = runGuardedSeh([&]() -> PinCheck {
            if (auto* p = pool.owned(id, e.live.style)) {
                return reinterpret_cast<uintptr_t>(p) == e.live.slot &&
                               e.live.sameLocation(pool, p, e.displayX, e.displayY) &&
                               e.live.knownXY(LiveMapPin::load(p + 0xD0), e.displayX, e.displayY)
                           ? PinCheck::Owned
                           : PinCheck::Unknown;
            }
            return slotReused(pool, id, e) ? PinCheck::Reused : PinCheck::Unknown;
        });
        if (check == PinCheck::Reused) release(h);
        return check == PinCheck::Owned;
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

    void setIcons(ViseMapIcons& bank) { invalidatePan(); icons = &bank; }

    // For every marker, lent slots included. A present() must follow.
    void setHeights(const std::unordered_map<uint64_t, float>& byMarker) {
        invalidatePan();
        heights = byMarker;
    }

    void track(uint64_t marker, uint64_t appearance, const vh::Vector3& pos, int pin, int area = 0,
               uint32_t ownStyle = 0, LiveMapPin live = {}, uint32_t labelKey = 0,
               const std::string& label = {}, bool spare = false, bool dot = false) {
        if (!pin && !area) return;
        invalidatePan();
        if (area == pin) area = 0;
        if (pin) detachReused(pin);
        if (area) detachReused(area);
        // A live pin can already be hidden on its first update. The native
        // coordinate query can still return the original ADD position.
        float addX = pos.x, addY = pos.y;
        if (pin && !area && live.slot) {
            const auto added = std::bit_cast<LiveMapPin::Pair>(live.registeredXY);
            addX = added.a;
            addY = added.b;
        }
        entries.push_back({marker, appearance, addX, addY, pos.x, pos.y, {pin}, {area}});
        const auto it = std::prev(entries.end());
        it->style = ownStyle;
        it->displayed = marker;
        it->initLabel(labelKey, label);
        it->spare = spare;
        it->dot = dot;
        if (pin && !area) it->live = live;
        ++reservations[marker];
        if (pin) handles.emplace(pin, it);
        if (area) handles.emplace(area, it);
        if (!pin) retire(it);
    }

    // The script sleeps in pause. Stage the new home names even for filtered
    // markers. Only presentPin may publish after validating the live slot.
    void refreshHomeLabels(const std::unordered_map<uint64_t, std::string>& names) {
        invalidatePan();
        for (auto& e : entries) {
            if (!e.labelKey || e.leaving || e.spare) continue;
            const auto it = names.find(e.marker);
            if (it != names.end()) e.label = it->second;
        }
    }

    // A pin can be moved or hidden at ADD, before the first present().
    void rememberPool(const LiveMapPool& pool) {
        if (pool.address && pool.pool && pool.flags && pool.slots) lastPool = pool;
    }

private:
    void indexPan(const LiveMapPool& pool, const MapPinView& view, const PausePinSelection& selection,
                  const std::vector<PausePin>& choices) {
        pan.assigned.assign(choices.size(), {});
        pan.idle.clear();
        size_t ordinal = 0;
        for (auto& e : entries) {
            if (!e.pin.id || !e.live.style || !e.live.slot || !e.live.art ||
                e.area.id || e.leaving || (!e.labelKey && !e.label.empty())) return;
            const PanSlot slot{&e,ordinal++};
            if (!e.live.current) {
                pan.idle.push_back(slot);
                continue;
            }
            const auto idx = selection.indexFor(e.displayed);
            if (idx >= choices.size() || !selection.point(idx)->winner || pan.assigned[idx].entry) return;
            pan.assigned[idx] = slot;
        }
        pan.pool = pool;
        pan.selection = &selection;
        pan.choices = choices.data();
        pan.view = view;
        pan.revision = selection.revision;
    }

    bool samePanPool(const LiveMapPool& pool) const {
        return pan.pool.pool == pool.pool && pan.pool.slots == pool.slots && pan.pool.flags == pool.flags &&
               pan.pool.fixedTable == pool.fixedTable && pan.pool.count == pool.count && pan.pool.mask == pool.mask;
    }

    bool collectPanSlots(const PausePinSelection& selection, const std::vector<PausePin>& choices) {
        const size_t count = selection.entering.size(), leaving = selection.leaving.size();
        pan.first.fill(-1);
        pan.free.clear();
        pan.moves.resize(count);
        for (const auto idx : selection.leaving) {
            const auto slot = pan.assigned[idx];
            auto* e = slot.entry;
            if (!e || e->displayed != choices[idx].marker || e->leaving) return false;
            auto& first = pan.first[e->live.imageKey % pan.first.size()];
            pan.free.push_back({slot, first});
            first = int(pan.free.size()-1);
        }
        for (size_t i = leaving; i < count; ++i)
            pan.free.push_back({pan.idle[pan.idle.size() - 1 - (i-leaving)]});
        return true;
    }

    // The game caches each blip's icon by key. Prefer a slot that already
    // shows the right image before assigning any of the remaining slots.
    bool matchPanPictures(const MapPinView& view, const PausePinSelection& selection,
                          const std::vector<PausePin>& choices, const std::unordered_set<uint64_t>& collected) {
        for (size_t i = 0; i < selection.entering.size(); ++i) {
            const auto idx = selection.entering[i];
            const auto& choice = choices[idx];
            if (pan.assigned[idx].entry || choice.collected != collected.contains(choice.marker) ||
                (choice.collected && !view.showCollected)) return false;
            const auto index = 2 * view.fade + int(choice.collected);
            auto& move = pan.moves[i];
            move.choice = idx;
            move.source = -1;
            move.art = icons->filterArt(choice.icon, view.atlas, index);
            if (!move.art) return false;
            const auto& picture = LiveMapPin::displayPicture(*move.art, view, index, true);
            auto& first = pan.first[picture.key % pan.first.size()];
            if (first < 0 || pan.free[first].slot.entry->live.imageKey != picture.key) continue;
            move.source = first;
            pan.free[first].taken = true;
            first = pan.free[first].next;
        }
        return true;
    }

    bool assignPanSlots(const std::vector<PausePin>& choices) {
        size_t next = 0;
        for (auto& move : pan.moves) {
            if (move.source < 0) {
                while (next < pan.free.size() && pan.free[next].taken) ++next;
                if (next == pan.free.size()) return false;
                pan.free[next].taken = true;
                move.source = int(next++);
            }
            const auto& e = *pan.free[move.source].slot.entry;
            if (!e.labelKey && !choices[move.choice].name.empty()) return false;
        }
        return true;
    }

    // Work out the entire permutation before touching a single marker.
    // Unchanged IDs stay put.
    bool planPan(const LiveMapPool& pool, const MapPinView& view, const PausePinSelection& selection,
                 const std::vector<PausePin>& choices, const std::unordered_set<uint64_t>& collected) {
        const size_t count = selection.entering.size(), leaving = selection.leaving.size();
        if (!(count || leaving) || pan.selection != &selection ||
            selection.revision != pan.revision + 1 || pan.choices != choices.data() ||
            pan.assigned.size() != choices.size() || pan.view != view || !samePanPool(pool) ||
            pan.idle.size() + leaving + selection.activeCount() != entries.size() + count)
            return false;
        return collectPanSlots(selection, choices) && matchPanPictures(view, selection, choices, collected) &&
               assignPanSlots(choices);
    }

    bool parkUnusedSlots(const LiveMapPool& pool, MapPinView hidden) {
        hidden.visible = false;
        for (const auto& free : pan.free) {
            if (free.taken) continue;
            auto& e = *free.slot.entry;
            if (!e.live.update(pool, e.pin.id, e.displayX, e.displayY, hidden, false, false)) return false;
            e.loan = SIZE_MAX;
            pan.idle.push_back(free.slot);
        }
        return true;
    }

    bool applyPan(const LiveMapPool& pool, const MapPinView& view, const PausePinSelection& selection,
                  const std::vector<PausePin>& choices, const std::unordered_set<uint64_t>& nearest,
                  const std::unordered_set<uint64_t>& filtered) {
        pan.selection = nullptr;  // entries stay in place, including the fade cursor
        edits.clear();
        const auto leaving = selection.leaving.size();
        const bool fixedOrder = pan.idle.empty() && pan.moves.size() == leaving;
        if (pan.moves.size() > leaving) pan.idle.resize(pan.idle.size() - (pan.moves.size()-leaving));
        for (const auto idx : selection.leaving) pan.assigned[idx] = {};
        for (const auto& move : pan.moves) {
            const auto slot = pan.free[move.source].slot;
            auto& e = *slot.entry;
            const auto& choice = choices[move.choice];
            const bool home = choice.marker == e.marker;
            const auto previousId = e.displayed;
            if (!presentPin(e, pool, view, choice.collected, nearest, &filtered,
                            home ? nullptr : &choice, home ? nullptr : move.art) || !e.live.current) return false;
            if (fixedOrder) edits.push_back({slot.ordinal, previousId, {e.displayed, e.displayX, e.displayY}});
            e.loan = home ? SIZE_MAX : move.choice;
            pan.assigned[move.choice] = slot;
        }
        if (leaving > pan.moves.size() && !parkUnusedSlots(pool, view)) return false;
        pan.revision = selection.revision;
        pan.selection = &selection;
        return true;
    }

    const PinArt* fadeReplacement(const Entry& e, const std::vector<PausePin>& choices,
                                  const MapPinView& view, bool done) const {
        if (e.displayed == e.marker || e.loan >= choices.size() ||
            choices[e.loan].marker != e.displayed || !icons) return nullptr;
        return icons->filterArt(choices[e.loan].icon, view.atlas, 2 * view.fade + int(done));
    }

public:
    // Only valid while holding liveMapMtx after a successful delta pass.
    const std::vector<SharedBridge::PinEdit>& pinEdits() const { return edits; }

    // A full catalogue can contain over 2,000 published images. Limit the
    // writes per pass and coalesce obsolete levels when the pointer moves.
    static constexpr size_t fadeBatch = 128;
    bool fading() const { return fadeLeft != 0; }
    void requestFade(const MapPinView& previous, const MapPinView& view) {
        if (pan.selection && pan.view == previous) pan.view.fade = view.fade;
        fadeLeft = entries.size();
    }

    bool advanceFade(const LiveMapPool& pool, const MapPinView& view, double now,
                     const std::unordered_set<uint64_t>& collected, const std::vector<PausePin>& choices) {
        if (!fadeLeft || now < nextFade) return true;
        nextFade = now + .005;
        size_t left = std::min(fadeLeft, fadeBatch);
        while (left--) {
            if (fadeCursor == entries.end()) fadeCursor = entries.begin();
            auto& e = *fadeCursor++;
            --fadeLeft;
            if (e.leaving || !e.pin.id || !e.live.current || !e.live.style) continue;
            const bool done = collected.contains(e.displayed);
            const auto* replacement = fadeReplacement(e, choices, view, done);
            if ((!replacement && e.displayed != e.marker) ||
                !e.live.fadePicture(pool, e.pin.id, e.displayX, e.displayY, view, done, replacement)) {
                invalidatePan(); // require a guarded full retry before further edits
                return false;
            }
        }
        return true;
    }

private:
    // While paused, a filtered-out marker can lend its native slot to a
    // marker in view. The original marker keeps ownership of the handle.
    struct Loans {
        const MapPinView& view;
        const std::unordered_set<uint64_t>& collected;
        const std::unordered_set<uint64_t>* filtered;
        const std::vector<PausePin>* choices;
        size_t next = 0;

        bool enabled(const ViseMapIcons* icons) const {
            return view.pauseMap && view.visible && !view.useOverlayAlpha && filtered && choices && icons;
        }
        bool available(const Entry& e) const {
            return e.pin.id && e.live.style && !e.leaving && !filtered->contains(e.marker) &&
                   (e.labelKey || e.label.empty());
        }
    };

    const PinArt* loanPicture(const Loans& loans, const PausePin& choice) const {
        if (occupied(choice.marker) || !loans.filtered->contains(choice.marker)) return nullptr;
        const bool checked = loans.collected.contains(choice.marker);
        if (checked && !loans.view.showCollected) return nullptr;
        return icons->filterArt(choice.icon, loans.view.atlas, 2 * loans.view.fade + int(checked));
    }

    // Reserve loans that are still valid before filling gaps, so a small
    // pan only reassigns slots whose markers changed.
    void retainLoans(const Loans& loans) {
        const auto& choices = *loans.choices;
        retained.assign(choices.size(), 0);
        for (auto& e : entries) {
            if (e.loan >= choices.size()) { e.loan = SIZE_MAX; continue; }
            const auto& choice = choices[e.loan];
            if (choice.marker == e.displayed && loans.available(e) && loanPicture(loans, choice))
                retained[e.loan] = 1;
            else e.loan = SIZE_MAX;
        }
    }

    const PausePin* borrow(Entry& e, Loans& loans, const PinArt*& replacement) {
        const auto& choices = *loans.choices;
        if (e.loan != SIZE_MAX) {
            const auto& choice = choices[e.loan];
            replacement = loanPicture(loans, choice);
            return &choice;
        }
        while (loans.next < choices.size()) {
            const auto i = loans.next++;
            if (retained[i]) continue;
            const auto& choice = choices[i];
            replacement = loanPicture(loans, choice);
            if (!replacement) continue;
            e.loan = i;
            return &choice;
        }
        return nullptr;
    }

    bool canUpdatePan(const PausePinSelection* movement, const Loans& loans) const {
        return movement && movement->limited() && movement->capacity() == entries.size() &&
               loans.filtered->size() == movement->activeCount() && movement->requested == loans.choices->size() &&
               pending.empty() && !entries.empty() && !icons->pendingArtwork();
    }

    size_t presentAll(const LiveMapPool& pool, Loans& loans, bool borrowing,
                      const std::unordered_set<uint64_t>& nearest, size_t& skipped, size_t& visible,
                      uint64_t waypoint = 0) {
        invalidatePan();
        if (borrowing) retainLoans(loans);
        size_t updated = 0;
        for (auto& e : entries) {
            if (!e.pin.id || !e.live.style) continue;
            const PausePin* shown = nullptr;
            const PinArt* replacement = nullptr;
            if (borrowing && loans.available(e)) shown = borrow(e, loans, replacement);
            else e.loan = SIZE_MAX;
            const bool done = loans.collected.contains(shown ? shown->marker : e.marker);
            if (presentPin(e, pool, loans.view, done, nearest, loans.filtered, shown, replacement, waypoint)) {
                ++updated;
                if (e.live.current) ++visible;
            } else ++skipped;
        }
        return updated;
    }

public:
    // Finds the live pin closest to (wx, wy) within maxDist metres (e.g. a map blip targeted as a waypoint).
    // Checks both uncalibrated base coordinates and the pause-map calibrated offset without relying on borrowed displayXY.
    uint64_t markerNear(double wx, double wy, double maxDist, double offsetWx = 0.0, double offsetWy = 0.0) const {
        uint64_t best = 0;
        double bestD2 = maxDist * maxDist;
        for (const auto& e : entries) {
            if (e.leaving || e.spare || !e.pin.id || !e.live.style) continue;
            const double bdx = e.live.baseX - wx, bdy = e.live.baseY - wy;
            const double odx = e.live.baseX + offsetWx - wx, ody = e.live.baseY + offsetWy - wy;
            const double d2 = std::min(bdx * bdx + bdy * bdy, odx * odx + ody * ody);
            if (d2 <= bestD2) {
                bestD2 = d2;
                best = e.marker;
            }
        }
        return best;
    }

    size_t present(const LiveMapPool& pool, MapPinView view, size_t& skipped,
                   const std::unordered_set<uint64_t>& collected = {},
                   const std::unordered_set<uint64_t>& nearest = {},
                   bool* partial = nullptr,
                   const std::unordered_set<uint64_t>* filtered = nullptr,
                   const std::vector<PausePin>* choices = nullptr,
                   const PausePinSelection* movement = nullptr,
                   uint64_t waypoint = 0) {
        if (partial) *partial = false;
        skipped = 0;
        rememberPool(pool);
        Loans loans{view, collected, filtered, choices};
        const bool borrowing = loans.enabled(icons);
        const bool canPan = borrowing && partial && canUpdatePan(movement, loans);
        if (canPan && planPan(pool, view, *movement, *choices, collected) &&
            applyPan(pool, view, *movement, *choices, nearest, *filtered)) {
            *partial = true;
            return pan.free.size();
        }
        // Any pool, artwork, filter or view change, or a failed guarded
        // update, goes through the full ownership and retry path.
        size_t visible = 0;
        const auto updated = presentAll(pool, loans, borrowing, nearest, skipped, visible, waypoint);
        if (canPan && !skipped && updated == entries.size() && visible == movement->activeCount())
            indexPan(pool, view, *movement, *choices);
        return updated;
    }

    // Both callers hold liveMapMtx. In gameplay only the script applies edits.
    // If publication is delayed or the pool is rebuilding, retry without an
    // extra click. Never relax the handle or data checks on a retry.
    bool flushView(SharedBridge& bridge, uint64_t now, bool* partial = nullptr,
                   const PausePinSelection* movement = nullptr) {
        if (!bridge.livePending.load() || now < bridge.liveRetryMs) return false;
        const auto pool = LiveMapPool::open(bridge.gameBase, bridge.gameVersion);
        const auto view = bridge.liveView;
        size_t skipped = 0;
        const auto changed = present(pool, view, skipped, bridge.liveCollected, bridge.liveNearest, partial,
                                     &bridge.liveFiltered, &bridge.filterPins, movement, bridge.liveWaypoint);
        bridge.liveRetryMs = skipped ? now + (bridge.liveRetryMs ? 1000 : 100) : 0;
        bridge.livePending.store(skipped != 0);
        return changed != 0;
    }

    void retireAll() {
        for (auto it = entries.begin(); it != entries.end(); ++it) retire(it);
    }

private:
    using Rename = void (*)(int, const std::string&);

    // Keyless pins use a copied native string. Only the script may replace
    // it, after checking ownership or completing a guarded coordinate move.
    bool refreshLabel(Entry& e, const std::string& name, Rename rename, bool moved = false) {
        if (name.empty() || e.label == name) return false;
        if (!e.labelKey) {
            if (!rename || (!moved && !locate(e.pin, e))) return false;
            rename(e.pin.id, name);
        }
        e.label = name;
        return e.labelKey != 0;
    }

public:
    // Once per publication, including the empty list sent when switched off.
    // True requests a validated live pass to publish changed VISE labels.
    // When `moveCoords` is provided (MAP::SET_BLIP_COORDS), a non-live minimap pin whose appearance
    // changed only because its coordinates moved is updated in place on the same tick.
    template <class MoveFn>
    bool refresh(const std::vector<SharedBridge::MinimapTarget>& targets, size_t maxChecks, MoveFn&& moveCoords,
                 Rename rename = nullptr) {
        invalidatePan();
        if (targets.empty()) {
            retireAll();
            return false;
        }
        bool labelsChanged = false;
        std::unordered_multimap<uint64_t, const SharedBridge::MinimapTarget*> wanted;
        wanted.reserve(targets.size());
        for (const auto& t : targets) wanted.emplace(t.markerId, &t);
        for (auto it = entries.begin(); it != entries.end(); ++it) {
            if (it->leaving) continue;
            const auto [first, last] = wanted.equal_range(it->marker);
            const auto exact = std::find_if(first, last, [&](const auto& kv) { return kv.second->id == it->appearance; });
            if (exact != last) {
                labelsChanged |= refreshLabel(*it, exact->second->name, rename);
                continue;
            }
            if (!it->live.style && !it->area.id && it->pin.id && first != last) {
                const auto& cand = *first->second;
                if (cand.radius <= 0.0f && !cand.live && locate(it->pin, *it) &&
                    moveCoords(it->pin.id, cand, it->style)) {
                    it->displayX = static_cast<float>(cand.wx);
                    it->displayY = static_cast<float>(cand.wy);
                    it->appearance = cand.id;
                    labelsChanged |= refreshLabel(*it, cand.name, rename, true);
                    continue;
                }
            }
            retire(it);
        }
        validateSome(maxChecks);
        return labelsChanged;
    }

    void refresh(const std::vector<SharedBridge::MinimapTarget>& targets, size_t maxChecks = SIZE_MAX) {
        refresh(targets, maxChecks, [](int, const SharedBridge::MinimapTarget&, uint32_t) { return false; });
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
                invalidatePan();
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

    struct LiveHandleState {
        bool owned = false;
        bool visible = false;
        uint64_t marker = 0;
    };

    // O(1) snapshot of whether `handle` is one of our live pause-map pins, visible, and which marker it shows.
    LiveHandleState liveHandleState(uint32_t handle) const {
        if (!handle) return {};
        const auto found = handles.find(static_cast<int>(handle));
        if (found == handles.end()) return {};
        const auto& e = *found->second;
        if (e.pin.id != static_cast<int>(handle) || !e.live.style || e.leaving) return {};
        return {true, e.live.slot != 0 && e.live.current != 0, e.displayed};
    }

    // Release the game's blip hover/zoom lock if our tracked handle was hidden, retired, or lent to another marker.
    static bool shouldUnlockBlip(const LiveHandleState& before, const LiveHandleState& after) {
        if (before.owned) return !after.owned || !after.visible || after.marker != before.marker;
        return after.owned && !after.visible;
    }

    // Include pending removal until the pin disappears, but never a lone area.
    std::vector<SharedBridge::GamePin> gamePins() const {
        std::vector<SharedBridge::GamePin> pins;
        pins.reserve(entries.size());
        for (const auto& e : entries) {
            if (e.pin.id && !(e.live.slot && !e.live.current) && (!e.spare || e.displayed != e.marker))
                pins.push_back({e.displayed, e.displayX, e.displayY, e.dot});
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
    static bool hidePin(const Entry& e, const MapPinView& view, const std::unordered_set<uint64_t>* filtered,
                        const PausePin* shown) {
        return e.leaving || (!shown && (e.spare || (view.visible && filtered && !filtered->contains(e.marker))));
    }

    static bool keepOnRadar(const Entry& e, const MapPinView& view, const std::unordered_set<uint64_t>& nearest) {
        return !e.leaving && !e.spare && !view.visible && nearest.contains(e.marker);
    }

    static bool isWaypointPin(const Entry& e, const MapPinView& view, uint64_t waypoint) {
        return !e.leaving && !e.spare && !view.visible && waypoint != 0 && e.marker == waypoint;
    }

    bool presentPin(Entry& e, const LiveMapPool& pool, const MapPinView& view, bool done,
                    const std::unordered_set<uint64_t>& nearest,
                    const std::unordered_set<uint64_t>* filtered, const PausePin* shown, const PinArt* replacement,
                    uint64_t waypoint = 0) {
        auto selected = view;
        if (hidePin(e, view, filtered, shown)) selected.visible = false;
        const bool nearby = keepOnRadar(e, view, nearest);
        const bool targeted = isWaypointPin(e, view, waypoint);
        const auto id = shown ? shown->marker : e.marker;
        if (selected.pauseMap && !selected.mapZ) {
            if (const auto h = heights.find(id); h != heights.end()) selected.mapZ = h->second;
        }
        if (!e.live.update(pool, e.pin.id, e.displayX, e.displayY, selected, done, nearby, shown, replacement, targeted))
            return false;
        const auto& name = shown ? shown->name : e.label;
        if (e.labelKey && e.publishedLabel != name) {
            if (!icons || !icons->setLabel(e.labelKey, name)) {
                // Hide until the next validated retry. Keep the last published text.
                selected.visible = false;
                e.live.update(pool, e.pin.id, e.displayX, e.displayY, selected, false, false);
                return false;
            }
            e.publishedLabel = name;
        }
        e.displayed = id;
        return true;
    }
};

}  // namespace lmap
