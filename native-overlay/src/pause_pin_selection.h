#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <optional>
#include <unordered_map>
#include <unordered_set>
#include <vector>
#include "live_map_pins.h"
#include "native_map_cam.h"

namespace lmap {

// One compact row per eligible ID. The display and hit pass reuse the exact
// projection used for ranking. Keep names and pictures out of the hot loop.
class PausePinSelection {
public:
    struct Point {
        double x, y;
        uint64_t id;
        float nx = 0, ny = 0;
        bool collected, projected = false, inside = false, winner = false, waiting = false;
        float z = std::numeric_limits<float>::quiet_NaN();
    };

private:
    struct Rank { uint32_t index; int group; float distance2; };
    std::vector<Rank> ranks;
    std::vector<Point> points;
    std::unordered_map<uint64_t, uint32_t> byId;
    NativeMapSnapshot last{};
    size_t slots = SIZE_MAX, displayed = 0;
    bool parkDistant = false;
    size_t available = 0; // real World allowance, including slots creatable after unpause

    static unsigned outsideEdges(float u, float v, float x, float y) {
        v -= MapPinView::anchorLift;
        return (u < -x ? 1u : u > 1+x ? 2u : 0u) |
               (v < -y ? 4u : v > 1+y ? 8u : 0u);
    }

    // Leave room for icons that straddle the screen edge and for a pan
    // between camera polls. In a tilted view also keep the interval used by
    // the game's raised-position hit test. On an uncertain projection keep it.
    bool nearScreen(const Point& p, const NativeMapSnapshot& cam) const {
        if (p.inside || !p.projected || cam.vpH <= 1 || cam.vpW <= 1) return true;
        const float pad = std::max(64.f, cam.vpH * .125f);
        const float x = pad / cam.vpW, y = pad / cam.vpH;
        auto outside = outsideEdges(p.nx, p.ny, x, y);
        if (!outside) return true;
        const auto& z = cam.fullComposite.c[2];
        if (!z[0] && !z[1] && !z[3]) return false;
        for (const float height : {-30.f,150.f}) {
            float u,v;
            if (!cam.projectWorldToNorm(p.x+dx,p.y+dy,heightOf(p,cam)+height,u,v)) return true;
            outside &= outsideEdges(u, v, x, y);
        }
        return !outside;
    }
    double dx = 0, dy = 0;
    std::optional<float> plane;  // MapPinView::mapZ

    // Where the game's pin is put (BlipTracker::presentPin)
    float heightOf(const Point& p, const NativeMapSnapshot& cam) const {
        return plane ? *plane : std::isfinite(p.z) ? p.z : cam.zPlane;
    }

public:
    size_t requested = 0, inView = 0;
    // Indices into filterPins. Deltas are usable only on consecutive
    // membership revisions with the same filter and slot count.
    uint64_t revision = 0;
    std::vector<uint32_t> entering, leaving;
    bool limited() const { return requested > slots; }
    size_t capacity() const { return slots; }
    size_t activeCount() const { return displayed; }
    size_t allowance() const { return available; }
    size_t waitingCount() const {
        const size_t wanted = std::min(inView, available);
        return wanted > slots ? wanted - slots : 0;
    }
    size_t overflowCount() const { return available && inView > available ? inView - available : 0; }

    uint32_t indexFor(uint64_t id) const {
        const auto i = byId.find(id);
        return i == byId.end() ? UINT32_MAX : i->second;
    }
    const Point* point(uint32_t index) const {
        return index < points.size() ? &points[index] : nullptr;
    }
    bool overLimit(uint64_t id) const {
        const auto* p = point(indexFor(id));
        return available && p && p->inside && !p->winner && !p->waiting;
    }
    // A pending publication can still own a losing slot. Never infer ownership
    // from the ranking alone. Check once per membership or publication change.
    bool ownsWinners(const std::unordered_set<uint64_t>& published) const {
        if (!slots || !limited() || published.size() != displayed) return false;
        for (const auto& p : points)
            if (p.winner && !published.contains(p.id)) return false;
        return true;
    }
    // Fallback during handoffs, including a failed live-map try_lock.
    void collectOverflow(std::unordered_set<uint64_t>& out) const {
        out.clear();
        if (!overflowCount()) return;
        out.reserve(overflowCount());
        for (const auto& p : points)
            if (p.inside && !p.winner && !p.waiting) out.insert(p.id);
    }

    bool matches(const NativeMapSnapshot& cam, double offsetX, double offsetY) const {
        return dx == offsetX && dy == offsetY && last.active == cam.active &&
               last.vpW == cam.vpW && last.vpH == cam.vpH && last.zPlane == cam.zPlane &&
               last.inInterior == cam.inInterior && last.hasFlatZ == cam.hasFlatZ && last.flatZ == cam.flatZ &&
               last.fullComposite.equals(cam.fullComposite);
    }
    bool needsUpdate(const NativeMapSnapshot& cam, const MapPinView& view, size_t capacity,
                     size_t allowance = 0) const {
        return capacity != slots || available != std::max(capacity, allowance) || (limited() && !matches(cam, view.dx, view.dy));
    }

