#include "input_controller.h"
#include "game_capture.h"
#include <fstream>
#include "route_plan.h"
#include "collect_notice.h"
#include "setup_guide.h"
#include "update_check.h"
#include <shellapi.h>
#include "vicehook_dyn.h"
#include "teleport_plan.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <utility>

namespace lmap {

namespace {
bool ptInRect(const D2D1_RECT_F& r, float x, float y) {
    return x >= r.left && x <= r.right && y >= r.top && y <= r.bottom;
}

const wchar_t* tr(const OverlayAppState& st, const char* key) {
    return st.texts.text(key);
}


}  // namespace

bool windowsCursorUsable(bool showing, bool hasPicture, const RECT& clip) {
    return showing && hasPicture && (clip.right - clip.left > 8 || clip.bottom - clip.top > 8);
}

bool windowsCursorUsableNow() {
    CURSORINFO cursor{};
    cursor.cbSize = sizeof(cursor);
    RECT clip{};
    // Not known: taken as usable, the way it always was
    return !GetCursorInfo(&cursor) || !GetClipCursor(&clip) ||
           windowsCursorUsable((cursor.flags & CURSOR_SHOWING) != 0, cursor.hCursor != nullptr, clip);
}

bool steeredMapCursor(const NativeMapSnapshot& map, bool windowsCursorOk, float viewW, float viewH, float& x, float& y,
                      bool gameCursorEverMoved) {
    if (windowsCursorOk || !map.active || map.vpW <= 1.0f || map.vpH <= 1.0f) return false;
    if (map.cursorX == 0.0f && map.cursorY == 0.0f) return false;  // never set
    const float nx = map.cursorX / map.vpW, ny = map.cursorY / map.vpH;
    if (!(nx >= 0.0f && nx <= 1.0f && ny >= 0.0f && ny <= 1.0f)) return false;
    if (!gameCursorEverMoved && std::fabs(nx - 0.5f) < 0.002f && std::fabs(ny - 0.5f) < 0.002f) return false;
    x = nx * viewW;
    y = ny * viewH;
    return true;
}

MapPointer chooseMapPointer(bool& padSelector, bool windowsCursorMoved, bool gameCursorSteered, bool gameCursorMoved,
                            bool mapPanned, bool mouseActiveRecently, bool padInputActive) {
    const bool mouseMovedNow = windowsCursorMoved || (gameCursorSteered && gameCursorMoved);
    if (mouseMovedNow) {
        padSelector = false;
    } else if (padInputActive && !mouseActiveRecently) {
        padSelector = true;
    } else if (mapPanned && !mouseActiveRecently) {
        padSelector = true;
    }
    if (padSelector) return MapPointer::PadSelector;
    return gameCursorSteered ? MapPointer::GameCursor : MapPointer::Windows;
}

int pickRaisedSpot(const NativeMapSnapshot& map, float viewW, float viewH, float sx, float sy,
                   const std::vector<std::pair<double, double>>& spots, float minDown, float maxUp, float sideDip,
                   float* heightOut, const std::vector<float>* baseZs) {
    int best = -1;
    float bestH = std::numeric_limits<float>::max();
    for (size_t i = 0; i < spots.size(); ++i) {
        const bool hasBaseZ = baseZs && i < baseZs->size() && std::isfinite((*baseZs)[i]);
        const double refZ = hasBaseZ
            ? static_cast<double>((*baseZs)[i])
            : static_cast<double>(map.zPlane);
        const float terrainZ = map.terrainOrPlaneZ(spots[i].first, spots[i].second);
        const float spotDown = (hasBaseZ && (*baseZs)[i] < terrainZ - 0.5f) ? std::max(minDown, 60.0f) : minDown;
        float ax = 0.0f, ay = 0.0f, bx = 0.0f, by = 0.0f;
        if (!map.projectWorldToNorm(spots[i].first, spots[i].second, refZ - spotDown, ax, ay) ||
            !map.projectWorldToNorm(spots[i].first, spots[i].second, refZ + maxUp, bx, by)) continue;
        map.normToDip(ax, ay, viewW, viewH, ax, ay);
        map.normToDip(bx, by, viewW, viewH, bx, by);
        const float vx = bx - ax, vy = by - ay;
        const float len2 = vx * vx + vy * vy;
        const float u = len2 > 1e-6f ? std::clamp(((sx - ax) * vx + (sy - ay) * vy) / len2, 0.0f, 1.0f) : 0.0f;
        const float dx = sx - (ax + u * vx), dy = sy - (ay + u * vy);
        const float d2 = dx * dx + dy * dy;
        if (d2 > sideDip * sideDip) continue;
        // Of two in the same line, the one whose place is the nearest to the point
        const float h = std::fabs(-spotDown + u * (spotDown + maxUp));
        if (h < bestH) {
            bestH = h;
            best = static_cast<int>(i);
            if (heightOut) *heightOut = -spotDown + u * (spotDown + maxUp);
        }
    }
    return best;
}

bool RaisedSpotCache::matches(const OverlayAppState& st, float sx, float sy, float sideDip) const {
    const auto& map = st.nativeMap;
    return m_owner == &st && m_revision == st.gameBlipRevision &&
           m_sx == sx && m_sy == sy + st.pausePinLift() &&
           m_viewW == st.viewW && m_viewH == st.viewH && m_sideDip == sideDip &&
           m_map.active == map.active && m_map.zPlane == map.zPlane &&
           m_map.inInterior == map.inInterior && m_map.hasFlatZ == map.hasFlatZ &&
           m_map.flatZ == map.flatZ && m_map.heightGrid.get() == map.heightGrid.get() &&
           m_map.vpW == map.vpW && m_map.vpH == map.vpH && m_map.fullComposite.equals(map.fullComposite);
}

int RaisedSpotCache::pick(const OverlayAppState& st, float sx, float sy, float& height, float sideDip) {
    if (!matches(st, sx, sy, sideDip)) {
        m_owner = &st;
        m_revision = st.gameBlipRevision;
        m_map = st.nativeMap;
        m_sx = sx;
        m_sy = sy + st.pausePinLift();
        m_viewW = st.viewW;
        m_viewH = st.viewH;
        m_sideDip = sideDip;
        m_height = 0;
        const std::vector<float>* baseZs = st.nativePauseMap() && st.pausePlane() ? nullptr : &st.gameBlipSpotZs;
        m_spot = pickRaisedSpot(m_map, m_viewW, m_viewH, m_sx, m_sy, st.gameBlipSpots,
                                14.0f, 320.0f, sideDip, &m_height, baseZs);
    }
    height = m_height;
    return m_spot;
}

namespace {

struct PinHitSearch {
    MarkerRef currentHover{};
    MarkerRef best{};
    float bestD2 = 0.0f;
    float hoverD2 = 0.0f;
    float releaseD2 = 0.0f;

    PinHitSearch(float radiusDip, float releaseRadiusDip, MarkerRef hover)
        : currentHover(hover),
          bestD2(radiusDip * radiusDip),
          hoverD2(releaseRadiusDip * releaseRadiusDip),
          releaseD2(releaseRadiusDip * releaseRadiusDip) {}

    void consider(MarkerRef ref, float px, float py, float sx, float sy, float rowRadius) {
        const float dx = px - sx;
        const float dy = py - sy;
        const float d2 = dx * dx + dy * dy;
        const float rowRel = rowRadius + 4.0f;
        if (ref == currentHover && d2 < rowRel * rowRel && d2 < hoverD2) hoverD2 = d2;
        if (d2 < rowRadius * rowRadius && d2 < bestD2) {
            bestD2 = d2;
            best = ref;
        }
    }

