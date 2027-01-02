#pragma once
#include <windows.h>
#include <functional>
#include <optional>
#include "app_state.h"
#include "pad_menu.h"
#include "map_pad.h"

namespace lmap {

// One press of a key, seen by looking at its state now and then.
class KeyPress {
public:
    bool pressed(bool down) {
        const bool fired = down && !m_down;
        m_down = down;
        return fired;
    }
    // Not looked at for a while: a key held since then is not a new press. The key that has just closed
    // the menu is still down at the next look, and used to open it again.
    void ignoreHeld() { m_down = true; }

private:
    bool m_down = false;
};

// The same press reaches the mod by two ways, ViceHook's handler and its own look at the keyboard, in
// either order: the second one to bring it is ignored, or a menu just opened would close at once.
class KeyWays {
public:
    enum Way { ViceHook = 0, Own = 1 };
    bool take(Way way, double nowSec) {
        if (nowSec - m_last[1 - way] < 0.25) return false;
        m_last[way] = nowSec;
        return true;
    }

private:
    double m_last[2] = {-1.0, -1.0};
};

// Keys of the menu that go on while held; the others act once, or a held menu key closes what it opened
inline bool repeatsWhileHeld(WPARAM vk) {
    return vk == VK_BACK || vk == VK_UP || vk == VK_DOWN || delayKeys().has(static_cast<UINT>(vk));
}

// Windows' cursor can be followed on the map: shown, and not held in one place (a port holds it in the
// centre for the camera, with a clip of a pixel or a few).
bool windowsCursorUsable(bool showing, bool hasPicture, const RECT& clip);
bool windowsCursorUsableNow();

// The place of the game's own map cursor in the view, when that is the one the mouse moves: Windows' cursor
// cannot be followed, and the game's is off the centre (or has already been steered off the centre during this
// map session, so passing back across the exact centre does not drop into a deadzone hole).
bool steeredMapCursor(const NativeMapSnapshot& map, bool windowsCursorOk, float viewW, float viewH, float& x, float& y,
                      bool gameCursorEverMoved = false);

// What points at the map's markers: Windows' cursor, the game's own cursor (steeredMapCursor), or the
// controller's selector. A pointer that moves is the mouse; the map panning with both pointers still is the
// controller, even when the game's cursor was left off the centre by the mouse. padSelector is kept between calls.
// The game's 3D map draws a blip above its place on the ground, at the height of the building there, and the
// controller's selector snaps to it there: the spot (world x, y) whose blip can be under the view's point
// sx, sy, somewhere between minDown below the map's plane and maxUp above it, within sideDip of that line.
// -1: none. heightOut: the height that fits.
int pickRaisedSpot(const NativeMapSnapshot& map, float viewW, float viewH, float sx, float sy,
                   const std::vector<std::pair<double, double>>& spots, float minDown, float maxUp, float sideDip,
                   float* heightOut = nullptr, const std::vector<float>* baseZs = nullptr);

// Cache only the geometry query. Panel coverage, hover hysteresis and
// collection filtering are still checked against the current frame.
class RaisedSpotCache {
public:
    bool matches(const OverlayAppState& st, float sx, float sy, float sideDip = 30.0f) const;
    int pick(const OverlayAppState& st, float sx, float sy, float& height, float sideDip = 30.0f);

private:
    const OverlayAppState* m_owner = nullptr;
    uint64_t m_revision = 0;
    NativeMapSnapshot m_map{};
    float m_viewW = 0, m_viewH = 0, m_sx = 0, m_sy = 0, m_sideDip = 30.0f;
    int m_spot = -1;
    float m_height = 0;
};

enum class MapPointer { Windows, GameCursor, PadSelector };
MapPointer chooseMapPointer(bool& padSelector, bool windowsCursorMoved, bool gameCursorSteered, bool gameCursorMoved,
                            bool mapPanned, bool mouseActiveRecently = false, bool padInputActive = false);

// Fades the pins while the pointer rests on the map off them (OverlayAppState::pinFade), back when it moves
void updatePinFade(OverlayAppState& st, double dt);

class InputController {
public:
    static constexpr double kTourReachM = 40.0;  // a tour's stop is reached within this many metres
    static constexpr double kTourLeftM = 90.0;   // and left behind past this many, after being reached
    using ToggleMenuFn = std::function<void(bool open)>;

