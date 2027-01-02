#pragma once
#include <windows.h>
#include <algorithm>
#include <atomic>
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <utility>
#include <unordered_set>
#include <vector>
#include "achievements.h"
#include "opened_list.h"
#include "place_state.h"
#include "rare_vehicles.h"
#include "game_progress.h"
#include "game_stats.h"
#include "game_sync.h"
#include "icon_pixels.h"
#include "live_map_pins.h"
#include "runtime_3d_refine.h"
#include "world_blips.h"

namespace lmap {

class BlipTracker;

struct PlayerTelemetry {
    bool valid = false;
    double wx = 0.0;
    double wy = 0.0;
    double wz = 0.0;
    float pedHeadingRad = 0.0f;
    float camHeadingRad = 0.0f;
    float speedMs = 0.0f;
    bool inVehicle = false;
    bool screenFadedOut = false;
    bool idleCam = false;  // the game's idle camera: its HUD, minimap included, is hidden
    float lookLR = 0.0f;   // the player's "look left/right" control, -1..1 (mouse or stick): the HUD sways with it
    // The game's destination (waypoint), set by the player or by the mod. While the mod's own GPS route is on
    // (gps_route.h), that route instead: the player's destination is theirs and is not looked at.
    bool waypointActive = false;
    double waypointWx = 0.0;
    double waypointWy = 0.0;
    bool waypointOwn = false;  // it is the mod's own GPS route
    uint64_t tickCount = 0;
};

// Surveys: an object just taken, seen from its category's count (pickup_watch.h)
struct Pickup {
    uint32_t serial = 0;
    uint32_t category = 0;
    uint32_t hash = 0;  // 0: not known yet
    PlayerTelemetry at;
    uint64_t atMs = 0;
};

// A route: the game's own destination put on a marker (HUD::_SET_NEW_WAYPOINT_AT_COORD), or taken off.
struct RouteRequest {
    bool pending = false;
    bool clear = false;
    double wx = 0.0;
    double wy = 0.0;
    bool ownOnly = false;  // clear: the mod's own GPS route and nothing else, the destination left is the player's
};

struct TeleportRequest {
    bool pending = false;
    double wx = 0.0;
    double wy = 0.0;
    bool hasZ = false;     // the height a player stood at there (surveys)
    bool markerZ = false;  // with hasZ: that of the marker instead, from the game's data
    float z = 0.0f;
    std::string label;
    // Texts of the player's language (UTF-8), chosen by the overlay thread for the script thread
    std::string notReadyText;
    std::string failedText;  // no ground found, the player is back where they were
    std::string doneFormat;  // "%s (%.0f, %.0f, Z=%.1f)" conversions, as the English one
};

struct SharedBridge {
    void* gameBase = nullptr;
    uint32_t gameVersion = 0;

    std::mutex telemetryMtx;
    PlayerTelemetry telemetry;

    std::mutex tpMtx;
    TeleportRequest tpReq;

    std::atomic<bool> menuOpen{false};
    std::atomic<bool> nativeMapOpen{false};
    std::atomic<bool> typingText{false};  // a text field of the menu has the keyboard: no hotkeys
    std::atomic<bool> toggleMenuRequested{false};
    std::atomic<bool> toggleOverlayRequested{false};
    std::atomic<bool> quickCollectRequested{false};
    std::atomic<bool> quickTeleportRequested{false};
    std::atomic<bool> quickSourceRequested{false};
    std::atomic<bool> routeKeyRequested{false};
    std::atomic<bool> routesAvailable{false};  // set by the script thread: the game takes routes on this build
    std::atomic<int>  routeSlot{2};  // set by the overlay: the GPS slot of the mod's own route (gps_route.h), 0: the player's destination
    std::atomic<int>  syncDelayNudge{0};  // +/- steps from '[' and ']' hotkeys
    std::atomic<int>  minimapDelayNudge{0};  // the same while playing, for the mod's icons on the minimap
    std::atomic<int>  minimapTurnNudge{0};   // Shift + '[' / ']': the minimap's turn
    std::atomic<bool> minimapIcons{false};   // the mod draws on the minimap: '[' and ']' are its own then
    std::atomic<bool> shutdownRequested{false};

