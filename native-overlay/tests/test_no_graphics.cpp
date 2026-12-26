// The real overlay window when its picture cannot be made. It was shown all the same, with nothing in it:
// a white screen over the map (#8). No graphics device at all here first, then one without
// DirectComposition, as with Proton: the picture is then copied to the window. Everything stays off the screen.
//   leonida_no_graphics_verify.exe <assets folder>
#include <windows.h>
#include <d3d11.h>
#include <dcomp.h>
#include <algorithm>
#include <atomic>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <functional>
#include <memory>
#include <mutex>
#include <set>
#include <string>
#include <unordered_map>
#include "../src/overlay_window.h"
#include "../src/blip_tracker.h"
#include "../src/vicehook_dyn.h"

namespace {
std::atomic<bool> g_device{false};
std::atomic<int> g_attempts{0};
std::atomic<int> g_compositionAsked{0};
std::atomic<bool> g_otherApp{false};
std::atomic<int> g_refocus{0};
HWND g_game = nullptr;
std::mutex g_mtx;
std::string g_notified;

// Another program in front: an invalid HWND makes GetWindowThreadProcessId leave the PID at 0
HWND WINAPI fakeForeground() { return g_otherApp.load() ? reinterpret_cast<HWND>(0x1234) : g_game; }
BOOL WINAPI fakeSetForeground(HWND) { ++g_refocus; return TRUE; }

void pumpFor(double seconds, const std::function<bool()>& until = {}) {
    const ULONGLONG end = GetTickCount64() + static_cast<ULONGLONG>(seconds * 1000.0);
    while (GetTickCount64() < end && !(until && until())) {
        MSG msg{};
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) DispatchMessageW(&msg);
        Sleep(5);
    }
}
}  // namespace

// Found by the linker before the ones of Windows
extern "C" {
decltype(&GetForegroundWindow) __imp_GetForegroundWindow = fakeForeground;
decltype(&SetForegroundWindow) __imp_SetForegroundWindow = fakeSetForeground;
}
STDAPI DCompositionCreateDevice(IDXGIDevice*, REFIID, void** out) {  // never there, as under Wine
    ++g_compositionAsked;
    *out = nullptr;
    return E_NOTIMPL;
}
extern "C" HRESULT WINAPI D3D11CreateDevice(IDXGIAdapter* adapter, D3D_DRIVER_TYPE type, HMODULE soft, UINT flags,
                                            const D3D_FEATURE_LEVEL* levels, UINT count, UINT sdk,
                                            ID3D11Device** device, D3D_FEATURE_LEVEL* level,
                                            ID3D11DeviceContext** ctx) {
    if (type == D3D_DRIVER_TYPE_HARDWARE) ++g_attempts;
    if (!g_device) return E_FAIL;
    const auto real = reinterpret_cast<decltype(&D3D11CreateDevice)>(
        GetProcAddress(LoadLibraryW(L"d3d11.dll"), "D3D11CreateDevice"));
    return real ? real(adapter, type, soft, flags, levels, count, sdk, device, level, ctx) : E_FAIL;
}

