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
#include "../src/menu_mouse.h"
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

// Another mod on the menu's window, as the keyboard and mouse one of #42
static WNDPROC g_menuProc = nullptr;
static std::atomic<int> g_spiedClicks{0}, g_spiedKept{0};
static LRESULT CALLBACK spyProc(HWND h, UINT msg, WPARAM w, LPARAM l) {
    if (msg == WM_LBUTTONDOWN || msg == WM_LBUTTONUP || msg == WM_MOUSEWHEEL) ++g_spiedClicks;
    if (msg == lmap::kMsgMenuMouse) ++g_spiedKept;
    return CallWindowProcW(g_menuProc, h, msg, w, l);
}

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

    if (window) {
        // A click kept from the game goes to the menu, not through a mod that listens to its window (#42)
        g_menuProc = reinterpret_cast<WNDPROC>(SetWindowLongPtrW(window, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(spyProc)));
        for (const UINT msg : {WM_LBUTTONDOWN, WM_LBUTTONUP, WM_MOUSEWHEEL}) SendMessageW(window, lmap::kMsgMenuMouse, 0, msg);
        CHECK(g_spiedKept == 3 && g_spiedClicks == 0);
        SetWindowLongPtrW(window, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(g_menuProc));
        if (g_spiedClicks == 0) std::puts("[PASS] A click kept from the game does not go through another mod on the menu's window");
    }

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

    // The Game pause map keeps its world targets while Mod icons use the minimap overlay.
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
    const auto writeSettings = [&](bool showMap, const char* mode, int nearest, bool overlay = false) {
        std::ofstream(base / "LeonidaNativeMap.ini") << "[overlay]\nui_language=en\nsetup_done=1\nupdate_check=0\n"
            "playstation_hid=0\nshow_nearby_hud=0\noverlay_enabled=" << int(showMap) <<
            "\noffset_wx=1.17\noffset_wy=6.16\nsource=mapgenie\nminimap_mode=" << mode << "\nminimap_blips=" << nearest <<
            "\nminimap_blip_range=300\nminimap_icon_scale=0.73\nicon_set=game\n"
            << (overlay ? "" : "pause_map_renderer=game\n");
    };
    writeSettings(true, "mod", 0);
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
    using PinPool = lmap::SharedBridge::PinPool;
    auto world = PinPool::Legacy;
    pumpFor(5.0, [&] { return modBridge.takeMinimapTargets(seen, blips, &world) && !blips.empty(); });
    CHECK(world == PinPool::World && blips.size() > 40);
    {
        std::lock_guard lock(modBridge.liveMapMtx);
        CHECK(modBridge.mapGenieDesigns == 93 && modBridge.categoryIcons.size() == 96);
        CHECK(!modBridge.liveView.visible && modBridge.liveNearest.empty());
        CHECK(modBridge.liveView.dx == 0. && modBridge.liveView.dy == 0.);
        CHECK(!modBridge.liveView.showCollected && modBridge.liveView.fade == 0);
        CHECK(modBridge.liveView.scale == 1.f);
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
        if (t.icon) CHECK(t.live && t.wx == t.baseX && t.wy == t.baseY);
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
    CHECK(modBridge.minimapIcons.load());
    CHECK(std::any_of(blips.begin(), blips.end(), [](const auto& t) {
        return t.icon && !t.icon->rgba.empty() &&
               (t.iconName.rfind("leonida_game_", 0) == 0 || t.iconName.rfind("leonida_cell_", 0) == 0);
    }));
    modOverlay.stop();
    if (failures == 0) std::puts("[PASS] Game pause map keeps its world targets with Mod minimap icons and zero native HUD blips");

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
            size_t gameCount = 0;
            for (const auto& pin : blips) {
                if (expectedProgress.contains(pin.markerId)) continue;
                const double dx = pin.baseX - origin.baseX, dy = pin.baseY - origin.baseY;
                if (dx * dx + dy * dy <= 300. * 300.) ++gameCount;
            }
            if (gameCount > 10 && gameCount > density) {
                cluster = &origin;
                density = gameCount;
            }
        }
    }
    CHECK(cluster && east);
    // Native blips use the original coordinates, independent of overlay calibration.
    const auto expectedNear = [&](double x, double y, size_t count) {
        std::set<uint64_t> expected;
        if (!count) return expected;
        std::vector<std::pair<double, std::string>> ranked;
        for (const auto& pin : blips) {
            if (expectedProgress.contains(pin.markerId)) continue;
            const double distance = std::hypot(pin.baseX - x, pin.baseY - y);
            if (distance <= 300.) ranked.emplace_back(distance, progressKeys.at(pin.markerId));
        }
        std::sort(ranked.begin(), ranked.end());
        for (size_t i = 0; i < std::min(count, ranked.size()); ++i)
            expected.insert(std::hash<std::string>{}(ranked[i].second));
        return expected;
    };
    const auto checkNoCatalog = [&](const lmap::SharedBridge& state) {
        CHECK(state.categoryIcons.empty() && state.mapGenieDesigns == 0);
        CHECK(state.liveNearest.empty() && !state.livePending.load());
    };
    const auto checkIndividualIcons = [&](const std::vector<Target>& targets) {
        std::unordered_map<std::string, const lmap::IconPixels*> pictures;
        std::set<uint64_t> markers;
        for (const auto& t : targets) {
            CHECK(!t.live && !t.family && t.icon && !t.icon->rgba.empty() && !t.iconName.empty());
            CHECK(markers.insert(t.markerId).second);
            const auto picture = pictures.emplace(t.iconName, t.icon.get()).first;
            CHECK(picture->second == t.icon.get());  // one cut per distinct atlas cell
        }
    };
    const auto checkRadar = [&](bool showMap, const char* mode, int nearest, bool boundary,
                                bool overlay = false) {
        const bool modIcons = std::string(mode) == "mod" && showMap;
        const size_t expectedCount = std::string(mode) == "game" ? nearest : 0;
        writeSettings(showMap, mode, nearest, overlay);  // omitting the key must select Overlay
        auto radar = std::make_unique<lmap::SharedBridge>();
        radar->liveTracker = &testTracker;
        radar->liveSupported = true;
        radar->viseIcons = true;
        // A disabled minimap may publish nothing. Require a completed mode selection.
        radar->minimapIcons = !modIcons;
        auto player = tel;
        player.wx = cluster->baseX;
        player.wy = cluster->baseY;
        ++player.tickCount;
        radar->updateTelemetry(player);
        auto test = std::make_unique<lmap::OverlayWindow>();
        test->start(wc.hInstance, base, radar.get());
        uint64_t version = 0;
        std::vector<Target> retained;
        auto published = PinPool::Legacy;
        pumpFor(5.0, [&] {
            ++player.tickCount;
            radar->updateTelemetry(player);
            if (overlay && !expectedCount) return radar->minimapIcons.load() == modIcons;
            return radar->takeMinimapTargets(version, retained, &published);
        });
        CHECK(radar->minimapIcons.load() == modIcons);
        if (overlay) {
            if (expectedCount) CHECK(version != 0);
            CHECK(published == PinPool::Legacy);
            checkIndividualIcons(retained);
            if (expectedCount == 20) {
                std::set<std::string> designs;
                for (const auto& t : retained) designs.insert(t.iconName);
                CHECK(!designs.empty() && designs.size() <= 20);
                std::printf("Overlay pause map: %zu Game minimap blips, %zu distinct icons, no world catalog\n",
                            retained.size(), designs.size());
            }
        } else if (!showMap) {
            CHECK(published == PinPool::Radar);
            const auto want = expectedNear(player.wx, player.wy, expectedCount);
            std::set<uint64_t> actual;
            for (const auto& pin : retained) {
                CHECK(pin.live && pin.icon && pin.family);
                actual.insert(pin.markerId);
            }
            CHECK(actual == want && retained.size() == want.size());
            std::lock_guard lock(radar->liveMapMtx);
            CHECK(radar->categoryIcons.size() == 96);
        } else {
            // An enabled Game map is independent of the HUD icon count.
            CHECK(published == PinPool::World && retained.size() == expectedIds.size());
        }
        const auto verifySelection = [&] {
            const auto expected = expectedNear(player.wx, player.wy, expectedCount);
            const auto matches = [&] {
                if (overlay) {
                    radar->takeMinimapTargets(version, retained, &published);
                    std::set<uint64_t> actual;
                    for (const auto& t : retained) actual.insert(t.markerId);
                    return published == PinPool::Legacy && retained.size() == expected.size() && actual == expected;
                }
                std::lock_guard lock(radar->liveMapMtx);
                return std::set<uint64_t>(radar->liveNearest.begin(), radar->liveNearest.end()) == expected;
            };
            pumpFor(3.0, [&] {
                ++player.tickCount;
                radar->updateTelemetry(player);
                return matches();
            });
            CHECK(matches());
            if (overlay) checkIndividualIcons(retained);
            std::lock_guard lock(radar->liveMapMtx);
            CHECK(!radar->liveView.visible);  // the pause map is closed
            CHECK(radar->liveView.dx == 0. && radar->liveView.dy == 0.);
            CHECK(radar->liveView.scale == 1.f);
            return expected;
        };
        CHECK(verifySelection().size() == expectedCount);
        if (!showMap && std::string(mode) == "mod" && nearest > 0) {
            // Stopping player ticks in pause must not revive the saved Game blip count.
            pumpFor(0.55);
            std::lock_guard lock(radar->liveMapMtx);
            CHECK(radar->liveNearest.empty() && !radar->minimapIcons.load());
        }
        if (boundary) {
            // Half a metre inside and outside the easternmost uncollected
            // marker catches using the other mode's range or calibration.
            player.wx = east->baseX + 300. - .5;
            player.wy = east->baseY;
            CHECK(verifySelection().contains(east->markerId));
            player.wx += 1.;
            CHECK(verifySelection().empty());
            if (!overlay && !showMap) {
                pumpFor(2.0, [&] {
                    ++player.tickCount;
                    radar->updateTelemetry(player);
                    return radar->takeMinimapTargets(version, retained, &published) && retained.empty();
                });
                CHECK(published == PinPool::Radar && retained.empty());
            }
        }
        test->stop();
        if (overlay) {
            checkNoCatalog(*radar);
            if (!expectedCount) {
                radar->takeMinimapTargets(version, retained, &published);
                CHECK(published == PinPool::Legacy && retained.empty());
            }
        }
    };
    if (cluster && east) {
        for (const bool showMap : {false, true}) {
            checkRadar(showMap, "game", 5, false);
            checkRadar(showMap, "game", 10, true);
            checkRadar(showMap, "game", 0, false);
            checkRadar(showMap, "mod", 0, false);
            checkRadar(showMap, "mod", 5, false);
            checkRadar(showMap, "mod", 10, false);
            checkRadar(showMap, "off", 10, false);
        }
        checkRadar(true, "game", 5, true, true);
        checkRadar(true, "game", 20, false, true);
        checkRadar(false, "game", 10, true, true);
        checkRadar(true, "game", 0, false, true);
        checkRadar(true, "mod", 5, false, true);
        checkRadar(false, "mod", 5, false, true);
        checkRadar(true, "off", 10, false, true);
        if (!failures) std::puts("[PASS] Overlay keeps the world catalog empty and requests individual icons only for nearby Game blips");
    }
    if (failures == 0) std::puts("[PASS] Mod minimap follows the overlay switch independently of the pause renderer and saved blip count");
    // Start with an older Merged setting. In English 1.47 migrates it to
    // MapGenie. Chinese keeps all three source choices.
    const auto checkSource = [&](const char* language, const char* setting, lmap::MapSource source,
                                 size_t markers, size_t designs) {
        auto data = std::make_unique<lmap::MapDataStore>();
        CHECK(data->loadAll(base));
        data->applyMarkerLanguage(base / "data", language);
        data->syncTwins(false);
        data->mapgenie.setAllCategories(true);
        data->gamersky.setAllCategories(true);
        CHECK(data->saveFilters(base / "filters.txt"));
        auto player = tel;
        player.wx = cluster->baseX;
        player.wy = cluster->baseY;
        std::vector<lmap::MapDataStore::NearbyMarker> full, nearest;
        data->worldBlips(source, player.wx, player.wy, full, true);
        data->nearestUncollected(source, player.wx, player.wy, 300., 5, nearest);
        CHECK(full.size() == markers && nearest.size() == 5);
        enum class Scenario { Overlay, Game, Empty };
        for (const auto scenario : {Scenario::Overlay, Scenario::Game, Scenario::Empty}) {
            const bool game = scenario != Scenario::Overlay;
            if (scenario == Scenario::Empty) {
                data->mapgenie.setAllCategories(false);
                data->gamersky.setAllCategories(false);
                CHECK(data->saveFilters(base / "filters.txt"));
                full.clear();
            }
            std::ofstream(base / "LeonidaNativeMap.ini")
                << "[overlay]\nui_language=" << language << "\nsetup_done=1\nupdate_check=0\nplaystation_hid=0\n"
                   "source=" << setting << "\noverlay_enabled=1\nhide_collected=0\nminimap_mode=game\nminimap_blips=5\n"
                   "minimap_blip_range=300\npause_map_renderer=" << (game ? "game" : "overlay") << '\n';
            auto queue = std::make_unique<lmap::SharedBridge>();
            queue->liveTracker = &testTracker;
            queue->liveSupported = true;
            queue->viseIcons = true;
            queue->updateTelemetry(player);
            auto testWindow = std::make_unique<lmap::OverlayWindow>();
            testWindow->start(wc.hInstance, base, queue.get());
            std::vector<Target> targets;
            auto list = PinPool::Legacy;
            uint64_t version = 0;
            pumpFor(5., [&] {
                ++player.tickCount;
                queue->updateTelemetry(player);
                return queue->takeMinimapTargets(version, targets, &list);
            });
            testWindow->stop();
            CHECK(version != 0);
            if (game) {
                CHECK(queue->mapGenieDesigns == 93 && queue->categoryIcons.size() == 96);
            } else {
                checkNoCatalog(*queue);
                checkIndividualIcons(targets);
            }
            CHECK(testWindow->config().source == source);
            CHECK(list == (game ? PinPool::World : PinPool::Legacy));
            const auto& wanted = game ? full : nearest;
            CHECK(targets.size() == wanted.size());
            std::set<std::string> icons;
            for (size_t i = 0; i < std::min(targets.size(), wanted.size()); ++i) {
                CHECK(targets[i].live == game);
                icons.insert(targets[i].iconName);
                CHECK(targets[i].markerId == std::hash<std::string>{}(wanted[i].progressKey));
            }
            if (scenario == Scenario::Game) CHECK(icons.size() == designs);
            const auto budget = queue->liveBudget(list, {3300, 730}, 0);
            CHECK(queue->worldAllowance.load() == 2020);
            CHECK(budget.fit(targets, 0, false) == std::min<size_t>(wanted.size(), 2020));
            if (!failures) std::printf("[PASS] %s source=%s, %s sends %zu eligible targets with %zu designs\n",
                                      language, setting, game ? "Game" : "Overlay", targets.size(), icons.size());
        }
    };
    if (cluster) {
        checkSource("en", "both", lmap::MapSource::MapGenie, 7696, 93);
        checkSource("zh", "gamersky", lmap::MapSource::Gamersky, 4646, 76);
        checkSource("zh", "both", lmap::MapSource::Both, 12342, 96);
    }
    DestroyWindow(g_game);
    std::error_code ec;
    fs::remove_all(base, ec);
    if (failures == 0) std::printf("[PASS] No graphics: no window, no menu, blips kept; without DirectComposition the picture is copied\n");
    return failures ? 1 : 0;
}