    // The controller menu (pad_menu.h): the overlay thread says which shortcut opens it (-1: off), the script
    // thread reads the buttons, says whether it is open and on which line, and queues what it asks.
    std::atomic<bool> padMenuAvailable{false};  // set by the script thread: the natives are there on this build
    std::atomic<int>  padMenuCombo{-1};
    std::atomic<bool> padMenuOpen{false};
    std::atomic<int>  padMenuRow{0};
    std::atomic<uint32_t> padHiddenRows{0};  // set by the overlay: the lines not shown now (padRowBit)
    std::mutex padMtx;
    std::vector<int> padCommands;  // PadCommand
    void pushPadCommand(int command) {
        std::lock_guard<std::mutex> lk(padMtx);
        padCommands.push_back(command);
    }
    void takePadCommands(std::vector<int>& out) {
        std::lock_guard<std::mutex> lk(padMtx);
        out.insert(out.end(), padCommands.begin(), padCommands.end());
        padCommands.clear();
    }

    // Game progress sync: the script thread queues hashes the game reports as found,
    // the overlay thread turns them into collected markers.
    std::atomic<bool> gameSyncEnabled{true};
    std::atomic<bool> findsDoubtful{false};  // set by the script thread: the finds of the last moments were another save's
    std::atomic<bool> saveReloaded{false};  // set by the script thread on a resync: the overlay counts the sets again from nothing
    std::mutex foundMtx;
    std::vector<uint32_t> foundHashes;
    std::vector<uint32_t> foundLive;  // those found while playing: the others were found before, and only read now

    // Items matched by position: hash plus where the player stood when the game first reported it.
    struct FoundAt {
        uint32_t hash = 0;
        double wx = 0.0;
        double wy = 0.0;
        // Where the player went in the last minutes (base jumps: reported at the landing), oldest first
        std::vector<std::pair<double, double>> trail;
    };
    std::vector<FoundAt> foundAt;

    // What the game says was opened: a yellow box just now (box_watch.h), all its list remembers (opened_list.h)
    std::vector<OpenedThing> thingsOpened;
    void pushOpened(const OpenedThing& thing) {
        std::lock_guard<std::mutex> lk(foundMtx);
        thingsOpened.push_back(thing);
    }
    std::vector<OpenedThing> takeOpened() {
        std::lock_guard<std::mutex> lk(foundMtx);
        return std::exchange(thingsOpened, {});
    }

    // The robbery places closed now, the whole list each time it changes (place_state.h)
    std::vector<ClosedPlace> closedPlaces;
    bool closedPlacesChanged = false;
    void setClosedPlaces(const std::vector<ClosedPlace>& places) {
        std::lock_guard<std::mutex> lk(foundMtx);
        if (closedPlaces == places) return;
        closedPlaces = places;
        closedPlacesChanged = true;
    }
    bool takeClosedPlaces(std::vector<ClosedPlace>& out) {
        std::lock_guard<std::mutex> lk(foundMtx);
        if (!closedPlacesChanged) return false;
        closedPlacesChanged = false;
        out = closedPlaces;
        return true;
    }

    // A vehicle the player has just got into (rare_vehicles.h)
    std::vector<BoardedVehicle> vehiclesBoarded;
    void pushBoarded(const BoardedVehicle& vehicle) {
        std::lock_guard<std::mutex> lk(foundMtx);
        vehiclesBoarded.push_back(vehicle);
    }
    std::vector<BoardedVehicle> takeBoarded() {
        std::lock_guard<std::mutex> lk(foundMtx);
        return std::exchange(vehiclesBoarded, {});
    }