#define CHECK(expr) do { \
    if (!(expr)) { std::fprintf(stderr, "[FAIL] Line %d: %s\n", __LINE__, #expr); ++failures; } \
} while (0)

int main(int argc, char** argv) {
    namespace fs = std::filesystem;
    int failures = 0;
    const fs::path assets = argc > 1 ? argv[1] : "../assets";
    const fs::path base = fs::temp_directory_path() / "leonidanativemap_no_graphics_test";
    fs::remove_all(base);
    fs::create_directories(base);
    fs::copy(assets / "data", base / "data", fs::copy_options::recursive);
    // The list of what is near is on: the window is wanted without a map. The markers on the map are off.
    std::ofstream(base / "LeonidaNativeMap.ini") << "[overlay]\nui_language=en\nsetup_done=1\nshow_nearby_hud=1\n"
                                                    "update_check=0\nplaystation_hid=0\n"
                                                    "overlay_enabled=0\nminimap_blips=5\nminimap_blip_range=5000\n";

    vh::api().showNotification = [](const char* text) {
        std::lock_guard<std::mutex> lk(g_mtx);
        g_notified = text;
    };
    WNDCLASSW wc{};
    wc.lpfnWndProc = DefWindowProcW;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.lpszClassName = L"sgaWindowClass";
    RegisterClassW(&wc);
    g_game = CreateWindowExW(WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW, wc.lpszClassName, L"", WS_POPUP, -9000, -9000, 800, 450,
                             nullptr, nullptr, wc.hInstance, nullptr);
    ShowWindow(g_game, SW_SHOWNOACTIVATE);

    lmap::SharedBridge bridge;
    lmap::PlayerTelemetry tel;
    tel.valid = true;
    bridge.updateTelemetry(tel);
    lmap::OverlayWindow overlay;
    overlay.start(wc.hInstance, base, &bridge);

    HWND window = nullptr;
    const auto shown = [&] {
        for (HWND h = nullptr; (h = FindWindowExW(nullptr, h, L"LeonidaNativeMapOverlayWndClass", nullptr)) != nullptr;) {
            DWORD pid = 0;
            GetWindowThreadProcessId(h, &pid);
            if (pid == GetCurrentProcessId()) window = h;
        }
        return window && IsWindowVisible(window);
    };

    pumpFor(30.0, [] { return g_attempts.load() > 0; });
    CHECK(g_attempts > 0);
    pumpFor(1.5, shown);
    CHECK(window && !shown());  // nothing to show: the game stays in view

    bridge.toggleMenuRequested = true;
    pumpFor(0.5, shown);
    CHECK(!shown() && !bridge.menuOpen);  // an unseen menu would keep the keyboard
    {
        std::lock_guard<std::mutex> lk(g_mtx);
        CHECK(g_notified.find("cannot be shown") != std::string::npos);  // said by the game's own message
    }

    uint64_t seen = 0;
    std::vector<lmap::SharedBridge::MinimapTarget> blips;
    pumpFor(2.5, [&] { return bridge.takeMinimapTargets(seen, blips) && !blips.empty(); });
    CHECK(blips.size() == 5);  // the game draws them: they need neither the window nor the map's markers

    pumpFor(9.0);
    CHECK(g_attempts <= 6);  // a graphics device made every two seconds for nothing would be felt

    g_device = true;  // a device, but still no DirectComposition: Proton
    pumpFor(17.0, shown);
    CHECK(shown());  // it comes back by itself
    CHECK(g_compositionAsked > 0);
    CHECK(window && (GetWindowLongPtrW(window, GWL_EXSTYLE) & WS_EX_NOREDIRECTIONBITMAP) == 0);  // copied to it
    bridge.toggleMenuRequested = true;
    pumpFor(1.0, [&] { return bridge.menuOpen.load(); });
    CHECK(bridge.menuOpen && shown());
    pumpFor(0.2);  // let the thread finish taking the focus for the open menu

    // Alt+Tab out: the menu closes and hides, without taking the focus back from the other program
    const int refocusBefore = g_refocus.load();
    g_otherApp = true;
    pumpFor(1.0, [&] { return !bridge.menuOpen.load(); });
    CHECK(!bridge.menuOpen.load() && !shown());
    CHECK(g_refocus.load() == refocusBefore);
    g_otherApp = false;
    bridge.toggleMenuRequested = true;
    pumpFor(1.0, [&] { return bridge.menuOpen.load(); });
    CHECK(bridge.menuOpen.load() && shown());  // open again with the game in front

    overlay.stop();

    // With VISE's variant API, Mod icons must be game-owned even with Game blips disabled.
    // The HUD can then hide all of them without leaving a second layer behind.
    g_device = false;
    fs::copy(assets / "icons", base / "icons", fs::copy_options::recursive);
    if (argc > 2) {
        for (const auto* name : {"filters.txt", "progress.json"})
            fs::copy_file(fs::path(argv[2]) / name, base / name, fs::copy_options::overwrite_existing);
    }
    // Count the expected targets from the fixture's filters, independently of
    // the overlay selector. Seed a check when running without a progress file.
    std::set<uint64_t> expectedIds, expectedProgress;
    std::unordered_map<uint64_t, std::string> progressKeys;
    {
        const auto data = std::make_unique<lmap::MapDataStore>();
        CHECK(data->loadAll(base));
        const auto& ds = data->mapgenie;
        if (argc <= 2) {
            const auto first = std::find_if(ds.markers.begin(), ds.markers.end(), [&](const auto& m) {
                return data->shown(ds, m) && ds.categories[m.catIndex].ownRect.valid();
            });
            CHECK(first != ds.markers.end());
            if (first != ds.markers.end()) CHECK(data->markCollectedKeys({first->progressKey}) == 1);
        }
        for (const auto& key : data->progress.collected) expectedProgress.insert(std::hash<std::string>{}(key));
        for (const auto& marker : ds.markers) {
            if (!data->shown(ds, marker)) continue;
            if (marker.collectedCached && !ds.categories[marker.catIndex].ownRect.valid()) continue;
            const auto id = std::hash<std::string>{}(marker.progressKey);
            expectedIds.insert(id);
            progressKeys.emplace(id, marker.progressKey);
        }
    }
    const auto writeSettings = [&](bool showMap, const char* mode, int nearest) {
        std::ofstream(base / "LeonidaNativeMap.ini") << "[overlay]\nui_language=en\nsetup_done=1\nupdate_check=0\n"
            "playstation_hid=0\nshow_nearby_hud=0\noverlay_enabled=" << int(showMap) <<
            "\noffset_wx=1.17\noffset_wy=6.16\nsource=mapgenie\nminimap_mode=" << mode << "\nminimap_blips=" << nearest <<
            "\nminimap_blip_range=300\nminimap_icon_scale=0.73\nicon_set=game\n";
    };
    writeSettings(false, "mod", 0);
    lmap::SharedBridge modBridge;
    lmap::BlipTracker testTracker;
    modBridge.liveTracker = &testTracker;
    modBridge.liveSupported = true;
    modBridge.viseIcons = true;
    tel.wx = -2921.0;  // Key Lento, near several categories with atlas icons
    tel.wy = -6307.0;
    modBridge.updateTelemetry(tel);
    lmap::OverlayWindow modOverlay;
    seen = 0;
    blips.clear();
    modOverlay.start(wc.hInstance, base, &modBridge);
    bool world = false;
    pumpFor(5.0, [&] { return modBridge.takeMinimapTargets(seen, blips, &world) && !blips.empty(); });
    CHECK(world && blips.size() > 40);
    {
        std::lock_guard lock(modBridge.liveMapMtx);
        CHECK(!modBridge.liveView.visible && modBridge.liveView.dx == 1.17 && modBridge.liveView.dy == 6.16);
        CHECK(!modBridge.liveView.showCollected && modBridge.liveView.fade == 0);
        CHECK(modBridge.liveView.scale == 0.73f);
        CHECK(std::set<uint64_t>(modBridge.liveCollected.begin(), modBridge.liveCollected.end()) == expectedProgress);
    }
    std::set<std::string> sprites;
    std::set<uint64_t> ids;
    size_t distant = 0, missing = 0, checked = 0;
    for (const auto& t : blips) {
        if (expectedProgress.contains(t.markerId)) {
            ++checked;
            CHECK(t.live && t.icon);
        } else {
            CHECK(checked == 0);  // uncollected first when the game is low on slots
        }
        if (t.icon) CHECK(t.live && t.wx == t.baseX + 1.17 && t.wy == t.baseY + 6.16);
        if (std::hypot(t.wx - tel.wx, t.wy - tel.wy) > 350.) ++distant;
        ids.insert(t.markerId);
        if (t.icon && !t.iconName.empty()) sprites.insert(t.iconName);
        else ++missing;
        CHECK(t.family && t.family->initial == 4 && t.family->cells[4] == t.icon);
        if (t.family) for (const auto& pixels : t.family->cells)
            CHECK(pixels && !pixels->rgba.empty());
    }
    CHECK(distant > 0 && ids.size() == blips.size());
    CHECK(ids == expectedIds);
    if (argc <= 2) CHECK(checked == 1);
    std::printf("World targets: %zu uncollected, %zu retained checks, %zu keys in progress\n",
                blips.size() - checked, checked, expectedProgress.size());
    std::printf("World targets: %zu distinct, %zu beyond 350 m, %zu sprite names, %zu without artwork\n",
                ids.size(), distant, sprites.size(), missing);
    CHECK(!modBridge.minimapIcons.load());
    CHECK(std::any_of(blips.begin(), blips.end(), [](const auto& t) {
        return t.icon && !t.icon->rgba.empty() &&
               (t.iconName.rfind("leonida_game_", 0) == 0 || t.iconName.rfind("leonida_cell_", 0) == 0);
    }));
    modOverlay.stop();
    if (failures == 0) std::printf("[PASS] VISE Mod icons use game targets with selected artwork and scale, no overlay pins\n");

    // Pick an area with enough pins to distinguish the two count settings.
    // Prefer a collected origin so the nearest result must exclude that pin.
    using Target = lmap::SharedBridge::MinimapTarget;
    const Target *cluster = nullptr, *east = nullptr;
    size_t density = 0;
    for (const auto& pin : blips) {
        if (expectedProgress.contains(pin.markerId)) continue;
        if (!east || pin.baseX > east->baseX) east = &pin;
    }
    for (const bool atCollected : {true, false}) {
        for (const auto& origin : blips) {
            if (density > 40) break;
            if (expectedProgress.contains(origin.markerId) != atCollected) continue;
            size_t gameCount = 0, modCount = 0;
            for (const auto& pin : blips) {
                if (expectedProgress.contains(pin.markerId)) continue;
                const double dx = pin.baseX - origin.baseX, dy = pin.baseY - origin.baseY;
                if (dx * dx + dy * dy <= 300. * 300.) ++gameCount;
                if ((dx + 1.17) * (dx + 1.17) + (dy + 6.16) * (dy + 6.16) <= 350. * 350.) ++modCount;
            }
            if (gameCount > 10 && modCount > density) {
                cluster = &origin;
                density = modCount;
            }
        }
    }
    CHECK(cluster && east);
    // Rank by the original world coordinates and progress key, independently
    // of the overlay selector. Only Mod uses the calibration offsets.
    const auto expectedNear = [&](double x, double y, bool mod, double range, size_t count) {
        std::vector<std::pair<double, std::string>> ranked;
        x -= mod ? 1.17 : 0.;
        y -= mod ? 6.16 : 0.;
        for (const auto& pin : blips) {
            if (expectedProgress.contains(pin.markerId)) continue;
            const double distance = std::hypot(pin.baseX - x, pin.baseY - y);
            if (distance <= range) ranked.emplace_back(distance, progressKeys.at(pin.markerId));
        }
        std::sort(ranked.begin(), ranked.end());
        std::set<uint64_t> expected;
        for (size_t i = 0; i < std::min(count, ranked.size()); ++i)
            expected.insert(std::hash<std::string>{}(ranked[i].second));
        return expected;
    };
    const auto checkRadar = [&](bool showMap, const char* mode, int nearest, size_t expectedCount, bool boundary) {
        const bool mod = std::string(mode) == "mod";
        const double range = mod && showMap ? 350. : 300.;
        writeSettings(showMap, mode, nearest);
        auto radar = std::make_unique<lmap::SharedBridge>();
        radar->liveTracker = &testTracker;
        radar->liveSupported = true;
        radar->viseIcons = true;
        auto player = tel;
        player.wx = cluster->baseX;
        player.wy = cluster->baseY;
        ++player.tickCount;
        radar->updateTelemetry(player);
        auto test = std::make_unique<lmap::OverlayWindow>();
        test->start(wc.hInstance, base, radar.get());
        uint64_t version = 0;
        std::vector<Target> retained;
        bool worldPublished = false;
        pumpFor(5.0, [&] { return radar->takeMinimapTargets(version, retained, &worldPublished) && !retained.empty(); });
        // Even Off retains the full pause-map pool, independently of the HUD.
        CHECK(worldPublished && retained.size() == expectedIds.size());
        CHECK(!radar->minimapIcons.load());
        const auto verifySelection = [&] {
            const auto expected = expectedNear(player.wx, player.wy, mod, range, expectedCount);
            const auto matches = [&] {
                std::lock_guard lock(radar->liveMapMtx);
                return std::set<uint64_t>(radar->liveNearest.begin(), radar->liveNearest.end()) == expected;
            };
            pumpFor(3.0, [&] {
                ++player.tickCount;
                radar->updateTelemetry(player);
                return matches();
            });
            CHECK(matches());
            std::lock_guard lock(radar->liveMapMtx);
            CHECK(!radar->liveView.visible);  // the pause map is closed
            if (expectedCount) {
                CHECK(radar->liveView.dx == (mod ? 1.17 : 0.));
                CHECK(radar->liveView.dy == (mod ? 6.16 : 0.));
                CHECK(radar->liveView.scale == (mod ? 0.73f : 1.f));
            }
            return expected;
        };
        const auto initial = verifySelection();
        CHECK(initial.size() == (mod && showMap ? std::min(expectedCount, density) : expectedCount));
        if (mod && !showMap && nearest > 0) {
            // The game stops sending player ticks in pause. The hidden overlay
            // must still leave the configured nearest uncollected pins alive.
            pumpFor(0.55);
            std::lock_guard lock(radar->liveMapMtx);
            CHECK(std::set<uint64_t>(radar->liveNearest.begin(), radar->liveNearest.end()) == initial);
        }
        if (boundary) {
            // Half a metre inside and outside the easternmost uncollected
            // marker catches using the other mode's range or calibration.
            player.wx = east->baseX + (mod ? 1.17 : 0.) + range - .5;
            player.wy = east->baseY + (mod ? 6.16 : 0.);
            CHECK(verifySelection().contains(east->markerId));
            player.wx += 1.;
            CHECK(verifySelection().empty());
        }
        test->stop();
    };
    if (cluster && east) {
        for (const bool showMap : {false, true}) {
            checkRadar(showMap, "game", 5, 5, false);
            checkRadar(showMap, "game", 10, 10, !showMap);
            checkRadar(showMap, "game", 0, 0, false);
            checkRadar(showMap, "mod", 0, showMap ? 40 : 0, showMap);
            checkRadar(showMap, "mod", 5, showMap ? 40 : 5, !showMap);
            checkRadar(showMap, "mod", 10, showMap ? 40 : 10, false);
            checkRadar(showMap, "off", 10, 0, false);
        }
    }
    if (failures == 0) std::puts("[PASS] Hidden overlay retains configured nearest Mod icons through pause, normal Mod, Game and Off selections preserved");
    DestroyWindow(g_game);
    std::error_code ec;
    fs::remove_all(base, ec);
    if (failures == 0) std::printf("[PASS] No graphics: no window, no menu, blips kept; without DirectComposition the picture is copied\n");
    return failures ? 1 : 0;
}