    bool update(const NativeMapSnapshot& cam, const MapPinView& view, size_t capacity,
                const std::vector<PausePin>& pins, std::unordered_set<uint64_t>& selected, bool newFilter,
                bool parkOffscreen = false, size_t allowance = 0) {
        newFilter |= pins.size() != points.size() || parkDistant != parkOffscreen;
        parkDistant = parkOffscreen;
        if (!newFilter && !needsUpdate(cam, view, capacity, allowance)) return false;
        entering.clear();
        leaving.clear();
        const bool tryPrevious = !newFilter && canReuseCut(cam, capacity, allowance);
        last = cam;
        dx = view.dx;
        dy = view.dy;
        plane = view.mapZ;
        slots = capacity;
        available = std::max(capacity, allowance);
        requested = pins.size();
        inView = 0;
        if (newFilter) resetPoints(pins, selected);
        bool changed = newFilter;
        if (!limited()) {
            changed |= selectAll(selected);
        } else {
            if (!rankPins(cam, tryPrevious)) return false;
            changed |= selectRanked(cam, selected, newFilter);
        }
        if (changed) ++revision;
        return changed;
    }

private:
    // Translation is only a hint to try the cheaper test. Reproject
    // every point and prove the same winners before reusing a cut.
    bool canReuseCut(const NativeMapSnapshot& cam, size_t capacity, size_t allowance) const {
        return slots == capacity && slots && displayed == slots && available == slots &&
               allowance <= slots && inView >= slots && limited() && ranks.size() == requested &&
               std::abs(last.fullComposite.c[3][0] - cam.fullComposite.c[3][0]) < .25f &&
               std::abs(last.fullComposite.c[3][1] - cam.fullComposite.c[3][1]) < .25f;
    }

    void resetPoints(const std::vector<PausePin>& pins, std::unordered_set<uint64_t>& selected) {
        points.clear();
        points.reserve(requested);
        byId.clear();
        byId.reserve(requested);
        selected.clear();
        selected.reserve(std::min(slots, requested));
        for (const auto& pin : pins) {
            byId.emplace(pin.marker, static_cast<uint32_t>(points.size()));
            points.push_back({pin.x, pin.y, pin.marker, 0, 0, pin.collected});
            points.back().z = pin.z;
        }
    }

    bool selectAll(std::unordered_set<uint64_t>& selected) {
        bool changed = false;
        displayed = requested;
        for (auto& p : points) {
            if (!p.winner) changed |= selected.insert(p.id).second;
            p.winner = true;
            p.waiting = false;
        }
        return changed;
    }

    Rank rankPoint(uint32_t i, const NativeMapSnapshot& cam) {
        auto& p = points[i];
        p.projected = cam.projectWorldToNorm(p.x + dx, p.y + dy, heightOf(p, cam), p.nx, p.ny);
        const float y = p.ny - MapPinView::anchorLift;
        p.inside = p.projected && p.nx >= 0 && p.nx < 1 && y >= 0 && y < 1;
        inView += p.inside;
        const float u = (p.nx - .5f) * cam.vpW, v = (y - .5f) * cam.vpH;
        return {i, (p.inside ? 0 : 2) + int(p.collected),
                p.projected ? u*u + v*v : std::numeric_limits<float>::max()};
    }

    // False means the previous winners still outrank all other pins.
    bool rankPins(const NativeMapSnapshot& cam, bool tryPrevious) {
        ranks.resize(requested);
        const auto cut = ranks.begin() + slots;
        const auto before = [&](const Rank& a, const Rank& b) {
            if (a.group != b.group) return a.group < b.group;
            if (a.distance2 != b.distance2) return a.distance2 < b.distance2;
            return points[a.index].id < points[b.index].id;
        };
        if (tryPrevious) {
            Rank worstWinner{0,-1,0}, bestLoser{0,4,0};
            for (uint32_t i = 0; i < requested; ++i) {
                const auto r = rankPoint(i, cam);
                ranks[i] = r;
                if (points[i].winner) {
                    if (before(worstWinner,r)) worstWinner = r;
                } else if (before(r,bestLoser)) bestLoser = r;
            }
            if (inView >= slots && before(worstWinner,bestLoser)) return false;
        } else {
            for (uint32_t i = 0; i < requested; ++i) ranks[i] = rankPoint(i, cam);
        }
        std::nth_element(ranks.begin(), cut, ranks.end(), before);
        // ADD is unavailable during pause. When a filter expands, identify
        // exactly which additional on-screen IDs fit the next World allocation.
        // Genuine overflow follows the user's Hide/Overlay choice independently.
        if (available > slots && available < inView)
            std::nth_element(cut, ranks.begin() + available, ranks.end(), before);
        return true;
    }

    void changeWinner(uint32_t index, bool winner, std::unordered_set<uint64_t>& selected, bool newFilter) {
        auto& p = points[index];
        if (winner) {
            selected.insert(p.id);
            if (!newFilter) entering.push_back(index);
        } else {
            selected.erase(p.id);
            if (!newFilter) leaving.push_back(index);
        }
        p.winner = winner;
    }

    bool selectRanked(const NativeMapSnapshot& cam, std::unordered_set<uint64_t>& selected, bool newFilter) {
        // Preserve the original cut and overflow IDs. Park the distant
        // winners while keeping their physical handles available.
        bool changed = false;
        displayed = 0;
        const bool cull = parkDistant && inView < slots && cam.active;
        // Keep the set shared with the script intact except for actual changes.
        for (size_t i = 0; i < ranks.size(); ++i) {
            auto& p = points[ranks[i].index];
            const bool winner = i < slots && (!cull || nearScreen(p, cam));
            p.waiting = i >= slots && p.inside && (inView <= available || i < available);
            displayed += winner;
            if (p.winner == winner) continue;
            changeWinner(ranks[i].index, winner, selected, newFilter);
            changed = true;
        }
        return changed;
    }
};
} // namespace lmap
