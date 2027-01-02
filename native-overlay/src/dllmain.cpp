#include <windows.h>
#include <algorithm>
#include <bit>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>
#include "blip_tracker.h"
#include "box_watch.h"
#include "opened_list.h"
#include "world_blips.h"
#include "vise_icons.h"
#include "family_cooldowns.h"
#include "object_pool_scan.h"
#include "game_build.h"
#include "game_notice.h"
#include "game_sync.h"
#include "gps_route.h"
#include "blip_text.h"
#include "overlay_window.h"
#include "pickup_watch.h"
#include "pad_menu.h"
#include "runtime_3d_refine.h"
#include "shared_state.h"
#include "teleport_plan.h"
#include "update_check.h"
#include "vicehook_dyn.h"

namespace {

HMODULE g_module = nullptr;
lmap::SharedBridge g_bridge;
// Never destroyed: when the game ends, Windows has already stopped the overlay thread, maybe in the middle of
// a draw, and releasing its graphics objects then (under the loader lock) can hang or crash the game on exit
lmap::OverlayWindow& g_overlay = *new lmap::OverlayWindow;
std::atomic<bool> g_registered{false};

std::filesystem::path resolvePluginDataDir(HMODULE mod) {
    wchar_t pathBuf[MAX_PATH * 2] = {};
    DWORD len = GetModuleFileNameW(mod, pathBuf, static_cast<DWORD>(std::size(pathBuf)));
    std::filesystem::path modPath = (len > 0) ? std::filesystem::path(pathBuf) : std::filesystem::current_path();
    // Share the LeonidaMap data/icons/progress folder beside the .asi!
    return modPath.parent_path() / "LeonidaMap";
}

// ViceHook's keyboard hook sees keys from every program: only when one of the game process's own windows
// (the game or the overlay menu) has the focus may a hotkey act.
bool ourWindowHasFocus() {
    HWND fg = GetForegroundWindow();
    if (!fg || IsIconic(fg)) return false;
    DWORD pid = 0;
    GetWindowThreadProcessId(fg, &pid);
    return pid == GetCurrentProcessId();
}

void onViceHookKey(DWORD key, WORD /*repeats*/, BYTE /*scanCode*/, BOOL /*isExtended*/,
                   BOOL /*isWithAlt*/, BOOL wasDownBefore, BOOL isUpNow) {
    if (isUpNow || wasDownBefore || g_bridge.shutdownRequested.load(std::memory_order_relaxed)) return;
    if (g_bridge.typingText.load(std::memory_order_acquire)) return;
    if (!ourWindowHasFocus()) return;
    const auto& cfg = g_overlay.config();
    if (cfg.menuKey != 0 && key == cfg.menuKey) {
        g_bridge.toggleMenuRequested.store(true, std::memory_order_release);
    } else if (cfg.overlayToggleKey != 0 && key == cfg.overlayToggleKey) {
        g_bridge.toggleOverlayRequested.store(true, std::memory_order_release);
    } else if (g_bridge.nativeMapOpen.load(std::memory_order_relaxed) &&
               !g_bridge.menuOpen.load(std::memory_order_relaxed)) {
        if (cfg.quickCollectKey != 0 && key == cfg.quickCollectKey) {
            g_bridge.quickCollectRequested.store(true, std::memory_order_release);
        } else if (cfg.quickTeleportKey != 0 && key == cfg.quickTeleportKey) {
            g_bridge.quickTeleportRequested.store(true, std::memory_order_release);
        } else if (cfg.quickSourceKey != 0 && key == cfg.quickSourceKey) {
            g_bridge.quickSourceRequested.store(true, std::memory_order_release);
        } else if (cfg.routeKey != 0 && key == cfg.routeKey) {
            // Only on the map: under VISE the keys come through here once the game's scripts run again, after the
            // map has closed, and the same press would then ask for the nearest marker. While playing, the overlay
            // reads the key itself.
            g_bridge.routeKeyRequested.store(true, std::memory_order_release);
        } else if (const lmap::DelayKeys delay = lmap::delayKeys(); key == delay.minus) {
            g_bridge.syncDelayNudge.fetch_sub(1, std::memory_order_relaxed);
        } else if (key == delay.plus) {
            g_bridge.syncDelayNudge.fetch_add(1, std::memory_order_relaxed);
        }
    } else if (g_bridge.minimapIcons.load(std::memory_order_relaxed) &&
               !g_bridge.menuOpen.load(std::memory_order_relaxed) && (GetAsyncKeyState(VK_CONTROL) & 0x8000) != 0) {
        // While playing, only with Ctrl: the keys alone are too easily pressed by mistake, and the delay is saved
        const bool shift = (GetAsyncKeyState(VK_SHIFT) & 0x8000) != 0;
        auto& nudge = shift ? g_bridge.minimapTurnNudge : g_bridge.minimapDelayNudge;
        const lmap::DelayKeys delay = lmap::delayKeys();
        if (key == delay.minus) {
            nudge.fetch_sub(1, std::memory_order_relaxed);
        } else if (key == delay.plus) {
            nudge.fetch_add(1, std::memory_order_relaxed);
        }
    }
}

// Teleport spread over several ticks: the player is held in the air, frozen, until the ground of the
// destination is loaded. No ground found: back to where they were, never dropped or left under the map.
// Invincibility is left alone on purpose: switching it off at the end would undo a trainer's god mode.
struct ActiveTeleport {
    enum class Phase { None, Going, Returning };
    Phase phase = Phase::None;
    lmap::TeleportRequest req{};
    lmap::TeleportWait wait;
    vh::Entity target{};
    vh::Vector3 origin{};  // before the first teleport, kept when another one replaces it on the way
    vh::Vector3 hold{};
    bool hasVelocity = false;
    bool hasWater = false;
    bool groundWorks = false;    // the ground function answered where the player stood
    uint64_t lookedSinceMs = 0;  // for the floor under the marker, in vain so far
    uint64_t watchUntilMs = 0;   // landed on water alone: the ground is looked for a little longer

    bool active() const { return phase != Phase::None; }
};

constexpr float kTeleportHoldZ = 150.0f;  // clears the roofs; from much higher the ground does not load

void holdAt(const ActiveTeleport& tp, const vh::Vector3& pos) {
    using namespace vh::natives;
    requestCollisionAtCoord(pos);
    setEntityCoordsNoOffset(tp.target, pos, FALSE, FALSE, FALSE, 0.0f);
    if (tp.hasVelocity) vh::invoke<void>(vh::natives::ID_SET_ENTITY_VELOCITY, tp.target, vh::Vector3{});
}

void releaseTeleport(ActiveTeleport& tp) {
    using namespace vh::natives;
    if (tp.target.valid() && doesEntityExist(tp.target)) freezeEntityPosition(tp.target, FALSE);
    tp.phase = ActiveTeleport::Phase::None;
}

lmap::TeleportFloor probeFloor(const vh::Vector3& where, bool askWater) {
    using namespace vh::natives;
    lmap::TeleportFloor floor;
    if (askWater) {
        for (float hz : {kTeleportHoldZ, 2.0f}) {
            alignas(16) uint64_t out[2] = {};  // the native writes a float through the pointer
            const vh::Vector3 at{where.x, where.y, hz, 0.0f};
            if (vh::invoke<BOOL>(ID_GET_WATER_HEIGHT_NO_WAVES, at, reinterpret_cast<uint64_t>(out)) == FALSE) continue;
            std::memcpy(&floor.waterZ, out, sizeof(float));
            floor.hasWater = std::isfinite(floor.waterZ) && std::fabs(floor.waterZ) < 500.0f;
            if (floor.hasWater) break;
        }
    }
    for (float hz : {600.0f, 350.0f, 180.0f, 90.0f, 45.0f, 20.0f, 5.0f}) {
        float gz = 0.0f;
        vh::Vector3 normal{};
        const vh::Vector3 probe{where.x, where.y, hz, 0.0f};
        if (getGroundZAndNormal(probe, &gz, &normal) && std::isfinite(gz)) {
            floor.hasGround = true;
            floor.groundZ = gz;
            break;
        }
    }
    return floor;
}

void startTeleport(ActiveTeleport& tp, const lmap::TeleportRequest& req) {
    using namespace vh::natives;
    vh::Ped ped = playerPedId();
    if (!ped.valid() || !doesEntityExist(ped) || !vh::nativeAvailable(ID_GET_GROUND_Z_AND_NORMAL)) {
        vh::notify(req.notReadyText.c_str());
        return;
    }

    vh::Entity target = ped;
    if (isPedSittingInAnyVehicle(ped)) {
        vh::Vehicle veh = getVehiclePedIsUsing(ped, FALSE);
        if (veh.valid() && doesEntityExist(veh)) {
            target = veh;
        }
    }

    const vh::Vector3 origin = tp.active() ? tp.origin : getEntityCoords(target, FALSE);
    if (!std::isfinite(origin.x) || !std::isfinite(origin.y) || !std::isfinite(origin.z)) {
        vh::notify(req.notReadyText.c_str());
        return;
    }
    // Asked where the player stands, which is loaded. No answer there and no water either: the function is
    // out of order, and water alone at the destination would prove nothing. At sea the last answer holds.
    bool groundWorks = tp.groundWorks;
    if (!tp.active()) {
        const lmap::TeleportFloor here = probeFloor(origin, vh::nativeAvailable(ID_GET_WATER_HEIGHT_NO_WAVES));
        const bool atSea = here.hasWater && std::fabs(origin.z - here.waterZ) < 3.0f;
        if (here.hasGround) groundWorks = true;
        else if (!atSea) groundWorks = false;
    }
    if (tp.active()) releaseTeleport(tp);

    tp = ActiveTeleport{};
    tp.groundWorks = groundWorks;
    tp.phase = ActiveTeleport::Phase::Going;
    tp.req = req;
    if (isPedSittingInAnyVehicle(ped)) tp.req.hasZ = false;  // a car goes to the ground, not on a roof or in a room
    tp.target = target;
    tp.origin = origin;
    tp.hold = vh::Vector3{static_cast<float>(req.wx), static_cast<float>(req.wy),
                          tp.req.hasZ ? std::max(kTeleportHoldZ, req.z + 20.0f) : kTeleportHoldZ, 0.0f};
    tp.hasVelocity = vh::nativeAvailable(ID_SET_ENTITY_VELOCITY);
    tp.hasWater = vh::nativeAvailable(ID_GET_WATER_HEIGHT_NO_WAVES);
    tp.wait.start(GetTickCount64());
    freezeEntityPosition(target, TRUE);
    holdAt(tp, tp.hold);
}

void tickTeleport(ActiveTeleport& tp) {
    using namespace vh::natives;
    if (!tp.target.valid() || !doesEntityExist(tp.target)) {
        tp.phase = ActiveTeleport::Phase::None;
        return;
    }

    const bool going = tp.phase == ActiveTeleport::Phase::Going;
    const uint64_t nowMs = GetTickCount64();
    vh::Vector3 hold = going ? tp.hold : tp.origin;
    if (going && tp.req.hasZ && tp.req.markerZ && tp.lookedSinceMs != 0) hold.z = lmap::teleportHoldZ(hold.z, tp.req.z, nowMs - tp.lookedSinceMs);
    holdAt(tp, hold);
    const auto action = tp.wait.tick(nowMs, g_bridge.nativeMapOpen.load(std::memory_order_relaxed),
                                     hasCollisionLoadedAroundEntity(tp.target) != FALSE);
    if (action == lmap::TeleportWait::Action::Wait) return;

    if (!going) {  // back at the start: its ground is there again, or will not come
        releaseTeleport(tp);
        vh::notify(tp.req.failedText.c_str());
        return;
    }

    const bool giveUp = action == lmap::TeleportWait::Action::GiveUp;
    const lmap::TeleportFloor floor = probeFloor(tp.hold, tp.hasWater);
    float finalZ = 0.0f;
    bool arrived = false;
    if (tp.req.hasZ && tp.req.markerZ && !lmap::teleportMarkerZUsable(floor, tp.req.z)) tp.req.hasZ = false;
    float gz = 0.0f;
    bool found = false;
    if (tp.req.hasZ) {
        vh::Vector3 normal{};
        const vh::Vector3 from{tp.hold.x, tp.hold.y, tp.req.z + 0.5f, 0.0f};
        found = getGroundZAndNormal(from, &gz, &normal) && std::isfinite(gz);
        arrived = lmap::teleportKnownZ(found, gz, tp.req.z, finalZ);
    }
    // That floor may load a little after the ground below
    if (!arrived && tp.req.hasZ && tp.lookedSinceMs == 0) tp.lookedSinceMs = nowMs;
    if (!arrived && tp.req.hasZ && !giveUp && nowMs - tp.lookedSinceMs < 1800) return;
    if (!arrived && tp.req.hasZ && tp.req.markerZ) arrived = lmap::teleportBelowMarkerZ(found, gz, floor, tp.req.z, finalZ);
    if (!arrived) arrived = lmap::teleportArrivalZ(floor, tp.groundWorks && (giveUp || tp.wait.waterAlone(nowMs)), finalZ);
    if (!arrived && !giveUp) return;
    vh::log("Teleport to (%.0f, %.0f): %s after %llu ms, collision %d ticks, ground %s %.1f, water %s %.1f, ground function %s, marker %.1f, put at %.1f",
            tp.hold.x, tp.hold.y, arrived ? "arrived" : "given up",
            static_cast<unsigned long long>(tp.wait.elapsedMs(nowMs)), tp.wait.loadedTicks(),
            floor.hasGround ? "yes" : "no", floor.groundZ, floor.hasWater ? "yes" : "no", floor.waterZ,
            tp.groundWorks ? "ok" : "silent", tp.req.hasZ ? tp.req.z : 0.0f, finalZ);
    if (arrived) {
        holdAt(tp, vh::Vector3{tp.hold.x, tp.hold.y, finalZ, 0.0f});
        releaseTeleport(tp);
        if (!floor.hasGround) tp.watchUntilMs = nowMs + 5000;
        vh::notify(lmap::formatTeleportDone(tp.req.doneFormat, tp.req.label, tp.hold.x, tp.hold.y, finalZ).c_str());
        return;
    }

    tp.phase = ActiveTeleport::Phase::Returning;
    tp.wait.start(nowMs);
    holdAt(tp, tp.origin);
}

// Lifts the player back up if the land they were put under at last loads.
void watchLanding(ActiveTeleport& tp) {
    using namespace vh::natives;
    if (GetTickCount64() >= tp.watchUntilMs || !tp.target.valid() || !doesEntityExist(tp.target)) {
        tp.watchUntilMs = 0;
        return;
    }
    const vh::Vector3 at = getEntityCoords(tp.target, FALSE);
    if (std::hypot(at.x - tp.hold.x, at.y - tp.hold.y) > 25.0f) {  // gone on their way
        tp.watchUntilMs = 0;
        return;
    }
    const lmap::TeleportFloor floor = probeFloor(at, false);
    if (!lmap::teleportSankUnderGround(floor, at.z)) return;
    holdAt(tp, vh::Vector3{at.x, at.y, floor.groundZ + 1.2f, 0.0f});
    tp.watchUntilMs = 0;
    vh::log("Teleport: ground %.1f found above the player (%.1f), lifted onto it", floor.groundZ, at.z);
}

void setNativeBlipText(int handle, const std::string& name) {
    lmap::BlipText text(name);
    vh::invoke<void>(lmap::ID_BLIP_SET_TEXT, static_cast<uint64_t>(static_cast<uint32_t>(handle)), text.object());
}

uint32_t joaat(const std::string& text) {
    uint32_t h = 0;
    for (unsigned char c : text) {
        if (c >= 'A' && c <= 'Z') c = static_cast<unsigned char>(c - 'A' + 'a');
        h += c;
        h += h << 10;
        h ^= h >> 6;
    }
    h += h << 3;
    h ^= h >> 11;
    h += h << 15;
    return h;
}

void removeBlip(int handle) {
    // REMOVE_BLIP takes the address of the handle and zeroes it
    alignas(16) uint64_t handleSlot[2] = {static_cast<uint32_t>(handle), 0};
    vh::invoke<void>(vh::natives::ID_REMOVE_BLIP, reinterpret_cast<uint64_t>(handleSlot));
}

bool blipExists(int handle) {
    return handle != 0 && vh::invoke<int>(vh::natives::ID_DOES_BLIP_EXIST, static_cast<uint64_t>(static_cast<uint32_t>(handle))) != 0;
}

// What the mod changed in the game. Not inside the script: ViceHook ends it where it waits.
ActiveTeleport g_teleport;
lmap::BlipTracker g_blips;
lmap::ViseMapIcons g_viseIcons;  // the mod's icons on those blips, under VISE only
lmap::GpsRoute g_gpsRoute;       // the mod's own route, under VISE 0.9.8+ only

// The game's calls of the mod's own route (gps_route.h)
lmap::GpsRouteOps gpsRouteOps() {
    lmap::GpsRouteOps ops;
    ops.addBlip = [](double x, double y, double z) {
        const vh::Vector3 pos{static_cast<float>(x), static_cast<float>(y), static_cast<float>(z)};
        const int blip = vh::invoke<int>(vh::natives::ID_BLIP_ADD_FOR_COORDS, static_cast<uint64_t>(lmap::kGpsRouteBlipStyle), pos);
        if (blip != 0 && vh::nativeAvailable(lmap::ID_BLIP_ADD_MODIFIER)) {
            vh::invoke<int>(lmap::ID_BLIP_ADD_MODIFIER, static_cast<uint64_t>(static_cast<uint32_t>(blip)),
                            static_cast<uint64_t>(lmap::kGpsRouteKeepDistance));
        }
        return blip;
    };
    ops.blipExists = [](int blip) { return blipExists(blip); };
    ops.removeBlip = [](int blip) { removeBlip(blip); };
    ops.start = [](int slot, int blip) {
        return vh::invoke<int>(lmap::ID_VISE_START_GPS_ROUTE_TO_BLIP, static_cast<uint64_t>(static_cast<uint32_t>(slot)),
                               static_cast<uint64_t>(lmap::kGpsRouteColour), static_cast<uint64_t>(0),
                               static_cast<uint64_t>(static_cast<uint32_t>(blip))) != 0;
    };
    ops.stop = [](int slot) { vh::invoke<void>(lmap::ID_STOP_ROUTE_IN_GPS_SLOT, static_cast<uint64_t>(static_cast<uint32_t>(slot))); };
    return ops;
}

// On the script thread, waits for nothing: before ViceHook unloads the plugin, or when another copy takes over.
void leaveGame() {
    g_bridge.shutdownRequested.store(true, std::memory_order_release);  // the overlay thread ends by itself
    if (g_teleport.active()) {  // not left frozen, nor dropped from the sky
        holdAt(g_teleport, g_teleport.origin);
        releaseTeleport(g_teleport);
    }
    g_gpsRoute.clear(gpsRouteOps());
    lmap::AchievementWatch::stop();
    std::lock_guard liveGuard(g_bridge.liveMapMtx);
    g_bridge.liveTracker = nullptr;
    g_bridge.liveSupported.store(false, std::memory_order_release);
    g_blips.retireAll();
    g_blips.retryRemovals();
    if (g_blips.empty()) g_viseIcons.releaseAll();
    else vh::log("Minimap blips: owner unavailable at unload, retaining styles for remaining blips");
}

// Poll waypoint immediately after a route change, every 10 ticks, or while a live map update is pending.
bool shouldPollWaypoint(bool routeTaken, uint64_t ticks) {
    return routeTaken || (ticks % 10) == 0 || g_bridge.livePending.load(std::memory_order_relaxed);
}

// Apply the initial live display state for a newly created native blip (keeping nearby and waypoint pins on radar).
bool updateInitialLivePin(lmap::LiveMapPin& live, const lmap::LiveMapPool& pool, int handle,
                          float& x, float& y, const lmap::MapPinView& view, uint64_t markerId, bool done) {
    auto initial = view;
    if (!g_bridge.liveFiltered.contains(markerId)) initial.visible = false;
    const bool keepOnRadar = !view.visible && g_bridge.liveNearest.contains(markerId);
    const bool isWaypoint = !view.visible && g_bridge.liveWaypoint != 0 && markerId == g_bridge.liveWaypoint;
    return live.update(pool, handle, x, y, initial, done, keepOnRadar, nullptr, nullptr, isWaypoint);
}

// Keep the player's waypoint-targeted native blip visible on the minimap edge while the mod's own GPS route is off.
void syncWaypointPin(bool waypointActive, double waypointWx, double waypointWy) {
    const uint64_t waypointPin = (waypointActive && !g_gpsRoute.active())
        ? g_blips.markerNear(waypointWx, waypointWy, 5.0, g_bridge.liveOffsetWx, g_bridge.liveOffsetWy)
        : 0ull;
    if (waypointPin != g_bridge.liveWaypoint) {
        g_bridge.liveWaypoint = waypointPin;
        g_bridge.livePending.store(true);
    }
}

bool pauseMapBlipsHeld(const lmap::SharedBridge& bridge) {
#ifndef _WIN32
    // On PengVIn the script fiber keeps ticking in the pause menu. Hold native blip mutations
    // while the pause map is open so the overlay can toggle, borrow, and pan live pins cleanly
    // without REMOVE_BLIP / BLIP_ADD_FOR_COORDS churn.
    return bridge.nativeMapOpen.load(std::memory_order_acquire);
#else
    (void)bridge;
    return false;
#endif
}

std::unique_lock<std::mutex> tryLockLiveBlipsForGameplay(lmap::SharedBridge& bridge) {
    if (pauseMapBlipsHeld(bridge)) return {};
    std::unique_lock<std::mutex> guard(bridge.liveMapMtx);
    if (pauseMapBlipsHeld(bridge)) return {};
    return guard;
}

void scriptLoop() {
    using namespace vh::natives;
    uint64_t ticks = 0;

    // After a plugin reload the old copy may need a moment to finish its last save
    for (int waited = 0; !g_overlay.claimInstance(); ++waited) {
        if (waited == 0) vh::log("Another copy of the map mod is running: it is asked to stop, this one starts after it");
        if (waited == 100) vh::log("The other copy of the map mod is still running: this one stays off meanwhile");
        lmap::SingleInstance::askOtherToStop();
        vh::wait(waited < 100 ? 50 : 1000);
    }
    // This code stays in memory until the game ends: its overlay thread may outlive an unload
    HMODULE pinned = nullptr;
    GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_PIN,
                       reinterpret_cast<LPCWSTR>(&scriptLoop), &pinned);