    void setCallbacks(ToggleMenuFn onToggleMenu) {
        m_onToggleMenu = std::move(onToggleMenu);
    }

    // Per-frame update: tracks OS cursor hover over native map & keyboard hotkeys
    void updateFrame(OverlayAppState& st, SharedBridge& bridge, const PlayerTelemetry& tel,
                     HWND gameHwnd, float dpi, double dt);
    // Re-evaluates pause-map hover against freshly rendered `st.visiblePins` (eliminating 1-frame pan/open lag).
    // Returns true when `st.hoveredMarker` changed.
    bool syncHoverToVisiblePins(OverlayAppState& st);

    // Win32 handlers (active while Control Menu is open)
    void onMouseMove(OverlayAppState& st, float x, float y);
    void onLButtonDown(OverlayAppState& st, SharedBridge& bridge, const PlayerTelemetry& tel, float x, float y);
    void onLButtonUp(OverlayAppState& st);
    bool draggingPanel() const { return m_drag != Drag::None; }
    void onMouseWheel(OverlayAppState& st, float x, float y, int delta);
    void onKeyDown(OverlayAppState& st, SharedBridge& bridge, const PlayerTelemetry& tel, WPARAM vk);
    // Route key: on the map, to the marker of the card (again, or on the route's mark: the route is taken off);
    // while playing, to the nearest marker left in the filters.
    void performRoute(OverlayAppState& st, SharedBridge& bridge, const PlayerTelemetry& tel, bool tour = false);
    void onNoteKey(OverlayAppState& st, WPARAM vk);
    void onChar(OverlayAppState& st, wchar_t ch);
    // What the controller menu asks (pad_menu.h, while playing): a route or a tour to the nearest markers of its
    // category (or of the filters), another category, the route's marker (or the nearest one) found.
    void onPadCommand(OverlayAppState& st, SharedBridge& bridge, const PlayerTelemetry& tel, PadCommand command);
    static constexpr double kPadCollectM = 60.0;  // "found" without a route: the nearest marker within this

private:
    static constexpr uint64_t kMouseActivityHoldMs = 700;

    MarkerRef pickProjectedPinNear(const OverlayAppState& st, float sx, float sy, float radiusDip,
                                   MarkerRef currentHover = {}, float* outDistDip = nullptr) const;
    MarkerRef pickLiveMapPinNear(const OverlayAppState& st, float sx, float sy, float radiusDip,
                                 MarkerRef currentHover = {}, float* outDistDip = nullptr) const;
    MarkerRef pickMapMarkerAt(RaisedSpotCache& raised, const OverlayAppState& st, float sx, float sy, float pinRadiusDip,
                              float raisedSideDip, float raisedMatchDip, MarkerRef currentHover,
                              float* outRaisedHeight = nullptr, float* outPinX = nullptr,
                              float* outPinY = nullptr, float* outHitDistDip = nullptr) const;
    void noteMouseActivity(uint64_t nowMs) { m_lastMouseActivityMs = nowMs; }
    void resetMapPointer(OverlayAppState& st);
    void toggleOverlay(OverlayAppState& st);
    void executeButton(OverlayAppState& st, SharedBridge& bridge, const PlayerTelemetry& tel, int btnId, int dir = 1);
    void activateMenuRow(OverlayAppState& st, SharedBridge& bridge, const PlayerTelemetry& tel, int rowIdx, bool toggleGroupBox, int dir = 1);
    void saveNamedPreset(OverlayAppState& st);
    void nudgeSyncDelay(OverlayAppState& st, int steps);
    void performQuickCollect(OverlayAppState& st);
    void collectMarker(OverlayAppState& st, const MarkerRef& target);
    // The search circle's size (the settings and the controller menu); the game's destination follows
    void setSearchCircle(OverlayAppState& st, SharedBridge& bridge, const PlayerTelemetry& tel, int metres);
    // A marker's exact spot from now on (the card and the controller menu); the route goes to it
    void revealMarker(OverlayAppState& st, SharedBridge& bridge, const PlayerTelemetry& tel, const MarkerRef& target);
    // While playing: a route (or a tour) to the nearest uncollected markers of a category, or of the filters
    // (onlyCat -1), from the player
    void routeFromPlayer(OverlayAppState& st, SharedBridge& bridge, const PlayerTelemetry& tel, bool tour,
                         MapSource onlySource, int onlyCat);
    void performQuickTeleport(OverlayAppState& st, SharedBridge& bridge);
    void teleportTo(OverlayAppState& st, SharedBridge& bridge, const MarkerRef& target);
    void routeTo(OverlayAppState& st, SharedBridge& bridge, const PlayerTelemetry& tel, const MarkerRef& target,
                 const char* toastKey);
    // Each frame: the route's marker found, or the destination changed by the player.
    void clearRoute(OverlayAppState& st, SharedBridge& bridge, const PlayerTelemetry& tel);
    void followRoute(OverlayAppState& st, SharedBridge& bridge, const PlayerTelemetry& tel);
    // A tour of one category (onlyCat >= 0) or of the filters, from (sx, sy) in the markers' coordinates.
    void startTour(OverlayAppState& st, SharedBridge& bridge, const PlayerTelemetry& tel, double sx, double sy,
                   MapSource onlySource, int onlyCat);
    void goToTourStop(OverlayAppState& st, SharedBridge& bridge, const PlayerTelemetry& tel);
    void toggleLine(OverlayAppState& st, int lineIdx);
    void toggleDistrict(OverlayAppState& st, int district);
    void goToCategories(OverlayAppState& st, SharedBridge& bridge, const PlayerTelemetry& tel, const std::vector<int>& categories);
    void goToLine(OverlayAppState& st, SharedBridge& bridge, const PlayerTelemetry& tel, int lineIdx);
    void endTour(OverlayAppState& st, SharedBridge& bridge, const PlayerTelemetry& tel, const char* toastKey);
    void followTour(OverlayAppState& st, SharedBridge& bridge, const PlayerTelemetry& tel);
    void captureKey(OverlayAppState& st, UINT vk);
    void endCapture(OverlayAppState& st);
    bool takeLocalMenuKey(const OverlayAppState& st, const PlayerTelemetry& tel);