    // Surveys: the script thread tells a pickup at once, then its object's id as soon as the game gives it
    std::atomic<bool> surveysOn{false};  // set by the overlay
    std::mutex pickupMtx;
    std::vector<Pickup> pickupsSeen;
    std::vector<std::pair<uint32_t, uint32_t>> pickupsResolved;  // serial, id
    int pickupsCancelled = 0;  // 1: those of the last seconds, 2: all those still waiting
    void pushPickup(const Pickup& p) {
        std::lock_guard<std::mutex> lk(pickupMtx);
        pickupsSeen.push_back(p);
    }
    void resolvePickup(uint32_t serial, uint32_t hash) {
        std::lock_guard<std::mutex> lk(pickupMtx);
        pickupsResolved.emplace_back(serial, hash);
    }
    // A save loads, or (all) another one was noticed after the fact: the last ones may not be pickups at all
    void cancelPickups(bool all) {
        std::lock_guard<std::mutex> lk(pickupMtx);
        pickupsSeen.clear();
        pickupsResolved.clear();
        pickupsCancelled = std::max(pickupsCancelled, all ? 2 : 1);
    }
    // 1 or 2: those taken before are to be dropped, see pickupsCancelled
    int takePickups(std::vector<Pickup>& seen, std::vector<std::pair<uint32_t, uint32_t>>& resolved) {
        std::lock_guard<std::mutex> lk(pickupMtx);
        seen = std::exchange(pickupsSeen, {});
        resolved = std::exchange(pickupsResolved, {});
        return std::exchange(pickupsCancelled, 0);
    }

    // Minimap blips: the overlay thread publishes the nearest uncollected
    // markers, the script thread keeps one game blip on each.
    // Legacy uses individual minimap sprites. Only Game mode uses the
    // world catalogue, retaining its nearest pins in Radar when O hides the map.
    // While paused the overlay can change a slot's display, never its owner.
    enum class PinPool { Legacy, Radar, World };
    std::atomic<PinPool> appliedPool{PinPool::Legacy};
    struct MinimapTarget {
        uint64_t markerId = 0;  // the collectible, regardless of theme and search circle
        uint64_t id = 0;        // its current appearance
        double wx = 0.0;
        double wy = 0.0;
        float wz = 0.0f;        // resolved 3D marker elevation when hasWz is true
        bool hasWz = false;
        uint32_t style = 0;   // style hash, 0: the default style
        uint32_t sprite = 0;  // sprite hash, 0: the style's own icon
        int rule = -1;        // index of the icon rule, for the log
        uint32_t label = 0;   // text key of the game's card, 0: none
        std::string name;     // the marker's own name for that card, in place of the key's text (blip_text.h); empty: the key's
        float radius = 0.0f;  // anti-spoiler: wx, wy are the centre of a search circle of this many metres; 0: none
        // The mod's own icon, under VISE only (vise_icons.h): its name there and its pixels. None: the rule's.
        std::string iconName;
        float iconScale = 1.0f;
        std::shared_ptr<const IconPixels> icon;
        std::shared_ptr<const IconFamily> family;
        bool live = false;
        double baseX = 0, baseY = 0;
    };
    // Actual handles can outlive a publication (pause or owner-only removal).
    // Keep the map's duplicate suppression and raised hit targets in sync.
    struct GamePin {
        uint64_t markerId;
        float x, y;
        bool dot = false;  // no picture, neither VISE's nor the game's: a dot on the minimap, nothing seen on the pause map
        bool operator==(const GamePin&) const = default;
    };
    struct PinEdit {
        size_t ordinal;
        uint64_t previous;
        GamePin next;
    };
    std::vector<GamePin> gamePins;
    bool pinsChanged = false;
    std::atomic<bool> viseIcons{false};  // set by the script thread: VISE is there, targets carry their icon
    // Serializes the script's registration / cleanup with paused display edits.
    // Never hold minimapMtx when entering this lock.
    std::mutex liveMapMtx;
    BlipTracker* liveTracker = nullptr;
    MapPinView liveView{false}; // wait for the first overlay selection
    std::atomic<size_t> liveSlots{0}; // script publishes the actual count as handles arrive or retire
    // Last valid World limit, including our own handles, even in radar-only mode.
    // The overlay needs this when the player broadens filters while scripts sleep.
    std::atomic<size_t> worldAllowance{0};
    WorldBlipPool liveBudget(PinPool mode, WorldBlipPool pool, size_t held) {
        if (pool.valid()) {
            pool.includeCompleted = true;
            worldAllowance.store(pool.allowance(held), std::memory_order_release);
        }
        pool.includeCompleted = mode == PinPool::World;
        return pool;
    }
    std::unordered_set<uint64_t> liveCollected; // guarded by liveMapMtx
    std::unordered_set<uint64_t> liveNearest;   // independent of the pause overlay
    uint64_t liveWaypoint = 0;                  // live pin currently targeted by the player's waypoint
    double liveOffsetWx = 0.0;                  // last pause-map calibration offset applied to live pins
    double liveOffsetWy = 0.0;
    std::unordered_set<uint64_t> liveFiltered;  // map membership while the script sleeps

