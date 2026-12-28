// Offline regression tests. Route the production tracker through a fake ViceHook
// with owner-only existence/removal and game-wide coordinate lookup.
#include "../src/blip_tracker.h"
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <map>

namespace vh {
Api& api() { static Api a{}; return a; }
void log(const char*, ...) {}
}
#define CHECK(expr) do { if (!(expr)) { std::fprintf(stderr, "Line %d: %s\n", __LINE__, #expr); std::exit(1); } } while (0)

namespace {
using Target = lmap::SharedBridge::MinimapTarget;
struct Blip { int owner; vh::Vector3 pos; };
std::map<int, Blip> world;
int script = 1, ownerChecks = 0, removes = 0;
bool failCoords = false, reject = false;
uint64_t native, arg;
int argCount = 0;

uint64_t* call() {
    using namespace vh::natives;
    static uint64_t out[2];
    out[0] = out[1] = 0;
    CHECK(argCount == 1);
    auto* slot = native == ID_REMOVE_BLIP ? reinterpret_cast<int32_t*>(arg) : nullptr;
    const int id = slot ? *slot : static_cast<int32_t>(arg);
    CHECK(id != 0);
    auto it = world.find(id);
    const bool own = it != world.end() && it->second.owner == script;
    if (native == ID_GET_BLIP_COORDS) {
        if (it != world.end() && !failCoords) std::memcpy(out, &it->second.pos, sizeof(out));
    } else if (native == ID_DOES_BLIP_EXIST) {
        ++ownerChecks;
        out[0] = own;
    } else if (slot) {
        ++removes;
        if (own && !reject) {
            world.erase(it);
            *slot = 0;
        }
    } else std::abort();
    return out;
}

Target target(uint64_t marker, uint64_t appearance) {
    Target t;
    t.markerId = marker;
    t.id = appearance;
    return t;
}
}