    g_bridge.gameBase = vh::api().getGameBase ? vh::api().getGameBase() : nullptr;
    g_bridge.gameVersion = vh::api().getGameVersion ? vh::api().getGameVersion() : 0u;

    auto dataDir = resolvePluginDataDir(g_module);
    vh::log("Initializing LeonidaNativeMap v%s (base=0x%llX build=%u data=%s)",
            lmap::kVersion,
            reinterpret_cast<unsigned long long>(g_bridge.gameBase),
            g_bridge.gameVersion,
            // The folder it sits in (mods, plugins...) and its own, not the whole path: it holds the Windows user
            // name, and players paste this log in their reports
            lmap::MapDataStore::pathToUtf8(dataDir.parent_path().filename() / dataDir.filename()).c_str());
    g_overlay.start(g_module, dataDir, &g_bridge);

    bool hasCamRot = vh::nativeAvailable(ID_GET_GAMEPLAY_CAM_ROT);
    bool hasFade   = vh::nativeAvailable(ID_IS_SCREEN_FADED_OUT);
    const bool hasIdleCam = vh::nativeAvailable(ID_IS_CINEMATIC_IDLE_CAM_RENDERING);
    const bool hasLook = vh::nativeAvailable(ID_GET_CONTROL_NORMAL);
    bool hasSpeed  = vh::nativeAvailable(ID_GET_ENTITY_SPEED);
    bool hasInVeh  = vh::nativeAvailable(ID_IS_PED_SITTING_IN_ANY_VEHICLE);

    // Collectibles the game can be asked about directly (cards, flamingos, book swaps).
    // Only on the build whose native table was checked, a few items per tick, repeated
    // so that pickups made during play get ticked too.
    constexpr uint32_t kSyncBuild = lmap::kKnownGameBuild;
    std::vector<uint32_t> scanHashes;
    std::vector<bool> scanByPosition;  // 'p' items: reported with the player position, never from the first pass
    std::vector<bool> scanReported;
    // Category counters (kind 'n'): the game counts finds per category, so a find whose id is
    // not in the table still shows there. When a counter rises by more than the known ids of
    // its category explain, the overlay ticks the nearest uncollected marker of the pool.
    struct CategoryCounter {
        uint32_t category = 0;
        std::string pool;
        int unexplained = 0;      // found in the category minus known ids found, as last settled
        bool pending = false;     // a rise seen at the end of the previous pass, to be confirmed
        double pendingWx = 0.0;
        double pendingWy = 0.0;
        int poolSize = 0;         // markers of the pool
        bool completeSent = false;  // whole category found: every marker of the pool reported once
        std::vector<size_t> poolScanIndices;  // scanHashes indices targeting this pool
    };
    const bool hasCategoryTotal = vh::nativeAvailable(ID_COLLECTABLE_CATEGORY_GET_NUM_COLLECTABLES);
    std::vector<CategoryCounter> counters;
    std::vector<uint32_t> scanCategory;
    {
        lmap::GameItemMap gameItems;
        if (g_bridge.gameVersion == kSyncBuild && vh::nativeAvailable(ID_COLLECTABLE_GET_NUM_FOUND) &&
            gameItems.load(dataDir / "data" / "game_items.txt")) {
            std::vector<std::string> scanTargets;
            for (const auto& item : gameItems.items()) {
                if (item.kind == 'c' || item.kind == 's' || item.kind == 'p') {
                    scanHashes.push_back(item.hash);
                    scanByPosition.push_back(item.kind == 'p');
                    scanTargets.push_back(item.progressKey);
                }
            }
            scanReported.assign(scanHashes.size(), false);
            scanCategory.assign(scanHashes.size(), 0u);
            if (vh::nativeAvailable(ID_COLLECTABLE_GET_CATEGORY) && vh::nativeAvailable(ID_COLLECTABLE_CATEGORY_GET_NUM_FOUND)) {
                for (const auto& item : gameItems.items()) {
                    if (item.kind == 'n') {
                        CategoryCounter counter;
                        counter.category = item.hash;
                        counter.pool = item.progressKey;
                        const auto* pool = gameItems.pool(item.progressKey);
                        counter.poolSize = pool ? static_cast<int>(pool->size()) : 0;
                        for (size_t i = 0; i < scanTargets.size(); ++i) {
                            if (scanByPosition[i] && scanTargets[i] == counter.pool) counter.poolScanIndices.push_back(i);
                        }
                        counters.push_back(std::move(counter));
                    }
                }
            }
        }
        vh::log("Game sync: scanning %zu collectibles through the game", scanHashes.size());
    }