    void setLiveView(const MapPinView& view) {
        liveView = view;
        if (view.pauseMap) {
            liveOffsetWx = view.dx;
            liveOffsetWy = view.dy;
        }
        liveRetryMs = 0;
        livePending.store(true);
    }
    std::vector<PausePin> filterPins;  // selected positions and text, only rebuilt on a filter change
    IconCatalog categoryIcons;  // loaded once on the first selection of the Game pause map
    size_t mapGenieDesigns = 0;
    std::atomic<bool> liveSupported{false};
    std::atomic<bool> livePending{false};
    uint64_t liveRetryMs = 0;
    std::mutex minimapMtx;
    std::vector<MinimapTarget> minimapTargets;
    PinPool targetPool = PinPool::Legacy;
    uint64_t minimapVersion = 0;

    void setGamePins(std::vector<GamePin>&& pins) {
        std::lock_guard<std::mutex> lk(minimapMtx);
        if (gamePins == pins) return;
        gamePins = std::move(pins);
        pinsChanged = true;
    }

    // A paused pan already owns the display lock. Publish changed slots
    // directly to its reader only when both still have the same baseline.
    bool patchGamePins(const std::vector<PinEdit>& edits, size_t count) {
        std::lock_guard<std::mutex> lk(minimapMtx);
        if (pinsChanged || gamePins.size() != count) return false;
        for (const auto& edit : edits)
            if (edit.ordinal >= count || gamePins[edit.ordinal].markerId != edit.previous) return false;
        for (const auto& edit : edits) gamePins[edit.ordinal] = edit.next;
        return true;
    }

    bool takeGamePins(std::vector<GamePin>& out) {
        std::lock_guard<std::mutex> lk(minimapMtx);
        if (!pinsChanged) return false;
        out = gamePins;
        pinsChanged = false;
        return true;
    }

    void setMinimapTargets(std::vector<MinimapTarget>&& targets, PinPool pool = PinPool::Legacy) {
        std::lock_guard<std::mutex> lk(minimapMtx);
        minimapTargets = std::move(targets);
        targetPool = pool;
        ++minimapVersion;
    }

    // True (and out filled) when the list changed since seenVersion.
    bool takeMinimapTargets(uint64_t& seenVersion, std::vector<MinimapTarget>& out, PinPool* pool = nullptr) {
        std::lock_guard<std::mutex> lk(minimapMtx);
        if (seenVersion == minimapVersion) return false;
        seenVersion = minimapVersion;
        if (pool) *pool = targetPool;
        out = minimapTargets;
        return true;
    }

    void pushFoundAt(uint32_t hash, double wx, double wy, std::vector<std::pair<double, double>> trail = {}) {
        std::lock_guard<std::mutex> lk(foundMtx);
        foundAt.push_back({hash, wx, wy, std::move(trail)});
    }

    void takeFoundAt(std::vector<FoundAt>& out) {
        std::lock_guard<std::mutex> lk(foundMtx);
        out.insert(out.end(), foundAt.begin(), foundAt.end());
        foundAt.clear();
    }

