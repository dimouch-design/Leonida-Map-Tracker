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
#include "world_blips.h"
#include "vise_icons.h"
#include "game_build.h"
#include "game_sync.h"
#include "gps_route.h"
#include "blip_text.h"
#include "overlay_window.h"
#include "pickup_watch.h"
#include "pad_menu.h"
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
    holdAt(tp, going ? tp.hold : tp.origin);
    const uint64_t nowMs = GetTickCount64();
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
    if (tp.req.hasZ) {
        float gz = 0.0f;
        vh::Vector3 normal{};
        const vh::Vector3 from{tp.hold.x, tp.hold.y, tp.req.z + 0.5f, 0.0f};
        const bool found = getGroundZAndNormal(from, &gz, &normal) && std::isfinite(gz);
        arrived = lmap::teleportKnownZ(found, gz, tp.req.z, finalZ);
    }
    // That floor may load a little after the ground below
    if (!arrived && tp.req.hasZ && !giveUp && tp.wait.elapsedMs(nowMs) < 2500) return;
    if (!arrived) arrived = lmap::teleportArrivalZ(floor, tp.groundWorks && (giveUp || tp.wait.waterAlone(nowMs)), finalZ);
    if (!arrived && !giveUp) return;
    vh::log("Teleport to (%.0f, %.0f): %s after %llu ms, collision %d ticks, ground %s %.1f, water %s %.1f, ground function %s",
            tp.hold.x, tp.hold.y, arrived ? "arrived" : "given up",
            static_cast<unsigned long long>(tp.wait.elapsedMs(nowMs)), tp.wait.loadedTicks(),
            floor.hasGround ? "yes" : "no", floor.groundZ, floor.hasWater ? "yes" : "no", floor.waterZ,
            tp.groundWorks ? "ok" : "silent");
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
    std::lock_guard liveGuard(g_bridge.liveMapMtx);
    g_bridge.liveTracker = nullptr;
    g_bridge.liveSupported.store(false, std::memory_order_release);
    g_blips.retireAll();
    g_blips.retryRemovals();
    if (g_blips.empty()) g_viseIcons.releaseAll();
    else vh::log("Minimap blips: owner unavailable at unload, retaining styles for remaining blips");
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
    };
    const bool hasCategoryTotal = vh::nativeAvailable(ID_COLLECTABLE_CATEGORY_GET_NUM_COLLECTABLES);
    std::vector<CategoryCounter> counters;
    std::vector<uint32_t> scanCategory;
    {
        lmap::GameItemMap gameItems;
        if (g_bridge.gameVersion == kSyncBuild && vh::nativeAvailable(ID_COLLECTABLE_GET_NUM_FOUND) &&
            gameItems.load(dataDir / "data" / "game_items.txt")) {
            for (const auto& item : gameItems.items()) {
                if (item.kind == 'c' || item.kind == 's' || item.kind == 'p') {
                    scanHashes.push_back(item.hash);
                    scanByPosition.push_back(item.kind == 'p');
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
                        counters.push_back(counter);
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
    std::vector<uint32_t> opHashes, kitHashes;
    std::vector<bool> opReported, kitReported;
    std::vector<bool> opAnswered;  // the "cleared" stat of the location was read (resync, #26)
    {
        lmap::GameItemMap gameItems;
        if (g_bridge.gameVersion == kSyncBuild && gameItems.load(dataDir / "data" / "game_items.txt")) {
            const bool statsOk = vh::nativeAvailable(ID_STAT_ID_GET_BOOL) && vh::nativeAvailable(ID_STAT_ID_IS_VALID);
            const bool inventoryOk = vh::nativeAvailable(ID_INVENTORY_GET_ITEM_COUNT) &&
                                     vh::nativeAvailable(ID_INVENTORY_GET_ID_FROM_PED);
            for (const auto& item : gameItems.items()) {
                if (item.kind == 'g' && statsOk) opHashes.push_back(item.hash);
                if (item.kind == 'k' && inventoryOk) kitHashes.push_back(item.hash);
            }
        }
        opReported.assign(opHashes.size(), false);
        opAnswered.assign(opHashes.size(), false);
        kitReported.assign(kitHashes.size(), false);
        vh::log("Game sync: scanning %zu gang locations and %zu weapon kits through the game",
                opHashes.size(), kitHashes.size());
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
    size_t statCursor = 0;
    bool statBaselineDone = false;
    uint64_t statResumeMs = 0;
    size_t statLastLogged = static_cast<size_t>(-1);
    std::vector<std::pair<double, double>> recentPath;  // one point a second, about two minutes
    uint64_t pathNextMs = 0;
    const bool hasCharacterInventory = vh::nativeAvailable(ID_INVENTORY_GET_CHARACTER_ID);
    size_t opCursor = 0, kitCursor = 0;
    uint64_t extraResumeMs = 0;
    bool extraSummaryLogged = false;
    size_t extraLastTotal = 0;
    uint32_t inventoryIds[4] = {0, 0, 0, 0};
    int inventoryCount = 0;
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
    bool worldBlips = false;
    bool retainedWorld = false;
    size_t nextBlip = 0, requestedBlips = 0;
    int lastLiveBlips = -1;
    uint64_t nextBlipLog = 0;
    bool blipFailureLogged = false;
    std::unordered_map<int, int> blipLogged;  // icon rule -> blips written to the log
    // Research catalog (minimap_blip_catalog=1): the names of data/minimap_catalog.txt shown once
    // around the player, 12 per ring clockwise from north, for three minutes.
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
    const bool hasBlipSprite = vh::nativeAvailable(ID_SET_BLIP_SPRITE);
    const bool hasBlipLabel = vh::nativeAvailable(ID_SET_BLIP_LABEL_KEY);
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
            g_bridge.liveTracker = &g_blips;
            g_bridge.liveSupported.store(true, std::memory_order_release);
            vh::log("World map: live visibility and calibration available for VISE coordinate pins");
        }
        g_bridge.viseIcons.store(true, std::memory_order_release);
        vh::log("Minimap blips: VISE found, the blips can show the mod's own icons");
    };
    lookForVise();
    std::string viseLoggedError;
    size_t scanCursor = 0;
    bool scanBaselineDone = false;  // first full pass: what was already found before this session
    uint64_t scanResumeMs = 0;
    uint64_t pedValidTicks = 0;
    ActiveTeleport& teleport = g_teleport;
    lmap::SaveWatch saveWatch;
    // Resync to the loaded save (#26), see below
    bool resyncActive = false, resyncScanDone = false, resyncStatDone = false, resyncExtraDone = false;
    uint64_t resyncDeadlineMs = 0;
    lmap::PassFinds scanFinds, statFinds;
    // Told once per session, whatever is read again: a marker the player unticked since stays so
    std::unordered_set<uint32_t> told;
    auto pushFoundOnce = [&told](uint32_t hash) {
        if (told.insert(hash).second) g_bridge.pushFound(hash);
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
            pushFoundOnce(scanHashes[i]);
        } else if (placed) {
            scanFinds.add({scanHashes[i], wx, wy, {}});
        }
    };

    while (!g_bridge.shutdownRequested.load(std::memory_order_relaxed)) {
        ++ticks;
        // The pauses and the path are counted in time: in frames they shrank as the frame rate rose (a path of
        // "60 seconds" was 15 at 120 frames a second)
        const uint64_t nowMs = GetTickCount64();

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
            if (g_bridge.takeRoute(route)) {
                const double routeZ = tel.valid ? tel.wz : 0.0;
                if (g_gpsRoute.active() && (route.clear || !lmap::gpsRouteSlotValid(routeSlot))) {
                    g_gpsRoute.clear(routeOps);
                    vh::log("Route: the mod's own route cleared");
                    if (!route.clear) setNewWaypointAtCoord(static_cast<float>(route.wx), static_cast<float>(route.wy),
                                                            static_cast<float>(routeZ));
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
            if (ticks % 10 == 0) {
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
            settleFinds(scanFinds, whereKnown);
            settleFinds(statFinds, whereKnown);
            g_bridge.cancelPickups(!whereKnown);
            pickupWatch.reset();
            openPickups.clear();
            if (scanBaselineDone) vh::log("Game sync: a save is loading, the finds are read again");
            scanBaselineDone = statBaselineDone = false;
            scanCursor = statCursor = 0;
            scanReported.assign(scanReported.size(), false);
            for (auto& counter : counters) counter.pending = counter.completeSent = false;
            for (auto& item : statItems) {
                item.reported = false;
                item.counter = lmap::CounterRise{};
                item.counterLogged = 0xFFFFFFFFu;
            }
            recentPath.clear();
            if (resyncActive) {  // the answers of two saves would be mixed: given up, asked again by the player
                resyncActive = false;
                g_bridge.pushResync({});
                vh::log("Game sync: resync given up, another save is loading");
            }
        };
        if (saveWatch.player(tel.valid) == lmap::SaveWatch::Sign::Gap) restartSync(true);

        // Resync to the loaded save (#26): everything is asked again, and what the game does not say is found is
        // told to the overlay too, which unticks it. One whole pass of each kind of question, a minute at most.
        if (g_bridge.resyncRequested.exchange(false, std::memory_order_acq_rel) && !resyncActive) {
            restartSync(false);
            told.clear();  // what this save holds is told again, and what it finds later too
            opReported.assign(opReported.size(), false);
            opAnswered.assign(opAnswered.size(), false);
            opCursor = kitCursor = 0;
            scanResumeMs = statResumeMs = extraResumeMs = 0;
            resyncActive = true;
            resyncDeadlineMs = nowMs + 60000;
            resyncScanDone = scanHashes.empty();
            resyncStatDone = statItems.empty();
            resyncExtraDone = opHashes.empty() && kitHashes.empty();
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
                    for (size_t i = 0; i < scanHashes.size(); ++i) {
                        if (scanReported[i] && scanCategory[i] == counter.category) ++known;
                    }
                    const int found = vh::invoke<int>(ID_COLLECTABLE_CATEGORY_GET_NUM_FOUND,
                                                      static_cast<uint64_t>(counter.category), static_cast<uint64_t>(0));
                    const int unexplained = found - known;
                    // The whole category found and as many markers as the game has items: all of them
                    if (!counter.completeSent && hasCategoryTotal && counter.poolSize > 0 && found == counter.poolSize &&
                        vh::invoke<int>(ID_COLLECTABLE_CATEGORY_GET_NUM_COLLECTABLES,
                                        static_cast<uint64_t>(counter.category), static_cast<uint64_t>(0)) == counter.poolSize) {
                        counter.completeSent = true;
                        pushFoundOnce(counter.category);
                        vh::log("Game sync: category %08X (%s) complete, its %d markers ticked",
                                counter.category, counter.pool.c_str(), counter.poolSize);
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

        // 4b. Gang locations cleared and weapon kits owned
        if ((!opHashes.empty() || !kitHashes.empty()) && scanBaselineDone && pedValidTicks > 120 &&
            nowMs >= extraResumeMs && g_bridge.gameSyncEnabled.load(std::memory_order_relaxed)) {
            if (opCursor == 0 && kitCursor == 0) {
                // Inventories to look into, refreshed at the start of every pass
                inventoryCount = 0;
                uint64_t rawIds[4] = {0, 0, 0, 0};
                auto addInventory = [&](uint64_t raw) {
                    const uint32_t id = static_cast<uint32_t>(raw & 0xFFFFFFFFull);
                    if (id == 0 || id == 0xFFFFFFFFu || inventoryCount >= 4) return;
                    for (int i = 0; i < inventoryCount; ++i) if (inventoryIds[i] == id) return;
                    inventoryIds[inventoryCount++] = id;
                };
                if (!kitHashes.empty() && ped.valid()) {
                    rawIds[0] = vh::invoke<uint64_t>(ID_INVENTORY_GET_ID_FROM_PED, ped);
                    addInventory(rawIds[0]);
                    for (uint64_t character = 0; hasCharacterInventory && character <= 2; ++character) {
                        rawIds[character + 1] = vh::invoke<uint64_t>(ID_INVENTORY_GET_CHARACTER_ID, character);
                        addInventory(rawIds[character + 1]);
                    }
                    if (!inventoryLogged || rawIds[0] != lastPedInventoryRaw) {
                        inventoryLogged = true;
                        lastPedInventoryRaw = rawIds[0];
                        vh::log("Game sync: inventory ids raw: ped=0x%llX character0=0x%llX character1=0x%llX character2=0x%llX (%d usable)",
                                static_cast<unsigned long long>(rawIds[0]), static_cast<unsigned long long>(rawIds[1]),
                                static_cast<unsigned long long>(rawIds[2]), static_cast<unsigned long long>(rawIds[3]),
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
                    g_bridge.pushFound(opHashes[opCursor]);
                }
            }
            for (; budget > 0 && opCursor >= opHashes.size() && kitCursor < kitHashes.size(); --budget, ++kitCursor) {
                if (kitReported[kitCursor]) continue;
                for (int i = 0; i < inventoryCount; ++i) {
                    if (vh::invoke<int>(ID_INVENTORY_GET_ITEM_COUNT, static_cast<uint64_t>(inventoryIds[i]),
                                        static_cast<uint64_t>(kitHashes[kitCursor]), static_cast<uint64_t>(0)) > 0) {
                        kitReported[kitCursor] = true;
                        g_bridge.pushFound(kitHashes[kitCursor]);
                        break;
                    }
                }
            }
            if (opCursor >= opHashes.size() && kitCursor >= kitHashes.size()) {
                size_t ops = 0, kits = 0;
                for (bool b : opReported) ops += b ? 1 : 0;
                for (bool b : kitReported) kits += b ? 1 : 0;
                // First pass, then whenever something new shows up (another character's
                // inventory after a switch, a purchase, a location cleared)
                if (!extraSummaryLogged || ops + kits != extraLastTotal) {
                    extraSummaryLogged = true;
                    extraLastTotal = ops + kits;
                    vh::log("Game sync: %zu of %zu gang locations cleared, %zu of %zu weapon kits owned (%d inventories)",
                            ops, opHashes.size(), kits, kitHashes.size(), inventoryCount);
                    // What the game answered, for support: one id per line
                    std::ofstream state(dataDir / "sync_state.txt");
                    for (size_t i = 0; i < opHashes.size(); ++i) {
                        if (opReported[i]) state << "g " << std::hex << std::uppercase << opHashes[i] << '\n';
                    }
                    for (size_t i = 0; i < kitHashes.size(); ++i) {
                        if (kitReported[i]) state << "k " << std::hex << std::uppercase << kitHashes[i] << '\n';
                    }
                }
                opCursor = kitCursor = 0;
                extraResumeMs = nowMs + 10000;
                resyncExtraDone = true;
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
                    pushFoundOnce(item.hash);
                } else {
                    statFinds.add({item.hash, tel.wx, tel.wy, recentPath});
                }
            }
            if (statCursor >= statItems.size()) {
                settleFinds(statFinds, true);
                size_t stunts = 0, baseJumps = 0, spots = 0, robbed = 0, drones = 0, challenges = 0, courses = 0, circuits = 0;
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
                }
                const size_t total = stunts + baseJumps + spots + robbed + drones + challenges + courses + circuits;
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

        // 6. Minimap blips
        if constexpr (lmap::kViseMayComeLater) lookForVise();
        std::unique_lock liveGuard(g_bridge.liveMapMtx);
        const uint32_t defaultStyle = joaat(g_overlay.config().minimapBlipStyle);

        // 6a. Research catalog
        if (hasBlips && !catalogNames.empty() && !catalogShown && pedValidTicks > 240 && tel.valid && !tel.screenFadedOut) {
            catalogShown = true;
            catalogActive = true;
            g_bridge.setGamePins({});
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
                if (exists) g_blips.track(i, 0, pos, handle);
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

        // 6b. One handle per filtered marker. Run all native calls on script
        // ticks and finish in small batches rather than stalling a frame.
        using Pool = lmap::WorldBlipPool;
        const bool canUpdate = hasBlips && tel.valid && !tel.screenFadedOut;
        const bool canPublish = canUpdate && !catalogActive && pedValidTicks > 120;
        const bool newTargets = canPublish && g_bridge.takeMinimapTargets(blipSeenVersion, blipTargets, &worldBlips);
        Pool pool;
        if (newTargets) {
            nextBlip = 0;
            requestedBlips = blipTargets.size();
            retainedWorld = worldBlips && std::any_of(blipTargets.begin(), blipTargets.end(),
                                                       [](const auto& t) { return t.live; });
            if (worldBlips) {
                pool = Pool::read(g_bridge.gameBase, g_bridge.gameVersion);
                pool.includeCompleted = retainedWorld;
                blipTargets.resize(pool.fit(blipTargets, g_blips.handleCount(), hasBlipRadius));
            }
            g_blips.refresh(blipTargets, worldBlips ? 0 : SIZE_MAX);
        }
        bool pinsChanged = canPublish && worldBlips && g_blips.validateSome(Pool::batch);
        if (canUpdate && g_blips.retryRemovals(Pool::batch)) pinsChanged = true;
        if (canPublish && nextBlip < blipTargets.size()) {
            while (nextBlip < blipTargets.size() && g_blips.occupied(blipTargets[nextBlip].markerId)) ++nextBlip;
            if (worldBlips && !newTargets && nextBlip < blipTargets.size())
                pool = Pool::read(g_bridge.gameBase, g_bridge.gameVersion);
            size_t remaining = worldBlips ? Pool::batch : SIZE_MAX;
            if (worldBlips) {
                pool.includeCompleted = retainedWorld;
                const auto held = g_blips.handleCount();
                const auto budget = pool.allowance(held);
                remaining = budget > held ? std::min(remaining, budget - held) : 0;
            }
            const float z = static_cast<float>(tel.wz);
            const auto view = g_bridge.liveView;
            const auto livePool = worldBlips && remaining && nextBlip < blipTargets.size()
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
                vh::Vector3 pos{static_cast<float>(target.live ? target.baseX + view.dx : target.wx),
                                static_cast<float>(target.live ? target.baseY + view.dy : target.wy), z, 0.0f};
                uint32_t style = target.style != 0 ? target.style : defaultStyle;
                // Under VISE, a style of the mod's own that draws its icon
                const auto inUse = [](uint32_t own) { return g_blips.usesStyle(own); };
                uint32_t ownStyle = 0;
                if (target.icon) {
                    ownStyle = target.live
                        ? g_viseIcons.styleForLive(target.iconName, *target.icon, target.iconScale, inUse)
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
                if (custom && target.live && !area) {
                    live = lmap::LiveMapPin::pending(ownStyle, target.baseX, target.baseY, target.iconScale);
                    live.art = g_viseIcons.artwork(target.iconName, target.icon, target.family);
                    if (!live.update(livePool, handle, pos.x, pos.y, view, done,
                                     g_bridge.liveNearest.contains(target.markerId))) g_bridge.livePending.store(true);
                }
                // Track even a lone circle so it can be retired if both styles failed.
                g_blips.track(target.markerId, target.id, pos, handle, area, ownStyle, live);
                const bool exists = handle != 0;
                if (exists) pinsChanged = true;
                const bool setSprite = exists && !ownStyle && target.sprite != 0 && hasBlipSprite;
                if (setSprite) {
                    vh::invoke<void>(ID_SET_BLIP_SPRITE, static_cast<uint64_t>(static_cast<uint32_t>(handle)),
                                     static_cast<uint64_t>(target.sprite), static_cast<uint64_t>(1));
                }
                if (exists && target.label != 0 && hasBlipLabel) {
                    vh::invoke<void>(ID_SET_BLIP_LABEL_KEY, static_cast<uint64_t>(static_cast<uint32_t>(handle)),
                                     static_cast<uint64_t>(target.label));
                }
                if (exists && hasBlipText && !target.name.empty()) {
                    lmap::BlipText text(target.name);
                    vh::invoke<void>(lmap::ID_BLIP_SET_TEXT, static_cast<uint64_t>(static_cast<uint32_t>(handle)), text.object());
                    if (!blipTextLogged) {
                        blipTextLogged = true;
                        vh::log("Minimap blips: the game's card shows the markers' names (\"%s\")", target.name.c_str());
                    }
                }
                if (blipLogged[ownStyle ? -2 : target.rule]++ < 2) {
                    vh::log("Minimap blips: rule %d blip at (%.0f, %.0f, %.0f) -> handle=%d exists=%d style=%08X sprite=%08X label=%08X%s%s",
                            target.rule, pos.x, pos.y, pos.z, handle, exists ? 1 : 0, style, setSprite ? target.sprite : 0u,
                            target.label, ownStyle ? " icon=" : "", ownStyle ? target.iconName.c_str() : "");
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

        if (canPublish && retainedWorld && g_viseIcons.nativeVariants() && g_viseIcons.pendingArtwork()) {
            // Bake a bounded batch on the script thread. VISE 1.0 returns
            // each immutable record directly, without a throwaway game blip.
            const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(1);
            const auto before = g_viseIcons.readyPictures();
            for (int i = 0; i < 12 && g_viseIcons.pendingArtwork(); ++i) {
                if (!g_viseIcons.preparePicture()) {
                    vh::log("World map: native icon registration failed (%d)", g_viseIcons.lastRegistration());
                    break;
                }
                if (std::chrono::steady_clock::now() >= deadline) break;
            }
            if (g_viseIcons.readyPictures() > before) {
                if (!before) vh::log("World map: verified first icon variant via native VISE records");
                const auto& selection = g_bridge.liveView;
                if (selection.visible || (!blipTargets.empty() && blipTargets.front().family &&
                    selection.atlas != blipTargets.front().family->initial)) g_bridge.livePending.store(true);
            }
            if (!g_viseIcons.pendingArtwork())
                vh::log("World map: %zu native variants, %zu base icons, limited %d",
                        g_viseIcons.readyPictures(), size_t(g_viseIcons.namesUsed()), int(g_viseIcons.limited()));
        }
        if (canPublish && g_blips.flushView(g_bridge, nowMs)) pinsChanged = true;
        if (!catalogActive && (newTargets || pinsChanged)) g_bridge.setGamePins(g_blips.gamePins());
        if (newTargets && worldBlips && nowMs >= nextBlipLog) {
            const int live = g_blips.liveCount();
            if (live != lastLiveBlips || (static_cast<size_t>(live) < requestedBlips && nowMs >= nextBlipLog + 30000)) {
                vh::log("World map: %d native pins live, %zu selected, %zu budgeted, pool %zu/%zu used, reserve %zu",
                        live, requestedBlips, blipTargets.size(), pool.used, pool.capacity, pool.reserve());
                lastLiveBlips = live;
                nextBlipLog = nowMs + 3000;
            }
        }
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