    // Gang locations (stat "ganglocationcleared" of the location) and weapon kits (held in a
    // story character's inventory): asked on the same build only, a few per tick, once the
    // collectibles pass has run. Same natives and arguments as public tracker plugins use.
    constexpr uint32_t kStatGangLocationCleared = 0x7B9F9321u;  // joaat("ganglocationcleared")
    struct DiscoverySyncItem {
        uint32_t hash = 0;
        uint32_t locHash = 0;
    };
    struct FamilySyncItem {
        uint32_t hash = 0;
        uint32_t familyHash = 0;
        int16_t variation = lmap::kFamilyCooldownAnyVariation;
        uint8_t category = lmap::kFamilyCooldownAnyCategory;
    };
    std::vector<uint32_t> opHashes, kitHashes;
    std::vector<DiscoverySyncItem> discItems;
    std::vector<FamilySyncItem> famItems;
    struct RobbedPlace {
        uint32_t hash = 0;
        lmap::GameStat stat;
        lmap::PlaceWatch watch;
    };
    std::vector<RobbedPlace> places;  // closed now or not (place_state.h)
    size_t placeCursor = 0;
    uint64_t placeResumeMs = 0;
#ifdef LMAP_RESEARCH
    struct RobberyPlace { uint32_t hash = 0; char kind = 0; };
    std::vector<RobberyPlace> robberyPlaces;
#endif
    std::vector<bool> opReported, kitReported, discReported, famReported;
    std::vector<bool> opAnswered, discAnswered;  // read at least once (resync, #26)
    {
        lmap::GameItemMap gameItems;
        if (g_bridge.gameVersion == kSyncBuild && gameItems.load(dataDir / "data" / "game_items.txt")) {
            const bool statsOk = vh::nativeAvailable(ID_STAT_ID_GET_BOOL) && vh::nativeAvailable(ID_STAT_ID_IS_VALID);
            const bool inventoryOk = vh::nativeAvailable(ID_INVENTORY_GET_ITEM_COUNT) &&
                                     vh::nativeAvailable(ID_INVENTORY_GET_ID_FROM_PED);
            const bool discoveryOk = vh::nativeAvailable(ID_IS_STATE_FLAG_OF_CONTENT_LOCATION_SET);
            for (const auto& item : gameItems.items()) {
                if (item.kind == 'g' && statsOk) opHashes.push_back(item.hash);
                if (item.kind == 'k' && inventoryOk) kitHashes.push_back(item.hash);
                if (item.kind == 'b' && discoveryOk) {
                    discItems.push_back({item.hash, item.statOwner != 0 ? item.statOwner : item.hash});
                }
                if ((item.kind == 'r' || item.kind == 'q') && discoveryOk && statsOk && vh::nativeAvailable(ID_STAT_ID_GET_INT) &&
                    vh::nativeAvailable(ID_GET_CLOCK_HOURS) && vh::nativeAvailable(ID_GET_CLOCK_MINUTES)) {
                    RobbedPlace place{item.hash, {}, {}};
                    if (lmap::gameStatOf(item, place.stat)) places.push_back(place);
                }
#ifdef LMAP_RESEARCH
                if (item.kind == 'r' || item.kind == 'q') robberyPlaces.push_back({item.hash, item.kind});
#endif
                if (item.kind == 'F') {
                    famItems.push_back({item.hash, item.statOwner != 0 ? item.statOwner : item.hash,
                                        item.familyVariation, item.familyCategory});
                }
            }
        }
        opReported.assign(opHashes.size(), false);
        opAnswered.assign(opHashes.size(), false);
        kitReported.assign(kitHashes.size(), false);
        discReported.assign(discItems.size(), false);
        discAnswered.assign(discItems.size(), false);
        famReported.assign(famItems.size(), false);
        vh::log("Game sync: scanning %zu gang locations, %zu weapon kits, %zu discovery locations and %zu encounter families",
                opHashes.size(), kitHashes.size(), discItems.size(), famItems.size());
    }
    // Stunts (kinds t, j: stat completionstate, non-zero when done) and meditation spots (kind m: bool
    // stat 0xA74BEE3D), qualifiers of the owner story000. Found at load: reported without a position
    // (t: its marker; j, m: learnt marker or complete pool); found later: with the player's position
    // and recent path (a base jump is reported at the landing, its marker is the take-off).
    // Activities (kinds d, h, a, v) have exact markers and are reported without a position too.
    struct StatItem {
        uint32_t hash = 0;
        char kind = 't';
        lmap::GameStat stat;
        bool reported = false;
        bool answered = false;      // the game gave a value at the last question (resync, #26)
        lmap::CounterRise counter;  // kinds x, y and u only
        uint32_t counterLogged = 0xFFFFFFFFu;  // kind u: the count last written to the log
    };
    std::vector<StatItem> statItems;
    {
        lmap::GameItemMap gameItems;
        const bool statsOk = vh::nativeAvailable(ID_STAT_ID_GET_BOOL) && vh::nativeAvailable(ID_STAT_ID_GET_INT);
        if (g_bridge.gameVersion == kSyncBuild && statsOk && gameItems.load(dataDir / "data" / "game_items.txt")) {
            for (const auto& item : gameItems.items()) {
                lmap::GameStat stat;
                if (lmap::gameStatOf(item, stat)) statItems.push_back({item.hash, item.kind, stat});
            }
        }
        vh::log("Game sync: scanning %zu stunts, meditation spots, robbery locations and activities through the game's stats",
                statItems.size());
    }
    // The 100% checklist, all its lines every five seconds: shown in the menu, nothing is ticked from it
    const bool progressOk = g_bridge.gameVersion == kSyncBuild && vh::nativeAvailable(ID_STAT_ID_GET_FLOAT);
    if (!progressOk) vh::log("100%% checklist: not available with this version of the game");
    size_t progressCursor = 0;
    uint64_t progressResumeMs = 0;
    lmap::GameProgress progressRead;
    float progressLogged = -1.0f;
    // The game's own statistics (game_stats.h): the menu's figures, session and badges, every ten seconds
    const bool gameStatsOk = progressOk && vh::nativeAvailable(ID_STAT_ID_GET_INT);
    size_t gameStatsCursor = 0;
    uint64_t gameStatsResumeMs = 0;
    uint32_t saveSerial = 0;
    bool gameStatsLogged = false;
    lmap::GameStats gameStatsRead;
    const bool hasCharacterInventory = vh::nativeAvailable(ID_INVENTORY_GET_CHARACTER_ID);
    const bool hasInventoryValid = vh::nativeAvailable(ID_INVENTORY_GET_INVENTORY_IS_VALID);
    const bool hasVehicleInventory = vh::nativeAvailable(ID_INVENTORY_GET_ID_FROM_VEHICLE) &&
                                     vh::nativeAvailable(ID_GET_VEHICLE_PED_IS_USING);
    const bool hasBoarding = vh::nativeAvailable(ID_IS_PED_SITTING_IN_ANY_VEHICLE) &&
                             vh::nativeAvailable(ID_GET_VEHICLE_PED_IS_USING) && vh::nativeAvailable(ID_GET_ENTITY_MODEL);
    if (!hasBoarding) vh::log("Rare vehicles: not available on this build");
    lmap::BoardingWatch boardingWatch;
    lmap::SyncSessionFlags syncFlags;
    size_t& statCursor = syncFlags.statCursor;
    bool& statBaselineDone = syncFlags.statBaselineDone;
    uint64_t& statResumeMs = syncFlags.statResumeMs;
    size_t& statLastLogged = syncFlags.statLastLogged;
    std::vector<std::pair<double, double>> recentPath;  // one point a second, about two minutes
    uint64_t pathNextMs = 0;
    size_t& opCursor = syncFlags.opCursor;
    size_t& kitCursor = syncFlags.kitCursor;
    size_t& discCursor = syncFlags.discCursor;
    std::vector<lmap::FamilyCooldownEntry> exhaustedFamilies;
    uint64_t& extraResumeMs = syncFlags.extraResumeMs;
    bool& extraSummaryLogged = syncFlags.extraSummaryLogged;
    size_t& extraLastTotal = syncFlags.extraLastTotal;
    uint32_t inventoryIds[16] = {};
    int inventoryCount = 0;
    int kitInventories = 0;  // at the last whole look at the weapon kits
    bool inventoryLogged = false;
    uint64_t lastPedInventoryRaw = 0;
    // Research aid: if data/../probe_names.txt exists, ask the game about each candidate
    // collectible name once per session and write what it answers to probe_results.txt.
    std::vector<std::string> probeNames;
    std::vector<std::string> probeValues;
    if (!scanHashes.empty()) {
        std::ifstream probeFile(dataDir / "probe_names.txt");
        std::string line;
        while (probeFile.is_open() && std::getline(probeFile, line)) {
            while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) line.pop_back();
            if (!line.empty() && line[0] != '#') probeNames.push_back(line);
        }
        if (!probeNames.empty()) vh::log("Game probe: %zu candidate names to try", probeNames.size());
    }
    size_t probeCursor = 0;
    // Research (stat_probe=1): read once the statistics of data/stat_probe.txt, with the owners 0 and
    // story000, and write what the game answers to stat_probe_results.txt. Nothing is ticked.
    std::vector<lmap::StatProbeEntry> statProbes;
    if (g_overlay.config().statProbe && g_bridge.gameVersion == kSyncBuild) {
        std::ifstream statFile(dataDir / "data" / "stat_probe.txt");
        std::string line;
        lmap::StatProbeEntry entry;
        while (statFile.is_open() && std::getline(statFile, line)) {
            if (lmap::parseStatProbeLine(line, entry)) statProbes.push_back(entry);
        }
        vh::log("Stat probe: %zu statistics to read", statProbes.size());
    }
    const bool statNativesOk = vh::nativeAvailable(ID_STAT_ID_IS_VALID) && vh::nativeAvailable(ID_STAT_ID_GET_BOOL) &&
                               vh::nativeAvailable(ID_STAT_ID_GET_INT);
    std::vector<std::string> statProbeResults;
    size_t statProbeCursor = 0;
    // Then, every five seconds, the activities again: each change goes to stat_watch.txt with where
    // the player is and went (a race starts far from its end).
    lmap::StatWatch statWatch;
    size_t watchCursor = 0;
    uint64_t watchResumeMs = 0;
    bool watchStarted = false;
    std::vector<std::string> watchChanges;
    std::vector<std::pair<double, double>> watchPath;
    auto readProbeStat = [](const lmap::StatProbeEntry& e, uint32_t owner, int& valid, int& ok) {
        alignas(16) uint64_t statId[4];
        lmap::makeStatId(e.base, e.qualifier, owner, statId);
        valid = vh::invoke<int>(ID_STAT_ID_IS_VALID, reinterpret_cast<uint64_t>(statId)) != 0 ? 1 : 0;
        alignas(16) uint64_t value = 0;
        ok = vh::invoke<int>(e.isBool ? ID_STAT_ID_GET_BOOL : ID_STAT_ID_GET_INT,
                             reinterpret_cast<uint64_t>(statId), reinterpret_cast<uint64_t>(&value)) != 0 ? 1 : 0;
        return static_cast<int>(static_cast<int32_t>(value & 0xFFFFFFFFull));
    };
    const bool probeExtra = vh::nativeAvailable(ID_COLLECTABLE_GET_NUM_TURNED_IN) && vh::nativeAvailable(ID_COLLECTABLE_GET_CATEGORY) &&
                            vh::nativeAvailable(ID_COLLECTABLE_GET_SUBCATEGORY) && vh::nativeAvailable(ID_COLLECTABLE_CATEGORY_GET_NUM_FOUND) &&
                            vh::nativeAvailable(ID_COLLECTABLE_CATEGORY_GET_NUM_COLLECTABLES);
    std::vector<lmap::SharedBridge::MinimapTarget> blipTargets;
    uint64_t blipSeenVersion = 0;
    std::unordered_map<int, int> blipLogged;  // icon rule -> blips written to the log
    // Research catalog (minimap_blip_catalog=1): the names of data/minimap_catalog.txt shown once
    // around the player, 12 per ring clockwise from north, for five minutes.
    std::vector<std::string> catalogNames;
    if (g_overlay.config().minimapBlipCatalog) {
        std::ifstream catalogFile(dataDir / "data" / "minimap_catalog.txt");
        std::string line;
        while (catalogFile.is_open() && std::getline(catalogFile, line)) {
            while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) line.pop_back();
            if (!line.empty() && line[0] != '#') catalogNames.push_back(line);
        }
        vh::log("Minimap catalog: %zu names to show", catalogNames.size());
    }
    bool catalogShown = false;
    bool catalogActive = false;
    ULONGLONG catalogEndMs = 0;
    using PinPool = lmap::SharedBridge::PinPool;
    PinPool pinPool = PinPool::Legacy;
    bool retainedWorld = false;
    size_t nextBlip = 0;
    uint64_t nextIconAttempt = 0;
    bool blipFailureLogged = false;
    const bool hasBlipSprite = vh::nativeAvailable(ID_SET_BLIP_SPRITE);
    const bool hasBlipLabel = vh::nativeAvailable(ID_SET_BLIP_LABEL_KEY);
    const bool hasSetBlipCoords = vh::nativeAvailable(ID_SET_BLIP_COORDS);
    // The marker's own name on the game's card (blip_text.h), on the known build only: the game calls back into the mod
    const bool hasBlipText = g_bridge.gameVersion == kSyncBuild && vh::nativeAvailable(lmap::ID_BLIP_SET_TEXT);
    bool blipTextLogged = false;
    const bool hasBlipNatives = g_bridge.gameVersion == kSyncBuild && vh::nativeAvailable(ID_BLIP_ADD_FOR_COORDS) &&
                                 vh::nativeAvailable(ID_REMOVE_BLIP) && vh::nativeAvailable(ID_DOES_BLIP_EXIST);
    const bool hasBlips = hasBlipNatives && vh::nativeAvailable(ID_GET_BLIP_COORDS);
    vh::log("Minimap blips: game natives %s", hasBlips ? "available" : "not available on this build");
    if (hasBlips) vh::log("Minimap blips: cross-script coordinate checks and removal retries enabled");
    // Anti-spoiler: search circles on the game's maps; without it the blip alone, at the circle's centre
    const bool hasBlipRadius = hasBlips && vh::nativeAvailable(ID_BLIP_ADD_FOR_RADIUS);
    bool blipRadiusLogged = false;
    // Routes: the four destination natives, checked on the known build only
    const bool hasRoute = g_bridge.gameVersion == kSyncBuild && vh::nativeAvailable(ID_SET_NEW_WAYPOINT_AT_COORD) &&
                          vh::nativeAvailable(ID_SET_WAYPOINT_OFF) && vh::nativeAvailable(ID_IS_WAYPOINT_ACTIVE) &&
                          vh::nativeAvailable(ID_GET_WAYPOINT_COORDS);
    g_bridge.routesAvailable.store(hasRoute, std::memory_order_release);
    // The mod's own route beside the player's destination: VISE 0.9.8 or newer offers it (gps_route.h)
    bool hasGpsRoute = hasRoute && hasBlipNatives && vh::nativeAvailable(lmap::ID_VISE_START_GPS_ROUTE_TO_BLIP) &&
                       vh::nativeAvailable(lmap::ID_STOP_ROUTE_IN_GPS_SLOT);
    vh::log("Route: %s", !hasRoute ? "not available on this build"
                         : hasGpsRoute ? "the mod's own GPS route (VISE), beside the player's destination"
                                       : "the player's destination");
    const lmap::GpsRouteOps routeOps = gpsRouteOps();
    // The controller menu while playing (pad_menu.h): the button natives, on the known build only
    const bool hasPadMenu = lmap::padMenuNativesPresent(g_bridge.gameVersion);
    const bool hasPadFiring = hasPadMenu && lmap::padFiringNativesPresent();
    g_bridge.padMenuAvailable.store(hasPadMenu, std::memory_order_release);
    vh::log("Controller menu: %s", hasPadMenu ? (hasPadFiring ? "available" : "available, shooting not held")
                                              : "not available on this build");
    // Path-3 Safe Runtime 3D Auto-Correction (build 1794606036 only, script fiber only)
    lmap::Runtime3dNatives path3Natives;
    if (g_bridge.gameVersion == kSyncBuild) {
        const bool hasObjectPool = g_bridge.gameBase != nullptr;
        const bool hasNativeClosestFallback = vh::nativeAvailable(ID_GET_CLOSEST_OBJECT_OF_TYPE) &&
                                              vh::nativeAvailable(ID_DOES_ENTITY_EXIST) &&
                                              vh::nativeAvailable(ID_GET_ENTITY_COORDS);
        path3Natives.hasGuidProp = vh::nativeAvailable(ID_COLLECTABLE_GET_DATA_GUID) &&
                                   vh::nativeAvailable(ID_GET_PROP_WORLD_POSITION);
        path3Natives.hasSpawnModel = vh::nativeAvailable(ID_COLLECTABLE_GET_SPAWN_MODEL) &&
                                     (hasObjectPool || hasNativeClosestFallback);
        path3Natives.hasLocation = vh::nativeAvailable(ID_GET_LOCATION_BLIP_COORDS);
        path3Natives.getGuid = [](uint32_t hash, vh::Entity& outGuid) {
            return collectableGetDataGuid(hash, kCollectableFieldGuid, &outGuid);
        };
        path3Natives.getPropPos = [](const vh::Entity& guid, vh::Vector3& outPos) {
            return getPropWorldPosition(guid, &outPos);
        };
        path3Natives.getSpawnModel = [](uint32_t hash) {
            return collectableGetSpawnModel(hash);
        };
        path3Natives.snapClosestModel = [hasNativeClosestFallback](const vh::Vector3& center, float radius,
                                                                   uint64_t model64, vh::Vector3& outPos) {
            // Primary: read-only SEH-guarded CObject fwPool scan (sees script/scenario-spawned collectible cards
            // & pickups that OBJECT::GET_CLOSEST_OBJECT_OF_TYPE filters out via popMask=0x9036 / [ent+0xCC]).
            lmap::ObjectPoolMatch hit{};
            if (lmap::findNearestObjectInPoolByModel64(g_bridge.gameBase, g_bridge.gameVersion,
                                                       center.x, center.y, center.z, radius, model64, hit)) {
                outPos = vh::Vector3{hit.wx, hit.wy, hit.wz, 0.0f};
                return true;
            }
            if (!hasNativeClosestFallback) return false;
            const vh::Object obj = getClosestObjectOfType(center, radius, model64, FALSE);
            if (!obj.valid() || doesEntityExist(obj) == FALSE) return false;
            outPos = getEntityCoords(obj, FALSE);
            return true;
        };
        path3Natives.getLocationPos = [](uint32_t locHash, vh::Vector3& outPos) {
            outPos = getLocationBlipCoords(locHash, 0u);
            return true;
        };
    }
    vh::log("Runtime 3D refine: %s (guid=%d, model=%d, loc=%d)",
            path3Natives.anyAvailable() ? "ready" : "not available on this build",
            path3Natives.hasGuidProp ? 1 : 0, path3Natives.hasSpawnModel ? 1 : 0,
            path3Natives.hasLocation ? 1 : 0);
    lmap::Runtime3dRefiner runtimeRefiner;
    std::vector<lmap::RuntimeRefineTarget> refineTargetsBuf;
    std::unordered_set<uint32_t> refineExcludedSet;
    uint64_t refineTargetsSeenVer = 0, refineExcludedSeenVer = 0;
    std::vector<lmap::RuntimeRefinedCoord> refineBatchOut;
    const lmap::PadControls padControls;
    lmap::PadMenu padMenu;
    bool padMenuLogged = false;
    bool waypointActive = false;
    double waypointWx = 0.0, waypointWy = 0.0;
    // The targets then come with their icon, and the blips already there are made again with it
    bool viseAttached = false;
    const auto lookForVise = [&] {
        if (viseAttached || !hasBlips || !g_viseIcons.attach()) return;
        viseAttached = true;
        if (g_viseIcons.nativeVariants() && lmap::LiveMapPool::supported(g_bridge.gameBase, g_bridge.gameVersion)) {
            std::lock_guard liveGuard(g_bridge.liveMapMtx);
            g_blips.setIcons(g_viseIcons);
            g_bridge.liveTracker = &g_blips;
            g_bridge.liveSupported.store(true, std::memory_order_release);
            vh::log("World map: live visibility and calibration available for VISE coordinate pins");
        }
        g_bridge.viseIcons.store(true, std::memory_order_release);
        vh::log("Minimap blips: VISE found, the blips can show the mod's own icons");
    };
    lookForVise();
    std::string viseLoggedError;
    size_t& scanCursor = syncFlags.scanCursor;
    bool& scanBaselineDone = syncFlags.scanBaselineDone;  // first full pass: what was already found before this session
    uint64_t& scanResumeMs = syncFlags.scanResumeMs;
    uint64_t pedValidTicks = 0;
    ActiveTeleport& teleport = g_teleport;
    lmap::SaveWatch saveWatch;
    bool syncWasOn = g_bridge.gameSyncEnabled.load(std::memory_order_relaxed);
    // Resync to the loaded save (#26), see below
    bool resyncActive = false, resyncScanDone = false, resyncStatDone = false, resyncExtraDone = false;
    uint64_t resyncDeadlineMs = 0;
    lmap::PassFinds scanFinds, statFinds;
    // Told once per session, whatever is read again: a marker the player unticked since stays so
    std::unordered_set<uint32_t> told;
    // live: found while playing, not read at a load
    auto pushFoundOnce = [&told](uint32_t hash, bool live = false) {
        if (told.insert(hash).second) g_bridge.pushFound(hash, live);
    };
    auto settleFinds = [&](lmap::PassFinds& finds, bool whereKnown) {
        const bool trusted = whereKnown && !finds.tooMany();
        auto list = finds.take();
        if (!trusted && !list.empty()) vh::log("Game sync: %zu finds at once, taken as made before (another save)", list.size());
        for (auto& find : list) {
            if (!trusted) pushFoundOnce(find.hash);
            else if (told.insert(find.hash).second) g_bridge.pushFoundAt(find.hash, find.wx, find.wy, std::move(find.trail));
        }
    };

    // Surveys: the category counters read at every frame, only while the surveys are on (pickup_watch.h)
    lmap::PickupWatch pickupWatch;
    lmap::OpenPickups openPickups;
    std::vector<uint32_t> pickupCategories;
    uint32_t pickupSerial = 0;
    size_t pickupCursor = 0;
    // Yellow boxes: which one was opened (box_watch.h)
    lmap::BoxWatch boxWatch;
    const bool hasBoxWatch = g_bridge.gameVersion == kSyncBuild && g_bridge.gameBase && vh::nativeAvailable(ID_STAT_ID_IS_VALID) &&
                             vh::nativeAvailable(ID_STAT_ID_GET_INT);
    vh::log("Yellow boxes: %s", hasBoxWatch ? "ticked as they are opened" : "not available on this build");
    // And those the game has in its list of what was opened, before the mod too (opened_list.h)
    lmap::OpenedThings openedLooks;
    std::vector<lmap::OpenedThing> openedThings;
    const bool hasOpenedList = g_bridge.gameVersion == kSyncBuild && g_bridge.gameBase;
    bool openedListLogged = false;
    // An object the game now says is found: ticked as before, and the id of the pickup seen in its category
    auto reportFound = [&](size_t i, const lmap::PlayerTelemetry& now) {
        scanReported[i] = true;
        double wx = now.wx, wy = now.wy;
        bool placed = now.valid;
        lmap::Pickup p;
        if (scanBaselineDone && openPickups.take(scanCategory[i], p)) {
            g_bridge.resolvePickup(p.serial, scanHashes[i]);
            wx = p.at.wx;
            wy = p.at.wy;
            placed = true;
        }
        if (!scanByPosition[i] || !scanBaselineDone) {
            // 'p' items found before this session: no position, only a learnt marker
            // or a complete pool can tick them (overlay thread)
            pushFoundOnce(scanHashes[i], scanBaselineDone);
        } else if (placed) {
            scanFinds.add({scanHashes[i], wx, wy, {}});
        }
    };

    lmap::GameNotice gameNotice;
    std::vector<lmap::SharedBridge::GameMessage> notices;  // achievements for it to show, one after the other
    uint64_t noticeNextMs = 0;
    int noticeTries = 0;
    while (!g_bridge.shutdownRequested.load(std::memory_order_relaxed)) {
        ++ticks;
        // The pauses and the path are counted in time: in frames they shrank as the frame rate rose (a path of
        // "60 seconds" was 15 at 120 frames a second)
        const uint64_t nowMs = GetTickCount64();

        // The achievements just won, in a message of the game's own
        if (!gameNotice.attached() && (ticks % 64) == 1 && gameNotice.attach()) g_bridge.gameNoticesOk.store(true);
        if (gameNotice.attached() && pedValidTicks > 0 && !(hasFade && isScreenFadedOut() != FALSE)) {
            for (auto& m : g_bridge.takeGameNotices()) notices.push_back(std::move(m));
            if (!notices.empty() && nowMs >= noticeNextMs) {
                const auto answer = gameNotice.show(lmap::kAchievementNotice, notices.front().title.c_str(), notices.front().text.c_str(), 6.0f);
                noticeNextMs = nowMs + 2000;
                if (answer == VISE_OK) {
                    notices.erase(notices.begin());
                    noticeNextMs = nowMs + 7000;  // the next one after it, not over it
                    noticeTries = 0;
                } else if (answer == VISE_ERR_NOT_SUPPORTED || ++noticeTries >= 5) {  // the mod's own message instead
                    vh::log("Achievements: VISE does not show its message (%d)", static_cast<int>(answer));
                    if (answer == VISE_ERR_NOT_SUPPORTED) g_bridge.gameNoticesOk.store(false);
                    for (auto& m : std::exchange(notices, {})) g_bridge.giveBackGameNotice(std::move(m));
                    noticeTries = 0;
                }
            }
#ifdef LMAP_ACHIEVEMENT_TRIAL
            // Trial build: a message asked for while the game runs, LeonidaMap/succes_message.txt: "kind 0-4|title|text"
            if ((ticks % 64) == 2) {
                const auto asked = dataDir / "succes_message.txt";
                std::error_code ec;
                if (std::filesystem::exists(asked, ec)) {
                    std::string kind, title, text;
                    {
                        std::ifstream in(asked);
                        std::getline(in, kind, '|');
                        std::getline(in, title, '|');
                        std::getline(in, text);
                    }
                    std::filesystem::remove(asked, ec);
                    const int k = std::clamp(std::atoi(kind.c_str()), 0, 4);
                    const auto answer = gameNotice.show(static_cast<vise_gameui_notice_kind_t>(k), title.c_str(), text.c_str(), 7.0f);
                    vh::log("Trial message: kind %d, VISE answers %d", k, static_cast<int>(answer));
                }
            }
#endif
        }

        // 1. While Control Menu is open, block keyboard input to the game (controller untouched)
        if (g_bridge.menuOpen.load(std::memory_order_acquire)) {
            if (vh::api().blockGameInput) {
                vh::api().blockGameInput(vh::BLOCK_KEYBOARD);
            }
        }

        // 2. Pending or running teleport. The rest waits meanwhile: the player is not really there yet
        lmap::TeleportRequest tp{};
        if (g_bridge.takeTeleport(tp)) {
            startTeleport(teleport, tp);
        } else if (teleport.active()) {
            tickTeleport(teleport);
        }
        if (teleport.active()) {
            vh::wait(0);
            continue;
        }
        if (teleport.watchUntilMs != 0) watchLanding(teleport);

        // 3. Read player telemetry
        lmap::PlayerTelemetry tel{};
        tel.tickCount = ticks;
        tel.screenFadedOut = hasFade ? (isScreenFadedOut() != FALSE) : false;
        tel.idleCam = hasIdleCam && isIdleCamRendering() != FALSE;
        if (hasLook) {
            static const uint32_t lookLR = lmap::joaat("INPUT_LOOK_LR");
            const float v = getControlNormal(0, lookLR);
            tel.lookLR = std::isfinite(v) ? std::clamp(v, -1.0f, 1.0f) : 0.0f;
        }

        vh::Ped ped = playerPedId();
        if (ped.valid() && doesEntityExist(ped)) {
            vh::Vector3 pos = getEntityCoords(ped, FALSE);
            if (std::isfinite(pos.x) && std::isfinite(pos.y)) {
                tel.valid = true;
                tel.wx = pos.x;
                tel.wy = pos.y;
                tel.wz = pos.z;
                tel.pedHeadingRad = getEntityHeading(ped);
                tel.camHeadingRad = hasCamRot ? getGameplayCamRot(2).z : tel.pedHeadingRad;
                tel.speedMs = hasSpeed ? getEntitySpeed(ped) : 0.0f;
                tel.inVehicle = hasInVeh ? (isPedSittingInAnyVehicle(ped) != FALSE) : false;
            }
        }
        // Routes: the game's destination, asked for by the overlay and read back for it
        if (hasRoute) {
            lmap::RouteRequest route;
            const int routeSlot = g_bridge.routeSlot.load(std::memory_order_relaxed);
            const bool routeTaken = g_bridge.takeRoute(route);
            if (routeTaken) {
                const double routeZ = tel.valid ? tel.wz : 0.0;
                if (g_gpsRoute.active() && (route.clear || !lmap::gpsRouteSlotValid(routeSlot))) {
                    g_gpsRoute.clear(routeOps);
                    vh::log("Route: the mod's own route cleared");
                    if (!route.clear) setNewWaypointAtCoord(static_cast<float>(route.wx), static_cast<float>(route.wy),
                                                            static_cast<float>(routeZ));
                } else if (route.clear && route.ownOnly) {
                    vh::log("Route: the mod's own route was gone already, the player's destination is left alone");
                } else if (route.clear) {
                    setWaypointOff();
                    vh::log("Route: cleared");
                } else if (hasGpsRoute && lmap::gpsRouteSlotValid(routeSlot) &&
                           g_gpsRoute.set(routeOps, routeSlot, route.wx, route.wy, routeZ)) {
                    vh::log("Route: the mod's own route to (%.0f, %.0f) in GPS slot %d", route.wx, route.wy, routeSlot);
                } else {
                    if (hasGpsRoute && lmap::gpsRouteSlotValid(routeSlot)) {
                        hasGpsRoute = false;  // refused once: the player's destination for this session
                        vh::log("Route: the game refused the mod's own route, the player's destination instead");
                    }
                    setNewWaypointAtCoord(static_cast<float>(route.wx), static_cast<float>(route.wy),
                                          static_cast<float>(tel.valid ? tel.wz : 0.0));
                    vh::log("Route: destination set at (%.0f, %.0f), the game has one: %d", route.wx, route.wy,
                            isWaypointActive() != FALSE ? 1 : 0);
                }
            }
            if (shouldPollWaypoint(routeTaken, ticks)) {  // at once after a request or map close: keep waypoint pin visibility in sync
                g_gpsRoute.poll(routeOps);
                if (g_gpsRoute.active()) {  // the mod's own route: the player's destination is not the mod's business
                    waypointActive = true;
                    waypointWx = g_gpsRoute.wx();
                    waypointWy = g_gpsRoute.wy();
                } else {
                    waypointActive = isWaypointActive() != FALSE;
                    if (waypointActive) {
                        const vh::Vector3 w = getWaypointCoords();
                        waypointWx = w.x;
                        waypointWy = w.y;
                    }
                }
            }
            tel.waypointActive = waypointActive;
            tel.waypointOwn = g_gpsRoute.active();
            tel.waypointWx = waypointWx;
            tel.waypointWy = waypointWy;
        }

        g_bridge.updateTelemetry(tel);

        // The controller menu: the buttons read first, then, open, the game's uses of them off for this frame
        if (hasPadMenu) {
            const int combo = g_bridge.padMenuCombo.load(std::memory_order_relaxed);
            const bool allowed = combo >= 0 && tel.valid && !tel.screenFadedOut &&
                                 !g_bridge.menuOpen.load(std::memory_order_acquire) &&
                                 !g_bridge.nativeMapOpen.load(std::memory_order_relaxed);
            const uint32_t which = !allowed ? 0u : padMenu.open() ? lmap::kPadAllButtons : lmap::padComboMask(combo);
            const lmap::PadState pad = which ? lmap::readPad(padControls, tel.inVehicle, which) : lmap::PadState{};
            const lmap::PadCommand command =
                padMenu.update(pad, combo, allowed, g_bridge.padHiddenRows.load(std::memory_order_acquire));
            if (command != lmap::PadCommand::None) g_bridge.pushPadCommand(static_cast<int>(command));
            if (padMenu.open() != g_bridge.padMenuOpen.load(std::memory_order_relaxed) && !padMenuLogged) {
                padMenuLogged = true;
                vh::log("Controller menu: opened (%s)", tel.inVehicle ? "in a vehicle" : "on foot");
            }
            g_bridge.padMenuRow.store(padMenu.row(), std::memory_order_release);
            g_bridge.padMenuOpen.store(padMenu.open(), std::memory_order_release);
            if (padMenu.open()) lmap::holdGameControls(padControls, tel.inVehicle, hasPadFiring);
        }

        // Another save may have been loaded: what it holds is asked again from the start, as at the first load
        auto restartSync = [&](bool whereKnown) {
            if (!whereKnown) g_bridge.findsDoubtful.store(true, std::memory_order_release);
            settleFinds(scanFinds, whereKnown);
            settleFinds(statFinds, whereKnown);
            g_bridge.cancelPickups(!whereKnown);
            pickupWatch.reset();
            boxWatch.reset();
            openedLooks.restart();
            openPickups.clear();
            if (scanBaselineDone) vh::log("Game sync: a save is loading, the finds are read again");
            syncFlags.reset(scanReported, opReported, opAnswered, kitReported, &discReported, &discAnswered, &famReported);
            runtimeRefiner.resetSession();
            refineExcludedSet.clear();
            refineExcludedSeenVer = 0;
            for (auto& counter : counters) counter.pending = counter.completeSent = false;
            for (auto& item : statItems) {
                item.reported = false;
                item.answered = false;
                item.counter = lmap::CounterRise{};
                item.counterLogged = 0xFFFFFFFFu;
            }
            recentPath.clear();
            for (auto& place : places) place.watch = lmap::PlaceWatch{};
            placeCursor = 0;
            placeResumeMs = 0;
            ++saveSerial;
            g_bridge.saveLoads.fetch_add(1);
            gameStatsCursor = 0;  // a reading never mixes two saves
            gameStatsResumeMs = 0;
            g_bridge.setClosedPlaces({});
            if (resyncActive) {  // the answers of two saves would be mixed: given up, asked again by the player
                resyncActive = false;
                g_bridge.pushResync({});
                vh::log("Game sync: resync given up, another save is loading");
            }
        };
        if (saveWatch.player(tel.valid) == lmap::SaveWatch::Sign::Gap) restartSync(true);
        // The sync switched on again: what was found meanwhile is ticked, as at a load, but was not found just now
        if (const bool on = g_bridge.gameSyncEnabled.load(std::memory_order_relaxed); on != syncWasOn) {
            syncWasOn = on;
            if (on) restartSync(false);
        }

        // Resync to the loaded save (#26): everything is asked again, and what the game does not say is found is
        // told to the overlay too, which unticks it. One whole pass of each kind of question, a minute at most.
        if (g_bridge.resyncRequested.exchange(false, std::memory_order_acq_rel) && !resyncActive) {
            restartSync(false);
            openedLooks.forget();
            told.clear();  // what this save holds is told again, and what it finds later too
            g_bridge.saveReloaded.store(true, std::memory_order_release);  // sets are counted again from nothing
            resyncActive = true;
            resyncDeadlineMs = nowMs + 60000;
            resyncScanDone = scanHashes.empty();
            resyncStatDone = statItems.empty();
            resyncExtraDone = opHashes.empty() && kitHashes.empty() && discItems.empty() && famItems.empty();
            vh::log("Game sync: resync to the loaded save asked, everything is read again");
        }
        if (resyncActive && resyncScanDone && resyncStatDone && resyncExtraDone) {
            resyncActive = false;
            lmap::SharedBridge::ResyncAnswer answer;
            answer.ok = true;
            for (size_t i = 0; i < scanHashes.size(); ++i) {
                (scanReported[i] ? answer.found : answer.notFound).push_back(static_cast<uint32_t>(scanHashes[i]));
            }
            for (size_t i = 0; i < opHashes.size(); ++i) {
                if (opReported[i]) answer.found.push_back(static_cast<uint32_t>(opHashes[i]));
                else if (opAnswered[i]) answer.notFound.push_back(static_cast<uint32_t>(opHashes[i]));
            }
            for (size_t i = 0; i < kitHashes.size(); ++i) {  // owned or unknown: a kit is never unticked
                if (kitReported[i]) answer.found.push_back(static_cast<uint32_t>(kitHashes[i]));
            }
            for (size_t i = 0; i < discItems.size(); ++i) {
                if (discReported[i]) answer.found.push_back(discItems[i].hash);
                else if (discAnswered[i]) answer.notFound.push_back(discItems[i].hash);
            }
            for (size_t i = 0; i < famItems.size(); ++i) {  // exhausted or unknown: one that can still come back may have been done
                if (famReported[i]) answer.found.push_back(famItems[i].hash);
            }
            for (const auto& item : statItems) {
                if (lmap::isCounterKind(item.kind)) continue;
                if (item.reported) answer.found.push_back(item.hash);
                else if (item.answered) answer.notFound.push_back(item.hash);
            }
            vh::log("Game sync: resync read, %zu found and %zu not found", answer.found.size(), answer.notFound.size());
            g_bridge.pushResync(std::move(answer));
        } else if (resyncActive && nowMs >= resyncDeadlineMs) {
            resyncActive = false;
            g_bridge.pushResync({});
            vh::log("Game sync: resync given up, the game did not answer in a minute (no save running?)");
        }

        // 4. Ask the game which collectibles are found (once a save is running)
        pedValidTicks = tel.valid ? pedValidTicks + 1 : 0;
        if (hasBoarding && boardingWatch.boarded(tel.inVehicle, pedValidTicks > 120 && !tel.screenFadedOut) &&
            g_bridge.gameSyncEnabled.load(std::memory_order_relaxed)) {
            const vh::Vehicle veh = getVehiclePedIsUsing(ped, FALSE);
            if (veh.valid() && doesEntityExist(veh)) {
                const vh::Vector3 at = getEntityCoords(veh, FALSE);
                if (std::isfinite(at.x) && std::isfinite(at.y)) g_bridge.pushBoarded({getEntityModel(veh), at.x, at.y, at.z});
            }
        }
        if (hasBoxWatch && tel.valid && boxWatch.due(nowMs)) {
            lmap::StatProbeEntry entry;
            entry.base = lmap::kLockboxesRobbedStat;
            int valid = 0, ok = 0;
            const int count = readProbeStat(entry, joaat("story000"), valid, ok);
            const bool playing = pedValidTicks > 120 && !tel.screenFadedOut && g_bridge.gameSyncEnabled.load(std::memory_order_relaxed);
            if (boxWatch.opened(valid && ok ? count : -1, playing)) {
                lmap::ObjectPoolMatch box{};
                if (lmap::findNearestObjectInPoolByModel64(g_bridge.gameBase, g_bridge.gameVersion, static_cast<float>(tel.wx),
                                                           static_cast<float>(tel.wy), static_cast<float>(tel.wz), lmap::kBoxReachM,
                                                           lmap::kYellowBoxModel64, box)) {
                    g_bridge.pushOpened({lmap::kYellowBoxModel64, box.wx, box.wy, box.wz, true});
                } else {  // a phone box, or a bank's deposit box
                    vh::log("Yellow boxes: the game counts one more (%d), no box known here (%.1f, %.1f, %.1f)", count, tel.wx, tel.wy, tel.wz);
                }
            }
        }
        if (hasOpenedList && pedValidTicks > 120 && !tel.screenFadedOut && g_bridge.gameSyncEnabled.load(std::memory_order_relaxed) &&
            openedLooks.due(nowMs)) {
            const bool read = lmap::readOpenedList(reinterpret_cast<uintptr_t>(g_bridge.gameBase) + lmap::kRvaOpenedList,
                                                   lmap::copyGameMemory, openedThings);
            if (!openedListLogged) {
                openedListLogged = true;
                if (read) vh::log("Yellow boxes: the game's list of what was opened has %zu things", openedThings.size());
                else vh::log("Yellow boxes: the game's list of what was opened cannot be read");
            }
            if (!read) openedLooks.restart();
            else for (const auto& thing : openedLooks.look(openedThings)) g_bridge.pushOpened(thing);
        }
        if (!g_bridge.surveysOn.load(std::memory_order_relaxed) || !scanBaselineDone || counters.empty()) {
            pickupWatch.reset();
            openPickups.clear();
            pickupCategories.clear();
        } else if (tel.valid) {
            if (pickupCategories.empty()) {
                for (uint32_t c : scanCategory) {
                    if (c != 0 && std::find(pickupCategories.begin(), pickupCategories.end(), c) == pickupCategories.end()) pickupCategories.push_back(c);
                }
            }
            for (uint32_t category : pickupCategories) {
                int rose = pickupWatch.update(category, vh::invoke<int>(ID_COLLECTABLE_CATEGORY_GET_NUM_FOUND,
                                                                              static_cast<uint64_t>(category), static_cast<uint64_t>(0)));
                if (tel.screenFadedOut) rose = 0;  // a save may be coming in: nothing is picked up behind a black screen
                for (int n = 0; n < rose; ++n) {
                    const lmap::Pickup p{++pickupSerial, category, 0, tel, nowMs};
                    g_bridge.pushPickup(p);
                    openPickups.add(p);
                    pickupCursor = 0;
                }
            }
            // Which object it was: those of its category first, without waiting for the pass
            for (int budget = 32; budget > 0 && !openPickups.empty() && pickupCursor < scanHashes.size(); ++pickupCursor) {
                if (scanReported[pickupCursor] || !openPickups.wants(scanCategory[pickupCursor])) continue;
                --budget;
                if (vh::invoke<int>(ID_COLLECTABLE_GET_NUM_FOUND, scanHashes[pickupCursor]) > 0) reportFound(pickupCursor, tel);
            }
            if (pickupCursor >= scanHashes.size()) pickupCursor = 0;  // the id may follow its counter
            openPickups.expire(nowMs);
        }
        if (!scanHashes.empty() && pedValidTicks > 120 && nowMs >= scanResumeMs &&
            g_bridge.gameSyncEnabled.load(std::memory_order_relaxed)) {
            for (int n = 0; n < 12 && scanCursor < scanHashes.size(); ++n, ++scanCursor) {
                if (!counters.empty() && !scanBaselineDone) {
                    scanCategory[scanCursor] = vh::invoke<uint32_t>(ID_COLLECTABLE_GET_CATEGORY, scanHashes[scanCursor]);
                }
                if (scanReported[scanCursor]) continue;
                if (vh::invoke<int>(ID_COLLECTABLE_GET_NUM_FOUND, scanHashes[scanCursor]) > 0) reportFound(scanCursor, tel);
            }
            if (scanCursor >= scanHashes.size()) {
                settleFinds(scanFinds, true);
                for (auto& counter : counters) {
                    int known = 0;
                    bool everyIdFound = true;
                    for (size_t i = 0; i < scanHashes.size(); ++i) {
                        if (scanCategory[i] != counter.category) continue;
                        if (scanReported[i]) ++known;
                        else everyIdFound = false;
                    }
                    const int found = vh::invoke<int>(ID_COLLECTABLE_CATEGORY_GET_NUM_FOUND,
                                                      static_cast<uint64_t>(counter.category), static_cast<uint64_t>(0));
                    const int unexplained = found - known;
                    // The whole category found (and any sibling category of a multi-category pool like meteorite)
                    if (!counter.completeSent && hasCategoryTotal && counter.poolSize > 0) {
                        const int total = vh::invoke<int>(ID_COLLECTABLE_CATEGORY_GET_NUM_COLLECTABLES,
                                                          static_cast<uint64_t>(counter.category), static_cast<uint64_t>(0));
                        bool otherCategoriesDone = true;
                        for (size_t idx : counter.poolScanIndices) {
                            if (scanCategory[idx] != 0 && scanCategory[idx] != counter.category && !scanReported[idx]) {
                                otherCategoriesDone = false;
                                break;
                            }
                        }
                        // The game counts a thing found twice as two finds: its known ids must all be found as well
                        if (total > 0 && found >= total && everyIdFound && otherCategoriesDone) {
                            counter.completeSent = true;
                            pushFoundOnce(counter.category);
                            vh::log("Game sync: category %08X (%s) complete (%d/%d), its %d markers ticked",
                                    counter.category, counter.pool.c_str(), found, total, counter.poolSize);
                        }
                    }
                    if (!scanBaselineDone) {
                        counter.unexplained = unexplained;
                        vh::log("Game sync: category %08X (%s): %d found, %d by known ids",
                                counter.category, counter.pool.c_str(), found, known);
                    } else if (unexplained > counter.unexplained + static_cast<int>(lmap::PassFinds::kMostAtOnce)) {
                        vh::log("Game sync: category %08X (%s): %d finds at once, taken as made before (another save)",
                                counter.category, counter.pool.c_str(), unexplained - counter.unexplained);
                        counter.unexplained = unexplained;
                        counter.pending = false;
                    } else if (unexplained > counter.unexplained && tel.valid) {
                        // Confirmed over two passes: a known id that flips a little after the
                        // counter must not be taken for an unknown find
                        if (!counter.pending) {
                            counter.pending = true;
                            counter.pendingWx = tel.wx;
                            counter.pendingWy = tel.wy;
                        } else {
                            for (int n = counter.unexplained; n < unexplained; ++n) {
                                g_bridge.pushFoundAt(counter.category, counter.pendingWx, counter.pendingWy);
                            }
                            vh::log("Game sync: category %08X (%s): %d find(s) without a known id",
                                    counter.category, counter.pool.c_str(), unexplained - counter.unexplained);
                            counter.unexplained = unexplained;
                            counter.pending = false;
                        }
                    } else {
                        counter.pending = false;
                        if (unexplained < counter.unexplained) counter.unexplained = unexplained;
                    }
                }
                scanCursor = 0;
                scanBaselineDone = true;
                scanResumeMs = nowMs + 3000;  // short pause: a pickup must be seen while the player is still there
                resyncScanDone = true;
            }
        }

        // 4b. Gang locations cleared, weapon kits / gym memberships owned, discovery bit-7 tasks, and exhausted encounter families
        if ((!opHashes.empty() || !kitHashes.empty() || !discItems.empty() || !famItems.empty()) &&
            scanBaselineDone && pedValidTicks > 120 &&
            nowMs >= extraResumeMs && g_bridge.gameSyncEnabled.load(std::memory_order_relaxed)) {
            if (opCursor == 0 && kitCursor == 0 && discCursor == 0) {
                // Inventories to look into, refreshed at the start of every pass (both Lucia 0xC0000002 and Jason 0xC0000003)
                inventoryCount = 0;
                if (!kitHashes.empty() && ped.valid()) {
                    const uint64_t pedRaw = vh::invoke<uint64_t>(ID_INVENTORY_GET_ID_FROM_PED, ped);
                    std::vector<uint64_t> extraRaws;
                    if (hasCharacterInventory) {
                        for (uint32_t slot : lmap::kVirtualCharacterInventorySlots) {
                            extraRaws.push_back(vh::invoke<uint64_t>(ID_INVENTORY_GET_CHARACTER_ID, static_cast<uint64_t>(slot)));
                        }
                    }
                    if (hasVehicleInventory && tel.inVehicle) {
                        const vh::Vehicle veh = getVehiclePedIsUsing(ped, FALSE);
                        if (veh.valid() && doesEntityExist(veh)) {
                            extraRaws.push_back(vh::invoke<uint64_t>(ID_INVENTORY_GET_ID_FROM_VEHICLE, veh));
                        }
                    }
                    const auto discovered = lmap::collectInventoryIds(
                        pedRaw, extraRaws, hasInventoryValid, [](uint32_t id) {
                            return vh::invoke<int>(ID_INVENTORY_GET_INVENTORY_IS_VALID, static_cast<uint64_t>(id)) != 0;
                        });
                    for (uint32_t id : discovered) {
                        if (inventoryCount < static_cast<int>(std::size(inventoryIds))) inventoryIds[inventoryCount++] = id;
                    }
                    if (!inventoryLogged || pedRaw != lastPedInventoryRaw) {
                        inventoryLogged = true;
                        lastPedInventoryRaw = pedRaw;
                        vh::log("Game sync: inventory ids: ped=0x%llX lucia=0x%08X jason=0x%08X (%d usable)",
                                static_cast<unsigned long long>(pedRaw), lmap::kLuciaInventoryId, lmap::kJasonInventoryId,
                                inventoryCount);
                    }
                }
            }
            int budget = 8;
            for (; budget > 0 && opCursor < opHashes.size(); --budget, ++opCursor) {
                if (opReported[opCursor]) continue;
                alignas(16) uint64_t statId[4] = {kStatGangLocationCleared, opHashes[opCursor], 0, 0};
                alignas(16) uint64_t value = 0;
                opAnswered[opCursor] = vh::invoke<int>(ID_STAT_ID_IS_VALID, reinterpret_cast<uint64_t>(statId)) != 0 &&
                                       vh::invoke<int>(ID_STAT_ID_GET_BOOL, reinterpret_cast<uint64_t>(statId),
                                                       reinterpret_cast<uint64_t>(&value)) != 0;
                if (opAnswered[opCursor] && (value & 0xFFFFFFFFull) != 0) {
                    opReported[opCursor] = true;
                    pushFoundOnce(opHashes[opCursor], extraSummaryLogged);
                }
            }
            for (; budget > 0 && opCursor >= opHashes.size() && kitCursor < kitHashes.size(); --budget, ++kitCursor) {
                if (kitReported[kitCursor]) continue;
                for (int i = 0; i < inventoryCount; ++i) {
                    if (vh::invoke<int>(ID_INVENTORY_GET_ITEM_COUNT, static_cast<uint64_t>(inventoryIds[i]),
                                        static_cast<uint64_t>(kitHashes[kitCursor]), static_cast<uint64_t>(0)) > 0) {
                        kitReported[kitCursor] = true;
                        // the other character's weapons come with a switch: they were theirs already
                        pushFoundOnce(kitHashes[kitCursor], extraSummaryLogged && inventoryCount == kitInventories);
                        break;
                    }
                }
            }
            for (; budget > 0 && opCursor >= opHashes.size() && kitCursor >= kitHashes.size() &&
                   discCursor < discItems.size(); --budget, ++discCursor) {
                if (discReported[discCursor]) continue;
                discAnswered[discCursor] = true;
                if (isContentLocationDone(discItems[discCursor].locHash)) {
                    discReported[discCursor] = true;
                    pushFoundOnce(discItems[discCursor].hash, extraSummaryLogged);
                }
            }
            if (opCursor >= opHashes.size() && kitCursor >= kitHashes.size() && discCursor >= discItems.size()) {
#ifdef LMAP_RESEARCH
                {  // does the game keep when a robbed place is back? cooldowns.txt: each entry as it comes or changes
                    static std::unordered_map<uint64_t, uint32_t> seen;
                    std::vector<lmap::TimedFamilyCooldown> timed;
                    if (lmap::readTimedFamilyCooldowns(g_bridge.gameBase, g_bridge.gameVersion, timed)) {
                        std::ofstream file(dataDir / "cooldowns.txt", std::ios::app);
                        if (seen.empty()) file << "# start, unix " << std::time(nullptr) << ", entries that expire: " << timed.size() << '\n';
                        for (const auto& e : timed) {
                            const auto [it, added] = seen.try_emplace(e.key, e.expire);
                            if (!added && it->second == e.expire) continue;
                            it->second = e.expire;
                            file << std::dec << std::time(nullptr) << " family " << std::hex << std::uppercase << static_cast<uint32_t>(e.key >> 16)
                                 << " key " << e.key << " rest " << e.rest << std::dec << " expire " << e.expire << '\n';
                        }
                    }
                }
                // and robberies.txt: the state flags of each robbery location, as they change
                if (vh::nativeAvailable(ID_IS_STATE_FLAG_OF_CONTENT_LOCATION_SET)) {
                    static std::unordered_map<uint32_t, uint64_t> flagsSeen;
                    const bool first = flagsSeen.empty();
                    const bool unavailableOk = vh::nativeAvailable(ID_IS_UNAVAILABLE_CONTENT_LOCATION);
                    std::ofstream file(dataDir / "robberies.txt", std::ios::app);
                    if (first) file << "# start, unix " << std::time(nullptr) << '\n';
                    for (const auto& item : robberyPlaces) {
                        uint64_t flags = 0;
                        for (uint32_t bit = 0; bit < 32; ++bit) {
                            if (vh::invoke<bool>(ID_IS_STATE_FLAG_OF_CONTENT_LOCATION_SET, static_cast<uint64_t>(item.hash), static_cast<uint64_t>(bit))) flags |= 1ull << bit;
                        }
                        if (unavailableOk && vh::invoke<bool>(ID_IS_UNAVAILABLE_CONTENT_LOCATION, static_cast<uint64_t>(item.hash))) flags |= 1ull << 32;
                        const auto [it, added] = flagsSeen.try_emplace(item.hash, flags);
                        if (!added && it->second == flags) continue;
                        file << std::time(nullptr) << ' ' << std::hex << std::uppercase << item.hash << ' ' << item.kind << " flags " << flags;
                        if (!added) file << " before " << it->second;
                        file << std::dec << " clock " << vh::invoke<int>(0x3D4E6E6637D30DF7ull) << ':' << vh::invoke<int>(0x47DC2440B1E9DDCEull)
                             << " timer " << vh::invoke<int>(0x582C0998B0981713ull) << '\n';
                        it->second = flags;
                    }
                }
#endif
                if (!famItems.empty()) {
                    const bool famReadable = lmap::readExhaustedFamilyCooldowns(
                        g_bridge.gameBase, g_bridge.gameVersion, exhaustedFamilies);
                    if (famReadable) {
                        for (size_t i = 0; i < famItems.size(); ++i) {
                            if (famReported[i]) continue;
                            if (lmap::matchesFamilyCooldown(exhaustedFamilies, famItems[i].familyHash,
                                                            famItems[i].variation, famItems[i].category)) {
                                famReported[i] = true;
                                pushFoundOnce(famItems[i].hash, extraSummaryLogged);
                            }
                        }
                    }
                }
                size_t ops = 0, kits = 0, discs = 0, fams = 0;
                for (bool b : opReported) ops += b ? 1 : 0;
                for (bool b : kitReported) kits += b ? 1 : 0;
                for (bool b : discReported) discs += b ? 1 : 0;
                for (bool b : famReported) fams += b ? 1 : 0;
                // First pass, then whenever something new shows up (another character's
                // inventory after a switch, a purchase, a location cleared, a stranger/random event finished)
                const size_t currentTotal = ops + kits + discs + fams;
                if (!extraSummaryLogged || currentTotal != extraLastTotal) {
                    extraSummaryLogged = true;
                    extraLastTotal = currentTotal;
                    vh::log("Game sync: %zu/%zu gang locations, %zu/%zu weapon kits (%d inv), %zu/%zu discovery tasks, %zu/%zu exhausted encounters",
                            ops, opHashes.size(), kits, kitHashes.size(), inventoryCount,
                            discs, discItems.size(), fams, famItems.size());
                    // What the game answered, for support: one id per line
                    std::ofstream state(dataDir / "sync_state.txt");
                    for (size_t i = 0; i < opHashes.size(); ++i) {
                        if (opReported[i]) state << "g " << std::hex << std::uppercase << opHashes[i] << '\n';
                    }
                    for (size_t i = 0; i < kitHashes.size(); ++i) {
                        if (kitReported[i]) state << "k " << std::hex << std::uppercase << kitHashes[i] << '\n';
                    }
                    for (size_t i = 0; i < discItems.size(); ++i) {
                        if (discReported[i]) state << "b " << std::hex << std::uppercase << discItems[i].locHash << '\n';
                    }
                    for (size_t i = 0; i < famItems.size(); ++i) {
                        if (famReported[i]) state << "F " << std::hex << std::uppercase << famItems[i].familyHash << '\n';
                    }
                }
                opCursor = kitCursor = discCursor = 0;
                kitInventories = inventoryCount;
                extraResumeMs = nowMs + 10000;
                resyncExtraDone = true;
            }
        }

        // 4b'. Robbery places closed now, a few per tick: the whole list is told after each pass
        if (!g_bridge.gameSyncEnabled.load(std::memory_order_relaxed)) {
            g_bridge.setClosedPlaces({});
        } else if (!places.empty() && scanBaselineDone && pedValidTicks > 120 && nowMs >= placeResumeMs) {
            const int clock = vh::invoke<int>(ID_GET_CLOCK_HOURS) * 60 + vh::invoke<int>(ID_GET_CLOCK_MINUTES);
            const auto flag = [](uint32_t hash, uint32_t bit) {
                return vh::invoke<bool>(ID_IS_STATE_FLAG_OF_CONTENT_LOCATION_SET, static_cast<uint64_t>(hash), static_cast<uint64_t>(bit));
            };
            for (int n = 0; n < 12 && placeCursor < places.size(); ++n, ++placeCursor) {
                RobbedPlace& place = places[placeCursor];
                alignas(16) uint64_t statId[4];
                alignas(16) uint64_t count = 0;
                lmap::makeStatId(place.stat.base, place.stat.qualifier, place.stat.owner, statId);
                if (vh::invoke<int>(ID_STAT_ID_GET_INT, reinterpret_cast<uint64_t>(statId), reinterpret_cast<uint64_t>(&count)) == 0) count = 0;
                const auto change = place.watch.look(flag(place.hash, kContentLocationFlagClosedBit), flag(place.hash, kContentLocationFlagRobbedBit),
                                                     static_cast<uint32_t>(count & 0xFFFFFFFFull), clock);
                if (change != lmap::PlaceWatch::Change::None) {
                    vh::log("Places: %08X %s at %02d:%02d, robbed %u time(s)", place.hash,
                            change == lmap::PlaceWatch::Change::Closed ? "closed" : "open again", clock / 60, clock % 60,
                            static_cast<unsigned>(count & 0xFFFFFFFFull));
                }
            }
            if (placeCursor >= places.size()) {
                placeCursor = 0;
                placeResumeMs = nowMs + 3000;
                std::vector<lmap::ClosedPlace> closed;
                for (const auto& place : places) {
                    if (place.watch.closed()) closed.push_back({place.hash, place.watch.reopenMinute()});
                }
                g_bridge.setClosedPlaces(closed);
            }
        }

        // 4c. Stunts and meditation spots (game stats)
        if (tel.valid && nowMs >= pathNextMs) {
            pathNextMs = nowMs + 1000;
            recentPath.emplace_back(tel.wx, tel.wy);
            if (recentPath.size() > 120) recentPath.erase(recentPath.begin());
        }
        if (!statItems.empty() && scanBaselineDone && pedValidTicks > 120 && nowMs >= statResumeMs &&
            g_bridge.gameSyncEnabled.load(std::memory_order_relaxed)) {
            for (int n = 0; n < 24 && statCursor < statItems.size(); ++n, ++statCursor) {
                StatItem& item = statItems[statCursor];
                if (item.reported) continue;
                alignas(16) uint64_t statId[4];
                alignas(16) uint64_t value = 0;
                lmap::makeStatId(item.stat.base, item.stat.qualifier, item.stat.owner, statId);
                const bool answered = vh::invoke<int>(item.stat.isBool ? ID_STAT_ID_GET_BOOL : ID_STAT_ID_GET_INT,
                                                      reinterpret_cast<uint64_t>(statId),
                                                      reinterpret_cast<uint64_t>(&value)) != 0;
                item.answered = answered;
                if (lmap::isCounterKind(item.kind)) {  // never settled: every rise is a find, where the player was just before
                    uint32_t count = static_cast<uint32_t>(value & 0xFFFFFFFFull);
                    bool counted = answered;
                    if (counted && item.stat.lessQualifier != 0) {  // read in the same tick: the two always fit together
                        alignas(16) uint64_t lessValue = 0;
                        lmap::makeStatId(item.stat.base, item.stat.lessQualifier, item.stat.owner, statId);
                        counted = vh::invoke<int>(ID_STAT_ID_GET_INT, reinterpret_cast<uint64_t>(statId),
                                                  reinterpret_cast<uint64_t>(&lessValue)) != 0 &&
                                  lmap::counterDifference(count, static_cast<uint32_t>(lessValue & 0xFFFFFFFFull), count);
                        if (counted && count != item.counterLogged) {
                            const uint32_t before = item.counterLogged;
                            item.counterLogged = count;
                            if (!statBaselineDone || before == 0xFFFFFFFFu) {
                                vh::log("Game sync: %u standout vehicles in the game's compendium (at load: those are not placed)", count);
                            } else if (count > before && count - before <= lmap::counterMostAtOnce(item.kind)) {
                                vh::log("Game sync: %u standout vehicles in the game's compendium (%u more: looking for %s around the player)",
                                        count, count - before, count - before == 1 ? "it" : "them");
                            } else {
                                vh::log("Game sync: %u standout vehicles in the game's compendium (it was %u: taken for another save, nothing ticked)",
                                        count, before);
                            }
                        }
                    }
                    const uint32_t rose = counted ? item.counter.rise(count, lmap::counterMostAtOnce(item.kind)) : 0;
                    if (rose > 0 && tel.valid) {
                        const size_t keep = std::min<size_t>(recentPath.size(), lmap::counterTrailSeconds(item.kind, rose));
                        const std::vector<std::pair<double, double>> lastPoints = [&] {
                            std::vector<std::pair<double, double>> points(recentPath.end() - keep, recentPath.end());
                            points.emplace_back(tel.wx, tel.wy);
                            return points;
                        }();
                        // One find per vehicle: each takes the nearest marker still unticked
                        for (uint32_t find = 0; find < rose; ++find) g_bridge.pushFoundAt(item.hash, tel.wx, tel.wy, lastPoints);
                    }
                    continue;
                }
                if (!answered || !item.stat.done(static_cast<uint32_t>(value & 0xFFFFFFFFull))) continue;
                item.reported = true;
                if (!lmap::isPoolKind(item.kind) || !statBaselineDone || !tel.valid) {
                    pushFoundOnce(item.hash, statBaselineDone);
                } else {
                    statFinds.add({item.hash, tel.wx, tel.wy, recentPath});
                }
            }
            if (statCursor >= statItems.size()) {
                settleFinds(statFinds, true);
                size_t stunts = 0, baseJumps = 0, spots = 0, robbed = 0, drones = 0, challenges = 0, courses = 0, circuits = 0, extras = 0;
                for (const auto& item : statItems) {
                    if (!item.reported) continue;
                    stunts += item.kind == 't' ? 1 : 0;
                    baseJumps += item.kind == 'j' ? 1 : 0;
                    spots += item.kind == 'm' ? 1 : 0;
                    robbed += (item.kind == 'r' || item.kind == 'q') ? 1 : 0;
                    drones += item.kind == 'd' ? 1 : 0;
                    challenges += item.kind == 'h' ? 1 : 0;
                    courses += item.kind == 'a' ? 1 : 0;
                    circuits += item.kind == 'v' ? 1 : 0;
                    extras += (item.kind == 'o' || item.kind == 'f' || item.kind == 'l' || item.kind == 'e' || item.kind == 'M') ? 1 : 0;
                }
                const size_t total = stunts + baseJumps + spots + robbed + drones + challenges + courses + circuits + extras;
                if (total != statLastLogged) {
                    statLastLogged = total;
                    vh::log("Game sync: %zu stunts, %zu base jumps, %zu meditation spots, %zu robbery locations done (game stats)",
                            stunts, baseJumps, spots, robbed);
                    vh::log("Game sync: %zu drone routes flown, %zu race challenges and %zu shooting range courses with a medal, %zu race circuits won",
                            drones, challenges, courses, circuits);
                }
                statCursor = 0;
                statBaselineDone = true;
                statResumeMs = nowMs + 3000;  // a stunt must be seen while the player is still near
                resyncStatDone = true;
            }
        }

        // 5. Optional research probe (see probe_names.txt above)
        if (probeCursor < probeNames.size() && pedValidTicks > 240) {
            for (int n = 0; n < 40 && probeCursor < probeNames.size(); ++n, ++probeCursor) {
                // A line is a name, or a raw id written 0x1234ABCD
                const std::string& name = probeNames[probeCursor];
                const uint64_t id = name.rfind("0x", 0) == 0 ? std::strtoul(name.c_str(), nullptr, 16) : joaat(name);
                const int found = vh::invoke<int>(ID_COLLECTABLE_GET_NUM_FOUND, id);
                int turnedIn = -1;
                uint32_t category = 0, subcategory = 0;
                int catFound = -1, catTotal = -1;
                if (probeExtra) {
                    turnedIn = vh::invoke<int>(ID_COLLECTABLE_GET_NUM_TURNED_IN, id);
                    category = vh::invoke<uint32_t>(ID_COLLECTABLE_GET_CATEGORY, id);
                    subcategory = vh::invoke<uint32_t>(ID_COLLECTABLE_GET_SUBCATEGORY, id);
                    catFound = vh::invoke<int>(ID_COLLECTABLE_CATEGORY_GET_NUM_FOUND, static_cast<uint64_t>(category), static_cast<uint64_t>(subcategory));
                    catTotal = vh::invoke<int>(ID_COLLECTABLE_CATEGORY_GET_NUM_COLLECTABLES, static_cast<uint64_t>(category), static_cast<uint64_t>(subcategory));
                }
                char line[160];
                std::snprintf(line, sizeof(line), "%d turned_in=%d category=%08X sub=%08X category_found=%d/%d",
                              found, turnedIn, category, subcategory, catFound, catTotal);
                probeValues.push_back(line);
            }
            if (probeCursor >= probeNames.size()) {
                size_t found = 0;
                std::ofstream out(dataDir / "probe_results.txt");
                for (size_t i = 0; i < probeNames.size(); ++i) {
                    if (probeValues[i].rfind("0 ", 0) != 0) ++found;
                    out << probeValues[i] << ' ' << probeNames[i] << '\n';
                }
                vh::log("Game probe: done, %zu of %zu names answered non-zero (probe_results.txt)",
                        found, probeNames.size());
            }
        }

        // 4d. The 100% checklist
        if (progressOk && pedValidTicks > 120 && nowMs >= progressResumeMs) {
            const auto& lines = lmap::progressLines();
            for (int n = 0; n < 6 && progressCursor <= lines.size(); ++n, ++progressCursor) {
                const bool whole = progressCursor == lines.size();
                alignas(16) uint64_t statId[4];
                alignas(16) uint64_t value[2] = {0, 0};
                lmap::makeStatId(lmap::kStatTotalProgress, whole ? 0u : lines[progressCursor].qualifier, joaat("story000"), statId);
                const bool answered = vh::invoke<int>(ID_STAT_ID_GET_FLOAT, reinterpret_cast<uint64_t>(statId),
                                                      reinterpret_cast<uint64_t>(value)) != 0;
                const float share = lmap::checkedShare(answered, std::bit_cast<float>(static_cast<uint32_t>(value[0] & 0xFFFFFFFFull)));
                (whole ? progressRead.total : progressRead.share[progressCursor]) = share;
            }
            if (progressCursor > lines.size()) {
                progressCursor = 0;
                progressResumeMs = nowMs + 10000;
                g_bridge.setGameProgress(progressRead);
                if (saveWatch.completion(progressRead.total) == lmap::SaveWatch::Sign::Progress) restartSync(false);
                if (progressRead.total != progressLogged) {
                    progressLogged = progressRead.total;
                    size_t known = 0;
                    for (float s : progressRead.share) known += s >= 0.0f ? 1 : 0;
                    vh::log("100%% checklist: %.2f%% done, %zu of %zu lines answered", progressRead.total, known, lines.size());
                }
            }
        }

        // 4e. The game's own statistics
        if (gameStatsOk && pedValidTicks > 120 && !tel.screenFadedOut && nowMs >= gameStatsResumeMs) {
            const auto& lines = lmap::statLines();
            for (int n = 0; n < 6 && gameStatsCursor < lines.size(); ++n, ++gameStatsCursor) {
                const auto& line = lines[gameStatsCursor];
                alignas(16) uint64_t statId[4];
                alignas(16) uint64_t value[2] = {0, 0};
                lmap::makeStatId(joaat(line.base), line.qualifier[0] ? joaat(line.qualifier) : 0u, joaat("story000"), statId);
                const auto ask = [&](bool asFloat) {
                    value[0] = 0;
                    return vh::invoke<int>(asFloat ? ID_STAT_ID_GET_FLOAT : ID_STAT_ID_GET_INT, reinterpret_cast<uint64_t>(statId),
                                           reinterpret_cast<uint64_t>(value)) != 0;
                };
                bool asFloat = lmap::readAsFloat(line.kind);
                bool answered = ask(asFloat);
                // Past 2^31 (596 hours of play) the whole number turns negative: the decimal one still holds
                if (!asFloat && answered && static_cast<int32_t>(value[0] & 0xFFFFFFFFull) < 0) answered = ask(asFloat = true);
                const uint32_t bits = static_cast<uint32_t>(value[0] & 0xFFFFFFFFull);
                gameStatsRead.set(line.id, lmap::checkedStat(answered, asFloat ? static_cast<double>(std::bit_cast<float>(bits))
                                                                              : static_cast<double>(static_cast<int32_t>(bits))));
            }
            if (gameStatsCursor >= lines.size()) {
                gameStatsCursor = 0;
                gameStatsResumeMs = nowMs + 10000;
                // Of the same save still? The game's completion, asked now, tells it: else these figures start a new one
                alignas(16) uint64_t statId[4];
                alignas(16) uint64_t value[2] = {0, 0};
                lmap::makeStatId(lmap::kStatTotalProgress, 0u, joaat("story000"), statId);
                const bool answered = vh::invoke<int>(ID_STAT_ID_GET_FLOAT, reinterpret_cast<uint64_t>(statId), reinterpret_cast<uint64_t>(value)) != 0;
                const float total = lmap::checkedShare(answered, std::bit_cast<float>(static_cast<uint32_t>(value[0] & 0xFFFFFFFFull)));
                if (saveWatch.completion(total) == lmap::SaveWatch::Sign::Progress) restartSync(false);
                g_bridge.setGameStats(gameStatsRead, saveSerial);
                if (!gameStatsLogged) {
                    gameStatsLogged = true;
                    size_t known = 0;
                    for (double v : gameStatsRead.value) known += v >= 0.0 ? 1 : 0;
                    vh::log("Statistics: %zu of %zu answered by the game", known, lines.size());
                }
            }
        }

#ifdef LMAP_RESEARCH
        // 5a. Research for the statistics page: the lines "<label> <base 0xHEX> <qualifier 0xHEX>" of data/fun_stats.txt,
        // read as an int and as a float for four owners. fun_stats_log.txt: all at the start, then each change. Read only.
        if (statNativesOk && progressOk && pedValidTicks > 240 && !tel.screenFadedOut) {
            struct FunStat { std::string label; uint32_t base = 0, qualifier = 0; };
            struct FunValue { int ok = -1; uint32_t bits = 0; };
            static std::vector<FunStat> stats;
            static std::vector<FunValue> values;
            static size_t cursor = 0;
            static bool loaded = false, baseline = true;
            static uint64_t resumeMs = 0;
            static std::string text;
            if (!loaded) {
                loaded = true;
                std::ifstream list(dataDir / "data" / "fun_stats.txt");
                for (std::string line; std::getline(list, line);) {
                    std::istringstream in(line);
                    FunStat f;
                    if (line.empty() || line[0] == '#' || !(in >> f.label >> std::hex >> f.base >> f.qualifier)) continue;
                    stats.push_back(f);
                }
                values.resize(stats.size() * 8);
                vh::log("Fun stats: %zu statistics to watch (fun_stats_log.txt)", stats.size());
            }
            static const char* const ownerNames[4] = {"story000", "none", "charjason", "charlucia"};
            static const uint32_t owners[4] = {joaat("story000"), 0u, joaat("charjason"), joaat("charlucia")};
            if (!stats.empty() && nowMs >= resumeMs) {
                for (int n = 0; n < 24 && cursor < values.size(); ++n, ++cursor) {
                    const FunStat& f = stats[cursor / 8];
                    const size_t owner = (cursor / 2) % 4;
                    const bool asFloat = cursor % 2 != 0;
                    alignas(16) uint64_t statId[4];
                    alignas(16) uint64_t value[2] = {0, 0};
                    lmap::makeStatId(f.base, f.qualifier, owners[owner], statId);
                    const int ok = vh::invoke<int>(asFloat ? ID_STAT_ID_GET_FLOAT : ID_STAT_ID_GET_INT, reinterpret_cast<uint64_t>(statId),
                                                   reinterpret_cast<uint64_t>(value)) != 0 ? 1 : 0;
                    const uint32_t bits = static_cast<uint32_t>(value[0] & 0xFFFFFFFFull);
                    FunValue& before = values[cursor];
                    if (before.ok == ok && before.bits == bits) continue;
                    const auto show = [&](uint32_t b) {
                        return asFloat ? std::to_string(std::bit_cast<float>(b)) : std::to_string(static_cast<int32_t>(b));
                    };
                    // the start: only what the game answers, a zero included
                    if (!baseline || ok) {
                        text += std::to_string(std::time(nullptr)) + (baseline ? " start " : " change ") + f.label + ' ' + ownerNames[owner] +
                                (asFloat ? " float " : " int ") + (ok ? show(bits) : "no answer");
                        if (!baseline) text += " before " + (before.ok == 1 ? show(before.bits) : std::string("no answer"));
                        text += '\n';
                    }
                    before = {ok, bits};
                }
                if (cursor >= values.size()) {
                    cursor = 0;
                    resumeMs = nowMs + 3000;
                    if (!text.empty()) {
                        std::ofstream(dataDir / "fun_stats_log.txt", std::ios::app) << text;
                        text.clear();
                    }
                    if (baseline) vh::log("Fun stats: first reading done");
                    baseline = false;
                }
            }
        }
#endif

        // 5b. Research: statistics of data/stat_probe.txt
        if (statProbeCursor < statProbes.size() && scanBaselineDone && pedValidTicks > 240) {
            if (!statNativesOk) {
                vh::log("Stat probe: statistics natives not available, nothing read");
                statProbeCursor = statProbes.size();
            }
            const uint32_t story000 = joaat("story000");
            for (int n = 0; n < 24 && statProbeCursor < statProbes.size(); ++n, ++statProbeCursor) {
                const auto& e = statProbes[statProbeCursor];
                std::string line = e.label;
                for (int o = e.hasOwner ? 1 : 0; o < 2; ++o) {
                    const uint32_t owner = e.hasOwner ? e.owner : (o == 0 ? 0u : story000);
                    // The game reads 32-bit fields {base, qualifier, owner}: probe 2 showed the owner in the second
                    // 64-bit slot (story000 counters answer) and a qualifier in the third ignored. For the gang
                    // locations the location is the owner (Save Garage gangs.py), which is why {base, location} works.
                    int valid = 0, ok = 0;
                    const int value = readProbeStat(e, owner, valid, ok);
                    char part[96];
                    std::snprintf(part, sizeof(part), " | owner %s: valid=%d ok=%d value=%d",
                                  e.hasOwner ? "given" : (o == 0 ? "0" : "story000"), valid, ok, value);
                    line += part;
                }
                statProbeResults.push_back(line);
            }
            if (statProbeCursor >= statProbes.size() && !statProbeResults.empty()) {
                std::ofstream out(dataDir / "stat_probe_results.txt");
                // Per family and owner: how many answered (ok) and how many are non-zero
                struct Sum { int lines = 0; int ok[2] = {0, 0}; int set[2] = {0, 0}; };
                std::vector<std::pair<std::string, Sum>> sums;
                for (size_t i = 0; i < statProbeResults.size(); ++i) {
                    out << statProbeResults[i] << '\n';
                    if (statProbes[i].label.rfind("count.", 0) == 0) vh::log("Stat probe: %s", statProbeResults[i].c_str());
                    const std::string group = lmap::statProbeGroup(statProbes[i].label);
                    auto it = std::find_if(sums.begin(), sums.end(), [&](const auto& s) { return s.first == group; });
                    if (it == sums.end()) { sums.push_back({group, Sum{}}); it = sums.end() - 1; }
                    it->second.lines++;
                    for (int o = 0; o < 2; ++o) {
                        const std::string tag = o == 0 ? "owner 0: " : statProbes[i].hasOwner ? "owner given: " : "owner story000: ";
                        const size_t at = statProbeResults[i].find(tag);
                        if (at == std::string::npos) continue;
                        int valid = 0, ok = 0, value = 0;
                        std::sscanf(statProbeResults[i].c_str() + at + tag.size(), "valid=%d ok=%d value=%d", &valid, &ok, &value);
                        it->second.ok[o] += ok;
                        it->second.set[o] += (ok && value != 0) ? 1 : 0;
                    }
                }
                for (const auto& [group, sum] : sums) {
                    vh::log("Stat probe: %s: %d line(s); owner 0: %d answered, %d non-zero; owner story000 or given: %d answered, %d non-zero",
                            group.c_str(), sum.lines, sum.ok[0], sum.set[0], sum.ok[1], sum.set[1]);
                }
                vh::log("Stat probe: done (stat_probe_results.txt)");
            }
        }
        if (!statProbeResults.empty() && statProbeCursor >= statProbes.size() && tel.valid && nowMs >= watchResumeMs) {
            const uint32_t story000 = joaat("story000");
            for (int n = 0; n < 24 && watchCursor < statProbes.size(); ++watchCursor) {
                const auto& e = statProbes[watchCursor];
                if (!lmap::StatWatch::watched(e.label)) continue;
                ++n;
                int valid = 0, ok = 0, before = 0;
                const int value = readProbeStat(e, e.hasOwner ? e.owner : story000, valid, ok);
                if (ok && statWatch.changed(watchCursor, value, before)) {
                    watchChanges.push_back(e.label + " " + std::to_string(before) + " -> " + std::to_string(value));
                }
            }
            if (watchCursor >= statProbes.size()) {
                watchCursor = 0;
                watchResumeMs = nowMs + 6667;
                watchPath.emplace_back(tel.wx, tel.wy);
                if (watchPath.size() > 240) watchPath.erase(watchPath.begin());
                if (!watchStarted || !watchChanges.empty()) {
                    // Added to from one session to the next: started again once it is past 1 MB
                    std::error_code sizeError;
                    const auto watchFile = dataDir / "stat_watch.txt";
                    const bool tooLong = !watchStarted && std::filesystem::file_size(watchFile, sizeError) > 1024 * 1024 && !sizeError;
                    std::ofstream out(watchFile, tooLong ? std::ios::trunc : std::ios::app);
                    SYSTEMTIME now{};
                    GetLocalTime(&now);
                    char head[96];
                    std::snprintf(head, sizeof(head), "[%02u/%02u %02u:%02u:%02u] (%.0f, %.0f) ", now.wDay, now.wMonth,
                                  now.wHour, now.wMinute, now.wSecond, tel.wx, tel.wy);
                    if (!watchStarted) {
                        out << head << "watching the activities\n";
                        vh::log("Stat watch: watching the activities (stat_watch.txt)");
                    }
                    for (const auto& change : watchChanges) {
                        out << head << change << '\n';
                        vh::log("Stat watch: %s", change.c_str());
                    }
                    if (!watchChanges.empty()) {
                        out << "  path";
                        for (const auto& [x, y] : watchPath) out << ' ' << std::llround(x) << ',' << std::llround(y);
                        out << '\n';
                    }
                    watchStarted = true;
                    watchChanges.clear();
                }
            }
        }

        // 5c. Path-3 Safe Runtime 3D Auto-Correction (proximity-gated, rate-limited, script fiber only)
        if (path3Natives.anyAvailable()) {
            if (g_bridge.syncRefineState(refineTargetsSeenVer, refineTargetsBuf,
                                         refineExcludedSeenVer, refineExcludedSet)) {
                runtimeRefiner.setTargets(std::move(refineTargetsBuf));
                refineTargetsBuf.clear();
            }
            if (runtimeRefiner.due(nowMs) && tel.valid && !tel.screenFadedOut && pedValidTicks > 150 &&
                g_bridge.gameSyncEnabled.load(std::memory_order_relaxed)) {
                for (uint32_t h : told) refineExcludedSet.insert(h);
                refineBatchOut.clear();
                runtimeRefiner.tick(nowMs, tel.wx, tel.wy, tel.wz, path3Natives, refineExcludedSet, refineBatchOut);
                if (!refineBatchOut.empty()) {
                    g_bridge.pushRefinedCoords(refineBatchOut);
                }
            }
        }

        // 6. Minimap blips
        if constexpr (lmap::kViseMayComeLater) lookForVise();
        auto liveGuard = tryLockLiveBlipsForGameplay(g_bridge);
        if (!liveGuard) {
            vh::wait(0);
            continue;
        }
        const uint32_t defaultStyle = joaat(g_overlay.config().minimapBlipStyle);

        // 6a. Research catalog
        if (hasBlips && !catalogNames.empty() && !catalogShown && pedValidTicks > 240 && tel.valid && !tel.screenFadedOut) {
            catalogShown = true;
            catalogActive = true;
            catalogEndMs = GetTickCount64() + 300000;
            g_blips.retireAll();
            const float z = static_cast<float>(tel.wz);
            for (size_t i = 0; i < catalogNames.size() && i < 48; ++i) {
                const int ring = static_cast<int>(i / 12);
                const int clock = static_cast<int>(i % 12);
                const double radius = 40.0 * (ring + 1);
                const double angle = clock * 3.14159265358979 / 6.0;  // clockwise from north (+y)
                const vh::Vector3 pos{static_cast<float>(tel.wx + radius * std::sin(angle)),
                                      static_cast<float>(tel.wy + radius * std::cos(angle)), z, 0.0f};
                // A line: <name> [sprite flag 0|1, default 1] [label key 0x...]
                std::istringstream fields(catalogNames[i]);
                std::string name, flagText, labelText;
                fields >> name >> flagText >> labelText;
                const uint64_t spriteFlag = flagText == "0" ? 0u : 1u;
                const uint32_t label = labelText.rfind("0x", 0) == 0
                    ? static_cast<uint32_t>(std::strtoul(labelText.c_str(), nullptr, 16)) : 0u;
                const bool isStyle = name.rfind("blip_style_", 0) == 0;
                const int handle = vh::invoke<int>(ID_BLIP_ADD_FOR_COORDS,
                                                   static_cast<uint64_t>(isStyle ? joaat(name) : defaultStyle), pos);
                const bool exists = handle != 0;
                if (exists && !isStyle && hasBlipSprite) {
                    vh::invoke<void>(ID_SET_BLIP_SPRITE, static_cast<uint64_t>(static_cast<uint32_t>(handle)),
                                     static_cast<uint64_t>(joaat(name)), spriteFlag);
                }
                if (exists && label != 0 && hasBlipLabel) {
                    vh::invoke<void>(ID_SET_BLIP_LABEL_KEY, static_cast<uint64_t>(static_cast<uint32_t>(handle)),
                                     static_cast<uint64_t>(label));
                }
                // Track removal without publishing a diagnostic blip as a collectible.
                if (exists) g_blips.track(i, 0, pos, handle, 0, 0, {}, 0, {}, true);
                vh::log("Minimap catalog: ring %d (%.0f m), %d o'clock: %s flag=%llu label=%08X -> handle=%d exists=%d",
                        ring + 1, radius, clock == 0 ? 12 : clock, name.c_str(),
                        static_cast<unsigned long long>(spriteFlag), label, handle, exists ? 1 : 0);
            }
        }
        if (catalogActive && GetTickCount64() >= catalogEndMs) {
            g_blips.retireAll();
            catalogActive = false;
            blipSeenVersion = ~0ull;  // redraw the usual blips at once
            vh::log("Minimap catalog: cleanup requested");
        }

        // 6b. Usual blips
        // One handle per filtered marker. Run all native calls on script
        // ticks and finish in small batches rather than stalling a frame.
        using Pool = lmap::WorldBlipPool;
        const bool canUpdate = hasBlips && tel.valid && !tel.screenFadedOut;
        // Leave slots free for the optional catalog from startup until its rings expire.
        const bool canPublish = canUpdate && pedValidTicks > 120 &&
                                (catalogNames.empty() || (catalogShown && !catalogActive));
        const bool newTargets = canPublish && g_bridge.takeMinimapTargets(blipSeenVersion, blipTargets, &pinPool);
        const bool liveTargets = pinPool != PinPool::Legacy;
        const auto readBudget = [&] {
            const auto snapshot = Pool::read(g_bridge.gameBase, g_bridge.gameVersion);
            return g_bridge.liveBudget(pinPool, snapshot, g_blips.handleCount());
        };
        Pool pool;
        if (newTargets) {
            // Neither live pool is ready during a handoff. A quick switch
            // back while retiring must not reuse a stale Game-ready flag.
            if (g_bridge.appliedPool.load(std::memory_order_relaxed) != pinPool)
                g_bridge.appliedPool.store(PinPool::Legacy, std::memory_order_release);
            nextBlip = 0;
            retainedWorld = pinPool == PinPool::World;
            if (liveTargets) {
                // Fit exactly the eligible list. An empty World selection retires
                // every handle while retaining the last known limit for pause.
                pool = readBudget();
                blipTargets.resize(pool.fit(blipTargets, g_blips.handleCount(), hasBlipRadius));
            }
            const float moveFallbackZ = static_cast<float>(tel.wz);
            const bool labelsChanged = g_blips.refresh(blipTargets, liveTargets ? 0 : SIZE_MAX,
                            [&](int pinHandle, const lmap::SharedBridge::MinimapTarget& t, uint32_t curOwnStyle) {
                if (!hasSetBlipCoords || (t.icon != nullptr) != (curOwnStyle != 0u)) return false;
                if (t.icon && curOwnStyle != 0u) {
                    const uint32_t wantStyle = g_viseIcons.styleFor(t.iconName, *t.icon,
                        [](uint32_t own) { return g_blips.usesStyle(own); });
                    if (wantStyle != curOwnStyle) return false;
                }
                const vh::Vector3 movedPos{static_cast<float>(t.wx), static_cast<float>(t.wy),
                                           t.hasWz ? t.wz : moveFallbackZ, 0.0f};
                vh::invoke<void>(ID_SET_BLIP_COORDS, static_cast<uint64_t>(static_cast<uint32_t>(pinHandle)), movedPos);
                return true;
            }, hasBlipText ? setNativeBlipText : nullptr);
            if (labelsChanged) {
                g_bridge.liveRetryMs = 0;
                g_bridge.livePending.store(true);
            }
        }
        bool pinsChanged = canPublish && liveTargets && g_blips.validateSome(Pool::batch);
        if (canUpdate && g_blips.retryRemovals(Pool::batch)) {
            pinsChanged = true;
            // A retiring world handle may have blocked the same nearby ID.
            if (!liveTargets) nextBlip = 0;
        }
        // A Game minimap alone uses ordinary named sprites from the nearest
        // list. Only a Game pause map starts or resumes the variant catalogue.
        const auto inUse = [](uint32_t own) { return g_blips.usesStyle(own); };
        if (newTargets || pinsChanged) g_viseIcons.releaseUnused(liveTargets, inUse);
        if (canPublish && liveTargets && !g_bridge.categoryIcons.empty() && nowMs >= nextIconAttempt) {
            if (!g_viseIcons.worldStyle() && !g_viseIcons.startCatalog(g_bridge.categoryIcons)) {
                if (!nextIconAttempt)
                    vh::log("World map: waiting for native category icons (%s)", g_viseIcons.lastError().c_str());
                nextIconAttempt = nowMs + 250;
            }
            if (g_viseIcons.pendingArtwork()) {
                const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(1);
                const auto before = g_viseIcons.readyPictures();
                for (int i = 0; i < 12 && g_viseIcons.pendingArtwork(); ++i) {
                    if (!g_viseIcons.preparePicture()) {
                        if (g_viseIcons.lastRegistration() == VISE_ERR_UNAVAILABLE) nextIconAttempt = nowMs + 100;
                        else vh::log("World map: native icon registration failed (%d)", g_viseIcons.lastRegistration());
                        break;
                    }
                    if (std::chrono::steady_clock::now() >= deadline) break;
                }
                if (g_viseIcons.readyPictures() > before &&
                    (g_bridge.liveView.visible || !g_bridge.liveNearest.empty()))
                    g_bridge.livePending.store(true);
            }
        }
        if (canPublish && (!liveTargets || g_viseIcons.worldStyle()) && nextBlip < blipTargets.size()) {
            while (nextBlip < blipTargets.size() && g_blips.occupied(blipTargets[nextBlip].markerId)) ++nextBlip;
            if (liveTargets && !newTargets && nextBlip < blipTargets.size())
                pool = readBudget();
            size_t remaining = liveTargets ? Pool::batch : SIZE_MAX;
            if (liveTargets) {
                const auto held = g_blips.handleCount();
                const auto budget = pool.allowance(held);
                remaining = budget > held ? std::min(remaining, budget - held) : 0;
            }
            const float fallbackZ = static_cast<float>(tel.wz);
            const bool canProbeGround = vh::nativeAvailable(vh::natives::ID_GET_GROUND_Z_AND_NORMAL);
            const auto view = g_bridge.liveView;
            const auto livePool = liveTargets && remaining && nextBlip < blipTargets.size()
                ? lmap::LiveMapPool::open(g_bridge.gameBase, g_bridge.gameVersion) : lmap::LiveMapPool{};
            g_blips.rememberPool(livePool);
            while (nextBlip < blipTargets.size() && remaining) {
                const auto& target = blipTargets[nextBlip++];
                if (g_blips.occupied(target.markerId)) continue;
                const size_t cost = (target.radius > 0.0f && hasBlipRadius) ? 2 : 1;
                if (cost > remaining) {
                    --nextBlip;
                    break;
                }
                remaining -= cost;
                const float posX = static_cast<float>(target.live ? target.baseX + view.dx : target.wx);
                const float posY = static_cast<float>(target.live ? target.baseY + view.dy : target.wy);
                float blipZ = fallbackZ;
                if (target.hasWz && std::isfinite(target.wz)) {
                    blipZ = target.wz;
                } else if (canProbeGround) {
                    const lmap::TeleportFloor floor = probeFloor(vh::Vector3{posX, posY, fallbackZ, 0.0f}, false);
                    if (floor.hasGround && std::isfinite(floor.groundZ)) blipZ = floor.groundZ;
                }
                vh::Vector3 pos{posX, posY, blipZ, 0.0f};
                uint32_t style = target.style != 0 ? target.style : defaultStyle;
                // Under VISE, a style of the mod's own that draws its icon
                uint32_t ownStyle = 0;
                if (target.icon) {
                    ownStyle = target.live ? g_viseIcons.worldStyle()
                                           : g_viseIcons.styleFor(target.iconName, *target.icon, inUse);
                }
                const bool done = target.live && g_bridge.liveCollected.contains(target.markerId);
                // A stock fallback cannot respect either visibility switch.
                if (target.live && !ownStyle) continue;
                if (target.icon && !ownStyle && g_viseIcons.lastError() != viseLoggedError) {
                    viseLoggedError = g_viseIcons.lastError();
                    vh::log("Minimap blips: VISE: %s; the game's icon instead", viseLoggedError.c_str());
                }
                if (ownStyle) style = ownStyle;
                // The search circle first, under the blip
                int area = 0;
                if (target.radius > 0.0f && hasBlipRadius) {
                    area = vh::invoke<int>(ID_BLIP_ADD_FOR_RADIUS, static_cast<uint64_t>(kSearchAreaStyle), pos,
                                           target.radius, static_cast<uint64_t>(0));
                    if (!blipRadiusLogged) {
                        blipRadiusLogged = true;
                        vh::log("Minimap blips: search circle of %.0f m at (%.0f, %.0f) -> handle=%d", target.radius, pos.x,
                                pos.y, area);
                    }
                }
                int handle = vh::invoke<int>(ID_BLIP_ADD_FOR_COORDS, static_cast<uint64_t>(style), pos);
                const bool custom = handle && ownStyle;
                if (!handle && !target.live && style != defaultStyle) {
                    // A style this build does not know: fall back to the default one
                    handle = vh::invoke<int>(ID_BLIP_ADD_FOR_COORDS, static_cast<uint64_t>(defaultStyle), pos);
                }
                // Bind only a custom-style handle returned directly to this plugin.
                // Never opt a fallback, GPS route, catalog pin or search area in.
                lmap::LiveMapPin live;
                uint32_t liveLabel = 0;
                if (custom && target.live && !area) {
                    live = lmap::LiveMapPin::pending(ownStyle, target.baseX, target.baseY, target.iconScale, pos.z);
                    live.art = g_viseIcons.categoryArt(target.iconName);
                    if (hasBlipLabel && !target.name.empty()) {
                        // Key by pool index so generation changes never consume another VISE text slot.
                        const auto key = joaat("leonida_map_pin_" + std::to_string(uint32_t(handle) >> 8));
                        if (g_viseIcons.claimLabel(key, target.name)) liveLabel = key;
                    }
                    if (!updateInitialLivePin(live, livePool, handle, pos.x, pos.y, view, target.markerId, done) ||
                        view.visible) g_bridge.livePending.store(true);
                }
                const bool setSprite = handle && !ownStyle && target.sprite != 0 && hasBlipSprite;
                const bool pictured = custom || setSprite;  // else a dot: the overlay keeps its own icon
                // Track even a lone circle so it can be retired if both styles failed.
                g_blips.track(target.markerId, target.id, pos, handle, area, ownStyle, live,
                              liveLabel, target.name, false, !pictured);
                const bool exists = handle != 0;
                if (exists) pinsChanged = true;
                if (setSprite) {
                    vh::invoke<void>(ID_SET_BLIP_SPRITE, static_cast<uint64_t>(static_cast<uint32_t>(handle)),
                                     static_cast<uint64_t>(target.sprite), static_cast<uint64_t>(1));
                }
                if (exists && (liveLabel || target.label) && hasBlipLabel) {
                    vh::invoke<void>(ID_SET_BLIP_LABEL_KEY, static_cast<uint64_t>(static_cast<uint32_t>(handle)),
                                     static_cast<uint64_t>(liveLabel ? liveLabel : target.label));
                }
                if (exists && !liveLabel && hasBlipText && !target.name.empty()) {
                    setNativeBlipText(handle, target.name);
                    if (!blipTextLogged) {
                        blipTextLogged = true;
                        vh::log("Minimap blips: the game's card shows the markers' names (\"%s\")", target.name.c_str());
                    }
                }
                if (blipLogged[ownStyle ? -2 : target.rule]++ < 2) {
                    vh::log("Minimap blips: rule %d blip at (%.0f, %.0f, %.0f) -> handle=%d exists=%d style=%08X sprite=%08X label=%08X%s%s",
                            target.rule, pos.x, pos.y, pos.z, handle, exists ? 1 : 0, style, setSprite ? target.sprite : 0u,
                            liveLabel ? liveLabel : target.label, ownStyle ? " icon=" : "", ownStyle ? target.iconName.c_str() : "");
                }
                if (!exists) {
                    if (!blipFailureLogged) {
                        blipFailureLogged = true;
                        vh::log("Minimap blips: game refused a pin, retrying on the next target refresh");
                    }
                    nextBlip = blipTargets.size();
                    break;
                }
            }
        }

        g_bridge.liveSlots.store(retainedWorld ? size_t(g_blips.liveCount()) : 0);
        const size_t held = g_blips.handleCount();
        // A renderer change is complete only after the script has consumed
        // the new list and retired the previous pool, including deferred owners.
        if (canPublish && nextBlip >= blipTargets.size() &&
            (pinPool == PinPool::Legacy || held == size_t(g_blips.liveCount())) &&
            g_bridge.appliedPool.load(std::memory_order_relaxed) != pinPool) {
            g_bridge.appliedPool.store(pinPool, std::memory_order_release);
        }
        syncWaypointPin(waypointActive, waypointWx, waypointWy);
        if (canPublish && g_blips.flushView(g_bridge, nowMs)) pinsChanged = true;
        if (newTargets || pinsChanged) g_bridge.setGamePins(g_blips.gamePins());
        liveGuard.unlock();
        vh::wait(0);
    }

    leaveGame();
}