    // Resync to the loaded save (#26): asked by the overlay, answered by the script thread after one whole
    // pass of questions to the game. ok false: no save running, or another one loaded meanwhile.
    std::atomic<bool> resyncRequested{false};
    struct ResyncAnswer {
        bool ok = false;
        std::vector<uint32_t> found;     // every id the game says is found
        std::vector<uint32_t> notFound;  // asked, answered, not found (weapon kits and counters left out)
    };
    bool resyncReady = false;
    ResyncAnswer resyncAnswer;
    void pushResync(ResyncAnswer answer) {
        std::lock_guard<std::mutex> lk(foundMtx);
        resyncAnswer = std::move(answer);
        resyncReady = true;
    }
    bool takeResync(ResyncAnswer& out) {
        std::lock_guard<std::mutex> lk(foundMtx);
        if (!resyncReady) return false;
        resyncReady = false;
        out = std::move(resyncAnswer);
        resyncAnswer = ResyncAnswer{};
        return true;
    }

    void pushFound(uint32_t hash, bool live = false) {
        std::lock_guard<std::mutex> lk(foundMtx);
        (live ? foundLive : foundHashes).push_back(hash);
    }
    void takeFoundLive(std::vector<uint32_t>& out) {
        std::lock_guard<std::mutex> lk(foundMtx);
        out.insert(out.end(), foundLive.begin(), foundLive.end());
        foundLive.clear();
    }

    void takeFound(std::vector<uint32_t>& out) {
        std::lock_guard<std::mutex> lk(foundMtx);
        out.insert(out.end(), foundHashes.begin(), foundHashes.end());
        foundHashes.clear();
    }

    // The game's 100% checklist, read by the script thread for the menu
    std::mutex progressMtx;
    GameProgress gameProgress;

    void setGameProgress(const GameProgress& p) {
        std::lock_guard<std::mutex> lk(progressMtx);
        gameProgress = p;
    }

    // The game's own statistics of the save (game_stats.h), each whole reading once. The serial changes when
    // another save may have been loaded.
    GameStats gameStats;
    uint32_t gameStatsSave = 0;
    bool gameStatsNew = false;
    void setGameStats(const GameStats& stats, uint32_t saveSerial) {
        std::lock_guard<std::mutex> lk(progressMtx);
        gameStats = stats;
        gameStatsSave = saveSerial;
        gameStatsNew = true;
    }
    bool takeGameStats(GameStats& stats, uint32_t& saveSerial) {
        std::lock_guard<std::mutex> lk(progressMtx);
        if (!gameStatsNew) return false;
        gameStatsNew = false;
        stats = gameStats;
        saveSerial = gameStatsSave;
        return true;
    }

    // The game's achievements as it tells them (achievements.h)
    AchievementInbox achievements;
    // Messages to be drawn by the game itself (game_notice.h), and those it would not show
    std::atomic<bool> gameNoticesOk{false};
    std::mutex noticeMtx;
    struct GameMessage { std::string title, text; };
    std::vector<GameMessage> gameNotices, gameNoticesBack;
    void pushGameNotice(GameMessage m) {
        std::lock_guard<std::mutex> lk(noticeMtx);
        gameNotices.push_back(std::move(m));
    }
    std::vector<GameMessage> takeGameNotices() {
        std::lock_guard<std::mutex> lk(noticeMtx);
        return std::exchange(gameNotices, {});
    }
    void giveBackGameNotice(GameMessage m) {
        std::lock_guard<std::mutex> lk(noticeMtx);
        gameNoticesBack.push_back(std::move(m));
    }
    std::vector<GameMessage> takeGameNoticesBack() {
        std::lock_guard<std::mutex> lk(noticeMtx);
        return std::exchange(gameNoticesBack, {});
    }
    std::atomic<uint32_t> saveLoads{0};  // another save may have been loaded

    GameProgress readGameProgress() {
        std::lock_guard<std::mutex> lk(progressMtx);
        return gameProgress;
    }

    void updateTelemetry(const PlayerTelemetry& t) {
        std::lock_guard<std::mutex> lk(telemetryMtx);
        telemetry = t;
    }

    PlayerTelemetry readTelemetry() {
        std::lock_guard<std::mutex> lk(telemetryMtx);
        return telemetry;
    }

