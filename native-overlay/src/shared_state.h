#pragma once
#include <windows.h>
#include <atomic>
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <vector>
#include "game_progress.h"
#include "game_sync.h"
#include "icon_pixels.h"

namespace lmap {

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
    // The game's destination (waypoint), set by the player or by the mod. While the mod's own GPS route is on
    // (gps_route.h), that route instead: the player's destination is theirs and is not looked at.
    bool waypointActive = false;
    double waypointWx = 0.0;
    double waypointWy = 0.0;
    uint64_t tickCount = 0;
};

// A route: the game's own destination put on a marker (HUD::_SET_NEW_WAYPOINT_AT_COORD), or taken off.
struct RouteRequest {
    bool pending = false;
    bool clear = false;
    double wx = 0.0;
    double wy = 0.0;
};

struct TeleportRequest {
    bool pending = false;
    double wx = 0.0;
    double wy = 0.0;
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
    std::mutex foundMtx;
    std::vector<uint32_t> foundHashes;

    // Items matched by position: hash plus where the player stood when the game first reported it.
    struct FoundAt {
        uint32_t hash = 0;
        double wx = 0.0;
        double wy = 0.0;
        // Where the player went in the last minutes (base jumps: reported at the landing), oldest first
        std::vector<std::pair<double, double>> trail;
    };
    std::vector<FoundAt> foundAt;

    // Minimap blips: the overlay thread publishes the nearest uncollected
    // markers, the script thread keeps one game blip on each.
    struct MinimapTarget {
        uint64_t id = 0;
        double wx = 0.0;
        double wy = 0.0;
        uint32_t style = 0;   // style hash, 0: the default style
        uint32_t sprite = 0;  // sprite hash, 0: the style's own icon
        int rule = -1;        // index of the icon rule, for the log
        uint32_t label = 0;   // text key of the game's card, 0: none
        std::string name;     // the marker's own name for that card, in place of the key's text (blip_text.h); empty: the key's
        float radius = 0.0f;  // anti-spoiler: wx, wy are the centre of a search circle of this many metres; 0: none
        // The mod's own icon, under VISE only (vise_icons.h): its name there and its pixels. None: the rule's.
        std::string iconName;
        std::shared_ptr<const IconPixels> icon;
    };
    std::atomic<int> liveBlips{0};       // set by the script thread: the blips the game has for the mod's markers
    std::atomic<bool> viseIcons{false};  // set by the script thread: VISE is there, targets carry their icon
    std::mutex minimapMtx;
    std::vector<MinimapTarget> minimapTargets;
    uint64_t minimapVersion = 0;

    void setMinimapTargets(std::vector<MinimapTarget>&& targets) {
        std::lock_guard<std::mutex> lk(minimapMtx);
        minimapTargets = std::move(targets);
        ++minimapVersion;
    }

    // True (and out filled) when the list changed since seenVersion.
    bool takeMinimapTargets(uint64_t& seenVersion, std::vector<MinimapTarget>& out) {
        std::lock_guard<std::mutex> lk(minimapMtx);
        if (seenVersion == minimapVersion) return false;
        seenVersion = minimapVersion;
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

    void pushFound(uint32_t hash) {
        std::lock_guard<std::mutex> lk(foundMtx);
        foundHashes.push_back(hash);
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
                         const std::string& doneFormat) {
        std::lock_guard<std::mutex> lk(tpMtx);
        tpReq.pending = true;
        tpReq.wx = wx;
        tpReq.wy = wy;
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
    void requestRouteClear() {
        std::lock_guard<std::mutex> lk(routeMtx);
        routeReq = {true, true, 0.0, 0.0};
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
};

}  // namespace lmap