// An error that escapes the script (a file, memory) stops the mod's part of it, not the game: uncaught, it
// would end the process. The script then only waits, as ViceHook expects it to.
void scriptMain() {
    try {
        scriptLoop();
        return;
    } catch (const std::exception& e) {
        vh::log("Game script stopped by an error: %s", e.what());
    } catch (...) {
        vh::log("Game script stopped by an unknown error");
    }
    while (!g_bridge.shutdownRequested.load(std::memory_order_relaxed)) vh::wait(1000);
}

}  // namespace

BOOL APIENTRY DllMain(HMODULE hModule, DWORD reason, LPVOID lpReserved) {
    if (reason == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(hModule);
        g_module = hModule;

        if (!vh::resolveViceHook()) {
            OutputDebugStringA("[LeonidaNativeMap] ViceHook.dll not found; plugin inactive.\n");
            return TRUE;
        }

        if (vh::api().keyboardHandlerRegister) {
            vh::api().keyboardHandlerRegister(onViceHookKey);
        }
        vh::api().scriptRegister(hModule, scriptMain);
        if (vh::api().unloadHandlerRegister) vh::api().unloadHandlerRegister(hModule, leaveGame);
        g_registered.store(true, std::memory_order_release);
        HMODULE pinned = nullptr;  // its code must stay, for the thread and for the game's calls
        if (GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_PIN,
                               reinterpret_cast<LPCWSTR>(&scriptMain), &pinned)) {
            lmap::AchievementWatch::startEarly(g_bridge.achievements);
        }
    } else if (reason == DLL_PROCESS_DETACH) {
        g_bridge.shutdownRequested.store(true, std::memory_order_release);
        // The game is ending (lpReserved set): the other threads are gone and ViceHook may be too. Nothing
        // is called and nothing is freed, Windows takes it all back
        if (lpReserved != nullptr) return TRUE;
        if (g_registered.exchange(false)) {
            if (vh::api().keyboardHandlerUnregister) {
                vh::api().keyboardHandlerUnregister(onViceHookKey);
            }
            if (vh::api().scriptUnregister) {
                vh::api().scriptUnregister(g_module);
            }
        }
        g_overlay.stop(true);
    }
    return TRUE;
}