    void requestTeleport(double wx, double wy, const std::string& label,
                         const std::string& notReadyText, const std::string& failedText,
                         const std::string& doneFormat, bool hasZ = false, float z = 0.0f, bool markerZ = false) {
        std::lock_guard<std::mutex> lk(tpMtx);
        tpReq.pending = true;
        tpReq.wx = wx;
        tpReq.wy = wy;
        tpReq.hasZ = hasZ;
        tpReq.z = z;
        tpReq.markerZ = markerZ;
        tpReq.label = label;
        tpReq.notReadyText = notReadyText;
        tpReq.failedText = failedText;
        tpReq.doneFormat = doneFormat;
    }

    std::mutex routeMtx;
    RouteRequest routeReq;

    void requestRoute(double wx, double wy) {
        std::lock_guard<std::mutex> lk(routeMtx);
        routeReq = {true, false, wx, wy};
    }
    void requestRouteClear(bool ownOnly = false) {
        std::lock_guard<std::mutex> lk(routeMtx);
        routeReq = {true, true, 0.0, 0.0, ownOnly};
    }
    // Asked, not done yet: the game stops the mod's script while its map is open
    bool routePending() {
        std::lock_guard<std::mutex> lk(routeMtx);
        return routeReq.pending;
    }
    bool takeRoute(RouteRequest& out) {
        std::lock_guard<std::mutex> lk(routeMtx);
        if (!routeReq.pending) return false;
        out = routeReq;
        routeReq.pending = false;
        return true;
    }

    bool takeTeleport(TeleportRequest& out) {
        std::lock_guard<std::mutex> lk(tpMtx);
        if (!tpReq.pending) return false;
        out = tpReq;
        tpReq.pending = false;
        return true;
    }

    // Path-3 Runtime 3D Auto-Correction bridge: overlay publishes baseline targets & excluded (collected/moved)
    // hashes; script fiber pushes validated runtime 3D coordinate refinements back to the overlay.
    std::mutex refineMtx;
    std::vector<RuntimeRefineTarget> refineTargets;
    uint64_t refineTargetsVersion = 0;
    std::unordered_set<uint32_t> refineExcludedHashes;
    uint64_t refineExcludedVersion = 0;
    std::vector<RuntimeRefinedCoord> refinedCoords;

    void setRefineTargets(std::vector<RuntimeRefineTarget>&& targets,
                          std::unordered_set<uint32_t>&& excluded) {
        std::lock_guard<std::mutex> lk(refineMtx);
        refineTargets = std::move(targets);
        ++refineTargetsVersion;
        refineExcludedHashes = std::move(excluded);
        ++refineExcludedVersion;
    }

    void setRefineExcluded(std::unordered_set<uint32_t>&& excluded) {
        std::lock_guard<std::mutex> lk(refineMtx);
        refineExcludedHashes = std::move(excluded);
        ++refineExcludedVersion;
    }

    bool syncRefineState(uint64_t& seenTargetsVer, std::vector<RuntimeRefineTarget>& outTargets,
                         uint64_t& seenExclVer, std::unordered_set<uint32_t>& outExcluded) {
        std::lock_guard<std::mutex> lk(refineMtx);
        bool newTargets = false;
        if (seenTargetsVer != refineTargetsVersion) {
            seenTargetsVer = refineTargetsVersion;
            outTargets = refineTargets;
            newTargets = true;
        }
        if (seenExclVer != refineExcludedVersion) {
            seenExclVer = refineExcludedVersion;
            outExcluded = refineExcludedHashes;
        }
        return newTargets;
    }

    void pushRefinedCoords(const std::vector<RuntimeRefinedCoord>& list) {
        if (list.empty()) return;
        std::lock_guard<std::mutex> lk(refineMtx);
        refinedCoords.insert(refinedCoords.end(), list.begin(), list.end());
    }

    void takeRefinedCoords(std::vector<RuntimeRefinedCoord>& out) {
        std::lock_guard<std::mutex> lk(refineMtx);
        out.insert(out.end(), refinedCoords.begin(), refinedCoords.end());
        refinedCoords.clear();
    }
};

}  // namespace lmap