int main() {
    constexpr vh::Vector3 a{-6453.7f, 2825.0f, 75.0f};
    constexpr vh::Vector3 b{-6404.0f, 2775.3f, 75.0f};
    vh::api().nativeInit = [](uint64_t id) { native = id; argCount = 0; };
    vh::api().nativePush64 = [](uint64_t v) { arg = v; ++argCount; };
    vh::api().nativeCall = call;
    lmap::BlipTracker map;
    const auto first = target(1, 11), second = target(2, 22);
    world[17] = {1, a};
    world[-33] = {2, b};
    map.track(1, 11, a, 17);
    map.track(2, 22, b, -33);
    for (int i = 0; i < 1000; ++i) {
        script = 1 + i % 3;
        map.refresh({first, second});
        map.retryRemovals();
        CHECK(map.occupied(1) && map.occupied(2));
    }
    CHECK(!removes && !ownerChecks && world.size() == 2 && map.liveCount() == 2);
    std::puts("[PASS] 1000 refreshes under alternating scripts keep both pins without duplicates");

    script = 2;
    map.refresh({second});  // collected the first
    map.retryRemovals();
    CHECK(map.occupied(1) && map.liveCount() == 1 && world.size() == 2 && removes == 1);
    script = 1;
    map.retryRemovals(); // no additional publication
    CHECK(!map.occupied(1) && map.occupied(2) && world.size() == 1 && removes == 2);
    map.refresh({}); // OFF sends only one empty list
    map.retryRemovals();
    CHECK(map.occupied(2) && map.liveCount() == 0);
    script = 2;
    reject = true;
    map.retryRemovals();
    CHECK(map.occupied(2) && world.size() == 1);
    reject = false;
    map.retryRemovals();
    CHECK(map.empty() && world.empty());
    std::puts("[PASS] Collected and OFF retry independently of publications until the game clears the handle");

    world[20] = {1, a};
    world[21] = {2, a};
    map.track(1, 11, a, 20, 21);
    script = 1;
    map.refresh({target(1, 12)});
    map.retryRemovals();
    CHECK(map.occupied(1) && !world.contains(20) && world.contains(21));
    map.refresh({first});
    script = 2;
    map.retryRemovals();
    CHECK(!map.occupied(1) && world.empty());
    world[22] = {2, a};
    map.track(1, 12, a, 0, 22);
    map.retryRemovals();
    CHECK(map.empty() && world.empty());
    std::puts("[PASS] Theme switch waits for search circle, failed pin also releases its circle");

    // A style of the mod's own stays in use until the game has let its blip go
    world[30] = {1, a};
    map.track(1, 11, a, 30, 0, 0x4D535400u);
    CHECK(map.usesStyle(0x4D535400u) && !map.usesStyle(0x4D535401u) && !map.usesStyle(0));
    script = 2;
    map.refresh({target(1, 12)});
    map.retryRemovals();
    CHECK(map.usesStyle(0x4D535400u));
    script = 1;
    map.retryRemovals();
    CHECK(!map.usesStyle(0x4D535400u) && map.empty() && world.empty());
    std::puts("[PASS] A blip's style is in use until its removal succeeds");

    world[43] = {1, a};
    map.track(1, 11, a, 43);
    failCoords = true;
    map.refresh({first}); // failed lookup, no owner
    CHECK(map.occupied(1));
    script = 1;
    map.refresh({first}); // owner sees it despite failed lookup
    CHECK(map.occupied(1));
    failCoords = false;
    map.refresh({first});
    world.erase(43);
    map.refresh({first});
    CHECK(map.occupied(1));
    map.refresh({first});
    map.retryRemovals();
    CHECK(map.empty());
    std::puts("[PASS] Transient zero reads keep the marker, a genuine save change frees it");

    world[44] = {2, a};
    map.track(1, 11, a, 44);
    map.refresh({});
    map.retryRemovals();
    world[44] = {1, a}; // ADD recycled a pending id at the same XY
    map.track(2, 22, a, 44);
    map.retryRemovals();
    CHECK(!map.occupied(1) && map.occupied(2) && world.contains(44));
    world[44] = {1, b}; // same id reassigned elsewhere by the game
    const int before = removes;
    map.retireAll();
    map.retryRemovals();
    CHECK(map.empty() && world.contains(44) && removes == before);
    world.clear();
    std::puts("[PASS] Recycled and reassigned handles do not delete unrelated markers");

    world[45] = {1, {}};
    world[46] = {1, a};
    map.track(0, 0, {}, 45);
    map.track(1, 0, a, 46);
    world[46].pos.x = std::numeric_limits<float>::quiet_NaN();
    map.retireAll(); // catalog
    CHECK(map.liveCount() == 0);
    map.retryRemovals();
    CHECK(!world.contains(45) && world.contains(46) && map.occupied(1));
    world[46].pos = a;
    map.retryRemovals();
    CHECK(map.empty() && world.empty());
    std::puts("[PASS] Catalog, origin and nonfinite positions handled without unsafe deletion");

    // Path-3 runtime 3D coordinate snap moves an active blip in place on the same tick via moveCoords
    world[50] = {2, a};
    map.track(1, 11, a, 50, 0, 0x4D535400u);
    script = 1; // different script fiber from owner 2!
    Target snapped = target(1, 99);
    snapped.wx = -6450.25;
    snapped.wy = 2828.75;
    snapped.wz = 78.5f;
    snapped.hasWz = true;
    int movedCount = 0;
    const int removesBeforeMove = removes;
    map.refresh({snapped}, [&](int pinId, const Target& t, uint32_t ownStyle) {
        CHECK(pinId == 50 && ownStyle == 0x4D535400u);
        world[pinId].pos = {static_cast<float>(t.wx), static_cast<float>(t.wy), t.wz, 0.0f};
        ++movedCount;
        return true;
    });
    map.retryRemovals();
    CHECK(movedCount == 1 && removes == removesBeforeMove && map.liveCount() == 1 && map.occupied(1));
    // Subsequent refreshes at the new appearance id keep the moved pin live across scripts
    script = 3;
    map.refresh({snapped});
    map.retryRemovals();
    CHECK(map.liveCount() == 1 && std::abs(world[50].pos.x - (-6450.25f)) < 1e-3f);
    script = 2;
    map.retireAll();
    map.retryRemovals();
    CHECK(map.empty() && world.empty());
    std::puts("[PASS] Runtime 3D coordinate snap moves active blip in place without deferred cross-script removal");
}