    ToggleMenuFn m_onToggleMenu;

    // A panel dragged with the Control Menu open, the collection tracker or the list of what is near:
    // cursor offset inside the panel
    enum class Drag { None, Tracker, Nearby };
    Drag m_drag = Drag::None;
    // Map selector: the mouse moves it, or the controller pans the map under it (it then sits on the
    // map's pan target). Controller mode starts when the map pans with the mouse still, and ends when
    // the mouse moves.
    bool m_padSelector = false;
    // The controller's held buttons on the map (map_pad.h)
    MapPadReader m_mapPadReader;
    MapPadHold m_mapPadHold;
    bool m_haveSelectorRef = false;
    bool m_gameCursorEverMoved = false;
    bool m_lastPointerWasPad = false;
    bool m_hasAltPadProbe = false;
    float m_altPadProbeX = 0.0f;
    float m_altPadProbeY = 0.0f;
    uint64_t m_lastMouseActivityMs = 0;
    bool m_steeredLogged = false;
    bool m_padSelectorLogged = false;
    int m_pointerLogs = 0;
    bool m_raisedLogged = false;
    RaisedSpotCache m_raisedSpot;  // under the pointer
    RaisedSpotCache m_raisedAlt;   // under the controller's second probe, the view's centre
    POINT m_lastMouseScreen{};
    float m_lastTargetX = 0.0f;
    float m_lastTargetY = 0.0f;
    float m_lastGameCursorX = 0.0f;
    float m_lastGameCursorY = 0.0f;
    float m_dragOffsetX = 0.0f;
    float m_dragOffsetY = 0.0f;

    KeyPress m_prevMenuKey;
    KeyPress m_prevOverlayKey;
    KeyPress m_prevCollectKey;
    KeyPress m_prevTeleportKey;
    KeyPress m_prevRouteKey;
    KeyPress m_prevPhotoKey;
    KeyPress m_prevHideFoundKey;
    KeyPress m_prevSyncMinusKey;
    KeyPress m_prevSyncPlusKey;
    KeyWays m_waysMenu;
    std::optional<uint64_t> m_localMenuTick;
    KeyWays m_waysOverlay;
    KeyWays m_waysCollect;
    KeyWays m_waysTeleport;
    KeyWays m_waysRoute;
    KeyWays m_waysSync;
    std::vector<int> m_padCommands;
};

}  // namespace lmap