    MarkerRef finish(float* outDistDip) const {
        const bool keepHover = currentHover.valid() && hoverD2 < releaseD2 &&
                               (!best.valid() || std::sqrt(hoverD2) <= std::sqrt(bestD2) + 3.0f);
        if (keepHover) {
            if (outDistDip) *outDistDip = std::sqrt(hoverD2);
            return currentHover;
        }
        if (best.valid() && outDistDip) *outDistDip = std::sqrt(bestD2);
        return best;
    }
};

float pinHitRadiusForMarker(const OverlayAppState& st, const Marker* m, float radiusDip) {
    if (m && st.underGameBlip(*m)) {
        return std::max(radiusDip, 28.0f);
    }
    return radiusDip;
}

bool isLiveMarkerVisibleForPick(const OverlayAppState& st, const Dataset& ds, const Marker& m) {
    if (m.catIndex >= 0 && !ds.categories[m.catIndex].enabled) return false;
    if (!st.data.inDistrict(m)) return false;
    if (st.hidingCollected() && m.collectedCached) return false;
    return st.pinLayer(m) != OverlayAppState::PinLayer::Hidden;  // past the game's limit, or not published yet
}

struct LivePickRect {
    bool valid = false;
    double minWx = 0.0, minWy = 0.0, maxWx = 0.0, maxWy = 0.0;
};

LivePickRect buildLivePickRect(const OverlayAppState& st) {
    LivePickRect r{};
    r.valid = st.nativeMap.visibleWorldRect(st.viewW, st.viewH, 32.0f, r.minWx, r.minWy, r.maxWx, r.maxWy);
    if (r.valid) {
        const double padM = static_cast<double>(st.data.searchCircleM) + 450.0;
        r.minWx -= st.cfg.offsetWx + padM;
        r.maxWx -= st.cfg.offsetWx - padM;
        r.minWy -= st.cfg.offsetWy + padM;
        r.maxWy -= st.cfg.offsetWy - padM;
    }
    return r;
}

void collectLivePickCandidates(const Dataset& ds, const LivePickRect& rect, std::vector<int>& out) {
    if (rect.valid) {
        ds.queryWorldRect(rect.minWx, rect.minWy, rect.maxWx, rect.maxWy, out);
        return;
    }
    out.resize(ds.markers.size());
    for (int i = 0; i < static_cast<int>(ds.markers.size()); ++i) out[i] = i;
}

void scanDatasetLivePins(const OverlayAppState& st, const Dataset& ds, const LivePickRect& rect,
                         float sx, float sy, float radiusDip, std::vector<int>& candidates,
                         PinHitSearch& search) {
    if (!ds.loaded) return;
    const bool onCard = st.mapMask.contains(sx, sy);  // on the game's card: only the blips it can be about
    collectLivePickCandidates(ds, rect, candidates);
    for (int i : candidates) {
        const Marker& m = ds.markers[i];
        if (!isLiveMarkerVisibleForPick(st, ds, m)) continue;
        float px = 0.0f, py = 0.0f;
        if (!st.projectPausePin(m, px, py)) continue;
        const bool gameBlip = st.underGameBlip(m);
        if (st.mapMask.hidesPin(px, py, gameBlip) || (onCard && !gameBlip)) continue;
        search.consider(MarkerRef{ds.source, i}, px, py, sx, sy, pinHitRadiusForMarker(st, &m, radiusDip));
    }
}

}  // namespace

MarkerRef InputController::pickProjectedPinNear(const OverlayAppState& st, float sx, float sy, float radiusDip,
                                               MarkerRef currentHover, float* outDistDip) const {
    if (!st.cfg.overlayEnabled || st.mapMask.containsFixed(sx, sy)) return {};
    if (st.visiblePins.empty() && st.nativeMap.active) {
        return pickLiveMapPinNear(st, sx, sy, radiusDip, currentHover, outDistDip);
    }
    const float farthest = std::max(radiusDip, 28.0f) + 4.0f;
    PinHitSearch search(radiusDip, farthest, currentHover);
    const bool onCard = st.mapMask.contains(sx, sy);  // on the game's card: only the blips it can be about
    for (const auto& pin : st.visiblePins) {
        const float dx = pin.sx - sx, dy = pin.sy - sy;
        if (dx * dx + dy * dy >= farthest * farthest) continue;  // before the lookups: thousands of pins, each frame
        const Marker* m = st.data.getMarker(pin.ref);
        const bool gameBlip = m && st.underGameBlip(*m);
        if (st.mapMask.hidesPin(pin.sx, pin.sy, gameBlip) || (onCard && !gameBlip)) continue;
        if (st.hidingCollected() && st.data.isCollected(pin.ref)) continue;
        const float rowRadius = pinHitRadiusForMarker(st, m, radiusDip);
        search.consider(pin.ref, pin.sx, pin.sy, sx, sy, rowRadius);
    }
    return search.finish(outDistDip);
}

MarkerRef InputController::pickLiveMapPinNear(const OverlayAppState& st, float sx, float sy, float radiusDip,
                                              MarkerRef currentHover, float* outDistDip) const {
    if (!st.nativeMap.active || st.viewW <= 1.0f || st.viewH <= 1.0f) return {};
    PinHitSearch search(radiusDip, std::max(radiusDip, 28.0f) + 4.0f, currentHover);
    const LivePickRect rect = buildLivePickRect(st);
    std::vector<int> candidates;
    if (st.cfg.source == MapSource::Gamersky || st.cfg.source == MapSource::Both) {
        scanDatasetLivePins(st, st.data.gamersky, rect, sx, sy, radiusDip, candidates, search);
    }
    if (st.cfg.source == MapSource::MapGenie || st.cfg.source == MapSource::Both) {
        scanDatasetLivePins(st, st.data.mapgenie, rect, sx, sy, radiusDip, candidates, search);
    }
    return search.finish(outDistDip);
}

MarkerRef InputController::pickMapMarkerAt(RaisedSpotCache& raised, const OverlayAppState& st, float sx, float sy, float pinRadiusDip,
                                           float raisedSideDip, float raisedMatchDip, MarkerRef currentHover,
                                           float* outRaisedHeight, float* outPinX, float* outPinY,
                                           float* outHitDistDip) const {
    if (!st.cfg.overlayEnabled || st.mapMask.containsFixed(sx, sy)) return {};
    float hitDist = std::numeric_limits<float>::max();
    MarkerRef picked = pickProjectedPinNear(st, sx, sy, pinRadiusDip, currentHover, &hitDist);
    if (picked.valid()) {
        if (outHitDistDip) *outHitDistDip = hitDist;
        return picked;
    }
    if (st.gameBlipSpots.empty()) return {};
    float height = 0.0f, gx2 = 0.0f, gy2 = 0.0f;
    const int spot = raised.pick(st, sx, sy, height, raisedSideDip);
    if (spot < 0) return {};
    if (st.projectPausePin(st.gameBlipSpots[spot].first, st.gameBlipSpots[spot].second, st.gameBlipSpotZ(spot), gx2, gy2)) {
        float pinDist = std::numeric_limits<float>::max();
        picked = pickProjectedPinNear(st, gx2, gy2, raisedMatchDip, currentHover, &pinDist);
        if (picked.valid()) {
            if (outRaisedHeight) *outRaisedHeight = height;
            if (outPinX) *outPinX = gx2;
            if (outPinY) *outPinY = gy2;
            if (outHitDistDip) *outHitDistDip = std::hypot(sx - gx2, sy - gy2);
        }
    }
    return picked;
}

// A key the player gave to an action keeps to it: the delay's keys follow the keyboard, and may land on one
static bool keyOfAnAction(const Config& cfg, UINT vk) {
    for (int i = 0; i < kKeyActions; ++i) {
        if (cfg.key(static_cast<KeyAction>(i)) == vk) return true;
    }
    return false;
}

// A change of the player's to a marker: shown, then written
static void keepEdit(OverlayAppState& st, const std::string& key) {
    st.data.applyEdit(key, st.edits.find(key));
    if (!st.edits.save()) st.showToast(tr(st, "survey.failed"), 5.0);  // tried again by itself
}

void InputController::nudgeSyncDelay(OverlayAppState& st, int steps) {
    if (steps == 0) return;
    // From the delay in use: a manual step takes over from the automatic one without a jump
    st.cfg.syncDelayMs = std::clamp(st.syncDelayMs() + steps * 5, -50, 150);
    st.cfg.autoSync = false;
    st.saveConfig();
    wchar_t buf[160];
    std::swprintf(buf, 160, showDelayKeys(tr(st, "input.motion_sync_delay_d_ms_pins"), true).c_str(),
                  st.cfg.syncDelayMs);
    st.showToast(buf, 2.4);
}

void InputController::performQuickCollect(OverlayAppState& st) {
    collectMarker(st, st.activeDetailMarker());
}

void InputController::collectMarker(OverlayAppState& st, const MarkerRef& target) {
    if (!target.valid()) return;
    bool nowC = st.data.toggleCollected(target);
    const Marker* m = st.data.getMarker(target);
    std::wstring prefix = nowC ? tr(st, "input.collected")
                               : tr(st, "input.unmarked");
    std::wstring msg = prefix + (m ? m->displayTitle() : L"");
    st.showToast(msg, 2.2);
    vh::notify(MapDataStore::wideToUtf8(msg));
}

void InputController::performQuickTeleport(OverlayAppState& st, SharedBridge& bridge) {
    teleportTo(st, bridge, st.activeDetailMarker());
}

// To a marker's place as the player is shown it: a search circle's centre while it is in one
void InputController::teleportTo(OverlayAppState& st, SharedBridge& bridge, const MarkerRef& target) {
    if (!target.valid()) return;
    if (st.unsupportedGame) {  // the ground and collision functions were only checked on the known build
        st.showToast(tr(st, "game.unsupported"), 4.0);
        return;
    }
    if (const Marker* m = st.data.getMarker(target)) {
        double wx = 0.0, wy = 0.0;
        st.markerWorldPos(*m, wx, wy);
        const auto& title = m->displayTitle();
        const bool there = !st.data.vague(*m) && st.cfg.offsetWx == 0.0 && st.cfg.offsetWy == 0.0;
        float lookZ = m->wz;
        const bool markerZ = there && !m->moved && m->hasWz && (m->exact3d || teleportMapZ(m->wz, lookZ));
        bridge.requestTeleport(wx, wy, MapDataStore::wideToUtf8(title),
                               MapDataStore::wideToUtf8(tr(st, "teleport.not_ready")),
                               MapDataStore::wideToUtf8(tr(st, "teleport.failed")),
                               MapDataStore::wideToUtf8(tr(st, "teleport.done")),
                               (there && m->moved) || markerZ, markerZ ? lookZ : m->oz, markerZ);
        st.showToast(std::wstring(tr(st, "input.teleporting_to")) + title, 2.5);
        if (st.menuOpen && m_onToggleMenu) m_onToggleMenu(false);
    }
}

void InputController::routeTo(OverlayAppState& st, SharedBridge& bridge, const PlayerTelemetry& tel,
                              const MarkerRef& target, const char* toastKey) {
    const Marker* m = st.data.getMarker(target);
    if (!m) return;
    double wx = 0.0, wy = 0.0;
    st.markerWorldPos(*m, wx, wy);
    if (!bridge.routePending()) st.routeReplaces = st.routeMarker.valid() && tel.waypointActive;
    bridge.requestRoute(wx, wy);
    st.routeWaiting = true;
    st.routeMarker = target;
    st.routeWx = wx;
    st.routeWy = wy;
    st.routeSetAt = st.routeAppliedAt = st.animTime;
    if (!toastKey) return;
    wchar_t buf[256];
    const double dist = tel.valid ? std::hypot(wx - tel.wx, wy - tel.wy) : 0.0;
    std::swprintf(buf, 256, tr(st, toastKey), m->displayTitle().c_str(), dist);
    st.showToast(buf, 3.0);
}

// Takes off the mod's route, in the game or on its way there, never the player's own destination
void InputController::clearRoute(OverlayAppState& st, SharedBridge& bridge, const PlayerTelemetry& tel) {
    const bool waiting = bridge.routePending();
    if (st.routeMarker.valid() && (tel.waypointActive || waiting)) {
        bridge.requestRouteClear(tel.waypointOwn || (waiting && !st.routeReplaces));
    }
    st.routeMarker = {};
    st.routeWaiting = false;
}

void InputController::startTour(OverlayAppState& st, SharedBridge& bridge, const PlayerTelemetry& tel, double sx,
                                double sy, MapSource onlySource, int onlyCat) {
    std::vector<MarkerRef> refs;
    st.data.uncollectedRefs(st.cfg.source, onlySource, onlyCat, refs);
    std::vector<TourPoint> pts;
    pts.reserve(refs.size());
    for (size_t i = 0; i < refs.size(); ++i) {
        if (const Marker* m = st.data.getMarker(refs[i])) {
            double wx = 0.0, wy = 0.0;
            st.data.shownPos(*m, wx, wy);  // a search circle's centre: its order gives nothing away
            pts.push_back({wx, wy, static_cast<int>(i)});
        }
    }
    const auto plan = planTour(std::move(pts), sx, sy, static_cast<size_t>(std::clamp(st.cfg.tourLength, 5, 20)));
    if (plan.empty()) {
        st.showToast(tr(st, "input.route_none"), 3.0);
        return;
    }
    st.tourStops.clear();
    for (const auto& p : plan) st.tourStops.push_back(refs[static_cast<size_t>(p.id)]);
    st.tourIndex = 0;
    st.tourReached = false;
    goToTourStop(st, bridge, tel);
}

void InputController::goToTourStop(OverlayAppState& st, SharedBridge& bridge, const PlayerTelemetry& tel) {
    while (st.tourIndex < st.tourStops.size()) {
        const Marker* m = st.data.getMarker(st.tourStops[st.tourIndex]);
        if (m && !m->collectedCached) break;
        ++st.tourIndex;  // found meanwhile
    }
    if (st.tourIndex >= st.tourStops.size()) {
        endTour(st, bridge, tel, "input.tour_done");
        return;
    }
    // The nearest of the stops left, from where the player is now: the order planned at the start is the shortest
    // walk in all, but from a stop it may send the player past a nearer one (seen in game, 195 m instead of 137)
    if (tel.valid) {
        size_t best = st.tourIndex;
        double bestD = -1.0;
        for (size_t i = st.tourIndex; i < st.tourStops.size(); ++i) {
            const Marker* c = st.data.getMarker(st.tourStops[i]);
            if (!c || c->collectedCached) continue;
            double wx = 0.0, wy = 0.0;
            st.markerWorldPos(*c, wx, wy);
            const double d = std::hypot(wx - tel.wx, wy - tel.wy);
            if (bestD < 0.0 || d < bestD) {
                best = i;
                bestD = d;
            }
        }
        std::swap(st.tourStops[st.tourIndex], st.tourStops[best]);
    }
    st.tourReached = false;
    const MarkerRef stop = st.tourStops[st.tourIndex];
    routeTo(st, bridge, tel, stop, nullptr);
    const Marker* m = st.data.getMarker(stop);
    wchar_t buf[256];
    const double dist = tel.valid ? std::hypot(st.routeWx - tel.wx, st.routeWy - tel.wy) : 0.0;
    std::swprintf(buf, 256, tr(st, st.nativeMap.active ? "input.tour_stop_on_close" : "input.tour_stop"),
                  static_cast<int>(st.tourIndex + 1), static_cast<int>(st.tourStops.size()),
                  m ? m->displayTitle().c_str() : L"", dist);
    st.showToast(buf, 3.5);
}

void InputController::endTour(OverlayAppState& st, SharedBridge& bridge, const PlayerTelemetry& tel, const char* toastKey) {
    st.tourStops.clear();
    st.tourIndex = 0;
    st.tourReached = false;
    clearRoute(st, bridge, tel);
    if (toastKey) st.showToast(tr(st, toastKey), 3.0);
}

void InputController::followTour(OverlayAppState& st, SharedBridge& bridge, const PlayerTelemetry& tel) {
    if (st.tourIndex >= st.tourStops.size()) {
        endTour(st, bridge, tel, nullptr);
        return;
    }
    const Marker* m = st.data.getMarker(st.tourStops[st.tourIndex]);
    bool next = !m || m->collectedCached;
    if (!next && tel.valid) {
        // Reached, then left: the stop is behind the player, found or not (many have nothing the game reports).
        // A stop in a search circle is reached inside the circle, and left past its edge.
        const double d = std::hypot(st.routeWx - tel.wx, st.routeWy - tel.wy);
        const double circle = m && st.data.vague(*m) ? static_cast<double>(st.data.searchCircleM) : 0.0;
        if (d < std::max(kTourReachM, circle)) st.tourReached = true;
        else if (st.tourReached && d > std::max(kTourLeftM, circle + 50.0)) next = true;
    }
    if (next) {
        ++st.tourIndex;
        goToTourStop(st, bridge, tel);
    }
}

void InputController::performRoute(OverlayAppState& st, SharedBridge& bridge, const PlayerTelemetry& tel, bool tour) {
    if (!bridge.routesAvailable.load(std::memory_order_acquire)) {
        st.showToast(tr(st, "game.unsupported"), 4.0);
        return;
    }
    if (st.nativeMap.active || st.menuOpen) {
        const MarkerRef target = st.activeDetailMarker();
        const bool onMark = st.pointerOnRoute();
        if (!target.valid() && !onMark) return;
        st.routeWaiting = bridge.routePending();
        if ((onMark || st.onRouteSpot(target)) && st.routeOn(tel)) {  // the same spot again: the route is taken off
            if (st.tourActive()) {
                endTour(st, bridge, tel, "input.tour_stopped");
                return;
            }
            clearRoute(st, bridge, tel);
            // As it was set: the game takes it off once its map closes
            st.showToast(tr(st, st.nativeMap.active ? "input.route_cleared_on_close" : "input.route_cleared"), 2.6);
            return;
        }
        if (!target.valid()) return;
        if (tour) {  // the marker's category, from the player (from the marker without a player)
            const Marker* m = st.data.getMarker(target);
            if (!m) return;
            const double sx = tel.valid ? tel.wx - st.cfg.offsetWx : m->wx;
            const double sy = tel.valid ? tel.wy - st.cfg.offsetWy : m->wy;
            startTour(st, bridge, tel, sx, sy, target.source, m->catIndex);
            return;
        }
        st.tourStops.clear();
        // The game holds the mod's script while its map is open: the destination is set as the map closes
        routeTo(st, bridge, tel, target, st.nativeMap.active ? "input.route_to_on_close" : "input.route_to");
        return;
    }
    routeFromPlayer(st, bridge, tel, tour, st.cfg.source, -1);  // while playing: the filters
}

void InputController::routeFromPlayer(OverlayAppState& st, SharedBridge& bridge, const PlayerTelemetry& tel, bool tour,
                                      MapSource onlySource, int onlyCat) {
    if (!tel.valid) return;
    const double sx = tel.wx - st.cfg.offsetWx, sy = tel.wy - st.cfg.offsetWy;
    if (tour) {
        startTour(st, bridge, tel, sx, sy, onlySource, onlyCat);
        return;
    }
    st.tourStops.clear();
    const MarkerRef closest = st.data.nearestUncollectedRef(st.cfg.source, sx, sy, onlySource, onlyCat);
    if (!closest.valid()) {
        st.showToast(tr(st, "input.route_none"), 3.0);
        return;
    }
    routeTo(st, bridge, tel, closest, "input.route_to");
}

// The nearest marker left of a line of the checklist, whatever the filters; again: takes the route off
void InputController::goToLine(OverlayAppState& st, SharedBridge& bridge, const PlayerTelemetry& tel, int lineIdx) {
    goToCategories(st, bridge, tel, progressLines()[static_cast<size_t>(lineIdx)].categories);
}

void InputController::goToCategories(OverlayAppState& st, SharedBridge& bridge, const PlayerTelemetry& tel, const std::vector<int>& categories) {
    if (!bridge.routesAvailable.load(std::memory_order_acquire)) {
        st.showToast(tr(st, "game.unsupported"), 4.0);
        return;
    }
    if (!tel.valid) {
        st.showToast(tr(st, "progress.unknown"), 3.0);
        return;
    }
    if (st.routeOfCategories(categories, tel)) {
        endTour(st, bridge, tel, nullptr);
        return;
    }
    st.tourStops.clear();
    MarkerRef best;
    double bestM = 0.0;
    const int district = std::exchange(st.data.districtFilter, -1);  // everywhere, whatever district is looked at
    for (int id : categories) {
        const auto it = st.data.mapgenie.catIdToIndex.find(id);
        if (it == st.data.mapgenie.catIdToIndex.end()) continue;
        double d = 0.0;
        const MarkerRef closest = st.data.nearestUncollectedRef(st.cfg.source, tel.wx - st.cfg.offsetWx, tel.wy - st.cfg.offsetWy,
                                                             MapSource::MapGenie, it->second, {}, &d);
        if (closest.valid() && (!best.valid() || d < bestM)) {
            best = closest;
            bestM = d;
        }
    }
    st.data.districtFilter = district;
    if (best.valid()) routeTo(st, bridge, tel, best, "input.route_to");
    else st.showToast(tr(st, "input.route_none"), 3.0);
}

void InputController::setSearchCircle(OverlayAppState& st, SharedBridge& bridge, const PlayerTelemetry& tel, int metres) {
    st.cfg.searchCircleM = metres;
    st.data.searchCircleM = metres;
    st.saveConfig();
    // The game's destination follows: on the new circle, or on the exact spot
    st.routeWaiting = bridge.routePending();
    if (st.routeOn(tel)) routeTo(st, bridge, tel, st.routeMarker, nullptr);
}

void InputController::revealMarker(OverlayAppState& st, SharedBridge& bridge, const PlayerTelemetry& tel,
                                   const MarkerRef& target) {
    if (!st.data.reveal(target)) return;
    const Marker* m = st.data.getMarker(target);
    st.showToast(std::wstring(tr(st, "input.revealed")) + (m ? m->displayTitle() : L""), 2.6);
    // The game's destination on it goes to the exact spot too
    st.routeWaiting = bridge.routePending();
    if (target == st.routeMarker && st.routeOn(tel)) routeTo(st, bridge, tel, target, nullptr);
}

void InputController::onPadCommand(OverlayAppState& st, SharedBridge& bridge, const PlayerTelemetry& tel,
                                   PadCommand command) {
    const Category* cat = st.padCategory();
    if (!cat) st.padCat = -1;
    switch (command) {
        case PadCommand::Route:
        case PadCommand::Tour: {
            if (!bridge.routesAvailable.load(std::memory_order_acquire)) {
                st.showToast(tr(st, "game.unsupported"), 4.0);
                return;
            }
            // A route of the mod's already: this line takes it off (the menu shows it so)
            st.routeWaiting = bridge.routePending();
            if (command == PadCommand::Route && st.routeOn(tel)) {
                if (st.tourActive()) {
                    endTour(st, bridge, tel, "input.tour_stopped");
                    return;
                }
                clearRoute(st, bridge, tel);
                st.showToast(tr(st, "input.route_cleared"), 2.2);
                return;
            }
            routeFromPlayer(st, bridge, tel, command == PadCommand::Tour, cat ? st.padCatSource : st.cfg.source,
                            cat ? st.padCat : -1);
            return;
        }
        case PadCommand::DistrictPrev:
        case PadCommand::DistrictNext: {  // the player's filters, then each district with something left
            if (!st.districtsAvailable()) return;
            const auto counts = st.districtCounts();
            std::vector<int> choices{-1};
            for (int d : st.districtOrder(counts)) if (counts[d].left > 0) choices.push_back(d);
            const auto now = std::find(choices.begin(), choices.end(), st.data.districtFilter);
            const size_t n = choices.size(), at = now == choices.end() ? 0 : static_cast<size_t>(now - choices.begin());
            const int next = choices[command == PadCommand::DistrictNext ? (at + 1) % n : (at + n - 1) % n];
            if (next < 0 || !st.startDistrictFocus(next)) st.endProgressFocus();
            st.padCat = -1;  // of the categories shown before
            if (st.focusActive()) {  // the full menu then opens on the district, not on filters that are set aside
                st.progressByDistrict = true;
                if (st.activeTab == MenuTab::Filters || st.activeTab == MenuTab::Search || st.activeTab == MenuTab::Home) st.activeTab = MenuTab::Progress;
            }
            return;
        }
        case PadCommand::CategoryPrev:
        case PadCommand::CategoryNext: {
            // The filters, then each category shown with something left to find, in the menu's order
            std::vector<std::pair<MapSource, int>> cats{{st.cfg.source, -1}};
            const auto addFrom = [&](const Dataset& ds) {
                if (!ds.loaded) return;
                for (const auto& g : ds.groups) {
                    for (int ci : g.categoryIndices) {
                        const Category& c = ds.categories[ci];
                        int found = 0, total = 0;
                        if (c.enabled) st.data.categoryCounts(ds.source, ci, found, total);
                        if (found < total) cats.push_back({ds.source, ci});
                    }
                }
            };
            if (st.cfg.source == MapSource::Gamersky || st.cfg.source == MapSource::Both) addFrom(st.data.gamersky);
            if (st.cfg.source == MapSource::MapGenie || st.cfg.source == MapSource::Both) addFrom(st.data.mapgenie);
            size_t at = 0;
            for (size_t i = 1; i < cats.size(); ++i) {
                if (st.padCat >= 0 && cats[i].first == st.padCatSource && cats[i].second == st.padCat) at = i;
            }
            const size_t n = cats.size();
            at = command == PadCommand::CategoryNext ? (at + 1) % n : (at + n - 1) % n;
            st.padCatSource = cats[at].first;
            st.padCat = cats[at].second;
            return;
        }
        case PadCommand::Collect: {
            MarkerRef target = st.routeMarker;
            if (!target.valid() && tel.valid) {
                double d = 0.0;
                target = st.data.nearestUncollectedRef(st.cfg.source, tel.wx - st.cfg.offsetWx, tel.wy - st.cfg.offsetWy,
                                                       cat ? st.padCatSource : st.cfg.source, cat ? st.padCat : -1, {}, &d,
                                                       true);  // where the player stands: the exact spot, circle or not
                if (d > kPadCollectM) target = {};
            }
            if (!target.valid()) {
                wchar_t buf[160];
                std::swprintf(buf, 160, tr(st, "input.pad_nothing_near"), kPadCollectM);
                st.showToast(buf, 3.0);
                return;
            }
            const Marker* m = st.data.getMarker(target);
            if (m && !m->collectedCached) collectMarker(st, target);  // only ever ticks: the toast says which
            return;
        }
        case PadCommand::TourShorter:
        case PadCommand::TourLonger: {  // 5, 10, 15, 20, round
            const int now = std::clamp((st.cfg.tourLength + 2) / 5 * 5, 5, 20);
            st.cfg.tourLength = command == PadCommand::TourLonger ? (now >= 20 ? 5 : now + 5) : (now <= 5 ? 20 : now - 5);
            st.saveConfig();
            return;
        }
        case PadCommand::CircleSmaller:
        case PadCommand::CircleLarger: {
            constexpr int n = static_cast<int>(std::size(Config::kSearchCircles));
            int cur = 0;
            for (int i = 0; i < n; ++i) if (st.cfg.searchCircleM == Config::kSearchCircles[i]) cur = i;
            cur = (cur + (command == PadCommand::CircleLarger ? 1 : n - 1)) % n;
            setSearchCircle(st, bridge, tel, Config::kSearchCircles[cur]);
            return;
        }
        case PadCommand::Reveal:
            revealMarker(st, bridge, tel, st.routeMarker);
            return;
        case PadCommand::Teleport: {  // the route's marker, or the nearest one left of the choice
            MarkerRef target = st.routeMarker.valid() && tel.waypointActive ? st.routeMarker : MarkerRef{};
            if (!target.valid() && tel.valid) {
                target = st.data.nearestUncollectedRef(st.cfg.source, tel.wx - st.cfg.offsetWx, tel.wy - st.cfg.offsetWy,
                                                       cat ? st.padCatSource : st.cfg.source, cat ? st.padCat : -1);
            }
            if (!target.valid()) {
                st.showToast(tr(st, "input.route_none"), 3.0);
                return;
            }
            teleportTo(st, bridge, target);
            return;
        }
        // The display section: the same settings as in the mod's menu
        case PadCommand::ToggleMapIcons:
            executeButton(st, bridge, tel, SET_OVERLAY_ENABLED);
            return;
        case PadCommand::MinimapPrev:
        case PadCommand::MinimapNext:
            executeButton(st, bridge, tel, SET_MINIMAP_MODE, command == PadCommand::MinimapNext ? 1 : -1);
            return;
        case PadCommand::ToggleCollected:
            executeButton(st, bridge, tel, SET_HIDE_COLLECTED);
            return;
        case PadCommand::None:
            return;
    }
}

void InputController::followRoute(OverlayAppState& st, SharedBridge& bridge, const PlayerTelemetry& tel) {
    st.routeWaiting = bridge.routePending();
    if (st.routeWaiting) st.routeAppliedAt = st.animTime;
    if (!st.routeMarker.valid() || st.animTime - st.routeSetAt < 2.0) return;
    // Another destination on the map: the player's own, the route is no longer the mod's. Not while the route waits
    // for the map to close: the one read is from before it, and the route came up later with nothing to take it off (#46)
    if (tel.waypointActive && st.animTime - st.routeAppliedAt >= 2.0 && std::hypot(tel.waypointWx - st.routeWx, tel.waypointWy - st.routeWy) > 15.0) {
        st.routeMarker = {};
        if (st.tourActive()) endTour(st, bridge, tel, "input.tour_stopped");
        return;
    }
    if (st.tourActive()) {
        followTour(st, bridge, tel);
        return;
    }
    const Marker* m = st.data.getMarker(st.routeMarker);
    if (!m || !m->collectedCached) return;
    if (!st.cfg.routeNext) return clearRoute(st, bridge, tel);  // forgotten without this, it stayed on the map (#46)
    if (!tel.valid) return;  // the player is missing for a moment: looked at again
    const MarkerRef done = st.routeMarker;
    const MarkerRef next = st.data.nearestUncollectedRef(st.cfg.source, tel.wx - st.cfg.offsetWx, tel.wy - st.cfg.offsetWy,
                                                        done.source, m->catIndex, done);
    if (next.valid()) {
        routeTo(st, bridge, tel, next, "input.route_next");
    } else {
        clearRoute(st, bridge, tel);
        const Category* cat = st.data.getCategory(done);
        wchar_t buf[256];
        std::swprintf(buf, 256, tr(st, "input.route_category_done"), cat ? cat->displayName().c_str() : L"");
        st.showToast(buf, 3.5);
    }
}

void InputController::saveNamedPreset(OverlayAppState& st) {
    using Stored = MapDataStore::PresetStored;
    const Stored stored = st.data.storePreset(st.presetName);
    if (stored == Stored::Invalid) return;  // nothing typed yet: the field stays open
    if (stored == Stored::Full) {
        wchar_t buf[160];
        std::swprintf(buf, 160, tr(st, "input.preset_limit_d"), static_cast<int>(MapDataStore::kMaxPresets));
        st.showToast(buf, 3.5);
        return;
    }
    const bool written = st.savePresets();
    st.showToast(written ? tr(st, stored == Stored::Added ? "input.preset_saved" : "input.preset_replaced") + st.presetName
                         : std::wstring(tr(st, "input.preset_not_written")), written ? 2.4 : 4.0);
    st.leavePresetEditing();
}

// A copy of the list: asked first, restored at the second click. Out of reach: the same as now, or unreadable.
static void clickProgressCopy(OverlayAppState& st, int idx) {
    const bool asked = st.restoreArmed == idx;
    if (idx >= static_cast<int>(st.progressCopies.size())) return;
    const ProgressCopy copy = st.progressCopies[idx];
    if (!copy.readable || st.isCurrentProgress(copy)) {
        st.restoreArmed = -1;
        return;
    }
    if (!asked) {
        st.restoreArmed = idx;
        st.restoreArmedAt = st.animTime;
        return;
    }
    if (st.animTime - st.restoreArmedAt < OverlayAppState::kRestoreWaitSec) return;
    const bool done = st.data.restoreProgress(copy, ProgressStore::now());
    st.readProgressCopies();
    if (!done) {
        st.showToast(tr(st, "input.restore_failed"), 5.0);
        return;
    }
    st.searchDirty = true;
    wchar_t buf[200];
    std::swprintf(buf, 200, tr(st, "input.restore_done"), static_cast<int>(copy.collected.size()));
    st.showToast(buf, 4.0);
}

void InputController::resetMapPointer(OverlayAppState& st) {
    st.hoveredMarker = {};
    m_padSelector = false;
    m_haveSelectorRef = false;
    m_gameCursorEverMoved = false;
    m_lastPointerWasPad = false;
    m_hasAltPadProbe = false;
    m_mapPadHold = {};
    st.mapPadHolding = 0;
    st.mapPadProgress = 0.0f;
}

void InputController::toggleOverlay(OverlayAppState& st) {
    st.cfg.overlayEnabled = !st.cfg.overlayEnabled;
    if (!st.cfg.overlayEnabled) {
        // Mouse and keyboard messages can arrive before the next draw.
        // Drop the map hit list now, keeping explicit menu selections.
        st.visiblePins.clear();
        if (st.hoveredMarker.valid() && !st.pinnedMarker.valid()) st.detailScroll = 0.0f;
        resetMapPointer(st);
    }
    st.saveConfig();
    st.showToast(st.cfg.overlayEnabled
        ? tr(st, "input.native_map_overlay_on")
        : tr(st, "input.native_map_overlay_hidden"));
}

void InputController::executeButton(OverlayAppState& st, SharedBridge& bridge, const PlayerTelemetry& tel, int btnId, int dir) {
    constexpr int kPresets = static_cast<int>(MapDataStore::kMaxPresets);
    const int del = btnId - BTN_USER_PRESET_DEL_0;
    const bool confirmed = del >= 0 && del < kPresets && st.presetDeleteArmed == del;
    st.presetDeleteArmed = -1;  // any other button gives up the deletion
    if (const int copy = btnId - SET_RESTORE_COPY_0; copy >= 0 && copy < OverlayAppState::kMaxCopies) {
        clickProgressCopy(st, copy);
        return;
    }
    const int tiles = static_cast<int>(menuTiles().size()) + 1;
    if (const int tile = btnId - BTN_TILE_0; tile >= 0 && tile < tiles) {
        st.toggleTile(tile);
        st.saveFilters();
        return;
    }
    if (const int tile = btnId - BTN_TILE_OPEN_0; tile >= 0 && tile < tiles) {
        st.openTile = tile;
        st.listScroll = 0.0f;
        return;
    }
    if (const int family = btnId - BTN_BADGE_FAMILY_0; family >= 0 && family < kBadgeFamilies) {
        st.badgeFamily = family;
        st.listScroll = 0.0f;
        return;
    }
    if (const int goal = btnId - BTN_HOME_GOAL_0; goal >= 0 && goal < OverlayAppState::kHomeGoals) {
        if (goal < static_cast<int>(st.homeGoals.size())) goToLine(st, bridge, tel, st.homeGoals[static_cast<size_t>(goal)]);
        return;
    }
    const int lineCount = static_cast<int>(kProgressLines);
    if (const int line = btnId - BTN_LINE_0; line >= 0 && line < lineCount) return toggleLine(st, line);
    if (const int line = btnId - BTN_LINE_GO_0; line >= 0 && line < lineCount) return goToLine(st, bridge, tel, line);
    if (const int district = btnId - BTN_DISTRICT_0; district >= 0 && district < static_cast<int>(st.data.districts.size())) return toggleDistrict(st, district);
    if (const int id = btnId - BTN_ACHIEVEMENT_0; id >= 1 && id <= kAchievements) {
        st.secretsShown.insert(id);
        return;
    }
    if (const int id = btnId - BTN_ACHIEVEMENT_GO_0; id >= 1 && id <= kAchievements) return goToCategories(st, bridge, tel, achievement(id).categories);
    if (btnId == BTN_BADGES_GAME || btnId == BTN_BADGES_MOD || btnId == BTN_HOME_ACHIEVEMENT_0 || btnId == BTN_HOME_ACHIEVEMENT_0 + 1) {
        st.modBadges = btnId == BTN_BADGES_MOD;
        st.activeTab = MenuTab::Badges;
        st.listScroll = 0.0f;
        return;
    }
    if (const int star = btnId - BTN_HOME_STAR_0; star >= 0 && star < 2) {  // to the page of its badge
        if (star < static_cast<int>(st.homeStars.size())) {
            st.badgeFamily = static_cast<int>(badges()[static_cast<size_t>(st.homeStars[static_cast<size_t>(star)].badge)].family);
            st.modBadges = true;
            st.activeTab = MenuTab::Badges;
            st.listScroll = 0.0f;
        }
        return;
    }
    st.restoreArmed = -1;
    const bool resyncAsked = st.resyncArmed;
    st.resyncArmed = false;  // any other button gives up the resync
    if (del >= 0 && del < kPresets) {
        if (!confirmed) {
            st.presetDeleteArmed = del;
        } else if (del < static_cast<int>(st.data.presets.size())) {
            const std::wstring name = st.data.presets[del].name;
            st.data.removePreset(del);
            st.showToast(st.savePresets() ? tr(st, "input.preset_deleted") + name : std::wstring(tr(st, "input.preset_not_written")));
        }
        return;
    }
    if (const int idx = btnId - BTN_USER_PRESET_0; idx >= 0 && idx < kPresets) {
        if (st.data.applyPreset(idx)) {
            st.saveFilters();
            st.showToast(tr(st, "input.preset_applied") + st.data.presets[idx].name);
        }
        return;
    }
    if (btnId >= BTN_THEME_0 && btnId < BTN_THEME_0 + Config::kIconStyles) {
        st.cfg.iconStyle = btnId - BTN_THEME_0;
        st.saveConfig();
        return;
    }
    if (btnId >= SET_KEY_0 && btnId < SET_KEY_0 + kKeyActions) {
        st.keyCapture = btnId - SET_KEY_0;
        st.showToast(tr(st, "input.key_press"), 6.0);
        return;
    }
    if (st.setupOpen) st.setupNaming = btnId == BTN_SETUP_NAME;
    if (btnId >= BTN_SETUP_CHOICE_0 && btnId <= BTN_SETUP_CHOICE_LAST) {
        applySetupChoice(st, btnId - BTN_SETUP_CHOICE_0);
        return;
    }
    switch (btnId) {
        case BTN_USER_PRESET_ADD:
            st.leavePresetEditing();
            st.presetNaming = true;
            break;
        case BTN_USER_PRESET_NAME:
            break;
        case BTN_USER_PRESET_OK:
            saveNamedPreset(st);
            break;
        case BTN_USER_PRESET_CANCEL:
            st.leavePresetEditing();
            break;
        case BTN_CLOSE_MENU:
            if (m_onToggleMenu) m_onToggleMenu(false);
            break;
        case BTN_LANG_TOGGLE:
        case SET_UI_LANGUAGE:
            st.setLanguage(st.nextLanguage());  // saves the setting
            st.showToast(tr(st, "language.toast"));
            break;
        case BTN_TAB_HOME:
        case BTN_TAB_BADGES:
        case BTN_HOME_BADGE:
            st.activeTab = btnId == BTN_TAB_HOME ? MenuTab::Home : MenuTab::Badges;
            if (btnId == BTN_HOME_BADGE) {  // the page of the last badge won
                st.modBadges = true;
                const std::string last = latestBadge(st.board.store);
                for (const auto& b : badges()) if (last == b.id) st.badgeFamily = static_cast<int>(b.family);
            }
            st.leavePresetEditing();
            st.searchFocused = false;
            st.listScroll = 0.0f;
            st.listCursor = 0;
            break;
        case BTN_STATS_ALL:
        case BTN_STATS_SESSION:
        case BTN_TAB_STATS:
            if (btnId != BTN_TAB_STATS) st.statsSession = btnId == BTN_STATS_SESSION;
            st.activeTab = MenuTab::Stats;
            st.leavePresetEditing();
            st.searchFocused = false;
            st.listScroll = 0.0f;
            st.listCursor = 0;
            break;
        case BTN_TILE_BACK:
            st.openTile = -1;
            st.listScroll = 0.0f;
            break;
        case BTN_TILE_ONLY:
            if (st.openTile < 0) break;
            st.showOnlyTile(st.openTile);
            st.saveFilters();
            break;
        case BTN_TAB_PROGRESS:
            st.activeTab = MenuTab::Progress;
            st.leavePresetEditing();
            st.searchFocused = false;
            st.listScroll = 0.0f;
            st.listCursor = 0;
            break;
        case BTN_PROGRESS_GOALS:
        case BTN_PROGRESS_DISTRICTS:
            if (st.progressByDistrict == (btnId == BTN_PROGRESS_DISTRICTS)) break;
            if (st.focusActive()) {  // chosen in the other view: it would stay without its line in sight
                st.endProgressFocus();
                st.showToast(tr(st, "input.progress_filters_back"));
            }
            st.progressByDistrict = btnId == BTN_PROGRESS_DISTRICTS;
            st.listScroll = 0.0f;
            st.listCursor = 0;
            break;
        case BTN_DISTRICT_TOUR:
            if (st.data.districtFilter < 0) break;
            if (!bridge.routesAvailable.load(std::memory_order_acquire)) {
                st.showToast(tr(st, "game.unsupported"), 4.0);
            } else if (!tel.valid) {
                st.showToast(tr(st, "progress.unknown"), 3.0);
            } else {
                routeFromPlayer(st, bridge, tel, true, st.cfg.source, -1);
            }
            break;
        case BTN_TAB_FILTERS:
            if (st.focusActive()) {  // this tab shows and changes the player's own filters
                st.endProgressFocus();
                st.showToast(tr(st, "input.progress_filters_back"));
            }
            st.activeTab = MenuTab::Filters;
            st.searchFocused = false;
            st.listScroll = 0.0f;
            st.listCursor = 0;
            break;
        case BTN_TAB_SEARCH:
            st.activeTab = MenuTab::Search;
            st.leavePresetEditing();
            st.listScroll = 0.0f;
            st.listCursor = 0;
            break;
        case BTN_TAB_SETTINGS:
            st.activeTab = MenuTab::Settings;
            st.leavePresetEditing();
            st.searchFocused = false;
            st.listScroll = 0.0f;
            st.listCursor = 0;
            break;
        case BTN_SRC_GAMERSKY:
            if (!st.cfg.sourceChoice()) break;  // its key: nothing to choose
            st.endProgressFocus();
            st.cfg.source = MapSource::Gamersky;
            st.searchDirty = true;
            st.listScroll = 0.0f;
            st.saveConfig();
            st.showToast(tr(st, "input.data_source_gamersky_zh"));
            break;
        case BTN_SRC_MAPGENIE:
            st.endProgressFocus();
            st.cfg.source = MapSource::MapGenie;
            st.searchDirty = true;
            st.listScroll = 0.0f;
            st.saveConfig();
            st.showToast(tr(st, "input.data_source_mapgenie_en"));
            break;
        case BTN_SRC_BOTH:
            if (!st.cfg.sourceChoice()) break;
            st.endProgressFocus();
            st.cfg.source = MapSource::Both;
            st.searchDirty = true;
            st.listScroll = 0.0f;
            st.saveConfig();
            st.showToast(tr(st, "input.data_source_gamersky_mapgenie_merged"));
            break;
        case BTN_PRESET_CORE:
            st.data.gamersky.applyPresetCoreCollectibles();
            st.data.mapgenie.applyPresetCoreCollectibles();
            st.saveFilters();
            st.showToast(tr(st, "input.preset_applied_core_collectibles"));
            break;
        case BTN_PRESET_PROGRESS:
            if (st.cfg.source == MapSource::Gamersky) {  // its categories are MapGenie's
                st.showToast(tr(st, "input.progress_needs_mapgenie"), 3.5);
                break;
            }
            st.applyProgressFilter();
            st.saveFilters();
            st.showToast(tr(st, "input.preset_applied_progress"), 3.0);
            break;
        case BTN_PRESET_ALL:
            st.data.gamersky.setAllCategories(true);
            st.data.mapgenie.setAllCategories(true);
            st.saveFilters();
            st.showToast(tr(st, "input.all_marker_categories_enabled"));
            break;
        case BTN_PRESET_NONE:
            st.data.gamersky.setAllCategories(false);
            st.data.mapgenie.setAllCategories(false);
            st.saveFilters();
            st.showToast(tr(st, "input.all_markers_hidden"));
            break;
        case BTN_HIDE_COLLECTED:
        case SET_HIDE_COLLECTED:
            st.cfg.hideCollected = !st.cfg.hideCollected;
            st.searchDirty = true;
            st.saveConfig();
            st.showToast(st.cfg.hideCollected
                ? tr(st, "input.hiding_collected_markers")
                : tr(st, "input.showing_collected_markers"));
            break;
        case BTN_SEARCH_BOX:
            st.activeTab = MenuTab::Search;
            st.searchFocused = true;
            break;
        case BTN_SEARCH_CLEAR:  // and back to the families
            if (st.activeTab == MenuTab::Search) {
                if (st.focusActive()) {  // that page shows and changes the player's own filters
                    st.endProgressFocus();
                    st.showToast(tr(st, "input.progress_filters_back"));
                }
                st.activeTab = MenuTab::Filters;
            }
            st.searchFocused = false;
            st.searchW.clear();
            st.searchResults.clear();
            st.searchDirty = false;
            st.listScroll = 0.0f;
            break;
        case BTN_QUICK_TAG_0:
        case BTN_QUICK_TAG_1:
        case BTN_QUICK_TAG_2:
        case BTN_QUICK_TAG_3:
        case BTN_QUICK_TAG_4: {
            st.searchW = st.quickTagTerm(btnId - BTN_QUICK_TAG_0);
            st.searchDirty = true;
            st.listScroll = 0.0f;
            st.listCursor = 0;
            break;
        }
        case BTN_DETAIL_COLLECT:
            performQuickCollect(st);
            break;
        case BTN_DETAIL_ROUTE:
            performRoute(st, bridge, tel);
            break;
        case BTN_DETAIL_TOUR:
            performRoute(st, bridge, tel, true);
            break;
        case BTN_DETAIL_TELEPORT:
            performQuickTeleport(st, bridge);
            break;
        case BTN_DETAIL_REVEAL:
            revealMarker(st, bridge, tel, st.activeDetailMarker());
            break;
        case BTN_PHOTO_PREV:
        case BTN_PHOTO_NEXT:
            if (const int count = static_cast<int>(st.card.photos.size()); count > 0) {
                st.card.index = (st.card.index + (btnId == BTN_PHOTO_NEXT ? 1 : count - 1)) % count;
            }
            break;
        case BTN_PHOTO_MAIN:
            if (st.card.index < static_cast<int>(st.card.photos.size())) {
                st.edits.edit(st.card.key).mainPhoto = st.card.photos[static_cast<size_t>(st.card.index)];
                keepEdit(st, st.card.key);
                st.card.index = 0;
            }
            break;
        case BTN_PHOTO_SHARE:
            if (const std::string to = st.shareName(); !to.empty()) {
                const auto folder = st.baseDir / OverlayAppState::kShareFolder;
                std::error_code ec;
                std::filesystem::create_directories(folder, ec);
                Picture picture;
                bool done = cardPicture(st.cardPhotoFile(st.card.photos[static_cast<size_t>(st.card.index)]), picture);
                if (const auto jpeg = done ? encodeJpeg(picture, 0.8f) : std::vector<uint8_t>{}; !jpeg.empty()) {
                    std::ofstream out(folder / to, std::ios::binary | std::ios::trunc);
                    out.write(reinterpret_cast<const char*>(jpeg.data()), static_cast<std::streamsize>(jpeg.size()));
                    out.close();
                    done = !out.fail();
                } else {
                    done = false;
                }
                wchar_t toast[256];
                std::swprintf(toast, 256, tr(st, done ? "input.photo_shared" : "input.photo_not_shared"),
                              MapDataStore::utf8ToWide(std::string(OverlayAppState::kShareFolder) + "\\" + to).c_str());
                st.showToast(toast, 7.0);
            }
            break;
        case BTN_PHOTO_DELETE:
            if (st.card.index < static_cast<int>(st.card.photos.size())) {
                const std::string& photo = st.card.photos[static_cast<size_t>(st.card.index)];
                if (st.card.deleteArmed != photo) {
                    st.card.deleteArmed = photo;
                    break;
                }
                st.card.deleteArmed.clear();
                st.photoToDelete = st.card.photos[static_cast<size_t>(st.card.index)];
                st.badPhotos.insert(st.photoToDelete);
                if (const MarkerEdit* e = st.edits.find(st.card.key); e && e->mainPhoto == st.photoToDelete) {
                    st.edits.edit(st.card.key).mainPhoto.clear();
                    keepEdit(st, st.card.key);
                }
            }
            break;
        case BTN_PLACE_HERE:
        case BTN_PLACE_ORIGINAL: {
            const Marker* m = st.data.getMarker(st.activeDetailMarker());
            if (!m) break;
            const std::string key = m->progressKey;
            const SurveyRecord* r = st.surveys.best(*m);
            if (btnId == BTN_PLACE_HERE && !r) break;
            MarkerEdit& e = st.edits.edit(key);
            e.hasPlace = e.byHand = btnId == BTN_PLACE_HERE;
            e.original = !e.hasPlace;
            const bool placed = e.hasPlace;
            if (e.hasPlace) {
                e.x = r->x;
                e.y = r->y;
                e.z = r->z;
                e.survey = r->id;
            }
            keepEdit(st, key);
            if (const MarkerRef ref = st.data.refOf(key); st.routeMarker == ref) routeTo(st, bridge, tel, ref, nullptr);  // the route follows
            st.showToast(tr(st, placed ? "input.placed_here" : "input.placed_original"), 3.0);
            break;
        }
        case BTN_NOTE_EDIT:
            if (const Marker* m = st.data.getMarker(st.activeDetailMarker()); m && !st.data.vague(*m)) {
                st.pinnedMarker = st.activeDetailMarker();
                st.noteKey = m->progressKey;
                TextBox shown;
                shown.set(m->displayDescription());
                st.noteBefore = shown.text();
                const auto draft = st.noteDrafts.find(st.noteKey);
                st.note.set(draft != st.noteDrafts.end() ? draft->second : st.noteBefore);
                st.noteScroll = 0.0f;
                st.noteLeaveAsked = st.noteLines = st.noteClicked = false;
                st.noteEditing = true;
                st.searchFocused = false;
            }
            break;
        case BTN_NOTE_SAVE:
        case BTN_NOTE_ORIGINAL: {
            if (!st.noteEditing) break;
            const std::string key = st.noteKey;
            const Marker* m = st.data.getMarker(st.data.refOf(key));
            if (!m) break;
            TextBox guide;
            guide.set(m->guideText());
            std::wstring text = st.note.text();
            while (!text.empty() && (text.back() == L' ' || text.back() == L'\n')) text.pop_back();
            MarkerEdit& e = st.edits.edit(key);
            if (btnId == BTN_NOTE_ORIGINAL || text.empty() || text == guide.text()) {
                e.note.clear();
                e.noteLanguage.clear();
                e.noteDate.clear();
            } else {
                e.note = MapDataStore::wideToUtf8(text);
                e.noteLanguage = st.cfg.uiLanguage;
                e.noteDate = ProgressStore::today();
            }
            const bool own = !e.note.empty();
            st.leaveNote(false);
            keepEdit(st, key);
            st.detailScroll = 0.0f;
            st.searchDirty = true;
            st.showToast(tr(st, own ? "input.note_saved" : "input.note_original"), 3.0);
            break;
        }
        case BTN_NOTE_CANCEL:
            st.leaveNote(false);
            break;
        case BTN_DETAIL_UNPIN:
            st.pinnedMarker = {};
            break;
        case BTN_DETAIL_ALIGN_PLAYER: {
            MarkerRef target = st.activeDetailMarker();
            if (tel.valid && target.valid()) {
                if (const Marker* m = st.data.getMarker(target)) {
                    st.cfg.offsetWx = std::clamp(tel.wx - m->wx, -500.0, 500.0);
                    st.cfg.offsetWy = std::clamp(tel.wy - m->wy, -500.0, 500.0);
                    st.saveConfig();
                    st.showToast(tr(st, "input.offset_aligned_to_current_player_position"), 2.8);
                }
            } else {
                st.showToast(tr(st, "input.enter_gameplay_and_select_a_marker"));
            }
            break;
        }
        case SET_OVERLAY_ENABLED:
            toggleOverlay(st);
            break;
        case SET_PAUSE_MAP_RENDERER:
            st.cfg.nativeMapPins = !st.cfg.nativeMapPins;
            st.saveConfig();
            if (st.nativeMap.active) st.showToast(tr(st, "ui.resume_for_pins"), 4.0);
            break;
        case SET_PAUSE_MAP_OVERFLOW:
            st.cfg.overlayOverflow = !st.cfg.overlayOverflow;
            st.saveConfig();
            break;
        case SET_DETAIL_ON_HOVER:
            st.cfg.showDetailOnHover = !st.cfg.showDetailOnHover;
            st.saveConfig();
            break;
        case SET_SHOW_BANNER:
            st.cfg.showMapBanner = !st.cfg.showMapBanner;
            st.saveConfig();
            break;
        case SET_SHOW_TRACKER:
            st.cfg.showTracker = !st.cfg.showTracker;
            st.saveConfig();
            break;
        case SET_GAME_SYNC:
            st.cfg.gameSync = !st.cfg.gameSync;
            bridge.gameSyncEnabled.store(st.cfg.gameSync, std::memory_order_relaxed);
            st.saveConfig();
            break;
        case SET_UPDATE_CHECK:
            st.cfg.updateCheck = st.cfg.updateCheck == 1 ? 0 : 1;
            st.saveConfig();
            break;
        case SET_PAD_MENU: {
            // Off, then each shortcut in turn (backwards with a negative step)
            const int now = st.cfg.padMenu ? std::clamp(st.cfg.padMenuCombo, 0, kPadCombos - 1) + 1 : 0;
            const int next = (now + (dir >= 0 ? 1 : kPadCombos)) % (kPadCombos + 1);
            st.cfg.padMenu = next > 0;
            if (next > 0) st.cfg.padMenuCombo = next - 1;
            st.saveConfig();
            if (!st.cfg.padMenu) {
                st.showToast(tr(st, "input.pad_menu_off"));
            } else if (!st.padMenuAvailable) {
                st.showToast(tr(st, "game.unsupported"), 4.0);
            } else {
                wchar_t buf[160];
                std::swprintf(buf, 160, tr(st, "input.pad_menu_on"), padComboLabel(st.cfg.padMenuCombo));
                st.showToast(buf, 3.0);
            }
            break;
        }
        case SET_KEYS_RESET:
            st.cfg.resetKeys();
            st.saveConfig();
            st.showToast(tr(st, "input.keys_reset"));
            break;
        case SET_RESYNC:
            if (st.resyncWaiting) break;
            if (!st.cfg.gameSync) {
                st.showToast(tr(st, "input.resync_off"), 4.0);
                break;
            }
            if (!resyncAsked) {
                st.resyncArmed = true;
                st.resyncArmedAt = st.animTime;
                break;
            }
            if (st.animTime - st.resyncArmedAt < OverlayAppState::kRestoreWaitSec) {
                st.resyncArmed = true;  // the second click of a double one does not count
                break;
            }
            st.resyncWaiting = true;
            bridge.resyncRequested.store(true, std::memory_order_release);
            break;
        case SET_RESTORE:
            st.restoreOpen = !st.restoreOpen;
            if (!st.restoreOpen) break;
            st.readProgressCopies();
            if (st.progressCopies.empty()) {
                st.restoreOpen = false;
                st.showToast(tr(st, "input.restore_none"), 4.0);
            }
            break;
        case SET_SETUP_GUIDE:
            startSetup(st, false);
            break;
        case BTN_SETUP_NEXT: {
            const bool whole = !st.setupUpdatesOnly;
            if (!nextSetupStep(st) && whole && m_onToggleMenu) m_onToggleMenu(false);
            break;
        }
        case BTN_SETUP_NAME:
            break;
        case BTN_SETUP_BACK:
            previousSetupStep(st);
            break;
        case BTN_SETUP_CLOSE:
            finishSetup(st);
            if (m_onToggleMenu) m_onToggleMenu(false);
            break;
        case BTN_OPEN_RELEASE_PAGE:  // the player's browser, on the mod's own page
            ShellExecuteW(nullptr, L"open", kReleasePage, nullptr, nullptr, SW_SHOWNORMAL);
            break;
        case SET_SURVEYS:
            st.cfg.surveys = !st.cfg.surveys;
            if (st.cfg.surveys) st.showToast(tr(st, "survey.on"), 6.0);
            st.saveConfig();
            break;
        case SET_ACHIEVEMENT_NOTICE:
            st.cfg.achievementNotice = !st.cfg.achievementNotice;
            st.saveConfig();
            break;
        case SET_BADGE_NOTICE:
            st.cfg.badgeNotice = !st.cfg.badgeNotice;
            st.saveConfig();
            break;
        case SET_COLLECT_SOUND:
            st.cfg.collectSound = !st.cfg.collectSound;
            if (st.cfg.collectSound) playCollectChime();  // heard when switched on
            st.saveConfig();
            break;
        case SET_MINIMAP_BLIPS: {
            // Off, 5, 10 or 20 game blips on the nearest uncollected markers
            const int steps[] = {0, 5, 10, 20};
            int at = 0;
            for (int i = 0; i < 4; ++i) if (st.cfg.minimapBlips >= steps[i]) at = i;
            st.cfg.minimapBlips = steps[(at + (dir >= 0 ? 1 : 3)) % 4];
            st.saveConfig();
            break;
        }
        case SET_TRACKER_CORNER:
            // Picking a corner also drops a position set by dragging the panel.
            if (st.cfg.trackerX < 0.0f || st.cfg.trackerY < 0.0f) {
                st.cfg.trackerCorner = (std::clamp(st.cfg.trackerCorner, 0, 3) + (dir >= 0 ? 1 : 3)) % 4;
            }
            st.cfg.trackerX = st.cfg.trackerY = -1.0f;
            st.saveConfig();
            break;
        case SET_SHOW_NEARBY_HUD:
            st.cfg.showNearbyHud = !st.cfg.showNearbyHud;
            st.saveConfig();
            st.showToast(st.cfg.showNearbyHud
                ? tr(st, "input.nearby_collectibles_hud_on")
                : tr(st, "input.nearby_collectibles_hud_off"));
            break;
        case SET_SYNC_DELAY_MINUS:
            nudgeSyncDelay(st, -1);
            break;
        case SET_SYNC_DELAY_PLUS:
            nudgeSyncDelay(st, dir >= 0 ? 1 : -1);
            break;
        case SET_AUTO_SYNC:
            st.cfg.autoSync = !st.cfg.autoSync;
            st.saveConfig();
            break;
        case SET_ICON_STYLE:
            st.cfg.iconStyle = (st.cfg.iconStyle + (dir >= 0 ? 1 : Config::kIconStyles - 1)) % Config::kIconStyles;
            st.saveConfig();
            break;
        case SET_ICON_SET:
            st.cfg.iconSet = (st.cfg.iconSet + (dir >= 0 ? 1 : Config::kIconSets - 1)) % Config::kIconSets;
            st.saveConfig();
            break;
        case SET_MINIMAP_SIZE:
            st.cfg.minimapSize = st.cfg.minimapSize == MinimapSize::Large ? MinimapSize::Normal : MinimapSize::Large;
            st.saveConfig();
            break;
        case SET_MINIMAP_MODE:
            st.cfg.minimapMode = static_cast<MinimapMode>((static_cast<int>(st.cfg.minimapMode) + (dir >= 0 ? 1 : 2)) % 3);
            st.saveConfig();
            if (st.cfg.minimapMode == MinimapMode::Mod) st.showToast(tr(st, minimapModNote()), 5.0);
            break;
        case SET_SHOW_DISTRICTS:
            st.cfg.showDistricts = !st.cfg.showDistricts;
            st.saveConfig();
            break;
        case SET_SEARCH_CIRCLE: {
            constexpr int n = static_cast<int>(std::size(Config::kSearchCircles));
            int cur = 0;
            for (int i = 0; i < n; ++i) if (st.cfg.searchCircleM == Config::kSearchCircles[i]) cur = i;
            cur = (cur + (dir >= 0 ? 1 : n - 1)) % n;
            setSearchCircle(st, bridge, tel, Config::kSearchCircles[cur]);
            break;
        }
        case SET_PIN_REST: {
            constexpr int n = static_cast<int>(std::size(Config::kPinRests));
            int cur = 2;
            for (int i = 0; i < n; ++i) if (std::fabs(st.cfg.pinRestSec - Config::kPinRests[i]) < 0.1f) cur = i;
            cur = (cur + (dir >= 0 ? 1 : n - 1)) % n;
            st.cfg.pinRestSec = Config::kPinRests[cur];
            st.saveConfig();
            break;
        }
        case SET_UI_SCALE: {
            constexpr int n = static_cast<int>(std::size(Config::kUiScales));
            int cur = 2;
            for (int i = 0; i < n; ++i) if (std::fabs(st.cfg.uiScale - Config::kUiScales[i]) < 0.04f) cur = i;
            cur = (cur + (dir >= 0 ? 1 : n - 1)) % n;
            st.cfg.uiScale = Config::kUiScales[cur];
            st.saveConfig();
            break;
        }
        case SET_ICON_SCALE: {
            const float vals[] = {0.75f, 1.0f, 1.25f, 1.5f};
            int cur = 1;
            for (int i = 0; i < 4; ++i) if (std::fabs(st.cfg.iconScale - vals[i]) < 0.1f) cur = i;
            cur = (cur + (dir >= 0 ? 1 : 3)) % 4;
            st.cfg.iconScale = vals[cur];
            st.saveConfig();
            break;
        }
        case SET_OVERLAY_OPACITY: {
            const float vals[] = {0.60f, 0.78f, 0.92f, 1.0f};
            int cur = 2;
            for (int i = 0; i < 4; ++i) if (std::fabs(st.cfg.overlayOpacity - vals[i]) < 0.08f) cur = i;
            cur = (cur + (dir >= 0 ? 1 : 3)) % 4;
            st.cfg.overlayOpacity = vals[cur];
            st.saveConfig();
            break;
        }
        case SET_OFFSET_X_PLUS:
            st.cfg.offsetWx = std::clamp(st.cfg.offsetWx + (dir >= 0 ? 10.0 : -10.0), -500.0, 500.0);
            st.saveConfig();
            break;
        case SET_OFFSET_X_MINUS:
            st.cfg.offsetWx = std::clamp(st.cfg.offsetWx - 10.0, -500.0, 500.0);
            st.saveConfig();
            break;
        case SET_OFFSET_Y_PLUS:
            st.cfg.offsetWy = std::clamp(st.cfg.offsetWy + (dir >= 0 ? 10.0 : -10.0), -500.0, 500.0);
            st.saveConfig();
            break;
        case SET_OFFSET_Y_MINUS:
            st.cfg.offsetWy = std::clamp(st.cfg.offsetWy - 10.0, -500.0, 500.0);
            st.saveConfig();
            break;
        case SET_OFFSET_RESET:
            st.cfg.offsetWx = 0.0;
            st.cfg.offsetWy = 0.0;
            st.cfg.autoSync = false;
            st.cfg.syncDelayMs = 40;
            st.saveConfig();
            st.showToast(tr(st, "input.reset_world_offset_0_0_sync"));
            break;
        default:
            break;
    }
}

// The markers left of a line alone on the map; again: the player's own filters
void InputController::toggleLine(OverlayAppState& st, int lineIdx) {
    if (st.progressFocus == lineIdx) {
        st.endProgressFocus();
        st.showToast(tr(st, "input.progress_filters_back"));
    } else if (st.startProgressFocus(lineIdx)) {
        const auto& line = progressLines()[lineIdx];
        const auto n = st.progressMarkers(line);
        wchar_t buf[200];
        std::swprintf(buf, 200, tr(st, "input.progress_left_d"), n.total - n.collected);
        st.showToast(std::wstring(tr(st, line.textKey)) + buf, 4.0);
    } else {
        st.showToast(tr(st, "input.progress_no_marker"), 3.0);
    }
}

void InputController::toggleDistrict(OverlayAppState& st, int district) {
    if (st.data.districtFilter == district) {
        st.endProgressFocus();
        st.showToast(tr(st, "input.progress_filters_back"));
    } else if (st.startDistrictFocus(district)) {
        wchar_t buf[200];
        std::swprintf(buf, 200, tr(st, "input.progress_left_d"), st.districtCounts()[district].left);
        st.showToast(st.data.districts[district].displayName() + buf, 4.0);
    } else {
        st.showToast(tr(st, "input.district_done"), 3.0);
    }
}

void InputController::activateMenuRow(OverlayAppState& st, SharedBridge& bridge, const PlayerTelemetry& tel,
                                      int rowIdx, bool toggleGroupBox, int dir) {
    if (rowIdx < 0 || rowIdx >= static_cast<int>(st.menuRows.size())) return;
    const auto row = st.menuRows[rowIdx];

    if (row.kind != MenuListRow::Kind::SettingItem) st.restoreArmed = -1;
    if (row.kind != MenuListRow::Kind::SettingItem) st.resyncArmed = false;
    if (row.kind == MenuListRow::Kind::Section) {
        st.settingsOpen[row.groupIdx] = !st.settingsOpen[row.groupIdx];
        st.keyCapture = -1;
    } else if (row.kind == MenuListRow::Kind::Group) {
        auto& ds = st.data.datasetFor(row.source);
        if (toggleGroupBox) {
            ds.toggleGroup(row.groupIdx);
            st.saveFilters();
        }
        else ds.groups[row.groupIdx].expanded = !ds.groups[row.groupIdx].expanded;
    } else if (row.kind == MenuListRow::Kind::Category) {
        auto& ds = st.data.datasetFor(row.source);
        if (st.focusActive()) {  // found by the search: the player's own filters first
            st.endProgressFocus();
            st.showToast(tr(st, "input.progress_filters_back"));
        }
        if (row.catIdx >= 0 && row.catIdx < static_cast<int>(ds.categories.size())) {
            ds.categories[row.catIdx].enabled = !ds.categories[row.catIdx].enabled;
            st.saveFilters();
        }
    } else if (row.kind == MenuListRow::Kind::SearchResult) {
        if (const Marker* m = st.data.getMarker(row.markerRef)) {
            auto& ds = st.data.datasetFor(row.source);
            if (m->catIndex >= 0 && m->catIndex < static_cast<int>(ds.categories.size())) {
                if (!ds.categories[m->catIndex].enabled || st.focusActive()) {
                    st.endProgressFocus();
                    ds.categories[m->catIndex].enabled = true;
                    st.saveFilters();
                }
            }
            st.pinnedMarker = row.markerRef;
            st.detailScroll = 0.0f;
            st.showToast(tr(st, "input.pinned") + m->displayTitle() +
                         tr(st, "input.view_details_on_right_or_press"), 2.5);
        }
    } else if (row.kind == MenuListRow::Kind::SettingItem) {
        executeButton(st, bridge, tel, row.settingId, dir);
    }
}

void updatePinFade(OverlayAppState& st, double dt) {
    const auto& m = st.nativeMap;
    const bool moved = std::fabs(st.mouseX - st.stillX) + std::fabs(st.mouseY - st.stillY) > 2.0f ||
                       std::fabs(m.camCenterX - st.stillCx) + std::fabs(m.camCenterY - st.stillCy) > 0.5f ||
                       std::fabs(m.camZoom - st.stillZoom) > 1.0e-4f;
    st.stillX = st.mouseX;
    st.stillY = st.mouseY;
    st.stillCx = m.camCenterX;
    st.stillCy = m.camCenterY;
    st.stillZoom = m.camZoom;
    st.pointerStillSec = moved ? 0.0 : st.pointerStillSec + dt;
    const bool rest = st.cfg.pinRestSec > 0.0f && st.pointerStillSec >= st.cfg.pinRestSec && !st.hoveredMarker.valid();
    const float target = rest ? OverlayAppState::kPinRestAlpha : 1.0f;
    const float step = static_cast<float>(dt / 0.3);  // a gentle fade out, a quicker return
    st.pinFade = target < st.pinFade ? std::max(target, st.pinFade - step) : std::min(target, st.pinFade + step * 2.0f);
}

bool InputController::takeLocalMenuKey(const OverlayAppState& st, const PlayerTelemetry& tel) {
    if (!m_waysMenu.take(KeyWays::Own, st.animTime)) return false;
    // Scripts can stop on any pause tab, even before gamePaused becomes true.
    if (st.viseFound) m_localMenuTick = tel.tickCount;
    return true;
}

void InputController::updateFrame(OverlayAppState& st, SharedBridge& bridge, const PlayerTelemetry& tel,
                                  HWND gameHwnd, float dpi, double dt) {
    st.animTime += dt;
    if (st.toastTimer > 0.0) st.toastTimer = std::max(0.0, st.toastTimer - dt);

    bool hoverCovered = false;
    if (st.hidingCollected() && st.data.isCollected(st.hoveredMarker)) {
        st.hoveredMarker = {};
        st.detailScroll = 0.0f;
        hoverCovered = true;
    }
    if (st.mapMaskChanged) {
        st.mapMaskChanged = false;
        const Marker* hovered = st.data.getMarker(st.hoveredMarker);
        const bool gameBlip = hovered && st.underGameBlip(*hovered);
        if (st.hoveredMarker.valid() && (st.mapMask.hidesPin(st.mouseX, st.mouseY, gameBlip) ||
            std::any_of(st.visiblePins.begin(), st.visiblePins.end(), [&](const ProjectedPin& pin) {
                return pin.ref == st.hoveredMarker && st.mapMask.hidesPin(pin.sx, pin.sy, gameBlip);
            }))) {
            hoverCovered = true;
            st.hoveredMarker = {};
            st.detailScroll = 0.0f;
        }
    }

    // 1. Handle keyboard requests queued from ViceHook keyboard handler
    // VISE queues key presses until scripts resume. Drain copies of a key we already
    // handled locally through the first resumed tick, even if the overlay skipped frames.
    if (bridge.toggleMenuRequested.exchange(false) && !m_localMenuTick &&
        m_waysMenu.take(KeyWays::ViceHook, st.animTime)) {
        if (st.menuOpen) finishSetup(st);
        if (m_onToggleMenu) m_onToggleMenu(!st.menuOpen);
    }
    if (m_localMenuTick && tel.tickCount > *m_localMenuTick + 1) m_localMenuTick.reset();
    // Only on the map, as the route key: under VISE a press made on the map comes through ViceHook again once the
    // map has closed, and would hide the markers the overlay's own reading had just shown. While playing, the
    // overlay reads the key itself.
    if (bridge.toggleOverlayRequested.exchange(false) && st.nativeMap.active &&
        m_waysOverlay.take(KeyWays::ViceHook, st.animTime)) {
        executeButton(st, bridge, tel, SET_OVERLAY_ENABLED);
    }
    bridge.routeSlot.store(st.cfg.routeSlot, std::memory_order_relaxed);
    // The controller menu: its shortcut to the script thread, what it shows and asks back from it
    bridge.padMenuCombo.store(st.cfg.padMenu ? std::clamp(st.cfg.padMenuCombo, 0, kPadCombos - 1) : -1,
                              std::memory_order_relaxed);
    st.padMenuAvailable = bridge.padMenuAvailable.load(std::memory_order_acquire);
    st.padMenuOpen = bridge.padMenuOpen.load(std::memory_order_acquire);
    st.padMenuRow = std::clamp(bridge.padMenuRow.load(std::memory_order_acquire), 0, kPadRows - 1);
    st.routeWaiting = bridge.routePending();
    bridge.padHiddenRows.store(st.padHiddenRows(st.routeOn(tel)), std::memory_order_release);
    m_padCommands.clear();
    bridge.takePadCommands(m_padCommands);
    for (int c : m_padCommands) {
        if (!st.nativeMap.active && !st.menuOpen) onPadCommand(st, bridge, tel, static_cast<PadCommand>(c));
    }
    followRoute(st, bridge, tel);
    if (bridge.quickSourceRequested.exchange(false) && st.nativeMap.active && !st.menuOpen) {
        int next = (static_cast<int>(st.cfg.source) + 1) % 3;
        executeButton(st, bridge, tel, BTN_SRC_GAMERSKY + next);
    }
    if (const int steps = bridge.minimapDelayNudge.exchange(0); steps != 0 && !st.nativeMap.active && !st.menuOpen) {
        st.cfg.minimapDelayMs = std::clamp(st.cfg.minimapDelayMs + steps * 5, 0, 150);
        st.saveConfig();
        wchar_t buf[160];
        std::swprintf(buf, 160, showDelayKeys(tr(st, "input.minimap_delay_d_ms"), true).c_str(), st.cfg.minimapDelayMs);
        st.showToast(buf, 2.4);
    }
    if (const int steps = bridge.minimapTurnNudge.exchange(0); steps != 0 && !st.nativeMap.active && !st.menuOpen) {
        st.cfg.minimapTurnDelayMs = std::clamp(st.cfg.minimapTurnDelayMs + steps * 5, -100, 150);
        st.saveConfig();
        wchar_t buf[160];
        std::swprintf(buf, 160, showDelayKeys(tr(st, "input.minimap_turn_delay_d_ms"), true).c_str(), st.cfg.minimapTurnDelayMs);
        st.showToast(buf, 2.4);
    }
    int syncSteps = bridge.syncDelayNudge.exchange(0);
    if (syncSteps != 0 && st.nativeMap.active && !st.menuOpen && m_waysSync.take(KeyWays::ViceHook, st.animTime)) {
        nudgeSyncDelay(st, syncSteps);
    }

    DWORD fgPid = 0;
    GetWindowThreadProcessId(GetForegroundWindow(), &fgPid);
    bool ourProcFg = (fgPid == GetCurrentProcessId());

    // The menu closed mid-drag (key press, focus loss): keep where the panel was dropped.
    if (draggingPanel() && !st.menuOpen) onLButtonUp(st);

    // 2. Track live OS mouse / game cursor / controller reticle hover over the game's native world map EVEN WHILE CLICK-THROUGH!
    if (ourProcFg && st.nativeMap.active && st.cfg.overlayEnabled && !st.menuOpen && gameHwnd) {
        const uint64_t nowMs = GetTickCount64();
        POINT screen{};
        const bool haveMouse = GetCursorPos(&screen) != FALSE;
        const bool mouseMoved = haveMouse && m_haveSelectorRef &&
                                (screen.x != m_lastMouseScreen.x || screen.y != m_lastMouseScreen.y);
        const bool mapPanned = m_haveSelectorRef &&
                               std::fabs(st.nativeMap.targetX - m_lastTargetX) + std::fabs(st.nativeMap.targetY - m_lastTargetY) > 0.5f;
        const bool mouseButtonsDown = ((GetAsyncKeyState(VK_LBUTTON) | GetAsyncKeyState(VK_RBUTTON) |
                                        GetAsyncKeyState(VK_MBUTTON)) & 0x8000) != 0;
        if (!m_gameCursorEverMoved && st.nativeMap.vpW > 1.0f && st.nativeMap.vpH > 1.0f &&
            (st.nativeMap.cursorX != 0.0f || st.nativeMap.cursorY != 0.0f)) {
            const float cnx = st.nativeMap.cursorX / st.nativeMap.vpW;
            const float cny = st.nativeMap.cursorY / st.nativeMap.vpH;
            if (cnx >= 0.0f && cnx <= 1.0f && cny >= 0.0f && cny <= 1.0f &&
                (std::fabs(cnx - 0.5f) >= 0.002f || std::fabs(cny - 0.5f) >= 0.002f)) {
                m_gameCursorEverMoved = true;
            }
        }
        float gx = 0.0f, gy = 0.0f, sx = 0.0f, sy = 0.0f;
        const bool steered = steeredMapCursor(st.nativeMap, windowsCursorUsableNow(), st.viewW, st.viewH, gx, gy,
                                              m_gameCursorEverMoved);
        const bool gameCursorMoved = m_haveSelectorRef &&
                                     std::fabs(st.nativeMap.cursorX - m_lastGameCursorX) + std::fabs(st.nativeMap.cursorY - m_lastGameCursorY) > 0.5f;
        if (mouseMoved || (steered && gameCursorMoved) || mouseButtonsDown) noteMouseActivity(nowMs);
        const bool mouseActiveRecently = mouseButtonsDown ||
                                         (m_lastMouseActivityMs != 0 && nowMs >= m_lastMouseActivityMs &&
                                          nowMs - m_lastMouseActivityMs < kMouseActivityHoldMs);

        bool padThere = false, padInputActive = false;
        const uint32_t buttons = m_mapPadReader.read(padThere, st.cfg.playstationHid, &padInputActive);
        MapPointer pointer = chooseMapPointer(m_padSelector, mouseMoved, steered, gameCursorMoved, mapPanned,
                                              mouseActiveRecently, padInputActive);
        const float centerX = st.viewW * 0.5f, centerY = st.viewH * 0.5f;
        bool hasTargetDip = false;
        if (pointer == MapPointer::PadSelector) {
            const double targetZ = st.nativeMap.terrainOrPlaneZ(st.nativeMap.targetX, st.nativeMap.targetY);
            hasTargetDip = st.nativeMap.projectWorldToDip(st.nativeMap.targetX, st.nativeMap.targetY, targetZ, st.viewW, st.viewH, sx, sy);
            if (!hasTargetDip && st.viewW <= 1.0f) pointer = steered ? MapPointer::GameCursor : MapPointer::Windows;
        }
        if (haveMouse) m_lastMouseScreen = screen;
        m_lastTargetX = st.nativeMap.targetX;
        m_lastTargetY = st.nativeMap.targetY;
        m_lastGameCursorX = st.nativeMap.cursorX;
        m_lastGameCursorY = st.nativeMap.cursorY;
        m_haveSelectorRef = haveMouse;

        const float baseR = st.estimateMapPinRadiusDip();
        float pickRadius = std::max(22.0f, baseR + 10.0f);
        float raisedSideDip = 30.0f;
        m_lastPointerWasPad = (pointer == MapPointer::PadSelector);
        m_hasAltPadProbe = false;

        if (pointer == MapPointer::PadSelector) {
            st.mouseX = hasTargetDip ? sx : centerX;
            st.mouseY = hasTargetDip ? sy : centerY;
            pickRadius = std::max(28.0f, baseR + 14.0f);
            raisedSideDip = 36.0f;  // covers controller magnetic snap onto native blips
            if (hasTargetDip && (std::fabs(sx - centerX) > 1.0f || std::fabs(sy - centerY) > 1.0f)) {
                m_hasAltPadProbe = true;
                m_altPadProbeX = centerX;
                m_altPadProbeY = centerY;
            }
        } else if (pointer == MapPointer::GameCursor) {
            st.mouseX = gx;
            st.mouseY = gy;
            if (!m_steeredLogged) {
                m_steeredLogged = true;
                vh::log("Map cursor: Windows' cursor is hidden or held, the game's own is followed (%.0f, %.0f of %.0fx%.0f)",
                        st.nativeMap.cursorX, st.nativeMap.cursorY, st.nativeMap.vpW, st.nativeMap.vpH);
            }
        } else {
            POINT pt = screen;
            if (haveMouse && ScreenToClient(gameHwnd, &pt)) {
                st.mouseX = static_cast<float>(pt.x) * (96.0f / dpi);
                st.mouseY = static_cast<float>(pt.y) * (96.0f / dpi);
            }
        }
        if (m_padSelector != m_padSelectorLogged) {
            m_padSelectorLogged = m_padSelector;
            // The first ones tell which device is followed; it then changes at each opening of the map
            if (m_pointerLogs++ < 4) vh::log("Map pointer: %s (selector at %.0f, %.0f of the view %.0fx%.0f, game cursor %.0f, %.0f, steered=%d)",
                    m_padSelector ? "the controller's selector" : "the mouse", st.mouseX, st.mouseY, st.viewW, st.viewH,
                    st.nativeMap.cursorX, st.nativeMap.cursorY, steered ? 1 : 0);
        }
        const bool covered = hoverCovered || st.mapMask.containsFixed(st.mouseX, st.mouseY);
        MarkerRef picked{};
        if (!covered) {
            float height = 0.0f, gx2 = 0.0f, gy2 = 0.0f, hitDist = std::numeric_limits<float>::max();
            picked = pickMapMarkerAt(m_raisedSpot, st, st.mouseX, st.mouseY, pickRadius, raisedSideDip, 24.0f,
                                     st.hoveredMarker, &height, &gx2, &gy2, &hitDist);
            if (m_hasAltPadProbe) {
                float altHeight = 0.0f, altGx = 0.0f, altGy = 0.0f, altDist = std::numeric_limits<float>::max();
                const MarkerRef altPicked = pickMapMarkerAt(m_raisedAlt, st, m_altPadProbeX, m_altPadProbeY, pickRadius,
                                                            raisedSideDip, 24.0f, st.hoveredMarker,
                                                            &altHeight, &altGx, &altGy, &altDist);
                if (altPicked.valid() && (!picked.valid() || altDist < hitDist)) {
                    picked = altPicked;
                    height = altHeight;
                    gx2 = altGx;
                    gy2 = altGy;
                }
            }
            if (picked.valid() && (gx2 != 0.0f || gy2 != 0.0f) && !m_raisedLogged) {
                m_raisedLogged = true;
                vh::log("Map pointer: the pointer is on a blip the game drew %.0f m above its pin (%.0f, %.0f, pin at %.0f, %.0f)",
                        height, st.mouseX, st.mouseY, gx2, gy2);
            }
        }
        st.setHovered(picked);
        updatePinFade(st, dt);

        // The controller: a button held on the card's marker (issue 19)
        if (mouseMoved || mouseButtonsDown) st.mapPadInUse = false;
        else if (padInputActive || buttons != 0 || m_padSelector) st.mapPadInUse = true;
        const MapPadAction act = m_mapPadHold.update(buttons, st.cfg.mapPadCollect, st.cfg.mapPadTeleport,
                                                     !covered && st.activeDetailMarker().valid(), dt);
        if (act == MapPadAction::Collect) {
            vh::log("Map pad: %s held, found", mapPadButtonName(st.cfg.mapPadCollect));
            performQuickCollect(st);
        } else if (act == MapPadAction::Teleport) {
            vh::log("Map pad: %s held, teleport", mapPadButtonName(st.cfg.mapPadTeleport));
            performQuickTeleport(st, bridge);
        }
        st.mapPadHolding = static_cast<int>(m_mapPadHold.holding());
        st.mapPadProgress = m_mapPadHold.progress();
    } else if (!st.nativeMap.active) {
        resetMapPointer(st);
    }

    if (!(ourProcFg && st.nativeMap.active && st.cfg.overlayEnabled && !st.menuOpen && gameHwnd)) {
        st.pinFade = 1.0f;  // menu open, map closed or game in the background: the pins as they are
        st.pointerStillSec = 0.0;
    }

    // Resolve queued actions against this frame's pointer. A panel must not let a
    // key act on the previous hover or fall through to a previously pinned card.
    const bool covered = st.nativeMap.active && (hoverCovered || st.mapMask.containsFixed(st.mouseX, st.mouseY));
    if (bridge.quickCollectRequested.exchange(false) && st.nativeMap.active && !st.menuOpen &&
        m_waysCollect.take(KeyWays::ViceHook, st.animTime) && !covered) {
        performQuickCollect(st);
    }
    if (bridge.quickTeleportRequested.exchange(false) && st.nativeMap.active && !st.menuOpen &&
        m_waysTeleport.take(KeyWays::ViceHook, st.animTime) && !covered) {
        performQuickTeleport(st, bridge);
    }
    if (bridge.routeKeyRequested.exchange(false) && st.nativeMap.active && !st.menuOpen &&
        m_waysRoute.take(KeyWays::ViceHook, st.animTime) && !covered) {
        performRoute(st, bridge, tel, (GetAsyncKeyState(VK_SHIFT) & 0x8000) != 0);
    }

    // 3. Fallback keyboard edge-detection when game window is foreground and menu is closed
    if (ourProcFg && !st.menuOpen) {
        auto keyEdge = [](UINT vk, KeyPress& key) -> bool {
            return key.pressed(vk != 0 && (GetAsyncKeyState(static_cast<int>(vk)) & 0x8000) != 0);
        };
        if (keyEdge(st.cfg.menuKey, m_prevMenuKey) && takeLocalMenuKey(st, tel)) {
            if (m_onToggleMenu) m_onToggleMenu(true);
        }
        if (keyEdge(st.cfg.overlayToggleKey, m_prevOverlayKey) && m_waysOverlay.take(KeyWays::Own, st.animTime)) {
            executeButton(st, bridge, tel, SET_OVERLAY_ENABLED);
        }
        if (st.nativeMap.active && keyEdge(st.cfg.quickCollectKey, m_prevCollectKey) && m_waysCollect.take(KeyWays::Own, st.animTime) && !covered) {
            performQuickCollect(st);
        }
        if (st.nativeMap.active && keyEdge(st.cfg.quickTeleportKey, m_prevTeleportKey) && m_waysTeleport.take(KeyWays::Own, st.animTime) && !covered) {
            performQuickTeleport(st, bridge);
        }
        if (keyEdge(st.cfg.routeKey, m_prevRouteKey) && m_waysRoute.take(KeyWays::Own, st.animTime) && !covered) {
            performRoute(st, bridge, tel, (GetAsyncKeyState(VK_SHIFT) & 0x8000) != 0);
        }
        if (keyEdge(st.cfg.photoKey, m_prevPhotoKey) && !st.nativeMap.active) st.photoAsked = true;
        if (st.nativeMap.active && keyEdge(st.cfg.hideFoundKey, m_prevHideFoundKey)) executeButton(st, bridge, tel, SET_HIDE_COLLECTED);
        const DelayKeys delay = delayKeys();
        const UINT delayMinus = keyOfAnAction(st.cfg, delay.minus) ? 0 : delay.minus;
        const UINT delayPlus = keyOfAnAction(st.cfg, delay.plus) ? 0 : delay.plus;
        if (st.nativeMap.active && keyEdge(delayMinus, m_prevSyncMinusKey) && m_waysSync.take(KeyWays::Own, st.animTime)) {
            nudgeSyncDelay(st, -1);
        }
        if (st.nativeMap.active && keyEdge(delayPlus, m_prevSyncPlusKey) && m_waysSync.take(KeyWays::Own, st.animTime)) {
            nudgeSyncDelay(st, +1);
        }
    } else {
        for (KeyPress* key : {&m_prevMenuKey, &m_prevOverlayKey, &m_prevCollectKey, &m_prevTeleportKey, &m_prevRouteKey, &m_prevPhotoKey, &m_prevHideFoundKey,
                              &m_prevSyncMinusKey, &m_prevSyncPlusKey}) key->ignoreHeld();
    }
}

void InputController::endCapture(OverlayAppState& st) {
    st.keyCapture = -1;
    st.toastTimer = 0.0;
    st.keyQuietUntil = st.animTime + 0.4;  // the same press may still come through ViceHook
}

void InputController::captureKey(OverlayAppState& st, UINT vk) {
    const auto action = static_cast<KeyAction>(st.keyCapture);
    if (delayKeys().has(vk)) vk = VK_OEM_2;  // the delay's keys, wherever the keyboard has them: refused like the search's
    switch (vk) {
        case VK_ESCAPE:
            return endCapture(st);
        case VK_BACK:
            if (action == KeyAction::Menu) break;  // nothing would open the menu any more
            st.cfg.setKey(action, 0);
            st.saveConfig();
            return endCapture(st);
        case VK_SHIFT: case VK_CONTROL: case VK_MENU: case VK_LWIN: case VK_RWIN: case VK_CAPITAL:
        case VK_RETURN: case VK_UP: case VK_DOWN: case VK_LEFT: case VK_RIGHT:
        case VK_OEM_2:  // search and delay
            break;
        default:
            for (int i = 0; i < kKeyActions; ++i) {
                if (i == st.keyCapture || st.cfg.key(static_cast<KeyAction>(i)) != vk) continue;
                if (static_cast<KeyAction>(i) == KeyAction::Source && !st.cfg.sourceChoice()) {  // not in the list: given up
                    st.cfg.setKey(KeyAction::Source, 0);
                    continue;
                }
                st.showToast(tr(st, "input.key_used"), 4.0);
                return;
            }
            st.cfg.setKey(action, vk);
            st.saveConfig();
            return endCapture(st);
    }
    st.showToast(tr(st, "input.key_refused"), 4.0);
}

namespace {

bool isMouseInsideOpenPanels(const OverlayAppState& st) {
    if (!st.menuOpen) return false;
    if (ptInRect(st.menuRect, st.mouseX, st.mouseY)) return true;
    return st.activeDetailMarker().valid() && ptInRect(st.detailRect, st.mouseX, st.mouseY);
}

bool canSyncHoverPins(const OverlayAppState& st) {
    if (!st.nativeMap.active || !st.cfg.overlayEnabled || st.visiblePins.empty()) return false;
    return !isMouseInsideOpenPanels(st) && !st.mapMask.containsFixed(st.mouseX, st.mouseY);
}

MarkerRef chooseCloserHoverPick(MarkerRef primary, float primaryDist, MarkerRef alt, float altDist) {
    if (!alt.valid()) return primary;
    if (!primary.valid() || altDist < primaryDist) return alt;
    return primary;
}

}  // namespace

bool InputController::syncHoverToVisiblePins(OverlayAppState& st) {
    if (!canSyncHoverPins(st)) return false;
    const float baseR = st.estimateMapPinRadiusDip();
    const float pickRadius = m_lastPointerWasPad ? std::max(28.0f, baseR + 14.0f) : std::max(22.0f, baseR + 10.0f);
    const float raisedSideDip = m_lastPointerWasPad ? 36.0f : 30.0f;
    float hitDist = std::numeric_limits<float>::max();
    MarkerRef picked = pickMapMarkerAt(m_raisedSpot, st, st.mouseX, st.mouseY, pickRadius, raisedSideDip, 24.0f,
                                       st.hoveredMarker, nullptr, nullptr, nullptr, &hitDist);
    if (!st.menuOpen && m_lastPointerWasPad && m_hasAltPadProbe) {
        float altDist = std::numeric_limits<float>::max();
        const MarkerRef altPicked = pickMapMarkerAt(m_raisedAlt, st, m_altPadProbeX, m_altPadProbeY, pickRadius,
                                                    raisedSideDip, 24.0f, st.hoveredMarker,
                                                    nullptr, nullptr, nullptr, &altDist);
        picked = chooseCloserHoverPick(picked, hitDist, altPicked, altDist);
    }
    if (picked == st.hoveredMarker) return false;
    st.setHovered(picked);
    return true;
}

void InputController::onMouseMove(OverlayAppState& st, float x, float y) {
    st.mouseX = x;
    st.mouseY = y;
    noteMouseActivity(GetTickCount64());

    if (draggingPanel()) {
        (m_drag == Drag::Tracker ? st.cfg.trackerX : st.cfg.nearbyX) = std::max(0.0f, x - m_dragOffsetX);
        (m_drag == Drag::Tracker ? st.cfg.trackerY : st.cfg.nearbyY) = std::max(0.0f, y - m_dragOffsetY);
        return;
    }

    if (st.nativeMap.active) {
        if (ptInRect(st.menuRect, x, y)) {
            st.setHovered({});
            return;
        }
        if (st.activeDetailMarker().valid() && ptInRect(st.detailRect, x, y)) {
            return;
        }
        const float baseR = st.estimateMapPinRadiusDip();
        const float pickRadius = std::max(22.0f, baseR + 10.0f);
        st.setHovered(pickMapMarkerAt(m_raisedSpot, st, x, y, pickRadius, 30.0f, 24.0f, st.hoveredMarker));
    }
}

void InputController::onLButtonDown(OverlayAppState& st, SharedBridge& bridge, const PlayerTelemetry& tel, float x, float y) {
    st.mouseX = x;
    st.mouseY = y;
    noteMouseActivity(GetTickCount64());
    st.searchFocused = false;
    st.keyCapture = -1;
    if (st.noteEditing) {  // nothing else before the note is saved or given up
        for (const auto& btn : st.buttons) {
            if (btn.id < BTN_NOTE_SAVE || btn.id > BTN_NOTE_BOX || !ptInRect(btn.rect, x, y)) continue;
            if (btn.id == BTN_NOTE_BOX) {
                st.noteClicked = true;
                st.noteClickX = x;
                st.noteClickY = y;
            } else {
                executeButton(st, bridge, tel, btn.id, +1);
            }
            return;
        }
        st.showToast(tr(st, "input.note_first"), 3.0);
        return;
    }
    bool onDelete = false;
    for (const auto& btn : st.buttons) onDelete |= btn.id == BTN_PHOTO_DELETE && ptInRect(btn.rect, x, y);
    if (!onDelete) st.card.deleteArmed.clear();

    for (const auto& btn : st.buttons) {
        if (ptInRect(btn.rect, x, y)) {
            executeButton(st, bridge, tel, btn.id, +1);
            return;
        }
    }

    if (st.setupOpen) st.setupNaming = false;
    if (st.setupOpen) return;  // a click beside the guide does not lose it

    st.presetDeleteArmed = -1;
    if (!ptInRect(st.listRect, x, y)) st.restoreArmed = -1;
    if (!ptInRect(st.listRect, x, y)) st.resyncArmed = false;

    for (const Drag panel : {Drag::Tracker, Drag::Nearby}) {
        const D2D1_RECT_F& r = panel == Drag::Tracker ? st.trackerRect : st.nearbyRect;
        if (r.right <= r.left || !ptInRect(r, x, y) || ptInRect(st.menuRect, x, y)) continue;
        if (panel == Drag::Nearby && st.activeDetailMarker().valid() && ptInRect(st.detailRect, x, y)) continue;  // the card is over it
        m_drag = panel;
        m_dragOffsetX = x - r.left;
        m_dragOffsetY = y - r.top;
        return;
    }

    if (st.activeDetailMarker().valid() && ptInRect(st.detailRect, x, y)) {
        return;
    }

    if (ptInRect(st.listRect, x, y)) {
        float relY = (y - st.listRect.top) + st.listScroll;
        const int rowIdx = st.menuRowAt(relY);
        if (rowIdx >= 0 && rowIdx < static_cast<int>(st.menuRows.size())) {
            st.listCursor = rowIdx;
            const auto& row = st.menuRows[rowIdx];
            bool clickedGroupBadge = (row.kind == MenuListRow::Kind::Group && x >= st.listRect.right - 66.0f);
            activateMenuRow(st, bridge, tel, rowIdx, clickedGroupBadge, +1);
        }
        return;
    }

    if (ptInRect(st.menuRect, x, y)) {
        return;
    }

    if (st.nativeMap.active) {
        if (st.mapMask.containsFixed(x, y)) return;
        const float baseR = st.estimateMapPinRadiusDip();
        MarkerRef picked = pickMapMarkerAt(m_raisedSpot, st, x, y, std::max(22.0f, baseR + 10.0f), 30.0f, 24.0f, {});
        if (picked.valid()) {
            st.pinnedMarker = picked;
            st.detailScroll = 0.0f;
            return;
        }
        if (st.pinnedMarker.valid()) {  // the empty map lets the pinned marker go first, then closes the menu
            st.pinnedMarker = {};
            st.detailScroll = 0.0f;
            return;
        }
    }

    if (m_onToggleMenu) m_onToggleMenu(false);
}

void InputController::onLButtonUp(OverlayAppState& st) {
    const Drag panel = std::exchange(m_drag, Drag::None);
    if (panel == Drag::None) return;
    // Store the position as drawn (the renderer keeps the panel inside the view). Not drawn any more (the map
    // opened, the player is gone): where the mouse left it, brought back inside when it is.
    const D2D1_RECT_F& r = panel == Drag::Tracker ? st.trackerRect : st.nearbyRect;
    if (r.right > r.left) {
        (panel == Drag::Tracker ? st.cfg.trackerX : st.cfg.nearbyX) = r.left;
        (panel == Drag::Tracker ? st.cfg.trackerY : st.cfg.nearbyY) = r.top;
    }
    st.saveConfig();
}

void InputController::onMouseWheel(OverlayAppState& st, float x, float y, int delta) {
    noteMouseActivity(GetTickCount64());
    float notches = static_cast<float>(delta) / 120.0f;

    if (st.activeDetailMarker().valid() && ptInRect(st.detailRect, x, y)) {
        st.detailScroll = std::clamp(st.detailScroll - notches * 44.0f, 0.0f, st.detailMaxScroll);
        return;
    }
    if (ptInRect(st.menuRect, x, y)) {
        st.listScroll = std::clamp(st.listScroll - notches * 68.0f, 0.0f, std::max(0.0f, st.listMaxScroll));
    }
}

void InputController::onKeyDown(OverlayAppState& st, SharedBridge& bridge, const PlayerTelemetry& tel, WPARAM vk) {
    if (st.keyCapture >= 0) return captureKey(st, static_cast<UINT>(vk));
    if (st.setupOpen && st.setupNaming) {  // every key belongs to the name
        if (vk == VK_ESCAPE || vk == VK_RETURN) st.setupNaming = false;
        else if (vk == VK_BACK && !st.setupFilterName.empty()) {
            const bool pair = IS_LOW_SURROGATE(st.setupFilterName.back());
            st.setupFilterName.pop_back();
            if (pair && !st.setupFilterName.empty()) st.setupFilterName.pop_back();
        }
        return;
    }
    if (st.setupOpen) {
        if (vk == VK_ESCAPE || (st.cfg.menuKey != 0 && vk == st.cfg.menuKey)) executeButton(st, bridge, tel, BTN_SETUP_CLOSE);
        else if (vk == VK_RETURN || vk == VK_RIGHT) executeButton(st, bridge, tel, BTN_SETUP_NEXT);
        else if (vk == VK_LEFT || vk == VK_BACK) executeButton(st, bridge, tel, BTN_SETUP_BACK);
        else if (vk == VK_DOWN) moveSetupChoice(st, 1);
        else if (vk == VK_UP) moveSetupChoice(st, -1);
        return;
    }
    if (st.noteEditing) {
        onNoteKey(st, vk);
        return;
    }
    if (st.presetNaming) {  // every key belongs to the name, the menu key included
        if (vk == VK_ESCAPE) st.leavePresetEditing();
        else if (vk == VK_RETURN) saveNamedPreset(st);
        else if (vk == VK_BACK && !st.presetName.empty()) {
            const bool pair = IS_LOW_SURROGATE(st.presetName.back());
            st.presetName.pop_back();
            if (pair && !st.presetName.empty()) st.presetName.pop_back();
        }
        return;
    }
    if (st.searchFocused) {
        if (vk == VK_ESCAPE) {
            st.searchFocused = false;
            return;
        }
        if (vk == VK_RETURN) {
            st.searchFocused = false;
            for (int i = 0; i < static_cast<int>(st.menuRows.size()); ++i) {  // the first place, past the categories
                if (st.menuRows[static_cast<size_t>(i)].kind != MenuListRow::Kind::SearchResult) continue;
                activateMenuRow(st, bridge, tel, i, false, +1);
                break;
            }
            return;
        }
        if (vk == VK_BACK && !st.searchW.empty()) {
            st.searchW.pop_back();
            st.searchDirty = true;
            st.listScroll = 0.0f;
            return;
        }
        if (vk == 'V' && (GetKeyState(VK_CONTROL) & 0x8000)) {
            if (OpenClipboard(nullptr)) {
                if (HANDLE h = GetClipboardData(CF_UNICODETEXT)) {
                    if (const wchar_t* txt = static_cast<const wchar_t*>(GlobalLock(h))) {
                        for (const wchar_t* p = txt; *p && st.searchW.size() < 48; ++p) {
                            if (*p >= 32 && *p != 127) st.searchW.push_back(*p);
                        }
                        GlobalUnlock(h);
                        st.searchDirty = true;
                        st.listScroll = 0.0f;
                    }
                }
                CloseClipboard();
            }
            return;
        }
        return;
    }

    if (vk == VK_ESCAPE || (st.cfg.menuKey != 0 && vk == st.cfg.menuKey)) {
        if (vk != VK_ESCAPE && !takeLocalMenuKey(st, tel)) return;
        if (m_onToggleMenu) m_onToggleMenu(false);
        return;
    }
    if (st.cfg.overlayToggleKey != 0 && vk == st.cfg.overlayToggleKey) {
        executeButton(st, bridge, tel, SET_OVERLAY_ENABLED);
        return;
    }
    const auto is = [&](KeyAction a) { return st.cfg.key(a) != 0 && vk == st.cfg.key(a); };
    if (vk == VK_OEM_2 || (vk == 'F' && (GetKeyState(VK_CONTROL) & 0x8000))) {
        st.activeTab = MenuTab::Search;
        st.searchFocused = true;
    } else if (const DelayKeys delay = delayKeys(); vk == delay.minus && !keyOfAnAction(st.cfg, static_cast<UINT>(vk))) {
        nudgeSyncDelay(st, -1);
    } else if (vk == delay.plus && !keyOfAnAction(st.cfg, static_cast<UINT>(vk))) {
        nudgeSyncDelay(st, +1);
    } else if (is(KeyAction::Source)) {
        int next = (static_cast<int>(st.cfg.source) + 1) % 3;
        executeButton(st, bridge, tel, BTN_SRC_GAMERSKY + next);
    } else if (is(KeyAction::Collect)) {
        if (st.activeDetailMarker().valid()) performQuickCollect(st);
    } else if (is(KeyAction::Teleport)) {
        if (st.activeDetailMarker().valid()) performQuickTeleport(st, bridge);
    } else if (is(KeyAction::Route)) {
        if (st.activeDetailMarker().valid()) performRoute(st, bridge, tel, (GetKeyState(VK_SHIFT) & 0x8000) != 0);
    } else if (is(KeyAction::HideFound) || vk == 'H') {
        executeButton(st, bridge, tel, BTN_HIDE_COLLECTED);
    }
}

void InputController::onNoteKey(OverlayAppState& st, WPARAM vk) {
    TextBox& t = st.note;
    const bool ctrl = (GetKeyState(VK_CONTROL) & 0x8000) != 0 && (GetKeyState(VK_MENU) & 0x8000) == 0;  // AltGr is both
    if (vk == VK_ESCAPE) {
        if (t.text() != st.noteBefore && !std::exchange(st.noteLeaveAsked, true)) {
            st.showToast(tr(st, "input.note_leave"), 4.0);
            return;
        }
        st.leaveNote(false);
        return;
    }
    if (vk != VK_CONTROL && vk != VK_SHIFT && vk != VK_MENU) st.noteLeaveAsked = false;
    switch (vk) {
        case VK_LEFT: t.left(); break;
        case VK_RIGHT: t.right(); break;
        case VK_HOME: t.home(); break;
        case VK_END: t.end(); break;
        case VK_UP: if (st.noteLines) t.caretAt(st.noteAbove); else t.up(); break;
        case VK_DOWN: if (st.noteLines) t.caretAt(st.noteBelow); else t.down(); break;
        case VK_BACK: t.backspace(); break;
        case VK_DELETE: t.del(); break;
        case VK_RETURN: t.insert(L"\n"); break;
        case 'V':
            if (ctrl && OpenClipboard(nullptr)) {
                if (HANDLE h = GetClipboardData(CF_UNICODETEXT)) {
                    if (const wchar_t* text = static_cast<const wchar_t*>(GlobalLock(h))) {
                        t.insert(text);
                        GlobalUnlock(h);
                    }
                }
                CloseClipboard();
            }
            break;
        default: break;
    }
    st.noteLines = false;  // until drawn again
}

void InputController::onChar(OverlayAppState& st, wchar_t ch) {
    if (ch < 32 || ch == 127) return;
    if (st.setupOpen) {
        if (st.setupNaming && st.setupFilterName.size() < MapDataStore::kMaxPresetName) st.setupFilterName.push_back(ch);
        return;
    }
    if (st.noteEditing) {
        st.note.insert(std::wstring_view(&ch, 1));
        st.noteLeaveAsked = false;
        return;
    }
    if (st.presetNaming) {
        if (st.presetName.size() < MapDataStore::kMaxPresetName) st.presetName.push_back(ch);
        return;
    }
    if (!st.searchFocused) return;
    if (st.searchW.size() < 48) {
        st.searchW.push_back(ch);
        st.searchDirty = true;
        st.listScroll = 0.0f;
    }
}

}  // namespace lmap
