#include <windows.h>
#include <d3d11.h>
#include <d2d1_1.h>
#include <wincodec.h>
#include <wrl/client.h>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <functional>
#include <limits>
#include <set>
#include <tuple>
#include <unordered_set>
#include <utility>
#include <vector>
#include <algorithm>
#include <memory>
#include <atomic>
#include <thread>
#include "../src/menu_mouse.h"
#include "../src/box_watch.h"
#include "../src/opened_list.h"
#include "../src/loot_markers.h"
#include "../src/rare_vehicles.h"
#include "../src/game_sync.h"
#include "../src/ui_strings.h"
#include "../src/json_mini.h"
#include <sstream>
#include "../src/app_state.h"
#include "../src/input_controller.h"
#include "../src/minimap_cam.h"
#include "../src/key_conflicts.h"
#include "../src/game_build.h"
#include "../src/native_map_cam.h"
#include "../src/vise_icons.h"
#include "../src/vise_link.h"
#include "../src/route_plan.h"
#include "../src/pad_menu.h"
#include "../src/search_circle.h"
#include "../src/tile_manager.h"
#include "../src/collect_notice.h"
#include "../src/overlay_style.h"
#include "../src/reshade.h"
#include "../src/pin_sprites.h"
#include "../src/blip_text.h"
#include "../src/gps_route.h"
#include "../src/redraw_gate.h"
#include "../src/safe_file.h"
#include "../src/single_instance.h"
#include "../src/tile_manager.h"
#include "../src/setup_guide.h"
#include "../src/teleport_plan.h"
#include "../src/family_cooldowns.h"
#include "../src/runtime_3d_refine.h"
#include "../src/object_pool_scan.h"
#include "../src/update_check.h"
#include "../src/todo_line.h"
#include "../src/ui_renderer.h"
#include "../src/vicehook_dyn.h"

#define CHECK(expr) do { \
    if (!(expr)) { \
        std::fprintf(stderr, "[FAIL] Line %d: %s\n", __LINE__, #expr); \
        return 1; \
    } \
} while (0)

// Nine visible categories on a 3840 x 2160 UI canvas, before the outer border.
static constexpr lmap::MapPanelRect kCategoryColumn{38.f / 3840, 220.f / 2160, 186.f / 3840, 1244.f / 2160};
static constexpr lmap::MapPanels kCompactMenu{{}, {}, {}, kCategoryColumn};

// With LEONIDA_SHOTS=<folder>, what was drawn is saved there as PNG, to be looked at.
static void saveShot(ID2D1DeviceContext* dc, ID2D1Bitmap1* from, const std::string& name) {
    const char* dir = std::getenv("LEONIDA_SHOTS");
    if (!dir) return;
    const D2D1_SIZE_U size = from->GetPixelSize();
    Microsoft::WRL::ComPtr<ID2D1Bitmap1> copy;
    const auto props = D2D1::BitmapProperties1(D2D1_BITMAP_OPTIONS_CPU_READ | D2D1_BITMAP_OPTIONS_CANNOT_DRAW, from->GetPixelFormat());
    D2D1_MAPPED_RECT map{};
    if (FAILED(dc->CreateBitmap(size, nullptr, 0, props, &copy)) || FAILED(copy->CopyFromBitmap(nullptr, from, nullptr)) ||
        FAILED(copy->Map(D2D1_MAP_OPTIONS_READ, &map))) return;
    Microsoft::WRL::ComPtr<IWICImagingFactory> wic;
    Microsoft::WRL::ComPtr<IWICStream> stream;
    Microsoft::WRL::ComPtr<IWICBitmapEncoder> encoder;
    Microsoft::WRL::ComPtr<IWICBitmapFrameEncode> frame;
    WICPixelFormatGUID format = GUID_WICPixelFormat32bppBGRA;
    const auto path = std::filesystem::u8path(dir) / (name + ".png");
    if (SUCCEEDED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&wic))) &&
        SUCCEEDED(wic->CreateStream(&stream)) && SUCCEEDED(stream->InitializeFromFilename(path.c_str(), GENERIC_WRITE)) &&
        SUCCEEDED(wic->CreateEncoder(GUID_ContainerFormatPng, nullptr, &encoder)) &&
        SUCCEEDED(encoder->Initialize(stream.Get(), WICBitmapEncoderNoCache)) &&
        SUCCEEDED(encoder->CreateNewFrame(&frame, nullptr)) && SUCCEEDED(frame->Initialize(nullptr)) &&
        SUCCEEDED(frame->SetSize(size.width, size.height)) && SUCCEEDED(frame->SetPixelFormat(&format)) &&
        SUCCEEDED(frame->WritePixels(size.height, map.pitch, map.pitch * size.height, map.bits))) {
        frame->Commit();
        encoder->Commit();
    }
    copy->Unmap();
}

// A stand-in for VISE's game UI table: what the mod asks of it, and what it answers.
namespace fakevise {
std::vector<std::string> calls;
std::vector<float> styleScales;  // 0 when the caller leaves the size to the game
bool rejectScale = false;
vise_status_t spriteAnswer = VISE_OK;
vise_status_t styleAnswer = VISE_OK;
std::string refuseName;  // out of names from this one on
uint32_t next = 0x4D535052u;
vise_status_t VISE_CALL spriteAdd(void*, const vise_gameui_map_sprite_v1* s, uint32_t* out) {
    calls.push_back(std::string("sprite+ ") + s->name + " " + std::to_string(s->width) + "x" + std::to_string(s->height) +
                    (s->rgba ? " rgba" : " none") + " shape" + std::to_string(s->shape));
    if (spriteAnswer != VISE_OK) return spriteAnswer;
    if (!refuseName.empty() && refuseName == s->name) return VISE_ERR_OUT_OF_MEMORY;
    *out = next++;
    return VISE_OK;
}
vise_status_t VISE_CALL spriteRemove(void*, uint32_t h) { calls.push_back("sprite- " + std::to_string(h)); return VISE_OK; }
uint32_t lastParentStyle = 0xDEADBEEFu;
vise_status_t VISE_CALL styleAdd(void*, const vise_gameui_map_style_v1* s, uint32_t* out) {
    lastParentStyle = s->parent_style;
    calls.push_back(std::string("style+ ") + s->name + " sprite " + std::to_string(s->sprite));
    const bool scaled = (s->flags & VISE_GAMEUI_MAP_STYLE_SCALE) != 0;
    styleScales.push_back(scaled ? s->scale : 0.0f);
    if (scaled && rejectScale) return VISE_ERR_NOT_SUPPORTED;
    if (styleAnswer != VISE_OK) return styleAnswer;
    *out = 0x10000000u + next++;
    return VISE_OK;
}
vise_status_t VISE_CALL styleRemove(void*, uint32_t h) { calls.push_back("style- " + std::to_string(h)); return VISE_OK; }
int ctxTag = 0;
int VISE_CALL getApi(void* out, uint32_t size) {
    vise_gameui_api_v1 api{};
    api.size = sizeof(api);
    api.version = VISE_GAMEUI_API_VERSION;
    api.available = 1;
    api.ctx = &ctxTag;
    api.map_sprite_add = spriteAdd;
    api.map_sprite_remove = spriteRemove;
    api.map_style_add = styleAdd;
    api.map_style_remove = styleRemove;
    std::memcpy(out, &api, std::min<size_t>(size, sizeof(api)));
    return 1;
}
int VISE_CALL getOldApi(void* out, uint32_t size) {  // a core whose table ends before the map calls
    getApi(out, size);
    reinterpret_cast<vise_gameui_api_v1*>(out)->size = static_cast<uint32_t>(offsetof(vise_gameui_api_v1, map_style_add));
    return 1;
}
int VISE_CALL getNoApi(void*, uint32_t) { return 0; }
}  // namespace fakevise

// VISE on PengVIn: its table comes by message, and goes through a gate closed at shutdown (vise_link.h)
// Apart from main, whose locals nearly fill the stack.
int testViseLink() {
    vise_gameui_api_v1 table{};
    fakevise::getApi(&table, sizeof(table));
    const auto message = [](const void* api) {
        char buf[96];
        std::snprintf(buf, sizeof(buf), "{\"api\":\"0x%llx\",\"ticks\":\"0x10\"}",
                      static_cast<unsigned long long>(reinterpret_cast<uintptr_t>(api)));
        return std::string(buf);
    };
    CHECK(lmap::viseTableAddress(message(&table)) == reinterpret_cast<uintptr_t>(&table));
    CHECK(lmap::viseTableAddress("{ \"ticks\": \"0x10\", \"api\": \"0x7F00\" }") == 0x7F00);
    for (const char* bad : {"", "{}", "{\"api\"", "{\"api\":", "{\"api\":12}", "{\"api\":\"0x\"}", "{\"api\":\"0x7f00", "{\"api\":\"7f00\"}",
                            "{\"api\":\"0x7g00\"}", "{\"api\":\"0x7f01\"}", "{\"api\":\"0x0\"}", "{\"api\":\"0x10000000000000000\"}"}) {
        CHECK(lmap::viseTableAddress(bad) == 0);
    }

    static lmap::ViseLink link;
    const auto get = +[](void* out, uint32_t size) -> int { return link.copyTable(out, size); };
    lmap::ViseMapIcons early;
    CHECK(!link.open() && !early.attachTo(get));  // VISE has not answered
    CHECK(!link.onReady("{}") && !link.open());
    vise_gameui_api_v1 old = table;  // a VISE from before the map calls, then one without them
    old.size = static_cast<uint32_t>(offsetof(vise_gameui_api_v1, map_style_add));
    CHECK(!link.onReady(message(&old)) && !link.open());
    old = table;
    old.map_sprite_add = nullptr;
    CHECK(!link.onReady(message(&old)) && !link.open());

    CHECK(link.onReady(message(&table)) && link.open() && !link.onReady(message(&table)));
    lmap::ViseMapIcons icons;
    lmap::IconPixels cell;
    cell.width = cell.height = 1;
    cell.rgba.assign(4, 255);
    fakevise::calls.clear();
    CHECK(icons.attachTo(get) && icons.styleFor("linked", cell) != 0);
    CHECK(fakevise::calls.size() == 2 && fakevise::calls[0].rfind("sprite+ leonida_icon_00", 0) == 0);
    icons.releaseAll();
    CHECK(fakevise::calls.size() == 4);

    // Closed: VISE may be gone, nothing reaches it any more, and a late message does not open it again
    CHECK(icons.styleFor("again", cell) != 0);
    fakevise::calls.clear();
    link.close();
    CHECK(icons.styleFor("late", cell) == 0);
    icons.releaseAll();
    CHECK(fakevise::calls.empty() && !link.onReady(message(&table)) && !link.open());
    std::printf("[PASS] VISE on PengVIn: table taken from its message, used through a gate, never called after closing\n");
    return 0;
}

// Themes changed one after the other: VISE never gives a name back, so the mod's names take other pictures.
int testViseThemes() {
    lmap::ViseMapIcons icons;
    lmap::IconPixels cell;
    cell.width = cell.height = 1;
    cell.rgba.assign(4, 255);
    CHECK(icons.attachTo(fakevise::getApi) && !icons.nativeVariants());
    const auto free = [](uint32_t) { return false; };
    fakevise::calls.clear();
    const char* themes[] = {"neon", "arcade", "stickers", "ember"};
    for (const char* theme : themes)
        for (int i = 0; i < 25; ++i) CHECK(icons.styleFor(theme + std::to_string(i), cell, free) != 0);
    CHECK(icons.namesUsed() == lmap::ViseMapIcons::kMaxNames);
    std::unordered_set<std::string> names;
    for (const auto& c : fakevise::calls)
        if (c.rfind("sprite+ ", 0) == 0) names.insert(c.substr(8, c.find(' ', 8) - 8));
    CHECK(names.size() == static_cast<size_t>(lmap::ViseMapIcons::kMaxNames));

    // A name still drawn by a blip keeps its picture; with every name so, the game's icon stands in, for now only
    const uint32_t shown = icons.styleFor("ember0", cell, free);
    for (int i = 0; i < 60; ++i)
        CHECK(icons.styleFor("other" + std::to_string(i), cell, [&](uint32_t s) { return s == shown; }) != shown);
    CHECK(icons.styleFor("ember0", cell, free) == shown);
    CHECK(icons.styleFor("waits", cell, [](uint32_t) { return true; }) == 0 && !icons.lastError().empty());
    CHECK(icons.styleFor("waits", cell, free) != 0);
    icons.releaseAll();

    // VISE keeps every picture it made: back to a theme, an icon goes back to the name it had
    for (int i = 0; i < lmap::ViseMapIcons::kMaxNames; ++i) icons.styleFor("a" + std::to_string(i), cell, free);
    for (int i = 0; i < lmap::ViseMapIcons::kMaxNames; ++i) icons.styleFor("b" + std::to_string(i), cell, free);
    const int made = icons.picturesMade();
    CHECK(made == 2 * lmap::ViseMapIcons::kMaxNames);
    for (int i = lmap::ViseMapIcons::kMaxNames - 1; i >= 0; --i) CHECK(icons.styleFor("a" + std::to_string(i), cell, free) != 0);
    CHECK(icons.picturesMade() == made);
    // and it makes no more than its share of them
    for (int i = 0; i < 400; ++i) icons.styleFor("c" + std::to_string(i), cell, free);
    CHECK(icons.picturesMade() == lmap::ViseMapIcons::kMaxPictures && icons.styleFor("a5", cell, free) != 0);
    icons.releaseAll();

    // No name left in VISE for the mod: it goes on with those it has
    CHECK(icons.styleFor("first", cell, free) != 0);
    fakevise::refuseName = "leonida_icon_01";
    CHECK(icons.styleFor("second", cell, free) != 0 && icons.namesUsed() == 1);
    fakevise::refuseName.clear();
    icons.releaseAll();
    std::printf("[PASS] VISE: every theme's icons shown, one theme after the other, within the same names\n");
    return 0;
}

static int checkHiddenHover(lmap::OverlayAppState& st, const lmap::PlayerTelemetry& tel,
                            lmap::MarkerRef pinned, lmap::MarkerRef other) {
    lmap::TeleportRequest tp;
    lmap::InputController toggle;
    lmap::SharedBridge commands;
    const auto hits = st.visiblePins;
    st.menuOpen = false;
    toggle.onMouseMove(st, 900.f, 400.f);
    CHECK(st.hoveredMarker == other && st.activeDetailMarker() == other);
    st.mapPadHolding = 1;
    st.mapPadProgress = .5f;
    commands.toggleOverlayRequested = true;
    commands.quickTeleportRequested = true;
    toggle.updateFrame(st, commands, tel, nullptr, 96.f, .016);
    CHECK(!st.cfg.overlayEnabled && !st.hoveredMarker.valid() && st.visiblePins.empty());
    CHECK(!st.mapPadHolding && !st.mapPadProgress && !commands.takeTeleport(tp));
    st.visiblePins = hits;  // queued input before the next draw
    st.menuOpen = true;
    toggle.onMouseMove(st, 900.f, 400.f);
    toggle.onLButtonDown(st, commands, tel, 900.f, 400.f);
    CHECK(!st.hoveredMarker.valid() && !st.pinnedMarker.valid());
    st.pinnedMarker = pinned;
    CHECK(st.activeDetailMarker() == pinned);
    st.menuOpen = false;
    CHECK(!st.activeDetailMarker().valid());
    st.pinnedMarker = {};
    st.menuOpen = true;
    toggle.onKeyDown(st, commands, tel, st.cfg.overlayToggleKey);
    CHECK(st.cfg.overlayEnabled);
    const bool hid = st.cfg.hideCollected;  // the player's own key for the found markers (#50), the menu open as well
    st.cfg.setKey(lmap::KeyAction::HideFound, 'J');
    toggle.onKeyDown(st, commands, tel, 'J');
    CHECK(st.cfg.hideCollected != hid);
    toggle.onKeyDown(st, commands, tel, 'J');
    CHECK(st.cfg.hideCollected == hid);
    st.cfg.setKey(lmap::KeyAction::HideFound, 0);
    toggle.onMouseMove(st, 900.f, 400.f);
    CHECK(st.hoveredMarker == other);
    st.hoveredMarker = {};
    std::puts("[PASS] Overlay OFF clears hover, clicks and controller holds without losing menu selections");
    return 0;
}

static int verifyCategoryCatalog(const std::filesystem::path& assetsDir) {
    auto source = std::make_unique<lmap::MapDataStore>();
    CHECK(source->loadAll(assetsDir));
    CHECK(source->mapgenie.categories.size() == 176);
    std::unordered_set<std::string> designs;
    for (const auto& cat : source->mapgenie.categories) {
        CHECK(!cat.nativeIcon.empty());
        designs.insert(cat.nativeIcon);
    }
    CHECK(designs.size() == 93);
    for (const auto& cat : source->gamersky.categories) {
        CHECK(!cat.nativeIcon.empty());
        designs.insert(cat.nativeIcon);
    }
    CHECK(designs.size() == 96);
    size_t emptyCount = 0, allCount = 0;
    source->mapgenie.setAllCategories(false);
    source->gamersky.setAllCategories(false);
    const auto empty = lmap::loadCategoryIcons(assetsDir, *source, 0, .92f, emptyCount);
    source->mapgenie.setAllCategories(true);
    source->gamersky.setAllCategories(true);
    const auto all = lmap::loadCategoryIcons(assetsDir, *source, 4, .92f, allCount);
    CHECK(emptyCount == 93 && allCount == 93 && empty.size() == 96 && all.size() == 96);
    for (size_t i = 0; i < all.size(); ++i) {
        CHECK(empty[i].first == all[i].first && designs.erase(all[i].first) == 1);
        for (int a = 0; a < lmap::IconFamily::sheets; ++a) {
            const auto& left = empty[i].second->cells[a];
            const auto& right = all[i].second->cells[a];
            CHECK(left && right && !left->rgba.empty() && left->rgba == right->rgba);
        }
    }
    CHECK(designs.empty());
    std::puts("[PASS] 176 MapGenie categories share 93 designs, identical artwork with zero or all selected across six sets");
    return 0;
}

int main(int argc, char** argv) {
    SetConsoleOutputCP(CP_UTF8);
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);

#ifdef LEONIDA_ASSETS_DIR
    std::filesystem::path assetsDir = std::filesystem::u8path(LEONIDA_ASSETS_DIR);
#else
    std::filesystem::path assetsDir = std::filesystem::current_path() / "assets";
#endif
    if (argc > 1 && argv[1] && argv[1][0]) {
        assetsDir = std::filesystem::u8path(argv[1]);
    }
    std::filesystem::path tmpIni = std::filesystem::temp_directory_path() / "leonidanativemap_test.ini";

    // VISE: the mod's own icons on the game's blips (vise_icons.h, icon_pixels.h)
    {
        // A 4x3 atlas, each pixel's red its x and green its y; the 2x2 cell at (1, 1)
        std::vector<uint8_t> atlas(4 * 3 * 4);
        for (int y = 0; y < 3; ++y)
            for (int x = 0; x < 4; ++x) {
                uint8_t* p = &atlas[(static_cast<size_t>(y) * 4 + x) * 4];
                p[0] = static_cast<uint8_t>(x); p[1] = static_cast<uint8_t>(y); p[2] = 7; p[3] = 255;
            }
        lmap::IconPixels cell;
        CHECK(lmap::cutIconPixels(atlas, 4, 3, 1, 1, 2, 2, cell));
        CHECK(cell.width == 2 && cell.height == 2 && cell.rgba.size() == 16);
        CHECK(cell.rgba[0] == 1 && cell.rgba[1] == 1 && cell.rgba[4] == 2 && cell.rgba[8] == 1 && cell.rgba[9] == 2);
        lmap::IconPixels none;
        CHECK(!lmap::cutIconPixels(atlas, 4, 3, 3, 2, 2, 2, none));   // past the edge
        CHECK(!lmap::cutIconPixels(atlas, 4, 3, 0, 0, 0, 2, none));   // empty
        CHECK(!lmap::cutIconPixels(atlas, 5, 3, 0, 0, 1, 1, none));   // pixels missing
        const std::string a = lmap::viseIconName("neon", "Safe");
        CHECK(a == lmap::viseIconName("neon", "Safe") && a != lmap::viseIconName("neon", "Safe ") &&
              a != lmap::viseIconName("arcade", "Safe") && a.rfind("leonida_neon_", 0) == 0 && a.size() < 64);

        // No VISE: nothing is made
        lmap::ViseMapIcons off;
        CHECK(!off.attachTo(nullptr) && !off.ready() && off.styleFor(a, cell) == 0);
        CHECK(!off.attachTo(fakevise::getNoApi) && !off.attachTo(fakevise::getOldApi) && !off.ready());

        // VISE there: one sprite and one style per name, made once, then released style first
        fakevise::calls.clear();
        lmap::ViseMapIcons icons;
        CHECK(icons.attachTo(fakevise::getApi) && icons.ready());
        const uint32_t s1 = icons.styleFor(a, cell);
        CHECK(s1 != 0 && icons.styleFor(a, cell) == s1 && icons.namesUsed() == 1);
        CHECK(fakevise::calls.size() == 2 && fakevise::calls[0] == "sprite+ leonida_icon_00 2x2 rgba shape0" &&
              fakevise::calls[1].rfind("style+ leonida_icon_00 sprite ", 0) == 0);
        CHECK(icons.styleFor("", cell) == 0 && icons.styleFor("x", lmap::IconPixels{}) == 0);
        // The names are VISE's to share: no more than kMaxNames of them
        for (int i = 0; i < lmap::ViseMapIcons::kMaxNames + 5; ++i) icons.styleFor("n" + std::to_string(i), cell);
        CHECK(icons.namesUsed() == lmap::ViseMapIcons::kMaxNames);
        fakevise::calls.clear();
        icons.releaseAll();
        CHECK(fakevise::calls.size() == 2u * lmap::ViseMapIcons::kMaxNames && fakevise::calls[0].rfind("style- ", 0) == 0 &&
              fakevise::calls[1].rfind("sprite- ", 0) == 0 && icons.namesUsed() == 0);

        // Resizing a live style retains a single sprite and releases the previous style.
        fakevise::calls.clear();
        fakevise::styleScales.clear();
        const auto liveStyle = [&](float scale) {
            return icons.styleForLive(a, cell, scale, [](uint32_t) { return false; });
        };
        const auto smallStyle = liveStyle(0.78f);
        CHECK(smallStyle != 0 && liveStyle(0.78f) == smallStyle && fakevise::calls.size() == 2);
        const auto normal = liveStyle(1.0f);
        CHECK(normal != 0 && liveStyle(1.0f) == normal && icons.namesUsed() == 1);
        CHECK(fakevise::styleScales.size() == 2 && fakevise::styleScales[0] == 0.78f && fakevise::styleScales[1] == 0.0f);
        CHECK(fakevise::calls.size() == 4 && fakevise::calls[1] == fakevise::calls[2] &&
              fakevise::calls[3] == "style- " + std::to_string(smallStyle));
        icons.releaseAll();
        CHECK(fakevise::calls.size() == 6 && fakevise::calls[4] == "style- " + std::to_string(normal) &&
              fakevise::calls[5].rfind("sprite- ", 0) == 0);

        // Without VISE sizing support the artwork stays on the native layer. Cache the fallback, too.
        fakevise::calls.clear();
        fakevise::styleScales.clear();
        fakevise::rejectScale = true;
        const auto fallback = liveStyle(0.78f);
        CHECK(fallback != 0 && icons.ready() && liveStyle(0.78f) == fallback);
        CHECK(fakevise::styleScales.size() == 2 && fakevise::styleScales[0] == 0.78f && fakevise::styleScales[1] == 0.0f);
        CHECK(fakevise::calls.size() == 3 && fakevise::calls[1] == fakevise::calls[2]);
        fakevise::rejectScale = false;
        icons.releaseAll();
        CHECK(fakevise::calls.size() == 5 && fakevise::calls[3] == "style- " + std::to_string(fallback) &&
              fakevise::calls[4].rfind("sprite- ", 0) == 0);

        // A refused style gives the sprite back, and the name is not asked for again
        fakevise::calls.clear();
        fakevise::styleAnswer = VISE_ERR_OUT_OF_MEMORY;
        CHECK(icons.styleFor("full", cell) == 0 && !icons.lastError().empty() && icons.ready());
        CHECK(fakevise::calls.size() == 3 && fakevise::calls[2].rfind("sprite- ", 0) == 0);
        CHECK(icons.styleFor("full", cell) == 0 && fakevise::calls.size() == 3);
        // Not ready yet (the game still loading): asked again next time
        fakevise::styleAnswer = VISE_OK;
        fakevise::spriteAnswer = VISE_ERR_UNAVAILABLE;
        CHECK(icons.styleFor("later", cell) == 0 && icons.ready());
        fakevise::spriteAnswer = VISE_OK;
        CHECK(icons.styleFor("later", cell) != 0);
        // VISE without its map surfaces: off for the session
        fakevise::spriteAnswer = VISE_ERR_NOT_SUPPORTED;
        CHECK(icons.styleFor("never", cell) == 0 && !icons.ready() && icons.styleFor("later", cell) == 0);
        fakevise::spriteAnswer = VISE_OK;
        icons.releaseAll();

        // The atlases read as pixels, as the overlay cuts them
        std::vector<uint8_t> px;
        int w = 0, h = 0;
        CHECK(lmap::loadPictureRgba(assetsDir / "icons" / "neon_atlas.png", px, w, h) && w > 0 && h > 0 &&
              px.size() == static_cast<size_t>(w) * h * 4);
        CHECK(!lmap::loadPictureRgba(assetsDir / "icons" / "no_such_atlas.png", px, w, h));

        // vise_icons: on unless switched off, and kept
        lmap::Config vc;
        CHECK(vc.viseIcons);
        vc.viseIcons = false;
        CHECK(vc.save(tmpIni));
        lmap::Config vr;
        CHECK(vr.load(tmpIni) && !vr.viseIcons);
    }
    std::printf("[PASS] VISE: icons cut from the atlas, one sprite and style each, within the names, released\n");

    if (testViseLink() != 0) return 1;
    if (testViseThemes() != 0) return 1;

    {
        using lmap::MinimapMode;
        using lmap::MinimapRenderer;
        {
            const auto view = std::make_unique<lmap::OverlayAppState>();
            lmap::Marker m;
            view->liveWorld = true;
            CHECK(!view->nativePauseMap() && !view->underGameBlip(m));
            view->cfg.nativeMapPins = true;
            CHECK(view->underGameBlip(m));
            m.collectedCached = true;
            CHECK(view->underGameBlip(m));
            view->liveWorld = false;
            CHECK(!view->underGameBlip(m));
            m.collectedCached = false;
            CHECK(!view->underGameBlip(m));
        }
        std::puts("[PASS] Live OFF keeps native ownership and ON cannot flash legacy icons");
        {
            auto view = std::make_unique<lmap::OverlayAppState>();
            auto layer = std::make_unique<lmap::UiRenderer>();
            view->liveWorld = true;
            view->cfg.nativeMapPins = true;
            view->nativeMap.active = true;
            auto& m = view->nativeMap.fullComposite;
            m.c[0][0] = m.c[1][1] = m.c[3][3] = 1.f;
            auto& ds = view->data.mapgenie;
            view->cfg.source = ds.source = lmap::MapSource::MapGenie;
            view->cfg.offsetWx = view->cfg.offsetWy = 0;
            ds.loaded = true;
            ds.categories.resize(1);
            ds.categories.front().enabled = true;
            auto& pin = ds.markers.emplace_back();
            pin.source = ds.source;
            pin.progressKey = "mg:1";
            pin.ox = pin.wx = 480;
            pin.oy = pin.wy = 270;
            pin.catIndex = 0;
            ds.buildWorldGrid();
            auto update = [&] { layer->updateLiveHits(*view, 1920, 1080, false); };
            update();
            CHECK(view->visiblePins.empty());  // no hit before the game publishes this pin
            view->setGamePins({{std::hash<std::string>{}(pin.progressKey), 480.f, 270.f}});
            update();
            CHECK(view->visiblePins.size() == 1 && view->visiblePins.front().sx == 480);
            const auto nativeY = view->visiblePins.front().sy;
            CHECK(std::abs(nativeY - (270.f - 1080.f * .017f)) < .01f);
            view->cfg.nativeMapPins = false;
            float sx = 0, sy = 0;
            CHECK(view->projectPausePin(480, 270, sx, sy) && sx == 480 && sy == 270);
            view->viewW = 2194;
            view->viewH = 1234;
            CHECK(view->projectPausePin(480, 270, sx, sy) && sy == 1234.f / 4);
            view->cfg.nativeMapPins = true;
            CHECK(view->projectPausePin(480, 270, sx, sy) && std::abs(1234.f / 4 - sy - 21.f) < .1f);
            view->liveWorld = false;
            CHECK(view->projectPausePin(480, 270, sx, sy) && sy == 1234.f / 4);
            view->liveWorld = view->cfg.nativeMapPins = true;
            std::puts("[PASS] Overlay keeps the original position and Game follows native icons at 175% DPI");
            {
                // The menu's clicks (#42): press and release go to the same side, menu or game
                lmap::MenuClicks clicks;
                CHECK(clicks.take(WM_LBUTTONDOWN, true) && clicks.take(WM_LBUTTONUP, true));
                CHECK(!clicks.take(WM_LBUTTONDOWN, false) && !clicks.take(WM_LBUTTONUP, true));  // pressed off the menu
                CHECK(clicks.take(WM_LBUTTONDOWN, true) && clicks.take(WM_LBUTTONUP, false));    // dragged off it
                CHECK(!clicks.take(WM_LBUTTONUP, true));  // pressed before the menu opened: the game's
                CHECK(clicks.take(WM_RBUTTONDOWN, true) && !clicks.take(WM_MBUTTONUP, true) && clicks.take(WM_RBUTTONUP, false));
                CHECK(clicks.take(WM_MOUSEWHEEL, true) && !clicks.take(WM_MOUSEWHEEL, false));
                CHECK(!clicks.take(WM_MOUSEMOVE, true));  // the pointer is never held
                // Raw input packets follow the same rules; one can hold several events
                lmap::MenuClicks raw;
                CHECK(lmap::takeRawMouse(raw, RI_MOUSE_LEFT_BUTTON_DOWN, true) && lmap::takeRawMouse(raw, RI_MOUSE_LEFT_BUTTON_UP, false));
                CHECK(!lmap::takeRawMouse(raw, RI_MOUSE_LEFT_BUTTON_DOWN, false) && !lmap::takeRawMouse(raw, RI_MOUSE_LEFT_BUTTON_UP, true));
                CHECK(!lmap::takeRawMouse(raw, RI_MOUSE_RIGHT_BUTTON_UP, true));  // pressed before the menu opened
                CHECK(lmap::takeRawMouse(raw, RI_MOUSE_LEFT_BUTTON_DOWN | RI_MOUSE_RIGHT_BUTTON_DOWN, true));
                CHECK(lmap::takeRawMouse(raw, RI_MOUSE_LEFT_BUTTON_UP, true) && lmap::takeRawMouse(raw, RI_MOUSE_RIGHT_BUTTON_UP, true));
                CHECK(lmap::takeRawMouse(raw, RI_MOUSE_WHEEL, true) && !lmap::takeRawMouse(raw, RI_MOUSE_WHEEL, false));
                CHECK(!lmap::takeRawMouse(raw, 0, true));  // a move
                // The hook itself comes and goes with the menu, twice in a row as well
                lmap::MenuMouse mouse;
                mouse.stop();
                mouse.missed();  // no menu: nothing to set again
                mouse.start(nullptr);
                mouse.start(nullptr);
                mouse.missed();
                Sleep(1100);  // set again twice by itself
                mouse.stop();
                mouse.stop();
                std::puts("[PASS] The menu keeps its clicks and wheel from the game, and only those");
            }
            {
                // Yellow boxes: one more on the game's count is one opened, anything else is another save
                lmap::BoxWatch watch;
                CHECK(watch.due(1000) && !watch.due(1100) && watch.due(1250));
                CHECK(!watch.opened(22, true));   // the first look
                CHECK(!watch.opened(22, true));
                CHECK(watch.opened(23, true));
                CHECK(!watch.opened(23, true));
                CHECK(!watch.opened(25, true));   // two at once
                CHECK(!watch.opened(24, true));   // fewer
                CHECK(!watch.opened(25, false));  // behind a black screen
                CHECK(!watch.opened(25, true));
                CHECK(!watch.opened(-1, true));   // no answer: starts again
                CHECK(!watch.opened(0, true));
                CHECK(watch.opened(1, true));
                watch.reset();
                CHECK(!watch.opened(2, true));

                // Its marker: the box opened in game on 2026-12-31
                lmap::MapDataStore boxes;
                CHECK(boxes.loadAll(assetsDir));
                const std::string opened = boxes.nearestKeyOfCategory(lmap::kYellowBoxCategory, -6322.457, 4495.937, lmap::kBoxMarkerM);
                const lmap::Marker* marker = boxes.getMarker(boxes.refOf(opened));
                CHECK(marker && marker->catId == lmap::kYellowBoxCategory);
                CHECK(boxes.nearestKeyOfCategory(lmap::kYellowBoxCategory, -6261.77, 4400.0, lmap::kBoxMarkerM).empty());  // no box there
                CHECK(boxes.nearestKeyOfCategory(123456789, -6322.457, 4495.937, 1e9).empty());

                lmap::SharedBridge bridge;
                {  // finds of a load and finds made while playing go two ways
                    std::vector<uint32_t> before, live;
                    bridge.pushFound(11);
                    bridge.pushFound(12, true);
                    bridge.takeFound(before);
                    bridge.takeFoundLive(live);
                    CHECK(before == std::vector<uint32_t>{11} && live == std::vector<uint32_t>{12});
                    lmap::GameStats stats, read;
                    uint32_t save = 0;
                    stats.set(lmap::StatId::Shots, 10);
                    CHECK(!bridge.takeGameStats(read, save));
                    bridge.setGameStats(stats, 3);
                    CHECK(bridge.takeGameStats(read, save) && save == 3 && read.get(lmap::StatId::Shots) == 10);
                    CHECK(!bridge.takeGameStats(read, save));
                }
                bridge.pushOpened({lmap::kYellowBoxModel64, 1.0f, 2.0f, 3.0f});
                CHECK(bridge.takeOpened().size() == 1 && bridge.takeOpened().empty());
                std::puts("[PASS] Yellow boxes: one opened is ticked at its own marker, another save ticks nothing");
            }
            {
                // Rare vehicles: got into, the right model, at its marker
                lmap::BoardingWatch watch;
                CHECK(!watch.boarded(true, true));   // in a vehicle already at the start
                CHECK(!watch.boarded(false, true));
                CHECK(watch.boarded(true, true));
                CHECK(!watch.boarded(true, true));   // told once
                CHECK(!watch.boarded(false, true));
                CHECK(!watch.boarded(true, false));  // behind a black screen
                CHECK(!watch.boarded(true, true));   // and put in a vehicle there: another save
                CHECK(!watch.boarded(false, true));
                CHECK(!watch.boarded(false, false));
                CHECK(!watch.boarded(true, true));   // the same, on foot before
                CHECK(!watch.boarded(false, true) && watch.boarded(true, true));

                lmap::MapDataStore map;
                CHECK(map.loadAll(assetsDir));
                // Every marker of the category has its model, and is found with it
                size_t rare = 0;
                std::set<uint32_t> models;
                for (const auto& spot : map.mapgenie.markers) {
                    if (spot.catId != lmap::kRareVehicleCategory) continue;
                    ++rare;
                    const auto known = std::find_if(std::begin(lmap::kRareVehicles), std::end(lmap::kRareVehicles),
                                                    [&](const lmap::RareVehicle& v) { return v.marker == spot.id; });
                    CHECK(known != std::end(lmap::kRareVehicles));
                    const uint32_t model = static_cast<uint32_t>(known->model);
                    models.insert(model);
                    CHECK(lmap::rareVehicleAt(map, {model, static_cast<float>(spot.wx), static_cast<float>(spot.wy), 0.0f}).key == spot.progressKey);
                }
                CHECK(rare == std::size(lmap::kRareVehicles) && models.size() == rare);

                const uint32_t seashark = 0xD4DC5EFFu, blast = 0xD416F987u;
                CHECK(lmap::rareVehicleAt(map, {seashark, -3998.99f + 14.0f, -4136.18f, 0.0f}).key == "mg:1091126");
                // Too far: nothing to tick, but the log says what was around
                const auto tooFar = lmap::rareVehicleAt(map, {seashark, -3998.99f + 16.0f, -4136.18f, 0.0f});
                CHECK(tooFar.key.empty() && tooFar.nearest == "mg:1091126" && std::fabs(tooFar.nearestM - 16.0) < 0.01);
                // The player's own car, another rare model, a model the game did not give
                for (const uint32_t other : {0x12345678u, blast, 0u}) {
                    const auto at = lmap::rareVehicleAt(map, {other, -3998.99f, -4136.18f, 0.0f});
                    CHECK(at.key.empty() && at.nearest == "mg:1091126");
                }
                const auto away = lmap::rareVehicleAt(map, {seashark, -3998.99f + 61.0f, -4136.18f, 0.0f});
                CHECK(away.key.empty() && away.nearest.empty());

                lmap::SharedBridge bridge;
                bridge.pushBoarded({seashark, 1.0f, 2.0f, 3.0f});
                CHECK(bridge.takeBoarded().size() == 1 && bridge.takeBoarded().empty());
                std::puts("[PASS] Rare vehicles: ticked when the right model is got into at its marker, nothing else is");
            }
            {
                // The game's list of what was opened: read as it is, and refused when it is not one
                struct Row { uint64_t model; float x, y, z; uint32_t rest; };
                static_assert(sizeof(Row) == lmap::kOpenedRowBytes);
                // As seen in game on 2027-01-01: a box with a card alone, a phone box, and something else
                std::vector<Row> rows{{lmap::kYellowBoxModel64, -3226.582f, -4905.774f, 0.335f, 0x3DEE4800u},
                                      {lmap::kYellowPhoneBoxModel64, -6561.667f, 3677.487f, 6.290f, 0},
                                      {0x30C4EDFF75B22870ull, 1.0f, 2.0f, 3.0f, 0}};
                struct { uint32_t room, count; uint64_t at; } head{8, 3, 0};
                std::vector<lmap::OpenedThing> list;
                const auto read = [&] {
                    head.at = reinterpret_cast<uint64_t>(rows.data());
                    return lmap::readOpenedList(reinterpret_cast<uintptr_t>(&head), lmap::copyGameMemory, list);
                };
                CHECK(read() && list.size() == 3 && list[0].model == lmap::kYellowBoxModel64 && list[1].y == 3677.487f);
                head.count = 0;
                CHECK(read() && list.empty());
                head.count = 9;  // more than there is room for
                CHECK(!read());
                head.room = head.count = 0x7FFFFFFF;
                CHECK(!read());
                head.room = 8;
                head.count = 3;
                rows[2].z = std::nanf("");
                CHECK(!read() && list.empty());
                rows[2].z = 3.0f;
                CHECK(!lmap::readOpenedList(0x10, lmap::copyGameMemory, list));  // no memory there
                head.at = 0x7FF000000000ull;
                CHECK(!lmap::readOpenedList(reinterpret_cast<uintptr_t>(&head), lmap::copyGameMemory, list));

                // Its things told once after three looks in a row
                lmap::OpenedThings opened;
                CHECK(opened.due(1000) && !opened.due(3999) && opened.due(4000));
                CHECK(read());
                CHECK(opened.look(list).empty() && opened.look(list).empty());
                std::swap(list[0], list[1]);  // the order says nothing
                const auto fresh = opened.look(list);
                CHECK(fresh.size() == 3);
                CHECK(opened.look(list).empty());
                lmap::MapDataStore boxes;
                CHECK(boxes.loadAll(assetsDir));
                for (const auto& thing : fresh) CHECK(lmap::lootMarkerOf(boxes, thing).empty() == !lmap::isYellowBox(thing.model));
                // The SCOOPs: two containers of the list of 2027-01-01, one that the map does not have, and a crate
                const auto categoryOf = [&](const lmap::OpenedThing& thing) {
                    const lmap::Marker* m = boxes.getMarker(boxes.refOf(lmap::lootMarkerOf(boxes, thing)));
                    return m ? m->catId : 0;
                };
                CHECK(categoryOf({lmap::kScoopContainerModel64, -5435.2f, 3713.0f, 0.0f}) == lmap::kScoopContainerCategory);
                CHECK(categoryOf({lmap::kScoopContainerModel64, -6645.6f, 2649.0f, 0.0f}) == lmap::kScoopContainerCategory);
                CHECK(categoryOf({lmap::kScoopContainerModel64, 562.4f, -795.0f, 0.0f}) == 0);
                CHECK(categoryOf({lmap::kScoopCrateModel64, -1471.2f, 2775.3f, 10.3f}) == lmap::kScoopCrateCategory);  // opened that day
                CHECK(categoryOf({lmap::kScoopContainerModel64, -1471.2f, 2775.3f, 10.3f}) == 0);  // a container is no crate
                CHECK(categoryOf({7, -1471.2f, 2775.3f, 10.3f}) == 0);  // something else there
                CHECK(categoryOf({0x5B0A420BC93C830Cull, -2807.823f, 4507.312f, 23.697f}) == lmap::kSafeWithCodeCategory);  // of that list
                CHECK(categoryOf({0x5B0A420BC93C830Cull, -2807.823f, 4508.312f, 23.697f}) == 0);  // what lies in it
                CHECK(boxes.mapgenie.categories[boxes.mapgenie.catIdToIndex.at(lmap::kScoopContainerCategory)].totalCount == 133 &&
                      boxes.mapgenie.categories[boxes.mapgenie.catIdToIndex.at(lmap::kScoopCrateCategory)].totalCount == 277);
                // All the boxes of the game, off at first; those without a text are named after the kind alone
                const auto& yellow = boxes.mapgenie.categories[boxes.mapgenie.catIdToIndex.at(lmap::kYellowBoxCategory)];
                CHECK(!yellow.enabled && yellow.totalCount == 1411);
                // Seen open in game on 2027-01-01, not one of the first hundred
                const std::string other1 = boxes.nearestKeyOfCategory(lmap::kYellowBoxCategory, -829.486, 1421.112, lmap::kBoxMarkerM);
                const lmap::Marker* more = boxes.getMarker(boxes.refOf(other1));
                CHECK(more && more->id == 11937917861 && more->district < 0);  // not in the progress by district
                CHECK(boxes.markCollectedKeys({other1}, false) == 1 && more->collectedCached);
                CHECK(boxes.applyMarkerLanguage(assetsDir / "data", "fr"));
                CHECK(more->displayTitle().rfind(L"Coffre jaune \u2013 ", 0) == 0 && yellow.displayName() == L"Coffre jaune");
                for (const auto& b : boxes.mapgenie.markers) {
                    if (b.catId != lmap::kYellowBoxCategory && b.id < lmap::kLootIdBase) continue;
                    CHECK(!boxes.mapgenie.categories[b.catIndex].enabled && b.district < 0);
                    CHECK(!b.wtitleLocal.empty() || b.catId == 900109 || b.catId == 900112);  // the names of a door or a book stay
                    CHECK(b.desc.empty() || !b.wdescLocal.empty());
                }
                const lmap::Marker* withCode = boxes.getMarker(boxes.refOf("mg:40040563654"));
                CHECK(withCode && withCode->guideText() == L"Code: 3718");
                CHECK(boxes.applyMarkerLanguage(assetsDir / "data", "es") && withCode->guideText() == L"C\u00F3digo: 3718");
                // Gone from one look: counted again from nothing
                lmap::OpenedThings other;
                CHECK(other.look(list).empty() && other.look(list).empty() && other.look({}).empty());
                CHECK(other.look(list).empty() && other.look(list).empty() && other.look(list).size() == 3);
                // Another save: the looks start again, what was told is not told twice
                other.restart();
                list.push_back({lmap::kYellowBoxModel64, 5.0f, 6.0f, 7.0f});
                CHECK(other.look(list).empty());
                other.restart();
                CHECK(other.look(list).empty() && other.look(list).empty() && other.look(list).size() == 1);
                // Resync: everything again
                other.forget();
                CHECK(other.look(list).empty() && other.look(list).empty() && other.look(list).size() == 4);
                // The same thing twice in the list is one
                lmap::OpenedThings twice;
                const std::vector<lmap::OpenedThing> both{list[0], list[0]};
                CHECK(twice.look(both).empty() && twice.look(both).empty() && twice.look(both).size() == 1);
                std::puts("[PASS] Loot: what the game's list remembers is told once, after three looks in a row, and is ticked at its own marker");
            }
            // A survey can move a marker while the pause camera stays still.
            lmap::MarkerEdits edits;
            auto& moved = edits.edit(pin.progressKey);
            moved.hasPlace = true;
            moved.x = 576;
            moved.y = pin.oy;
            view->data.applyEdits(edits);
            update();
            CHECK(view->visiblePins.size() == 1 && view->visiblePins.front().sx == 576);
            std::vector<lmap::MapDataStore::NearbyMarker> targets;
            view->data.worldBlips(ds.source, 0, 0, targets);
            CHECK(targets.size() == 1 && targets.front().wx == moved.x);
            CHECK(view->data.applyEdit(pin.progressKey, nullptr));
            update();
            CHECK(view->visiblePins.size() == 1 && view->visiblePins.front().sx == 480);
            m.c[3][0] = 480;
            update();
            CHECK(view->visiblePins.size() == 1 && view->visiblePins.front().sx == 960);
            view->cfg.hideCollected = true;
            pin.collectedCached = true;
            ++view->data.collectionRevision;
            update();
            CHECK(view->visiblePins.empty());
            view->cfg.hideCollected = false;
            update();
            CHECK(view->visiblePins.size() == 1);
            m.c[3][0] = 2000;
            update();
            CHECK(view->visiblePins.empty());
            std::puts("[PASS] Native hits follow survey edits, pans, marking and visibility without an overlay draw");
        }
        {
            // A paused map retains both handles across a tick and an undo.
            // The one-slot nearest list must immediately switch between them.
            const auto temp = tmpIni.parent_path() / ("leonida-live-progress-" + std::to_string(GetCurrentProcessId())
                                                      + "-" + std::to_string(GetTickCount64()));
            CHECK(std::filesystem::create_directory(temp));
            const auto data = std::make_unique<lmap::MapDataStore>();
            data->progressPath = temp / "progress.json";
            auto& ds = data->mapgenie;
            ds.source = lmap::MapSource::MapGenie;
            ds.loaded = true;
            ds.categories.resize(1);
            ds.categories[0].enabled = true;
            ds.categories[0].totalCount = 2;
            for (int i = 1; i <= 2; ++i) {
                auto& pin = ds.markers.emplace_back();
                pin.source = ds.source;
                pin.catIndex = 0;
                pin.progressKey = "mg:" + std::to_string(i);
                pin.wx = i * 10.;
            }
            ds.buildWorldGrid();
            const lmap::MarkerRef first{ds.source, 0};
            std::vector<lmap::MapDataStore::NearbyMarker> pins;
            const auto before = data->collectionRevision;
            CHECK(data->toggleCollected(first) && data->collectionRevision > before);
            data->worldBlips(ds.source, 0, 0, pins, true);
            CHECK(pins.size() == 2 && pins[0].progressKey == "mg:2" && !pins[0].collected &&
                  pins[1].progressKey == "mg:1" && pins[1].collected);
            data->nearestUncollected(ds.source, 0, 0, 50, 1, pins);
            CHECK(pins.size() == 1 && pins[0].progressKey == "mg:2" && !pins[0].collected);
            const auto ticked = data->collectionRevision;
            CHECK(!data->toggleCollected(first) && data->collectionRevision > ticked);
            data->worldBlips(ds.source, 0, 0, pins, true);
            CHECK(pins.size() == 2 && pins[0].progressKey == "mg:1" && !pins[0].collected &&
                  pins[1].progressKey == "mg:2" && !pins[1].collected);
            data->nearestUncollected(ds.source, 0, 0, 50, 1, pins);
            CHECK(pins.size() == 1 && pins[0].progressKey == "mg:1" && !pins[0].collected);
            const auto undone = data->collectionRevision;
            CHECK(data->markCollectedKeys({"mg:1"}, false) == 1 && data->collectionRevision > undone);
            const auto synced = data->collectionRevision;
            CHECK(data->markCollectedKeys({"mg:1"}, false) == 0 && data->collectionRevision == synced);
            std::filesystem::remove_all(temp);
        }
        std::puts("[PASS] Live collection, undo and game sync retain pins and update the nearest uncollected list");
        auto screen = std::make_unique<lmap::OverlayAppState>();
        auto& cfg = screen->cfg;
        for (const bool nativeMap : {false, true}) {
            cfg.nativeMapPins = nativeMap;
            for (const bool overlay : {true, false}) {
                cfg.overlayEnabled = overlay;
                for (int count : {0, 5, 10, 20}) {
                    cfg.minimapBlips = count;
                    cfg.minimapMode = MinimapMode::Game;
                    CHECK(cfg.minimapRenderer() == (count ? MinimapRenderer::Game : MinimapRenderer::None));
                    cfg.minimapMode = MinimapMode::Mod;
                    CHECK(cfg.minimapRenderer() == (overlay ? MinimapRenderer::Overlay : MinimapRenderer::None));
                    cfg.minimapMode = MinimapMode::Off;
                    CHECK(cfg.minimapRenderer() == MinimapRenderer::None);
                    CHECK(cfg.minimapBlips == count && cfg.liveWorldPins(true, true));
                }
            }
        }
        std::puts("[PASS] Game blips use the saved count, Mod icons follow the overlay switch, Off uses neither");
        for (int theme = 0; theme < lmap::Config::kIconStyles; ++theme) {
            cfg.iconStyle = theme;
            for (int icons : {0, 1, 2, 3, 0}) {
                cfg.iconSet = icons;
                CHECK(cfg.iconAtlas() == (icons == 0 ? theme : icons == 1 ? 4 : icons == 2 ? 5 : 3));
            }
        }
        screen->liveWorld = true;
        screen->drawMissingPins = true;
        lmap::Marker a, b;
        a.progressKey = "a";
        b.progressKey = "b";
        screen->setGamePins({{std::hash<std::string>{}("a"), 1.f, 2.f}});
        CHECK(screen->underGameBlip(a) && !screen->underGameBlip(b));
        std::puts("[PASS] Four themes, three separate icon overrides and no duplicate fallback over a native pin");
    }
    std::printf("[PASS] Minimap renderer selection and native icon sizing with and without VISE support\n");

    // 1. Config INI, ui_language & sync_delay_ms round-trip tests (pure KB/M, no gamepad)
    lmap::Config cfg;
    cfg.parseKeys();
    {
        CHECK(!cfg.nativeMapPins && cfg.overlayOverflow);
        for (const char* ini : {"overlay_enabled=1\n", "pause_map_renderer=unknown\npause_map_overflow=unknown\n"}) {
            { std::ofstream f(tmpIni); f << ini; }
            lmap::Config old;
            CHECK(old.load(tmpIni) && !old.nativeMapPins && old.overlayOverflow);
        }
        { std::ofstream f(tmpIni); f << "pause_map_renderer=Game\npause_map_overflow=Hide\nminimap_blip_catalog=1\n"; }
        lmap::Config saved, restored;
        CHECK(saved.load(tmpIni) && saved.nativeMapPins && !saved.overlayOverflow && saved.minimapBlipCatalog);
        CHECK(saved.save(tmpIni) && restored.load(tmpIni));
        CHECK(restored.nativeMapPins && !restored.overlayOverflow && restored.minimapBlipCatalog);
    }
    {
        // The copied picture: asked in the .ini, refused there, or left to the mod, which takes it with ReShade (#21)
        using lmap::copyWanted;
        CHECK(!copyWanted(-1, false) && copyWanted(-1, true) && !copyWanted(0, true) && copyWanted(1, false) && copyWanted(1, true));
        CHECK(lmap::loadedModuleExports("CreateFileW") && !lmap::loadedModuleExports("no_such_export") && !lmap::reshadeLoaded());
        lmap::Config copy;
        CHECK(copy.overlayCopy == -1 && copy.save(tmpIni));
        lmap::Config left;
        CHECK(left.load(tmpIni) && left.overlayCopy == -1);  // not written: still left to the mod
        for (int asked : {0, 1}) {
            copy.overlayCopy = asked;
            CHECK(copy.save(tmpIni));
            lmap::Config again;
            CHECK(again.load(tmpIni) && again.overlayCopy == asked);
        }
    }
    CHECK(cfg.menuKey == 'N');
    CHECK(cfg.overlayToggleKey == 'O');
    CHECK(cfg.quickCollectKey == 'C');
    CHECK(cfg.quickTeleportKey == 'G');
    CHECK(cfg.syncDelayMs == 40);
    cfg.syncDelayMs = 55;
    CHECK(!cfg.autoSync && cfg.collectSound);
    cfg.collectSound = false;
    cfg.autoSync = true;
    {
        CHECK(cfg.showTracker && cfg.trackerCorner == 1);
        lmap::Config tracker = cfg;
        tracker.showTracker = false;
        tracker.trackerCorner = 3;
        CHECK(tracker.trackerX < 0.0f && tracker.trackerY < 0.0f);
        tracker.trackerX = 1830.5f;
        tracker.trackerY = 212.0f;
        CHECK(tracker.save(tmpIni));
        lmap::Config savedTracker;
        CHECK(savedTracker.load(tmpIni));
        CHECK(!savedTracker.showTracker && savedTracker.trackerCorner == 3);
        CHECK(savedTracker.trackerX == 1830.5f && savedTracker.trackerY == 212.0f);
        CHECK(savedTracker.nearbyX < 0.0f && savedTracker.nearbyY < 0.0f);  // never moved: its own place
        tracker.nearbyX = 40.5f;
        tracker.nearbyY = 300.0f;
        CHECK(tracker.save(tmpIni) && savedTracker.load(tmpIni));
        CHECK(savedTracker.nearbyX == 40.5f && savedTracker.nearbyY == 300.0f && savedTracker.trackerX == 1830.5f);
    }
    for (const char* lang : {"en", "zh", "fr", "es", "pt-BR"}) {
        cfg.uiLanguage = lang;
        CHECK(cfg.save(tmpIni));
        lmap::Config saved;
        saved.uiLanguage = std::string(lang) == "en" ? "zh" : "en";
        CHECK(saved.load(tmpIni));
        CHECK(saved.menuKey == 'N');
        CHECK(saved.syncDelayMs == 55 && saved.autoSync && !saved.collectSound);
        CHECK(saved.uiLanguage == lang);
    }
    {
        // Older values of the setting are still understood
        const std::pair<const char*, const char*> legacy[] = {
            {"english", "en"}, {"french", "fr"}, {"chinese", "zh"}, {"cn", "zh"}, {"FR", "fr"}};
        for (const auto& [written, code] : legacy) {
            { std::ofstream f(tmpIni); f << "ui_language=" << written << "\n"; }
            lmap::Config old;
            CHECK(old.load(tmpIni));
            CHECK(old.uiLanguage == code);
            CHECK(old.isChinese() == (std::string(code) == "zh"));
        }
    }
    {
        // stat_probe=1 (research) is read, and written back only while set
        { std::ofstream f(tmpIni); f << "stat_probe=1\n"; }
        lmap::Config probe;
        CHECK(probe.load(tmpIni) && probe.statProbe);
        CHECK(probe.save(tmpIni));
        lmap::Config again;
        CHECK(again.load(tmpIni) && again.statProbe);
        again.statProbe = false;
        CHECK(again.save(tmpIni));
        lmap::Config off;
        CHECK(off.load(tmpIni) && !off.statProbe);
    }
    {
        // cursor_probe (research): the levels that copy the radar's memory exist only in a research build
        const int top = lmap::Config::kCursorProbeMax;
#ifdef LMAP_RESEARCH
        static_assert(lmap::Config::kCursorProbeMax == 4);
#else
        static_assert(lmap::Config::kCursorProbeMax == 2);
#endif
        const std::pair<const char*, int> levels[] = {{"0", 0}, {"1", 1}, {"2", 2}, {"3", std::min(3, top)}, {"4", top}, {"99", top}, {"-3", 0}, {"x", 0}};
        for (const auto& [text, want] : levels) {
            { std::ofstream f(tmpIni); f << "cursor_probe=" << text << "\n"; }
            lmap::Config probe;
            CHECK(probe.load(tmpIni) && probe.cursorProbe == want);
            CHECK(probe.save(tmpIni));
            lmap::Config again;
            CHECK(again.load(tmpIni) && again.cursorProbe == want);
        }
    }
    {
        // The minimap's file-only settings: bounds, a malformed value, and the round trip
        {
            std::ofstream f(tmpIni, std::ios::binary);
            f << "minimap_sway=0.02 -0.01\nminimap_anchor=0.4 0.8\nminimap_turn_delay_ms=-200\nminimap_icon_scale=9\n";
        }
        lmap::Config mm;
        CHECK(mm.load(tmpIni) && mm.minimapTurnDelayMs == -100 && mm.minimapIconScale == 2.0f);
        CHECK(std::fabs(mm.minimapSwayX - 0.02f) < 1e-6f && std::fabs(mm.minimapSwayY + 0.01f) < 1e-6f);
        CHECK(std::fabs(mm.minimapAnchorX - 0.4f) < 1e-6f && std::fabs(mm.minimapAnchorY - 0.8f) < 1e-6f);
        CHECK(mm.save(tmpIni));
        lmap::Config mmAgain;
        CHECK(mmAgain.load(tmpIni) && mmAgain.minimapTurnDelayMs == -100 && std::fabs(mmAgain.minimapSwayX - 0.02f) < 1e-5f &&
              std::fabs(mmAgain.minimapAnchorY - 0.8f) < 1e-5f);
        { std::ofstream f(tmpIni, std::ios::binary); f << "minimap_sway=left\nminimap_anchor=nan nan\n"; }
        const lmap::Config defaults;
        lmap::Config bad;
        CHECK(bad.load(tmpIni) && bad.minimapSwayX == defaults.minimapSwayX && bad.minimapAnchorX == defaults.minimapAnchorX);
        // Notepad's UTF-8 mark and UTF-16 are read; "nan" is ignored; a file with nothing known in it is kept
        // beside it before the defaults are written; the previous settings stay in the .bak
        CHECK(lmap::Config::textAsUtf8("\xEF\xBB\xBFsync_delay_ms=70\n") == "sync_delay_ms=70\n");
        CHECK(lmap::Config::textAsUtf8(std::string("\xFF\xFEs\0=\0" "1\0", 8)) == "s=1");
        {
            std::ofstream f(tmpIni, std::ios::binary);
            const std::u16string text = u"sync_delay_ms=65\r\nui_scale=nan\r\n";
            f << "\xFF\xFE";
            for (char16_t c : text) f.put(static_cast<char>(c & 0xFF)).put(static_cast<char>(c >> 8));
        }
        lmap::Config wide;
        CHECK(wide.load(tmpIni) && wide.syncDelayMs == 65 && std::isfinite(wide.uiScale) && !wide.unreadable);
        const auto unreadable = std::filesystem::path(tmpIni.wstring() + L".unreadable");
        const auto bak = std::filesystem::path(tmpIni.wstring() + L".bak");
        std::filesystem::remove(unreadable);
        { std::ofstream f(tmpIni, std::ios::binary); f << "this is not a settings file\n"; }
        lmap::Config odd;
        CHECK(odd.load(tmpIni) && odd.unreadable && std::filesystem::exists(unreadable));
        CHECK(odd.save(tmpIni) && std::filesystem::exists(bak));
        lmap::Config fine;
        CHECK(fine.load(tmpIni) && !fine.unreadable);
        std::filesystem::remove(unreadable);
        std::filesystem::remove(bak);
    }
    std::filesystem::remove(tmpIni);
    std::printf("[PASS] Config INI, ui_language & sync_delay_ms persistence (KB/M only)\n");

    // 1b. Language files: parsing, fallback on the built-in English, format checks
    {
        const auto langDir = std::filesystem::temp_directory_path() / "leonida_lang_test";
        std::filesystem::remove_all(langDir);
        std::filesystem::create_directories(langDir);
        auto writeFile = [&](const char* name, const std::string& bytes) {
            std::ofstream f(langDir / name, std::ios::binary);
            f << bytes;
        };
        // CRLF, BOM, a duplicate key, a line without '=', an escaped line break
        writeFile("xx.txt", "\xEF\xBB\xBF# test\r\n@name = Test\r\na.b = Bonjour\\nmonde\r\na.b = Salut\r\n"
                            "sans egal\r\nfmt = %s sur %d\r\n");
        lmap::LanguageFile file;
        CHECK(lmap::parseLanguageFile(langDir / "xx.txt", file));
        CHECK(file.code == "xx" && file.name == L"Test" && file.locale == L"xx");
        CHECK(file.entries.at("a.b") == L"Salut");
        CHECK(file.problems.size() == 2);
        CHECK(!lmap::parseLanguageFile(langDir / "absent.txt", file));
        writeFile("yy.txt", "@name = Autre\n@locale = fr-FR\nline = Bonjour\\nmonde \\\\ fin\n"
                            "spaced = \" Collecté : \"\nquote = \"\n");
        CHECK(lmap::parseLanguageFile(langDir / "yy.txt", file));
        CHECK(file.locale == L"fr-FR" && file.entries.at("line") == L"Bonjour\nmonde \\ fin" && file.problems.empty());
        CHECK(file.entries.at("spaced") == L" Collecté : ");  // quotes keep the outer spaces
        CHECK(file.entries.at("quote") == L"\"");             // a lone quote stays a quote

        CHECK((lmap::formatSpecs(L"%d / %.0f %% %ls") == std::vector<std::string>{"%d", "%.0f", "%ls"}));
        CHECK(lmap::formatSpecs(L"aucun").empty());

        static const lmap::UiStringDef table[] = {{"a.b", L"Hello"}, {"fmt", L"%d of %s"}, {"only.en", L"English only"}};
        lmap::Translations tr;
        tr.load(langDir, "xx", table, 3);
        CHECK(tr.fileFound() && tr.code() == "xx" && tr.displayName() == L"Test");
        CHECK(std::wstring(tr.text("a.b")) == L"Salut");
        CHECK(std::wstring(tr.text("fmt")) == L"%d of %s");          // specs swapped: English kept
        CHECK(std::wstring(tr.text("only.en")) == L"English only");  // missing key: English
        CHECK(std::wstring(tr.text("no.such.key")) == L"no.such.key");
        writeFile("xx.txt", "@name = Test\nfmt = %d sur %s\n");
        tr.load(langDir, "xx", table, 3);
        CHECK(std::wstring(tr.text("fmt")) == L"%d sur %s");
        tr.load(langDir, "es", table, 3);  // no es.txt: setting kept, English shown
        CHECK(!tr.fileFound() && tr.code() == "es" && tr.displayName() == L"[es]");
        CHECK(std::wstring(tr.text("a.b")) == L"Hello");
        CHECK((lmap::Translations::availableCodes(langDir) == std::vector<std::string>{"xx", "yy"}));
        CHECK(lmap::Translations::availableCodes(langDir / "missing").empty());
        tr.load(langDir / "missing", "fr", table, 3);
        CHECK(std::wstring(tr.text("a.b")) == L"Hello");
        // A file whose name is not a plain code is ignored, never a crash
        { std::ofstream f(langDir / L"русский.txt"); f << "@name = R\n"; }
        { std::ofstream f(langDir / L"日本語.txt"); f << "@name = J\n"; }
        CHECK((lmap::Translations::availableCodes(langDir) == std::vector<std::string>{"xx", "yy"}));
        // An empty translation shows the English; "" asks for an empty text on purpose
        writeFile("zz.txt", "@name = Z\na.b =\nonly.en = \"\"\n");
        tr.load(langDir, "zz", table, 3);
        CHECK(std::wstring(tr.text("a.b")) == L"Hello");
        CHECK(std::wstring(tr.text("only.en")).empty());
        lmap::LanguageFile empty;
        CHECK(lmap::parseLanguageFile(langDir / "zz.txt", empty));
        const auto emptyErrors = lmap::checkLanguageFile(empty, table, 3);
        CHECK(emptyErrors.size() == 1 && emptyErrors[0].find("a.b") != std::string::npos);
        // First run: the Windows display language, full code first, then its primary code
        CHECK(lmap::chooseLanguageFor(langDir, L"yy-ZZ") == "yy");
        CHECK(lmap::chooseLanguageFor(langDir, L"xx") == "xx");
        writeFile("pt-BR.txt", "@name = P\n");
        CHECK(lmap::chooseLanguageFor(langDir, L"pt-BR") == "pt-BR");
        CHECK(lmap::chooseLanguageFor(langDir, L"de-DE") == "en");
        CHECK(lmap::chooseLanguageFor(langDir, L"") == "en");
        // Bytes that are not UTF-8 are reported, as scripts/check_translations.py does
        writeFile("ww.txt", "@name = W\na.b = caf\xE9\n");
        lmap::LanguageFile latin;
        CHECK(lmap::parseLanguageFile(langDir / "ww.txt", latin));
        CHECK(latin.problems.size() == 1 && latin.problems[0].find("UTF-8") != std::string::npos);
        // The language button shows the code itself when the file is missing
        static const lmap::UiStringDef shortTable[] = {{"language.short", L"EN"}};
        tr.load(langDir, "es", shortTable, 1);
        CHECK(lmap::languageShortLabel(tr) == L"ES");
        tr.load(langDir, "xx", shortTable, 1);
        CHECK(lmap::languageShortLabel(tr) == L"EN");  // xx.txt has no language.short: English
        // The teleport message is never cut, even inside a long accented title
        std::string longTitle;
        for (int i = 0; i < 200; ++i) longTitle += "\xC3\xA9";  // "é" x 200
        const std::string done = lmap::formatTeleportDone("Téléportation vers %s (%.0f, %.0f, Z=%.1f)", longTitle, 1.0, 2.0, 3.5);
        CHECK(done.find(longTitle) != std::string::npos && done.size() > 400);
        CHECK(done.size() > 18 && done.compare(done.size() - 14, 14, " (1, 2, Z=3.5)") == 0);
        // Language cycling ignores case: "pt-BR" in the .ini, "pt-br.txt" on disk
        {
            const auto root = std::filesystem::temp_directory_path() / "leonida_cycle_test";
            std::filesystem::remove_all(root);
            std::filesystem::create_directories(root / "data" / "lang");
            { std::ofstream(root / "data" / "lang" / "en.txt") << "@name = English\n"; }
            { std::ofstream(root / "data" / "lang" / "pt-br.txt") << "@name = Português\n"; }
            lmap::OverlayAppState cycle;
            cycle.baseDir = root;
            cycle.cfg.uiLanguage = "pt-BR";
            CHECK(cycle.nextLanguage() == "en");
            cycle.cfg.uiLanguage = "en";
            CHECK(cycle.nextLanguage() == "pt-br");
            cycle.cfg.uiLanguage = "es";  // not on disk: the first one after it
            CHECK(cycle.nextLanguage() == "pt-br");
            std::filesystem::remove_all(root);
        }
        std::filesystem::remove_all(langDir);
    }
    std::printf("[PASS] Language files: parsing, fallback, format checks\n");

    // 1c. The shipped interface languages: en.txt is the built-in table, fr.txt complete, and the
    // texts shown are those of version 1.4 (native-overlay/tests/data/ui_texts_1.4.tsv)
    {
        const auto langDir = assetsDir / "data" / "lang";
        lmap::LanguageFile en, fr, zh;
        CHECK(lmap::parseLanguageFile(langDir / "en.txt", en));
        CHECK(lmap::parseLanguageFile(langDir / "fr.txt", fr));
        CHECK(lmap::parseLanguageFile(langDir / "zh.txt", zh));
        CHECK(en.problems.empty() && fr.problems.empty() && zh.problems.empty());
        CHECK(en.name == L"English" && fr.name == L"Français" && zh.name == L"简体中文");
        CHECK(fr.locale == L"fr-FR" && zh.locale == L"zh-CN");
        CHECK(en.entries.size() == lmap::kUiStringCount && lmap::kUiStringCount > 90);
        for (const auto& [key, text] : en.entries) CHECK(text.find(L"GTA") == std::wstring::npos);
        for (size_t i = 0; i < lmap::kUiStringCount; ++i) {
            const auto& def = lmap::kUiStrings[i];
            CHECK(en.entries.count(def.key) == 1 && en.entries.at(def.key) == def.en);
            CHECK(fr.entries.count(def.key) == 1);
            CHECK(lmap::formatSpecs(fr.entries.at(def.key)) == lmap::formatSpecs(def.en));
            if (zh.entries.count(def.key)) CHECK(lmap::formatSpecs(zh.entries.at(def.key)) == lmap::formatSpecs(def.en));
        }
        const auto snapshot = std::filesystem::current_path() / "native-overlay" / "tests" / "data" / "ui_texts_1.4.tsv";
        std::ifstream tsv(snapshot, std::ios::binary);
        if (!tsv.is_open()) {
            std::printf("[SKIP] Interface texts of 1.4: %s not found (run from the repository root)\n",
                        snapshot.string().c_str());
        } else {
            auto unescapeTsv = [](const std::string& s) {
                std::string out;
                for (size_t i = 0; i < s.size(); ++i) {
                    if (s[i] == '\\' && i + 1 < s.size()) {
                        const char c = s[++i];
                        out.push_back(c == 'n' ? '\n' : c == 't' ? '\t' : c);
                    } else {
                        out.push_back(s[i]);
                    }
                }
                return lmap::MapDataStore::utf8ToWide(out);
            };
            std::string line;
            size_t checked = 0;
            // English texts reworded on purpose since 1.4 (the game is no longer named): old -> new
            const std::map<std::wstring, std::wstring> reworded = {
                {L"○ Open GTA VI world map (M / Pause Map) to project pins", L"○ Open the game's world map (M / Pause Map) to project pins"},
                {L"● Synced to GTA VI Native Map  (", L"● Synced to the game's map  ("},
            };
            size_t rewordedSeen = 0;
            while (std::getline(tsv, line)) {
                if (!line.empty() && line.back() == '\r') line.pop_back();
                if (line.empty() || line[0] == '#') continue;
                const size_t t1 = line.find('\t'), t2 = line.find('\t', t1 + 1);
                CHECK(t1 != std::string::npos && t2 != std::string::npos);
                const std::wstring wen = unescapeTsv(line.substr(0, t1));
                const std::wstring wzh = unescapeTsv(line.substr(t1 + 1, t2 - t1 - 1));
                const std::wstring wfr = unescapeTsv(line.substr(t2 + 1));
                const auto newEn = reworded.find(wen);
                const std::wstring expectedEn = newEn == reworded.end() ? wen : newEn->second;
                rewordedSeen += newEn == reworded.end() ? 0 : 1;
                bool found = en.name == wen && zh.name == wzh && fr.name == wfr;
                for (const auto& [key, text] : en.entries) {
                    if (found) break;
                    found = text == expectedEn && zh.entries.count(key) && zh.entries.at(key) == wzh && fr.entries.at(key) == wfr;
                }
                if (!found) std::fprintf(stderr, "[FAIL] 1.4 text not reproduced: %s\n", line.c_str());
                CHECK(found);
                ++checked;
            }
            CHECK(checked >= 100);
            CHECK(rewordedSeen == reworded.size());
        }
    }
    std::printf("[PASS] Interface languages: en.txt = built-in table, fr.txt complete, 1.4 texts unchanged\n");

    // 1d. Every language file shipped or contributed passes the same checks as scripts/check_translations.py
    {
        const auto langDir = assetsDir / "data" / "lang";
        for (const auto& code : lmap::Translations::availableCodes(langDir)) {
            lmap::LanguageFile file;
            CHECK(lmap::parseLanguageFile(langDir / (code + ".txt"), file));
            const auto errors = lmap::checkLanguageFile(file, lmap::kUiStrings, lmap::kUiStringCount);
            for (const auto& e : errors) std::fprintf(stderr, "[FAIL] %s.txt: %s\n", code.c_str(), e.c_str());
            CHECK(errors.empty());
            size_t missing = 0;
            for (size_t i = 0; i < lmap::kUiStringCount; ++i) missing += file.entries.count(lmap::kUiStrings[i].key) ? 0 : 1;
            if (missing) std::printf("[INFO] %s: %zu keys missing, English shown\n", code.c_str(), missing);
        }
        // A broken contribution is caught
        static const lmap::UiStringDef table[] = {{"sync.toast", L"Synced: +%d"}, {"menu.title", L"Menu"}};
        lmap::LanguageFile broken;
        broken.code = "es";
        broken.entries = {{"sync.toast", L"Sincronizado: +%s"}, {"menu.titel", L"Menú"}};
        broken.problems = {"line 4: no '='"};
        const auto errors = lmap::checkLanguageFile(broken, table, 2);
        CHECK(errors.size() == 4);  // the bad line, no @name, an unknown key, the %-codes
    }
    std::printf("[PASS] Language files pass the contribution checks\n");

    {
        auto state = std::make_unique<lmap::OverlayAppState>();
        state->cfg.overlayEnabled = true;
        state->visiblePins.resize(2001);
        for (const auto* code : {"en", "zh"}) {
            state->texts.load(assetsDir / "data" / "lang", code);
            state->hiddenByLimit = 0;
            const auto plain = lmap::UiRenderer::nativeMapBannerText(*state);
            const auto end = plain.find(L')', plain.find(L"(2001"));
            CHECK(end != std::wstring::npos);
            const std::wstring label = state->texts.text("ui.pause_map_hidden");
            CHECK(plain.find(label) == std::wstring::npos);
            state->hiddenByLimit = 3782;
            const auto shown = lmap::UiRenderer::nativeMapBannerText(*state);
            CHECK(shown == plain.substr(0, end + 1) + L", " + label + L" (3782)" + plain.substr(end + 1));
        }
        std::puts("[PASS] Hidden count follows visible pins and disappears at zero");
    }

    // 2. Native MapCam 4-matrix FullComposite projection math test (matches 0x144F1D350 + 0x142A7D600)
    lmap::Mat4Col id{};
    for (int i = 0; i < 4; ++i) id.c[i][i] = 1.0f;

    auto makePanSnap = [&](float cx, float cy) {
        lmap::Mat4Col mView = id;
        mView.c[3][0] = -cx;
        mView.c[3][1] = -cy;
        lmap::Mat4Col mProj = id;
        mProj.c[0][0] = 0.25f;
        mProj.c[1][1] = -0.25f;
        lmap::Mat4Col mScr = id;
        mScr.c[3][0] = 960.0f;
        mScr.c[3][1] = 540.0f;

        lmap::NativeMapSnapshot s{};
        s.active = true;
        s.vpW = 1920.0f;
        s.vpH = 1080.0f;
        s.zPlane = 10.0f;
        s.camCenterX = cx;
        s.camCenterY = cy;
        s.fullComposite = lmap::NativeMapCamReader::computeFullComposite(id, mView, mProj, mScr);
        return s;
    };

    lmap::NativeMapSnapshot snap = makePanSnap(1000.0f, 500.0f);
    float nx = 0.0f, ny = 0.0f;
    CHECK(snap.projectWorldToNorm(1000.0, 500.0, 10.0, nx, ny));
    CHECK(std::fabs(nx - 0.5f) < 1e-5f && std::fabs(ny - 0.5f) < 1e-5f);
    CHECK(snap.projectWorldToNorm(1400.0, 900.0, 10.0, nx, ny));
    CHECK(std::fabs(nx - (1060.0f / 1920.0f)) < 1e-5f);
    CHECK(std::fabs(ny - (440.0f / 1080.0f)) < 1e-5f);
    std::printf("[PASS] Native grcViewport 4-matrix projection math verified (exact match)\n");

    // The ground native gets 16-byte aligned buffers, whatever the caller's are: on others it faults in
    // game and ViceHook stops calling it (players were put under the land, 1.15-test2)
    {
        static std::vector<uint64_t> cells;
        static uint64_t ret[2];
        const vh::Api saved = vh::api();
        vh::api().nativeInit = [](uint64_t) { cells.clear(); };
        vh::api().nativePush64 = [](uint64_t v) { cells.push_back(v); };
        vh::api().nativeCall = []() -> uint64_t* {
            ret[0] = 0;
            if (cells.size() == 4 && cells[2] % 16 == 0 && cells[3] % 16 == 0) {
                *reinterpret_cast<float*>(cells[2]) = 12.5f;
                reinterpret_cast<float*>(cells[3])[2] = 1.0f;
                ret[0] = 1;
            }
            return ret;
        };
        alignas(16) float room[12] = {};
        for (int shift = 0; shift < 4; ++shift) {
            float z = 0.0f;
            auto* normal = reinterpret_cast<vh::Vector3*>(room + shift);
            CHECK(vh::natives::getGroundZAndNormal(vh::Vector3{1.0f, 2.0f, 3.0f, 0.0f}, &z, normal) != FALSE);
            CHECK(z == 12.5f && normal->z == 1.0f);
        }
        vh::api() = saved;
        std::printf("[PASS] Ground native: aligned buffers for any caller\n");
    }

    // The controller menu (pad_menu.h): opened by its shortcut, moved and closed on presses
    {
        using lmap::PadCommand;
        lmap::PadMenu menu;
        uint32_t hidden = 0;  // the lines the overlay hides now
        const auto look = [&](std::initializer_list<lmap::PadButton> held, int combo = 0, bool allowed = true) {
            lmap::PadState s;
            for (auto b : held) s.down[b] = true;
            return menu.update(s, combo, allowed, hidden);
        };
        CHECK(look({lmap::kPadDown}) == PadCommand::None && !menu.open());  // the D-pad alone: nothing
        CHECK(look({}) == PadCommand::None);
        CHECK(look({lmap::kPadR3}) == PadCommand::None && !menu.open());
        CHECK(look({lmap::kPadR3, lmap::kPadDown}) == PadCommand::None && menu.open() && menu.row() == 0);
        CHECK(look({lmap::kPadR3, lmap::kPadDown}) == PadCommand::None && menu.open());  // held: no second toggle
        CHECK(look({lmap::kPadR3}) == PadCommand::None && menu.row() == 0);  // down released, R3 still held
        CHECK(look({lmap::kPadR3, lmap::kPadUp}) == PadCommand::None && menu.row() == 0);  // R3 held: no move
        CHECK(look({}) == PadCommand::None && menu.open());
        CHECK(look({lmap::kPadDown}) == PadCommand::None && menu.row() == 1);
        CHECK(look({lmap::kPadDown}) == PadCommand::None && menu.row() == 1);  // held: one step only
        CHECK(look({}) == PadCommand::None);
        CHECK(look({lmap::kPadUp}) == PadCommand::None && menu.row() == 0);
        CHECK(look({}) == PadCommand::None);
        CHECK(look({lmap::kPadUp}) == PadCommand::None && menu.row() == lmap::kPadRows - 1);  // round to the bottom
        CHECK(look({}) == PadCommand::None);
        CHECK(look({lmap::kPadAccept}) == PadCommand::None && !menu.open());  // Close
        // Route and tour close it: the player drives off
        look({lmap::kPadR3, lmap::kPadDown});
        CHECK(menu.open() && look({}) == PadCommand::None);
        CHECK(look({lmap::kPadAccept}) == PadCommand::Route && !menu.open());
        look({});
        look({lmap::kPadR3, lmap::kPadDown});
        look({});
        look({lmap::kPadDown});
        look({});
        CHECK(menu.row() == 1 && look({lmap::kPadAccept}) == PadCommand::Tour && !menu.open());
        // The category line: left and right change it, Accept too, the menu stays
        look({lmap::kPadR3, lmap::kPadDown});
        for (int i = 0; i < 2; ++i) { look({}); look({lmap::kPadDown}); }
        look({});
        // Teleport: off to the item, the menu closes
        CHECK(menu.row() == static_cast<int>(lmap::PadRow::Teleport));
        CHECK(look({lmap::kPadAccept}) == PadCommand::Teleport && !menu.open());
        look({});
        look({lmap::kPadR3, lmap::kPadDown});
        for (int i = 0; i < 3; ++i) { look({}); look({lmap::kPadDown}); }
        look({});
        CHECK(menu.row() == static_cast<int>(lmap::PadRow::District));
        CHECK(look({lmap::kPadRight}) == PadCommand::DistrictNext && look({}) == PadCommand::None);
        CHECK(look({lmap::kPadLeft}) == PadCommand::DistrictPrev && look({}) == PadCommand::None);
        CHECK(look({lmap::kPadAccept}) == PadCommand::DistrictNext && menu.open());
        look({});
        look({lmap::kPadDown});
        look({});
        CHECK(menu.row() == static_cast<int>(lmap::PadRow::Category));
        CHECK(look({lmap::kPadRight}) == PadCommand::CategoryNext && look({}) == PadCommand::None);
        CHECK(look({lmap::kPadLeft}) == PadCommand::CategoryPrev && look({}) == PadCommand::None);
        CHECK(look({lmap::kPadAccept}) == PadCommand::CategoryNext && menu.open());
        // The tour's length and the search circle: left and right change them, Accept goes up, the menu stays
        look({});
        look({lmap::kPadDown});
        look({});
        CHECK(menu.row() == static_cast<int>(lmap::PadRow::TourLength));
        CHECK(look({lmap::kPadRight}) == PadCommand::TourLonger && look({}) == PadCommand::None);
        CHECK(look({lmap::kPadLeft}) == PadCommand::TourShorter && look({}) == PadCommand::None);
        CHECK(look({lmap::kPadAccept}) == PadCommand::TourLonger && menu.open());
        look({});
        look({lmap::kPadDown});
        look({});
        CHECK(menu.row() == static_cast<int>(lmap::PadRow::SearchCircle));
        CHECK(look({lmap::kPadRight}) == PadCommand::CircleLarger && look({}) == PadCommand::None);
        CHECK(look({lmap::kPadLeft}) == PadCommand::CircleSmaller && look({}) == PadCommand::None);
        // "Exact spot" hidden (no route to a circle): the move goes past it
        hidden = lmap::padRowBit(lmap::PadRow::Reveal);
        look({lmap::kPadDown});
        look({});
        CHECK(menu.row() == static_cast<int>(lmap::PadRow::Collect));
        CHECK(look({lmap::kPadAccept}) == PadCommand::Collect && menu.open());  // found: stays open
        look({});
        CHECK(look({lmap::kPadLeft}) == PadCommand::None);  // left and right only on the lines with a value
        look({});
        // Shown: it can be chosen; hidden again while on it, the menu goes to the next line
        hidden = 0;
        look({lmap::kPadUp});
        look({});
        CHECK(menu.row() == static_cast<int>(lmap::PadRow::Reveal) && look({lmap::kPadAccept}) == PadCommand::Reveal && menu.open());
        look({});
        hidden = lmap::padRowBit(lmap::PadRow::Reveal) | lmap::padRowBit(lmap::PadRow::Route);  // never the first
        look({});
        CHECK(menu.row() == static_cast<int>(lmap::PadRow::Collect));
        hidden = 0;
        // The display section: the icons on the map and the found ones shown or hidden, the minimap's mode
        look({lmap::kPadDown});
        look({});
        CHECK(menu.row() == static_cast<int>(lmap::PadRow::MapIcons));
        CHECK(look({lmap::kPadLeft}) == PadCommand::ToggleMapIcons && look({}) == PadCommand::None);
        CHECK(look({lmap::kPadAccept}) == PadCommand::ToggleMapIcons && menu.open());
        look({});
        look({lmap::kPadDown});
        look({});
        CHECK(look({lmap::kPadLeft}) == PadCommand::MinimapPrev && look({}) == PadCommand::None);
        CHECK(look({lmap::kPadRight}) == PadCommand::MinimapNext && look({}) == PadCommand::None);
        look({lmap::kPadDown});
        look({});
        CHECK(menu.row() == static_cast<int>(lmap::PadRow::Collected) && look({lmap::kPadRight}) == PadCommand::ToggleCollected);
        look({});
        look({lmap::kPadDown});
        look({});
        CHECK(menu.row() == static_cast<int>(lmap::PadRow::Close));
        for (int i = 0; i < 4; ++i) { look({lmap::kPadUp}); look({}); }  // back on "found"
        CHECK(menu.row() == static_cast<int>(lmap::PadRow::Collect));
        CHECK(look({lmap::kPadBack}) == PadCommand::None && !menu.open());
        // Opened, then the mod's menu or the game's map: closed
        look({lmap::kPadR3, lmap::kPadDown});
        CHECK(menu.open() && look({}, 0, false) == PadCommand::None && !menu.open());
        CHECK(look({lmap::kPadR3, lmap::kPadDown}, 0, false) == PadCommand::None && !menu.open());
        look({}, 0, true);
        // The shortcut again closes it; other shortcuts
        look({lmap::kPadR3, lmap::kPadDown});
        look({});
        CHECK(menu.open() && look({lmap::kPadR3, lmap::kPadDown}) == PadCommand::None && !menu.open());
        look({});
        const int sticks = static_cast<int>(lmap::PadCombo::L3R3);
        CHECK(look({lmap::kPadR3, lmap::kPadDown}, sticks) == PadCommand::None && !menu.open());
        look({}, sticks);
        CHECK(look({lmap::kPadL3, lmap::kPadR3}, sticks) == PadCommand::None && menu.open());
        look({}, sticks);
        const int left = static_cast<int>(lmap::PadCombo::R3Left);
        CHECK(look({lmap::kPadR3, lmap::kPadLeft}, left) == PadCommand::None && !menu.open());
        // Names in the .ini
        for (int c = 0; c < lmap::kPadCombos; ++c) CHECK(lmap::padComboFromName(lmap::padComboName(c), -1) == c);
        CHECK(lmap::padComboFromName("x", 3) == 3 && std::string(lmap::padComboName(9)) == "down");
        CHECK(lmap::padComboMask(0) == ((1u << lmap::kPadR3) | (1u << lmap::kPadDown)) &&
              lmap::padComboMask(sticks) == ((1u << lmap::kPadR3) | (1u << lmap::kPadL3)));
        // The game's names of its controls: joaat, lower case
        static_assert(lmap::controlHash("ganglocationcleared") == 0x7B9F9321u);
        CHECK(lmap::controlHash("INPUT_JUMP") == lmap::controlHash("input_jump"));
    }
    std::printf("[PASS] Controller menu: shortcut, moves, lines and closing\n");
    // The controller on the game's map (map_pad.h, issue 19): a button held on the card's marker, once per press
    {
        using lmap::MapPadAction;
        const uint32_t Y = lmap::MAPPAD_Y, X = lmap::MAPPAD_X;
        lmap::MapPadHold hold;
        CHECK(hold.update(Y, Y, X, true, 0.2) == MapPadAction::None && hold.holding() == MapPadAction::Collect);
        CHECK(hold.progress() > 0.3f && hold.progress() < 0.5f);
        CHECK(hold.update(Y, Y, X, true, 0.2) == MapPadAction::None);
        CHECK(hold.update(Y, Y, X, true, 0.2) == MapPadAction::Collect);  // 0.6 s: once
        CHECK(hold.update(Y, Y, X, true, 1.0) == MapPadAction::None && hold.holding() == MapPadAction::None);
        CHECK(hold.update(0, Y, X, true, 0.1) == MapPadAction::None);
        // A short press stays the game's
        CHECK(hold.update(X, Y, X, true, 0.3) == MapPadAction::None);
        CHECK(hold.update(0, Y, X, true, 0.1) == MapPadAction::None && hold.progress() == 0.0f);
        CHECK(hold.update(X, Y, X, true, 0.3) == MapPadAction::None);
        CHECK(hold.update(X, Y, X, true, 0.3) == MapPadAction::Teleport);
        hold.update(0, Y, X, true, 0.1);
        // Pressed with no marker: dropped until let go, even if a marker comes under the selector
        CHECK(hold.update(Y, Y, X, false, 0.3) == MapPadAction::None);
        CHECK(hold.update(Y, Y, X, true, 1.0) == MapPadAction::None && hold.holding() == MapPadAction::None);
        hold.update(0, Y, X, true, 0.1);
        // Both held: nothing; a button switched off (0): nothing
        CHECK(hold.update(Y | X, Y, X, true, 1.0) == MapPadAction::None);
        hold.update(0, Y, X, true, 0.1);
        CHECK(hold.update(Y, 0, X, true, 1.0) == MapPadAction::None);
        // The names in the .ini
        CHECK(lmap::mapPadButtonFromName("y", 0) == Y && lmap::mapPadButtonFromName(" LB ", 0) == lmap::MAPPAD_LB);
        CHECK(lmap::mapPadButtonFromName("none", Y) == 0 && lmap::mapPadButtonFromName("Start", X) == X);
        CHECK(std::string(lmap::mapPadButtonName(X)) == "X" && std::string(lmap::mapPadButtonName(0)) == "none");
        lmap::Config c;
        CHECK(c.mapPadCollect == Y && c.mapPadTeleport == X);
        // PlayStation reports: triangle as Y, square as X, L1 as LB, R3 as RS, each layout at its place
        uint32_t b = 0;
        uint8_t r[80] = {};
        r[0] = 0x01; r[5] = 0x88; r[6] = 0x01;  // DualShock 4, USB: triangle (d-pad none = 8), L1
        CHECK(lmap::psReportButtons(r, 64, false, b) && b == (Y | lmap::MAPPAD_LB));
        std::memset(r, 0, sizeof(r));
        r[0] = 0x11; r[7] = 0x18; r[8] = 0x80;  // DualShock 4, Bluetooth: square, R3
        CHECK(lmap::psReportButtons(r, 78, false, b) && b == (X | lmap::MAPPAD_RS));
        std::memset(r, 0, sizeof(r));
        r[0] = 0x01; r[8] = 0x28; r[9] = 0x02;  // DualSense, USB: cross, R1
        CHECK(lmap::psReportButtons(r, 64, true, b) && b == (lmap::MAPPAD_A | lmap::MAPPAD_RB));
        std::memset(r, 0, sizeof(r));
        r[0] = 0x31; r[9] = 0x48;  // DualSense, Bluetooth: circle
        CHECK(lmap::psReportButtons(r, 78, true, b) && b == lmap::MAPPAD_B);
        std::memset(r, 0, sizeof(r));
        r[0] = 0x01; r[5] = 0x88;  // DualSense's short Bluetooth report: triangle
        CHECK(lmap::psReportButtons(r, 10, true, b) && b == Y);
        r[0] = 0x05;  // an output or feature report: no buttons
        CHECK(!lmap::psReportButtons(r, 64, true, b) && !lmap::psReportButtons(r, 1, false, b));
    }
    std::printf("[PASS] Controller on the map: held buttons on the card's marker\n");
    {
        // Through stand-ins for the game: which natives are there, the buttons read, the game's controls switched off
        struct Call { uint64_t id; std::vector<uint64_t> args; };
        static std::vector<Call> calls;
        static std::set<uint64_t> present;
        static std::set<uint32_t> pressed, moved;  // IS_CONTROL_PRESSED, GET_CONTROL_UNBOUND_NORMAL
        static uint64_t ret[2];
        const vh::Api saved = vh::api();
        vh::api().nativeExists = [](uint64_t id) -> BOOL { return present.count(id) ? TRUE : FALSE; };
        vh::api().nativeInit = [](uint64_t id) { calls.push_back({id, {}}); };
        vh::api().nativePush64 = [](uint64_t v) { calls.back().args.push_back(v); };
        vh::api().nativeCall = []() -> uint64_t* {
            using namespace vh::natives;
            const Call& c = calls.back();
            ret[0] = ret[1] = 0;
            if (c.id == ID_IS_CONTROL_PRESSED) ret[0] = pressed.count(static_cast<uint32_t>(c.args.at(1))) ? 1 : 0;
            if (c.id == ID_GET_CONTROL_UNBOUND_NORMAL && moved.count(static_cast<uint32_t>(c.args.at(1)))) {
                const float one = -1.0f;  // a stick or trigger value, either way
                std::memcpy(ret, &one, sizeof(one));
            }
            if (c.id == ID_PLAYER_ID) ret[0] = 3;
            return ret;
        };
        using namespace vh::natives;
        present = {ID_IS_CONTROL_PRESSED, ID_GET_CONTROL_UNBOUND_NORMAL, ID_DISABLE_CONTROL_ACTION};
        CHECK(lmap::padMenuNativesPresent(lmap::kKnownGameBuild) && !lmap::padFiringNativesPresent());
        CHECK(!lmap::padMenuNativesPresent(lmap::kKnownGameBuild + 1));  // another build: off, as the routes
        present.erase(ID_DISABLE_CONTROL_ACTION);
        CHECK(!lmap::padMenuNativesPresent(lmap::kKnownGameBuild));
        present = {ID_PLAYER_ID, ID_DISABLE_PLAYER_FIRING};
        CHECK(lmap::padFiringNativesPresent());

        const lmap::PadControls controls;
        pressed = {lmap::controlHash("INPUT_FRONTEND_ACCEPT")};
        moved = {lmap::controlHash("INPUT_REVEAL_HUD"), lmap::controlHash("INPUT_SCRIPT_RS")};
        calls.clear();
        lmap::PadState pad = lmap::readPad(controls, false, lmap::kPadAllButtons);
        CHECK(pad.down[lmap::kPadAccept] && pad.down[lmap::kPadR3] && !pad.down[lmap::kPadDown] && !pad.down[lmap::kPadBack]);
        for (const auto& c : calls) CHECK(c.args.size() == 2 && c.args[0] == 0);  // pad 0, the control's hash
        pad = lmap::readPad(controls, true, lmap::kPadAllButtons);  // in a vehicle the D-pad has other names
        CHECK(pad.down[lmap::kPadDown] && pad.down[lmap::kPadAccept]);
        // Menu closed: only the shortcut's two buttons are asked
        calls.clear();
        pad = lmap::readPad(controls, false, lmap::padComboMask(0));
        CHECK(pad.down[lmap::kPadR3] && !pad.down[lmap::kPadAccept] && !calls.empty());
        for (const auto& c : calls) {
            const uint32_t h = static_cast<uint32_t>(c.args.at(1));
            const auto in = [&](const std::vector<uint32_t>& v) { return std::find(v.begin(), v.end(), h) != v.end(); };
            CHECK(in(controls.read[lmap::kPadR3]) || in(controls.read[lmap::kPadDown]));
        }
        // Open: the game's uses of the buttons off for this frame, shooting too on foot
        calls.clear();
        lmap::holdGameControls(controls, false, true);
        size_t off = 0, firing = 0;
        for (const auto& c : calls) {
            if (c.id == ID_DISABLE_CONTROL_ACTION) {
                CHECK(c.args.size() == 3 && c.args[0] == 0 && c.args[2] == 0);
                CHECK(std::find(controls.blockFoot.begin(), controls.blockFoot.end(), static_cast<uint32_t>(c.args[1])) !=
                      controls.blockFoot.end());
                ++off;
            } else if (c.id == ID_DISABLE_PLAYER_FIRING) {
                CHECK(c.args.size() == 2 && c.args[0] == 3 && c.args[1] == 1);  // the player PLAYER_ID gave
                ++firing;
            }
        }
        CHECK(off == controls.blockFoot.size() && firing == 1);
        CHECK(std::find(controls.blockFoot.begin(), controls.blockFoot.end(), lmap::controlHash("INPUT_ATTACK")) !=
              controls.blockFoot.end());
        calls.clear();
        lmap::holdGameControls(controls, true, true);  // in a vehicle: the vehicle's list, no shooting held
        CHECK(calls.size() == controls.blockCar.size());
        for (const auto& c : calls) CHECK(c.id == ID_DISABLE_CONTROL_ACTION);
        calls.clear();
        lmap::holdGameControls(controls, false, false);  // the shooting natives not there
        CHECK(calls.size() == controls.blockFoot.size());
        vh::api() = saved;
    }
    std::printf("[PASS] Controller menu natives: presence checked, buttons read, game controls held while open\n");

    // Teleport: when to look for the ground, when to give up
    {
        using W = lmap::TeleportWait;
        using A = W::Action;
        W w;
        w.start(1000);
        CHECK(w.tick(1016, false, true) == A::Wait);   // the flag may still be the old place's
        CHECK(w.tick(1032, false, true) == A::Wait);
        CHECK(w.tick(1048, false, true) == A::Wait);   // first tick that counts
        CHECK(w.tick(1064, false, false) == A::Wait);  // unloaded again: the count starts over
        CHECK(w.tick(1080, false, true) == A::Wait);
        CHECK(w.tick(1096, false, true) == A::Probe);
        CHECK(w.tick(3079, false, true) == A::Probe);
        CHECK(w.tick(3080, false, true) == A::GiveUp);  // loaded for 2 s, still no ground
        w.start(0);
        CHECK(w.tick(7999, false, false) == A::Wait);
        CHECK(w.tick(8000, false, false) == A::Probe);  // never loaded: one last look
        CHECK(w.tick(8016, false, false) == A::GiveUp);
        w.start(0);
        CHECK(w.tick(10000, true, false) == A::Wait);   // longer while the map is open
        CHECK(w.tick(10016, false, false) == A::Wait);  // closed: a full wait starts, no instant failure
        CHECK(w.tick(18015, false, false) == A::Wait);
        CHECK(w.tick(18016, false, false) == A::Probe);
        w.start(0);
        CHECK(w.tick(15000, true, false) == A::Probe);
        CHECK(w.tick(15016, true, false) == A::GiveUp);

        // Out at sea: water accepted alone after half a second of loaded collision, or at the last look
        w.start(0);
        for (uint64_t t = 16; t <= 64; t += 16) w.tick(t, false, true);
        CHECK(!w.waterAlone(64) && !w.waterAlone(1547) && w.waterAlone(1548));
        w.start(0);
        CHECK(!w.waterAlone(7999));
        w.tick(8000, false, false);
        CHECK(w.waterAlone(8000));

        auto z = [](bool ground, float groundZ, bool water, float waterZ, bool alone) {
            float out = -999.0f;
            return lmap::teleportArrivalZ({ground, groundZ, water, waterZ}, alone, out) ? out : -999.0f;
        };
        CHECK(std::fabs(z(true, 10.0f, false, 0.0f, false) - 11.2f) < 1e-4f);
        CHECK(std::fabs(z(true, 10.0f, true, 0.2f, true) - 11.2f) < 1e-4f);     // ground above the water
        CHECK(std::fabs(z(true, -60.0f, true, 0.2f, false) - 0.7f) < 1e-4f);    // sea floor: at the surface
        CHECK(z(false, 0.0f, true, 0.2f, false) == -999.0f);                    // the ground may still come
        CHECK(std::fabs(z(false, 0.0f, true, 0.2f, true) - 0.7f) < 1e-4f);      // open sea, no ground at all
        CHECK(z(true, -60.0f, false, 0.0f, true) == -999.0f && z(false, 0.0f, false, 0.0f, true) == -999.0f);
        CHECK(lmap::teleportSankUnderGround({true, 8.0f, false, 0.0f}, 0.8f));
        CHECK(!lmap::teleportSankUnderGround({true, 0.2f, false, 0.0f}, 0.8f));   // standing on it
        CHECK(!lmap::teleportSankUnderGround({true, -40.0f, false, 0.0f}, 0.8f));  // sea floor
        CHECK(!lmap::teleportSankUnderGround({false, 0.0f, false, 0.0f}, 0.8f));
        std::printf("[PASS] Teleport: ground wait, map closed on the way, last look, water surface\n");
    }

    // Ticked by the game: a sound while playing, the message when the map opens
    {
        lmap::CollectNotice notice;
        CHECK(notice.takeMessage(true) == 0);
        CHECK(notice.collected(1, false) && notice.takeMessage(false) == 0);
        CHECK(notice.collected(2, false) && notice.takeMessage(false) == 0);
        CHECK(notice.takeMessage(true) == 3 && notice.takeMessage(true) == 0);  // all at once, then nothing
        CHECK(!notice.collected(1, true) && notice.takeMessage(true) == 1);     // map open: message, no sound

        const std::vector<uint8_t> wav = lmap::makeCollectChime();
        uint32_t riff = 0, data = 0;
        std::memcpy(&riff, &wav[4], 4);
        std::memcpy(&data, &wav[40], 4);
        CHECK(std::memcmp(wav.data(), "RIFF", 4) == 0 && riff == wav.size() - 8 && data == wav.size() - 44);
        int peak = 0;
        for (size_t i = 44; i + 1 < wav.size(); i += 2) {
            int16_t v = 0;
            std::memcpy(&v, &wav[i], 2);
            peak = std::max(peak, std::abs(static_cast<int>(v)));
        }
        CHECK(peak > 3000 && peak < 16000);  // heard, but never loud
        std::printf("[PASS] Collected: sound while playing, message on the map\n");
    }

    // New versions: numbers compared as numbers, nothing but digits and dots kept from the address
    {
        using lmap::isNewerVersion;
        CHECK(isNewerVersion("1.17", "1.16") && isNewerVersion("v1.100", "1.99") && isNewerVersion("2.0", "1.17"));
        CHECK(isNewerVersion("1.16.1", "1.16") && !isNewerVersion("1.16.0", "1.16"));
        CHECK(!isNewerVersion("1.16", "1.16") && !isNewerVersion("1.9", "1.16") && !isNewerVersion("1.17", "1.17-test1"));
        CHECK(!isNewerVersion("", "1.16") && !isNewerVersion("latest", "1.16") && !isNewerVersion("1.17", ""));
        const std::string base = "https://github.com/dimouch-design/Leonida-Map-Tracker/releases/";
        CHECK(lmap::versionFromReleaseUrl(base + "tag/v1.16") == "1.16");
        CHECK(lmap::versionFromReleaseUrl(base + "tag/v1.16%n<b>") == "1.16");
        CHECK(lmap::versionFromReleaseUrl(base + "tag/nightly").empty() && lmap::versionFromReleaseUrl(base).empty());
        CHECK(!lmap::versionNumbers(lmap::kVersion).empty());
        std::printf("[PASS] New versions: compared as numbers, address cleaned\n");
    }

    // A new .ini opens the guide, one from before the guide does not; the answers are kept
    {
        const auto ini = std::filesystem::temp_directory_path() / "leonidanativemap_setup.ini";
        std::filesystem::remove(ini);
        lmap::Config fresh, again, before;
        CHECK(!fresh.load(ini) && !fresh.setupDone && fresh.updateCheck == -1);
        CHECK(again.load(ini) && !again.setupDone && again.updateCheck == -1);  // left before the end: offered again
        again.setupDone = true;
        again.updateCheck = 1;
        again.minimapAsked = true;
        again.save(ini);
        lmap::Config kept;
        CHECK(kept.load(ini) && kept.setupDone && kept.updateCheck == 1 && kept.minimapAsked);
        { std::ofstream old(ini, std::ios::trunc); old << "[overlay]\nui_language=fr\n"; }
        CHECK(before.load(ini) && before.setupDone && before.updateCheck == -1);
        CHECK(!before.minimapAsked);  // the minimap's pages, once
        std::filesystem::remove(ini);
        std::printf("[PASS] Setup guide: new installation told from an older one\n");
    }

    // Automatic sync delay
    {
        CHECK(lmap::syncDelayWorthLog(-1, 20, false) && !lmap::syncDelayWorthLog(20, 24, false));
        CHECK(lmap::syncDelayWorthLog(20, 30, false) && lmap::syncDelayWorthLog(30, 20, false) && lmap::syncDelayWorthLog(20, 21, true));
        using D = lmap::AutoSyncDelay;
        CHECK(D::target(1.0 / 60.0, false) == 13 && D::target(1.0 / 60.0, true) == 25);
        CHECK(D::target(0.025, true) == 40);
        CHECK(D::target(0.0, false) == 0 && D::target(1.0, true) == 117);
        D d;
        CHECK(!d.update(1.0, 0.025, 5, false) && d.valueMs() == 40);  // too few frames seen
        CHECK(d.update(1.1, 0.025, 12, false) && d.valueMs() == 23);
        // Seen in game: the measure swings between 14 and 17 ms, the delay must stay put
        double now = 2.0;
        int seen = 13;
        D swing;
        CHECK(swing.update(now, 0.0155, 12, true));
        const int steady = swing.valueMs();
        for (int i = 0; i < 1200; ++i, now += 0.016) CHECK(!swing.update(now, (i / 35) % 2 ? 0.014 : 0.017, ++seen, true));
        CHECK(swing.valueMs() == steady);
        // A lasting change is followed
        for (int i = 0; i < 400; ++i, now += 0.033) d.update(now, 0.040, ++seen, false);
        CHECK(std::abs(d.valueMs() - 40) <= 4);
        const int kept = d.valueMs();
        CHECK(!d.update(now + 9.0, 0.020, 0, false) && d.valueMs() == kept);  // map reopened: last value kept

        // Frames counted while the map moves, started over when it closes
        lmap::CameraSyncBuffer buf;
        lmap::NativeMapSnapshot s = snap;
        for (int i = 0; i < 20; ++i) {
            s.fullComposite.c[3][0] += 1.0f;
            buf.push(1.0 + i * 0.030, s);
        }
        CHECK(buf.frameSamples() == 19 && std::fabs(buf.estGameFrameSec() - 0.030) < 0.001);
        buf.clear();
        CHECK(buf.frameSamples() == 0);

        // The player's own setting is kept, and a manual step starts from the delay in use
        lmap::OverlayAppState ast;
        ast.cfg.syncDelayMs = 55;
        ast.autoSyncDelayMs = 23;
        CHECK(ast.syncDelayMs() == 55);
        ast.cfg.autoSync = true;
        CHECK(ast.syncDelayMs() == 23 && ast.cfg.syncDelayMs == 55);
        std::printf("[PASS] Automatic sync delay: formula, steadiness, own setting kept\n");
    }

    // Inverse projection + visible world rect (pins culling): round-trip and
    // containment — every world point projecting into the margin-expanded
    // viewport must lie inside the rect, rotated camera included.
    {
        double wx = 0.0, wy = 0.0;
        CHECK(snap.unprojectNormToWorld(0.5f, 0.5f, wx, wy));
        CHECK(std::fabs(wx - 1000.0) < 0.01 && std::fabs(wy - 500.0) < 0.01);
        const double pts[4][2] = {{1000.0, 500.0}, {1400.0, 900.0}, {-2000.0, 2000.0}, {4000.0, -1000.0}};
        for (const auto& p : pts) {
            float pnx = 0.0f, pny = 0.0f;
            CHECK(snap.projectWorldToNorm(p[0], p[1], 10.0, pnx, pny));
            CHECK(snap.unprojectNormToWorld(pnx, pny, wx, wy));
            CHECK(std::fabs(wx - p[0]) < 0.05 && std::fabs(wy - p[1]) < 0.05);
        }
        double minWx = 0.0, minWy = 0.0, maxWx = 0.0, maxWy = 0.0;
        CHECK(snap.visibleWorldRect(1920.0f, 1080.0f, 24.0f, minWx, minWy, maxWx, maxWy));
        CHECK(std::fabs(minWx - (-2936.0)) < 1.0 && std::fabs(maxWx - 4936.0) < 1.0);
        CHECK(std::fabs(minWy - (-1756.0)) < 1.0 && std::fabs(maxWy - 2756.0) < 1.0);

        // Rotated camera (30 deg): the corner AABB must still contain every
        // point that projects into the expanded viewport.
        lmap::NativeMapSnapshot rot = snap;
        const double th = 30.0 * 3.141592653589793 / 180.0;
        const double cs = std::cos(th), sn = std::sin(th);
        rot.fullComposite = lmap::Mat4Col{};
        rot.fullComposite.c[0][0] = static_cast<float>(0.25 * cs);
        rot.fullComposite.c[1][0] = static_cast<float>(0.25 * sn);
        rot.fullComposite.c[3][0] = static_cast<float>(960.0 - 0.25 * cs * 1000.0 - 0.25 * sn * 500.0);
        rot.fullComposite.c[0][1] = static_cast<float>(0.25 * sn);
        rot.fullComposite.c[1][1] = static_cast<float>(-0.25 * cs);
        rot.fullComposite.c[3][1] = static_cast<float>(540.0 - 0.25 * sn * 1000.0 + 0.25 * cs * 500.0);
        rot.fullComposite.c[3][3] = 1.0f;
        CHECK(rot.visibleWorldRect(1920.0f, 1080.0f, 24.0f, minWx, minWy, maxWx, maxWy));
        for (double gx = -4000.0; gx <= 6000.0; gx += 137.0) {
            for (double gy = -3000.0; gy <= 4000.0; gy += 149.0) {
                float px = 0.0f, py = 0.0f;
                if (!rot.projectWorldToDip(gx, gy, 1920.0f, 1080.0f, px, py)) continue;
                if (px >= -24.0f && px <= 1920.0f + 24.0f && py >= -24.0f && py <= 1080.0f + 24.0f) {
                    CHECK(gx >= minWx - 0.5 && gx <= maxWx + 0.5 && gy >= minWy - 0.5 && gy <= maxWy + 0.5);
                }
            }
        }
        std::printf("[PASS] Inverse projection and visible world rect verified (incl. rotated camera)\n");
    }

    // VODKA at 150% DPI reports 5160x2160, but its matrix projects into 3440x1440.
    auto vodkawide = snap;
    vodkawide.vpW = 5160.0f;
    vodkawide.vpH = 2160.0f;
    vodkawide.fullComposite.c[3][0] += 760.0f;
    vodkawide.fullComposite.c[3][1] += 180.0f;
    CHECK(vodkawide.projectWorldToNorm(1000.0, 500.0, 10.0, nx, ny));
    CHECK(std::abs(nx - 1.0f / 3.0f) < 1e-5f && std::abs(ny - 1.0f / 3.0f) < 1e-5f);
    CHECK(vodkawide.resolveProjectionExtent(3439.0f, 1440.0f));
    float sx = 0.0f, sy = 0.0f;
    CHECK(vodkawide.projectWorldToDip(1400.0, 900.0, 3439.0f / 1.5f, 1440.0f / 1.5f, sx, sy));
    CHECK(std::abs(sx * 1.5f - 1820.0f) < 0.01f && std::abs(sy * 1.5f - 620.0f) < 0.01f);
    auto matchingViewport = snap;
    CHECK(!matchingViewport.resolveProjectionExtent(1920.0f, 1080.0f));
    auto scaledProjection = snap;
    scaledProjection.vpW = 2880.0f;
    scaledProjection.vpH = 1620.0f;
    scaledProjection.fullComposite.c[3][0] += 480.0f;
    scaledProjection.fullComposite.c[3][1] += 270.0f;
    CHECK(!scaledProjection.resolveProjectionExtent(1920.0f, 1080.0f));

    // Forcing 3440x1440 in the launcher: the 4K map matrix and the 5160x2160 UI coexist.
    auto forcedOutput = snap;
    forcedOutput.vpW = 5160.0f;
    forcedOutput.vpH = 2160.0f;
    forcedOutput.fullComposite.c[3][0] += 960.0f;
    forcedOutput.fullComposite.c[3][1] += 540.0f;
    CHECK(forcedOutput.projectWorldToNorm(1000.0, 500.0, 10.0, nx, ny));
    CHECK(std::abs(nx - 1920.0f / 5160.0f) < 1e-5f && std::abs(ny - 0.5f) < 1e-5f);
    CHECK(forcedOutput.resolveProjectionExtent(3439.0f, 1440.0f));
    CHECK(forcedOutput.vpW == 3840.0f && forcedOutput.vpH == 2160.0f);
    CHECK(forcedOutput.projectWorldToDip(1400.0, 900.0, 3439.0f / 1.5f, 1440.0f / 1.5f, sx, sy));
    CHECK(std::abs(sx - (2020.0f / 3840.0f) * (3439.0f / 1.5f)) < 0.01f);
    CHECK(std::abs(sy - (980.0f / 2160.0f) * (1440.0f / 1.5f)) < 0.01f);
    lmap::MapProjectionExtent projection;
    auto movingCamera = forcedOutput;
    movingCamera.vpW = 5160.0f;
    projection.apply(movingCamera, 3439, 1440);
    CHECK(movingCamera.vpW == 3840.0f);
    movingCamera.vpW = 5160.0f;
    movingCamera.fullComposite.c[3][0] += 20.0f;
    projection.apply(movingCamera, 3439, 1440);
    CHECK(movingCamera.vpW == 3840.0f);
    movingCamera.vpW = 5160.0f;
    projection.apply(movingCamera, 2560, 1440);
    CHECK(movingCamera.vpW == 5160.0f);
    std::printf("[PASS] VODKA ultrawide projection at 150%% DPI and with forced output resolution\n");

    // 3. CameraSyncBuffer motion-sync tests (keyframe dedup, positive delay lerp, resting anchor, negative extrap + stop decay)
    {
        lmap::CameraSyncBuffer buf;
        // Game pans at 45 FPS (~22ms/frame), +100m in X per game frame; overlay polls every 8ms
        auto s0 = makePanSnap(1000.0f, 500.0f);
        auto s1 = makePanSnap(1100.0f, 500.0f);
        auto s2 = makePanSnap(1200.0f, 500.0f);
        auto s3 = makePanSnap(1300.0f, 500.0f);

        buf.push(1.000, s0);
        buf.push(1.008, s0);  // duplicate same game frame -> must NOT create staircase entry
        buf.push(1.016, s0);
        buf.push(1.022, s1);
        buf.push(1.030, s1);
        buf.push(1.044, s2);
        buf.push(1.066, s3);
        CHECK(buf.size() == 4);
        lmap::NativeMapSnapshot held{};
        CHECK(buf.holdLast(1.140, 33, held));
        CHECK(held.camCenterX == s3.camCenterX);
        // A capture missed mid-pan stays on the delayed timeline (targetT=1.047, between s2@1.044 and s3@1.066)
        CHECK(buf.holdLast(1.080, 33, held));
        CHECK(std::fabs(held.camCenterX - (1200.0f + 100.0f * 3.0f / 22.0f)) < 0.5f);
        CHECK(buf.holdLast(1.080, 0, held));
        CHECK(held.camCenterX == s3.camCenterX);
        CHECK(!buf.holdLast(1.170, 33, held));

        // Positive delay: at now=1.066 with delay=33ms -> targetT=1.033 (exact midpoint between s1@1.022 and s2@1.044)
        lmap::NativeMapSnapshot out{};
        CHECK(buf.sample(1.066, 33, out));
        CHECK(std::fabs(out.camCenterX - 1150.0f) < 0.5f);
        CHECK(out.projectWorldToNorm(1150.0, 500.0, 10.0, nx, ny));
        CHECK(std::fabs(nx - 0.5f) < 1e-4f);

        // Zero delay: returns freshest keyframe immediately
        CHECK(buf.sample(1.066, 0, out));
        CHECK(std::fabs(out.camCenterX - 1300.0f) < 1e-4f);

        // Negative delay (-11ms) while actively moving: extrapolates half a frame ahead (1350.0)
        CHECK(buf.sample(1.066, -11, out));
        CHECK(std::fabs(out.camCenterX - 1350.0f) < 1.0f);

        // Once stopped (age > 2.6 * dt), negative delay settles cleanly to exact resting position (1300.0)
        CHECK(buf.sample(1.140, -11, out));
        CHECK(std::fabs(out.camCenterX - 1300.0f) < 1e-4f);

        // Resting anchor test: idle for 2 seconds, then starts panning to s4@3.140
        buf.push(3.124, s3);  // last seen stationary
        auto s4 = makePanSnap(1400.0f, 500.0f);
        buf.push(3.140, s4);
        // The anchor is spread one estimated game frame back (est ~= 21 ms after
        // the 22 ms gaps above), not placed at the last poll that saw s3: the
        // delayed sample starts moving earlier instead of holding still for the
        // whole sync delay and then crossing a game frame of motion in 4 ms.
        // Sample at now=3.172 with delay=40ms -> targetT=3.132, between
        // anchor@3.119 and s4@3.140: 1300 + 100 * 0.619 ~= 1361.9.
        CHECK(buf.sample(3.172, 40, out));
        CHECK(std::fabs(out.camCenterX - 1361.9f) < 1.0f);

        // One long game frame (110 ms) in the middle of a pan: the pins hold, then follow the map
        buf.push(3.162, makePanSnap(1500.0f, 500.0f));
        buf.push(3.268, makePanSnap(1500.0f, 500.0f));
        buf.push(3.272, makePanSnap(2000.0f, 500.0f));
        CHECK(buf.sample(3.300, 40, out));  // targetT=3.260: the map has not jumped yet
        CHECK(std::fabs(out.camCenterX - 1500.0f) < 1.0f);
        CHECK(buf.sample(3.312, 40, out));
        CHECK(std::fabs(out.camCenterX - 2000.0f) < 1.0f);
    }
    std::printf("[PASS] CameraSyncBuffer latency compensation, dedup, resting anchor & stop-decay verified\n");

    {
        // The mouse over the map: Windows sends the wheel to the window under the cursor, so the
        // overlay must let it through to the game's window (another thread) while the menu is closed,
        // and keep it while the menu is open. Two small real windows, no input sent.
        WNDCLASSW wc{};
        wc.lpfnWndProc = DefWindowProcW;
        wc.hInstance = GetModuleHandleW(nullptr);
        wc.lpszClassName = L"LeonidaVerifyMouseWnd";
        RegisterClassW(&wc);
        std::atomic<HWND> game{nullptr};
        std::atomic<bool> created{false};
        std::thread gameThread([&] {
            HWND h = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, wc.lpszClassName, L"",
                                     WS_POPUP, 0, 0, 40, 40, nullptr, nullptr, wc.hInstance, nullptr);
            ShowWindow(h, SW_SHOWNOACTIVATE);
            game = h;
            created = true;
            MSG m;
            while (GetMessageW(&m, nullptr, 0, 0) > 0) {
                if (m.message == WM_APP) break;
                DispatchMessageW(&m);
            }
            if (h) DestroyWindow(h);
        });
        while (!created) Sleep(1);
        HWND overlay = CreateWindowExW(lmap::overlayExStyle(false), wc.lpszClassName, L"", WS_POPUP,
                                       0, 0, 40, 40, nullptr, nullptr, wc.hInstance, nullptr);
        HWND under[4] = {};
        const bool menu[4] = {false, true, false, true};
        for (int i = 0; i < 4; ++i) {
            lmap::applyOverlayStyle(overlay, menu[i]);
            ShowWindow(overlay, SW_SHOWNOACTIVATE);
            SetWindowPos(overlay, HWND_TOPMOST, 0, 0, 0, 0,
                         SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_FRAMECHANGED);
            under[i] = WindowFromPoint(POINT{20, 20});
        }
        // A game that puts itself "always on top" comes in front of the overlay: seen, and undone (#24)
        CHECK(lmap::windowAbove(overlay, game) && !lmap::windowAbove(game, overlay));
        SetWindowPos(game, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
        CHECK(!lmap::windowAbove(overlay, game));
        SetWindowPos(overlay, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
        CHECK(lmap::windowAbove(overlay, game));
        DestroyWindow(overlay);
        // Copy mode (Wine): the picture given by UpdateLayeredWindow, its backdrop black at alpha 1 with the menu open
        HWND copied = CreateWindowExW(lmap::overlayExStyle(false, true), wc.lpszClassName, L"", WS_POPUP,
                                      0, 0, 40, 40, nullptr, nullptr, wc.hInstance, nullptr);
        HWND underCopied[2] = {};
        {
            BITMAPINFO bi{};
            bi.bmiHeader.biSize = sizeof(bi.bmiHeader);
            bi.bmiHeader.biWidth = 40;
            bi.bmiHeader.biHeight = -40;
            bi.bmiHeader.biPlanes = 1;
            bi.bmiHeader.biBitCount = 32;
            HDC dc = CreateCompatibleDC(nullptr);
            void* bits = nullptr;
            HBITMAP bmp = CreateDIBSection(dc, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
            HGDIOBJ old = SelectObject(dc, bmp);
            for (int i = 0; i < 2; ++i) {
                const bool open = i == 1;
                std::fill_n(static_cast<uint32_t*>(bits), 40 * 40, open ? 0x01000000u : 0u);
                lmap::applyOverlayStyle(copied, open, true);
                POINT from{0, 0};
                SIZE size{40, 40};
                BLENDFUNCTION blend{AC_SRC_OVER, 0, 255, AC_SRC_ALPHA};
                CHECK(UpdateLayeredWindow(copied, nullptr, nullptr, &size, dc, &from, 0, &blend, ULW_ALPHA));
                ShowWindow(copied, SW_SHOWNOACTIVATE);
                SetWindowPos(copied, HWND_TOPMOST, 0, 0, 0, 0,
                             SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_FRAMECHANGED);
                underCopied[i] = WindowFromPoint(POINT{20, 20});
            }
            SelectObject(dc, old);
            DeleteObject(bmp);
            DeleteDC(dc);
        }
        DestroyWindow(copied);
        const HWND gameWnd = game;
        PostMessageW(gameWnd, WM_APP, 0, 0);
        gameThread.join();
        CHECK(gameWnd && overlay);
        CHECK(under[1] == overlay && under[3] == overlay);  // menu open: its list scrolls
        CHECK(under[0] == gameWnd && under[2] == gameWnd);  // menu closed: the map zooms
        CHECK(copied && underCopied[0] == gameWnd && underCopied[1] == copied);
    }
    std::printf("[PASS] Overlay window: the mouse wheel goes to the game, to the menu while it is open (copy mode too)\n");

    // 4. Load Gamersky + MapGenie datasets
    // Keep the long-lived overlay fixture off this test runner's stack.
    const auto overlayState = std::make_unique<lmap::OverlayAppState>();
    auto& st = *overlayState;
    st.baseDir = assetsDir;
    st.cfg = cfg;
    st.nativeMap = snap;
    CHECK(st.data.loadAll(assetsDir));
    CHECK(verifyCategoryCatalog(assetsDir) == 0);
    CHECK(st.data.gamersky.markers.size() > 4000);
    CHECK(st.data.mapgenie.markers.size() > 4000);
    {
        // Routes: the key while playing goes to the nearest marker left in the filters; found, on to the next of its
        // category; a destination of the player's own ends it; without the game's functions, only a message
        auto& ds = st.data.datasetFor(st.cfg.source == lmap::MapSource::Gamersky ? lmap::MapSource::Gamersky
                                                                                   : lmap::MapSource::MapGenie);
        int first = -1;
        for (int i = 0; i < static_cast<int>(ds.markers.size()) && first < 0; ++i) {
            const auto& m = ds.markers[i];
            if (m.catIndex < 0 || m.collectedCached || !ds.categories[m.catIndex].enabled) continue;
            int sameCat = 0;
            for (const auto& o : ds.markers) sameCat += o.catIndex == m.catIndex && !o.collectedCached;
            if (sameCat >= 3) first = i;
        }
        CHECK(first >= 0);
        const lmap::MarkerRef firstRef{ds.source, first};
        const auto& m0 = ds.markers[first];
        double d = -1.0;
        CHECK(st.data.nearestUncollectedRef(st.cfg.source, m0.wx, m0.wy, ds.source, m0.catIndex, {}, &d) == firstRef && d == 0.0);
        const lmap::MarkerRef other = st.data.nearestUncollectedRef(st.cfg.source, m0.wx, m0.wy, ds.source, m0.catIndex, firstRef);
        CHECK(other.valid() && other != firstRef && ds.markers[other.index].catIndex == m0.catIndex);

        const bool savedMap = st.nativeMap.active, savedMenu = st.menuOpen;
        st.nativeMap.active = false;
        st.menuOpen = false;
        lmap::SharedBridge rb;
        lmap::InputController ri;
        lmap::PlayerTelemetry pt{};
        pt.valid = true;
        pt.wx = m0.wx + st.cfg.offsetWx;
        pt.wy = m0.wy + st.cfg.offsetWy;
        lmap::RouteRequest req;
        ri.performRoute(st, rb, pt);  // the game's functions not there: nothing asked of it
        CHECK(!rb.takeRoute(req) && !st.routeMarker.valid());
        rb.routesAvailable = true;
        rb.routeKeyRequested = true;  // through ViceHook, map closed: ignored (under VISE it comes late, after the map)
        ri.updateFrame(st, rb, pt, nullptr, 96.0f, 0.016);
        CHECK(!rb.takeRoute(req) && !st.routeMarker.valid());
        {
            // The markers' key, the same: a press made on the map comes again through ViceHook once it has closed
            const bool shown = st.cfg.overlayEnabled;
            rb.toggleOverlayRequested = true;
            ri.updateFrame(st, rb, pt, nullptr, 96.0f, 0.016);
            CHECK(st.cfg.overlayEnabled == shown && !rb.toggleOverlayRequested);
            st.nativeMap.active = true;  // on the map it is taken
            rb.toggleOverlayRequested = true;
            ri.updateFrame(st, rb, pt, nullptr, 96.0f, 0.016);
            CHECK(st.cfg.overlayEnabled != shown);
            st.cfg.overlayEnabled = shown;
            st.nativeMap.active = false;
        }
        ri.performRoute(st, rb, pt);  // the key read by the overlay while playing
        CHECK(rb.takeRoute(req) && !req.clear && st.routeMarker.valid());
        const lmap::MarkerRef routed = st.routeMarker;
        CHECK(ds.markers[routed.index].catIndex >= 0 && std::hypot(req.wx - pt.wx, req.wy - pt.wy) < 1.0);
        // Found: on to the nearest one left of the same category
        pt.waypointActive = true;
        pt.waypointWx = req.wx;
        pt.waypointWy = req.wy;
        const int routedCat = ds.markers[routed.index].catIndex;
        ds.markers[routed.index].collectedCached = true;
        ri.updateFrame(st, rb, pt, nullptr, 96.0f, 2.5);
        CHECK(rb.takeRoute(req) && !req.clear && st.routeMarker.valid() && st.routeMarker != routed &&
              ds.markers[st.routeMarker.index].catIndex == routedCat);
        // A destination of the player's own somewhere else: the mod's route ends, nothing is asked
        pt.waypointWx = req.wx + 500.0;
        ri.updateFrame(st, rb, pt, nullptr, 96.0f, 2.5);
        CHECK(!st.routeMarker.valid() && !rb.takeRoute(req));
        ds.markers[routed.index].collectedCached = false;
        {
            // #46. Asked on the map, where the script sleeps, while the game has another destination: the route is
            // still the mod's when the map closes, however long it stayed open
            auto wait = [&](double seconds) { ri.updateFrame(st, rb, pt, nullptr, 96.0f, seconds); };
            auto shown = [&](bool own) {  // the script did what was asked, and read it back
                CHECK(rb.takeRoute(req) && !req.clear);
                pt.waypointActive = true;
                pt.waypointOwn = own;
                pt.waypointWx = req.wx;
                pt.waypointWy = req.wy;
                return 0;
            };
            const lmap::PlayerTelemetry players = pt;  // the player's own destination, 500 m away
            ri.performRoute(st, rb, pt);
            const lmap::MarkerRef target = st.routeMarker;
            CHECK(target.valid() && rb.routePending() && st.routeOn(pt) && !st.routeReplaces);
            for (int i = 0; i < 4; ++i) wait(2.5);
            CHECK(st.routeMarker == target && st.routeWaiting);
            CHECK(rb.takeRoute(req) && !req.clear);
            wait(0.016);  // done, not read back yet
            CHECK(st.routeMarker == target && !st.routeWaiting);
            pt.waypointOwn = true;
            pt.waypointWx = req.wx;
            pt.waypointWy = req.wy;
            wait(2.5);
            CHECK(st.routeMarker == target && !rb.routePending());
            // route_next=0, the marker found: the route goes, the mod's own only
            st.cfg.routeNext = false;
            ds.markers[target.index].collectedCached = true;
            wait(0.016);
            CHECK(!st.routeMarker.valid() && rb.takeRoute(req) && req.clear && req.ownOnly);
            ds.markers[target.index].collectedCached = false;
            // In the player's destination (no GPS route of the mod's own): that one is taken off
            pt = players;
            ri.performRoute(st, rb, pt);
            CHECK(shown(false) == 0);
            wait(2.5);
            ds.markers[st.routeMarker.index].collectedCached = true;
            const lmap::MarkerRef second = st.routeMarker;
            wait(0.016);
            CHECK(!st.routeMarker.valid() && rb.takeRoute(req) && req.clear && !req.ownOnly);
            ds.markers[second.index].collectedCached = false;
            // The player missing for a moment: the next one is looked for once they are back, nothing forgotten
            st.cfg.routeNext = true;
            pt = players;
            ri.performRoute(st, rb, pt);
            CHECK(shown(true) == 0);
            const lmap::MarkerRef third = st.routeMarker;
            ds.markers[third.index].collectedCached = true;
            pt.valid = false;
            wait(2.5);
            CHECK(st.routeMarker == third && !rb.routePending());
            pt.valid = true;
            wait(0.016);
            CHECK(st.routeMarker.valid() && st.routeMarker != third && rb.takeRoute(req) && !req.clear);
            ds.markers[third.index].collectedCached = false;
            // Taken off before the map closes: the player's destination stays
            st.routeMarker = {};
            pt = players;
            ri.performRoute(st, rb, pt);
            ri.onPadCommand(st, rb, pt, lmap::PadCommand::Route);
            CHECK(!st.routeMarker.valid() && rb.takeRoute(req) && req.clear && req.ownOnly);
            // The same over a route the mod had put in the player's destination: that one goes
            ri.performRoute(st, rb, pt);
            CHECK(shown(false) == 0);
            ri.performRoute(st, rb, pt);
            CHECK(st.routeReplaces);
            ri.onPadCommand(st, rb, pt, lmap::PadCommand::Route);
            CHECK(!st.routeMarker.valid() && rb.takeRoute(req) && req.clear && !req.ownOnly);
            pt = players;
            std::puts("[PASS] A route asked on the map, or whose marker is found, is never left without its button");
        }
        {
            // The Route key takes the route off from a marker on the same spot, or from the route's mark alone
            const auto savedCam = st.nativeMap;
            const auto savedHover = st.hoveredMarker, savedPin = st.pinnedMarker;
            const float savedX = st.mouseX, savedY = st.mouseY;
            const bool savedOverlay = st.cfg.overlayEnabled, savedCard = st.cfg.showDetailOnHover;
            st.cfg.overlayEnabled = st.cfg.showDetailOnHover = true;
            st.pinnedMarker = {};
            auto route = [&]() {
                st.nativeMap.active = false;
                st.hoveredMarker = {};
                st.routeMarker = {};
                ri.performRoute(st, rb, pt);
                CHECK(rb.takeRoute(req) && !req.clear);
                pt.waypointActive = pt.waypointOwn = true;
                pt.waypointWx = req.wx;
                pt.waypointWy = req.wy;
                st.nativeMap.active = true;
                return 0;
            };
            CHECK(route() == 0);
            const lmap::MarkerRef to = st.routeMarker;
            const lmap::MarkerRef beside{to.source, to.index ? to.index - 1 : to.index + 1};
            auto& neighbour = ds.markers[beside.index];
            const auto wasWx = neighbour.wx, wasWy = neighbour.wy;
            neighbour.wx = st.routeWx - st.cfg.offsetWx + 1.0;
            neighbour.wy = st.routeWy - st.cfg.offsetWy;
            st.hoveredMarker = beside;
            CHECK(st.onRouteSpot(beside));
            ri.performRoute(st, rb, pt);
            CHECK(!st.routeMarker.valid() && rb.takeRoute(req) && req.clear && req.ownOnly);
            CHECK(!st.onRouteSpot(beside));
            // Farther away it is another place: the route goes there
            CHECK(route() == 0);
            neighbour.wx = st.routeWx - st.cfg.offsetWx + 12.0;
            st.hoveredMarker = beside;
            ri.performRoute(st, rb, pt);
            CHECK(st.routeMarker == beside && rb.takeRoute(req) && !req.clear);
            neighbour.wx = wasWx;
            neighbour.wy = wasWy;
            // No marker under the pointer: on the mark it goes, beside it nothing is asked
            CHECK(route() == 0);
            st.nativeMap.camCenterX = st.routeWx;
            st.nativeMap.camCenterY = st.routeWy;
            float markX = 0.0f, markY = 0.0f;
            if (st.nativeMap.projectWorldToDip(st.routeWx, st.routeWy, st.nativeMap.terrainOrPlaneZ(st.routeWx, st.routeWy),
                                               st.viewW, st.viewH, markX, markY)) {
                st.mouseX = markX + 60.0f;
                st.mouseY = markY;
                ri.performRoute(st, rb, pt);
                CHECK(st.routeMarker.valid() && !rb.routePending());
                st.mouseX = markX + 5.0f;
                ri.performRoute(st, rb, pt);
                CHECK(!st.routeMarker.valid() && rb.takeRoute(req) && req.clear && req.ownOnly);
                CHECK(!st.pointerOnRoute());
                std::puts("[PASS] The Route key on the route's mark, or on a marker beside it, takes the route off");
            } else {
                CHECK(!"the map of the test does not project the route");
            }
            st.routeMarker = {};
            st.nativeMap = savedCam;
            st.hoveredMarker = savedHover;
            st.pinnedMarker = savedPin;
            st.mouseX = savedX;
            st.mouseY = savedY;
            st.cfg.overlayEnabled = savedOverlay;
            st.cfg.showDetailOnHover = savedCard;
        }
        st.nativeMap.active = savedMap;
        st.menuOpen = savedMenu;
        // route_key and route_next are kept
        lmap::Config rc;
        CHECK(rc.routeKey == 'U' && rc.routeNext && rc.key(lmap::KeyAction::Route) == 'U');
        rc.setKey(lmap::KeyAction::Route, 'Y');
        rc.routeNext = false;
        CHECK(rc.save(tmpIni));
        lmap::Config rr;
        CHECK(rr.load(tmpIni) && rr.routeKey == 'Y' && !rr.routeNext);
        // route_slot: 2 unless asked, 0 is the player's destination
        CHECK(rc.routeSlot == lmap::kGpsRouteDefaultSlot && rr.routeSlot == 2);
        rc.routeSlot = 0;
        CHECK(rc.save(tmpIni) && rr.load(tmpIni) && rr.routeSlot == 0);
        // The mod's own GPS route (gps_route.h): the game's calls in their order
        {
            std::string calls;
            int nextBlip = 7;
            bool blipsLive = true, startOk = true;
            lmap::GpsRouteOps ops;
            ops.addBlip = [&](double, double, double) { calls += 'a'; return nextBlip; };
            ops.blipExists = [&](int b) { return blipsLive && b != 0; };
            ops.removeBlip = [&](int) { calls += 'r'; };
            ops.start = [&](int slot, int blip) { calls += 's'; return startOk && slot == 2 && blip == nextBlip; };
            ops.stop = [&](int) { calls += 'x'; };
            lmap::GpsRoute gr;
            CHECK(!gr.active());
            gr.clear(ops);
            gr.poll(ops);
            CHECK(calls.empty());
            CHECK(gr.set(ops, 2, 10.0, 20.0, 3.0) && gr.active() && gr.wx() == 10.0 && gr.wy() == 20.0 && calls == "as");
            nextBlip = 8;  // another target: the route before goes first, its route then its blip
            calls.clear();
            CHECK(gr.set(ops, 2, 30.0, 40.0, 3.0) && gr.wx() == 30.0 && calls == "xras");
            calls.clear();
            gr.clear(ops);
            CHECK(!gr.active() && calls == "xr");
            // Refused by VISE: the blip is taken back, nothing is left on
            startOk = false;
            calls.clear();
            CHECK(!gr.set(ops, 2, 1.0, 2.0, 3.0) && !gr.active() && calls == "asr");
            // Slots 0 (the player's) and past 255 are never the mod's
            calls.clear();
            CHECK(!gr.set(ops, 0, 1.0, 2.0, 3.0) && !gr.set(ops, 256, 1.0, 2.0, 3.0) && calls.empty());
            // The game dropped the blip (another save): the route is over, the blip is not removed twice
            startOk = true;
            CHECK(gr.set(ops, 2, 1.0, 2.0, 3.0));
            blipsLive = false;
            calls.clear();
            gr.poll(ops);
            CHECK(!gr.active() && calls == "x");
        }
        // The marker's name on the game's card (blip_text.h): no markup, no control characters, not too long
        {
            CHECK(lmap::blipTextFor("Montre \xE2\x80\x93 Or") == "Montre \xE2\x80\x93 Or");
            CHECK(lmap::blipTextFor("  <b>Badge</b> ~r~Bronze\n ") == "bBadge/b rBronze");
            CHECK(lmap::blipTextFor("a\tb") == "a b" && lmap::blipTextFor("~<>\x01").empty() && lmap::blipTextFor("").empty());
            CHECK(lmap::blipTextFor("\xC3\xA9t\xC3") == "\xC3\xA9t");  // a cut character is left out
            const std::string longName(100, 'x');
            CHECK(lmap::blipTextFor(longName).size() == lmap::kBlipTextMaxChars);
            std::string accents;
            for (int i = 0; i < 60; ++i) accents += "\xC3\xA9";
            CHECK(lmap::blipTextFor(accents).size() == 2 * lmap::kBlipTextMaxChars);  // whole characters only
            // The object the game reads: at +0x18 the provider, whose fourth method gives the words
            const std::string words = "Badge";
            lmap::BlipText text(words);
            const uint64_t* object = reinterpret_cast<const uint64_t*>(text.object());
            CHECK(object[0] == 0 && object[1] == 0 && object[2] == 0 && object[3] != 0);
            struct Seen { const void* const* methods; const char* text; };
            const Seen* seen = reinterpret_cast<const Seen*>(object[3]);
            CHECK(seen->methods[0] == nullptr && seen->methods[3] != nullptr && seen->text == words.c_str());
            CHECK(std::string(text.provide()) == "Badge");
        }
        {
            lmap::Config bc;
            CHECK(bc.blipNames);
            bc.blipNames = false;
            lmap::Config br;
            CHECK(bc.save(tmpIni) && br.load(tmpIni) && !br.blipNames);
        }
    }
    std::printf("[PASS] Routes: the nearest one left, the next of its category once found, the player's own destination respected\n");
    {
        // Tours: the nearest points, in an order with no needless back and forth
        std::vector<lmap::TourPoint> line;
        for (int i = 0; i < 8; ++i) line.push_back({static_cast<double>((i * 5) % 8) * 100.0, 0.0, i});  // shuffled
        auto order = lmap::planTour(line, -50.0, 0.0, 5);
        CHECK(order.size() == 5);
        for (size_t i = 0; i < order.size(); ++i) CHECK(order[i].x == static_cast<double>(i) * 100.0);  // 0..400 in a row
        // A zigzag the greedy walk would cross is untangled: never longer than the greedy one
        std::vector<lmap::TourPoint> square = {{0, 0, 0}, {100, 100, 1}, {100, 0, 2}, {0, 100, 3}, {50, 210, 4}};
        auto sq = lmap::planTour(square, -10.0, -10.0, 5);
        double best = 1e18;  // every order of the five
        std::vector<lmap::TourPoint> perm = square;
        std::sort(perm.begin(), perm.end(), [](const auto& a, const auto& b) { return a.id < b.id; });
        do best = std::min(best, lmap::tourLength(perm, -10.0, -10.0));
        while (std::next_permutation(perm.begin(), perm.end(), [](const auto& a, const auto& b) { return a.id < b.id; }));
        CHECK(sq.size() == 5 && lmap::tourLength(sq, -10.0, -10.0) <= best + 1.0);
        CHECK(lmap::planTour({}, 0.0, 0.0, 5).empty() && lmap::planTour(line, 0.0, 0.0, 0).empty());

        // A tour of the filters while playing: stop after stop, reached then left behind, or found
        const bool savedMap = st.nativeMap.active, savedMenu = st.menuOpen;
        st.nativeMap.active = false;
        st.menuOpen = false;
        lmap::SharedBridge tb;
        tb.routesAvailable = true;
        lmap::InputController ti;
        auto& ds = st.data.datasetFor(st.cfg.source == lmap::MapSource::Gamersky ? lmap::MapSource::Gamersky
                                                                                   : lmap::MapSource::MapGenie);
        const lmap::Marker* any = nullptr;
        for (const auto& m : ds.markers) if (m.catIndex >= 0 && !m.collectedCached && ds.categories[m.catIndex].enabled) { any = &m; break; }
        CHECK(any != nullptr);
        lmap::PlayerTelemetry pt{};
        pt.valid = true;
        pt.wx = any->wx + st.cfg.offsetWx;
        pt.wy = any->wy + st.cfg.offsetWy;
        st.cfg.tourLength = 5;
        ti.performRoute(st, tb, pt, true);
        lmap::RouteRequest req;
        CHECK(st.tourActive() && st.tourStops.size() == 5 && st.tourIndex == 0 && tb.takeRoute(req) && !req.clear);
        auto step = [&](double x, double y) {  // the player somewhere, a few seconds later
            pt.wx = x;
            pt.wy = y;
            pt.waypointActive = true;
            pt.waypointWx = st.routeWx;
            pt.waypointWy = st.routeWy;
            ti.updateFrame(st, tb, pt, nullptr, 96.0f, 2.5);
        };
        // The nearest stop left from where the player is (not the order planned at the start)
        auto nearestLeft = [&](double x, double y) {
            lmap::MarkerRef best;
            double bestD = -1.0;
            for (size_t i = st.tourIndex; i < st.tourStops.size(); ++i) {
                const auto& c = ds.markers[st.tourStops[i].index];
                if (c.collectedCached) continue;
                const double d = std::hypot(c.wx + st.cfg.offsetWx - x, c.wy + st.cfg.offsetWy - y);
                if (bestD < 0.0 || d < bestD) { best = st.tourStops[i]; bestD = d; }
            }
            return best;
        };
        CHECK(st.routeMarker == st.tourStops[0]);
        // At stop 1, then 200 m from it: on to the nearest stop left from there
        step(st.routeWx, st.routeWy);
        CHECK(st.tourIndex == 0 && st.tourReached && !tb.takeRoute(req));
        const double s1x = st.routeWx, s1y = st.routeWy;
        st.tourIndex = 1;  // what nearestLeft looks at: the stops after the first
        const lmap::MarkerRef expected = nearestLeft(s1x + 200.0, s1y);
        st.tourIndex = 0;
        step(s1x + 200.0, s1y);
        CHECK(st.tourIndex == 1 && !st.tourReached && tb.takeRoute(req) && st.routeMarker == expected);
        // The stop routed to found where it is, and the next one in the list found meanwhile: both skipped
        const lmap::MarkerRef a = st.tourStops[1], b = st.tourStops[2];
        ds.markers[a.index].collectedCached = true;
        ds.markers[b.index].collectedCached = true;
        step(pt.wx, pt.wy);
        CHECK(st.tourIndex == 3 && tb.takeRoute(req) && st.routeMarker != a && st.routeMarker != b &&
              !ds.markers[st.routeMarker.index].collectedCached);
        ds.markers[a.index].collectedCached = false;
        ds.markers[b.index].collectedCached = false;
        // The last ones found: the tour ends and the game's destination is taken off
        const lmap::MarkerRef c3 = st.tourStops[3], c4 = st.tourStops[4];
        ds.markers[c3.index].collectedCached = true;
        ds.markers[c4.index].collectedCached = true;
        step(pt.wx, pt.wy);
        CHECK(!st.tourActive() && !st.routeMarker.valid() && tb.takeRoute(req) && req.clear);
        ds.markers[c3.index].collectedCached = false;
        ds.markers[c4.index].collectedCached = false;
        // A destination of the player's own ends a tour too
        pt.wx = any->wx + st.cfg.offsetWx;
        pt.wy = any->wy + st.cfg.offsetWy;
        pt.waypointActive = false;
        ti.performRoute(st, tb, pt, true);
        CHECK(st.tourActive() && tb.takeRoute(req));
        pt.waypointActive = true;
        pt.waypointWx = st.routeWx + 400.0;
        pt.waypointWy = st.routeWy;
        ti.updateFrame(st, tb, pt, nullptr, 96.0f, 2.5);
        CHECK(!st.tourActive() && !tb.takeRoute(req));
        st.cfg.tourLength = 10;
        st.nativeMap.active = savedMap;
        st.menuOpen = savedMenu;
        lmap::Config tc;
        CHECK(tc.tourLength == 10);
        tc.tourLength = 7;
        CHECK(tc.save(tmpIni));
        lmap::Config tr2;
        CHECK(tr2.load(tmpIni) && tr2.tourLength == 7);
    }
    std::printf("[PASS] Tours: nearest stops in a sensible order, on when reached and left or found, ended by the player\n");
    {
        // The controller menu's lines, through InputController: route, tour, category, found
        const bool savedMap = st.nativeMap.active, savedMenu = st.menuOpen;
        const auto savedProgress = st.data.progressPath;  // "found" writes it: not in the assets
        st.data.progressPath = std::filesystem::temp_directory_path() / "leonidanativemap_test_progress.json";
        st.nativeMap.active = false;
        st.menuOpen = false;
        lmap::SharedBridge pb;
        lmap::InputController pi;
        auto& ds = st.data.datasetFor(st.cfg.source == lmap::MapSource::Gamersky ? lmap::MapSource::Gamersky
                                                                                   : lmap::MapSource::MapGenie);
        const lmap::Marker* any = nullptr;
        for (const auto& m : ds.markers) if (m.catIndex >= 0 && !m.collectedCached && ds.categories[m.catIndex].enabled) { any = &m; break; }
        CHECK(any != nullptr);
        lmap::PlayerTelemetry pt{};
        pt.valid = true;
        pt.wx = any->wx + st.cfg.offsetWx + 3000.0;  // away from it: the nearest of a category is not of the filters
        pt.wy = any->wy + st.cfg.offsetWy;
        lmap::RouteRequest req;
        st.padCat = -1;
        st.routeMarker = {};
        st.tourStops.clear();
        st.toastTimer = 0.0;
        pi.onPadCommand(st, pb, pt, lmap::PadCommand::Route);  // the game's functions not there: a message only
        CHECK(!pb.takeRoute(req) && !st.routeMarker.valid() && st.toastTimer > 0.0);
        pb.routesAvailable = true;
        // The filters first, then each category shown with something left; back to the filters before the first
        pi.onPadCommand(st, pb, pt, lmap::PadCommand::CategoryNext);
        const lmap::Category* cat = st.padCategory();
        CHECK(cat && cat->enabled && cat->collectedCount < cat->totalCount);
        const int firstCat = st.padCat;
        pi.onPadCommand(st, pb, pt, lmap::PadCommand::CategoryNext);
        CHECK(st.padCategory() && st.padCat != firstCat);
        pi.onPadCommand(st, pb, pt, lmap::PadCommand::CategoryPrev);
        CHECK(st.padCat == firstCat);
        pi.onPadCommand(st, pb, pt, lmap::PadCommand::CategoryPrev);
        CHECK(st.padCat == -1 && !st.padCategory());
        pi.onPadCommand(st, pb, pt, lmap::PadCommand::CategoryPrev);  // round to the last
        CHECK(st.padCategory() != nullptr);
        st.padCat = -1;
        pi.onPadCommand(st, pb, pt, lmap::PadCommand::CategoryNext);
        CHECK(st.padCat == firstCat);
        // Route: the nearest of that category
        pi.onPadCommand(st, pb, pt, lmap::PadCommand::Route);
        CHECK(pb.takeRoute(req) && !req.clear && st.routeMarker.valid() && st.routeMarker.source == st.padCatSource &&
              ds.markers[st.routeMarker.index].catIndex == firstCat && !st.tourActive());
        const lmap::MarkerRef nearestOfCat = st.data.nearestUncollectedRef(st.cfg.source, pt.wx - st.cfg.offsetWx,
                                                                         pt.wy - st.cfg.offsetWy, st.padCatSource, firstCat);
        CHECK(st.routeMarker == nearestOfCat);
        // The same line again, the game showing the route: taken off
        pt.waypointActive = true;
        pt.waypointWx = st.routeWx;
        pt.waypointWy = st.routeWy;
        pi.onPadCommand(st, pb, pt, lmap::PadCommand::Route);
        CHECK(pb.takeRoute(req) && req.clear && !st.routeMarker.valid());
        pt.waypointActive = false;
        // A tour of the category
        st.cfg.tourLength = 5;
        pi.onPadCommand(st, pb, pt, lmap::PadCommand::Tour);
        CHECK(st.tourActive() && pb.takeRoute(req) && !req.clear);
        for (const auto& stop : st.tourStops) CHECK(stop.source == st.padCatSource && ds.markers[stop.index].catIndex == firstCat);
        // Found: the route's marker, ticked (never unticked)
        const lmap::MarkerRef stop = st.routeMarker;
        CHECK(stop.valid() && !ds.markers[stop.index].collectedCached);
        pi.onPadCommand(st, pb, pt, lmap::PadCommand::Collect);
        CHECK(ds.markers[stop.index].collectedCached);
        pi.onPadCommand(st, pb, pt, lmap::PadCommand::Collect);
        CHECK(ds.markers[stop.index].collectedCached);
        st.data.toggleCollected(stop);  // as it was
        CHECK(!ds.markers[stop.index].collectedCached);
        st.tourStops.clear();
        st.routeMarker = {};
        // Without a route: the nearest within 60 m, or a message
        st.toastTimer = 0.0;
        pi.onPadCommand(st, pb, pt, lmap::PadCommand::Collect);  // 3 km away
        CHECK(st.toastTimer > 0.0);
        st.padCat = -1;
        pt.wx = any->wx + st.cfg.offsetWx + 10.0;
        pt.wy = any->wy + st.cfg.offsetWy;
        const lmap::MarkerRef close = st.data.nearestUncollectedRef(st.cfg.source, pt.wx - st.cfg.offsetWx, pt.wy - st.cfg.offsetWy,
                                                                  st.cfg.source, -1);
        CHECK(close.valid());
        pi.onPadCommand(st, pb, pt, lmap::PadCommand::Collect);
        CHECK(st.data.getMarker(close)->collectedCached);
        st.data.toggleCollected(close);
        // The tour's length: 5 to 20 by 5, round both ways
        const auto savedIni = st.iniPath;
        st.iniPath = std::filesystem::temp_directory_path() / "leonidanativemap_pad_test.ini";
        st.cfg.tourLength = 10;
        pi.onPadCommand(st, pb, pt, lmap::PadCommand::TourLonger);
        CHECK(st.cfg.tourLength == 15);
        pi.onPadCommand(st, pb, pt, lmap::PadCommand::TourLonger);
        pi.onPadCommand(st, pb, pt, lmap::PadCommand::TourLonger);
        CHECK(st.cfg.tourLength == 5);
        pi.onPadCommand(st, pb, pt, lmap::PadCommand::TourShorter);
        CHECK(st.cfg.tourLength == 20);
        st.cfg.tourLength = 10;
        // The search circle from the controller, and its exact spot when the route goes to one
        st.cfg.searchCircleM = st.data.searchCircleM = 0;
        pi.onPadCommand(st, pb, pt, lmap::PadCommand::CircleSmaller);  // round to the largest
        CHECK(st.cfg.searchCircleM == 150 && st.data.searchCircleM == 150);
        pi.onPadCommand(st, pb, pt, lmap::PadCommand::CircleLarger);
        CHECK(st.cfg.searchCircleM == 0 && st.data.searchCircleM == 0);
        pi.onPadCommand(st, pb, pt, lmap::PadCommand::CircleLarger);
        CHECK(st.cfg.searchCircleM == 25);
        CHECK(st.padHiddenRows(false) == lmap::padRowBit(lmap::PadRow::Reveal));  // no route: hidden
        st.padCat = -1;
        pt.waypointActive = false;
        pi.onPadCommand(st, pb, pt, lmap::PadCommand::Route);
        CHECK(pb.takeRoute(req) && st.routeMarker.valid() && st.data.vague(*st.data.getMarker(st.routeMarker)));
        CHECK(st.padHiddenRows(true) == 0u);  // a route to a circle: "exact spot" shown
        const lmap::MarkerRef circled = st.routeMarker;
        const double circleWx = req.wx;
        pi.onPadCommand(st, pb, pt, lmap::PadCommand::Reveal);
        CHECK(!pb.takeRoute(req));  // the game shows no route here: nothing to move
        CHECK(!st.data.vague(*st.data.getMarker(circled)));
        st.data.datasetFor(circled.source).markers[circled.index].revealed = false;
        pt.waypointActive = true;
        pt.waypointWx = st.routeWx;
        pt.waypointWy = st.routeWy;
        pi.onPadCommand(st, pb, pt, lmap::PadCommand::Reveal);
        const lmap::Marker* cm = st.data.getMarker(circled);
        CHECK(pb.takeRoute(req) && std::fabs(req.wx - (cm->wx + st.cfg.offsetWx)) < 1e-3 && req.wx != circleWx);
        CHECK(st.padHiddenRows(true) == lmap::padRowBit(lmap::PadRow::Reveal));  // the exact spot now: hidden again
        st.data.datasetFor(circled.source).markers[circled.index].revealed = false;
        st.routeMarker = {};
        pt.waypointActive = false;
        st.cfg.searchCircleM = st.data.searchCircleM = 0;
        // Teleport: to the nearest one left (a search circle's centre while in one), the game's build known
        {
            lmap::TeleportRequest tp;
            while (pb.takeTeleport(tp)) {}
            st.unsupportedGame = false;
            pt.waypointActive = false;
            pi.onPadCommand(st, pb, pt, lmap::PadCommand::Teleport);
            const lmap::MarkerRef nearTp = st.data.nearestUncollectedRef(st.cfg.source, pt.wx - st.cfg.offsetWx,
                                                                        pt.wy - st.cfg.offsetWy, st.cfg.source, -1);
            double ex = 0.0, ey = 0.0;
            st.markerWorldPos(*st.data.getMarker(nearTp), ex, ey);
            CHECK(pb.takeTeleport(tp) && std::fabs(tp.wx - ex) < 1e-3 && std::fabs(tp.wy - ey) < 1e-3);
            st.unsupportedGame = true;  // another build: a message only
            pi.onPadCommand(st, pb, pt, lmap::PadCommand::Teleport);
            CHECK(!pb.takeTeleport(tp));
            st.unsupportedGame = false;
        }
        // The display section changes the mod's settings
        const bool icons0 = st.cfg.overlayEnabled, hide0 = st.cfg.hideCollected;
        const auto mini0 = st.cfg.minimapMode;
        pi.onPadCommand(st, pb, pt, lmap::PadCommand::ToggleMapIcons);
        CHECK(st.cfg.overlayEnabled != icons0);
        pi.onPadCommand(st, pb, pt, lmap::PadCommand::ToggleMapIcons);
        CHECK(st.cfg.overlayEnabled == icons0);
        pi.onPadCommand(st, pb, pt, lmap::PadCommand::ToggleCollected);
        CHECK(st.cfg.hideCollected != hide0);
        st.cfg.hideCollected = hide0;
        pi.onPadCommand(st, pb, pt, lmap::PadCommand::MinimapNext);
        CHECK(st.cfg.minimapMode != mini0);
        pi.onPadCommand(st, pb, pt, lmap::PadCommand::MinimapPrev);
        CHECK(st.cfg.minimapMode == mini0);
        std::filesystem::remove(st.iniPath);
        st.iniPath = savedIni;
        // Through the bridge, as the script thread sends it: the shortcut out, the state and commands in
        st.cfg.padMenu = true;
        st.cfg.padMenuCombo = 2;
        pb.padMenuAvailable = true;
        pb.padMenuOpen = true;
        pb.padMenuRow = 3;
        pb.pushPadCommand(static_cast<int>(lmap::PadCommand::CategoryNext));
        pi.updateFrame(st, pb, pt, nullptr, 96.0f, 0.016);
        CHECK(pb.padMenuCombo == 2 && st.padMenuOpen && st.padMenuRow == 3 && st.padMenuAvailable && st.padCat >= 0);
        st.cfg.padMenu = false;
        pb.padMenuRow = 99;
        pi.updateFrame(st, pb, pt, nullptr, 96.0f, 0.016);
        CHECK(pb.padMenuCombo == -1 && st.padMenuRow == lmap::kPadRows - 1);
        // Not with the mod's menu open: what was queued is dropped
        st.menuOpen = true;
        const int catBefore = st.padCat;
        pb.pushPadCommand(static_cast<int>(lmap::PadCommand::CategoryNext));
        pi.updateFrame(st, pb, pt, nullptr, 96.0f, 0.016);
        CHECK(st.padCat == catBefore);
        st.menuOpen = false;
        st.padMenuOpen = false;
        st.padCat = -1;
        st.cfg.padMenu = true;
        st.cfg.padMenuCombo = 0;
        st.nativeMap.active = savedMap;
        st.menuOpen = savedMenu;
        st.data.progressPath = savedProgress;
        // pad_menu and pad_menu_combo are kept
        lmap::Config pc;
        CHECK(pc.padMenu && pc.padMenuCombo == 0);
        pc.padMenu = false;
        pc.padMenuCombo = static_cast<int>(lmap::PadCombo::L3R3);
        CHECK(pc.save(tmpIni));
        lmap::Config pr;
        CHECK(pr.load(tmpIni) && !pr.padMenu && pr.padMenuCombo == static_cast<int>(lmap::PadCombo::L3R3));
        { std::ofstream f(tmpIni); f << "pad_menu_combo=nowhere\n"; }
        lmap::Config pw;
        CHECK(pw.load(tmpIni) && pw.padMenu && pw.padMenuCombo == 0);
        CHECK(pw.playstationHid);  // older files keep direct PlayStation input
        { std::ofstream f(tmpIni); f << "[overlay]\nplaystation_hid=0\npad_menu=1\n"; }
        lmap::Config noHid;
        CHECK(noHid.load(tmpIni) && !noHid.playstationHid && noHid.padMenu);
        CHECK(noHid.save(tmpIni));
        lmap::Config savedHid;
        CHECK(savedHid.load(tmpIni) && !savedHid.playstationHid && savedHid.padMenu);
        { std::ofstream f(tmpIni); f << "[overlay]\nplaystation_hid=1\npad_menu=0\n"; }
        CHECK(savedHid.load(tmpIni) && savedHid.playstationHid && !savedHid.padMenu);
    }
    std::printf("[PASS] Controller menu lines: route and tour of a category, categories in turn, found, the .ini\n");
    {
        // Anti-spoiler search circle: the spot is in the circle, never in its middle, the same circle every time
        int turns[4] = {0, 0, 0, 0};
        for (int i = 0; i < 400; ++i) {
            const double x = -3000.0 + i * 37.3, y = 1200.0 - i * 21.9;
            double cx = 0.0, cy = 0.0, cx2 = 0.0, cy2 = 0.0;
            lmap::searchCircleCenter(x, y, 100.0, cx, cy);
            lmap::searchCircleCenter(x, y, 100.0, cx2, cy2);
            const double off = std::hypot(cx - x, cy - y);
            CHECK(cx == cx2 && cy == cy2 && off >= 19.9 && off <= 80.1);
            ++turns[(cx > x ? 1 : 0) + (cy > y ? 2 : 0)];
        }
        for (int q : turns) CHECK(q > 40);  // every side, not one direction a player could learn
        double ex = 0.0, ey = 0.0;
        lmap::searchCircleCenter(10.0, 20.0, 0.0, ex, ey);
        CHECK(ex == 10.0 && ey == 20.0);

        auto& ds = st.data.datasetFor(st.cfg.source == lmap::MapSource::Gamersky ? lmap::MapSource::Gamersky
                                                                                   : lmap::MapSource::MapGenie);
        int idx = -1;
        for (int i = 0; i < static_cast<int>(ds.markers.size()) && idx < 0; ++i) {
            const auto& m = ds.markers[i];
            if (m.catIndex >= 0 && !m.collectedCached && ds.categories[m.catIndex].enabled) idx = i;
        }
        CHECK(idx >= 0);
        auto& m = ds.markers[idx];
        const lmap::MarkerRef ref{ds.source, idx};
        double wx = 0.0, wy = 0.0;
        st.markerWorldPos(m, wx, wy);
        CHECK(!st.data.vague(m) && wx == m.wx + st.cfg.offsetWx && wy == m.wy + st.cfg.offsetWy);  // off: the exact spot
        st.cfg.searchCircleM = st.data.searchCircleM = 50;
        st.markerWorldPos(m, wx, wy);
        const double off = std::hypot(wx - st.cfg.offsetWx - m.wx, wy - st.cfg.offsetWy - m.wy);
        CHECK(st.data.vague(m) && off >= 9.9 && off <= 40.1);
        // The minimap and the game's blips get the circle's centre, marked as such
        std::vector<lmap::MapDataStore::NearbyMarker> nearby;
        st.data.nearestUncollected(st.cfg.source, m.wx, m.wy, 300.0, 400, nearby);
        bool seen = false;
        for (const auto& n : nearby) {
            if (n.progressKey != m.progressKey) continue;
            seen = true;
            CHECK(n.vague && std::fabs(n.wx + st.cfg.offsetWx - wx) < 1e-6 && std::fabs(n.wy + st.cfg.offsetWy - wy) < 1e-6);
        }
        CHECK(seen);
        st.data.worldBlips(st.cfg.source, m.wx, m.wy, nearby);
        const auto circle = std::find_if(nearby.begin(), nearby.end(), [&](const auto& n) {
            return n.progressKey == m.progressKey;
        });
        CHECK(circle != nearby.end() && circle->vague && std::fabs(circle->wx + st.cfg.offsetWx - wx) < 1e-6 &&
              std::fabs(circle->wy + st.cfg.offsetWy - wy) < 1e-6);
        // A route goes to the circle's centre; reached anywhere in the circle on a tour
        const bool savedMap = st.nativeMap.active, savedMenu = st.menuOpen;
        st.nativeMap.active = false;
        st.menuOpen = true;
        st.pinnedMarker = ref;
        lmap::SharedBridge cb;
        cb.routesAvailable = true;
        lmap::InputController ci;
        lmap::PlayerTelemetry pt{};
        pt.valid = true;
        pt.wx = wx + 300.0;
        pt.wy = wy;
        ci.performRoute(st, cb, pt);
        lmap::RouteRequest req;
        CHECK(cb.takeRoute(req) && !req.clear && std::fabs(req.wx - wx) < 1e-3 && std::fabs(req.wy - wy) < 1e-3);
        // Found: the exact spot again
        m.collectedCached = true;
        double fx = 0.0, fy = 0.0;
        st.markerWorldPos(m, fx, fy);
        CHECK(!st.data.vague(m) && fx == m.wx + st.cfg.offsetWx);
        m.collectedCached = false;
        // The card's button: this marker's exact spot from now on, the route moved to it
        CHECK(st.data.reveal(ref) && !st.data.vague(m) && !st.data.reveal(ref));
        m.revealed = false;
        // A tour stop in a circle: reached 45 m from the centre (in the 50 m circle), left past its edge
        st.pinnedMarker = {};
        st.menuOpen = false;
        st.cfg.tourLength = 5;
        pt.wx = wx;
        pt.wy = wy;
        pt.waypointActive = false;
        ci.performRoute(st, cb, pt, true);
        CHECK(st.tourActive() && cb.takeRoute(req));
        const double cx = st.routeWx, cy = st.routeWy;
        const auto& stop = ds.markers[st.tourStops[0].index];
        CHECK(st.data.vague(stop));
        pt.waypointActive = true;
        pt.waypointWx = cx;
        pt.waypointWy = cy;
        pt.wx = cx + 45.0;
        pt.wy = cy;
        ci.updateFrame(st, cb, pt, nullptr, 96.0f, 2.5);
        CHECK(st.tourIndex == 0 && st.tourReached);
        pt.wx = cx + 95.0;  // past 90 m but inside 50 + 50: not left yet
        ci.updateFrame(st, cb, pt, nullptr, 96.0f, 2.5);
        CHECK(st.tourIndex == 0);
        pt.wx = cx + 110.0;
        ci.updateFrame(st, cb, pt, nullptr, 96.0f, 2.5);
        CHECK(st.tourIndex == 1 && cb.takeRoute(req));  // the game goes to the next stop, then:
        pt.waypointWx = cx + 2000.0;  // the player's own destination ends it
        ci.updateFrame(st, cb, pt, nullptr, 96.0f, 2.5);
        CHECK(!st.tourActive());
        st.cfg.tourLength = 10;
        st.cfg.searchCircleM = st.data.searchCircleM = 0;
        st.nativeMap.active = savedMap;
        st.menuOpen = savedMenu;
        // search_circle is kept
        lmap::Config sc;
        CHECK(sc.searchCircleM == 0);
        sc.searchCircleM = 100;
        CHECK(sc.save(tmpIni));
        lmap::Config sr;
        CHECK(sr.load(tmpIni) && sr.searchCircleM == 100);
    }
    std::printf("[PASS] Search circle: the spot in it but never in its middle, routes and tours to it, revealed on request\n");
    {
        // The pins fade while the pointer rests off them (the game's card is read there), back when it moves
        auto restOwned = std::make_unique<lmap::OverlayAppState>();  // too large for the stack
        auto& rest = *restOwned;
        rest.nativeMap = snap;
        auto run = [&](double sec) { for (double t = 0.0; t < sec; t += 0.05) lmap::updatePinFade(rest, 0.05); };
        run(0.8);
        CHECK(rest.pinFade == 1.0f);  // not yet: one second by default
        run(0.8);
        CHECK(rest.pinFade == lmap::OverlayAppState::kPinRestAlpha);
        rest.mouseX += 40.0f;
        run(0.2);
        CHECK(rest.pinFade == 1.0f);  // the pointer moved
        rest.hoveredMarker = {lmap::MapSource::MapGenie, 3};
        run(2.0);
        CHECK(rest.pinFade == 1.0f);  // on a pin of the mod: its own card is read
        rest.hoveredMarker = {};
        run(2.0);
        CHECK(rest.pinFade < 1.0f);
        rest.nativeMap.camZoom += 0.05f;
        run(0.2);
        CHECK(rest.pinFade == 1.0f);  // the map zoomed
        rest.cfg.pinRestSec = 0.0f;
        run(3.0);
        CHECK(rest.pinFade == 1.0f);  // turned off in the settings
    }
    std::printf("[PASS] Pins fade while the pointer rests off them, back when it or the map moves\n");
    {
        // Minimap camera: projection across the radar's frame, and nothing read without a checked build
        lmap::MinimapSnapshot radar;
        radar.vpW = 994.0f;
        radar.vpH = 624.0f;
        radar.fullComposite.c[0][0] = 1.0f;  // world x, y -> target pixels, w = 1
        radar.fullComposite.c[1][1] = 1.0f;
        radar.fullComposite.c[3][3] = 1.0f;
        float rx = 0.0f, ry = 0.0f;
        CHECK(!radar.projectWorldToNorm(497.0, 312.0, 0.0, rx, ry));  // not active
        radar.active = true;
        CHECK(radar.projectWorldToNorm(497.0, 312.0, 0.0, rx, ry) && std::fabs(rx - 0.5f) < 1e-4f && std::fabs(ry - 0.5f) < 1e-4f);
        radar.hasCrop = true;  // only the cropped part is in the HUD frame
        radar.cropX = 247.0f;
        radar.cropY = 112.0f;
        radar.cropW = 500.0f;
        radar.cropH = 400.0f;
        CHECK(radar.projectWorldToNorm(497.0, 312.0, 0.0, rx, ry) && std::fabs(rx - 0.5f) < 1e-4f && std::fabs(ry - 0.5f) < 1e-4f);
        CHECK(radar.projectWorldToNorm(247.0, 112.0, 0.0, rx, ry) && std::fabs(rx) < 1e-4f && std::fabs(ry) < 1e-4f);
        radar.zScale = 0.5f;
        CHECK(radar.projZ(10.0) == 5.0);
        lmap::MinimapCamReader reader;
        reader.init(0, false);
        lmap::MinimapSnapshot read;
        read.active = true;
        CHECK(!reader.poll(0.0, 0.0, 0.0, read) && !read.active);

        // Drawn as the game shows it, minimap_delay_ms after it was read (the icons slid ahead of the map)
        lmap::MinimapDelayBuffer delayed;
        lmap::MinimapSnapshot out;
        CHECK(!delayed.sample(1.0, 40, out));  // nothing read yet
        radar.hasCrop = false;
        radar.fullComposite.c[3][0] = 0.0f;
        delayed.push(1.00, radar, 0.0, 0.0);
        radar.fullComposite.c[3][0] = 10.0f;
        delayed.push(1.10, radar, 10.0, 4.0);
        CHECK(delayed.sample(1.14, 40, out) && std::fabs(out.fullComposite.c[3][0] - 10.0f) < 1e-4f);
        CHECK(delayed.sample(1.09, 40, out) && std::fabs(out.fullComposite.c[3][0] - 5.0f) < 1e-3f);  // in between
        CHECK(delayed.sample(1.02, 40, out) && std::fabs(out.fullComposite.c[3][0]) < 1e-4f);         // oldest kept
        CHECK(delayed.sample(1.09, 0, out) && std::fabs(out.fullComposite.c[3][0] - 10.0f) < 1e-4f);  // no delay
        CHECK(out.active && out.vpW == 994.0f);
        // The turn and the move have their own delays: where the player was delayMs ago, from the last read
        double shx = 0.0, shy = 0.0;
        CHECK(delayed.playerShift(1.10, 50, shx, shy) && std::fabs(shx - 5.0) < 1e-6 && std::fabs(shy - 2.0) < 1e-6);
        CHECK(delayed.playerShift(1.20, 40, shx, shy) && shx == 0.0 && shy == 0.0);  // still for longer than the delay
        CHECK(delayed.playerShift(1.10, 0, shx, shy) && shx == 0.0 && shy == 0.0);
        CHECK(delayed.playerShift(1.15, 100, shx, shy, 50) && std::fabs(shx - 5.0) < 1e-6);  // from the turn's time
        for (int i = 0; i < 1000; ++i) delayed.push(2.0 + i * 0.004, radar, 0.0, 0.0);
        CHECK(delayed.size() < 200);  // only the last half second is kept
        delayed.clear();
        CHECK(!delayed.sample(5.0, 40, out));

        // The turn ahead of the last read (a negative delay): the last change of the camera carried on
        radar.fullComposite.c[3][0] = 0.0f;
        delayed.push(1.00, radar, 0.0, 0.0);
        delayed.push(1.05, radar, 0.0, 0.0);  // the same camera, read again
        radar.fullComposite.c[3][0] = 10.0f;
        delayed.push(1.10, radar, 10.0, 0.0);
        delayed.push(1.12, radar, 10.0, 0.0);
        CHECK(delayed.sample(1.12, -20, out) && std::fabs(out.fullComposite.c[3][0] - 14.0f) < 1e-3f);
        double ax = 0.0, ay = 0.0;
        CHECK(delayed.playerAt(1.12, -20, ax, ay) && std::fabs(ax - 14.0) < 1e-6);
        CHECK(delayed.sample(2.00, -20, out) && out.fullComposite.c[3][0] == 10.0f);  // still for long: nothing carried on
        CHECK(delayed.playerAt(1.12, 120, ax, ay) && std::fabs(ax) < 1e-6);
        delayed.clear();

        // Around the player's arrow: the player at the anchor, the rest at the radar's scale
        lmap::MinimapSnapshot anchored;
        anchored.active = true;
        anchored.vpW = 994.0f;
        anchored.vpH = 624.0f;
        anchored.fullComposite.c[0][0] = 1.0f;
        anchored.fullComposite.c[1][1] = 1.0f;
        anchored.fullComposite.c[3][0] = 500.0f;  // the player (0, 0) a little right of the target's middle
        anchored.fullComposite.c[3][1] = 300.0f;
        anchored.fullComposite.c[3][3] = 1.0f;
        anchored.hasPlayer = true;
        float fx = 0.0f, fy = 0.0f;
        CHECK(anchored.projectToFrame(0.0, 0.0, 0.0, 0.5f, 0.75f, 0.8f, 0.8f, 0.1f, 0.1f, fx, fy));
        CHECK(std::fabs(fx - 0.5f) < 1e-4f && std::fabs(fy - 0.75f) < 1e-4f);
        CHECK(anchored.projectToFrame(0.8 * 994.0 * 0.5, 0.0, 0.0, 0.5f, 0.75f, 0.8f, 0.8f, 0.1f, 0.1f, fx, fy));
        CHECK(std::fabs(fx - 1.0f) < 1e-4f && std::fabs(fy - 0.75f) < 1e-4f);  // half the span right: the frame's edge
        anchored.hasPlayer = false;  // no player read: the fixed part of the target
        CHECK(anchored.projectToFrame(0.0, 0.0, 0.0, 0.5f, 0.75f, 0.8f, 0.8f, 0.1f, 0.1f, fx, fy));
        CHECK(std::fabs(fx - (500.0f / 994.0f - 0.1f) / 0.8f) < 1e-4f);
    }
    {
        // The game's HUD moves the minimap with the "look left/right" control, and back: the frame follows
        lmap::MinimapHudSway sway;
        float hx = 1.0f, hy = 1.0f;
        double t = 10.0;
        for (int i = 0; i < 30; ++i, t += 1.0 / 60.0) sway.update(t, 0.0f, -0.0188f, 0.007f, hx, hy);
        CHECK(hx == 0.0f && hy == 0.0f);  // not turning: where it rests
        for (int i = 0; i < 30; ++i, t += 1.0 / 60.0) sway.update(t, 1.0f, -0.0188f, 0.007f, hx, hy);
        CHECK(std::fabs(hx + 0.0188f) < 2e-4f && std::fabs(hy - 0.007f) < 1e-4f);  // a full turn right
        sway.update(t, 0.5f, -0.0188f, 0.007f, hx, hy);
        t += 1.0 / 60.0;
        CHECK(hx < -0.009f && hx > -0.0188f);  // eased, not jumping
        for (int i = 0; i < 30; ++i, t += 1.0 / 60.0) sway.update(t, -0.5f, -0.0188f, 0.007f, hx, hy);
        CHECK(std::fabs(hx - 0.0094f) < 5e-4f && hy < 0.0f);  // half a turn left
        // The camera let go: back to rest within a second and a half, exactly, and still from then on (each
        // step of a glide that never ends had the overlay drawn again)
        for (int i = 0; i < 90; ++i, t += 1.0 / 60.0) sway.update(t, 0.0f, -0.0188f, 0.007f, hx, hy);
        CHECK(hx == 0.0f && hy == 0.0f);
        for (int i = 0; i < 60; ++i, t += 1.0 / 60.0) sway.update(t, 1.0f, -0.0188f, 0.007f, hx, hy);
        const float fullX = hx, fullY = hy;
        CHECK(fullX == -0.0188f && fullY == 0.007f);  // a turn held: arrived too
        for (int i = 0; i < 10; ++i, t += 1.0 / 60.0) {
            sway.update(t, 1.0f, -0.0188f, 0.007f, hx, hy);
            CHECK(hx == fullX && hy == fullY);
        }
        sway.update(t, std::nanf(""), -0.0188f, 0.007f, hx, hy);
        CHECK(std::isfinite(hx));
        sway.update(t, 1.0f, 0.0f, 0.0f, hx, hy);
        CHECK(hx == 0.0f && hy == 0.0f);  // turned off in the .ini
    }
    std::printf("[PASS] Minimap camera: projection across the radar's frame, nothing read without a checked build\n");
    {
        // Filters kept between sessions (filters.txt next to progress.json), by group and category name
        CHECK(st.data.filtersPath == assetsDir / "filters.txt");
        auto& mg = st.data.mapgenie;
        auto& gs = st.data.gamersky;
        mg.applyPresetCoreCollectibles();
        gs.applyPresetCoreCollectibles();
        int onIdx = -1, offIdx = -1;
        for (int i = 0; i < static_cast<int>(mg.categories.size()); ++i) {
            if (mg.categories[i].enabled && onIdx < 0) onIdx = i;
            if (!mg.categories[i].enabled && offIdx < 0) offIdx = i;
        }
        CHECK(onIdx >= 0 && offIdx >= 0 && !gs.categories.empty());
        for (const auto* ds : {&mg, &gs}) {
            // The file names a category by its group and its name: each pair must be unique
            std::set<std::string> keys;
            for (const auto& c : ds->categories) {
                CHECK(c.groupIndex >= 0 && c.groupIndex < static_cast<int>(ds->groups.size()));
                const std::string key = ds->groups[c.groupIndex].name + '\t' + c.name;
                CHECK(key.find('\n') == std::string::npos && std::count(key.begin(), key.end(), '\t') == 1);
                CHECK(keys.insert(key).second);
            }
        }
        mg.categories[onIdx].enabled = false;
        mg.categories[offIdx].enabled = true;
        const bool gsFirst = !gs.categories[0].enabled;
        gs.categories[0].enabled = gsFirst;
        std::vector<bool> expectedMg, expectedGs;
        for (const auto& c : mg.categories) expectedMg.push_back(c.enabled);
        for (const auto& c : gs.categories) expectedGs.push_back(c.enabled);

        const auto tmpFilters = std::filesystem::temp_directory_path() / "leonidanativemap_filters_test.txt";
        std::filesystem::remove(tmpFilters);
        CHECK(!st.data.loadFilters(tmpFilters));  // no file: nothing changes
        CHECK(st.data.saveFilters(tmpFilters));
        mg.applyPresetCoreCollectibles();
        gs.applyPresetCoreCollectibles();
        CHECK(mg.categories[onIdx].enabled && !mg.categories[offIdx].enabled);
        CHECK(st.data.loadFilters(tmpFilters));
        for (size_t i = 0; i < mg.categories.size(); ++i) CHECK(mg.categories[i].enabled == expectedMg[i]);
        for (size_t i = 0; i < gs.categories.size(); ++i) CHECK(gs.categories[i].enabled == expectedGs[i]);
        {
            // Everything hidden is remembered too (not mistaken for "no filters saved")
            mg.setAllCategories(false);
            gs.setAllCategories(false);
            CHECK(st.data.saveFilters(tmpFilters));
            mg.applyPresetCoreCollectibles();
            gs.applyPresetCoreCollectibles();
            CHECK(st.data.loadFilters(tmpFilters));
            for (const auto& c : mg.categories) CHECK(!c.enabled);
            for (const auto& c : gs.categories) CHECK(!c.enabled);
        }
        {
            // A category missing from the file (added by a data update) keeps the default;
            // unknown names, other sources and broken lines are ignored
            const auto& group = mg.groups[mg.categories[onIdx].groupIndex];
            std::ofstream f(tmpFilters, std::ios::binary);
            f << "# comment\n"
              << "mapgenie\t0\t" << group.name << "\t" << mg.categories[onIdx].name << "\n"
              << "mapgenie\t1\tNo such group\tNo such category\n"
              << "elsewhere\t1\t" << group.name << "\t" << mg.categories[onIdx].name << "\n"
              << "mapgenie\t1\n"
              << "broken line\n";
        }
        mg.applyPresetCoreCollectibles();
        gs.applyPresetCoreCollectibles();
        std::vector<bool> preset;
        for (const auto& c : mg.categories) preset.push_back(c.enabled);
        CHECK(st.data.loadFilters(tmpFilters));
        for (size_t i = 0; i < mg.categories.size(); ++i) {
            CHECK(mg.categories[i].enabled == (static_cast<int>(i) == onIdx ? false : static_cast<bool>(preset[i])));
        }
        {
            // A category not loaded this time (data file held at launch) keeps its line at the next save
            CHECK(st.data.saveFilters(tmpFilters));
            std::ifstream f(tmpFilters, std::ios::binary);
            const std::string saved((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
            CHECK(saved.find("mapgenie\t1\tNo such group\tNo such category\n") != std::string::npos);
            CHECK(saved.find("broken line") == std::string::npos);
        }
        std::filesystem::remove(tmpFilters);
        // The rest of the checks run on the default filters, whatever the installed filters.txt holds
        mg.applyPresetCoreCollectibles();
        gs.applyPresetCoreCollectibles();
        std::printf("[PASS] Filters kept between sessions: saved, restored, defaults for new categories\n");
    }
    {
        // The user's own filter presets (presets.txt): the shown categories under a name
        using Store = lmap::MapDataStore;
        auto& data = st.data;
        auto& mg = data.mapgenie;
        auto& gs = data.gamersky;
        CHECK(data.presetsPath == assetsDir / "presets.txt");
        data.presets.clear();  // the installed ones, only in memory
        const auto tmpPresets = std::filesystem::temp_directory_path() / "leonidanativemap_presets_test.txt";
        std::filesystem::remove(tmpPresets);
        CHECK(!data.loadPresets(tmpPresets) && data.presets.empty());

        mg.setAllCategories(false);
        gs.setAllCategories(false);
        mg.categories[0].enabled = true;
        gs.categories[2].enabled = true;
        CHECK(data.storePreset(L"  Chasse été  ") == Store::PresetStored::Added);
        CHECK(data.presets.size() == 1 && data.presets[0].name == L"Chasse été");
        CHECK(data.presetShown(0));
        mg.categories[1].enabled = true;
        CHECK(!data.presetShown(0));
        CHECK(data.storePreset(L"Braquages") == Store::PresetStored::Added);
        CHECK(data.presetShown(1) && !data.presetShown(0));

        CHECK(data.applyPreset(0));
        CHECK(mg.categories[0].enabled && !mg.categories[1].enabled && gs.categories[2].enabled && data.presetShown(0));
        CHECK(!data.applyPreset(2) && !data.applyPreset(-1) && !data.presetShown(2));

        // Same name whatever the case: replaced in place
        mg.categories[3].enabled = true;
        CHECK(data.storePreset(L"CHASSE ÉTÉ") == Store::PresetStored::Replaced);
        CHECK(data.presets.size() == 2 && data.presets[0].name == L"CHASSE ÉTÉ" && data.presetShown(0));
        CHECK(data.storePreset(L"   ") == Store::PresetStored::Invalid);

        // Back from the file, names and choices; a category this version does not know is kept
        CHECK(data.savePresets(tmpPresets));
        { std::ofstream f(tmpPresets, std::ios::binary | std::ios::app); f << "mapgenie\tFuture group\tFuture category\nbroken\n"; }
        data.presets.clear();
        mg.setAllCategories(true);
        CHECK(data.loadPresets(tmpPresets) && data.presets.size() == 2);
        CHECK(data.presets[0].name == L"CHASSE ÉTÉ" && data.presets[1].name == L"Braquages");
        CHECK(data.applyPreset(0) && mg.categories[0].enabled && mg.categories[3].enabled && !mg.categories[1].enabled);
        CHECK(data.savePresets(tmpPresets));
        {
            std::ifstream f(tmpPresets, std::ios::binary);
            std::stringstream all;
            all << f.rdbuf();
            CHECK(all.str().find("mapgenie\tFuture group\tFuture category\n") != std::string::npos);
            CHECK(all.str().find("broken") == std::string::npos);
        }

        // A full list refuses a new name, still replaces an existing one
        while (data.presets.size() < Store::kMaxPresets) {
            CHECK(data.storePreset(L"P" + std::to_wstring(data.presets.size())) == Store::PresetStored::Added);
        }
        CHECK(data.storePreset(L"One more") == Store::PresetStored::Full && data.presets.size() == Store::kMaxPresets);
        CHECK(data.storePreset(L"braquages") == Store::PresetStored::Replaced);
        CHECK(data.removePreset(0) && data.presets[0].name == L"braquages" && !data.removePreset(99));

        std::filesystem::remove(tmpPresets);
        data.presets.clear();
        mg.applyPresetCoreCollectibles();
        gs.applyPresetCoreCollectibles();
        std::printf("[PASS] Own filter presets: stored, applied, replaced, removed, back from the file\n");
    }
    {
        // Marker texts per language (data/markers.<code>.json), switched while running
        const auto dataDir = assetsDir / "data";
        {
            std::ifstream raw(dataDir / "mapgenie.json", std::ios::binary);
            std::ostringstream all;
            all << raw.rdbuf();
            const std::string text = all.str();
            CHECK(text.find("\"titleFr\"") == std::string::npos && text.find("\"descFr\"") == std::string::npos &&
                  text.find("\"nameFr\"") == std::string::npos);
        }
        const lmap::Marker* otis = nullptr;
        for (const auto& marker : st.data.mapgenie.markers) {
            if (marker.id == 1098212) otis = &marker;
        }
        CHECK(otis != nullptr && otis->progressKey == "mg:1098212");
        CHECK(st.data.applyMarkerLanguage(dataDir, "fr"));
        CHECK(otis->displayTitle() == L"Otis Adams – Bleu sarcelle");
        CHECK(otis->displayDescription().find(L"chaise noire") != std::wstring::npos);
        std::vector<lmap::MarkerRef> hits;
        st.data.search(lmap::MapSource::MapGenie, "BLEU SARCELLE", otis->wx, otis->wy, false, hits, 120, L"fr-FR");
        CHECK(!hits.empty() && st.data.getMarker(hits.front())->id == otis->id);
        st.data.search(lmap::MapSource::MapGenie, "fresque", otis->wx, otis->wy, false, hits, 120, L"fr-FR");
        CHECK(!hits.empty());
        // Every French text of 1.4 comes back, and only those
        {
            std::ifstream snapFile(std::filesystem::current_path() / "native-overlay" / "tests" / "data" / "marker_texts_1.4.json",
                               std::ios::binary);
            if (!snapFile.is_open()) {
                std::printf("[SKIP] Marker texts of 1.4: snapshot not found (run from the repository root)\n");
            } else {
                std::ostringstream all;
                all << snapFile.rdbuf();
                lmap::Json snapshot;
                CHECK(lmap::Json::parse(all.str(), snapshot));
                const auto& snapMarkers = snapshot.get("markers")->obj;
                size_t titles = 0, descs = 0;
                for (const auto& marker : st.data.mapgenie.markers) {
                    auto it = snapMarkers.find(std::to_string(marker.id));
                    const std::wstring title = it == snapMarkers.end() ? L"" : lmap::MapDataStore::utf8ToWide(it->second.getString("title"));
                    const std::wstring desc = it == snapMarkers.end() ? L"" : lmap::MapDataStore::utf8ToWide(it->second.getString("desc"));
                    CHECK(marker.wtitleLocal == title && marker.wdescLocal == desc);
                    titles += title.empty() ? 0 : 1;
                    descs += desc.empty() ? 0 : 1;
                }
                CHECK(titles == 1597 && descs == 3155);
                size_t names = 0;
                for (const auto& g : st.data.mapgenie.groups) {
                    const auto* fr = snapshot.get("groups")->get(g.name);
                    CHECK(g.wnameLocal == (fr ? lmap::MapDataStore::utf8ToWide(fr->str) : L""));
                    names += fr ? 1 : 0;
                }
                for (const auto& c : st.data.mapgenie.categories) {
                    const auto* fr = snapshot.get("categories")->get(c.name);
                    CHECK(c.wnameLocal == (fr ? lmap::MapDataStore::utf8ToWide(fr->str) : L""));
                }
                CHECK(names > 0);
            }
        }
        // English: MapGenie keeps the data's own text, Gamersky's groups and categories are no longer Chinese (#32)
        CHECK(st.data.applyMarkerLanguage(dataDir, "en"));
        {
            auto english = [](const std::wstring& name) {
                return !name.empty() && std::all_of(name.begin(), name.end(), [](wchar_t c) { return c < 0x80; });
            };
            for (const auto& g : st.data.gamersky.groups) CHECK(english(g.displayName()));
            for (const auto& c : st.data.gamersky.categories) CHECK(english(c.displayName()));
            for (const auto& g : st.data.mapgenie.groups) CHECK(g.wnameLocal.empty());
            for (const auto& c : st.data.mapgenie.categories) CHECK(c.wnameLocal.empty());
        }
        CHECK(otis->displayTitle() == L"Otis Adams - Teal");
        CHECK(otis->displayDescription().find(L"black chair") != std::wstring::npos);
        st.data.search(lmap::MapSource::MapGenie, "mural", otis->wx, otis->wy, false, hits, 120, L"");
        CHECK(!hits.empty());
        for (const auto& marker : st.data.mapgenie.markers) CHECK(marker.wtitleLocal.empty() && marker.wdescLocal.empty());
        CHECK(st.data.applyMarkerLanguage(dataDir, "fr"));
        CHECK(otis->displayTitle() == L"Otis Adams – Bleu sarcelle");
        CHECK(!st.data.applyMarkerLanguage(dataDir, "ja"));  // no file: English
        CHECK(otis->displayTitle() == L"Otis Adams - Teal");
        // Spanish, Brazilian Portuguese, Italian, Polish (1.36): the card's colour, a description, the categories
        for (const auto& [code, teal, location] : std::vector<std::tuple<const char*, const wchar_t*, const wchar_t*>>{
                 {"es", L"Otis Adams – Verde azulado", L"Ubicación: "},
                 {"pt-BR", L"Otis Adams – Azul-petróleo", L"Local: "},
                 {"it", L"Otis Adams – Verde acqua", L"Posizione: "},
                 {"pl", L"Otis Adams – Morska", L"Lokalizacja: "}}) {
            CHECK(st.data.applyMarkerLanguage(dataDir, code));
            CHECK(otis->displayTitle() == teal);
            CHECK(otis->displayDescription().rfind(location, 0) == 0);
            CHECK(otis->displayDescription().find(L"black chair") == std::wstring::npos);
            int named = 0;
            for (const auto& c : st.data.mapgenie.categories) named += c.wnameLocal.empty() ? 0 : 1;
            CHECK(named >= 100);
        }
        CHECK(st.data.applyMarkerLanguage(dataDir, "en"));
        CHECK(otis->displayTitle() == L"Otis Adams - Teal");
        // Russian: every group named, the titles and descriptions translated (pull request 33)
        CHECK(st.data.applyMarkerLanguage(dataDir, "ru"));
        CHECK(otis->displayTitle().rfind(L"Отис Адамс", 0) == 0);
        CHECK(otis->displayDescription().rfind(L"Местоположение: ", 0) == 0);
        for (const auto& g : st.data.mapgenie.groups) CHECK(!g.wnameLocal.empty());
        // Every language but Chinese names all of Gamersky's groups and categories (#32)
        for (const char* code : {"en", "fr", "de", "es", "it", "pl", "pt-BR", "ru"}) {
            CHECK(st.data.applyMarkerLanguage(dataDir, code));
            auto readable = [](const std::wstring& name) {
                return !name.empty() && std::none_of(name.begin(), name.end(), [](wchar_t c) { return c >= 0x2E80; });
            };
            for (const auto& g : st.data.gamersky.groups) CHECK(readable(g.displayName()));
            for (const auto& c : st.data.gamersky.categories) CHECK(readable(c.displayName()));
            // Nor any Chinese on a card
            for (const auto& m : st.data.gamersky.markers) {
                const auto foreign = [](wchar_t c) { return (c >= 0x2E80 && c < 0xA000) || (c >= 0xFF00 && c < 0xFFF0); };
                const std::wstring& guide = m.guideText();
                CHECK(readable(m.displayTitle()) && std::none_of(guide.begin(), guide.end(), foreign));
            }
        }
        {
            // The same object in both sources: MapGenie's text in the language, and back to Chinese
            CHECK(st.data.gamerskyLinks.size() > 4500);
            const auto [from, to] = st.data.gamerskyLinks.front();
            const auto& gs = st.data.gamersky.markers[static_cast<size_t>(from)];
            const auto& same = st.data.mapgenie.markers[static_cast<size_t>(to)];
            for (const char* code : {"en", "fr", "ja"}) {  // ja: no file, English
                st.data.applyMarkerLanguage(dataDir, code);
                CHECK(gs.displayTitle() == same.displayTitle());
            }
            for (const char* code : {"en", "fr", "de", "es", "it", "pl", "pt-BR", "ru"}) {
                st.data.applyMarkerLanguage(dataDir, code);
                for (const auto* ds : {&st.data.gamersky, &st.data.mapgenie}) {
                    for (const auto& m : ds->markers) {
                        CHECK(m.guideText().find(L"**") == std::wstring::npos && m.guideText().find(L"||") == std::wstring::npos);
                    }
                }
                // The quick search buttons: neither their label nor what they search is in Chinese, and they find something
                lmap::OverlayAppState tags;
                tags.cfg.uiLanguage = code;
                tags.cfg.source = lmap::MapSource::Gamersky;
                tags.texts.load(dataDir / "lang", code);
                tags.data.gamersky = st.data.gamersky;
                for (int i = 0; i < 5; ++i) {
                    const std::wstring label = tags.quickTagLabel(i), term = tags.quickTagTerm(i);
                    for (const wchar_t c : label + term) CHECK(c < 0x2E80);
                    std::vector<lmap::MarkerRef> found;
                    tags.data.search(lmap::MapSource::Gamersky, lmap::MapDataStore::wideToUtf8(term), 0.0, 0.0, false, found, 120, L"en-US");
                    CHECK(!label.empty() && !found.empty());
                }
            }
            CHECK(st.data.applyMarkerLanguage(dataDir, "zh"));
            for (const auto& m : st.data.gamersky.markers) CHECK(m.displayTitle() == m.wtitle && m.guideText() == m.wdesc);
            for (const auto& g : st.data.mapgenie.groups) CHECK(!g.wnameLocal.empty());
            for (const auto& c : st.data.mapgenie.categories) CHECK(!c.wnameLocal.empty());
            for (const auto& m : st.data.mapgenie.markers) CHECK(!m.wtitleLocal.empty() || m.catId == 900109 || m.catId == 900112);  // names of doors and books
            for (const auto& d : st.data.districts) CHECK(!d.wnameLocal.empty());
            CHECK(lmap::Config::normalizeLanguage("zh-CN") == "zh");
            CHECK(lmap::Config::normalizeLanguage("zh_cn") == "zh");
            CHECK(lmap::Config::normalizeLanguage("zh-Hans") == "zh");
            {
                lmap::OverlayAppState zhTags;
                zhTags.cfg.uiLanguage = "zh";
                zhTags.cfg.source = lmap::MapSource::MapGenie;
                zhTags.texts.load(dataDir / "lang", "zh");
                zhTags.data.mapgenie = st.data.mapgenie;
                for (int i = 0; i < 5; ++i) {
                    const std::wstring term = zhTags.quickTagTerm(i);
                    std::vector<lmap::MarkerRef> found;
                    zhTags.data.search(lmap::MapSource::MapGenie, lmap::MapDataStore::wideToUtf8(term), 0.0, 0.0, false, found, 120, L"zh-CN");
                    CHECK(!term.empty() && !found.empty());
                }
            }
        }
        // Gamersky's texts come from their own part of the file: an id of both sources is never mixed up
        {
            const auto dir = std::filesystem::temp_directory_path() / "leonida_marker_texts";
            std::filesystem::create_directories(dir);
            auto& gs = st.data.gamersky;
            const auto links = std::exchange(st.data.gamerskyLinks, {});  // only the file's texts here
            CHECK(!gs.markers.empty() && !gs.categories.empty() && !gs.groups.empty());
            const std::string first = std::to_string(gs.markers.front().id);
            { std::ofstream f(dir / "markers.xx.json", std::ios::binary);
              f << "{\"gamersky\":{\"groups\":{\"" << gs.groups.front().name << "\":\"Group\"},\"categories\":{\""
                << gs.categories.front().name << "\":\"Category\"},\"markers\":{\"" << first << "\":{\"title\":\"Title\",\"desc\":\"Text\"}}}}"; }
            CHECK(st.data.applyMarkerLanguage(dir, "xx"));
            CHECK(gs.markers.front().displayTitle() == L"Title" && gs.markers.front().displayDescription() == L"Text");
            CHECK(gs.groups.front().displayName() == L"Group" && gs.categories.front().displayName() == L"Category");
            for (const auto& marker : st.data.mapgenie.markers) CHECK(marker.wtitleLocal.empty());
            CHECK(!st.data.applyMarkerLanguage(dir, "en"));
            CHECK(gs.markers.front().wtitleLocal.empty() && gs.groups.front().wnameLocal.empty() && gs.categories.front().wnameLocal.empty());
            st.data.gamerskyLinks = links;
            std::filesystem::remove_all(dir);
        }
        // Every id of every markers.<code>.json exists in mapgenie.json
        {
            std::unordered_set<std::string> ids;
            for (const auto& marker : st.data.mapgenie.markers) ids.insert(std::to_string(marker.id));
            size_t files = 0;
            for (const auto& entry : std::filesystem::directory_iterator(dataDir)) {
                const std::wstring name = entry.path().filename().wstring();
                if (name.rfind(L"markers.", 0) != 0 || entry.path().extension() != L".json") continue;
                std::ifstream raw(entry.path(), std::ios::binary);
                std::ostringstream all;
                all << raw.rdbuf();
                lmap::Json texts;
                CHECK(lmap::Json::parse(all.str(), texts) && texts.isObject());
                if (const auto* markers = texts.get("markers")) {
                    for (const auto& [markerId, value] : markers->obj) CHECK(ids.count(markerId) == 1);
                }
                ++files;
            }
            CHECK(files >= 1);
        }
        CHECK(st.data.applyMarkerLanguage(dataDir, "fr"));
        std::printf("[PASS] French MapGenie card, original text, search, and progress key\n");
        std::printf("[PASS] Marker texts per language: 1.4 French unchanged, live switch, English fallback\n");
    }
    {
        // Collection tracker: one row per group, enabled categories only, started first, completed last
        // (in-memory counts only, restored afterwards)
        auto& ds = st.data.mapgenie;
        std::vector<lmap::MapDataStore::TrackerEntry> entries;
        int coll = 0, total = 0;
        std::vector<int> saved;
        int expectedTotal = 0, enabledCats = 0;
        for (auto& c : ds.categories) {
            saved.push_back(c.collectedCount);
            c.collectedCount = 0;
            if (c.enabled) { expectedTotal += c.totalCount; ++enabledCats; }
        }
        st.data.trackerEntries(lmap::MapSource::MapGenie, entries, coll, total);
        CHECK(entries.size() >= 3 && static_cast<int>(entries.size()) < enabledCats);
        CHECK(coll == 0 && total == expectedTotal);
        int rowsTotal = 0;
        for (const auto& e : entries) {
            CHECK(ds.categories[e.catIdx].enabled && ds.categories[e.catIdx].groupIndex == e.groupIdx);
            rowsTotal += e.total;
        }
        CHECK(rowsTotal == expectedTotal);
        const auto startedEntry = entries.back();
        const auto doneEntry = entries.front();
        CHECK(startedEntry.total >= 2);
        ds.categories[startedEntry.catIdx].collectedCount = 1;
        for (int ci : ds.groups[doneEntry.groupIdx].categoryIndices) {
            if (ds.categories[ci].enabled) ds.categories[ci].collectedCount = ds.categories[ci].totalCount;
        }
        st.data.trackerEntries(lmap::MapSource::MapGenie, entries, coll, total);
        CHECK(entries.front().groupIdx == startedEntry.groupIdx && entries.front().collected == 1);
        CHECK(entries.back().groupIdx == doneEntry.groupIdx && entries.back().collected == doneEntry.total);
        CHECK(coll == 1 + doneEntry.total && total == expectedTotal);
        for (size_t i = 0; i < saved.size(); ++i) ds.categories[i].collectedCount = saved[i];
        std::printf("[PASS] Collection tracker: %zu tracked groups, %d markers\n", entries.size(), total);
    }
    {
        // Game progress sync: hash table, add-only marking (in memory, restored afterwards)
        lmap::GameItemMap items;
        CHECK(items.load(assetsDir / "data" / "game_items.txt"));
        CHECK(items.items().size() >= 600);
        CHECK(items.find(0x12345678u) == nullptr);
        const lmap::GameItem* fresh = nullptr;
        size_t resolved = 0;
        for (const auto& item : items.items()) {
            CHECK(items.find(item.hash) == &item);
            CHECK(item.kind == 'c' || item.kind == 'g' || item.kind == 'k' || item.kind == 's' ||
                  item.kind == 'n' || item.kind == 't' || item.kind == 'r' || item.kind == 'd' ||
                  item.kind == 'h' || item.kind == 'v' || item.kind == 'o' || item.kind == 'f' ||
                  item.kind == 'l' || item.kind == 'e' || item.kind == 'b' || item.kind == 'M' ||
                  item.kind == 'F' || lmap::isCounterKind(item.kind) || item.kind == 'a' ||
                  lmap::isPoolKind(item.kind));
            if (lmap::isSetKind(item.kind)) {
                CHECK(items.sets().count(item.progressKey) == 1);
                ++resolved;
                continue;
            }
            if (lmap::isPoolKind(item.kind) || item.kind == 'n' || lmap::isCounterKind(item.kind)) {
                CHECK(items.pool(item.progressKey) != nullptr && !items.pool(item.progressKey)->empty());
                ++resolved;
                continue;
            }
            bool known = false;
            for (const auto& m : st.data.mapgenie.markers) {
                if (m.progressKey == item.progressKey) { known = true; break; }
            }
            if (known) ++resolved;
            if (known && !fresh && !st.data.progress.isCollected(item.progressKey)) fresh = &item;
        }
        CHECK(resolved == items.items().size());
        CHECK(fresh != nullptr);
        int collBefore = 0, totalBefore = 0, collAfter = 0, totalAfter = 0;
        st.data.totalsFor(lmap::MapSource::MapGenie, collBefore, totalBefore);
        const std::vector<std::string> keys = {fresh->progressKey, "mg:0-unknown", fresh->progressKey};
        CHECK(st.data.markCollectedKeys(keys, false) == 1);
        CHECK(st.data.progress.isCollected(fresh->progressKey));
        CHECK(st.data.markCollectedKeys(keys, false) == 0);
        st.data.totalsFor(lmap::MapSource::MapGenie, collAfter, totalAfter);
        CHECK(collAfter == collBefore + 1 && totalAfter == totalBefore);
        st.data.progress.collected.erase(fresh->progressKey);
        st.data.mapgenie.recountCollected(st.data.progress);
        st.data.totalsFor(lmap::MapSource::MapGenie, collAfter, totalAfter);
        CHECK(collAfter == collBefore);
        // Kenton's treasures (#53): by position, the wreck with the last of its treasures, and never taken for one
        for (const auto& [pool, size, wrecks] : {std::tuple{"treasure5", 5, 1}, {"treasure6", 18, 3}, {"treasure7", 7, 1}, {"ocio", 4, 1}}) {
            std::vector<uint32_t> members;
            for (const auto& item : items.items()) {
                if (item.kind == 'p' && item.progressKey == pool) members.push_back(item.hash);
            }
            const auto* treasures = items.pool(pool);
            const auto* wreckKeys = items.pool(std::string(pool) + "_wreck");
            CHECK(treasures && treasures->size() == static_cast<size_t>(size) && members.size() == treasures->size());
            CHECK(wreckKeys && wreckKeys->size() == static_cast<size_t>(wrecks));
            if (!treasures || !wreckKeys || members.empty()) continue;
            for (const auto& key : *treasures) {
                const auto m = std::find_if(st.data.mapgenie.markers.begin(), st.data.mapgenie.markers.end(),
                                            [&](const lmap::Marker& one) { return one.progressKey == key; });
                CHECK(m != st.data.mapgenie.markers.end());
                if (m != st.data.mapgenie.markers.end() && !m->collectedCached) {
                    CHECK(st.data.nearestUncollectedKey(*treasures, m->wx, m->wy, 60.0) == key);  // a diver right on it
                }
            }
            lmap::GameSyncResolver resolver;
            std::vector<std::string> ticked;
            resolver.resolve(items, {members.begin() + 1, members.end()}, ticked);
            CHECK(ticked.empty());  // no place, one missing: nothing
            resolver.resolve(items, {members.front()}, ticked);
            CHECK(ticked.size() == treasures->size() + wreckKeys->size());
            // Another save with one treasure missing: its wreck comes back, the treasures with no known id stay
            CHECK(lmap::resyncUnticks(items, {members.begin() + 1, members.end()}, {members.front()}, nullptr, {}).size() == wreckKeys->size());
            CHECK(lmap::resyncUnticks(items, {}, members, nullptr, {}).size() == treasures->size() + wreckKeys->size());
            CHECK(lmap::resyncUnticks(items, members, {}, nullptr, {}).empty());
        }
        // Sets: nothing until every member is found, then all the set's markers at once, only once
        std::string setName;
        std::vector<uint32_t> members;
        for (const auto& item : items.items()) {
            if ((item.kind == 's' || item.kind == 'a') && items.sets().at(item.progressKey).memberCount > 1) setName = item.progressKey;
        }
        CHECK(!setName.empty());
        for (const auto& item : items.items()) {
            if (lmap::isSetKind(item.kind) && item.progressKey == setName) members.push_back(item.hash);
        }
        const auto& oneSet = items.sets().at(setName);
        CHECK(members.size() == oneSet.memberCount && !oneSet.progressKeys.empty());
        lmap::GameSyncResolver resolver;
        std::vector<std::string> resolvedKeys;
        std::vector<uint32_t> partial(members.begin(), members.end() - 1);
        partial.push_back(fresh->hash);
        partial.push_back(members.front());  // duplicate member must not count twice
        resolver.resolve(items, partial, resolvedKeys);
        CHECK(resolvedKeys.size() == 1 && resolvedKeys[0] == fresh->progressKey);
        resolvedKeys.clear();
        resolver.resolve(items, {members.back()}, resolvedKeys);
        CHECK(resolvedKeys == oneSet.progressKeys);
        resolvedKeys.clear();
        resolver.resolve(items, members, resolvedKeys);
        CHECK(resolvedKeys.empty());

        // Position pools: the nearest uncollected marker of the pool, never one already collected
        {
            const auto* ahol = items.pool("ahol");
            CHECK(ahol != nullptr && ahol->size() == 9);  // the others have their own marker
            CHECK(items.pool("watch") != nullptr && items.pool("watch")->size() == 24);
            const lmap::Marker* target = nullptr;
            for (const auto& m : st.data.mapgenie.markers) {
                if (m.progressKey == ahol->front()) { target = &m; break; }
            }
            CHECK(target != nullptr);
            const bool wasCollected = st.data.progress.isCollected(target->progressKey);
            st.data.progress.collected.erase(target->progressKey);
            st.data.mapgenie.recountCollected(st.data.progress);  // resync the per-marker collected cache
            double dist = -1.0;
            CHECK(st.data.nearestUncollectedKey(*ahol, target->wx + 3.0, target->wy - 4.0, 60.0, &dist) == target->progressKey);
            CHECK(std::fabs(dist - 5.0) < 0.01);
            CHECK(st.data.nearestUncollectedKey(*ahol, target->wx + 3.0, target->wy - 4.0, 4.0).empty());
            // Along a path (a base jump is reported at the landing, its marker is the take-off): the
            // uncollected marker nearest to any point of the path
            {
                const std::vector<std::pair<double, double>> path = {
                    {target->wx + 900.0, target->wy}, {target->wx + 6.0, target->wy + 8.0}, {target->wx + 500.0, target->wy}};
                double along = -1.0;
                CHECK(st.data.nearestUncollectedKeyAlong(*ahol, path, 60.0, &along) == target->progressKey);
                CHECK(std::fabs(along - 10.0) < 0.01);
                CHECK(st.data.nearestUncollectedKeyAlong(*ahol, {{target->wx + 900.0, target->wy}}, 60.0).empty());
                CHECK(st.data.nearestUncollectedKeyAlong(*ahol, {}, 60.0).empty());
            }
            {
                // Minimap targets: nearest first, only enabled categories, never collected ones
                auto& ds = st.data.mapgenie;
                const bool wasEnabled = ds.categories[target->catIndex].enabled;
                ds.categories[target->catIndex].enabled = true;
                std::vector<lmap::MapDataStore::NearbyMarker> nearby;
                st.data.nearestUncollected(lmap::MapSource::MapGenie, target->wx, target->wy, 300.0, 5, nearby);
                CHECK(!nearby.empty() && nearby.size() <= 5 && nearby.front().progressKey == target->progressKey);
                for (size_t i = 1; i < nearby.size(); ++i) CHECK(nearby[i - 1].dist <= nearby[i].dist && nearby[i].dist <= 300.0);
                std::vector<lmap::MapDataStore::NearbyMarker> world;
                st.data.worldBlips(lmap::MapSource::MapGenie, target->wx, target->wy, world);
                const auto expected = std::count_if(ds.markers.begin(), ds.markers.end(), [&](const auto& m) {
                    return !m.collectedCached && st.data.shown(ds, m);
                });
                CHECK(world.size() == static_cast<size_t>(expected) && world.size() > 40 && world.back().dist > 350.0);
                for (size_t i = 0; i < nearby.size(); ++i) {
                    CHECK(world[i].progressKey == nearby[i].progressKey && world[i].category == nearby[i].category &&
                          world[i].group == nearby[i].group && world[i].title == nearby[i].title);
                }
                for (size_t i = 1; i < world.size(); ++i) {
                    CHECK(world[i - 1].dist < world[i].dist || (world[i - 1].dist == world[i].dist &&
                          world[i - 1].progressKey < world[i].progressKey));
                }
                const size_t mgCount = world.size();
                st.data.worldBlips(lmap::MapSource::Gamersky, target->wx, target->wy, world);
                for (const auto& n : world) CHECK(n.category->source == lmap::MapSource::Gamersky);
                const size_t gsCount = world.size();
                st.data.worldBlips(lmap::MapSource::Both, target->wx, target->wy, world);
                CHECK(world.size() == mgCount + gsCount);
                st.data.nearestUncollected(lmap::MapSource::Gamersky, target->wx, target->wy, 300.0, 5, nearby);
                for (const auto& n : nearby) CHECK(n.progressKey != target->progressKey);
                ds.categories[target->catIndex].enabled = false;
                st.data.nearestUncollected(lmap::MapSource::MapGenie, target->wx, target->wy, 300.0, 5, nearby);
                for (const auto& n : nearby) CHECK(n.progressKey != target->progressKey);
                st.data.worldBlips(lmap::MapSource::MapGenie, target->wx, target->wy, world);
                for (const auto& n : world) CHECK(n.category != &ds.categories[target->catIndex]);
                ds.categories[target->catIndex].enabled = true;
                st.data.progress.collected.insert(target->progressKey);
                st.data.mapgenie.recountCollected(st.data.progress);
                st.data.nearestUncollected(lmap::MapSource::MapGenie, target->wx, target->wy, 300.0, 5, nearby);
                for (const auto& n : nearby) CHECK(n.progressKey != target->progressKey);
                st.data.worldBlips(lmap::MapSource::MapGenie, target->wx, target->wy, world);
                CHECK(world.size() + 1 == mgCount);
                for (const auto& n : world) CHECK(n.progressKey != target->progressKey);
                st.data.progress.collected.erase(target->progressKey);
                st.data.mapgenie.recountCollected(st.data.progress);
                ds.categories[target->catIndex].enabled = wasEnabled;
            }
            st.data.progress.collected.insert(target->progressKey);
            st.data.mapgenie.recountCollected(st.data.progress);
            CHECK(st.data.nearestUncollectedKey(*ahol, target->wx, target->wy, 1.0).empty());
            if (!wasCollected) st.data.progress.collected.erase(target->progressKey);
            st.data.mapgenie.recountCollected(st.data.progress);
            // Collected cache: every marker's cached flag mirrors the progress store,
            // and the world grid returns exactly the brute-force rect contents.
            for (const auto& m : st.data.mapgenie.markers) {
                CHECK(m.collectedCached == st.data.progress.isCollected(m.progressKey));
            }
            {
                std::vector<int> viaGrid;
                const double rects[4][4] = {
                    {target->wx - 300.0, target->wy - 300.0, target->wx + 300.0, target->wy + 300.0},
                    {target->wx - 5000.0, target->wy - 5000.0, target->wx + 5000.0, target->wy + 5000.0},
                    {target->wx + 100000.0, target->wy, target->wx + 101000.0, target->wy + 1000.0},
                    {-1e9, -1e9, 1e9, 1e9}};
                for (const auto& r : rects) {
                    st.data.mapgenie.queryWorldRect(r[0], r[1], r[2], r[3], viaGrid);
                    std::set<int> gridSet(viaGrid.begin(), viaGrid.end());
                    CHECK(gridSet.size() == viaGrid.size());  // no duplicates
                    size_t brute = 0;
                    for (int i = 0; i < static_cast<int>(st.data.mapgenie.markers.size()); ++i) {
                        const auto& m = st.data.mapgenie.markers[i];
                        const bool inside = m.wx >= r[0] && m.wx <= r[2] && m.wy >= r[1] && m.wy <= r[3];
                        CHECK(gridSet.count(i) == (inside ? 1u : 0u));
                        if (inside) ++brute;
                    }
                    CHECK(viaGrid.size() == brute);
                }
            }
            // A 'p' hash alone never yields a key through the plain resolver
            uint32_t poolHash = 0;
            for (const auto& item : items.items()) {
                if (item.kind == 'p') { poolHash = item.hash; break; }
            }
            std::vector<std::string> none;
            lmap::GameSyncResolver plain;
            plain.resolve(items, {poolHash}, none);
            CHECK(poolHash != 0 && none.empty());
            // Category counters (kind 'n'): the reading category points at the reading markers
            // (one per title of the 45 the game counts, so it can never be reported complete;
            // a counter reported without a position is tested below)
            const lmap::GameItem* reading = items.find(0xF00DFD81u);
            CHECK(reading != nullptr && reading->kind == 'n' && reading->progressKey == "reading");
            CHECK(items.pool("reading") != nullptr && items.pool("reading")->size() == 49);
            // Minimap icon rules: a category rule wins over its group's rule
            lmap::MinimapIconRules iconRules;
            CHECK(iconRules.load(assetsDir / "data" / "minimap_icons.txt"));
            const lmap::MinimapIconRule* weaponRule = iconRules.match("Unique Weapon Variant", "Exploration");
            CHECK(weaponRule != nullptr && weaponRule->sprite == "blip_weapon_pistol" &&
                  weaponRule->spriteHash == lmap::joaat("blip_weapon_pistol"));
            const lmap::MinimapIconRule* bookRule = iconRules.match("Magazine, Book, or Comic", "Exploration");
            CHECK(bookRule != nullptr && bookRule->sprite.empty() && bookRule->spriteHash == 0 &&
                  bookRule->styleHash == lmap::joaat("blip_style_investigation"));
            CHECK(iconRules.match("ATM", "Points of Interest") == nullptr);
            // Style family (watches, clothes, magazine looks): the sunglasses emoji (catalog round 6)
            const lmap::MinimapIconRule* watchRule = iconRules.match("Watch", "Style");
            CHECK(watchRule != nullptr && watchRule->sprite == "blip_emoji_sunglasses" &&
                  watchRule->styleHash == lmap::joaat("blip_style_pickup_object"));
            // 1.14: icons of their own for places that shared their group's, or had none
            {
                const std::tuple<const char*, const char*, const char*> own[] = {
                    {"Safe", "Robberies", "blip_lock"},
                    {"Contact", "Robberies", "blip_npc"},
                    {"Kitty Litter Lab", "Robberies", "blip_emoji_poop"},
                    {"Top Fun Drones", "Racing", "blip_plane"},
                    {"Base Jump", "Stunts", "blip_plane"},
                    {"Knife Flight", "Stunts", "blip_plane"},
                    {"Shooting Range", "Activities", "blip_emoji_gun"},
                    {"Ammu-Nation", "Points of Interest", "blip_emoji_gun"},
                    {"Club", "Points of Interest", "blip_emoji_party"},
                    // the groups of 1.53, which had none (issue 42)
                    {"Yellow Box", "Loot", "blip_cash"},
                    {"SCOOP Container", "Loot", "blip_van"},
                    {"SCOOP Crate", "Loot", "blip_van"},
                    {"Safe with a Code", "Loot", "blip_lock"},
                    {"Other Safe", "Loot", "blip_lock"},
                    {"Keypad Door", "More Places", "blip_lock"},
                    {"Street Encounter", "More Places", "blip_npc"},
                    {"Helipad", "More Places", "blip_plane"},
                    {"Kirk Effigy", "More Places", ""},
                    // their groups keep theirs
                    {"ATM (Towable)", "Robberies", "blip_cash"},
                    {"Stunt Jump", "Stunts", "blip_car"},
                    {"Racing Challenge", "Racing", "blip_car"},
                    {"Arcade Machine", "Activities", ""}};
                for (const auto& [category, group, sprite] : own) {
                    const lmap::MinimapIconRule* rule = iconRules.match(category, group);
                    CHECK(rule != nullptr && rule->sprite == sprite);
                }
                // A name the game does not have gives an invisible blip: only those seen in game
                const std::set<std::string> seen = {"", "blip_weapon_pistol", "blip_cash", "blip_car", "blip_boat", "blip_plane",
                    "blip_lock", "blip_npc", "blip_van", "blip_emoji_skull", "blip_emoji_camera", "blip_emoji_money", "blip_emoji_fire",
                    "blip_emoji_heart", "blip_emoji_star", "blip_emoji_eyes", "blip_emoji_diamond", "blip_emoji_gun",
                    "blip_emoji_party", "blip_emoji_poop", "blip_emoji_sunglasses"};
                for (const auto& rule : iconRules.rules()) CHECK(seen.count(rule.sprite) == 1);
                std::printf("[PASS] Minimap icons: own icons of 1.14, only sprites seen in game\n");
            }
            for (const auto& rule : iconRules.rules()) {
                bool named = false;
                for (const auto& c : st.data.mapgenie.categories) named = named || c.name == rule.name;
                for (const auto& g : st.data.mapgenie.groups) named = named || g.name == rule.name;
                CHECK(named);
            }
            CHECK(iconRules.labelFor('k', 0xCB1AC53u) == 0xCB1AC53u);   // weapon kit: its own name
            CHECK(iconRules.labelFor('c', 0x00F01FA2u) == 0x33E2E9FDu);  // anything else: "Pick-up"
            CHECK(iconRules.labelFor(0, 0) == 0x33E2E9FDu);
            CHECK(iconRules.labelFor('k', 0) == 0x33E2E9FDu);
            lmap::MinimapIconRules defaults;
            defaults.loadDefaults();
            CHECK(defaults.match("Unique Weapon Variant", "") != nullptr && defaults.match("Safe", "Robberies") == nullptr);
            size_t counters = 0;
            for (const auto& item : items.items()) counters += item.kind == 'n' ? 1 : 0;
            CHECK(counters == 2);

            // Statistic ids as the game reads them: 32-bit {base, qualifier, owner}
            {
                uint64_t statIdBuf[4];
                lmap::makeStatId(0x7B9F9321u, 0, 0x2E7A0F25u, statIdBuf);  // gang location: the location is the owner
                CHECK(statIdBuf[0] == 0x7B9F9321ull && statIdBuf[1] == 0x2E7A0F25ull && statIdBuf[2] == 0 && statIdBuf[3] == 0);
                lmap::makeStatId(0x11111111u, 0x0C900C07u, lmap::joaat("story000"), statIdBuf);
                CHECK(statIdBuf[0] == 0x0C900C0711111111ull && statIdBuf[1] == lmap::joaat("story000"));
            }
            // Stunts (kind t: exact marker; kind j: by position) and meditation spots (kind m: by position)
            {
                size_t stunts = 0, baseJumps = 0, meditations = 0;
                for (const auto& item : items.items()) {
                    stunts += item.kind == 't' ? 1 : 0;
                    baseJumps += item.kind == 'j' ? 1 : 0;
                    meditations += item.kind == 'm' ? 1 : 0;
                }
                CHECK(stunts == 372 && baseJumps == 25 && meditations == 18);
                CHECK(items.pool("base_jump") != nullptr && items.pool("base_jump")->size() == 25);
                CHECK(items.pool("meditation") != nullptr && items.pool("meditation")->size() == 11);
                CHECK(items.poolItemCount("base_jump") == 25 && items.poolItemCount("meditation") == 18);
                // The stunt jump the game reported done in the probe is the marker ticked by hand
                const lmap::GameItem* jump = items.find(0x0C900C07u);
                CHECK(jump != nullptr && jump->kind == 't');
                std::vector<std::string> stuntKeys;
                lmap::GameSyncResolver stuntResolver;
                stuntResolver.resolve(items, {0x0C900C07u}, stuntKeys);
                CHECK(stuntKeys.size() == 1 && stuntKeys[0] == jump->progressKey);
                // Position kinds give a key only once learnt or when their pool is complete
                stuntKeys.clear();
                stuntResolver.resolve(items, {0x8335543Eu}, stuntKeys);
                CHECK(stuntKeys.empty());
                std::vector<uint32_t> allBase;
                for (const auto& item : items.items()) if (item.kind == 'j') allBase.push_back(item.hash);
                stuntResolver.resolve(items, allBase, stuntKeys);
                CHECK(stuntKeys.size() == 25);
            }
            // Robbery locations (stat robbed.<location>, owner story000): kind r with an exact marker,
            // kind q for the three names used twice (position pools of two markers)
            {
                size_t exactRob = 0, pairRob = 0;
                for (const auto& item : items.items()) {
                    exactRob += item.kind == 'r' ? 1 : 0;
                    pairRob += item.kind == 'q' ? 1 : 0;
                }
                CHECK(exactRob == 165 && pairRob == 8);
                CHECK(lmap::isPoolKind('q') && !lmap::isPoolKind('r'));
                for (const auto& item : items.items()) {
                    if (item.kind != 'q') continue;
                    CHECK(items.pool(item.progressKey) != nullptr && items.pool(item.progressKey)->size() == 2);
                    CHECK(items.poolItemCount(item.progressKey) == 2);
                }
                // Donovan Banks & Co., robbed in the probe of 1.8, is its own marker
                const lmap::GameItem* donovan = items.find(0xCBAC4A98u);
                CHECK(donovan != nullptr && donovan->kind == 'r');
                bool titled = false;
                for (const auto& m : st.data.mapgenie.markers) {
                    if (m.progressKey == donovan->progressKey) titled = m.title == "Donovan Banks & Co.";
                }
                CHECK(titled);
                std::vector<std::string> robKeys;
                lmap::GameSyncResolver robResolver;
                robResolver.resolve(items, {0xCBAC4A98u}, robKeys);
                CHECK(robKeys.size() == 1 && robKeys[0] == donovan->progressKey);
            }
            // Activities (1.12): drone routes (kind d), race challenges (kind h), shooting ranges (kind a: one
            // id per course, the range's marker once every course has a medal)
            {
                size_t routes = 0, challenges = 0, courses = 0;
                std::unordered_map<std::string, int> perMarker;
                for (const auto& item : items.items()) {
                    routes += item.kind == 'd' ? 1 : 0;
                    challenges += item.kind == 'h' ? 1 : 0;
                    courses += item.kind == 'a' ? 1 : 0;
                    if (item.kind == 'd' || item.kind == 'h') perMarker[item.progressKey]++;
                }
                CHECK(routes == 42 && challenges == 13 && courses == 42);
                CHECK(perMarker.size() == 55);  // one marker each
                auto titleOf = [&](const std::string& key) {
                    for (const auto& m : st.data.mapgenie.markers) if (m.progressKey == key) return m.title;
                    return std::string();
                };
                // What the game answered in the session of 15 December
                const lmap::GameItem* draper = items.find(lmap::joaat("draperisland.routea"));
                CHECK(draper != nullptr && draper->kind == 'd' && draper->progressKey == "mg:1091790");
                lmap::GameStat stat;
                CHECK(lmap::gameStatOf(*draper, stat));
                CHECK(stat.base == lmap::joaat("completionstate") && stat.qualifier == lmap::joaat("routea") &&
                      stat.owner == lmap::joaat("draperisland") && !stat.isBool);
                CHECK(!stat.done(0) && stat.done(1) && stat.done(3));  // flown, then flown under par
                const lmap::GameItem* dirt = items.find(lmap::joaat("mudclubmxambienttimetrial"));
                CHECK(dirt != nullptr && dirt->kind == 'h' && titleOf(dirt->progressKey) == "Thrillbilly Mud Club - Dirt Track Trial");
                const lmap::GameItem* oval = items.find(0x5F1C728Du);
                CHECK(oval != nullptr && titleOf(oval->progressKey) == "Thrillbilly Mud Club - Oval Trial");
                CHECK(lmap::gameStatOf(*dirt, stat));
                CHECK(stat.base == lmap::joaat("highestmedal") && stat.qualifier == dirt->hash && stat.owner == lmap::joaat("story000"));
                CHECK(!stat.done(0) && !stat.done(1) && stat.done(2) && stat.done(3) && stat.done(4));  // bronze at least
                const lmap::GameItem* zombie = items.find(lmap::joaat("rodgersundeadrange.beginner"));
                CHECK(zombie != nullptr && zombie->kind == 'a' && zombie->progressKey == "rodgersundeadrange");
                CHECK(lmap::gameStatOf(*zombie, stat));
                CHECK(stat.base == lmap::joaat("highestmedal") && stat.qualifier == lmap::joaat("beginner") &&
                      stat.owner == lmap::joaat("rodgersundeadrange") && !stat.done(1) && stat.done(2));
                // The zombie range waits for its four courses; a range has three or four
                const auto& range = items.sets().at("rodgersundeadrange");
                CHECK(range.memberCount == 4 && range.progressKeys.size() == 1 &&
                      titleOf(range.progressKeys[0]) == "Rodgers Ranch Zombie Range");
                CHECK(items.sets().at("griffin3pointrange").memberCount == 3);
                lmap::GameSyncResolver ranges;
                std::vector<std::string> rangeKeys;
                ranges.resolve(items, {zombie->hash, lmap::joaat("rodgersundeadrange.intermediate"),
                                       lmap::joaat("rodgersundeadrange.advanced")}, rangeKeys);
                CHECK(rangeKeys.empty());
                ranges.resolve(items, {lmap::joaat("rodgersundeadrange.master")}, rangeKeys);
                CHECK(rangeKeys.size() == 1 && rangeKeys[0] == range.progressKeys[0]);
                // The statistics of the earlier kinds are unchanged
                CHECK(lmap::gameStatOf(*items.find(0x0C900C07u), stat));
                CHECK(stat.base == lmap::joaat("completionstate") && stat.qualifier == 0x0C900C07u &&
                      stat.owner == lmap::joaat("story000") && !stat.isBool && stat.done(1));
                CHECK(lmap::gameStatOf(*items.find(0xCBAC4A98u), stat) && stat.base == lmap::joaat("robbed") && stat.done(1));
                for (const auto& item : items.items()) {
                    const bool read = lmap::gameStatOf(item, stat);
                    CHECK(read == (std::string("tjmrqdhavxyuofleM").find(item.kind) != std::string::npos));
                    if (item.kind == 'm') CHECK(stat.isBool && stat.base == 0xA74BEE3Du && stat.done(1) && !stat.done(0));
                }
                std::printf("[PASS] Activities: 42 drone routes, 13 race challenges, 12 shooting ranges\n");
            }
            // Safes (1.13): ticked with the illegal operation they belong to. Circuits (kind v): the races of a
            // circuit, once the game counts as many different races won as the map has markers
            {
                size_t operations = 0, circuits = 0;
                for (const auto& item : items.items()) {
                    operations += item.kind == 'g' ? 1 : 0;
                    circuits += item.kind == 'v' ? 1 : 0;
                }
                CHECK(operations == 40 && circuits == 6);
                lmap::GameSyncResolver safes;
                std::vector<std::string> ticked;
                const uint32_t rvPark = lmap::joaat("compoundkingfishersbreedingcamp");
                safes.resolve(items, {rvPark}, ticked);
                CHECK(ticked.size() == 3);  // the operation and its two safes
                CHECK(std::find(ticked.begin(), ticked.end(), "mg:1090292") != ticked.end());
                CHECK(std::find(ticked.begin(), ticked.end(), "mg:1090293") != ticked.end());
                // An operation without a safe ticks its own marker only
                ticked.clear();
                safes.resolve(items, {lmap::joaat("compoundkingfishersfishingshacks")}, ticked);
                CHECK(ticked.size() == 1);
                std::vector<uint32_t> every;
                for (const auto& item : items.items()) if (item.kind == 'g') every.push_back(item.hash);
                ticked.clear();
                safes.resolve(items, every, ticked);
                CHECK(std::set<std::string>(ticked.begin(), ticked.end()).size() == 80);  // 40 operations, 40 safes

                const lmap::GameItem* mudClub = items.find(lmap::joaat("thrillbillymudclubgroup"));
                CHECK(mudClub != nullptr && mudClub->kind == 'v');
                lmap::GameStat stat;
                CHECK(lmap::gameStatOf(*mudClub, stat));
                CHECK(stat.base == lmap::joaat("uniqueraceswon") && stat.qualifier == mudClub->hash &&
                      stat.owner == lmap::joaat("story000") && !stat.isBool);
                CHECK(!stat.done(0) && !stat.done(7) && stat.done(8));
                ticked.clear();
                safes.resolve(items, {mudClub->hash}, ticked);
                CHECK(ticked.size() == 8);
                std::printf("[PASS] Safes with their operation, race circuits\n");
            }
            // Towed ATMs (1.13, kind x): the game only counts them (stat robbed.atmrobberylocations), each rise
            // ticks the towable ATM the player was at. Positions and path of the session of 15 December
            {
                const lmap::GameItem* atm = items.find(lmap::joaat("atmrobberylocations"));
                CHECK(atm != nullptr && atm->kind == 'x');
                const auto* pool = items.pool(atm->progressKey);
                CHECK(pool != nullptr && pool->size() == 127);
                lmap::GameStat stat;
                CHECK(lmap::gameStatOf(*atm, stat) && stat.base == lmap::joaat("robbed") && stat.owner == lmap::joaat("story000"));
                // Never from a hash alone: what was towed before the mod has no place
                std::vector<std::string> placed;
                lmap::GameSyncResolver atms;
                atms.resolve(items, {atm->hash}, placed);
                CHECK(placed.empty());

                const std::vector<std::pair<double, double>> first = {
                    {-6306, 4064}, {-6334, 3919}, {-6385, 3928}, {-6389, 3921}, {-6380, 3915}, {-6381, 3917}, {-6360, 3946}};
                const std::vector<std::pair<double, double>> second = {
                    {-6418, 3494}, {-6421, 3495}, {-6337, 2740}, {-6322, 2750}, {-6314, 2731}, {-6324, 2736}};
                double away = 0.0;
                CHECK(st.data.nearestKeyAlong(*pool, first, -6360, 3946, 150.0, 30.0, &away) == "mg:1090121" && away < 10.0);
                CHECK(st.data.nearestKeyAlong(*pool, second, -6324, 2736, 150.0, 30.0) == "mg:1090119");
                // A marker met on the way but left far behind is not the one
                CHECK(st.data.nearestKeyAlong(*pool, first, -6360, 4946, 150.0, 30.0).empty());
                CHECK(st.data.nearestKeyAlong(*pool, {}, -6360, 3946, 150.0, 30.0).empty());
                // Towed again: the same marker comes back, not its neighbour, even once collected
                const bool had = st.data.progress.isCollected("mg:1090121");
                st.data.progress.collected.insert("mg:1090121");
                CHECK(st.data.nearestKeyAlong(*pool, first, -6360, 3946, 150.0, 30.0) == "mg:1090121");
                if (!had) st.data.progress.collected.erase("mg:1090121");

                // One find per rise of one; the first reading and another save's value are only remembered
                lmap::CounterRise rise;
                CHECK(!rise.next(4) && !rise.next(4) && rise.next(5) && !rise.next(5));
                CHECK(!rise.next(0) && rise.next(1) && !rise.next(12) && rise.next(13));
                std::printf("[PASS] Towed ATMs: counter rises, nearest towable ATM of the path\n");
            }
            // Labs (exact kind 'b' Discovery FlagState bit 7 locations, replacing legacy noisy 'y' sidetaskscompleted counter)
            {
                CHECK(items.find(lmap::joaat("sidetaskscompleted")) == nullptr && items.pool("lab") == nullptr);
                CHECK(lmap::isCounterKind('y') && lmap::isCounterKind('x'));
                const lmap::CounterReach reach = lmap::counterReach('y');
                CHECK(reach.seconds == 10 && reach.fromPath < 66.0 && lmap::counterReach('x').seconds == 60);
                // All 20 Kitty Litter Labs are mapped 1-to-1 via Discovery bit 7 ('b') for load-time retroactive sync
                const lmap::GameItem* labNorth = items.find(0xE6F825A6u);   // syntheticslabnorthcrosstownlockup -> mg:1097658
                const lmap::GameItem* labCentral = items.find(0xF71397DCu); // syntheticslabcentralcrosstownlockup -> mg:1097654
                CHECK(labNorth != nullptr && labNorth->kind == 'b' && labNorth->progressKey == "mg:1097658");
                CHECK(labCentral != nullptr && labCentral->kind == 'b' && labCentral->progressKey == "mg:1097654");
                std::vector<std::string> placed;
                lmap::GameSyncResolver labs;
                labs.resolve(items, {labNorth->hash, labCentral->hash}, placed);
                CHECK(placed.size() == 2 && placed[0] == "mg:1097658" && placed[1] == "mg:1097654");
                std::printf("[PASS] Labs: 20 exact Discovery bit-7 locations, ticked retroactively at load\n");
            }
            // Standout vehicles (1.39, kind u): the game's compendium counts every vehicle met and the base models among
            // them (stats studied.vehicles and studied.<2b12592f>, Save Garage); the rest are the standout vehicles.
            // Each rise ticks the nearest unticked one around the player
            {
                const lmap::GameItem* standout = items.find(lmap::joaat("vehicles"));
                CHECK(standout != nullptr && standout->kind == 'u' && lmap::isCounterKind('u') && lmap::countsEachPlaceOnce('u') &&
                      !lmap::countsEachPlaceOnce('x') && !lmap::countsEachPlaceOnce('y'));
                const auto* pool = items.pool(standout->progressKey);
                CHECK(pool != nullptr && pool->size() == 237);
                lmap::GameStat stat;
                CHECK(lmap::gameStatOf(*standout, stat) && stat.base == lmap::joaat("studied") && !stat.isBool &&
                      stat.qualifier == lmap::joaat("vehicles") && stat.lessQualifier == 0x2B12592Fu &&
                      stat.owner == lmap::joaat("story000"));
                lmap::GameStat atmStat;
                CHECK(lmap::gameStatOf(*items.find(lmap::joaat("atmrobberylocations")), atmStat) && atmStat.lessQualifier == 0);
                // A base model met raises both statistics: no find. A standout vehicle raises the first one only
                uint32_t count = 0;
                lmap::CounterRise rise;
                CHECK(lmap::counterDifference(163, 152, count) && count == 11 && !rise.next(count));
                CHECK(lmap::counterDifference(164, 153, count) && !rise.next(count));
                CHECK(lmap::counterDifference(165, 153, count) && rise.next(count));
                CHECK(lmap::counterDifference(167, 154, count) && rise.next(count));  // met with its own base model
                CHECK(!lmap::counterDifference(3, 4, count));
                // Two or three scanned between two readings (25 December 2026: 29 then 31): as many finds. More
                // than that, or a lower count, is another save. The other counters keep to a rise of one
                lmap::CounterRise several;
                CHECK(several.rise(29, 3) == 0 && several.rise(31, 3) == 2 && several.rise(31, 3) == 0 &&
                      several.rise(34, 3) == 3 && several.rise(38, 3) == 0 && several.rise(37, 3) == 0 && several.rise(38, 3) == 1);
                CHECK(lmap::counterMostAtOnce('u') == 3 && lmap::counterMostAtOnce('x') == 1 && lmap::counterMostAtOnce('y') == 1);
                // Seen late, they were scanned further back along the path
                CHECK(lmap::counterTrailSeconds('u', 1) == 10 && lmap::counterTrailSeconds('u', 2) == 60 &&
                      lmap::counterTrailSeconds('x', 1) == 60);
                // Never from the count alone: the vehicles met before the mod have no place
                std::vector<std::string> placed;
                lmap::GameSyncResolver standouts;
                standouts.resolve(items, {standout->hash}, placed);
                CHECK(placed.empty());
                // The BMX of Little Cuba (Pedal Power #06), scanned on 23 December 2026 at its marker
                const std::vector<std::string> pair = {"mg:1109665", "mg:1109678", "mg:1109679"};
                std::vector<bool> had;
                for (const auto& key : pair) {
                    had.push_back(st.data.progress.isCollected(key));
                    st.data.progress.collected.erase(key);
                }
                st.data.mapgenie.recountCollected(st.data.progress);
                double bmxDist = 0.0;
                CHECK(st.data.nearestUncollectedKey(*pool, -1292.0, 451.0, 60.0, &bmxDist) == "mg:1109665" && bmxDist < 10.0);
                CHECK(st.data.nearestUncollectedKey(*pool, -1292.0, 951.0, 60.0).empty());
                // Two vehicles parked 5 m apart: the second rise takes the other one
                const lmap::Marker* growler = nullptr;
                for (const auto& m : st.data.mapgenie.markers) {
                    if (m.progressKey == "mg:1109678") growler = &m;
                }
                CHECK(growler != nullptr);
                if (growler) {
                    CHECK(st.data.nearestUncollectedKey(*pool, growler->wx, growler->wy, 60.0) == "mg:1109678");
                    st.data.progress.collected.insert("mg:1109678");
                    st.data.mapgenie.recountCollected(st.data.progress);
                    CHECK(st.data.nearestUncollectedKey(*pool, growler->wx, growler->wy, 60.0) == "mg:1109679");
                }
                for (size_t i = 0; i < pair.size(); ++i) {
                    if (had[i]) st.data.progress.collected.insert(pair[i]);
                    else st.data.progress.collected.erase(pair[i]);
                }
                st.data.mapgenie.recountCollected(st.data.progress);
                std::printf("[PASS] Standout vehicles: compendium counter, nearest unticked vehicle\n");
            }
            // Research probe of game statistics (stat_probe=1): one line per statistic
            {
                lmap::StatProbeEntry e;
                CHECK(lmap::parseStatProbeLine("stunt.jump.011ee08f int 0x1A2B3C4D 0x011EE08F", e));
                CHECK(e.label == "stunt.jump.011ee08f" && !e.isBool && e.base == 0x1A2B3C4Du && e.qualifier == 0x011EE08Fu);
                CHECK(lmap::parseStatProbeLine("meditation.2eeb9ddd bool 0xA74BEE3D 0x2EEB9DDD\r", e));
                CHECK(e.isBool && e.base == 0xA74BEE3Du && e.qualifier == 0x2EEB9DDDu);
                CHECK(lmap::parseStatProbeLine("count.meditations int 0x12345678 0x00000000", e) && e.qualifier == 0);
                CHECK(!lmap::parseStatProbeLine("# comment", e));
                CHECK(!lmap::parseStatProbeLine("", e));
                CHECK(!lmap::parseStatProbeLine("label float 0x1 0x2", e));
                CHECK(!lmap::parseStatProbeLine("label int 12 0x2", e));
                CHECK(!lmap::parseStatProbeLine("label int 0x1", e));
                CHECK(lmap::statProbeGroup("stunt.jump.011ee08f") == "stunt.jump");
                CHECK(lmap::statProbeGroup("count.meditations") == "count.meditations");

                // An owner of its own (a shooting range, a drone venue) as an optional last field
                CHECK(lmap::parseStatProbeLine("stunt.jump.011ee08f int 0x1A2B3C4D 0x011EE08F", e) && !e.hasOwner);
                CHECK(lmap::parseStatProbeLine("act.drone_route.capri.routea int 0x9164BFEF 0x00000012 0x00000034", e));
                CHECK(e.hasOwner && e.owner == 0x34u && e.qualifier == 0x12u);
                CHECK(!lmap::parseStatProbeLine("act.x int 0x1 0x2 nothex", e));
                CHECK(lmap::statProbeGroup("act.drone_route.capri.routea") == "act.drone_route");
                CHECK(lmap::statProbeGroup("act.race_won.063f3aef") == "act.race_won");

                // Activities are watched while playing: only a change after the first reading counts
                lmap::StatWatch watch;
                CHECK(lmap::StatWatch::watched("act.race_won.063f3aef") && !lmap::StatWatch::watched("stunt.jump.011ee08f"));
                int before = -1;
                CHECK(!watch.changed(7, 0, before));
                CHECK(!watch.changed(7, 0, before));
                CHECK(watch.changed(7, 1, before) && before == 0);
                CHECK(!watch.changed(7, 1, before));
                CHECK(!watch.changed(8, 5, before));

                // The list shipped: every activity, each statistic once
                std::ifstream list(assetsDir / "data" / "stat_probe.txt");
                CHECK(list.is_open());
                std::map<std::string, int> groups;
                std::set<std::tuple<uint32_t, uint32_t, uint32_t, bool>> ids;
                std::string text;
                while (std::getline(list, text)) {
                    if (text.empty() || text[0] == '#') continue;
                    CHECK(lmap::parseStatProbeLine(text, e));
                    ++groups[lmap::statProbeGroup(e.label)];
                    if (lmap::StatWatch::watched(e.label)) CHECK(ids.insert({e.base, e.qualifier, e.owner, e.hasOwner}).second);
                }
                CHECK(groups["act.race_won"] == 41 && groups["act.race_played"] == 41 && groups["act.challenge"] == 13);
                CHECK(groups["act.range"] == 42 && groups["act.range_runs"] == 42);
                CHECK(groups["act.drone_route"] == 42 && groups["act.drone_tries"] == 42 && groups["act.drone_found"] == 14);
                std::printf("[PASS] Research probe: activities with their own owner, changes watched while playing\n");
            }

            // Catch-up at load for 'p' items: the learnt marker of an id, kept on disk
            auto poolHashes = [&](const std::string& pool) {
                std::vector<uint32_t> out;
                for (const auto& item : items.items()) {
                    if (item.kind == 'p' && item.progressKey == pool) out.push_back(item.hash);
                }
                return out;
            };
            const std::vector<uint32_t> aholIds = poolHashes("ahol");
            const std::vector<uint32_t> watchIds = poolHashes("watch");
            CHECK(aholIds.size() == 9 && items.poolItemCount("ahol") == 9);
            CHECK(watchIds.size() == 24 && items.poolItemCount("watch") == 24);
            const std::filesystem::path learnedPath = std::filesystem::temp_directory_path() / "leonidanativemap_learned_test.txt";
            std::filesystem::remove(learnedPath);
            {
                lmap::LearnedItems learned;
                learned.load(learnedPath);
                CHECK(learned.size() == 0 && learned.find(aholIds[0]) == nullptr);
                CHECK(learned.add(aholIds[0], ahol->front()));
                CHECK(!learned.add(aholIds[0], ahol->back()));
                CHECK(learned.add(watchIds[0], ahol->front()));  // a marker of another pool: never used
            }
            lmap::LearnedItems learned;
            learned.load(learnedPath);
            CHECK(learned.size() == 2 && learned.find(aholIds[0]) && *learned.find(aholIds[0]) == ahol->front());
            std::vector<std::string> caught;
            lmap::GameSyncResolver catchUp;
            catchUp.resolve(items, {aholIds[0], watchIds[0]}, caught, &learned);
            CHECK(caught.size() == 1 && caught[0] == ahol->front());
            std::filesystem::remove(learnedPath);
            {
                // Resync to the loaded save (#26): only what the game can tell marker by marker is unticked
                const lmap::GameItem* plainItem = nullptr;
                const lmap::GameItem* kit = nullptr;
                const lmap::GameItem* counter = nullptr;
                std::vector<uint32_t> courses;
                std::string range;  // a shooting range: a set
                bool watchCounted = false;
                for (const auto& item : items.items()) {
                    if (!plainItem && item.kind == 'c' && !items.companions(item.progressKey)) plainItem = &item;
                    if (!kit && item.kind == 'k') kit = &item;
                    if (!counter && lmap::isCounterKind(item.kind)) counter = &item;
                    if (item.kind == 'a' && range.empty() && items.sets().at(item.progressKey).memberCount > 1) range = item.progressKey;
                    if (item.kind == 'a' && item.progressKey == range) courses.push_back(item.hash);
                    if ((item.kind == 'n' || lmap::isCounterKind(item.kind)) && item.progressKey == "watch") watchCounted = true;
                }
                CHECK(plainItem && kit && counter && courses.size() > 1);
                using Keys = std::vector<std::string>;
                CHECK(lmap::resyncUnticks(items, {}, {plainItem->hash}, nullptr, {}) == Keys{plainItem->progressKey});
                CHECK(lmap::resyncUnticks(items, {plainItem->hash}, {plainItem->hash}, nullptr, {}).empty());        // found wins
                CHECK(lmap::resyncUnticks(items, {}, {plainItem->hash}, nullptr, {plainItem->progressKey}).empty());  // kept by another id
                CHECK(lmap::resyncUnticks(items, {}, {kit->hash, counter->hash, 0x12345678u}, nullptr, {}).empty());
                // A set with one member missing: none of its markers stays
                CHECK(lmap::resyncUnticks(items, {courses.begin() + 1, courses.end()}, {courses[0]}, nullptr, {}).size() == items.sets().at(range).progressKeys.size());
                CHECK(lmap::resyncUnticks(items, courses, {}, nullptr, {}).empty());
                // A position item: its learnt marker only; unlearnt, nobody knows which marker it was
                CHECK(lmap::resyncUnticks(items, {}, {aholIds[0]}, nullptr, {}).empty());
                CHECK(lmap::resyncUnticks(items, {}, {aholIds[0]}, &learned, {}) == Keys{ahol->front()});
                // A whole pool answered with nothing found: all its markers, unless a counter ticks them too
                const auto* watchPool = items.pool("watch");
                CHECK(watchPool && lmap::resyncUnticks(items, {}, watchIds, nullptr, {}).size() == (watchCounted ? 0 : watchPool->size()));
                CHECK(lmap::resyncUnticks(items, {watchIds[0]}, {watchIds.begin() + 1, watchIds.end()}, nullptr, {}).empty());
                CHECK(lmap::resyncUnticks(items, {}, {watchIds.begin() + 1, watchIds.end()}, nullptr, {}).empty());  // one not answered
            }
            // A pool with as many ids as markers: all its markers once every id is found, only once
            caught.clear();
            std::vector<uint32_t> watchAllButOne(watchIds.begin(), watchIds.end() - 1);
            catchUp.resolve(items, watchAllButOne, caught, nullptr);
            CHECK(caught.empty());
            catchUp.resolve(items, {watchIds.back()}, caught, nullptr);
            CHECK(caught.size() == 24 && caught == *items.pool("watch"));
            caught.clear();
            catchUp.resolve(items, watchIds, caught, nullptr);
            CHECK(caught.empty());
            // ...never for a pool with fewer ids than markers (and a category counter for the unknown ids)
            CHECK(items.poolItemCount("reading") < items.pool("reading")->size() && items.hasCategoryCounter("reading"));
            catchUp.resolve(items, poolHashes("reading"), caught, nullptr);
            CHECK(caught.empty());
            // Found before the mod: a scan is ticked at load by its own marker (The Wonder Whale), and a pair
            // learnt by an older version is no longer looked at
            CHECK(items.pool("hoop") == nullptr && items.find(0x38DCB1B5u) && items.find(0x38DCB1B5u)->kind == 'c');
            catchUp.resolve(items, {0x38DCB1B5u}, caught, &learned);
            CHECK(caught == std::vector<std::string>{"mg:1091716"});
            caught.clear();
            // A category counter reported without a position means the whole category is found
            uint32_t catId = 0;
            for (const auto& item : items.items()) {
                if (item.kind == 'n' && item.progressKey == "meteorite") catId = item.hash;
            }
            CHECK(catId == 0x364E85A0u);
            catchUp.resolve(items, {catId}, caught, nullptr);
            CHECK(caught.size() == 304 && caught == *items.pool("meteorite"));
            caught.clear();
            catchUp.resolve(items, {catId}, caught, nullptr);
            CHECK(caught.empty());
            std::printf("[PASS] Catch-up at load: learnt markers, complete pools and categories\n");
        }

        std::printf("[PASS] Game sync: %zu game items resolve to markers, add-only marking\n", items.items().size());
    }
    std::printf("[PASS] Datasets loaded: Gamersky=%zu markers, MapGenie=%zu markers\n",
                st.data.gamersky.markers.size(), st.data.mapgenie.markers.size());

    {
        // progress.json: never lost to a damaged, cut, held or protected file
        namespace fs = std::filesystem;
        const auto dir = fs::temp_directory_path() / "leonida_progress_test";
        fs::remove_all(dir);
        const auto file = dir / "progress.json", bak = dir / "progress.json.bak", tmp = dir / "progress.json.tmp";
        auto put = [](const fs::path& where, const std::string& text) { std::ofstream(where, std::ios::binary) << text; };
        auto get = [](const fs::path& where) { std::string text; lmap::readWholeFile(where, text); return text; };
        auto damagedCopies = [&] {
            int n = 0;
            for (const auto& e : fs::directory_iterator(dir)) n += e.path().filename().string().find(".damaged-") != std::string::npos;
            return n;
        };
        using Load = lmap::ProgressLoad;
        lmap::ProgressStore full;
        CHECK(full.load(file, 0) == Load::Absent && full.collected.empty());
        for (int i = 0; i < 300; ++i) full.collected.insert("mg:" + std::to_string(1090000 + i));
        CHECK(full.save(file) && !fs::exists(tmp) && !fs::exists(bak));
        full.collected.insert("mg:7");
        CHECK(full.save(file) && fs::exists(bak) && !fs::exists(tmp));
        lmap::ProgressStore again;
        CHECK(again.load(file, 0) == Load::Read && again.collected == full.collected);
        CHECK(again.load(bak, 0) == Load::Read && again.collected.size() == 300);
        const std::string good = get(file);

        // Cut: the backup and what is still readable together; the damaged file is kept, the backup untouched
        put(file, good.substr(0, 1000));
        CHECK(again.load(file, 0) == Load::Damaged && again.collected.size() >= 300 && damagedCopies() == 1);
        CHECK(full.load(bak, 0) == Load::Read && full.collected.size() == 300);
        CHECK(full.load(file, 0) == Load::Read && full.collected == again.collected);
        // Cut without any backup (coming from 1.19): the whole keys before the cut
        fs::remove(bak);
        put(file, good.substr(0, 1000));
        CHECK(again.load(file, 0) == Load::Damaged && again.collected.size() > 60 && again.collected.size() < 90);
        for (const auto& k : again.collected) CHECK(good.find('"' + k + '"') != std::string::npos);
        // Empty, or another content
        fs::remove(bak);
        for (const char* text : {"", "{}", "[1,2]", "\x01\x02"}) {
            put(file, text);
            CHECK(again.load(file, 0) == Load::Damaged && again.collected.empty());
        }
        // Stopped between the old file and the new one
        fs::remove(file);
        put(tmp, good);
        CHECK(again.load(file, 0) == Load::Damaged && again.collected.size() == 301 && get(file).size() == good.size());

        // A cut temporary file alone: its whole keys. A stale one goes away, and a progress deleted on purpose stays so
        fs::remove(file);
        fs::remove(bak);
        put(tmp, good.substr(0, 1000));
        CHECK(again.load(file, 0) == Load::Damaged && again.collected.size() > 60);
        put(file, good);
        put(tmp, good);
        CHECK(again.load(file, 0) == Load::Read && !fs::exists(tmp));
        fs::remove(file);
        CHECK(again.load(file, 0) == Load::Absent && again.collected.empty());

        // The file gone but its backup there (antivirus, sync): the backup is the progress again, and the
        // next saves do not replace it with a nearly empty one. An empty or unreadable backup: a new player
        put(bak, good);
        CHECK(again.load(file, 0) == Load::Restored && again.collected.size() == 301 && get(bak) == good);
        CHECK(full.load(file, 0) == Load::Read && full.collected == again.collected);
        again.collected.insert("mg:5");
        CHECK(again.save(file));
        again.collected.insert("mg:6");
        CHECK(again.save(file) && full.load(bak, 0) == Load::Read && full.collected.size() == 302);
        fs::remove(file);
        put(bak, good.substr(0, 1000));
        CHECK(again.load(file, 0) == Load::Restored && again.collected.size() > 60 && again.collected.size() < 90);
        for (const char* text : {"", "{\"collected\":[]}", "\x01\x02"}) {
            fs::remove(file);
            put(bak, text);
            CHECK(again.load(file, 0) == Load::Absent && again.collected.empty() && !fs::exists(file));
        }
        fs::remove(bak);

        // Dated copies: one a day, the first of the day stays, the five last days kept, other files left alone
        {
            const auto backups = dir / "backups";
            auto copies = [&] {
                std::vector<std::string> names;
                std::error_code none;
                for (fs::directory_iterator it(backups, none), end; !none && it != end; it.increment(none)) names.push_back(it->path().filename().string());
                std::sort(names.begin(), names.end());
                return names;
            };
            CHECK(!lmap::ProgressStore::keepDatedCopy(file, "20261219") && copies().empty());  // no progress: no copy
            put(file, good);
            CHECK(!lmap::ProgressStore::keepDatedCopy(file, "2026-12-19") && !lmap::ProgressStore::keepDatedCopy(file, "../../x") && copies().empty());
            CHECK(lmap::ProgressStore::keepDatedCopy(file, "20261219") && get(backups / "progress-20261219.json") == good);
            put(file, "{\"collected\":[\"mg:1\"]}");
            CHECK(!lmap::ProgressStore::keepDatedCopy(file, "20261219") && get(backups / "progress-20261219.json") == good);
            put(backups / "mine.json", "x");
            put(backups / "progress-old.json", "x");
            for (const char* day : {"20261220", "20261221", "20261222", "20261223", "20270101"}) CHECK(lmap::ProgressStore::keepDatedCopy(file, day));
            CHECK((copies() == std::vector<std::string>{"mine.json", "progress-20261220.json", "progress-20261221.json", "progress-20261222.json",
                                                         "progress-20261223.json", "progress-20270101.json", "progress-old.json"}));
            CHECK(get(backups / "progress-20270101.json") == "{\"collected\":[\"mg:1\"]}" && get(file) == "{\"collected\":[\"mg:1\"]}");
            CHECK(lmap::ProgressStore::today().size() == 8);
            fs::remove_all(backups);
            fs::remove(file);
        }

        // Going back to a copy: it replaces everything, and the progress it replaces can be taken back
        {
            const auto backups = dir / "backups";
            const auto keys = [](int n) { std::unordered_set<std::string> k; for (int i = 0; i < n; ++i) k.insert("mg:" + std::to_string(i)); return k; };
            const auto named = [&](const char* stamp) {
                for (auto& c : lmap::ProgressStore::copies(file)) if (c.stamp == stamp) return c;
                return lmap::ProgressCopy{};
            };
            const auto stamps = [&] {
                std::string all;
                for (const auto& c : lmap::ProgressStore::copies(file)) all += c.stamp + (c.readable ? " " : "! ");
                return all;
            };
            CHECK(lmap::ProgressStore::copies(file).empty());  // no folder
            CHECK(lmap::ProgressStore::now().size() == 15 && lmap::ProgressStore::now()[8] == '-');
            lmap::ProgressStore mine;
            for (const auto& [day, n] : {std::pair{"20261220", 3}, std::pair{"20261221", 5}, std::pair{"20261222", 7}}) {
                mine.collected = keys(n);
                CHECK(mine.save(file) && lmap::ProgressStore::keepDatedCopy(file, day));
            }
            put(backups / "progress-20261219.json", "{\"collected\":[]}");
            put(backups / "progress-20261218.json", good.substr(0, 1000));
            put(backups / "mine.json", good);
            put(backups / "before-restore-20261223.json", good);
            put(backups / std::filesystem::path(L"\u6536\u96c6 \u0416.json"), good);  // a name no code page has whole
            CHECK(stamps() == "20261222 20261221 20261220 20261219! 20261218! ");
            mine.collected = keys(9);
            CHECK(mine.save(file));
            CHECK(!mine.restore(file, named("20261219"), "20261223-100000") && !mine.restore(file, named("20261218"), "20261223-100000"));
            CHECK(mine.collected == keys(9) && full.load(file, 0) == Load::Read && full.collected == keys(9));

            CHECK(mine.restore(file, named("20261220"), "20261223-100001") && mine.collected == keys(3));
            CHECK(full.load(file, 0) == Load::Read && full.collected == keys(3) && named("20261223-100001").collected == keys(9));
            CHECK(named("20261223-100001").beforeRestore() && !named("20261220").beforeRestore());
            // Copies tried in turn: they are there already, only the state of the start was put aside
            for (int i = 0; i < 6; ++i) CHECK(mine.restore(file, named(i % 2 ? "20261220" : "20261221"), "20261223-10001" + std::to_string(i)));
            CHECK(stamps() == "20261223-100001 20261222 20261221 20261220 20261219! 20261218! ");
            CHECK(mine.restore(file, named("20261223-100001"), "20261223-100020") && mine.collected == keys(9));
            // New states: the last three are kept, the days' copies and the player's files stay
            for (int i = 0; i < 4; ++i) {
                mine.collected = keys(20 + i);
                CHECK(mine.restore(file, named("20261222"), "20261224-10000" + std::to_string(i)));
            }
            CHECK(stamps() == "20261224-100003 20261224-100002 20261224-100001 20261222 20261221 20261220 20261219! 20261218! ");
            CHECK(fs::exists(backups / "mine.json") && fs::exists(backups / "before-restore-20261223.json"));
            CHECK(lmap::ProgressStore::keepDatedCopy(file, "20261225") && stamps().find("20261224-100003") == 9);

            // Not written: nothing changes, and no copy is left for nothing
            mine.collected = keys(30);
            CHECK(mine.save(file));
            const std::string all = stamps();
            SetFileAttributesW(file.c_str(), FILE_ATTRIBUTE_READONLY);
            CHECK(!mine.restore(file, named("20261220"), "20261226-100000") && mine.collected == keys(30) && stamps() == all);
            SetFileAttributesW(file.c_str(), FILE_ATTRIBUTE_NORMAL);
            CHECK(full.load(file, 0) == Load::Read && full.collected == keys(30));
            // A progress never read (held by another program) is not replaced
            HANDLE h = CreateFileW(file.c_str(), GENERIC_READ, 0, nullptr, OPEN_EXISTING, 0, nullptr);
            CHECK(full.load(file, 0) == Load::Locked);
            CloseHandle(h);
            CHECK(!full.restore(file, named("20261220"), "20261226-100001") && get(file).find("mg:29") != std::string::npos);
            fs::remove_all(backups);
            fs::remove(file);
            fs::remove(bak);
        }

        // Settings held at the start: neither read nor replaced with the defaults
        {
            const auto ini = dir / "test.ini";
            lmap::Config mine;
            mine.load(ini);
            mine.syncDelayMs = 77;
            mine.setupDone = true;
            CHECK(mine.save(ini));
            const std::string kept = get(ini);
            HANDLE h = CreateFileW(ini.c_str(), GENERIC_READ, 0, nullptr, OPEN_EXISTING, 0, nullptr);
            lmap::Config held2;
            CHECK(!held2.load(ini) && held2.unread);
            CloseHandle(h);
            CHECK(!held2.save(ini) && get(ini) == kept);
            lmap::Config free2;
            CHECK(free2.load(ini) && free2.syncDelayMs == 77 && free2.setupDone);
        }

        // Held by another program: not read, so not written over; taken in once it is free
        put(file, good);
        HANDLE held = CreateFileW(file.c_str(), GENERIC_READ, 0, nullptr, OPEN_EXISTING, 0, nullptr);
        CHECK(held != INVALID_HANDLE_VALUE);
        CHECK(again.load(file, 0) == Load::Locked && again.collected.empty());
        again.collected.insert("mg:8");
        CHECK(!again.save(file) && !again.takeMerged());
        CloseHandle(held);
        CHECK(get(file) == good);
        CHECK(again.save(file) && again.takeMerged() && !again.takeMerged() && again.collected.size() == 302);
        CHECK(full.load(file, 0) == Load::Read && full.collected == again.collected);

        // Protected file: the failure is told, the file stays, nothing is left beside it
        SetFileAttributesW(file.c_str(), FILE_ATTRIBUTE_READONLY);
        full.collected.insert("mg:9");
        const std::string before = get(file);
        CHECK(!full.save(file) && get(file) == before && !fs::exists(tmp));
        SetFileAttributesW(file.c_str(), FILE_ATTRIBUTE_NORMAL);
        CHECK(full.save(file));

        // The same through the map's data, with the message for the player
        {
            lmap::MapDataStore store;
            store.progressPath = file;
            SetFileAttributesW(file.c_str(), FILE_ATTRIBUTE_READONLY);
            using Notice = lmap::MapDataStore::ProgressNotice;
            CHECK(!store.saveProgress() && store.progressNotice == Notice::None);
            store.retryProgressSave();
            store.retryProgressSave();
            CHECK(store.progressNotice == Notice::NotSaved);
            SetFileAttributesW(file.c_str(), FILE_ATTRIBUTE_NORMAL);
            store.progress.load(file, 0);
            store.retryProgressSave();
            store.progressNotice = Notice::None;
            for (int i = 0; i < 4; ++i) store.retryProgressSave();
            CHECK(store.progressNotice == Notice::None);
            // A file gone and taken back from its copy is not told as a damaged one
            CHECK(std::string(lmap::MapDataStore::progressNoticeKey(Notice::Restored)) == "progress_file.restored");
            CHECK(std::string(lmap::MapDataStore::progressNoticeKey(Notice::Recovered)) == "progress_file.recovered");
            CHECK(lmap::MapDataStore::progressNoticeKey(Notice::None) == nullptr);
        }
        fs::remove_all(dir);
        std::printf("[PASS] Progress file: damaged, cut, held or protected, nothing lost\n");
    }

    {
        // One copy at a time; another save is noticed, play is not
        lmap::SingleInstance first, second;
        CHECK(first.claim() && first.claim() && !second.claim() && !first.stopAsked());
        lmap::SingleInstance::askOtherToStop();
        CHECK(first.stopAsked() && !second.claim());
        first.release();
        CHECK(second.claim() && !second.stopAsked());
        second.release();

        using Sign = lmap::SaveWatch::Sign;
        lmap::SaveWatch w;
        CHECK(w.player(false) == Sign::None && w.player(true) == Sign::None && w.player(true) == Sign::None);
        CHECK(w.player(false) == Sign::Gap && w.player(false) == Sign::None && w.player(true) == Sign::None);
        CHECK(w.completion(-1.0f) == Sign::None && w.completion(40.7f) == Sign::None && w.completion(40.7f) == Sign::None);
        CHECK(w.completion(41.2f) == Sign::None && w.completion(-1.0f) == Sign::None && w.completion(41.2f) == Sign::None);
        CHECK(w.completion(12.0f) == Sign::Progress && w.completion(12.1f) == Sign::None && w.completion(41.2f) == Sign::Progress);
        lmap::PassFinds finds;
        for (uint32_t i = 0; i < lmap::PassFinds::kMostAtOnce; ++i) finds.add({i, 0, 0, {}});
        CHECK(!finds.tooMany());
        finds.add({9, 0, 0, {}});
        CHECK(finds.tooMany() && finds.take().size() == 5 && finds.take().empty() && !finds.tooMany());
        std::printf("[PASS] One copy of the mod at a time; another save noticed\n");
    }

    // 5. Headless Direct2D + WIC IconAtlas + Native Overlay + 3-Tab Control Menu render test
    Microsoft::WRL::ComPtr<ID3D11Device> d3dDev;
    Microsoft::WRL::ComPtr<ID3D11DeviceContext> d3dCtx;
    D3D_FEATURE_LEVEL fl{};
    CHECK(SUCCEEDED(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_WARP, nullptr,
                                      D3D11_CREATE_DEVICE_BGRA_SUPPORT, nullptr, 0,
                                      D3D11_SDK_VERSION, &d3dDev, &fl, &d3dCtx)));
    Microsoft::WRL::ComPtr<IDXGIDevice> dxgiDev;
    CHECK(SUCCEEDED(d3dDev.As(&dxgiDev)));
    Microsoft::WRL::ComPtr<ID2D1Factory1> d2dFactory;
    D2D1_FACTORY_OPTIONS opts{};
    CHECK(SUCCEEDED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, __uuidof(ID2D1Factory1),
                                      &opts, reinterpret_cast<void**>(d2dFactory.GetAddressOf()))));
    Microsoft::WRL::ComPtr<ID2D1Device> d2dDev;
    CHECK(SUCCEEDED(d2dFactory->CreateDevice(dxgiDev.Get(), &d2dDev)));
    Microsoft::WRL::ComPtr<ID2D1DeviceContext> d2dCtx;
    CHECK(SUCCEEDED(d2dDev->CreateDeviceContext(D2D1_DEVICE_CONTEXT_OPTIONS_NONE, &d2dCtx)));

    D2D1_BITMAP_PROPERTIES1 bp = D2D1::BitmapProperties1(
        D2D1_BITMAP_OPTIONS_TARGET,
        D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED),
        96.0f, 96.0f);
    Microsoft::WRL::ComPtr<ID2D1Bitmap1> rt;
    CHECK(SUCCEEDED(d2dCtx->CreateBitmap(D2D1::SizeU(1920, 1080), nullptr, 0, bp, &rt)));
    d2dCtx->SetTarget(rt.Get());

    lmap::IconAtlasManager icons;
    CHECK(icons.init(assetsDir, d2dCtx.Get()));
    CHECK(icons.gamerskyAtlas() != nullptr && icons.mapgenieAtlas() != nullptr);
    std::printf("[PASS] WIC decoded Gamersky & MapGenie icon atlases\n");

    lmap::UiRenderer ui;
    CHECK(ui.init(d2dFactory.Get(), d2dCtx.Get()));

    lmap::PlayerTelemetry tel{};
    tel.valid = true;
    tel.wx = 1000.0;
    tel.wy = 500.0;
    tel.wz = 12.0;

    // Test passive native-map pin projection & hover card
    st.menuOpen = false;
    st.hoveredMarker = {lmap::MapSource::Gamersky, 0};
    ui.render(d2dCtx.Get(), st, icons, tel, 1920.0f, 1080.0f);
    CHECK(!st.visiblePins.empty());
    std::printf("[PASS] Native map projection rendered %zu visible markers in viewport\n", st.visiblePins.size());
    {
        // The controller menu drawn while playing, each theme, each language (LEONIDA_SHOTS to look at them)
        const bool savedMap = st.nativeMap.active;
        const int savedStyle = st.cfg.iconStyle;
        const lmap::Translations savedTexts = st.texts;
        st.nativeMap.active = false;
        st.padMenuOpen = true;
        const auto savedBoard = st.board;
        {  // figures of a game under way
            lmap::GameStats g;
            g.set(lmap::StatId::WheelieLongest, 295.7);
            g.set(lmap::StatId::Driven, 814000);
            g.set(lmap::StatId::Earned, 1493458);
            g.set(lmap::StatId::StarsLost, 244);
            st.board.gameStats(g, 0);
            lmap::BadgeInput in;
            in.found = 774;
            st.board.award(in, 20270101);
            g.set(lmap::StatId::Driven, 837000);
            g.set(lmap::StatId::Earned, 1505858);
            g.set(lmap::StatId::StarsLost, 247);
            st.board.gameStats(g, 0);
        }
        for (int style = 0; style < lmap::Config::kIconStyles; ++style) {
            st.cfg.iconStyle = style;
            for (const std::string lang : {"fr", "en", "de", "ru", "zh", "es", "pt-BR", "it", "pl", "ar"}) {
                st.texts.load(assetsDir / "data" / "lang", lang);
                st.padMenuRow = style % lmap::kPadRows;
                st.padCat = style % 2 ? -1 : 0;
                st.padCatSource = st.cfg.source == lmap::MapSource::Gamersky ? lmap::MapSource::Gamersky : lmap::MapSource::MapGenie;
                ui.render(d2dCtx.Get(), st, icons, tel, 1920.0f, 1080.0f);
                saveShot(d2dCtx.Get(), rt.Get(), "manette-" + std::to_string(style) + "-" + lang);
            }
        }
        st.texts = savedTexts;
        for (const float viewH : {720.0f, 600.0f}) {  // low screens: the lines keep their place
            ui.render(d2dCtx.Get(), st, icons, tel, viewH * 16.0f / 9.0f, viewH);
            saveShot(d2dCtx.Get(), rt.Get(), "manette-" + std::to_string(static_cast<int>(viewH)));
        }
        st.board = savedBoard;
        st.padMenuOpen = false;
        st.padCat = -1;
        st.cfg.iconStyle = savedStyle;
        st.nativeMap.active = savedMap;
    }
    std::printf("[PASS] Controller menu drawn in every theme and language\n");

    // Pin sprites (point 2 of issue #3): tier maths, baked alphas, and a
    // pixel comparison of the sprite against the direct drawing.
    {
        CHECK(lmap::pinSpriteTier(7.5f) == 15);
        CHECK(lmap::pinSpriteTier(7.74f) == 15);
        CHECK(lmap::pinSpriteTier(7.76f) == 16);
        CHECK(lmap::pinSpriteTierRadius(20) == 10.0f);
        CHECK(lmap::pinSpriteHalf(13.5f) > 13.5f + 1.6f);
        CHECK(lmap::pinSpriteHalf(7.5f) > 7.5f * 0.72f + 4.4f);
        const auto bakedColl = lmap::pinSpriteBakedAlphas(true, true);
        CHECK(bakedColl.icon == 0.40f && bakedColl.badge == 0.96f);
        const auto bakedPlain = lmap::pinSpriteBakedAlphas(false, false);
        CHECK(bakedPlain.bg == 0.88f && bakedPlain.ring == 1.0f);

        const lmap::Category* spriteCat = nullptr;
        for (const auto& c : st.data.mapgenie.categories) {
            if (c.iconRect.valid()) { spriteCat = &c; break; }
        }
        CHECK(spriteCat != nullptr);

        lmap::PinSprites sprites;
        CHECK(!sprites.draw(d2dCtx.Get(), icons.mapgenieAtlas(), spriteCat, 80.0f, 80.0f, 10.0f, false, 1.0f));
        CHECK(sprites.init(d2dCtx.Get()));

        auto makeTarget = [&]() {
            Microsoft::WRL::ComPtr<ID2D1Bitmap1> bmp;
            d2dCtx->CreateBitmap(D2D1::SizeU(160, 160), nullptr, 0, bp, &bmp);
            return bmp;
        };
        auto readPixels = [&](ID2D1Bitmap1* from) {
            std::vector<uint8_t> px;
            Microsoft::WRL::ComPtr<ID2D1Bitmap1> copy;
            const auto props = D2D1::BitmapProperties1(
                D2D1_BITMAP_OPTIONS_CPU_READ | D2D1_BITMAP_OPTIONS_CANNOT_DRAW, from->GetPixelFormat());
            if (FAILED(d2dCtx->CreateBitmap(from->GetPixelSize(), nullptr, 0, props, &copy)) ||
                FAILED(copy->CopyFromBitmap(nullptr, from, nullptr))) return px;
            D2D1_MAPPED_RECT map{};
            if (FAILED(copy->Map(D2D1_MAP_OPTIONS_READ, &map))) return px;
            const UINT w = from->GetPixelSize().width, h = from->GetPixelSize().height;
            for (UINT yy = 0; yy < h; ++yy) {
                const uint8_t* row = map.bits + yy * map.pitch;
                px.insert(px.end(), row, row + w * 4);
            }
            copy->Unmap();
            return px;
        };

        // Draw one missing cell, one live native pin and one pin underneath
        // the compact strip. Check actual output, not just the atlas index.
        {
            auto view = std::make_unique<lmap::OverlayAppState>();
            auto& settings = view->cfg;
            settings.showTracker = settings.showMapBanner = settings.showDistricts = settings.hideCollected = false;
            settings.overlayEnabled = true;
            settings.overlayOpacity = 1.f;
            settings.offsetWx = settings.offsetWy = 0;
            settings.nativeMapPins = true;
            settings.overlayOverflow = false;
            view->liveWorld = view->drawMissingPins = view->nativeMap.active = true;
            auto& m = view->nativeMap.fullComposite;
            m.c[0][0] = m.c[1][1] = m.c[3][3] = 1.f;
            auto& ds = view->data.mapgenie;
            settings.source = ds.source = lmap::MapSource::MapGenie;
            ds.loaded = true;
            for (const auto& c : st.data.mapgenie.categories) {
                if (c.ownRect.valid() && c.iconRect.valid()) { ds.categories.push_back(c); break; }
            }
            CHECK(!ds.categories.empty());
            ds.categories.front().enabled = true;
            // Separate the samples by more than a full icon width.
            constexpr int pinX[] = {50, 100, 140};
            for (const double x : pinX) {
                auto& pin = ds.markers.emplace_back();
                pin.wx = x;
                pin.wy = 120.;
                pin.catIndex = 0;
                pin.progressKey = std::to_string(x);
            }
            ds.buildWorldGrid();
            view->setGamePins({{std::hash<std::string>{}(ds.markers[1].progressKey), pinX[1], 120.f}});
            view->mapMask = lmap::PauseMapMask::layout(1920, 1080, false, kCompactMenu);
            auto target = makeTarget();
            d2dCtx->SetTarget(target.Get());
            std::vector<std::vector<uint8_t>> samples;
            const auto paint = [&]() {
                ui.render(d2dCtx.Get(), *view, icons, tel, 1920.f, 1080.f);
                ui.render(d2dCtx.Get(), *view, icons, tel, 1920.f, 1080.f);
                const auto px = readPixels(target.Get());
                if (px.size() != 160*160*4) return -1;
                int left = 0, middle = 0, right = 0;
                for (int y = 110; y < 131; ++y) for (int i = -10; i <= 10; ++i) {
                    left += px[(y*160 + pinX[0]+i)*4+3];
                    middle += px[(y*160 + pinX[1]+i)*4+3];
                    right += px[(y*160 + pinX[2]+i)*4+3];
                }
                if (left || middle || !right) return -1;
                samples.push_back(px);
                return right;
            };
            for (int a = 0; a < 6; ++a) {
                settings.iconSet = a < 4 ? 0 : a-3;
                settings.iconStyle = a < 4 ? a : 0;
                CHECK(paint() > 0);
                for (int b = 0; b < a; ++b) CHECK(samples[a] != samples[b]);
            }
            settings.iconStyle = settings.iconSet = 0;
            const auto plain = paint();
            CHECK(samples[0] == samples.back());
            // Measure the actual vertical centre when a sheet has no native
            // resting image and the clipped renderer owns the full fade.
            for (int a = 0; a < 6; ++a) {
                settings.iconSet = a < 4 ? 0 : a-3;
                settings.iconStyle = a < 4 ? a : 0;
                double centre = 0;
                int previous = 0;
                for (float alpha : {1.f, .71f, .41f, .12f}) {
                    view->pinFade = alpha;
                    const int total = paint();
                    CHECK(total > 0 && (!previous || total < previous));
                    int moment = 0;
                    for (int y = 110; y < 131; ++y) for (int x = pinX[2] - 10; x <= pinX[2] + 10; ++x)
                        moment += y * samples.back()[(y*160 + x)*4+3];
                    const double cy = double(moment) / total;
                    if (!previous) centre = cy;
                    CHECK(std::abs(cy - centre) < .25);
                    previous = total;
                }
            }
            settings.iconStyle = settings.iconSet = 0;
            view->pinFade = 1.f;
            std::puts("[PASS] All six masked uncollected icons fade within a quarter pixel of their original vertical centre");
            ds.markers.back().collectedCached = true;
            const auto done = paint();
            view->pinFade = .12f;
            const auto faded = paint();
            CHECK(plain > done && done > faded && faded > 0);
            // Same category at all three positions. One native, one deliberately
            // over capacity and one unpublished. Only the extra may get pixels.
            view->pinFade = 1.f;
            view->drawMissingPins = false;
            view->mapMask = {};
            const auto pinIdAt = [&](size_t i) { return std::hash<std::string>{}(ds.markers[i].progressKey); };
            const auto renderExtras = [&] {
                if (view->nativeOnly()) ui.updateLiveHits(*view, 1920, 1080, true);
                ui.render(d2dCtx.Get(), *view, icons, tel, 1920.f, 1080.f);
                const auto px = readPixels(target.Get());
                if (px.size() != 160*160*4) return -1;
                int drawn = 0;
                for (int i = 0; i < 3; ++i)
                    for (int x = pinX[i] - 10; x <= pinX[i] + 10; ++x)
                        for (int y = 80; y < 145; ++y)
                            if (px[(y*160 + x)*4+3]) drawn |= 1 << i;
                return drawn;
            };
            view->overflowPinIds = {pinIdAt(2)};
            CHECK(!settings.overlayOverflow && renderExtras() == 0 && view->visiblePins.size() == 1);
            settings.overlayOverflow = true;
            CHECK(renderExtras() == 4 && view->visiblePins.size() == 2);
            for (const auto& hit : view->visiblePins) CHECK(std::abs(hit.sy - (120.f - 1080.f * .017f)) < .01f);
            view->overflowPinIds = {pinIdAt(0), pinIdAt(1)}; // the game still owns the second during a handoff
            CHECK(renderExtras() == 1 && view->visiblePins.size() == 2);
            view->setGamePins({{pinIdAt(2), pinX[2], 120.f}});
            CHECK(renderExtras() == 3 && view->visiblePins.size() == 3);
            view->overflowPinIds.clear();
            CHECK(view->nativeOnly() && renderExtras() == 0 && view->visiblePins.size() == 1);
            {
                // Before the first draw the hover reads the markers themselves: those the game does not show stay out
                const auto drawn = view->visiblePins;
                const float pinY = 120.f - view->pausePinLift();
                lmap::InputController early;
                view->visiblePins.clear();
                early.onMouseMove(*view, float(pinX[0]), pinY);
                CHECK(!view->hoveredMarker.valid());
                early.onMouseMove(*view, float(pinX[2]), pinY);
                CHECK(view->hoveredMarker == lmap::MarkerRef(ds.source, 2));
                view->hoveredMarker = {};
                view->visiblePins = drawn;
            }

            // A nearby Game blip already supplies the icon. Overlay adds only the ring.
            ds.markers.back().collectedCached = false;
            view->pinnedMarker = {ds.source, 2};
            CHECK(renderExtras() == 0);  // native pause map
            settings.nativeMapPins = false;
            CHECK(renderExtras() == 7 && view->visiblePins.size() == 3);
            const auto beacon = readPixels(target.Get());
            CHECK(beacon.size() == 160*160*4);
            const auto atY = [&](int y) { return (y*160 + pinX[2])*4+3; };
            CHECK(!beacon[atY(120)] && !beacon[atY(102)]);  // no second icon at either centre
            CHECK(beacon[atY(74)]);  // ring around the raised game icon
            view->animTime = 0.31;
            CHECK(renderExtras() == 7);
            const auto peak = readPixels(target.Get());
            CHECK(peak.size() == beacon.size());
            CHECK(!peak[atY(74)] && peak[atY(70)] && !peak[atY(120)]);
            view->animTime = 0;
            view->pinnedMarker = {};
            CHECK(renderExtras() == 3);
            // Once the game releases the blip, the overlay supplies the icon and the ring.
            view->setGamePins({});
            view->pinnedMarker = {ds.source, 2};
            CHECK(renderExtras() == 7);
            const auto own = readPixels(target.Get());
            CHECK(own.size() == beacon.size() && own[atY(120)] && own[atY(92)] && !own[atY(74)]);
            view->pinnedMarker = {};
            CHECK(renderExtras() == 7 && view->visiblePins.size() == 3);
            std::puts("[PASS] Pinned marker has one icon and a pulsing ring as Game blips appear and retire");
            for (const auto& hit : view->visiblePins) CHECK(std::abs(hit.sy - 120.f) < .01f);
            std::puts("[PASS] Overflow Hide and Overlay pixels, per-ID ownership, no unpublished hits or double draws");
            // The game lifts icons by 1.7% of the view height. Put the entire
            // icon within the left panel, clear of the gap below the header.
            settings.offsetWy = 24.;
            view->mapMaskChanged = false;
            view->updatePauseMask(1920, 1080, false, kCompactMenu);
            CHECK(view->mapMaskChanged && view->mapMask.contains(pinX[0], 120) && !view->mapMask.contains(pinX[1], 120));
            CHECK(view->mapMask.contains(960, 50) && view->mapMask.contains(1800, 130) && view->mapMask.contains(1800, 920));
            // Opening and closing a category updates pixels and hits at a fixed camera.
            view->updatePauseMask(1920, 1080, true);
            CHECK(view->mapMask.contains(pinX[2], 120) && !view->mapMask.contains(960, 50));
            CHECK(renderExtras() == 0 && view->visiblePins.empty());
            view->updatePauseMask(1920, 1080, false, kCompactMenu);
            CHECK(view->mapMask.contains(960, 50));
            CHECK(renderExtras() == 6 && view->visiblePins.size() == 2);
            // Hover and checklist independently cover the right and middle pins.
            const lmap::MapPanelRect hover{120.f / 1920, 110.f / 1080, 1, 1};
            const lmap::MapPanelRect mission{90.f / 1920, 110.f / 1080, 115.f / 1920, 1};
            view->updatePauseMask(1920, 1080, false, {hover, {}, {}, kCategoryColumn});
            CHECK(renderExtras() == 2 && view->visiblePins.size() == 1);
            view->updatePauseMask(1920, 1080, false, {hover, mission, {}, kCategoryColumn});
            CHECK(renderExtras() == 0 && view->visiblePins.empty());
            view->updatePauseMask(1920, 1080, false, {{}, mission, {}, kCategoryColumn});
            CHECK(renderExtras() == 4 && view->visiblePins.size() == 1);
            // The optional button below a stationary card has its own clip and hit area.
            const lmap::MapPanelRect cardAbove{120.f / 1920, 94.f / 1080, 1, 100.f / 1080};
            view->updatePauseMask(1920, 1080, false, {cardAbove, mission, hover, kCategoryColumn});
            CHECK(renderExtras() == 0 && view->visiblePins.empty());
            view->updatePauseMask(1920, 1080, false, {cardAbove, mission, {}, kCategoryColumn});
            CHECK(renderExtras() == 4 && view->visiblePins.size() == 1);
            view->updatePauseMask(1920, 1080, false, kCompactMenu);
            CHECK(renderExtras() == 6 && view->visiblePins.size() == 2);
            settings.nativeMapPins = true;
            view->setGamePins({{pinIdAt(1), pinX[1], 120.f}});
            view->overflowPinIds = {pinIdAt(0), pinIdAt(2)};
            CHECK(renderExtras() == 4 && view->visiblePins.size() == 2);
            view->updatePauseMask(1920, 1080, false, {{120.f / 1920, 95.f / 1080, 1, 1}, {}, {}, kCategoryColumn});
            CHECK(renderExtras() == 0 && view->visiblePins.size() == 1);
            view->updatePauseMask(1920, 1080, true);
            CHECK(renderExtras() == 0 && view->visiblePins.empty());
            std::puts("[PASS] Pause menu panels clip Overlay and overflow pixels and hits");
            d2dCtx->SetTarget(rt.Get());
            std::puts("[PASS] Six distinct rendered icons, switch back, collected fade, menu clipping and native deduplication");
        }

        // Full-map occlusion. Sample a real WARP render target across panel edges,
        // including a pin centred just outside the rail with part of it underneath.
        {
            using Mask = lmap::PauseMapMask;
            const auto full = Mask::layout(3840.f, 2160.f, false, kCompactMenu);
            CHECK(full.contains(1279.f, 156.f) && full.contains(1905.f, 114.f));
            CHECK(full.contains(102.f, 744.f) && full.contains(123.f, 1005.f));
            CHECK(!full.contains(290.f, 738.f) && !full.contains(703.f, 228.f));
            const auto ultra = Mask::layout(2000.f, 835.f);
            CHECK(ultra.contains(37.f, 40.f) && ultra.contains(1690.f, 60.f) && !ultra.contains(1800.f, 60.f));
            CHECK(ultra.contains(1901.f, 111.f) && ultra.contains(1748.f, 764.f));
            CHECK(!ultra.contains(1900.f, 230.f));
            CHECK(Mask::layout(3840.f / 1.75f, 2160.f / 1.75f, false, kCompactMenu).contains(143.f / 1.75f, 594.f / 1.75f));
            CHECK(!full.contains(37, 220) && full.contains(38, 220) && !full.contains(38, 219));
            CHECK(full.contains(186, 1244) && !full.contains(187, 1244) && !full.contains(186, 1245));
            const auto expanded = Mask::layout(3840.f, 2160.f, true);
            CHECK(expanded.contains(0, 0) && expanded.contains(1087, 2159) && !expanded.contains(1088, 780));
            CHECK(!expanded.contains(1905, 114) && expanded.contains(3600, 260) && expanded.contains(3600, 1840));
            CHECK(!full.contains(2062, 1080) && !expanded.contains(2062, 1080));
            CHECK(!Mask::layout(0, 0, true).contains(30, 30));
            const auto mask = Mask::layout(1920.f, 1080.f, false, kCompactMenu);
            CHECK(!mask.contains(380, 780));
            auto cut = makeTarget();
            CHECK(cut != nullptr);
            d2dCtx->SetTarget(cut.Get());
            for (float backdrop : {0.0f, 1.0f / 255.0f}) {
                d2dCtx->BeginDraw();
                d2dCtx->Clear(D2D1::ColorF(1, 0, 0, 1));
                mask.clearPanels(d2dCtx.Get(), backdrop);
                CHECK(SUCCEEDED(d2dCtx->EndDraw()));
                const auto px = readPixels(cut.Get());
                CHECK(px.size() == 160 * 160 * 4);
                const auto alpha = [&](int x, int y) { return px[4 * (160 * y + x) + 3]; };
                const int cleared = backdrop == 0 ? 0 : 1;
                CHECK(alpha(125, 92) == cleared && alpha(125, 93) == 255);
                CHECK(alpha(18, 120) == 255 && alpha(19, 120) == cleared && alpha(45, 99) == 255);
                CHECK(alpha(92, 120) == cleared && alpha(94, 120) == 255);
                d2dCtx->BeginDraw();
                d2dCtx->Clear(D2D1::ColorF(1, 0, 0, 1));
                Mask::layout(192.f, 108.f, true).clearPanels(d2dCtx.Get(), backdrop);
                CHECK(SUCCEEDED(d2dCtx->EndDraw()));
                const auto open = readPixels(cut.Get());
                CHECK(open.size() == px.size());
                CHECK(open[4 * (160 * 2 + 53) + 3] == cleared && open[4 * (160 * 2 + 55) + 3] == 255);
                CHECK(open[4 * (160 * 107) + 3] == cleared && open[4 * (160 * 2 + 125) + 3] == 255);
            }
            // Read the lower edge of a 32:9 menu on the same small target.
            // Only the backdrop height changes as the tenth category appears.
            const auto renderColumn = [&](float bottom) {
                lmap::MapPanels panels{};
                panels.categoryColumn = {38.f / 7680, 220.f / 2160, 186.f / 7680, bottom / 2160};
                const auto clip = Mask::layout(768.f, 216.f, false, panels);
                d2dCtx->BeginDraw();
                d2dCtx->Clear(D2D1::ColorF(1, 0, 0, 1));
                clip.clearPanels(d2dCtx.Get(), 0);
                if (FAILED(d2dCtx->EndDraw())) return false;
                const auto pixels = readPixels(cut.Get());
                if (pixels.size() != 160 * 160 * 4) return false;
                for (int y : {120, 130, 137}) {
                    for (int x : {10, 20}) {
                        const bool covered = x == 10 && y < bottom / 10;
                        if (clip.contains(float(x), float(y)) != covered ||
                            pixels[4 * (160 * y + x) + 3] != (covered ? 0 : 255)) return false;
                    }
                }
                return true;
            };
            CHECK(renderColumn(1244.f) && renderColumn(1356.f) && renderColumn(1244.f));
            std::puts("[PASS] Adding and removing a tenth category clips pixels and hits at the same edge");
            d2dCtx->SetTarget(rt.Get());
            std::printf("[PASS] Pause map: header, filter panels, cash, hints, DPI, ultrawide and pixel clipping\n");
        }

        // Direct drawing of a collected pin (alpha 1: body at 0.40, badge at 0.96)
        Microsoft::WRL::ComPtr<ID2D1SolidColorBrush> brush;
        CHECK(SUCCEEDED(d2dCtx->CreateSolidColorBrush(D2D1::ColorF(1, 1, 1, 1), &brush)));
        auto directBmp = makeTarget();
        CHECK(directBmp != nullptr);
        d2dCtx->SetTarget(directBmp.Get());
        d2dCtx->BeginDraw();
        d2dCtx->Clear(D2D1::ColorF(0, 0, 0, 0));
        lmap::PinSprites::drawBody(d2dCtx.Get(), brush.Get(), icons.mapgenieAtlas(), spriteCat,
                                   80.0f, 80.0f, 10.0f, 0.84f * 0.40f, 0.90f * 0.40f, 0.40f);
        lmap::PinSprites::drawBadge(d2dCtx.Get(), brush.Get(), 80.0f, 80.0f, 10.0f, 0.96f);
        CHECK(SUCCEEDED(d2dCtx->EndDraw()));

        // Same pin through the sprite: queued first, drawn after buildPending
        auto spriteBmp = makeTarget();
        CHECK(spriteBmp != nullptr);
        d2dCtx->SetTarget(spriteBmp.Get());
        d2dCtx->BeginDraw();
        d2dCtx->Clear(D2D1::ColorF(0, 0, 0, 0));
        CHECK(!sprites.draw(d2dCtx.Get(), icons.mapgenieAtlas(), spriteCat, 80.0f, 80.0f, 10.0f, true, 1.0f));
        CHECK(SUCCEEDED(d2dCtx->EndDraw()));
        sprites.buildPending();
        CHECK(sprites.cachedCount() == 1);
        d2dCtx->BeginDraw();
        d2dCtx->Clear(D2D1::ColorF(0, 0, 0, 0));
        CHECK(sprites.draw(d2dCtx.Get(), icons.mapgenieAtlas(), spriteCat, 80.0f, 80.0f, 10.0f, true, 1.0f));
        CHECK(SUCCEEDED(d2dCtx->EndDraw()));

        const std::vector<uint8_t> directPx = readPixels(directBmp.Get());
        const std::vector<uint8_t> spritePx = readPixels(spriteBmp.Get());
        CHECK(!directPx.empty() && directPx.size() == spritePx.size());
        double diffSum = 0.0;
        std::size_t bigDiff = 0;
        for (std::size_t i = 0; i < directPx.size(); ++i) {
            const int d = std::abs(static_cast<int>(directPx[i]) - static_cast<int>(spritePx[i]));
            diffSum += d;
            if (d > 32) ++bigDiff;
        }
        const double meanDiff = diffSum / static_cast<double>(directPx.size());
        CHECK(meanDiff <= 4.0);
        CHECK(bigDiff * 50 < directPx.size());  // under 2% of channels far apart (antialiasing)

        // The collected badge is green in the sprite, inside the badge disc
        const std::size_t badgeIdx = (75 * 160 + 89) * 4;  // BGRA at (89, 75)
        CHECK(spritePx[badgeIdx + 1] > 120 && spritePx[badgeIdx + 1] > spritePx[badgeIdx + 2]);

        // Another size: the last sprite stands in at once, the right one comes next; then nothing waits
        auto drawAt = [&](float radius) {
            sprites.beginFrame();
            d2dCtx->BeginDraw();
            const bool drawn = sprites.draw(d2dCtx.Get(), icons.mapgenieAtlas(), spriteCat, 80.0f, 80.0f, radius, true, 1.0f);
            d2dCtx->EndDraw();
            return drawn;
        };
        CHECK(drawAt(10.0f) && !sprites.waiting());
        CHECK(drawAt(20.0f) && sprites.waiting() && sprites.cachedCount() == 0);  // the far size was dropped
        sprites.buildPending();
        CHECK(sprites.cachedCount() == 1 && drawAt(20.0f) && !sprites.waiting());

        // Many at once: a few per frame, all of them in the end
        {
            lmap::PinSprites many;
            CHECK(many.init(d2dCtx.Get()));
            const auto& cats = st.data.mapgenie.categories;
            auto drawAll = [&](float radius) {
                int direct = 0;
                many.beginFrame();
                d2dCtx->BeginDraw();
                for (const auto& c : cats) direct += many.draw(d2dCtx.Get(), icons.mapgenieAtlas(), &c, 80.0f, 80.0f, radius, false, 1.0f) ? 0 : 1;
                d2dCtx->EndDraw();
                many.buildPending();
                return direct;
            };
            CHECK(drawAll(10.0f) == static_cast<int>(cats.size()) && many.waiting() && many.cachedCount() >= 6);
            int frames = 1;
            while (many.waiting() && frames < 200) { drawAll(10.0f); ++frames; }
            CHECK(!many.waiting() && many.cachedCount() == cats.size());
            CHECK(drawAll(12.0f) == 0 && many.waiting());  // a zoom step: never the slow drawing again
            for (int i = 0; i < 5; ++i) CHECK(drawAll(12.0f + static_cast<float>(i)) == 0);  // quicker than they are made
            for (frames = 0; many.waiting() && frames < 200; ++frames) drawAll(16.0f);
            CHECK(!many.waiting() && many.cachedCount() == cats.size());
            many.shutdown();
            CHECK(!many.waiting() && many.cachedCount() == 0);
        }

        // The mod's own icons (data/arcade_icons.txt, icons/arcade_atlas.png)
        {
            auto& mg = st.data.mapgenie;
            auto catOf = [&](int id) { return &mg.categories[mg.catIdToIndex.at(id)]; };
            lmap::Category* books = catOf(29120);
            lmap::Category* trains = catOf(29038);
            const lmap::IconRect trainRect = trains->ownRect;
            trains->ownRect = {};  // as a category added by its source, not drawn yet
            CHECK(icons.ownAtlas() != nullptr);
            CHECK(books->ownRect.valid() && !trains->ownRect.valid());
            CHECK(icons.art(lmap::MapSource::MapGenie, books).own &&
                  icons.art(lmap::MapSource::MapGenie, books).atlas == icons.ownAtlas());
            CHECK(!icons.art(lmap::MapSource::MapGenie, trains).own &&
                  icons.art(lmap::MapSource::MapGenie, trains).atlas == icons.mapgenieAtlas());
            CHECK(icons.art(lmap::MapSource::Gamersky, nullptr).atlas == icons.gamerskyAtlas());
            trains->ownRect = trainRect;
            int served = 0;
            const auto atlasSize = icons.ownAtlas()->GetPixelSize();
            for (const auto* ds : {&st.data.gamersky, &st.data.mapgenie}) {
                for (const auto& c : ds->categories) {
                    if (!c.ownRect.valid()) continue;
                    ++served;
                    CHECK(static_cast<UINT>(c.ownRect.x + c.ownRect.w) <= atlasSize.width &&
                          static_cast<UINT>(c.ownRect.y + c.ownRect.h) <= atlasSize.height);
                }
            }
            CHECK(served == static_cast<int>(st.data.gamersky.categories.size() + st.data.mapgenie.categories.size()));  // every one

            // A place outside the picture, a damaged table, no table or no picture: the source's icon
            const lmap::IconRect good = books->ownRect;
            books->ownRect = {static_cast<int>(atlasSize.width) - 10, 0, 160, 160};
            CHECK(!icons.art(lmap::MapSource::MapGenie, books).own);
            books->ownRect = {2147483000, 0, 2147483000, 160};
            CHECK(!icons.art(lmap::MapSource::MapGenie, books).own);
            books->ownRect = good;
            const auto table = std::filesystem::temp_directory_path() / "leonida_own_icons.txt";
            {
                std::ofstream f(table, std::ios::trunc);
                f << "# note\n\nmg 29120 1 2 3 4\r\nmg 29120 1 2\nmg abc 1 2 3 4\nxx 29120 5 5 5 5\nmg 1 1 2 3 4\n"
                     "mg 29120 -8 0 9 9\nmg 29120 0 0 0 9\n\xff\xfe\n";
            }
            CHECK(st.data.loadOwnIcons(table) == 1 && books->ownRect.x == 1 && books->ownRect.h == 4);
            std::filesystem::remove(table);
            CHECK(st.data.loadOwnIcons(table) == 0);
            CHECK(st.data.loadOwnIcons(assetsDir / "data" / "arcade_icons.txt") == served && books->ownRect.x == good.x);
            lmap::IconAtlasManager none;
            CHECK(!none.init(std::filesystem::temp_directory_path() / "leonida_no_such_folder", d2dCtx.Get()));
            CHECK(!none.art(lmap::MapSource::MapGenie, books).own && none.art(lmap::MapSource::MapGenie, books).atlas == nullptr);

            // Every style has the same layout; the choice is kept in the .ini, an unknown one changes nothing
            ID2D1Bitmap* styles[lmap::Config::kIconAtlases] = {};
            for (int i = 0; i < lmap::Config::kIconAtlases; ++i) {
                icons.setAtlas(i);
                styles[i] = icons.ownAtlas();
                CHECK(styles[i] != nullptr && styles[i]->GetPixelSize().width == atlasSize.width &&
                      styles[i]->GetPixelSize().height == atlasSize.height);
                CHECK(icons.art(lmap::MapSource::MapGenie, books).atlas == styles[i]);
            }
            CHECK(styles[0] != styles[1] && styles[1] != styles[2] && styles[0] != styles[2] && styles[3] != styles[0]);
            CHECK(styles[4] != styles[5] && styles[4] != styles[3] && styles[5] != styles[3]);
            icons.setAtlas(0);
            {
                const auto ini = std::filesystem::temp_directory_path() / "leonida_icon_style.ini";
                for (int i = 0; i < lmap::Config::kIconStyles; ++i) {
                    lmap::Config written, read;
                    written.iconStyle = i;
                    written.save(ini);
                    CHECK(read.load(ini) && read.iconStyle == i);
                }
                const int atlases[lmap::Config::kIconSets] = {2, 4, 5, 3};  // with the Stickers theme
                for (int i = 0; i < lmap::Config::kIconSets; ++i) {  // the icons, apart from the theme
                    lmap::Config written, read;
                    written.iconStyle = 2;
                    written.iconSet = i;
                    written.save(ini);
                    CHECK(read.load(ini) && read.iconSet == i && read.iconStyle == 2 && read.iconAtlas() == atlases[i]);
                }
                for (float size : lmap::Config::kUiScales) {  // size of the interface, kept
                    lmap::Config written, read;
                    written.uiScale = size;
                    written.save(ini);
                    CHECK(read.load(ini) && std::fabs(read.uiScale - size) < 0.001f);
                }
                for (auto mode : {lmap::MinimapMode::Game, lmap::MinimapMode::Mod, lmap::MinimapMode::Off}) {
                    lmap::Config written, read;
                    written.minimapMode = mode;
                    written.minimapRectX = 0.02f;  // set by hand: kept, and used instead of the size
                    written.save(ini);
                    CHECK(read.load(ini) && read.minimapMode == mode && std::fabs(read.minimapRectX - 0.02f) < 1e-5f);
                    CHECK(read.minimapRectCustom());
                }
                for (auto size : {lmap::MinimapSize::Normal, lmap::MinimapSize::Large}) {
                    lmap::Config written, read;
                    written.minimapSize = size;
                    written.save(ini);
                    CHECK(read.load(ini) && read.minimapSize == size && !read.minimapRectCustom());
                    std::ifstream in(ini);
                    const std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
                    CHECK(text.find("minimap_rect_x") == std::string::npos);  // the frame follows the size
                }
                {  // a 1.27 .ini wrote its default frame: not a frame set by hand
                    { std::ofstream f(ini, std::ios::trunc);
                      f << "[overlay]\nminimap_rect_x=0.0122\nminimap_rect_y=0.759\nminimap_rect_w=0.1616\nminimap_rect_h=0.214\n"; }
                    lmap::Config read;
                    CHECK(read.load(ini) && !read.minimapRectCustom() && read.minimapSize == lmap::MinimapSize::Normal);
                }
                { std::ofstream f(ini, std::ios::trunc); f << "[display]\nicon_style=cubist\nicon_set=cubist\nui_scale=9\nminimap_mode=radar\n"; }
                lmap::Config odd;
                odd.load(ini);
                CHECK(odd.iconStyle == 0 && odd.iconSet == 0);
                CHECK(odd.uiScale == 1.5f);  // out of range: the nearest end
                CHECK(odd.minimapMode == lmap::MinimapMode::Game);  // unknown: the game's blips
                std::filesystem::remove(ini);
            }

            // Prepared or drawn directly, the same picture; no disc behind it
            lmap::PinSprites own;
            CHECK(own.init(d2dCtx.Get()));
            auto shoot = [&](bool prepared, float radius) {
                d2dCtx->SetTarget(directBmp.Get());
                d2dCtx->BeginDraw();
                d2dCtx->Clear(D2D1::ColorF(0, 0, 0, 0));
                if (prepared) own.draw(d2dCtx.Get(), icons.ownAtlas(), books, 80.0f, 80.0f, radius, false, 1.0f, true);
                else lmap::PinSprites::drawBody(d2dCtx.Get(), brush.Get(), icons.ownAtlas(), books, 80.0f, 80.0f, radius, 1.0f, 1.0f, 1.0f, true);
                d2dCtx->EndDraw();
                return readPixels(directBmp.Get());
            };
            shoot(true, 13.5f);
            own.buildPending();
            const auto prepared = shoot(true, 13.5f), direct = shoot(false, 13.5f);
            CHECK(prepared.size() == direct.size() && !direct.empty());
            double off = 0.0;
            for (std::size_t i = 0; i < direct.size(); ++i) off += std::abs(static_cast<int>(prepared[i]) - static_cast<int>(direct[i]));
            CHECK(off / static_cast<double>(direct.size()) <= 4.0);
            CHECK(direct[(80 * 160 + 80) * 4 + 3] > 200);         // the book
            CHECK(direct[(65 * 160 + 65) * 4 + 3] < 20);          // its corner stays clear
            std::printf("[PASS] Own icons: %d categories, the others keep their source's, damaged table ignored\n", served);

            // Time to prepare every icon of a source, old then new
            for (const bool mine : {false, true}) {
                lmap::PinSprites timed;
                CHECK(timed.init(d2dCtx.Get()));
                d2dCtx->SetTarget(rt.Get());
                const auto t0 = std::chrono::steady_clock::now();
                do {
                    timed.beginFrame();
                    d2dCtx->BeginDraw();
                    for (const auto& c : mg.categories) {
                        if (!c.ownRect.valid()) continue;
                        timed.draw(d2dCtx.Get(), mine ? icons.ownAtlas() : icons.mapgenieAtlas(), &c, 80.0f, 80.0f, 11.0f, false, 1.0f, mine);
                    }
                    d2dCtx->EndDraw();
                    timed.buildPending();
                } while (timed.waiting());
                std::printf("       %s icons prepared in %.1f ms\n", mine ? "own" : "source",
                            std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count());
            }

            // And 600 drawn directly, as on the very first frame of the map
            for (const bool mine : {false, true}) {
                d2dCtx->SetTarget(rt.Get());
                const auto t0 = std::chrono::steady_clock::now();
                d2dCtx->BeginDraw();
                for (int i = 0; i < 600; ++i) {
                    lmap::PinSprites::drawBody(d2dCtx.Get(), brush.Get(), mine ? icons.ownAtlas() : icons.mapgenieAtlas(), books,
                                               40.0f + static_cast<float>(i % 40) * 40.0f, 40.0f + static_cast<float>(i / 40) * 40.0f,
                                               11.0f, 0.84f, 0.9f, 1.0f, mine);
                }
                d2dCtx->EndDraw();
                std::printf("       600 %s icons drawn directly in %.1f ms\n", mine ? "own" : "source",
                            std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count());
            }

            // To be looked at: every category at the sizes of the map
            if (std::getenv("LEONIDA_SHOTS")) {
                d2dCtx->SetTarget(rt.Get());
                d2dCtx->BeginDraw();
                d2dCtx->Clear(D2D1::ColorF(0, 0, 0, 0));
                float y = 30.0f;
                for (const float radius : {7.5f, 9.0f, 11.0f, 13.5f, 20.25f, 27.0f}) {
                    float x = 30.0f;
                    for (const auto& c : mg.categories) {
                        if (!c.ownRect.valid()) continue;
                        const bool first = std::none_of(static_cast<const lmap::Category*>(mg.categories.data()), static_cast<const lmap::Category*>(&c), [&](const lmap::Category& o) {
                            return o.ownRect.x == c.ownRect.x && o.ownRect.y == c.ownRect.y && o.ownRect.valid(); });
                        if (!first) continue;
                        lmap::PinSprites::drawBody(d2dCtx.Get(), brush.Get(), icons.ownAtlas(), &c, x, y, radius, 1.0f, 1.0f, 1.0f, true);
                        x += radius * 2.0f + 10.0f;
                        if (x > 1880.0f) { x = 30.0f; y += radius * 2.0f + 12.0f; }
                    }
                    y += radius * 2.0f + 22.0f;
                }
                d2dCtx->EndDraw();
                saveShot(d2dCtx.Get(), rt.Get(), "arcade-sizes");
            }
        }

        d2dCtx->SetTarget(rt.Get());
        std::printf("[PASS] Pin sprites match the direct drawing (mean diff %.2f)\n", meanDiff);
    }

    // Test every language across all 3 tabs, including the language and sync delay buttons.
    st.menuOpen = true;
    st.pinnedMarker = {lmap::MapSource::Gamersky, 0};
    st.settingsOpen = {false, false, false, false, false, true};  // the delay is in the last section
    bool foundSyncMinus = false, foundSyncPlus = false, foundLangBtn = false;
    for (const char* lang : {"zh", "en", "fr", "ru", "es", "pl", "ja"}) {  // ja: no file, English shown
        st.cfg.uiLanguage = lang;
        st.texts.load(assetsDir / "data" / "lang", lang);
        for (int t = 0; t < 6; ++t) {
            st.activeTab = static_cast<lmap::MenuTab>(t);
            ui.render(d2dCtx.Get(), st, icons, tel, 1920.0f, 1080.0f);
            CHECK(!st.buttons.empty());
            for (const auto& b : st.buttons) {
                if (b.id == lmap::BTN_LANG_TOGGLE) foundLangBtn = true;
                if (t == 2 && b.id == lmap::SET_SYNC_DELAY_MINUS) foundSyncMinus = true;
                if (t == 2 && b.id == lmap::SET_SYNC_DELAY_PLUS) foundSyncPlus = true;
            }
        }
    }
    CHECK(foundSyncMinus && foundSyncPlus && foundLangBtn);

    {
        // Own presets in the menu, with real clicks and keys (files in the temporary folder)
        const auto tmpDir = std::filesystem::temp_directory_path() / "leonidanativemap_menu_test";
        std::filesystem::remove_all(tmpDir);
        std::filesystem::create_directories(tmpDir);
        const auto oldFilters = st.data.filtersPath, oldPresets = st.data.presetsPath, oldIni = st.iniPath;
        st.data.filtersPath = tmpDir / "filters.txt";
        st.data.presetsPath = tmpDir / "presets.txt";
        st.iniPath = tmpDir / "test.ini";
        auto& mg = st.data.mapgenie;
        lmap::SharedBridge bridge;
        lmap::InputController input;
        bool menuClosed = false;
        input.setCallbacks([&](bool open) { menuClosed = !open; });
        auto draw = [&] { ui.render(d2dCtx.Get(), st, icons, tel, 1920.0f, 1080.0f); };
        auto rectOf = [&](int id, D2D1_RECT_F& r) {
            for (const auto& b : st.buttons) if (b.id == id) { r = b.rect; return true; }
            return false;
        };
        auto shown = [&](int id) { D2D1_RECT_F r{}; draw(); return rectOf(id, r); };
        auto hover = [&](int id) {
            D2D1_RECT_F r{};
            draw();
            if (!rectOf(id, r)) return false;
            input.onMouseMove(st, (r.left + r.right) * 0.5f, (r.top + r.bottom) * 0.5f);
            draw();
            return true;
        };
        auto click = [&](int id) {
            D2D1_RECT_F r{};
            if (!hover(id) || !rectOf(id, r)) return false;
            input.onLButtonDown(st, bridge, tel, (r.left + r.right) * 0.5f, (r.top + r.bottom) * 0.5f);
            draw();
            return true;
        };
        // As Windows sends them: the key, then its character
        auto type = [&](const wchar_t* text) {
            for (const wchar_t* c = text; *c; ++c) { input.onKeyDown(st, bridge, tel, towupper(*c)); input.onChar(st, *c); }
        };
        const int P0 = lmap::BTN_USER_PRESET_0, D0 = lmap::BTN_USER_PRESET_DEL_0;

        st.pinnedMarker = {};
        st.activeTab = lmap::MenuTab::Filters;
        mg.setAllCategories(false);
        mg.categories[0].enabled = true;
        CHECK(shown(lmap::BTN_USER_PRESET_ADD) && !shown(P0));
        CHECK(click(lmap::BTN_USER_PRESET_ADD) && st.presetNaming && st.typingText());
        type(L"Banana");  // N is the menu key: it must be typed, not close the menu
        CHECK(!menuClosed && st.presetName == L"Banana");
        input.onKeyDown(st, bridge, tel, VK_BACK);
        CHECK(st.presetName == L"Banan");
        input.onKeyDown(st, bridge, tel, VK_RETURN);
        CHECK(!st.presetNaming && st.data.presets.size() == 1 && st.data.presets[0].name == L"Banan");
        CHECK(std::filesystem::exists(st.data.presetsPath));

        CHECK(click(lmap::BTN_PRESET_ALL) && mg.categories[1].enabled);
        CHECK(click(P0) && mg.categories[0].enabled && !mg.categories[1].enabled && st.data.presetShown(0));
        {
            // The preset applied is also the selection found at the next start
            mg.setAllCategories(true);
            CHECK(st.data.loadFilters(st.data.filtersPath) && st.data.presetShown(0));
        }

        // Escape leaves the naming, not the menu; an empty name saves nothing
        CHECK(click(lmap::BTN_USER_PRESET_ADD));
        input.onKeyDown(st, bridge, tel, VK_RETURN);
        CHECK(st.data.presets.size() == 1 && st.presetNaming);
        input.onKeyDown(st, bridge, tel, VK_ESCAPE);
        CHECK(!st.presetNaming && !menuClosed && st.data.presets.size() == 1);

        // Deleting takes two clicks, and another click gives up
        CHECK(hover(P0) && click(D0) && st.data.presets.size() == 1 && st.presetDeleteArmed == 0);
        CHECK(click(lmap::BTN_PRESET_NONE) && st.presetDeleteArmed < 0 && st.data.presets.size() == 1);
        CHECK(hover(P0) && click(D0) && click(D0) && st.data.presets.empty());

        // A full list stays inside the menu, above a usable list of categories
        for (size_t i = 0; i < lmap::MapDataStore::kMaxPresets; ++i) st.data.storePreset(std::to_wstring(i) + L" A rather long preset name");
        CHECK(st.data.presets[0].name.size() <= lmap::MapDataStore::kMaxPresetName);
        CHECK(shown(P0 + static_cast<int>(lmap::MapDataStore::kMaxPresets) - 1) && shown(lmap::BTN_USER_PRESET_ADD));
        for (const auto& b : st.buttons) {
            if (b.id < lmap::BTN_USER_PRESET_ADD || b.id >= lmap::BTN_PHOTO_PREV) continue;  // those of the card are elsewhere
            CHECK(b.rect.left >= st.menuRect.left && b.rect.right <= st.menuRect.right && b.rect.bottom <= st.menuRect.bottom);
        }
        CHECK(st.listRect.bottom - st.listRect.top > 300.0f);

        st.data.presets.clear();
        st.data.filtersPath = oldFilters;
        st.data.presetsPath = oldPresets;
        st.iniPath = oldIni;
        mg.applyPresetCoreCollectibles();
        st.data.gamersky.applyPresetCoreCollectibles();
        std::filesystem::remove_all(tmpDir);
        std::printf("[PASS] Own filter presets in the menu: name typed, applied, deleted in two clicks\n");
    }

    {
        // The setup guide, with real clicks and keys (files in the temporary folder)
        auto& mg = st.data.mapgenie;
        const auto tmpDir = std::filesystem::temp_directory_path() / "leonidanativemap_guide_test";
        std::filesystem::remove_all(tmpDir);
        std::filesystem::create_directories(tmpDir);
        const auto oldFilters = st.data.filtersPath, oldIni = st.iniPath;
        const lmap::Config oldCfg = st.cfg;
        const auto oldBase = st.baseDir;
        st.baseDir = assetsDir;
        st.data.filtersPath = tmpDir / "filters.txt";
        st.iniPath = tmpDir / "test.ini";
        lmap::SharedBridge bridge;
        lmap::InputController input;
        int closed = 0;
        input.setCallbacks([&](bool open) { if (!open) ++closed; });
        auto draw = [&] { ui.render(d2dCtx.Get(), st, icons, tel, 1920.0f, 1080.0f); };
        auto click = [&](int id) {
            draw();
            for (const auto& b : st.buttons) {
                if (b.id != id) continue;
                input.onLButtonDown(st, bridge, tel, (b.rect.left + b.rect.right) * 0.5f, (b.rect.top + b.rect.bottom) * 0.5f);
                draw();
                return true;
            }
            return false;
        };
        const int C0 = lmap::BTN_SETUP_CHOICE_0;
        auto page = [&] { return static_cast<lmap::SetupStep>(st.setupStep); };
        using Step = lmap::SetupStep;

        st.menuOpen = true;
        st.pinnedMarker = {};
        st.cfg.collectSound = false;  // no chime during the tests
        st.cfg.setupDone = false;
        st.cfg.updateCheck = -1;
        st.cfg.minimapBlips = 0;
        st.cfg.minimapMode = lmap::MinimapMode::Game;
        st.cfg.minimapSize = lmap::MinimapSize::Normal;
        st.cfg.minimapAsked = false;
        st.cfg.autoSync = false;
        lmap::startSetup(st, false);
        CHECK(st.setupLanguages.size() >= 4 && !click(lmap::BTN_SETUP_BACK) && !click(lmap::BTN_TAB_FILTERS));
        for (size_t i = 0; i < st.setupLanguages.size(); ++i) {
            if (st.setupLanguages[i].first == "fr") CHECK(click(C0 + static_cast<int>(i)));
        }
        CHECK(st.cfg.uiLanguage == "fr" && st.texts.code() == "fr");
        input.onLButtonDown(st, bridge, tel, 5.0f, 5.0f);  // a click beside it does not close it
        CHECK(closed == 0 && st.setupOpen);

        CHECK(click(lmap::BTN_SETUP_NEXT) && page() == Step::Markers);
        CHECK(lmap::setupChoices(st).size() == 3);  // nothing to keep on a new installation
        CHECK(lmap::setupPageCount(st) == 8 && lmap::setupPageIndex(st) == 1);
        CHECK(click(C0 + 1) && st.data.mapgenie.categories.front().enabled && std::filesystem::exists(st.data.filtersPath));
        bool every = true;
        for (const auto& c : st.data.mapgenie.categories) every = every && c.enabled;
        CHECK(every && click(C0));
        every = true;
        for (const auto& c : st.data.mapgenie.categories) every = every && c.enabled;
        CHECK(!every);

        input.onKeyDown(st, bridge, tel, VK_RETURN);
        CHECK(page() == Step::Style && lmap::setupPageIndex(st) == 2);  // no Filter page unless wanted
        CHECK(lmap::setupChoices(st).size() == lmap::Config::kIconStyles && lmap::setupChoices(st)[0].active);
        CHECK(click(C0 + 2) && st.cfg.iconStyle == 2);
        input.onKeyDown(st, bridge, tel, VK_UP);
        CHECK(st.cfg.iconStyle == 1);
        {
            lmap::Config kept;
            CHECK(kept.load(st.iniPath) && kept.iconStyle == 1);
        }
        CHECK(icons.ownAtlas() == icons.art(lmap::MapSource::MapGenie, &st.data.mapgenie.categories[st.data.mapgenie.catIdToIndex.at(29120)]).atlas);
        st.cfg.iconStyle = 0;
        input.onKeyDown(st, bridge, tel, VK_LEFT);
        CHECK(page() == Step::Markers);
        {
            // The first filter: nothing shown at first, families ticked, a name, kept as a preset
            const auto oldPresets = st.data.presetsPath;
            const auto hadPresets = st.data.presets;
            st.data.presets.clear();
            st.data.presetsPath = tmpDir / "presets.txt";
            CHECK(click(C0 + lmap::kMarkersCreate) && lmap::setupPageCount(st) == 9);
            CHECK(click(lmap::BTN_SETUP_NEXT) && page() == Step::Filter);
            CHECK(lmap::setupChoices(st).size() == st.data.mapgenie.groups.size() - 2 && !lmap::anyFamilyShown(st));
            CHECK(st.setupFilterName == L"Mon filtre");
            CHECK(click(lmap::BTN_SETUP_NEXT) && page() == Step::Filter && st.data.presets.empty());  // nothing ticked
            CHECK(click(C0 + 1) && click(C0 + 3) && click(C0 + 3) && click(C0 + 5));
            const auto& groups = st.data.mapgenie.groups;
            for (size_t g = 0; g < groups.size(); ++g) {
                for (int ci : groups[g].categoryIndices) CHECK(st.data.mapgenie.categories[ci].enabled == (g == 1 || g == 5));
            }
            CHECK(click(lmap::BTN_SETUP_NAME) && st.typingText());
            for (int i = 0; i < 30; ++i) input.onKeyDown(st, bridge, tel, VK_BACK);
            for (const wchar_t* c = L"Banane N"; *c; ++c) { input.onKeyDown(st, bridge, tel, towupper(*c)); input.onChar(st, *c); }
            CHECK(st.setupFilterName == L"Banane N" && st.setupOpen);  // N typed, the guide not closed
            input.onKeyDown(st, bridge, tel, VK_RETURN);
            CHECK(!st.setupNaming && page() == Step::Filter);
            input.onKeyDown(st, bridge, tel, VK_RETURN);
            CHECK(page() == Step::Style && st.data.presets.size() == 1 && st.data.presets[0].name == L"Banane N");
            CHECK(st.data.presetShown(0) && std::filesystem::exists(st.data.presetsPath));
            input.onKeyDown(st, bridge, tel, VK_LEFT);
            CHECK(page() == Step::Filter);  // back on it, then forward: replaced, not doubled
            input.onKeyDown(st, bridge, tel, VK_RIGHT);
            CHECK(st.data.presets.size() == 1);

            // The name offered does not take the one of an existing filter
            st.data.presets[0].name = L"Mon filtre";
            CHECK(lmap::freeFilterName(st) == L"Mon filtre 2");

            // Left without ticking anything: the filters of before come back
            mg.applyPresetCoreCollectibles();
            const auto before = lmap::shownInAll(st);
            const lmap::Config saved = st.cfg;
            lmap::startSetup(st, false);
            st.setupStep = static_cast<int>(Step::Markers);
            CHECK(click(C0 + lmap::kMarkersCreate) && !lmap::anyFamilyShown(st));
            lmap::finishSetup(st);
            CHECK(lmap::shownInAll(st) == before);
            st.cfg = saved;

            st.data.presets = hadPresets;
            st.data.presetsPath = oldPresets;
            st.cfg.setupDone = false;
            lmap::startSetup(st, false);
            st.setupStep = static_cast<int>(Step::Minimap);
        }
        // The minimap: the mod's icons, the game's blips or nothing; then its size, or how many blips
        CHECK(lmap::setupChoices(st).size() == 3 && lmap::setupChoices(st)[2].active);  // no blips yet: nothing
        CHECK(click(C0 + 1) && st.cfg.minimapMode == lmap::MinimapMode::Game && st.cfg.minimapBlips == 5);
        CHECK(click(lmap::BTN_SETUP_NEXT) && page() == Step::MinimapBlips && lmap::setupChoices(st)[0].active);
        input.onKeyDown(st, bridge, tel, VK_DOWN);
        CHECK(st.cfg.minimapBlips == 10);
        CHECK(click(lmap::BTN_SETUP_NEXT) && page() == Step::Sync && click(C0) && st.cfg.autoSync);
        CHECK(click(lmap::BTN_SETUP_BACK) && page() == Step::MinimapBlips && st.cfg.minimapBlips == 10);
        CHECK(click(lmap::BTN_SETUP_BACK) && page() == Step::Minimap);
        CHECK(click(C0) && st.cfg.minimapMode == lmap::MinimapMode::Mod);
        CHECK(click(lmap::BTN_SETUP_NEXT) && page() == Step::MinimapSize && lmap::setupChoices(st)[0].active);
        CHECK(click(C0 + 1) && st.cfg.minimapSize == lmap::MinimapSize::Large);
        CHECK(click(lmap::BTN_SETUP_NEXT) && page() == Step::Sync);
        CHECK(click(lmap::BTN_SETUP_NEXT) && page() == Step::Sound);
        CHECK(click(lmap::BTN_SETUP_NEXT) && page() == Step::Updates);
        for (const auto& c : lmap::setupChoices(st)) CHECK(!c.active);  // the player answers, nothing ticked for them
        CHECK(click(C0) && st.cfg.updateCheck == 1);
        CHECK(click(lmap::BTN_SETUP_NEXT) && page() == Step::Keys && st.setupOpen && !st.cfg.setupDone);
        CHECK(click(lmap::BTN_SETUP_NEXT) && !st.setupOpen && st.cfg.setupDone && closed == 1);
        {
            lmap::Config kept;
            CHECK(kept.load(st.iniPath) && kept.setupDone && kept.updateCheck == 1 && kept.minimapBlips == 10 && kept.autoSync);
            CHECK(kept.minimapMode == lmap::MinimapMode::Mod && kept.minimapSize == lmap::MinimapSize::Large && kept.minimapAsked);
        }

        // Closed half-way without an answer: no update check, and not asked again
        st.cfg.setupDone = false;
        st.cfg.updateCheck = -1;
        lmap::startSetup(st, false);
        input.onKeyDown(st, bridge, tel, VK_ESCAPE);
        CHECK(!st.setupOpen && st.cfg.setupDone && st.cfg.updateCheck == 0 && closed == 2);

        // An older installation: the one question, then the menu itself; the filters are not touched
        st.cfg.updateCheck = -1;
        lmap::startSetup(st, true);
        CHECK(page() == Step::Updates && !click(lmap::BTN_SETUP_BACK) && click(C0 + 1));
        CHECK(click(lmap::BTN_SETUP_NEXT) && !st.setupOpen && st.cfg.updateCheck == 0 && closed == 2);

        // An installation from before 1.29: the minimap's pages once, by themselves
        st.cfg.minimapAsked = false;
        st.cfg.minimapMode = lmap::MinimapMode::Game;
        st.cfg.minimapBlips = 0;
        st.cfg.minimapSize = lmap::MinimapSize::Normal;
        lmap::startSetupMinimap(st);
        CHECK(page() == Step::Minimap && !click(lmap::BTN_SETUP_BACK) && lmap::setupPageCount(st) == 1);
        // Issue 28: a build that cannot reach VISE does not advise it on the Minimap page nor in the note
        {
            using std::string;
            CHECK(string(lmap::setupPage(Step::Minimap, false, true).text) == "setup.minimap.text" &&
                  string(lmap::setupPage(Step::Minimap, true, true).text) == "setup.minimap.text_vise" &&
                  string(lmap::setupPage(Step::Minimap, false, false).text) == "setup.minimap.text_no_vise");
            CHECK(string(lmap::minimapModNote(true)) == "input.minimap_mod_experimental" &&
                  string(lmap::minimapModNote(false)) == "input.minimap_mod_experimental_no_vise" && lmap::kViseReachable);
            const std::wstring advised = st.texts.text("setup.minimap.text");
            const std::wstring plain = st.texts.text("setup.minimap.text_no_vise");
            const std::wstring note = st.texts.text("input.minimap_mod_experimental_no_vise");
            CHECK(!plain.empty() && advised.find(plain) == 0 && plain.find(L"VISE") == std::wstring::npos &&
                  !note.empty() && note.find(L"VISE") == std::wstring::npos);
        }
        CHECK(click(C0) && lmap::setupPageCount(st) == 2 && click(lmap::BTN_SETUP_NEXT) && page() == Step::MinimapSize);
        CHECK(click(lmap::BTN_SETUP_BACK) && page() == Step::Minimap && lmap::setupPageIndex(st) == 0);
        CHECK(click(lmap::BTN_SETUP_NEXT) && click(C0 + 1) && click(lmap::BTN_SETUP_NEXT));
        CHECK(!st.setupOpen && st.cfg.minimapAsked && st.cfg.minimapSize == lmap::MinimapSize::Large && closed == 3);
        {
            lmap::Config kept;
            CHECK(kept.load(st.iniPath) && kept.minimapAsked && kept.minimapMode == lmap::MinimapMode::Mod);
        }
        st.cfg.minimapAsked = false;  // closed at once: not asked again either
        lmap::startSetupMinimap(st);
        input.onKeyDown(st, bridge, tel, VK_ESCAPE);
        CHECK(!st.setupOpen && st.cfg.minimapAsked);
        CHECK(click(lmap::BTN_TAB_FILTERS));
        lmap::startSetup(st, false);
        st.setupStep = static_cast<int>(Step::Markers);
        CHECK(lmap::setupChoices(st).size() == 4 && lmap::setupChoices(st)[3].active);

        // Every page in every language: inside its card, on small and large views
        st.newerVersion = L"1.18";
        st.setupMarkers = lmap::kMarkersCreate;
        st.setupFilterName = L"Mon filtre";
        st.toastTimer = 0.0;
        for (const char* lang : {"en", "fr", "ru", "zh", "de", "es", "pt-BR", "it", "pl", "ar"}) {
            st.setLanguage(lang);
            for (int i = 0; i < static_cast<int>(Step::Count); ++i) {
                st.setupStep = i;
                for (const float viewH : {720.0f, 1080.0f}) {
                    st.cfg.source = viewH < 800.0f ? lmap::MapSource::Both : lmap::MapSource::MapGenie;  // both: most families
                    ui.render(d2dCtx.Get(), st, icons, tel, viewH * 16.0f / 9.0f, viewH);
                    size_t choices = 0;
                    for (const auto& b : st.buttons) {
                        CHECK(b.rect.left >= st.menuRect.left && b.rect.right <= st.menuRect.right &&
                              b.rect.top >= st.menuRect.top && b.rect.bottom <= st.menuRect.bottom);
                        if (b.id >= C0 && b.id <= lmap::BTN_SETUP_CHOICE_LAST) ++choices;
                    }
                    CHECK(choices == lmap::setupChoices(st).size());
                }
                saveShot(d2dCtx.Get(), rt.Get(), std::string("guide-") + lang + "-" + std::to_string(i + 1));
            }
        }
        st.setupOpen = false;

        // Written from right to left: the cards and the tabs, to be looked at
        {
            CHECK(lmap::rightToLeft(L"ar-SA") && lmap::rightToLeft(L"ar") && lmap::rightToLeft(L"HE") && lmap::rightToLeft(L"fa_IR"));
            CHECK(!lmap::rightToLeft(L"") && !lmap::rightToLeft(L"en-US") && !lmap::rightToLeft(L"arn") && !lmap::rightToLeft(L"fr"));
            const auto savedTab = st.activeTab;
            const auto savedPin = st.pinnedMarker;
            const auto savedSource = st.cfg.source;
            st.cfg.source = lmap::MapSource::MapGenie;
            st.setLanguage("en");
            const auto englishLabels = st.homeLabels();
            CHECK(englishLabels.size() == st.data.mapgenie.markers.size() + st.data.gamersky.markers.size());
            st.setLanguage("ar");
            CHECK(lmap::rightToLeft(st.texts.locale()));
            CHECK(st.homeLabels() == englishLabels);
            std::puts("[PASS] Arabic native pin titles use English for both MapGenie and Gamersky");
            CHECK(lmap::leftToRightRun(L"3.06 km") == L"\x202A" L"3.06 km\x202C" && lmap::leftToRightRun(L"").empty());
            // The game's own fonts have no Arabic: it is given the English name
            lmap::MapDataStore::NearbyMarker near39;
            near39.progressKey = "mg:1091710";
            near39.title = "\xD9\x85\xD9\x84\xD8\xB9\xD8\xA8";
            CHECK(st.gameName(near39) == "Fleeca Field");
            wchar_t coords[96];
            std::swprintf(coords, 96, st.texts.text("ui.coords_0f_0f_ls"), 240.0, -2468.0, L"x");
            CHECK(std::wstring(coords).find(L"\x202A" L"240, -2468\x202C") != std::wstring::npos);
            for (const char* key : {"mg:1099645", "mg:1089713", "mg:1091187", "mg:1090268", "mg:919045", "mg:1091741", "mg:919560"}) {
                st.pinnedMarker = st.data.refOf(key);
                CHECK(st.pinnedMarker.valid());
                ui.render(d2dCtx.Get(), st, icons, tel, 1920.0f, 1080.0f);
                saveShot(d2dCtx.Get(), rt.Get(), std::string("arabe-fiche-") + (key + 3));
            }
            {
                const int look = st.cfg.iconStyle;  // the second name must be read on every theme
                for (int s = 0; s < lmap::kUiLooks; ++s) {
                    st.cfg.iconStyle = s;
                    st.pinnedMarker = st.data.refOf("mg:919045");
                    ui.render(d2dCtx.Get(), st, icons, tel, 1920.0f, 1080.0f);
                    saveShot(d2dCtx.Get(), rt.Get(), "arabe-theme-" + std::to_string(s));
                }
                st.cfg.iconStyle = look;
            }
            const auto* both = st.data.getMarker(st.data.refOf("mg:919045"));
            CHECK(both->translatedPart() > 10 && both->displayTitle().substr(both->translatedPart()) == L" (" + both->wtitle + L")");
            const auto savedQuery = st.searchW;
            st.searchW = L"Gellhorn Raceway";  // long names, found by the English one too
            for (const auto tab : {lmap::MenuTab::Filters, lmap::MenuTab::Search, lmap::MenuTab::Progress, lmap::MenuTab::Settings}) {
                st.activeTab = tab;
                if (tab == lmap::MenuTab::Search) st.showToast(st.data.getMarker(st.data.refOf("mg:919045"))->displayTitle());
                ui.render(d2dCtx.Get(), st, icons, tel, 1920.0f, 1080.0f);
                saveShot(d2dCtx.Get(), rt.Get(), "arabe-onglet-" + std::to_string(static_cast<int>(tab)));
            }
            st.toastTimer = 0.0;
            st.searchW = savedQuery;
            st.activeTab = savedTab;
            st.pinnedMarker = savedPin;
            st.cfg.source = savedSource;
            st.setLanguage("pl");  // as the pages above left it
            lmap::MapDataStore::NearbyMarker other;
            other.progressKey = "mg:1091710";
            other.title = "Stadion";
            CHECK(st.gameName(other) == "Stadion");
        }

        // The 100% tab: the figures of a real game, a line clicked, the player's filters back untouched
        {
            const auto& lines = lmap::progressLines();
            int weights = 0;
            for (const auto& l : lines) {
                weights += l.weight;
                for (int cid : l.categories) CHECK(st.data.mapgenie.catIdToIndex.count(cid) == 1);
            }
            CHECK(weights == 100);
            const float real[] = {52.47f, 72.27f, 38.461540f, 9.090909f, 0.0f, 5.882353f, 14.0f, 63.66f, 22.16f, 1.44f, 0.0f, 55.145f,
                                  100.0f, 0.0f, 11.0f, 24.242424f, 73.333336f, 13.333333f, 18.0f, 0.0f, 11.428571f, 3.3333333f, 10.0f, 0.0f,
                                  50.0f, 0.0f, 0.0f, 2.2222223f, 2.3809524f, 2.6666667f, 20.0f, 0.0f, 92.5f, 92.0f, 30.0f};
            static_assert(std::size(real) == lmap::kProgressLines);
            double sum = 0.0;
            for (size_t i = 0; i < lines.size(); ++i) {
                st.gameProgress.share[i] = real[i];
                sum += lines[i].weight * real[i] / 100.0;
            }
            CHECK(std::fabs(sum - 40.717) < 0.002);  // the total the game gave with these lines
            auto line = [&](const char* key) {
                for (int i = 0; i < static_cast<int>(lines.size()); ++i) if (std::string(lines[i].textKey) == key) return i;
                return -1;
            };
            CHECK(lmap::progressCount(lines[line("progress.tasks")], 72.27f) == 73);
            CHECK(lmap::progressCount(lines[line("progress.underwater")], 24.242424f) == 8);
            CHECK(lmap::progressCount(lines[line("progress.drugs")], 63.66f) == 63660);
            CHECK(lmap::progressCount(lines[0], -1.0f) == -1);
            CHECK(lmap::checkedShare(true, std::nanf("")) < 0.0f && lmap::checkedShare(false, 5.0f) < 0.0f &&
                  lmap::checkedShare(true, 1e9f) < 0.0f && lmap::checkedShare(true, 100.2f) == 100.0f);
            CHECK(lmap::groupShare(lmap::GameProgress{}, 1) < 0.0f);
            CHECK(std::fabs(lmap::groupShare(st.gameProgress, 2) - 71.5f) < 0.01f);
            CHECK(lmap::groupedNumber(250000, true) == L"250,000" && lmap::groupedNumber(999, true) == L"999" &&
                  lmap::groupedNumber(1000, false) == L"1\x202F" L"000");

            st.cfg.source = lmap::MapSource::MapGenie;
            st.data.mapgenie.applyPresetCoreCollectibles();
            const auto mine = lmap::shownInAll(st);
            st.saveFilters();
            auto fileText = [&] {
                std::ifstream in(st.data.filtersPath, std::ios::binary);
                return std::string(std::istreambuf_iterator<char>(in), {});
            };
            const std::string written = fileText();
            CHECK(!written.empty() && click(lmap::BTN_TAB_PROGRESS) && st.activeTab == lmap::MenuTab::Progress);
            draw();
            CHECK(st.menuRows.size() == 6 + 10 + 2 + lmap::kProgressGroups);  // 12, 20 and 3 lines, two to a row
            auto clickLine = [&](const char* key) {
                draw();
                for (const auto& row : st.menuRows) {
                    if (row.kind != lmap::MenuListRow::Kind::ProgressItem || (row.progressIdx != line(key) && row.catIdx != line(key))) continue;
                    st.listScroll = std::clamp(row.y - 60.0f, 0.0f, st.listMaxScroll);
                    return click(lmap::BTN_LINE_0 + line(key));
                }
                return false;
            };
            auto shownOnly = [&](const char* key) {
                for (const auto& c : st.data.gamersky.categories) if (c.enabled) return false;
                const auto& ids = lines[line(key)].categories;
                for (const auto& c : st.data.mapgenie.categories) {
                    if (c.enabled != (std::find(ids.begin(), ids.end(), c.id) != ids.end())) return false;
                }
                return true;
            };
            const bool hide = st.cfg.hideCollected;
            st.cfg.hideCollected = false;
            CHECK(clickLine("progress.flamingos"));
            CHECK(st.progressFocus == line("progress.flamingos") && shownOnly("progress.flamingos") && st.hidingCollected());
            st.saveFilters();
            CHECK(fileText() == written);  // the player's filters stay as they were on the disk
            CHECK(clickLine("progress.stunts"));
            CHECK(shownOnly("progress.stunts"));
            CHECK(clickLine("progress.animals"));  // nothing on the map: the line before stays
            CHECK(shownOnly("progress.stunts"));
            CHECK(clickLine("progress.stunts"));
            CHECK(st.progressFocus < 0 && lmap::shownInAll(st) == mine && !st.hidingCollected());
            CHECK(clickLine("progress.hoops"));
            CHECK(click(lmap::BTN_TAB_FILTERS) && st.progressFocus < 0 && lmap::shownInAll(st) == mine);
            CHECK(click(lmap::BTN_TAB_PROGRESS));
            CHECK(clickLine("progress.hoops"));
            lmap::startSetup(st, false);
            CHECK(st.progressFocus < 0 && lmap::shownInAll(st) == mine);
            lmap::finishSetup(st);
            st.cfg.source = lmap::MapSource::Gamersky;
            CHECK(!st.startProgressFocus(line("progress.hoops")) && lmap::shownInAll(st) == mine);
            st.cfg.source = lmap::MapSource::MapGenie;

            // By district: every counted marker has one, and only one
            {
                const auto before = st.data.progress.collected;
                const auto progressBefore = st.gameProgress;
                st.gameProgress = lmap::GameProgress{};  // the game says nothing: only the ticks count
                CHECK(st.data.districts.size() == 29 && st.districtsAvailable());
                size_t inAll = 0;
                for (size_t d = 0; d < st.data.districts.size(); ++d) {
                    CHECK(!st.data.districts[d].markers.empty());
                    inAll += st.data.districts[d].markers.size();
                    for (int i : st.data.districts[d].markers) CHECK(st.data.mapgenie.markers[i].district == static_cast<int>(d));
                }
                size_t marked = 0, counted = 0;
                std::vector<int> ids;
                for (const auto& l : lines) ids.insert(ids.end(), l.categories.begin(), l.categories.end());
                for (const auto& m : st.data.mapgenie.markers) {
                    marked += m.district >= 0 ? 1 : 0;
                    counted += std::find(ids.begin(), ids.end(), m.catId) != ids.end() ? 1 : 0;
                }
                CHECK(inAll == marked && marked == counted && counted > 1700);
                auto districtOf = [&](const char* name) {
                    for (size_t d = 0; d < st.data.districts.size(); ++d) if (st.data.districts[d].name == name) return static_cast<int>(d);
                    return -1;
                };
                const int beach = districtOf("Vice Beach"), keys = districtOf("Key Lento");
                CHECK(beach >= 0 && keys >= 0);

                // The view and its lines, by real clicks
                CHECK(click(lmap::BTN_PROGRESS_DISTRICTS) && st.progressByDistrict);
                draw();
                CHECK(st.menuRows.size() == 15);  // 29 of them, two to a row
                auto clickDistrict = [&](int d) {
                    draw();
                    for (const auto& row : st.menuRows) {
                        if (row.kind != lmap::MenuListRow::Kind::District || (row.progressIdx != d && row.catIdx != d)) continue;
                        st.listScroll = std::clamp(row.y - 60.0f, 0.0f, st.listMaxScroll);
                        return click(lmap::BTN_DISTRICT_0 + d);
                    }
                    return false;
                };
                CHECK(clickDistrict(beach) && st.data.districtFilter == beach && st.hidingCollected());
                st.saveFilters();
                CHECK(fileText() == written);
                // What is shown, near and routed to stays in the district, also with a category chosen
                std::vector<lmap::MarkerRef> refs;
                st.data.uncollectedRefs(st.cfg.source, st.cfg.source, -1, refs);
                CHECK(static_cast<int>(refs.size()) == st.districtCounts()[beach].left && !refs.empty());
                for (const auto& r : refs) CHECK(st.data.getMarker(r)->district == beach);
                const auto& away = st.data.districts[keys];
                const auto closest = st.data.nearestUncollectedRef(st.cfg.source, away.wx, away.wy, st.cfg.source, -1);
                CHECK(closest.valid() && st.data.getMarker(closest)->district == beach);
                const int cat = st.data.getMarker(closest)->catIndex;
                st.data.uncollectedRefs(st.cfg.source, lmap::MapSource::MapGenie, cat, refs);
                CHECK(!refs.empty());
                for (const auto& r : refs) CHECK(st.data.getMarker(r)->district == beach && st.data.getMarker(r)->catIndex == cat);
                int catFound = 0, catTotal = 0;
                st.data.categoryCounts(lmap::MapSource::MapGenie, cat, catFound, catTotal);
                CHECK(catTotal - catFound == static_cast<int>(refs.size()));
                std::vector<lmap::MapDataStore::NearbyMarker> around;
                st.data.nearestUncollected(st.cfg.source, away.wx, away.wy, 1000.0, 50, around);
                CHECK(around.empty());
                st.data.worldBlips(st.cfg.source, away.wx, away.wy, around);
                CHECK(!around.empty() && around.front().dist > 1000.0 &&
                      static_cast<int>(around.size()) == st.districtCounts()[beach].left);

                // Another district, then a second click: the player's own filters
                CHECK(clickDistrict(keys) && st.data.districtFilter == keys);
                CHECK(clickDistrict(keys) && !st.focusActive() && lmap::shownInAll(st) == mine);
                // The other ways out
                CHECK(clickDistrict(beach) && click(lmap::BTN_PROGRESS_GOALS) && !st.focusActive() && lmap::shownInAll(st) == mine);
                CHECK(clickLine("progress.hoops") && click(lmap::BTN_PROGRESS_DISTRICTS) && !st.focusActive() && lmap::shownInAll(st) == mine);
                CHECK(clickDistrict(beach) && click(lmap::BTN_TAB_FILTERS) && !st.focusActive() && lmap::shownInAll(st) == mine);
                CHECK(click(lmap::BTN_TAB_PROGRESS) && clickDistrict(beach));
                lmap::startSetup(st, false);
                CHECK(!st.focusActive() && lmap::shownInAll(st) == mine);
                lmap::finishSetup(st);
                st.cfg.source = lmap::MapSource::Gamersky;
                CHECK(!st.startDistrictFocus(beach) && !st.districtsAvailable());
                draw();  // the view says it needs MapGenie
                st.cfg.source = lmap::MapSource::MapGenie;

                // Counts: 99 % with one left, never 100; then finished, last in the list, and nothing to choose
                for (int i : st.data.districts[beach].markers) st.data.mapgenie.markers[i].collectedCached = true;
                auto& lastOne = st.data.mapgenie.markers[st.data.districts[beach].markers.front()];
                lastOne.collectedCached = false;
                auto counts = st.districtCounts();
                CHECK(counts[beach].left == 1 && counts[beach].percent() == 99 && st.districtOrder(counts).front() == beach);
                // Its line finished for the game: nothing to do any more
                for (size_t l = 0; l < lines.size(); ++l) {
                    if (std::find(lines[l].categories.begin(), lines[l].categories.end(), lastOne.catId) != lines[l].categories.end()) {
                        st.gameProgress.share[l] = 100.0f;
                    }
                }
                counts = st.districtCounts();
                CHECK(counts[beach].left == 0 && counts[beach].percent() == 100 && st.districtOrder(counts).back() == beach);
                CHECK(!st.startDistrictFocus(beach) && lmap::shownInAll(st) == mine);
                for (int i : st.data.districts[beach].markers) {
                    auto& m = st.data.mapgenie.markers[i];
                    m.collectedCached = before.count(m.progressKey) > 0;
                }
                st.gameProgress = lmap::GameProgress{};

                // The controller: round all the districts with something left, back to the player's filters
                size_t open = 0;
                for (const auto& c : st.districtCounts()) open += c.left > 0 ? 1 : 0;
                for (size_t i = 0; i < open; ++i) {
                    input.onPadCommand(st, bridge, tel, lmap::PadCommand::DistrictNext);
                    CHECK(st.data.districtFilter >= 0);
                }
                input.onPadCommand(st, bridge, tel, lmap::PadCommand::DistrictNext);
                CHECK(!st.focusActive() && lmap::shownInAll(st) == mine);
                st.activeTab = lmap::MenuTab::Filters;
                input.onPadCommand(st, bridge, tel, lmap::PadCommand::DistrictPrev);
                CHECK(st.data.districtFilter >= 0 && st.activeTab == lmap::MenuTab::Progress && st.progressByDistrict);
                input.onPadCommand(st, bridge, tel, lmap::PadCommand::DistrictNext);
                CHECK(!st.focusActive() && lmap::shownInAll(st) == mine);

                // Pictures of the view, a district chosen, in a few languages
                for (const char* lang : {"fr", "de", "ru"}) {
                    st.setLanguage(lang);
                    st.toastTimer = 0.0;
                    st.listScroll = 0.0f;
                    CHECK(st.startDistrictFocus(beach));
                    draw();
                    saveShot(d2dCtx.Get(), rt.Get(), std::string("districts_") + lang);
                    st.endProgressFocus();
                }

                // The names on the game's map: seen from far only, the chosen one alone, none when switched off
                {
                    const auto camBefore = st.nativeMap;
                    st.setLanguage("fr");
                    st.menuOpen = false;
                    st.nativeMap.active = true;
                    st.nativeMap.inInterior = false;
                    st.nativeMap.vpW = 1920.0f;
                    st.nativeMap.vpH = 1080.0f;
                    st.nativeMap.camCenterX = -3300.0f;
                    st.nativeMap.camCenterY = 600.0f;
                    const auto lookFrom = [&](float pxPerM) {
                        auto& c = st.nativeMap.fullComposite;
                        c = lmap::Mat4Col{};
                        c.c[0][0] = pxPerM;
                        c.c[3][0] = 960.0f + 3300.0f * pxPerM;
                        c.c[1][1] = -pxPerM;
                        c.c[3][1] = 540.0f + 600.0f * pxPerM;
                        c.c[3][3] = 1.0f;
                        ui.render(d2dCtx.Get(), st, icons, tel, 1920.0f, 1080.0f);
                    };
                    lookFrom(0.062f);
                    CHECK(st.districtNamesDrawn > 15);
                    saveShot(d2dCtx.Get(), rt.Get(), "districts_map");
                    st.setLanguage("ar");  // both names, from markers.ar.json
                    CHECK(std::all_of(st.data.districts.begin(), st.data.districts.end(), [](const auto& d) {
                        return d.displayName().size() > d.wname.size() + 3 && d.displayName().ends_with(L" (" + d.wname + L")");
                    }));
                    lookFrom(1.080f / 5.7f);
                    CHECK(st.districtNamesDrawn > 5);
                    saveShot(d2dCtx.Get(), rt.Get(), "arabe-quartiers");
                    st.setLanguage("fr");
                    CHECK(st.data.districts[0].displayName() == st.data.districts[0].wname);
                    lookFrom(1.080f / 5.7f);  // the game's own farthest view: 5.7 km from top to bottom
                    CHECK(st.districtNamesDrawn > 5);
                    saveShot(d2dCtx.Get(), rt.Get(), "districts_map_farthest");
                    CHECK(st.startDistrictFocus(keys));
                    lookFrom(0.062f);
                    CHECK(st.districtNamesDrawn == 1);
                    st.endProgressFocus();
                    lookFrom(0.5f);
                    CHECK(st.districtNamesDrawn == 0);
                    st.cfg.showDistricts = false;
                    lookFrom(0.062f);
                    CHECK(st.districtNamesDrawn == 0);
                    st.cfg.showDistricts = true;
                    st.nativeMap.active = false;
                    st.padMenuOpen = true;
                    st.padMenuRow = static_cast<int>(lmap::PadRow::District);
                    CHECK(st.startDistrictFocus(keys));
                    ui.render(d2dCtx.Get(), st, icons, tel, 1920.0f, 1080.0f);
                    saveShot(d2dCtx.Get(), rt.Get(), "districts_pad");
                    st.endProgressFocus();
                    st.padMenuOpen = false;
                    st.padMenuRow = 0;
                    st.nativeMap = camBefore;
                    st.menuOpen = true;
                }

                // The file: a marker set right by hand, a place named twice, and no file at all
                const auto file = std::filesystem::temp_directory_path() / "leonidanativemap_districts.txt";
                const auto first = st.data.mapgenie.markers[st.data.districts[keys].markers.front()];
                { std::ofstream(file, std::ios::binary) << "\xEF\xBB\xBF# test\r\nNorth | Port Gellhorn, Grayson\r\nSouth | Key Lento, Grayson\r\n" << first.id << " = North\r\n1 = Nowhere\r\n"; }
                CHECK(st.data.loadDistricts(file) && st.data.districts.size() == 2);
                CHECK(st.data.mapgenie.markers[st.data.districts[1].markers.front()].district == 1);
                for (const auto& m : st.data.mapgenie.markers) if (m.id == first.id) CHECK(m.district == 0);
                std::filesystem::remove(file);
                CHECK(!st.data.loadDistricts(file) && !st.districtsAvailable());
                CHECK((st.padHiddenRows(false) & lmap::padRowBit(lmap::PadRow::District)) != 0);
                draw();
                CHECK(st.menuRows.size() == 6 + 10 + 2 + lmap::kProgressGroups);  // 12, 20 and 3 lines, two to a row  // the goals, whatever the view chosen
                CHECK(st.data.loadDistricts(st.baseDir / "data" / "districts.txt") && st.data.districts.size() == 29);
                st.progressByDistrict = false;
                st.gameProgress = progressBefore;
            }
            st.cfg.hideCollected = hide;

            st.activeTab = lmap::MenuTab::Progress;
            for (const char* lang : {"en", "fr", "ru"}) {
                st.setLanguage(lang);
                st.toastTimer = 0.0;
                st.gameProgress.total = -1.0f;
                st.listScroll = 0.0f;
                draw();
                st.gameProgress.total = 40.717f;
                draw();
                saveShot(d2dCtx.Get(), rt.Get(), std::string("onglet-") + lang + "-1");
                st.listScroll = 1e6f;
                draw();
                saveShot(d2dCtx.Get(), rt.Get(), std::string("onglet-") + lang + "-2");
            }
            st.setLanguage("fr");

            // The 100% filter: the categories of the unfinished lines, saved as any other filter
            {
                auto cat = [&](int cid) -> const lmap::Category& {
                    return st.data.mapgenie.categories[st.data.mapgenie.catIdToIndex.at(cid)];
                };
                CHECK(click(lmap::BTN_TAB_FILTERS) && !st.progressFilterShown());
                CHECK(click(lmap::BTN_PRESET_PROGRESS) && st.progressFilterShown());
                CHECK(cat(29182).enabled && cat(29019).enabled && cat(29167).enabled);
                CHECK(!cat(29149).enabled);                       // Kenton: 5 of 5 in this game
                CHECK(!cat(29036).enabled && !cat(29021).enabled);  // bus stops, ATMs: not in the checklist
                CHECK(fileText() != written);
                for (const char* lang : {"en", "ru", "fr"}) {
                    st.setLanguage(lang);
                    st.toastTimer = 0.0;
                    draw();
                    saveShot(d2dCtx.Get(), rt.Get(), std::string("filtre-100-") + lang);
                }
                const auto kept = st.gameProgress;
                st.gameProgress = {};  // nothing known yet: every line of the checklist
                CHECK(click(lmap::BTN_PRESET_PROGRESS) && cat(29149).enabled);
                st.gameProgress = kept;
                const auto shown = lmap::shownInAll(st);
                st.cfg.source = lmap::MapSource::Gamersky;
                CHECK(click(lmap::BTN_PRESET_PROGRESS) && lmap::shownInAll(st) == shown && !st.progressFilterShown());
                st.cfg.source = lmap::MapSource::MapGenie;
                CHECK(click(lmap::BTN_TAB_PROGRESS));
            }
            CHECK(clickLine("progress.flamingos"));
            saveShot(d2dCtx.Get(), rt.Get(), "onglet-fr-choisi");
            CHECK(clickLine("progress.flamingos"));
            st.toastTimer = 0.0;
            st.gameProgress = {};
            std::printf("[PASS] 100%% tab: figures, one line shown alone, the player's filters back untouched\n");
        }

        st.setLanguage("fr");
        st.activeTab = lmap::MenuTab::Settings;
        draw();
        bool updateButton = false;
        for (const auto& b : st.buttons) updateButton = updateButton || b.id == lmap::BTN_OPEN_RELEASE_PAGE;
        CHECK(updateButton);
        saveShot(d2dCtx.Get(), rt.Get(), "menu-fr-mise-a-jour");
        st.newerVersion.clear();
        draw();
        for (const auto& b : st.buttons) CHECK(b.id != lmap::BTN_OPEN_RELEASE_PAGE);

        st.cfg = oldCfg;
        st.baseDir = oldBase;
        st.data.filtersPath = oldFilters;
        st.iniPath = oldIni;
        st.data.mapgenie.applyPresetCoreCollectibles();
        st.data.gamersky.applyPresetCoreCollectibles();
        std::filesystem::remove_all(tmpDir);
        std::printf("[PASS] Setup guide: every page answered, closed, reopened, drawn in four languages\n");
    }

    {
        // The key that closes the menu is still held at the next look: not a new press
        lmap::KeyPress key;
        CHECK(!key.pressed(false) && key.pressed(true) && !key.pressed(true));
        key.ignoreHeld();  // the menu was open
        CHECK(!key.pressed(true) && !key.pressed(true) && !key.pressed(false) && key.pressed(true));
        key.ignoreHeld();
        CHECK(!key.pressed(false) && key.pressed(true));  // released before the menu closed
        CHECK(!lmap::repeatsWhileHeld('N') && !lmap::repeatsWhileHeld(VK_ESCAPE) && lmap::repeatsWhileHeld(VK_BACK));
        // One press seen by both ways, in either order, counts once; the next press counts again
        lmap::KeyWays ways;
        using W = lmap::KeyWays;
        CHECK(ways.take(W::Own, 1.00) && !ways.take(W::ViceHook, 1.04));
        CHECK(ways.take(W::ViceHook, 2.00) && !ways.take(W::Own, 2.04));
        CHECK(ways.take(W::ViceHook, 2.20) && ways.take(W::Own, 3.00));
        std::printf("[PASS] Menu key: a held key is one press\n");
    }

    {
        auto view = std::make_unique<lmap::OverlayAppState>();
        lmap::InputController input;
        lmap::SharedBridge bridge;
        lmap::PlayerTelemetry player{};
        input.setCallbacks([&](bool open) { view->menuOpen = open; });
        const auto frame = [&](uint64_t tick, bool queued) {
            player.tickCount = tick;
            bridge.toggleMenuRequested = queued;
            input.updateFrame(*view, bridge, player, nullptr, 96.f, 0.5);
        };
        view->viseFound = true;
        view->nativeMap.active = true;
        frame(30, true);
        CHECK(view->menuOpen);
        frame(30, false);
        input.onKeyDown(*view, bridge, player, view->cfg.menuKey);
        CHECK(!view->menuOpen);
        view->nativeMap.active = false;
        frame(30, false);  // the map closed, but scripts are still paused
        frame(31, true);   // VISE replays the press after the normal debounce expired
        CHECK(!view->menuOpen && !bridge.toggleMenuRequested);
        frame(32, false);
        frame(33, true);   // a fresh gameplay tap still works
        CHECK(view->menuOpen);
        std::puts("[PASS] A replayed map key cannot reopen the menu in gameplay");

        view->gamePaused = true;  // another pause tab, with no map
        frame(34, false);
        input.onKeyDown(*view, bridge, player, view->cfg.menuKey);
        CHECK(!view->menuOpen);
        frame(34, false);
        view->gamePaused = false;
        frame(35, true);
        CHECK(!view->menuOpen && !bridge.toggleMenuRequested);
        frame(36, false);
        frame(37, true);
        CHECK(view->menuOpen);

        // The key can arrive before the first 250 ms of stalled telemetry mark the game paused.
        frame(38, false);
        input.onKeyDown(*view, bridge, player, view->cfg.menuKey);
        CHECK(!view->menuOpen);
        view->gamePaused = true;
        frame(38, false);
        view->gamePaused = false;
        frame(48, true);   // the overlay missed the first few resumed ticks
        CHECK(!view->menuOpen && !bridge.toggleMenuRequested);
        frame(49, true);
        CHECK(view->menuOpen);
        std::puts("[PASS] Leaving any pause tab drains the delayed VISE menu key once");

        view->viseFound = false;
        view->gamePaused = true;
        frame(50, false);
        input.onKeyDown(*view, bridge, player, view->cfg.menuKey);
        CHECK(!view->menuOpen);
        view->gamePaused = false;
        frame(51, true);
        CHECK(view->menuOpen);
        std::puts("[PASS] The pause replay guard leaves standalone ViceHook input alone");
    }

    {
        // The game's own map cursor, moved by a keyboard and mouse mod (TrueKeys) while Windows' is hidden or held
        lmap::NativeMapSnapshot mapSnap;
        mapSnap.active = true;
        mapSnap.vpW = 3840.0f;
        mapSnap.vpH = 2160.0f;
        float x = -1.0f, y = -1.0f;
        CHECK(!lmap::steeredMapCursor(mapSnap, false, 1920.0f, 1080.0f, x, y));  // never set by the game
        mapSnap.cursorX = 1920.0f;
        mapSnap.cursorY = 1080.0f;
        CHECK(!lmap::steeredMapCursor(mapSnap, false, 1920.0f, 1080.0f, x, y));  // in the centre: a controller
        mapSnap.cursorX = 960.0f;
        mapSnap.cursorY = 1620.0f;
        CHECK(lmap::steeredMapCursor(mapSnap, false, 1920.0f, 1080.0f, x, y));
        CHECK(std::fabs(x - 480.0f) < 0.01f && std::fabs(y - 810.0f) < 0.01f);
        CHECK(!lmap::steeredMapCursor(mapSnap, true, 1920.0f, 1080.0f, x, y));  // Windows' cursor works: as before
        for (float bad : {-5.0f, 9000.0f, std::numeric_limits<float>::quiet_NaN()}) {
            mapSnap.cursorX = bad;
            CHECK(!lmap::steeredMapCursor(mapSnap, false, 1920.0f, 1080.0f, x, y));
        }
        // Windows' cursor: shown and free, hidden, shown without a picture, held in the centre
        const RECT screen{0, 0, 2560, 1440}, pin{1280, 720, 1281, 721};
        CHECK(lmap::windowsCursorUsable(true, true, screen));
        CHECK(!lmap::windowsCursorUsable(false, true, screen) && !lmap::windowsCursorUsable(true, false, screen));
        CHECK(!lmap::windowsCursorUsable(true, true, pin));
        // The controller pans the map while the game's cursor stays where the mouse left it, off the centre
        // (Windows' cursor hidden): the selector is followed, not that old place
        {
            using lmap::MapPointer;
            bool pad = false;
            CHECK(lmap::chooseMapPointer(pad, false, true, false, false) == MapPointer::GameCursor && !pad);
            CHECK(lmap::chooseMapPointer(pad, false, true, false, true) == MapPointer::PadSelector && pad);
            CHECK(lmap::chooseMapPointer(pad, false, true, false, false) == MapPointer::PadSelector);  // map at rest
            CHECK(lmap::chooseMapPointer(pad, false, true, true, true) == MapPointer::GameCursor && !pad);  // a mouse drag
            pad = true;
            CHECK(lmap::chooseMapPointer(pad, true, false, false, true) == MapPointer::Windows && !pad);
            CHECK(lmap::chooseMapPointer(pad, false, false, false, true) == MapPointer::PadSelector && pad);
            pad = false;
            CHECK(lmap::chooseMapPointer(pad, false, false, false, false) == MapPointer::Windows);
        }
        // A blip the game drew above its place on the tilted map: found from the selector on it
        {
            lmap::NativeMapSnapshot tilt;
            tilt.active = true;
            tilt.vpW = 1920.0f;
            tilt.vpH = 1080.0f;
            tilt.fullComposite.c[0][0] = 1.0f;   // x: to the right
            tilt.fullComposite.c[3][0] = 960.0f;
            tilt.fullComposite.c[1][1] = -1.0f;  // y: up the screen
            tilt.fullComposite.c[2][1] = -0.5f;  // height: up the screen too, half as fast
            tilt.fullComposite.c[3][1] = 540.0f;
            tilt.fullComposite.c[3][3] = 1.0f;
            const std::vector<std::pair<double, double>> spots{{-300.0, 0.0}, {100.0, 0.0}};
            float h = 0.0f;
            CHECK(lmap::pickRaisedSpot(tilt, 1920.0f, 1080.0f, 1060.0f, 500.0f, spots, 30.0f, 150.0f, 18.0f, &h) == 1);
            CHECK(std::fabs(h - 80.0f) < 1.0f);
            CHECK(lmap::pickRaisedSpot(tilt, 1920.0f, 1080.0f, 1100.0f, 500.0f, spots, 30.0f, 150.0f, 18.0f) == -1);  // beside
            CHECK(lmap::pickRaisedSpot(tilt, 1920.0f, 1080.0f, 1060.0f, 620.0f, spots, 30.0f, 150.0f, 18.0f) == -1);  // far below
            CHECK(lmap::pickRaisedSpot(tilt, 1920.0f, 1080.0f, 1060.0f, 500.0f, {}, 30.0f, 150.0f, 18.0f) == -1);
            // Two in the same line: the nearest place wins, whatever the order
            const std::vector<std::pair<double, double>> line{{100.0, -100.0}, {100.0, 0.0}};
            CHECK(lmap::pickRaisedSpot(tilt, 1920.0f, 1080.0f, 1060.0f, 520.0f, line, 30.0f, 150.0f, 18.0f, &h) == 1);
            CHECK(std::fabs(h - 40.0f) < 1.0f);

            auto view = std::make_unique<lmap::OverlayAppState>();
            view->nativeMap = tilt;
            view->viewW = 1920;
            view->viewH = 1080;
            view->mouseX = 1060;
            view->mouseY = 500;
            std::vector<lmap::SharedBridge::GamePin> pins(1994, {1, -300, 0});
            pins.back() = {2, 100, 0};
            view->setGamePins(pins);
            lmap::RaisedSpotCache cache;
            CHECK(!cache.matches(*view, view->mouseX, view->mouseY));
            CHECK(cache.pick(*view, view->mouseX, view->mouseY, h) == 1993 && std::fabs(h - 80.0f) < 1.0f);
            // Same tilted camera and stationary cursor across a live renderer switch.
            view->liveWorld = true;
            view->cfg.nativeMapPins = true;
            CHECK(!cache.matches(*view, view->mouseX, view->mouseY) && cache.pick(*view, view->mouseX, view->mouseY, h) == 1993 && std::fabs(h - 43.28f) < .1f);
            view->cfg.nativeMapPins = false;
            CHECK(!cache.matches(*view, view->mouseX, view->mouseY) && cache.pick(*view, view->mouseX, view->mouseY, h) == 1993 && std::fabs(h - 80.f) < .1f);
            float pinX = 0, pinY = 0;
            view->nativeMap.zPlane = 40;
            CHECK(view->projectPausePin(100, 0, pinX, pinY) && pinX == 1060 && pinY == 520);
            view->nativeMap.zPlane = 0;
            for (int i = 0; i < 250; ++i) {
                h = 0;
                CHECK(cache.matches(*view, view->mouseX, view->mouseY) && cache.pick(*view, view->mouseX, view->mouseY, h) == 1993 && std::fabs(h - 80.0f) < 1.0f);
            }
            view->mouseX += 40;
            CHECK(!cache.matches(*view, view->mouseX, view->mouseY) && cache.pick(*view, view->mouseX, view->mouseY, h) == -1 && cache.matches(*view, view->mouseX, view->mouseY));
            view->nativeMap.fullComposite.c[3][0] += 40;
            CHECK(!cache.matches(*view, view->mouseX, view->mouseY) && cache.pick(*view, view->mouseX, view->mouseY, h) == 1993);
            view->nativeMap.zPlane = 40;
            CHECK(!cache.matches(*view, view->mouseX, view->mouseY) && cache.pick(*view, view->mouseX, view->mouseY, h) == 1993 && std::fabs(h - 40.0f) < 1.0f);
            view->viewW /= 2;
            CHECK(!cache.matches(*view, view->mouseX, view->mouseY) && cache.pick(*view, view->mouseX, view->mouseY, h) == -1);
            view->nativeMap.vpW /= 2;
            CHECK(!cache.matches(*view, view->mouseX, view->mouseY) && cache.pick(*view, view->mouseX, view->mouseY, h) == 1993);
            std::swap(pins.front(), pins.back());
            view->setGamePins(pins);
            CHECK(!cache.matches(*view, view->mouseX, view->mouseY) && cache.pick(*view, view->mouseX, view->mouseY, h) == 0);
            view->setGamePins({});
            CHECK(!cache.matches(*view, view->mouseX, view->mouseY) && cache.pick(*view, view->mouseX, view->mouseY, h) == -1);
            std::printf("[PASS] Raised blip picks reuse stationary hits and misses until projection, cursor or pins change\n");
        }
        std::printf("[PASS] Map cursor of the game: followed only when it is the one the mouse moves\n");
    }

    {
        // Read where the game keeps it, and kept up to date on a still map. A pretend game, in memory.
        constexpr size_t kImage = 0x9900000;
        auto* base = static_cast<uint8_t*>(VirtualAlloc(nullptr, kImage, MEM_RESERVE, PAGE_READWRITE));
        auto* heap = static_cast<uint8_t*>(VirtualAlloc(nullptr, 0x40000, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE));
        CHECK(base && heap);
        auto page = [&](size_t rva) { return VirtualAlloc(base + rva, 0x1000, MEM_COMMIT, PAGE_READWRITE) != nullptr; };
        CHECK(page(0) && page(0x74FC000) && page(0x7F00000) && page(0x22DA000));
        CHECK(page(0x98F8000));
        auto put = [](uint8_t* at, auto value) { std::memcpy(at, &value, sizeof(value)); };
        auto* dos = reinterpret_cast<IMAGE_DOS_HEADER*>(base);
        dos->e_magic = IMAGE_DOS_SIGNATURE;
        dos->e_lfanew = 0x80;
        auto* nt = reinterpret_cast<IMAGE_NT_HEADERS64*>(base + 0x80);
        nt->Signature = IMAGE_NT_SIGNATURE;
        nt->OptionalHeader.SizeOfImage = kImage;
        const uint8_t prologue[8] = {0x56, 0x48, 0x83, 0xEC, 0x30, 0x48, 0x89, 0xCE};
        std::memcpy(base + 0x22DA8C0, prologue, 8);
        uint8_t *mgr = heap, *hub = heap + 0x1000, *buckets = heap + 0x1100, *entry = heap + 0x1200,
                *cam = heap + 0x2000, *vp = heap + 0x4000;
        put(base + 0x74FC260, mgr);
        put(mgr + 0x40D, uint8_t{1});
        put(base + 0x7F00518, hub);
        put(hub + 0x28, uint32_t{1});
        put(hub + 0x20, buckets);
        put(buckets, entry);
        put(entry, uint32_t{0x23});
        put(entry + 8, cam + 0x2B0);
        put(cam, cam);
        put(cam + 0x153, uint8_t{1});
        put(cam + 0x155, uint8_t{1});
        put(cam + 0x1C0, vp);
        put(vp + 0x1ABF4, uint8_t{1});
        put(vp + 0x19A44, 1920.0f);
        put(vp + 0x19A48, 1080.0f);
        put(vp + 0x19A58, 700.0f);
        put(vp + 0x19A5C, 300.0f);
        lmap::NativeMapCamReader reader;
        reader.init(base, lmap::kKnownGameBuild);
        lmap::NativeMapSnapshot mapSnap;
        CHECK(reader.pollSynced(10.0, 40, mapSnap) && mapSnap.active);
        CHECK(mapSnap.vpW == 1920.0f && mapSnap.cursorX == 700.0f && mapSnap.cursorY == 300.0f);
        put(vp + 0x19A58, 900.0f);  // the map does not move, the cursor does
        CHECK(reader.pollSynced(10.01, 40, mapSnap) && mapSnap.cursorX == 900.0f);

        // The same category stays selected through both Back presses. The
        // second press changes only the backdrop, even on a stationary map.
        auto* panel = heap + 0x30000;
        auto* controls = heap + 0x31000;
        auto* backdrop = heap + 0x32000;
        put(cam + 0x70, panel);
        put(panel, base + 0x63112E0);
        put(panel + 0x16C, 4u);
        put(panel + 0x170, panel + 0x200);
        put(panel + 0x200, cam);
        put(panel + 0x208, controls);
        put(controls, base + 0x61A16D0);
        put(controls + 0x70, panel);
        put(controls + 0x16C, 5u);
        put(controls + 0x170, controls + 0x200);
        put(controls + 0x200, backdrop);
        put(backdrop, base + 0x61A0F90);
        put(backdrop + 0x70, controls);
        put(base + 0x98F8050, 10u);
        const auto menu = [&](unsigned depth, uint8_t visible, bool expanded) {
            put(base + 0x98F8054, depth);
            put(backdrop + 0x155, visible);
            auto mask = lmap::PauseMapMask::layout(3840, 2160, reader.filterMenuExpanded(), kCompactMenu);
            return mask.contains(865, 530) == expanded && mask.contains(1905, 114) != expanded &&
                   mask.contains(112, 730) && !mask.contains(1088, 530);
        };
        CHECK(menu(1, 0, false));  // icon strip
        CHECK(menu(2, 1, true));   // list item
        CHECK(menu(3, 1, true));   // nested list
        CHECK(menu(2, 1, true));
        CHECK(menu(1, 1, true));   // back to category selection, list still open
        CHECK(menu(1, 0, false));  // back to map, tabs restored
        put(backdrop + 0x70, panel);  // stale child during a rebuild
        CHECK(menu(1, 1, false));
        put(backdrop + 0x70, controls);
        put(panel + 0x16C, 1u);
        CHECK(menu(1, 1, false));
        CHECK(menu(2, 1, true));
        std::puts("[PASS] Level one keeps the full mask until the category panel closes");

        put(panel + 0x16C, 4u);
        put(controls + 0x155, uint8_t{1});
        put(controls + 0x118, 3840.f);
        put(controls + 0x11C, 2160.f);
        auto* nextWidget = heap + 0x33000;
        auto addWidget = [&](uint8_t* parent, unsigned index, size_t type) {
            auto* widget = nextWidget;
            nextWidget += 0x400;
            put(parent + 0x16C, index + 1);
            put(parent + 0x170, parent + 0x200);
            put(parent + 0x200 + index * 8, widget);
            put(widget, base + type);
            put(widget + 0x70, parent);
            put(widget + 0x155, uint8_t{1});
            put(widget + 0x108, 1.f);
            put(widget + 0x10C, 1.f);
            return widget;
        };
        auto* mission = addWidget(controls, 1, 0x6312440);
        auto* missionRow = addWidget(mission, 0, 0x6310470);
        auto* missionGrid = addWidget(missionRow, 0, 0x63100A0);
        auto* missionBg = addWidget(missionGrid, 0, 0x61A0F90);
        put(missionGrid + 0x155, uint8_t{0});
        // The narrow background is a separate widget from both the icon list
        // and the full-height filter backdrop. Its edges can change at depth one.
        auto* categories = addWidget(controls, 2, 0x6312440);
        auto* categoryRow = addWidget(categories, 0, 0x6310470);
        auto* categoryGrid = addWidget(categoryRow, 0, 0x63100A0);
        auto* columns = addWidget(categoryGrid, 1, 0x63100A0);
        auto* column = addWidget(columns, 0, 0x6310470);
        auto* columnBg = addWidget(column, 0, 0x61A0F90);
        put(base + 0x98F8054, 1u);
        put(backdrop + 0x155, uint8_t{0});
        put(columnBg + 0x118, 148.f);
        put(columnBg + 0x11C, 1024.f);
        put(columnBg + 0x120, 38.f);
        put(columnBg + 0x124, 220.f);
        const auto nine = reader.panelBounds();
        CHECK(!reader.filterMenuExpanded() && nine == kCompactMenu);
        const auto compact = lmap::PauseMapMask::layout(3840, 2160, false, nine);
        CHECK(compact.contains(186, 1244) && !compact.contains(186, 1245));

        // Simulate ten rows on a 32:9 canvas with a 5120 x 1440 output.
        // The extra row is 112 UI pixels high at a canvas height of 2160.
        put(controls + 0x118, 7680.f);
        const auto nineWide = reader.panelBounds();
        CHECK(!lmap::PauseMapMask::layout(5120, 1440, false, nineWide).contains(75, 868));
        put(columnBg + 0x11C, 1136.f);
        const auto ten = reader.panelBounds();
        CHECK(ten != nineWide);
        const auto ultra = lmap::PauseMapMask::layout(5120, 1440, false, ten);
        CHECK(ultra.contains(75, 868) && ultra.contains(124, 904));
        CHECK(!ultra.contains(75, 905) && !ultra.contains(125, 868));
        // Same canvas, arbitrary size and placement, including nested scaling.
        put(categoryRow + 0x108, 0.5f);
        put(column + 0x10C, 0.75f);
        put(columnBg + 0x120, 72.f);
        put(columnBg + 0x11C, 800.f);
        const auto scaled = lmap::PauseMapMask::layout(7680, 2160, false, reader.panelBounds());
        CHECK(scaled.contains(72, 220) && scaled.contains(146, 820));
        CHECK(!scaled.contains(71, 220) && !scaled.contains(147, 820) && !scaled.contains(72, 821));
        put(columnBg + 0x11C, std::nanf(""));
        CHECK(reader.panelBounds() == lmap::MapPanels{});
        put(columnBg + 0x11C, 1024.f);
        put(columnBg + 0x70, columns);
        CHECK(reader.panelBounds() == lmap::MapPanels{});
        put(columnBg + 0x70, column);
        put(columnBg + 0x155, uint8_t{0});
        CHECK(reader.panelBounds() == lmap::MapPanels{});
        put(controls + 0x118, 3840.f);
        std::puts("[PASS] Compact category column follows visible widget bounds at 4K and 5120 x 1440");

        auto* container = addWidget(controls, 3, 0x6312440);
        auto* row = addWidget(container, 0, 0x6310470);
        auto* grid = addWidget(row, 0, 0x63100A0);
        auto* content = addWidget(grid, 0, 0x63100A0);
        auto* card = addWidget(content, 0, 0x6310470);
        auto* body = addWidget(card, 0, 0x63100A0);
        auto* cardBg = addWidget(body, 0, 0x61A0F90);
        auto* prompt = addWidget(content, 1, 0x631AD00);
        auto* button = addWidget(prompt, 0, 0x619D8F0);
        auto* promptText = addWidget(prompt, 1, 0x61A2C90);
        put(prompt + 0x155, uint8_t{0});
        auto* label = addWidget(content, 3, 0x63100A0);
        auto* labelBg = addWidget(label, 0, 0x61A0F90);
        // Vary all four edges without moving the map. Scale the output to
        // a different size from both the camera viewport and the UI canvas.
        for (auto* bg : {labelBg, cardBg}) {
            put(label + 0x155, uint8_t(bg == labelBg));
            put(card + 0x155, uint8_t(bg == cardBg));
            for (int i = 0; i < 128; ++i) {
                const float step = i + (bg == labelBg ? 0.f : 0.5f);
                const float x = 2000.f + step, y = 1000.f - 3*step;
                const float w = 250.f + 5*step, h = 150.f + 7*step;
                put(bg + 0x118, w);
                put(bg + 0x11C, h);
                put(bg + 0x120, x);
                put(bg + 0x124, y);
                const auto mask = lmap::PauseMapMask::layout(2560, 1440, true, reader.panelBounds());
                const auto hit = [&](float px, float py) { return mask.contains(px / 1.5f, py / 1.5f); };
                CHECK(hit(x+1, y+1) && hit(x+w-1, y+h-1));
                CHECK(!hit(x-1, y+1) && !hit(x+1, y-1) && !hit(x+w+1, y+1) && !hit(x+1, y+h+1));
            }
        }
        put(cardBg + 0x155, uint8_t{0});  // retained geometry after dismissal
        CHECK(reader.panelBounds() == lmap::MapPanels{});
        put(cardBg + 0x155, uint8_t{1});
        put(cardBg + 0x118, std::nanf(""));
        CHECK(reader.panelBounds() == lmap::MapPanels{});
        std::puts("[PASS] Floating descriptions follow 256 different rectangles and release hidden or invalid boxes");

        // Abismo Key, 4K. The checklist is scaled. The hover card includes
        // a separate title band above the text and follows its own anchor.
        put(missionGrid + 0x155, uint8_t{1});
        put(missionRow + 0x108, 0.97142857f);
        put(missionRow + 0x10C, 0.97142857f);
        put(missionBg + 0x118, 1040.f);
        put(missionBg + 0x11C, 684.f);
        put(missionBg + 0x120, 315.714f);
        put(missionBg + 0x124, 213.714f);
        put(cardBg + 0x118, 1072.f);
        put(cardBg + 0x11C, 750.65f);
        put(cardBg + 0x120, 2060.87f);
        put(cardBg + 0x124, 704.675f);
        put(label + 0x155, uint8_t{1});
        put(labelBg + 0x155, uint8_t{0});  // wrapper still visible
        const auto descriptions = [&] {
            return lmap::PauseMapMask::layout(3840, 2160, false, reader.panelBounds());
        };
        const auto both = descriptions();
        CHECK(both.contains(316, 214) && both.contains(1325, 878));
        CHECK(!both.contains(315, 214) && !both.contains(1327, 780) && !both.contains(600, 879));
        CHECK(both.contains(2061, 705) && both.contains(2300, 760) && both.contains(3132, 1455));
        CHECK(!both.contains(2300, 704) && !both.contains(3133, 760) && !both.contains(2300, 1456));
        CHECK(!both.contains(1650, 780));  // visible map between the two panels

        // Manatee Motel, 4K. The zero-height Invite Lucia row has two visible children.
        put(cardBg + 0x124, 718.025f);
        put(cardBg + 0x11C, 691.95f);
        put(button + 0x118, 64.f);
        put(button + 0x11C, 64.f);
        put(button + 0x120, 2094.87f);
        put(button + 0x124, 1449.975f);
        put(promptText + 0x118, 342.85f);
        put(promptText + 0x11C, 72.65f);
        put(promptText + 0x120, 2176.87f);
        put(promptText + 0x124, 1445.65f);
        put(prompt + 0x155, uint8_t{1});
        const auto invite = descriptions();
        CHECK(invite.contains(2125, 1482) && invite.contains(2300, 1482) && invite.contains(2490, 1482));
        CHECK(!invite.contains(2300, 1425) && !invite.contains(2520, 1482) && !invite.contains(2300, 1519));
        CHECK(invite.contains(2300, 1409) && invite.contains(600, 780));
        put(prompt + 0x155, uint8_t{0});
        CHECK(!descriptions().contains(2300, 1482) && descriptions().contains(2300, 1409));
        put(prompt + 0x155, uint8_t{1});
        put(promptText + 0x70, card);  // stale child
        CHECK(!descriptions().contains(2300, 1482) && descriptions().contains(2300, 1409));
        std::puts("[PASS] Optional Invite partner prompt clips only its own row and releases stale bounds");
        put(card + 0x155, uint8_t{0});
        CHECK(descriptions().contains(600, 780) && !descriptions().contains(2300, 760));
        put(card + 0x155, uint8_t{1});
        put(missionGrid + 0x155, uint8_t{0});
        CHECK(!descriptions().contains(600, 780) && descriptions().contains(2300, 760));
        put(missionGrid + 0x155, uint8_t{1});
        put(missionRow + 0x108, std::nanf(""));
        CHECK(!descriptions().contains(600, 780) && descriptions().contains(2300, 760));
        put(controls + 0x155, uint8_t{0});
        CHECK(reader.panelBounds() == lmap::MapPanels{});
        std::puts("[PASS] Scaled mission checklist and hover title and body clip independently on a stationary map");

        put(vp + 0x1ABF4, uint8_t{0});  // one missed look
        CHECK(reader.pollSynced(10.02, 40, mapSnap) && mapSnap.active && mapSnap.cursorX == 900.0f);

        // 3D pause-map heightmap (mapCam + 0x280): sparse row spans (including negative modular dataOffset on row 0),
        // bilinear sampling, interior flattening (mapCam + 0x3CC), flatZ override (mapCam + 0x48A), and header caching.
        put(vp + 0x1ABF4, uint8_t{1});
        uint8_t *hdr = heap + 0x3000, *rows = heap + 0x3100, *samples = heap + 0x3200;
        // 4x3 grid, cell = 10x10 m, min = (100, 200), z in [-10 .. +245] (zRange = 255 -> 1.0 m per byte!)
        put(hdr + 0x00, uint16_t{4});
        put(hdr + 0x02, uint16_t{3});
        put(hdr + 0x04, 100.0f);
        put(hdr + 0x08, 200.0f);
        put(hdr + 0x0C, -10.0f);
        put(hdr + 0x20, rows);
        put(hdr + 0x30, samples);
        // Row 0: xStart=1, xCount=2, dataOffset=-1 -> samples[0..1] = {20, 40} (z = 10, 30); x=0,3 -> defaultByte=10 (z=0)
        put(rows + 0x00, uint16_t{1}); put(rows + 0x02, uint16_t{2}); put(rows + 0x04, int32_t{-1});
        // Row 1: xStart=1, xCount=2, dataOffset=+1 -> samples[2..3] = {60, 100} (z = 50, 90)
        put(rows + 0x08, uint16_t{1}); put(rows + 0x0A, uint16_t{2}); put(rows + 0x0C, int32_t{1});
        // Row 2: empty ocean row (xCount=0)
        put(rows + 0x10, uint16_t{0}); put(rows + 0x12, uint16_t{0}); put(rows + 0x14, int32_t{0});
        samples[0] = 20; samples[1] = 40; samples[2] = 60; samples[3] = 100;

        uint8_t* sampler = cam + 0x280;
        put(sampler + 0x00, hdr);
        put(sampler + 0x08, 10.0f);
        put(sampler + 0x0C, 10.0f);
        put(sampler + 0x10, 0.1f);
        put(sampler + 0x14, 0.1f);
        put(sampler + 0x20, 255.0f);
        put(sampler + 0x24, uint8_t{10});  // defaultByte=10 -> z = -10 + 255*(10/255) = 0.0f
        put(sampler + 0x28, 0.0f);         // defaultZ = 0.0f
        put(sampler + 0x2C, uint8_t{1});   // ready = 1
        put(cam + 0x300, 120.0f);
        put(cam + 0x304, 210.0f);
        put(cam + 0x308, 42.5f);

        lmap::NativeMapSnapshot hSnap;
        CHECK(reader.poll(hSnap) && hSnap.active && hSnap.heightGrid && hSnap.heightGrid->valid);
        const auto* firstGridPtr = hSnap.heightGrid.get();
        // Exact cell center (x=1, y=0) is wx = 100 + (1 + 0.5)*10 = 115, wy = 200 + 0.5*10 = 205 -> z = 10.0
        float hz = -999.0f;
        CHECK(hSnap.sampleTerrainZ(115.0, 205.0, hz) && std::fabs(hz - 10.0f) < 1e-4f);
        // Midpoint between (1,0)=10, (2,0)=30, (1,1)=50, (2,1)=90 at wx=120, wy=210 -> (10+30+50+90)/4 = 45.0
        CHECK(hSnap.sampleTerrainZ(120.0, 210.0, hz) && std::fabs(hz - 45.0f) < 1e-4f);
        // Sparse span outside [xStart, xStart+xCount) at x=0, y=0 (wx=105, wy=205) -> defaultByte -> z = 0.0
        CHECK(hSnap.sampleTerrainZ(105.0, 205.0, hz) && std::fabs(hz - 0.0f) < 1e-4f);
        // Out of grid bounds -> defaultZ = 0.0
        CHECK(hSnap.sampleTerrainZ(-5000.0, 9000.0, hz) && std::fabs(hz - 0.0f) < 1e-4f);
        // Cached pointer reused across polls while hdrPtr is unchanged
        lmap::NativeMapSnapshot hSnap2;
        CHECK(reader.poll(hSnap2) && hSnap2.heightGrid.get() == firstGridPtr);
        // Interior pause map (mapCam + 0x3CC == 1) flattens to zPlane
        put(cam + 0x3CC, uint8_t{1});
        put(cam + 0x308, 17.5f);
        CHECK(reader.poll(hSnap2) && hSnap2.inInterior && hSnap2.sampleTerrainZ(120.0, 210.0, hz) && std::fabs(hz - 17.5f) < 1e-4f);
        put(cam + 0x3CC, uint8_t{0});
        // Flat Z override (mapCam + 0x48A == 1 -> mapCam + 0x2A8)
        put(cam + 0x48A, uint8_t{1});
        put(cam + 0x2A8, 33.0f);
        CHECK(reader.poll(hSnap2) && hSnap2.hasFlatZ && hSnap2.sampleTerrainZ(120.0, 210.0, hz) && std::fabs(hz - 33.0f) < 1e-4f);
        put(cam + 0x48A, uint8_t{0});

        VirtualFree(heap, 0, MEM_RELEASE);
        VirtualFree(base, 0, MEM_RELEASE);
        std::printf("[PASS] Map cursor & 3D MapHeightGrid (mapCam+0x280): SEH capture, sparse spans, bilinear & interior rules\n");
    }

    // 3D marker elevation resolution, tilted projection vs flat zPlane, hit-testing, calibration & MinimapTarget Z/offset parity
    {
        // 1. Verify baked "wz" and RPF9/engine "exact3d" parsed across real MapGenie & Gamersky datasets
        size_t mgWithWz = 0, gsWithWz = 0, mgExact3d = 0, gsExact3d = 0;
        for (const auto& m : st.data.mapgenie.markers) {
            if (m.hasWz && std::isfinite(m.wz)) ++mgWithWz;
            if (m.exact3d) { CHECK(m.hasWz && std::isfinite(m.wz)); ++mgExact3d; }
        }
        for (const auto& m : st.data.gamersky.markers) {
            if (m.hasWz && std::isfinite(m.wz)) ++gsWithWz;
            if (m.exact3d) { CHECK(m.hasWz && std::isfinite(m.wz)); ++gsExact3d; }
        }
        CHECK(mgWithWz >= 4990 && gsWithWz >= 4640);
        CHECK(mgExact3d >= 4200 && gsExact3d >= 3900);

        // 2. Verify resolveMarkerElevation priority rules
        auto grid = std::make_shared<lmap::MapHeightGrid>();
        grid->gridW = 2; grid->gridH = 2;
        grid->minX = 0.0f; grid->minY = 0.0f; grid->minZ = 0.0f;
        grid->cellW = 10.0f; grid->cellH = 10.0f;
        grid->invCellW = 0.1f; grid->invCellH = 0.1f;
        grid->zRange = 255.0f; grid->defaultByte = 12; grid->defaultZ = 12.0f;
        grid->rows = {{0, 2, 0}, {0, 2, 2}};
        grid->samples = {20, 20, 20, 20};  // uniform terrain gridZ = 20.0 m
        grid->valid = true;

        lmap::Marker mk{};
        mk.wx = 10.0; mk.wy = 10.0;
        mk.hasWz = true; mk.wz = 22.0f;  // street-level baked wz within 4 m of terrain -> gridZ (20.0) wins
        bool known = false;
        CHECK(std::fabs(lmap::resolveMarkerElevation(mk, false, 10.0, 10.0, grid.get(), false, false, 0.0f, 5.0f, &known) - 20.0f) < 1e-4f && known);
        mk.wz = 55.0f;  // rooftop / Base Jump > gridZ + 4 m -> baked rooftop wz (55.0) wins
        CHECK(std::fabs(lmap::resolveMarkerElevation(mk, false, 10.0, 10.0, grid.get(), false, false, 0.0f, 5.0f, &known) - 55.0f) < 1e-4f && known);
        mk.moved = true; mk.oz = 31.5f;  // surveyed oz wins over both rooftop wz and gridZ
        CHECK(std::fabs(lmap::resolveMarkerElevation(mk, false, 10.0, 10.0, grid.get(), false, false, 0.0f, 5.0f, &known) - 31.5f) < 1e-4f && known);
        // Vague search circle: uses terrain gridZ at circle center without leaking exact oz or rooftop wz
        CHECK(std::fabs(lmap::resolveMarkerElevation(mk, true, 10.0, 10.0, grid.get(), false, false, 0.0f, 5.0f, &known) - 20.0f) < 1e-4f && known);
        // Interior pause map: flattens to zPlane fallback (7.0)
        CHECK(std::fabs(lmap::resolveMarkerElevation(mk, false, 10.0, 10.0, grid.get(), true, false, 0.0f, 7.0f, &known) - 7.0f) < 1e-4f && known);
        // Without live grid: falls back to oz / baked wz, then fallbackZ
        mk.moved = false;
        CHECK(std::fabs(lmap::resolveMarkerElevation(mk, false, 10.0, 10.0, nullptr, false, false, 0.0f, 7.0f, &known) - 55.0f) < 1e-4f && known);
        mk.hasWz = false;
        CHECK(std::fabs(lmap::resolveMarkerElevation(mk, false, 10.0, 10.0, nullptr, false, false, 0.0f, 7.0f, &known) - 7.0f) < 1e-4f && !known);

        // 2b. Exact engine 3D (mk.exact3d = true) preserves indoor floor, mid-level deck (< gridZ), mid-air & seafloor (-105 m) over liveGrid
        mk.hasWz = true;
        mk.exact3d = true;
        mk.wz = 148.25f;  // 37th-floor indoor collectible above street gridZ=20
        CHECK(std::fabs(lmap::resolveMarkerElevation(mk, false, 10.0, 10.0, grid.get(), false, false, 0.0f, 5.0f, &known) - 148.25f) < 1e-4f && known);
        mk.wz = 8.5f;     // parking deck / lower floor below gridZ=20 -> exact3d still wins over liveGrid!
        CHECK(std::fabs(lmap::resolveMarkerElevation(mk, false, 10.0, 10.0, grid.get(), false, false, 0.0f, 5.0f, &known) - 8.5f) < 1e-4f && known);
        mk.wz = -105.0f;  // deep seafloor meteorite/doubloon below -100 m -> exact3d wins over water surface gridZ!
        CHECK(std::fabs(lmap::resolveMarkerElevation(mk, false, 10.0, 10.0, grid.get(), false, false, 0.0f, 5.0f, &known) - (-105.0f)) < 1e-4f && known);
        // Vague search circle never leaks exact3d indoor/seafloor height; surveyed oz and interior zPlane still override exact3d
        CHECK(std::fabs(lmap::resolveMarkerElevation(mk, true, 10.0, 10.0, grid.get(), false, false, 0.0f, 5.0f, &known) - 20.0f) < 1e-4f && known);
        CHECK(std::fabs(lmap::resolveMarkerElevation(mk, false, 10.0, 10.0, grid.get(), true, false, 0.0f, 7.0f, &known) - 7.0f) < 1e-4f && known);
        mk.moved = true; mk.oz = 31.5f;
        CHECK(std::fabs(lmap::resolveMarkerElevation(mk, false, 10.0, 10.0, grid.get(), false, false, 0.0f, 5.0f, &known) - 31.5f) < 1e-4f && known);
        mk.moved = false; mk.exact3d = false;

        // 3. Tilted 3D pause-map projection & Direct2D render + mouse hover hit-testing parity
        lmap::NativeMapSnapshot tilt{};
        tilt.active = true;
        tilt.vpW = 1920.0f;
        tilt.vpH = 1080.0f;
        tilt.zPlane = 10.0f;
        tilt.fullComposite.c[0][0] = 1.0f;
        tilt.fullComposite.c[3][0] = 960.0f;
        tilt.fullComposite.c[1][1] = -1.0f;
        tilt.fullComposite.c[2][1] = -0.5f;  // +2 m elevation shifts pin 1 px UP screen
        tilt.fullComposite.c[3][1] = 540.0f;
        tilt.fullComposite.c[3][3] = 1.0f;

        float flatSx = 0.0f, flatSy = 0.0f, elevSx = 0.0f, elevSy = 0.0f;
        CHECK(tilt.projectWorldToDip(100.0, 0.0, 1920.0f, 1080.0f, flatSx, flatSy));
        CHECK(tilt.projectWorldToDip(100.0, 0.0, 90.0, 1920.0f, 1080.0f, elevSx, elevSy));
        CHECK(std::fabs(flatSx - 1060.0f) < 1e-4f && std::fabs(flatSy - 535.0f) < 1e-4f);
        CHECK(std::fabs(elevSx - 1060.0f) < 1e-4f && std::fabs(elevSy - 495.0f) < 1e-4f);  // 40 DIP higher than flat zPlane!

        // Render an elevated marker on the tilted map and confirm visiblePins & hover picking land at (elevSx, elevSy)
        lmap::OverlayAppState tiltSt;
        tiltSt.cfg.source = lmap::MapSource::MapGenie;
        tiltSt.cfg.overlayEnabled = true;
        tiltSt.nativeMap = tilt;
        auto& ds = tiltSt.data.mapgenie;
        ds.loaded = true;
        ds.source = lmap::MapSource::MapGenie;
        lmap::CategoryGroup grp{}; grp.id = 1; grp.name = "G"; grp.wname = L"G"; grp.categoryIndices = {0};
        lmap::Category cat{}; cat.id = 1; cat.name = "C"; cat.wname = L"C"; cat.enabled = true; cat.totalCount = 1;
        ds.groups = {grp};
        ds.categories = {cat};
        ds.catIdToIndex[1] = 0;
        lmap::Marker pin{};
        pin.id = 42; pin.source = lmap::MapSource::MapGenie; pin.catId = 1; pin.catIndex = 0;
        pin.progressKey = "mg:42"; pin.title = "Roof Pin"; pin.wtitle = L"Roof Pin";
        pin.tx = 0.5; pin.ty = 0.5; pin.wx = 100.0; pin.wy = 0.0; pin.ox = 100.0; pin.oy = 0.0;
        pin.wz = 90.0f; pin.hasWz = true;
        ds.markers = {pin};
        ds.buildWorldGrid();

        ui.render(d2dCtx.Get(), tiltSt, icons, tel, 1920.0f, 1080.0f);
        CHECK(tiltSt.visiblePins.size() == 1);
        CHECK(std::fabs(tiltSt.visiblePins[0].sx - 1060.0f) < 1e-3f && std::fabs(tiltSt.visiblePins[0].sy - 495.0f) < 1e-3f);

        lmap::InputController tiltInput;
        tiltInput.onMouseMove(tiltSt, 1060.0f, 535.0f);  // old flat-zPlane spot (40 DIP below true 3D spot): NOT hovered!
        CHECK(!tiltSt.hoveredMarker.valid());
        tiltInput.onMouseMove(tiltSt, 1060.0f, 495.0f);  // true 3D projected spot: hovered!
        CHECK(tiltSt.hoveredMarker == (lmap::MarkerRef{lmap::MapSource::MapGenie, 0}));

        // The game draws the icons: at the same height, whatever the ground under the map's centre. They all
        // rose and sank with it (seen in game around Wild Hog Point's airport).
        {
            const uint64_t roofId = std::hash<std::string>{}(ds.markers[0].progressKey);
            tiltSt.liveWorld = tiltSt.cfg.nativeMapPins = true;
            const float lift = tiltSt.pausePinLift();
            tiltSt.setGamePins({{roofId, 100.0f, 0.0f}});
            tiltSt.resolvePauseHeights();
            CHECK(tiltSt.pauseHeights.at(roofId) == 90.0f && tiltSt.gameBlipSpotZ(0) == 90.0);
            float px = 0.0f, py = 0.0f;
            for (float centre : {10.0f, 200.0f, -5.0f}) {
                tiltSt.nativeMap.zPlane = centre;
                CHECK(tiltSt.projectPausePin(ds.markers[0], px, py) && std::fabs(py - (495.0f - lift)) < 1e-3f);
                lmap::RaisedSpotCache raised;
                float up = 0.0f;
                CHECK(raised.pick(tiltSt, 1060.0f, 475.0f - lift, up) == 0 && std::fabs(up - 40.0f) < 1.0f);
            }
            // Its ground is not known: the sea's height, not the centre's
            ds.markers[0].hasWz = false;
            tiltSt.nativeMap.zPlane = 200.0f;
            CHECK(tiltSt.projectPausePin(ds.markers[0], px, py) && std::fabs(py - (540.0f - lift)) < 1e-3f);
            ds.markers[0].hasWz = true;
            // An interior is a floor plan: all on its plane, and the heights outside are not lost
            tiltSt.nativeMap.inInterior = true;
            tiltSt.resolvePauseHeights();
            CHECK(tiltSt.pausePlane() == 200.0f && tiltSt.gameBlipSpotZ(0) == 200.0 && tiltSt.pauseHeights.at(roofId) == 90.0f);
            CHECK(tiltSt.projectPausePin(ds.markers[0], px, py) && std::fabs(py - (440.0f - lift)) < 1e-3f);
            tiltSt.nativeMap.inInterior = false;
            CHECK(!tiltSt.pausePlane() && tiltSt.gameBlipSpotZ(0) == 90.0);
            tiltSt.nativeMap.zPlane = 10.0f;
            tiltSt.liveWorld = tiltSt.cfg.nativeMapPins = false;
            tiltSt.pauseHeights.clear();
            tiltSt.setGamePins({});
            std::puts("[PASS] Game icons keep their own height while the map's centre goes up and down");
        }

        // At the bottom of the sea: drawn at the surface, which is what the map shows, as the game does with
        // its own blips (seen in game on Burg Facility 3, 30 m deep). Below the ground: on the ground.
        lmap::Marker sunk = pin;
        sunk.exact3d = true;
        sunk.wz = -30.0f;
        CHECK(std::fabs(tiltSt.resolveMarkerMapZ(sunk, 100.0, 0.0)) < 1e-4f);
        tiltSt.nativeMap.heightGrid = grid;
        CHECK(std::fabs(tiltSt.resolveMarkerMapZ(sunk, 10.0, 10.0) - 20.0f) < 1e-4f);
        // The blips and the minimap follow the same rule
        CHECK(std::fabs(tiltSt.resolveMarkerWorldZ(sunk, 10.0, 10.0, nullptr)) < 1e-4f);
        CHECK(std::fabs(tiltSt.resolveMarkerWorldZ(sunk, 10.0, 10.0, grid.get()) - 20.0f) < 1e-4f);
        sunk.wz = 90.0f;
        CHECK(std::fabs(tiltSt.resolveMarkerWorldZ(sunk, 10.0, 10.0, grid.get()) - 90.0f) < 1e-4f);
        CHECK(std::fabs(tiltSt.resolveMarkerMapZ(sunk, 10.0, 10.0) - 90.0f) < 1e-4f);
        tiltSt.gameBlipSpots = {{10.0, 10.0}};
        tiltSt.gameBlipSpotZs = {-30.0f};
        CHECK(std::fabs(tiltSt.gameBlipSpotZ(0) - 20.0) < 1e-4);
        tiltSt.gameBlipSpots.clear();
        tiltSt.gameBlipSpotZs.clear();
        tiltSt.nativeMap.heightGrid.reset();

        // 4. underGameBlip + offsetWx/offsetWy + setGamePins(gameBlipSpotZs) + pickRaisedSpot(baseZs) + MinimapTarget wz parity
        tiltSt.cfg.offsetWx = 25.0;
        tiltSt.cfg.offsetWy = -15.0;
        const uint64_t pinMarkerId = std::hash<std::string>{}(ds.markers[0].progressKey);
        tiltSt.gameBlipTargetZs[pinMarkerId] = 90.0f;
        tiltSt.setGamePins({{pinMarkerId, 125.0f, -15.0f}});
        CHECK(tiltSt.underGameBlip(ds.markers[0]));
        CHECK(tiltSt.gameBlipSpotZs.size() == 1 && std::fabs(tiltSt.gameBlipSpotZs[0] - 90.0f) < 1e-4f);
        float raisedH = 0.0f;
        // Blip lifted 40 m above its baseZ=90 (total Z=130 -> sy = 540 - (-15) - 0.5*130 = 490; sx = 960 + 125 = 1085)
        CHECK(lmap::pickRaisedSpot(tilt, 1920.0f, 1080.0f, 1085.0f, 490.0f,
                                   tiltSt.gameBlipSpots, 30.0f, 150.0f, 18.0f, &raisedH, &tiltSt.gameBlipSpotZs) == 0);
        CHECK(std::fabs(raisedH - 40.0f) < 1.0f);

        lmap::SharedBridge::MinimapTarget mt;
        mt.wx = 125.0; mt.wy = -15.0;
        mt.wz = tiltSt.resolveMarkerWorldZ(ds.markers[0], mt.wx, mt.wy, nullptr, 0.0f, &mt.hasWz);
        CHECK(mt.hasWz && std::fabs(mt.wz - 90.0f) < 1e-4f);

        // 5. Runtime Config::cal recomputation (applyCalibration) & exact3d JSON parsing
        lmap::Marker exactPin = pin;
        exactPin.id = 43; exactPin.progressKey = "mg:43";
        exactPin.wx = -512.345; exactPin.wy = 234.567; exactPin.ox = exactPin.wx; exactPin.oy = exactPin.wy;
        exactPin.wz = -92.5f; exactPin.hasWz = true; exactPin.exact3d = true;
        ds.markers.push_back(exactPin);
        ds.buildWorldGrid();

        lmap::Calibration customCal{};
        CHECK(customCal.isDefault());
        tiltSt.data.applyCalibration(customCal);
        CHECK(std::fabs(ds.markers[0].wx - 100.0) < 1e-6);
        CHECK(std::fabs(ds.markers[1].wx - (-512.345)) < 1e-6 && std::fabs(ds.markers[1].wy - 234.567) < 1e-6);
        customCal.bx += 0.0030496009474;  // shifts tile->world X by -100 m on non-exact3d web-tile markers only
        CHECK(!customCal.isDefault());
        double expectWx = 0.0, expectWy = 0.0;
        customCal.tile01ToWorld(0.5, 0.5, expectWx, expectWy);
        const uint64_t revBeforeCal = tiltSt.data.collectionRevision;
        tiltSt.data.applyCalibration(customCal);
        CHECK(tiltSt.data.collectionRevision == revBeforeCal + 1);
        CHECK(std::fabs(ds.markers[0].wx - expectWx) < 1e-4 && std::fabs(ds.markers[0].wy - expectWy) < 1e-4);
        CHECK(std::fabs(ds.markers[1].wx - (-512.345)) < 1e-6 && std::fabs(ds.markers[1].wy - 234.567) < 1e-6);

        // MinimapTarget wz of an exact3d seafloor marker (-92.5 m): the surface the map shows (20.0 m here)
        lmap::SharedBridge::MinimapTarget mtExact;
        mtExact.wx = 10.0; mtExact.wy = 10.0;
        mtExact.wz = tiltSt.resolveMarkerWorldZ(ds.markers[1], mtExact.wx, mtExact.wy, grid.get(), 0.0f, &mtExact.hasWz);
        CHECK(mtExact.hasWz && std::fabs(mtExact.wz - 20.0f) < 1e-4f);

        // Skyscraper blip lifted +240 m above a low-floor exact3d pin (baseZ=5 -> Z=245 -> sy = 540 - 0 - 0.5*245 = 417.5; sx = 960 + 100 = 1060)
        std::vector<std::pair<double, double>> tallSpots = {{100.0, 0.0}};
        std::vector<float> tallBaseZs = {5.0f};
        float tallH = 0.0f;
        CHECK(lmap::pickRaisedSpot(tilt, 1920.0f, 1080.0f, 1060.0f, 417.5f,
                                   tallSpots, 60.0f, 320.0f, 18.0f, &tallH, &tallBaseZs) == 0);
        CHECK(std::fabs(tallH - 240.0f) < 1.0f);

        // Dataset::loadFromJson parses optional "exact3d": true / false
        {
            const auto tmpJson = std::filesystem::temp_directory_path() / "leonida_exact3d_parse_test.json";
            {
                std::ofstream jf(tmpJson, std::ios::binary);
                jf << "{\"groups\":[{\"id\":1,\"name\":\"G\",\"color\":\"38e8ff\",\"categories\":[{\"id\":10,\"name\":\"C\",\"color\":\"38e8ff\",\"iconRect\":[0,0,16,16]}]}],"
                   << "\"regions\":[],\"markers\":["
                   << "{\"id\":1,\"catId\":10,\"title\":\"Exact\",\"desc\":\"\",\"tx\":0.5,\"ty\":0.5,\"wx\":-123.45,\"wy\":678.9,\"wz\":145.5,\"exact3d\":true},"
                   << "{\"id\":2,\"catId\":10,\"title\":\"Baked\",\"desc\":\"\",\"tx\":0.5,\"ty\":0.5,\"wx\":10.0,\"wy\":20.0,\"wz\":3.2}"
                   << "]}\n";
            }
            lmap::ProgressStore emptyProg;
            lmap::Dataset parsedDs;
            CHECK(parsedDs.loadFromJson(tmpJson, lmap::MapSource::MapGenie, emptyProg));
            CHECK(parsedDs.markers.size() == 2);
            CHECK(parsedDs.markers[0].exact3d && parsedDs.markers[0].hasWz && std::fabs(parsedDs.markers[0].wz - 145.5f) < 1e-4f);
            CHECK(!parsedDs.markers[1].exact3d && parsedDs.markers[1].hasWz && std::fabs(parsedDs.markers[1].wz - 3.2f) < 1e-4f);
            // A position off any map is left out (it would size the search grid); the others stay, and are found
            {
                std::ofstream jf(tmpJson, std::ios::binary);
                jf << "{\"markers\":[{\"id\":1,\"tx\":0.5,\"ty\":0.5,\"wx\":1e12,\"wy\":0},{\"id\":2,\"tx\":0.5,\"ty\":0.5,\"wx\":0,\"wy\":-1e999},"
                   << "{\"id\":3,\"tx\":1e300,\"ty\":0.5,\"wx\":0,\"wy\":0},{\"id\":4,\"tx\":0.5,\"ty\":0.5,\"wx\":-10800,\"wy\":9400}]}";
            }
            CHECK(parsedDs.loadFromJson(tmpJson, lmap::MapSource::MapGenie, emptyProg) && parsedDs.markers.size() == 1);
            std::vector<int> around;
            parsedDs.queryWorldRect(-10900, 9300, -10700, 9500, around);
            CHECK(parsedDs.markers[0].id == 4 && around.size() == 1 && parsedDs.worldGridW == 1 && parsedDs.worldGridH == 1);
            // A damaged file that only opens brackets is refused, without using up the stack; real depths are read
            lmap::Json deep;
            CHECK(!lmap::Json::parse(std::string(2000000, '['), deep));
            std::string objects;
            for (int i = 0; i < 500000; ++i) objects += "{\"a\":";
            CHECK(!lmap::Json::parse(objects, deep));
            CHECK(lmap::Json::parse(std::string(40, '[') + "1" + std::string(40, ']'), deep) && deep.isArray());
            std::filesystem::remove(tmpJson);
        }

        std::printf("[PASS] 3D marker elevation: baked wz, priority rules, tilted D2D projection/hit-test, blip Z/offset & calibration\n");
    }

    // Path-3 Safe Runtime 3D Auto-Correction: ABI alignment/slots, per-channel clamping, underwater Z guard, twin mirror & save-reload reset
    {
        static_assert(alignof(vh::AlignedVector3) >= 16 && sizeof(vh::AlignedVector3) == 16);
        vh::AlignedVector3 stackAligned{};
        CHECK((reinterpret_cast<uintptr_t>(&stackAligned) & 0xFu) == 0u);

        // 1. Verify ViceHook native wrapper ABI slots, 16-byte vmovaps pointer alignment, 64-bit model hash, and 0ull padding slot
        {
            static uint64_t lastNativeId = 0;
            static std::vector<uint64_t> pushedSlots;
            static uint64_t retSlots[2] = {0, 0};
            static bool abiOk = true;
            abiOk = true;
            const vh::Api savedApi = vh::api();
            vh::api().nativeInit = +[](uint64_t id) { lastNativeId = id; pushedSlots.clear(); };
            vh::api().nativePush64 = +[](uint64_t v) { pushedSlots.push_back(v); };
            vh::api().nativeCall = +[]() -> uint64_t* {
                if (lastNativeId == vh::natives::ID_COLLECTABLE_GET_DATA_GUID && pushedSlots.size() == 3) {
                    abiOk = abiOk && ((pushedSlots[2] & 0xFu) == 0u);
                    auto* outG = reinterpret_cast<vh::AlignedEntity*>(pushedSlots[2]);
                    outG->a = 0x1122334455667788ull;
                    outG->b = 0x99AABBCCDDEEFF00ull;
                    retSlots[0] = 1;
                } else if (lastNativeId == vh::natives::ID_GET_PROP_WORLD_POSITION && pushedSlots.size() == 3) {
                    abiOk = abiOk && ((pushedSlots[2] & 0xFu) == 0u);  // MANDATORY 16B alignment for vmovaps [rsi], xmm0!
                    auto* outP = reinterpret_cast<vh::AlignedVector3*>(pushedSlots[2]);
                    outP->x = -510.25f; outP->y = 220.5f; outP->z = 14.75f;
                    retSlots[0] = 1;
                } else if (lastNativeId == vh::natives::ID_COLLECTABLE_GET_SPAWN_MODEL && pushedSlots.size() == 1) {
                    retSlots[0] = 0xDEADBEEF87654321ull;  // full 64-bit model hash!
                } else if (lastNativeId == vh::natives::ID_GET_CLOSEST_OBJECT_OF_TYPE) {
                    abiOk = abiOk && (pushedSlots.size() == 6) &&
                            (pushedSlots[3] == 0xDEADBEEF87654321ull) &&
                            (pushedSlots[4] == 0ull) &&  // unread 8B padding cell at +0x20!
                            (pushedSlots[5] == 0ull);    // BOOL isMission = FALSE at +0x28!
                    retSlots[0] = 0xABCDEF01ull;
                    retSlots[1] = 0x23456789ull;
                } else if (lastNativeId == vh::natives::ID_GET_LOCATION_BLIP_COORDS && pushedSlots.size() == 2) {
                    const vh::Vector3 v{-400.5f, 150.25f, 9.5f, 0.0f};
                    std::memcpy(retSlots, &v, sizeof(v));
                }
                return retSlots;
            };

            vh::Entity g{};
            CHECK(vh::natives::collectableGetDataGuid(0x12345678u, vh::natives::kCollectableFieldGuid, &g));
            CHECK(g.a == 0x1122334455667788ull && g.b == 0x99AABBCCDDEEFF00ull);
            vh::Vector3 p{};
            CHECK(vh::natives::getPropWorldPosition(g, &p));
            CHECK(std::fabs(p.x - (-510.25f)) < 1e-4f && std::fabs(p.z - 14.75f) < 1e-4f);
            CHECK(vh::natives::collectableGetSpawnModel(0x12345678u) == 0xDEADBEEF87654321ull);
            const vh::Object obj = vh::natives::getClosestObjectOfType(vh::Vector3{1.0f, 2.0f, 3.0f, 0.0f}, 15.0f, 0xDEADBEEF87654321ull, FALSE);
            CHECK(obj.a == 0xABCDEF01ull && obj.b == 0x23456789ull);
            const vh::Vector3 loc = vh::natives::getLocationBlipCoords(0xCAFEBABEu, 0u);
            CHECK(std::fabs(loc.x - (-400.5f)) < 1e-4f && std::fabs(loc.z - 9.5f) < 1e-4f);
            vh::api() = savedApi;
            CHECK(abiOk);
        }

        // 2. Per-channel bounds, zero-sentinel, sanity-radius clamping, underwater positive-Z guard & jitter threshold
        using lmap::RefineChannel;
        using lmap::RefineVerdict;
        CHECK(lmap::evaluateRuntime3dCandidate(RefineChannel::GuidProp, 100.0, 200.0, 10.0f, true, 0.0, 0.0, 0.0f) == RefineVerdict::RejectInvalid);
        CHECK(lmap::evaluateRuntime3dCandidate(RefineChannel::GuidProp, 100.0, 200.0, 10.0f, true, -12000.0, 200.0, 10.0f) == RefineVerdict::RejectInvalid);
        CHECK(lmap::evaluateRuntime3dCandidate(RefineChannel::GuidProp, 100.0, 200.0, 10.0f, true, 100.0, 200.0, 650.0f) == RefineVerdict::RejectInvalid);
        // Channel 1 (GuidProp <= 20 m, jitter < 0.05 m)
        CHECK(lmap::evaluateRuntime3dCandidate(RefineChannel::GuidProp, 100.0, 200.0, 10.0f, true, 119.5, 200.0, 12.0f) == RefineVerdict::Accepted);
        CHECK(lmap::evaluateRuntime3dCandidate(RefineChannel::GuidProp, 100.0, 200.0, 10.0f, true, 120.5, 200.0, 10.0f) == RefineVerdict::RejectTooFar);
        CHECK(lmap::evaluateRuntime3dCandidate(RefineChannel::GuidProp, 100.0, 200.0, 10.0f, true, 100.02, 200.01, 10.01f) == RefineVerdict::SettledNoChange);
        // Channel 2 (SpawnModel <= 15 m 3D sphere, jitter < 0.05 m)
        CHECK(lmap::evaluateRuntime3dCandidate(RefineChannel::SpawnModel, 100.0, 200.0, 10.0f, true, 110.0, 200.0, 18.0f) == RefineVerdict::Accepted);
        CHECK(lmap::evaluateRuntime3dCandidate(RefineChannel::SpawnModel, 100.0, 200.0, 10.0f, true, 106.0, 200.0, 24.0f) == RefineVerdict::RejectTooFar);  // hypot(6,14)=15.23 > 15 m (wrong floor!)
        CHECK(lmap::evaluateRuntime3dCandidate(RefineChannel::SpawnModel, 100.0, 200.0, 10.0f, true, 115.5, 200.0, 10.0f) == RefineVerdict::RejectTooFar);
        // Channel 3 (Location <= 25 m, jitter < 0.10 m, underwater wz < -2.0 m rejects z >= 0.0 m)
        CHECK(lmap::evaluateRuntime3dCandidate(RefineChannel::Location, 100.0, 200.0, 10.0f, true, 124.5, 200.0, 11.0f) == RefineVerdict::Accepted);
        CHECK(lmap::evaluateRuntime3dCandidate(RefineChannel::Location, 100.0, 200.0, 10.0f, true, 125.5, 200.0, 10.0f) == RefineVerdict::RejectTooFar);
        CHECK(lmap::evaluateRuntime3dCandidate(RefineChannel::Location, 100.0, 200.0, 10.0f, true, 100.05, 200.04, 10.02f) == RefineVerdict::SettledNoChange);
        CHECK(lmap::evaluateRuntime3dCandidate(RefineChannel::Location, -3000.0, -7000.0, -21.0f, true, -3002.0, -7001.0, 20.0f) == RefineVerdict::RejectUnderwaterSentinel);
        CHECK(lmap::evaluateRuntime3dCandidate(RefineChannel::Location, -3000.0, -7000.0, -21.0f, true, -3002.0, -7001.0, 0.0f) == RefineVerdict::RejectUnderwaterSentinel);
        CHECK(lmap::evaluateRuntime3dCandidate(RefineChannel::Location, -3000.0, -7000.0, -21.0f, true, -3002.0, -7001.0, -22.5f) == RefineVerdict::Accepted);

        // 3. Runtime3dRefiner state machine: rate-limiting, one-shot caching, exclusion & save-reload reset
        lmap::Runtime3dRefiner refiner;
        refiner.setTargets({
            {0xAA01u, 'c', "mg:101", 100.0, 100.0, 5.0f, true},   // GUID AHOL prop
            {0xBB01u, 'c', "mg:102", 105.0, 100.0, 12.0f, true},  // SpawnModel 1
            {0xBB02u, 'c', "mg:103", 108.0, 100.0, 12.0f, true},  // SpawnModel 2
            {0xBB03u, 'c', "mg:104", 110.0, 100.0, 12.0f, true},  // SpawnModel 3 (rate-limited to next tick!)
            {0xCC01u, 'r', "mg:105", 120.0, 100.0, 3.0f, true},   // Robbery location
            {0xCC02u, 'r', "mg:106", 122.0, 100.0, -21.0f, true}, // Underwater location with +20m buoy sentinel
            {0xCC03u, 'j', "mg:107", 121.0, 100.0, 3.0f, true, 0, true},  // Place from the game's files: its trigger is never asked
        });
        int modelSnapCalls = 0, locCalls = 0;
        bool radiusOk = true;
        lmap::Runtime3dNatives mock{};
        mock.hasGuidProp = mock.hasSpawnModel = mock.hasLocation = true;
        mock.getGuid = [](uint32_t h, vh::Entity& g) {
            if (h == 0xAA01u) { g = {1, 2}; return true; }
            return false;
        };
        mock.getPropPos = [](const vh::Entity&, vh::Vector3& out) {
            out = {102.5f, 101.0f, 6.25f, 0.0f};
            return true;
        };
        mock.getSpawnModel = [](uint32_t h) -> uint64_t {
            return (h == 0xBB01u || h == 0xBB02u || h == 0xBB03u) ? 0x10000000FULL : 0ULL;
        };
        mock.snapClosestModel = [&](const vh::Vector3& c, float r, uint64_t, vh::Vector3& out) -> bool {
            radiusOk = radiusOk && (std::fabs(r - 15.0f) < 1e-4f);
            ++modelSnapCalls;
            out = {c.x + 1.5f, c.y - 0.5f, c.z + 0.75f, 0.0f};
            return true;
        };
        mock.getLocationPos = [&](uint32_t h, vh::Vector3& out) {
            ++locCalls;
            if (h == 0xCC02u) out = {122.5f, 100.5f, 20.0f, 0.0f};  // surface sentinel over -21 m -> rejected!
            else out = {123.0f, 101.5f, 4.25f, 0.0f};
            return true;
        };

        std::vector<lmap::RuntimeRefinedCoord> refined;
        std::unordered_set<uint32_t> excluded = {0xBB02u};  // excluded (already collected) -> never probed!
        refiner.tick(1000, 100.0, 100.0, 5.0, mock, excluded, refined);
        // Tick 1 at t=1000ms: AA01 (guid), BB01 & BB03 (2 model probes; BB02 excluded!), CC01 (loc accepted; CC02 underwater sentinel rejected)
        CHECK(radiusOk && modelSnapCalls == 2 && locCalls == 2 && refined.size() == 4);
        // Tick before 500ms interval (t=1200ms): no-op
        refined.clear();
        refiner.tick(1200, 100.0, 100.0, 5.0, mock, excluded, refined);
        CHECK(modelSnapCalls == 2 && locCalls == 2 && refined.empty());
        // Tick 2 at t=1600ms: all nearby non-excluded items already one-shot settled/visited -> zero extra probes!
        refiner.tick(1600, 100.0, 100.0, 5.0, mock, excluded, refined);
        CHECK(modelSnapCalls == 2 && locCalls == 2 && refined.empty());
        // Save reload resetSession(): restores baseline and clears per-session caches!
        refiner.resetSession();
        excluded.clear();
        refiner.tick(2500, 100.0, 100.0, 5.0, mock, excluded, refined);
        CHECK(modelSnapCalls == 4 && refined.size() == 4);  // 2 of the 3 SpawnModels + GUID + CC01; BB03 probed on next tick!
        refined.clear();
        refiner.tick(3100, 100.0, 100.0, 5.0, mock, excluded, refined);
        CHECK(modelSnapCalls == 5 && refined.size() == 1);

        // 4. MapDataStore::applyRuntimeRefinement: live marker update, grid rebuild, consistent twin mirror (<= 45 m), survey protection
        lmap::MapDataStore rStore;
        rStore.mapgenie.loaded = rStore.gamersky.loaded = true;
        rStore.mapgenie.source = lmap::MapSource::MapGenie;
        rStore.gamersky.source = lmap::MapSource::Gamersky;
        lmap::Marker mgM{}, gsClose{}, gsFar{}, mgMoved{};
        mgM.id = 500; mgM.source = lmap::MapSource::MapGenie; mgM.progressKey = "mg:500";
        mgM.wx = -500.0; mgM.wy = 300.0; mgM.ox = -500.0; mgM.oy = 300.0; mgM.wz = 4.0f; mgM.hasWz = true;
        lmap::Calibration{}.worldToTile01(mgM.wx, mgM.wy, mgM.tx, mgM.ty);
        mgMoved = mgM; mgMoved.id = 501; mgMoved.progressKey = "mg:501"; mgMoved.moved = true; mgMoved.oz = 9.0f;
        gsClose.id = 600; gsClose.source = lmap::MapSource::Gamersky; gsClose.progressKey = "gs:600";
        gsClose.wx = -508.0; gsClose.wy = 305.0; gsClose.ox = -508.0; gsClose.oy = 305.0; gsClose.wz = 4.0f; gsClose.hasWz = true;
        lmap::Calibration{}.worldToTile01(gsClose.wx, gsClose.wy, gsClose.tx, gsClose.ty);
        gsFar = gsClose; gsFar.id = 601; gsFar.progressKey = "gs:601"; gsFar.wx = -600.0;  // 100 m away (> 45 m): NOT mirrored
        rStore.mapgenie.markers = {mgM, mgMoved};
        rStore.gamersky.markers = {gsClose, gsFar};
        rStore.mapgenie.grid[std::clamp(static_cast<int>(mgM.ty * 64), 0, 63) * 64 + std::clamp(static_cast<int>(mgM.tx * 64), 0, 63)].push_back(0);
        rStore.gamersky.grid[std::clamp(static_cast<int>(gsClose.ty * 64), 0, 63) * 64 + std::clamp(static_cast<int>(gsClose.tx * 64), 0, 63)].push_back(0);
        rStore.mapgenie.buildWorldGrid();
        rStore.gamersky.buildWorldGrid();
        rStore.gamerskyLinks = {{0, 0}, {1, 0}};  // gs:600 (9.4m) and gs:601 (100m) linked to mg:500

        // Surveyed marker (m.moved == true) is never overwritten by runtime auto-correction
        CHECK(!rStore.applyRuntimeRefinement("mg:501", -495.0, 302.0, 7.5f).updated);
        CHECK(std::fabs(rStore.mapgenie.markers[1].wx - (-500.0)) < 1e-6);

        const uint64_t revBeforeRef = rStore.collectionRevision;
        const auto app = rStore.applyRuntimeRefinement("mg:500", -496.5, 302.25, 11.75f);
        CHECK(app.updated && app.progressKey == "mg:500" && app.twinKey == "gs:600" && rStore.collectionRevision == revBeforeRef + 1);
        const auto& uMg = rStore.mapgenie.markers[0];
        const auto& uGs = rStore.gamersky.markers[0];
        CHECK(uMg.exact3d && uMg.runtimeRefined && uMg.hasWz && std::fabs(uMg.wx - (-496.5)) < 1e-6 && std::fabs(uMg.wz - 11.75f) < 1e-4f);
        CHECK(uGs.exact3d && uGs.runtimeRefined && uGs.hasWz && std::fabs(uGs.wx - (-496.5)) < 1e-6 && std::fabs(uGs.wz - 11.75f) < 1e-4f);
        CHECK(!rStore.gamersky.markers[1].runtimeRefined && std::fabs(rStore.gamersky.markers[1].wx - (-600.0)) < 1e-6);
        // Two MapGenie markers sharing a Gamersky one: moving the first leaves the second where it is
        rStore.mapgenie.markers[1].moved = false;
        rStore.gamerskyLinks = {{0, 0}, {0, 1}};
        CHECK(rStore.applyRuntimeRefinement("mg:500", -497.5, 303.0, 11.75f).updated);
        CHECK(std::fabs(rStore.mapgenie.markers[0].wx - (-497.5)) < 1e-6 && std::fabs(rStore.gamersky.markers[0].wx - (-497.5)) < 1e-6);
        CHECK(!rStore.mapgenie.markers[1].runtimeRefined && std::fabs(rStore.mapgenie.markers[1].wx - (-500.0)) < 1e-6);
        CHECK(rStore.applyRuntimeRefinement("mg:500", -496.5, 302.25, 11.75f).updated);
        std::vector<int> qHits;
        rStore.mapgenie.queryWorldRect(-497.0, 302.0, -496.0, 303.0, qHits);
        CHECK(qHits.size() == 1 && qHits[0] == 0);
        std::printf("[PASS] Path-3 runtime 3D auto-correction: 16B vmovaps ABI, 64-bit model & padding slot, clamping, twin sync & save-reload reset\n");
    }

    // Save-sync: F00DFD81 reading pool, shipped b/M/F rules, multi-signal resyncUnticks,
    // and SEH-guarded Cooldowns.FamilyCooldowns SwissTable reader
    {
        // 1. F00DFD81 (reading) categoryPoolKeys holds the magazines: Foiled 2, mg:1091840 @ (-1502, 2989)
        lmap::GameItemMap shippedItems;
        CHECK(shippedItems.load(assetsDir / "data" / "game_items.txt"));
        const auto readingMerged = shippedItems.categoryPoolKeys("reading");
        CHECK(std::find(readingMerged.begin(), readingMerged.end(), "mg:1091840") != readingMerged.end());
        CHECK(std::find(readingMerged.begin(), readingMerged.end(), "mg:1101565") != readingMerged.end());
        lmap::MapDataStore checkStore;
        checkStore.loadAll(assetsDir);
        double foiledDist = 0.0;
        const std::string foiledHit = checkStore.nearestUncollectedKey(readingMerged, -1502.0, 2989.0, 60.0, &foiledDist);
        CHECK(foiledHit == "mg:1091840" && foiledDist < 5.0);
        // Completing F00DFD81 ('n' reading) completes the magazines too
        lmap::GameSyncResolver catRes;
        std::vector<std::string> catDoneKeys;
        catRes.resolve(shippedItems, {0xF00DFD81u}, catDoneKeys);
        CHECK(std::find(catDoneKeys.begin(), catDoneKeys.end(), "mg:1091840") != catDoneKeys.end());
        CHECK(std::find(catDoneKeys.begin(), catDoneKeys.end(), "mg:1101565") != catDoneKeys.end());

        // 2. Shipped 'b' (Discovery bit 7), 'M' (highestmedal qual=0, owner=hash, min=1), and 'F' (FamilyCooldowns) rules
        size_t countB = 0, countM = 0, countF = 0, dumpsterRules = 0;
        uint32_t dumpsterStage0SynHash = 0, dumpsterStage1SynHash = 0, dumpsterStage2SynHash = 0;
        for (const auto& gi : shippedItems.items()) {
            if (gi.kind == 'b') {
                ++countB;
                CHECK(gi.statOwner != 0);
            } else if (gi.kind == 'M') {
                ++countM;
                lmap::GameStat ms;
                CHECK(lmap::gameStatOf(gi, ms));
                CHECK(ms.base == lmap::joaat("highestmedal") && ms.qualifier == 0u &&
                      ms.owner == (gi.statOwner ? gi.statOwner : gi.hash) && ms.minimum == 1u && !ms.isBool);
            } else if (gi.kind == 'F') {
                ++countF;
                if (gi.statOwner == 0x3A4319F1u) {
                    ++dumpsterRules;
                    CHECK(gi.familyCategory == 1u);
                    if (gi.familyVariation == 0) dumpsterStage0SynHash = gi.hash;
                    if (gi.familyVariation == 1) dumpsterStage1SynHash = gi.hash;
                    if (gi.familyVariation == 2) dumpsterStage2SynHash = gi.hash;
                }
            }
        }
        CHECK(countB == 66 && countM == 6 && countF == 32 && dumpsterRules == 3);
        CHECK(dumpsterStage0SynHash != 0 && dumpsterStage1SynHash != 0 && dumpsterStage2SynHash != 0);
        CHECK(dumpsterStage0SynHash != dumpsterStage1SynHash && dumpsterStage1SynHash != dumpsterStage2SynHash);

        // Multi-signal resyncUnticks safety: if 'M' (0xCC35FE30 -> mg:919607 + mg:918190) is found while 'b' (0x1B32E06F -> mg:918190) is notFound, mg:918190 stays kept!
        const auto unticked = lmap::resyncUnticks(shippedItems, {0xCC35FE30u}, {0x1B32E06Fu}, nullptr, {});
        CHECK(std::find(unticked.begin(), unticked.end(), "mg:918190") == unticked.end());

        // 3. SEH-guarded readExhaustedFamilyCooldowns on pretend game memory image (RVA 0x07BD6130..0x07BD6138)
        {
            constexpr size_t kImgSize = 0x07CE0000;
            auto* img = static_cast<uint8_t*>(VirtualAlloc(nullptr, kImgSize, MEM_RESERVE, PAGE_READWRITE));
            auto* grpMem = static_cast<uint8_t*>(VirtualAlloc(nullptr, 0x1000, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE));
            CHECK(img && grpMem);
            CHECK(VirtualAlloc(img + 0x07BD6000, 0x1000, MEM_COMMIT, PAGE_READWRITE) != nullptr);

            // Empty table first
            uint32_t gCount = 0, eCount = 0;
            uint64_t gPtr = 0;
            std::memcpy(img + 0x07BD6130, &gCount, 4);
            std::memcpy(img + 0x07BD6134, &eCount, 4);
            std::memcpy(img + 0x07BD6138, &gPtr, 8);
            std::vector<lmap::FamilyCooldownEntry> exhausted;
            CHECK(lmap::readExhaustedFamilyCooldowns(img, lmap::kKnownGameBuild, exhausted) && exhausted.empty());
            CHECK(!lmap::readExhaustedFamilyCooldowns(img, 999u, exhausted));  // wrong build gated off

            // Populate 1 SwissTable group (stride 0x110) with:
            // slot 0: occupied (ctrl=0x12), dumpsterped (0x3A4319F1), var=0, cat=1 (Story Stage 0), expire=0xFFFFFFFF
            // slot 1: occupied (ctrl=0x34), dumpsterped (0x3A4319F1), var=2, cat=2 (Spawn Location #2!), expire=0xFFFFFFFF
            // slot 2: occupied (ctrl=0x56), touristphoto (0xD9D7F78E), var=0, cat=0, expire=12345 (NOT permanent -> ignored)
            // slot 3..15: empty (ctrl=0x80)
            std::memset(grpMem, 0x80, 16);
            grpMem[0] = 0x12;
            grpMem[1] = 0x34;
            grpMem[2] = 0x56;
            auto writeSlot = [&](size_t slot, uint32_t fam, uint8_t cat, uint8_t var, uint32_t exp) {
                const uint64_t key64 = (static_cast<uint64_t>(fam) << 16) | (static_cast<uint64_t>(cat) << 8) | var;
                std::memcpy(grpMem + 0x10 + slot * 0x10, &key64, 8);
                std::memcpy(grpMem + 0x10 + slot * 0x10 + 8, &exp, 4);
            };
            writeSlot(0, 0x3A4319F1u, 1u, 0u, 0xFFFFFFFFu);
            writeSlot(1, 0x3A4319F1u, 2u, 2u, 0xFFFFFFFFu);
            writeSlot(2, 0xD9D7F78Eu, 0u, 0u, 12345u);

            gCount = 1; eCount = 3; gPtr = reinterpret_cast<uint64_t>(grpMem);
            std::memcpy(img + 0x07BD6130, &gCount, 4);
            std::memcpy(img + 0x07BD6134, &eCount, 4);
            std::memcpy(img + 0x07BD6138, &gPtr, 8);

            CHECK(lmap::readExhaustedFamilyCooldowns(img, lmap::kKnownGameBuild, exhausted));
            CHECK(exhausted.size() == 2);
            // Stage 0 (var=0, cat=1) matches!
            CHECK(lmap::matchesFamilyCooldown(exhausted, 0x3A4319F1u, 0, 1u));
            // Stage 2 (var=2, cat=1) MUST NOT false-match Spawn Location #2 (var=2, cat=2)!
            CHECK(!lmap::matchesFamilyCooldown(exhausted, 0x3A4319F1u, 2, 1u));
            // Temporary cooldown (expire=12345) was ignored!
            CHECK(!lmap::matchesFamilyCooldown(exhausted, 0xD9D7F78Eu, lmap::kFamilyCooldownAnyVariation, 0u));

            // Fault-safety check: unmapped group pointer fails cleanly via SEH without crashing
            const uint64_t badPtr = reinterpret_cast<uint64_t>(img + 0x01000000);  // reserved, uncommitted page
            std::memcpy(img + 0x07BD6138, &badPtr, 8);
            CHECK(!lmap::readExhaustedFamilyCooldowns(img, lmap::kKnownGameBuild, exhausted));

            VirtualFree(grpMem, 0, MEM_RELEASE);
            VirtualFree(img, 0, MEM_RELEASE);
        }
        std::printf("[PASS] F00DFD81 reading pool, b/M/F Stranger sync, and SEH FamilyCooldowns verified\n");
    }

    {
        // TrueKeys: found by its file, and only the keys both mods use are named
        const auto dir = std::filesystem::temp_directory_path() / "leonida_truekeys_test";
        std::filesystem::create_directories(dir);
        std::filesystem::remove(dir / "truekeys.ini");
        CHECK(!lmap::trueKeysIn({dir, {}}));
        { std::ofstream f(dir / "truekeys.ini"); f << "[options]\n"; }
        CHECK(lmap::trueKeysIn({{}, dir}));
        std::filesystem::remove_all(dir);

        lmap::Config keys;
        CHECK(keys.quickSourceKey == VK_TAB);
        CHECK(lmap::keysSharedWithTrueKeys(keys) == "N, C");  // no source to change
        keys.uiLanguage = "zh";
        CHECK(lmap::keysSharedWithTrueKeys(keys) == "N, C, TAB");
        keys.uiLanguage = "en";
        keys.menuKeyName = "F9";
        keys.quickCollectKeyName = "k";
        keys.quickSourceKeyName = "none";
        keys.trueKeysTold = true;
        keys.parseKeys();
        CHECK(keys.quickSourceKey == 0 && lmap::keysSharedWithTrueKeys(keys).empty());
        CHECK(keys.save(tmpIni));
        lmap::Config back;
        CHECK(back.load(tmpIni) && back.quickSourceKey == 0 && back.menuKey == VK_F9 && back.trueKeysTold);
        // G on the map is free in TrueKeys; opening the menu is for everywhere, the horn included
        lmap::Config g;
        g.menuKeyName = "G";
        g.quickCollectKeyName = "K";
        g.quickSourceKeyName = "J";
        g.parseKeys();
        CHECK(lmap::keysSharedWithTrueKeys(g) == "G");
        // One key for two actions in the .ini, as the menu never lets it: the menu keeps its own, then the key
        // the player chose goes before a default one; the other action has none. Two actions without a key: fine
        { std::ofstream f(tmpIni, std::ios::binary); f << "quick_teleport_key=U\nphoto_key=N\nhide_found_key=none\n"; }
        lmap::Config twice;
        CHECK(twice.load(tmpIni) && twice.quickTeleportKey == 'U' && twice.routeKey == 0 && twice.routeKeyName == "none");
        CHECK(twice.menuKey == 'N' && twice.photoKey == 0 && twice.hideFoundKey == 0 && twice.overlayToggleKey == 'O');
        { std::ofstream f(tmpIni, std::ios::binary); f << "photo_key=TAB\n"; }  // the source's key, where there is none to change
        lmap::Config tab;
        CHECK(tab.load(tmpIni) && tab.photoKey == VK_TAB && tab.quickSourceKey == 0);
        std::printf("[PASS] TrueKeys: found, shared keys named, source key set in the .ini\n");
    }

    {
        // A pinned card can always be left (#7): it used to stay for good once the menu was closed
        const auto oldMap = st.nativeMap;
        const bool oldHover = st.cfg.showDetailOnHover;
        lmap::SharedBridge bridge;
        lmap::InputController input;
        int closed = 0;
        input.setCallbacks([&](bool open) { if (!open) { ++closed; st.menuOpen = false; } });
        const lmap::MarkerRef pinned{lmap::MapSource::MapGenie, 5}, other{lmap::MapSource::MapGenie, 3};
        st.setupOpen = false;
        st.buttons.clear();
        st.menuRect = st.listRect = st.trackerRect = st.detailRect = {};
        st.nativeMap.active = true;
        st.cfg.showDetailOnHover = true;
        st.visiblePins = {{pinned, 600.0f, 400.0f, false}, {other, 900.0f, 400.0f, false}};
        st.hoveredMarker = {};
        st.pinnedMarker = {};
        st.menuOpen = true;

        // The native pause menu can move over the last draw's hit list.
        st.visiblePins.push_back({other, 89.0f, 300.0f, false});
        st.visiblePins.push_back({pinned, 700.0f, 100.0f, false});
        input.onMouseMove(st, 97.0f, 300.0f);
        CHECK(st.hoveredMarker == other);
        st.mapMask = lmap::PauseMapMask::layout(1920.0f, 1080.0f, false, kCompactMenu);
        st.mapMaskChanged = true;
        st.menuOpen = false;
        st.pinnedMarker = pinned;  // the queued key must not fall through to this card
        bridge.quickTeleportRequested = true;
        input.updateFrame(st, bridge, tel, nullptr, 96.0f, 0.016);
        lmap::TeleportRequest tp;
        CHECK(!st.mapMaskChanged && !st.hoveredMarker.valid() && !bridge.takeTeleport(tp));
        CHECK(st.pinnedMarker == pinned);
        st.pinnedMarker = {};
        st.menuOpen = true;
        input.onMouseMove(st, 97.0f, 300.0f);  // cursor outside, pin behind the left rail
        CHECK(!st.hoveredMarker.valid());
        input.onMouseMove(st, 700.0f, 100.0f);
        CHECK(st.hoveredMarker == pinned);
        input.onMouseMove(st, 700.0f, 88.0f);  // cursor behind the header, pin outside
        CHECK(!st.hoveredMarker.valid());
        input.onLButtonDown(st, bridge, tel, 700.0f, 88.0f);
        CHECK(!st.pinnedMarker.valid() && closed == 0);
        st.pinnedMarker = pinned;
        input.onLButtonDown(st, bridge, tel, 89.0f, 300.0f);
        CHECK(st.pinnedMarker == pinned && closed == 0);
        st.pinnedMarker = {};
        st.mapMask = {};
        st.visiblePins.resize(2);
        std::printf("[PASS] Pause panels exclude hidden targets and pointers while preserving search pins\n");

        // The game's own card opens over the blip under the pointer, and over that blip's pin: the mod's card stays.
        {
            const auto hits = st.visiblePins;
            lmap::MapPanels gameUi = kCompactMenu;
            gameUi.floating = {550.0f / 1920, 390.0f / 1080, 950.0f / 1920, 450.0f / 1080};
            st.menuOpen = false;
            st.setGamePins({{std::hash<std::string>{}(st.data.getMarker(pinned)->progressKey), 0.0, 0.0}});
            CHECK(st.underGameBlip(*st.data.getMarker(pinned)) && !st.underGameBlip(*st.data.getMarker(other)));
            CHECK(st.gameDraws(*st.data.getMarker(pinned)));
            // A blip that is only a dot: the mod's icon is drawn, the rest is as over any blip (#42)
            st.setGamePins({{std::hash<std::string>{}(st.data.getMarker(pinned)->progressKey), 0.0f, 0.0f, true}});
            CHECK(!st.gameDraws(*st.data.getMarker(pinned)) && st.underGameBlip(*st.data.getMarker(pinned)));
            CHECK(!st.underGameBlip(*st.data.getMarker(other)));
            input.onMouseMove(st, 600.0f, 385.0f);
            CHECK(st.hoveredMarker == pinned);
            st.setGamePins({{std::hash<std::string>{}(st.data.getMarker(pinned)->progressKey), 0.0, 0.0}});
            CHECK(st.gameDraws(*st.data.getMarker(pinned)));
            input.onMouseMove(st, 600.0f, 385.0f);
            CHECK(st.hoveredMarker == pinned);
            st.mapMask = lmap::PauseMapMask::layout(1920.0f, 1080.0f, false, gameUi);
            st.mapMaskChanged = true;
            input.updateFrame(st, bridge, tel, nullptr, 96.0f, 0.016);
            CHECK(st.hoveredMarker == pinned);
            input.onMouseMove(st, 600.0f, 385.0f);
            CHECK(st.hoveredMarker == pinned && st.activeDetailMarker() == pinned);
            input.onMouseMove(st, 602.0f, 395.0f);  // the pointer itself on the card
            CHECK(st.hoveredMarker == pinned);
            input.onMouseMove(st, 900.0f, 385.0f);  // the mod's own pin under the card is hidden, as before
            CHECK(!st.hoveredMarker.valid());
            input.onMouseMove(st, 900.0f, 395.0f);
            CHECK(!st.hoveredMarker.valid());
            gameUi.floating = {};
            gameUi.mission = {550.0f / 1920, 390.0f / 1080, 950.0f / 1920, 450.0f / 1080};  // another panel hides both
            st.mapMask = lmap::PauseMapMask::layout(1920.0f, 1080.0f, false, gameUi);
            input.onMouseMove(st, 600.0f, 385.0f);
            CHECK(!st.hoveredMarker.valid());
            st.setGamePins({});
            st.mapMask = {};
            st.mapMaskChanged = false;
            st.visiblePins = hits;
            st.menuOpen = true;
            std::puts("[PASS] The game's card on a blip leaves that blip's marker to the pointer");
        }

        CHECK(checkHiddenHover(st, tel, pinned, other) == 0);

        input.onLButtonDown(st, bridge, tel, 600.0f, 400.0f);
        CHECK(st.pinnedMarker == pinned && closed == 0);
        st.detailScroll = 44.0f;
        input.onMouseMove(st, 900.0f, 400.0f);  // menu open: the mouse may cross pins on its way to the card
        CHECK(st.hoveredMarker == other && st.activeDetailMarker() == pinned && st.detailScroll == 44.0f);
        input.onMouseMove(st, 750.0f, 400.0f);
        CHECK(!st.hoveredMarker.valid() && st.activeDetailMarker() == pinned && st.detailScroll == 44.0f);
        input.onMouseMove(st, 900.0f, 400.0f);

        st.menuOpen = false;  // menu closed: the pin under the mouse, then the pinned one again
        CHECK(st.activeDetailMarker() == other);
        st.cfg.showDetailOnHover = false;
        CHECK(st.activeDetailMarker() == pinned);
        st.cfg.showDetailOnHover = true;
        st.hoveredMarker = {};
        CHECK(st.activeDetailMarker() == pinned);

        st.menuOpen = true;
        st.detailScroll = 44.0f;
        input.onLButtonDown(st, bridge, tel, 1200.0f, 800.0f);  // empty map: unpinned first, menu closed next
        CHECK(!st.pinnedMarker.valid() && closed == 0 && st.menuOpen && st.detailScroll == 0.0f);
        input.onLButtonDown(st, bridge, tel, 1200.0f, 800.0f);
        CHECK(closed == 1);

        st.nativeMap.active = false;  // no map behind the menu: a pin found by search is kept for later
        st.menuOpen = true;
        st.pinnedMarker = pinned;
        input.onLButtonDown(st, bridge, tel, 1200.0f, 800.0f);
        CHECK(closed == 2 && st.pinnedMarker == pinned);

        st.pinnedMarker = {};
        st.hoveredMarker = {};
        st.visiblePins.clear();
        st.menuOpen = false;
        st.cfg.showDetailOnHover = oldHover;
        st.nativeMap = oldMap;
        std::printf("[PASS] Pinned card: left by a click on the empty map, or by hovering with the menu closed\n");
    }

    {
        // Native pins are updated separately from the overlay. Camera motion
        // still affects district labels and cards. Banner counts track panning.
        auto view = std::make_unique<lmap::OverlayAppState>();
        view->nativeMap.active = true;
        view->liveWorld = true;
        view->cfg.nativeMapPins = true;
        view->cfg.showMapBanner = false;
        lmap::RedrawGate gate;
        double now = 100.0;
        auto ask = [&] { now += .004; return gate.needed(now, *view, tel, 3840, 2160); };
        CHECK(ask() && !ask());
        for (int i = 0; i < 250; ++i) {
            view->nativeMap.fullComposite.c[3][0] += 1.f;
            view->nativeMap.camZoom += .01f;
            view->pinFade = 1.f - i * .003f;
            CHECK(!ask());
        }
        view->liveDrawDistricts = true;
        CHECK(ask() && !ask());
        view->nativeMap.camCenterX += 1.f;
        CHECK(ask() && !ask());
        view->pinFade = .12f;
        CHECK(!ask());
        view->liveDrawDistricts = false;
        CHECK(ask() && !ask());
        view->cfg.showMapBanner = true;
        CHECK(ask() && !ask());
        view->nativeMap.camCenterX += 1.f;
        CHECK(!ask());
        view->visiblePins.push_back({});
        CHECK(ask() && !ask());
        view->hoveredMarker = {lmap::MapSource::MapGenie, 3};
        CHECK(ask() && !ask());
        view->nativeMap.fullComposite.c[3][0] += 2.f;
        CHECK(ask() && !ask());
        view->mapPadHolding = 1;
        CHECK(ask() && ask());
        view->mapPadHolding = 0;
        view->hoveredMarker = {};
        view->liveWorld = false;
        CHECK(ask() && !ask());
        view->pinFade = .5f;
        CHECK(ask() && !ask());
        std::printf("[PASS] Native pan and fade skip Direct2D redraws while labels, banner, hover and holds stay live\n");
    }

    {
        // A full game pool can keep the same visible count as the number hidden changes.
        auto view = std::make_unique<lmap::OverlayAppState>();
        view->liveWorld = view->cfg.nativeMapPins = view->nativeMap.active = true;
        view->cfg.overlayOverflow = false;
        auto& m = view->nativeMap.fullComposite.c;
        m[0][0] = m[1][1] = m[3][3] = 1.f;
        lmap::MapPinView style{true, 0, 0, 1};
        std::vector<lmap::PausePin> pins{{1, 960, 500, {}, {}}, {2, 100, 500, {}, {}},
                                         {3, 1900, 500, {}, {}}, {4, 2500, 500, {}, {}}};
        std::unordered_set<uint64_t> selected;
        auto rank = [&](int allowance, bool filter) {
            view->pauseSelection.update(view->nativeMap, style, 1, pins, selected, filter, true, allowance);
            view->resolvePauseLayers(true, true, false);
        };
        lmap::RedrawGate gate;
        double now = 0;
        auto redraw = [&] { now += .01; return gate.needed(now, *view, tel, 1920, 1080); };
        rank(1, true);
        CHECK(view->hiddenByLimit == 2 && view->nativeOnly() && redraw() && !redraw());
        m[3][0] = 50;  // the third pin moves off screen
        rank(1, false);
        CHECK(view->hiddenByLimit == 1 && redraw() && !redraw());
        m[3][0] = 0;
        rank(2, false);  // one waiting for unpause, one over the limit
        CHECK(view->waitingPins && view->hiddenByLimit == 1);
        view->cfg.overlayOverflow = true;
        view->resolvePauseLayers(true, false, false);
        CHECK(view->hiddenByLimit == 0 && view->overflowCount() == 1);
        view->cfg.overlayOverflow = false;
        pins.resize(1);
        rank(1, true);
        CHECK(!view->hiddenByLimit && !view->waitingPins);
        view->resolvePauseLayers(false, false, false);
        CHECK(!view->hiddenByLimit);
        std::puts("[PASS] Top bar counts only in-view markers hidden by the game limit");
    }

    {
        // A still map is drawn once; whatever changes the picture has it drawn again at once
        const lmap::Config oldCfg = st.cfg;
        const auto oldMap = st.nativeMap;
        const auto oldTel = tel;
        st.menuOpen = false;
        st.pinnedMarker = {};
        st.hoveredMarker = {};
        st.toastTimer = 0.0;
        st.detailScroll = 0.0f;
        st.nativeMap.active = true;
        lmap::RedrawGate gate;
        double now = 100.0;
        auto ask = [&] { now += 0.001; return gate.needed(now, st, tel, 1920, 1080); };
        CHECK(ask() && !ask() && !ask());
        auto& cat = st.data.mapgenie.categories[0];
        const std::pair<const char*, std::function<void()>> changes[] = {
            {"camera", [&] { st.nativeMap.fullComposite.c[3][0] += 0.01f; }},
            {"hover", [&] { st.hoveredMarker = {lmap::MapSource::MapGenie, 3}; }},
            {"hover off", [&] { st.hoveredMarker = {}; }},
            {"card scrolled", [&] { st.detailScroll = 44.0f; }},
            {"marker ticked", [&] { ++cat.collectedCount; }},
            {"marker unticked", [&] { --cat.collectedCount; }},
            {"markers hidden", [&] { st.cfg.overlayEnabled = false; }},
            {"markers shown", [&] { st.cfg.overlayEnabled = true; }},
            {"source", [&] { st.cfg.source = lmap::MapSource::Both; }},
            {"collected hidden", [&] { st.cfg.hideCollected = !st.cfg.hideCollected; }},
            {"sync delay", [&] { st.cfg.autoSync = false; st.cfg.syncDelayMs += 5; }},
            {"language", [&] { st.cfg.uiLanguage = "xx"; }},
            {"icon size", [&] { st.cfg.iconScale = 1.5f; }},
            {"interface size", [&] { st.cfg.uiScale = 1.3f; }},
            {"pins faded", [&] { st.pinFade = 0.5f; }},
            {"minimap shown", [&] { st.minimapSnap.active = !st.minimapSnap.active; }},
            {"minimap turned", [&] { st.minimapSnap.fullComposite.c[0][1] += 0.01f; }},
            {"minimap mode", [&] { st.cfg.minimapMode = lmap::MinimapMode::Mod; }},
            {"icon style", [&] { st.cfg.iconStyle = 2; }},
            {"icon set", [&] { st.cfg.iconSet = 1; }},
            {"player", [&] { tel.wx += 1.0; }},
            {"fade", [&] { tel.screenFadedOut = !tel.screenFadedOut; }},
            {"interior", [&] { st.nativeMap.inInterior = !st.nativeMap.inInterior; }},
            {"centre", [&] { st.nativeMap.camCenterX += 1.0f; }},
            {"zoom", [&] { st.nativeMap.camZoom += 0.1f; }},
        };
        for (const auto& [what, change] : changes) {
            change();
            const bool first = ask(), second = ask();
            if (!first || second) std::fprintf(stderr, "redraw: %s\n", what);
            CHECK(first && !second);
        }
        now += 0.9 * lmap::RedrawGate::kSafetySec;  // still the same picture: nothing drawn
        CHECK(!ask() && !ask());
        now += 0.2 * lmap::RedrawGate::kSafetySec;  // the safety net
        CHECK(ask() && !ask());
        CHECK(gate.needed(now, st, tel, 1280, 720));
        ask();
        gate.reset();
        CHECK(ask() && !ask());

        // The markers hidden (O), nothing drawn follows the map: moving it draws nothing, not 159 times a second (#30)
        {
            const lmap::Config shownCfg = st.cfg;
            const auto shownMap = st.nativeMap;
            const float shownFade = st.pinFade;
            st.cfg.overlayEnabled = false;
            CHECK(ask() && !ask());
            for (int i = 0; i < 5; ++i) {
                st.nativeMap.fullComposite.c[3][0] += 0.5f;
                st.nativeMap.camCenterX += 1.0f;
                st.nativeMap.camZoom += 0.1f;
                st.pinFade *= 0.9f;
                CHECK(!ask());
            }
            st.pinnedMarker = {lmap::MapSource::MapGenie, 5};  // its beacon is hidden with them
            st.nativeMap.camCenterX += 1.0f;
            CHECK(!ask() && !ask());
            ++cat.collectedCount;  // the banner counts it
            CHECK(ask() && !ask());
            --cat.collectedCount;
            CHECK(ask() && !ask());
            st.menuOpen = true;
            CHECK(ask() && ask());
            st.menuOpen = false;
            CHECK(ask() && !ask());
            st.cfg.overlayEnabled = true;
            CHECK(ask() && ask());  // the pinned marker is back
            st.pinnedMarker = {};
            st.cfg = shownCfg;
            st.nativeMap = shownMap;
            st.pinFade = shownFade;
            CHECK(ask() && !ask());
        }

        // The window itself: over the map only when something of the mod shows there (#30)
        {
            lmap::OverlayAppState w;
            CHECK(!w.windowWanted());
            w.nativeMap.active = true;
            CHECK(w.windowWanted());
            w.cfg.overlayEnabled = false;
            CHECK(w.cfg.showMapBanner && w.windowWanted());  // the banner stays, and says how to bring them back
            w.cfg.showMapBanner = false;
            CHECK(!w.windowWanted());
            w.toastTimer = 1.0;
            CHECK(w.windowWanted());
            w.toastTimer = 0.0;
            w.menuOpen = true;
            CHECK(w.windowWanted());
            w.menuOpen = false;
            w.cfg.cursorProbe = 1;  // the research marks
            CHECK(w.windowWanted());
            w.cfg.cursorProbe = 0;
            w.padMenuOpen = true;
            CHECK(w.windowWanted());
            w.padMenuOpen = false;
            w.cfg.overlayEnabled = true;
            CHECK(w.windowWanted());
        }

        // Animated or interactive: every time, then once more when it is over
        st.toastTimer = 1.0;
        CHECK(ask() && ask());
        st.toastTimer = 0.0;
        CHECK(ask() && !ask());
        st.pinnedMarker = {lmap::MapSource::MapGenie, 5};
        CHECK(ask() && ask());
        st.pinnedMarker = {};
        CHECK(ask() && !ask());
        st.menuOpen = true;
        CHECK(ask() && ask());
        st.menuOpen = false;
        CHECK(ask() && !ask());
        // While playing (minimap icons, the list of what is near): drawn when something changes, not at every
        // refresh of the screen (165 a second on a 165 Hz screen, #10)
        st.nativeMap.active = false;
        CHECK(ask() && !ask() && !ask());
        const std::pair<const char*, std::function<void()>> playing[] = {
            {"player moved", [&] { tel.wy += 1.0; }},
            {"player climbed", [&] { tel.wz += 1.0; }},
            {"minimap moved", [&] { st.minimapSnap.fullComposite.c[3][1] += 0.5f; }},
            {"idle camera", [&] { tel.idleCam = !tel.idleCam; }},
            {"paused", [&] { st.gamePaused = !st.gamePaused; }},
            {"minimap size", [&] { st.cfg.minimapSize = lmap::MinimapSize::Large; }},
            {"map opened", [&] { st.nativeMap.active = true; }},
            {"map closed", [&] { st.nativeMap.active = false; }},
        };
        for (const auto& [what, change] : playing) {
            change();
            now += 0.06;  // what only moves waits its turn
            const bool first = ask(), second = ask();
            if (!first || second) std::fprintf(stderr, "redraw while playing: %s\n", what);
            CHECK(first && !second);
        }
        st.toastTimer = 1.0;  // a message fades: every time
        CHECK(ask() && ask());
        st.toastTimer = 0.0;
        CHECK(ask() && !ask());
        tel.idleCam = false;
        st.gamePaused = false;

        // The player and the minimap move all the time: 20 pictures a second at most, and the last place drawn in
        // the end; any other change does not wait
        {
            now += 1.0;
            ask();
            int drawn = 0;
            const double start = now;
            while (now < start + 1.0) {
                tel.wx += 0.1;
                st.minimapSnap.fullComposite.c[3][1] += 0.1f;
                drawn += ask() ? 1 : 0;
            }
            CHECK(drawn >= 18 && drawn <= 21);
            now += 0.06;
            tel.wx += 1.0;
            CHECK(ask() && !ask());
            tel.wx += 1.0;
            CHECK(!ask());
            ++cat.collectedCount;
            CHECK(ask() && !ask());
            --cat.collectedCount;
            CHECK(ask() && !ask());
            tel.wx += 1.0;
            CHECK(!ask());
            now += 0.06;
            CHECK(ask() && !ask());
            tel.wx += 1.0;
            CHECK(!ask());
            tel.idleCam = !tel.idleCam;  // the HUD goes: the icons at once too
            CHECK(ask() && !ask());
            tel.idleCam = !tel.idleCam;
            CHECK(ask() && !ask());
            st.nativeMap.active = true;  // on the map every move is drawn
            CHECK(ask() && !ask());
            for (int i = 0; i < 5; ++i) {
                st.nativeMap.fullComposite.c[3][0] += 0.5f;
                CHECK(ask() && !ask());
            }
            st.nativeMap.active = false;
            CHECK(ask() && !ask());
        }

        // No marker near enough for the minimap, and no list of what is near: the mod draws nothing while
        // playing, so a player who moves or turns the camera does not have the overlay drawn again
        CHECK(st.minimapSnap.active && st.minimapNear);
        st.cfg.showNearbyHud = false;
        ask();
        st.minimapNear = false;
        CHECK(ask() && !ask());  // once, to take the last icons away
        for (int i = 0; i < 5; ++i) {
            tel.wx += 3.0;
            tel.wz += 0.5;
            st.minimapSnap.fullComposite.c[3][1] += 0.5f;
            st.minimapSnap.hudX += 0.001f;
            CHECK(!ask());
        }
        st.cfg.showNearbyHud = true;  // the list of what is near follows the player
        CHECK(ask() && !ask());
        tel.wx += 3.0;
        now += 0.06;
        CHECK(ask() && !ask());
        st.cfg.showNearbyHud = false;
        CHECK(ask() && !ask());
        st.minimapNear = true;  // a marker comes near: drawn again, and at every move from then on
        CHECK(ask() && !ask());
        tel.wx += 3.0;
        now += 0.06;
        CHECK(ask() && !ask());
        st.minimapSnap.hudX += 0.001f;
        now += 0.06;
        CHECK(ask() && !ask());
        st.nativeMap.active = true;  // on the map the player's place is on the cards, whatever the minimap has
        st.minimapNear = false;
        ask();
        tel.wx += 3.0;
        CHECK(ask() && !ask());
        st.nativeMap.active = false;

        // Whether one is near: looked up where the player is, a little farther than the icons go, four times a second
        {
            const auto& m0 = st.data.mapgenie.markers[0];
            const bool wasCollected = m0.collectedCached;
            const bool wasEnabled = st.data.mapgenie.categories[m0.catIndex].enabled;
            st.data.mapgenie.markers[0].collectedCached = false;
            st.data.mapgenie.categories[m0.catIndex].enabled = true;
            st.cfg.source = lmap::MapSource::MapGenie;
            st.minimapNearSec = -1.0;
            st.refreshMinimapNear(50.0, m0.wx + st.cfg.offsetWx + 380.0, m0.wy + st.cfg.offsetWy);
            CHECK(st.minimapNear);
            st.refreshMinimapNear(50.1, 9.0e6, 9.0e6);  // too soon: what it knew
            CHECK(st.minimapNear);
            st.refreshMinimapNear(50.3, 9.0e6, 9.0e6);
            CHECK(!st.minimapNear);
            st.refreshMinimapNear(50.6, m0.wx + st.cfg.offsetWx, m0.wy + st.cfg.offsetWy);
            CHECK(st.minimapNear);
            st.data.mapgenie.markers[0].collectedCached = wasCollected;
            st.data.mapgenie.categories[m0.catIndex].enabled = wasEnabled;
            st.minimapNear = true;
            st.minimapNearSec = -1.0;
        }

        st.cfg = oldCfg;
        st.nativeMap = oldMap;
        tel = oldTel;
        std::printf("[PASS] Still map: drawn once, and again at any change\n");
    }

    {
        // Keys chosen in the settings, with real clicks and keys
        using namespace lmap;
        for (UINT vk = 1; vk < 0xFF; ++vk) CHECK(Config::parseKeyName(Config::keyName(vk), 0) == vk);
        CHECK(Config::keyLabel("F9") == L"F9" && Config::keyLabel("none") == L"\x2013" && !Config::keyLabel("0xDE").empty());
        const auto tmpDir = std::filesystem::temp_directory_path() / "leonidanativemap_keys_test";
        std::filesystem::remove_all(tmpDir);
        std::filesystem::create_directories(tmpDir);
        const auto oldIni = st.iniPath, oldBase = st.baseDir, oldProgress = st.data.progressPath;
        const Config oldCfg = st.cfg;
        const auto oldMap = st.nativeMap;
        st.baseDir = assetsDir;
        st.iniPath = tmpDir / "test.ini";
        st.data.progressPath = tmpDir / "progress.json";
        st.cfg = Config{};
        st.cfg.parseKeys();
        st.cfg.source = MapSource::MapGenie;
        st.nativeMap.active = true;
        st.menuOpen = true;
        st.setupOpen = false;
        st.hoveredMarker = st.pinnedMarker = {};
        st.activeTab = MenuTab::Settings;
        SharedBridge bridge;
        InputController input;
        input.setCallbacks([&](bool open) { st.menuOpen = open; st.leavePresetEditing(); });
        auto draw = [&] { ui.render(d2dCtx.Get(), st, icons, tel, 1920.0f, 1080.0f); };
        auto key = [&](UINT vk) { input.onKeyDown(st, bridge, tel, vk); };
        auto clickRow = [&](int setting) {
            draw();
            for (size_t i = 0; i < st.menuRows.size(); ++i) {
                if (st.menuRows[i].settingId != setting) continue;
                st.listScroll = std::clamp(i * 31.0f, 0.0f, st.listMaxScroll);
                input.onLButtonDown(st, bridge, tel, st.listRect.left + 40.0f, st.listRect.top + i * 31.0f + 15.0f - st.listScroll);
                draw();
                return true;
            }
            return false;
        };
        st.settingsOpen.fill(true);
        {
            CHECK(!clickRow(SET_PAUSE_MAP_RENDERER));  // unsupported host
            CHECK(!clickRow(SET_PAUSE_MAP_OVERFLOW));
            st.liveWorld = true;
            CHECK(!st.nativePauseMap() && !st.nativeOnly());
            CHECK(!clickRow(SET_PAUSE_MAP_OVERFLOW));
            Config saved;
            CHECK(clickRow(SET_PAUSE_MAP_RENDERER) && st.nativeOnly());
            CHECK(saved.load(st.iniPath) && saved.nativeMapPins && saved.viseIcons && saved.overlayEnabled);
            CHECK(saved.overlayOverflow && saved.source == MapSource::MapGenie);
            CHECK(saved.minimapMode == MinimapMode::Game && saved.liveWorldPins(true, true));
            st.settingsOpen.back() = false;
            CHECK(!clickRow(SET_PAUSE_MAP_OVERFLOW));
            st.settingsOpen.back() = true;
            CHECK(clickRow(SET_PAUSE_MAP_OVERFLOW));
            CHECK(saved.load(st.iniPath) && !saved.overlayOverflow && saved.nativeMapPins && saved.viseIcons);
            CHECK(clickRow(SET_PAUSE_MAP_RENDERER) && !st.nativePauseMap());
            CHECK(saved.load(st.iniPath) && !saved.nativeMapPins && !saved.overlayOverflow && saved.viseIcons);
            CHECK(!clickRow(SET_PAUSE_MAP_OVERFLOW));
            CHECK(clickRow(SET_PAUSE_MAP_RENDERER) && st.nativeOnly()); // no overflow, no extra overlay pass
            CHECK(clickRow(SET_PAUSE_MAP_OVERFLOW));
            CHECK(saved.load(st.iniPath) && saved.overlayOverflow && saved.nativeMapPins && saved.viseIcons);
            CHECK(clickRow(SET_PAUSE_MAP_RENDERER) && !st.nativePauseMap());
            std::puts("[PASS] Both settings default to Overlay and preserve explicit Game and Hide choices");
            st.liveWorld = false;
            std::puts("[PASS] Pause map renderer switches both ways and keeps VISE icons");
        }
        const int menu = SET_KEY_0 + static_cast<int>(KeyAction::Menu), collect = SET_KEY_0 + static_cast<int>(KeyAction::Collect);

        CHECK(clickRow(collect) && st.keyCapture == static_cast<int>(KeyAction::Collect) && st.typingText());
        saveShot(d2dCtx.Get(), rt.Get(), "touches-choix");
        key('N');  // the menu's own: refused, and the menu stays
        CHECK(st.keyCapture >= 0 && st.menuOpen && st.cfg.quickCollectKey == 'C');
        {
            // The delay's keys are the two to the right of P: '[' ']' on QWERTY, '^' '$' on a French AZERTY keyboard.
            // A layout that does not say keeps '[' and ']'. The texts name them as the keyboard does
            using lmap::delayKeysFrom;
            using lmap::withDelayKeyNames;
            CHECK(delayKeysFrom(VK_OEM_4, VK_OEM_6).standard() && delayKeysFrom(0, 0).standard());
            CHECK(delayKeysFrom(0x1A, 0x1B).standard() && delayKeysFrom(VK_OEM_6, VK_OEM_6).standard());
            const lmap::DelayKeys azerty = delayKeysFrom(VK_OEM_6, VK_OEM_1);
            CHECK(!azerty.standard() && azerty.minus == VK_OEM_6 && azerty.plus == VK_OEM_1 && azerty.has(VK_OEM_1) && !azerty.has(VK_OEM_4));
            CHECK(withDelayKeyNames(L"Fixe, à régler à la main avec [ et ]", L"^", L"$", false) == L"Fixe, à régler à la main avec ^ et $");
            CHECK(withDelayKeyNames(L"/ Chercher · [/] Sync. · Échap Fermer", L"^", L"$", false) == L"/ Chercher · ^/$ Sync. · Échap Fermer");
            CHECK(withDelayKeyNames(L"%d/%d  |  [%ls] Menu  [%ls] Affichage  [[/]] Sync. %d ms", L"^", L"$", true) ==
                  L"%d/%d  |  [%ls] Menu  [%ls] Affichage  [^/$] Sync. %d ms");
            CHECK(withDelayKeyNames(L"%d ms (en avance : Ctrl+Maj+], en retard : Ctrl+Maj+[)", L"^", L"$", true) ==
                  L"%d ms (en avance : Ctrl+Maj+$, en retard : Ctrl+Maj+^)");
            CHECK(withDelayKeyNames(L"%d ms ([ / ])", L"%", L"+", true) == L"%d ms (%% / +)");
            CHECK(withDelayKeyNames(L"([ / ])", L"%", L"+", false) == L"(% / +)" && withDelayKeyNames(L"([ / ])", L"", L"$", false) == L"([ / ])");
            // This keyboard's own: both refused for an action, and shown by their names in every text that has them
            const lmap::DelayKeys mine = lmap::delayKeys();
            CHECK(mine.minus != mine.plus && lmap::repeatsWhileHeld(mine.minus) && lmap::repeatsWhileHeld(mine.plus));
            for (const char* textId : {"setup.sync.fixed", "ui.click_map_to_return_tab_source", "ui.motion_sync_delay"}) {
                const std::wstring shown = lmap::showDelayKeys(st.texts.text(textId));
                CHECK(mine.standard() ? shown == st.texts.text(textId) : shown.find(lmap::delayKeyName(mine.minus)) != std::wstring::npos);
            }
        }
        for (UINT vk : {UINT{VK_SHIFT}, UINT{VK_RETURN}, UINT{VK_UP}, lmap::delayKeys().minus, lmap::delayKeys().plus}) key(vk);
        CHECK(st.keyCapture >= 0 && st.cfg.quickCollectKey == 'C');
        key(VK_F9);
        CHECK(st.keyCapture < 0 && st.cfg.quickCollectKey == VK_F9 && st.cfg.quickCollectKeyName == "F9");
        CHECK(st.typingText());  // the same press, coming through ViceHook, does nothing
        st.animTime += 0.5;
        CHECK(!st.typingText());
        CHECK(clickRow(collect));
        key(VK_ESCAPE);
        CHECK(st.keyCapture < 0 && st.menuOpen && st.cfg.quickCollectKey == VK_F9);

        // No key at all, except for the menu: nothing would open it any more
        CHECK(clickRow(collect));
        key(VK_BACK);
        CHECK(st.cfg.quickCollectKey == 0 && st.keyCapture < 0);
        CHECK(clickRow(menu));
        key(VK_BACK);
        CHECK(st.cfg.menuKey == 'N' && st.keyCapture >= 0);
        key(0xDE);  // a key without a name of its own
        CHECK(st.cfg.menuKey == 0xDE);
        Config written;
        CHECK(written.load(st.iniPath) && written.quickCollectKey == 0 && written.menuKey == 0xDE && written.quickTeleportKey == 'G');

        // A click elsewhere gives up, the menu closing too
        CHECK(clickRow(collect) && clickRow(SET_SHOW_BANNER) && st.keyCapture < 0);
        CHECK(clickRow(SET_KEYS_RESET) && st.cfg.menuKey == 'N' && st.cfg.quickCollectKey == 'C' && st.cfg.quickSourceKeyName == "TAB");

        // The open menu uses the keys chosen
        st.animTime += 0.5;
        st.pinnedMarker = {MapSource::MapGenie, 5};
        const bool before = st.data.getMarker(st.pinnedMarker)->collectedCached;
        st.cfg.setKey(KeyAction::Collect, 'K');
        st.cfg.setKey(KeyAction::Source, 'J');
        key('C');
        key(VK_TAB);
        CHECK(st.data.getMarker(st.pinnedMarker)->collectedCached == before && st.cfg.source == MapSource::MapGenie);
        key('K');
        CHECK(st.data.getMarker(st.pinnedMarker)->collectedCached != before);
        draw();
        saveShot(d2dCtx.Get(), rt.Get(), "touches-reglages");
        key('K');
        key('J');  // the source is chosen in Chinese only
        CHECK(st.data.getMarker(st.pinnedMarker)->collectedCached == before && st.cfg.source == MapSource::MapGenie);
        const auto drawn = [&](int id) {
            return std::any_of(st.buttons.begin(), st.buttons.end(), [&](const auto& b) { return b.id == id; });
        };
        const auto listed = [&](int id) {
            return std::any_of(st.menuRows.begin(), st.menuRows.end(), [&](const MenuListRow& r) { return r.settingId == id; });
        };
        const int sourceRow = SET_KEY_0 + static_cast<int>(KeyAction::Source);
        const auto choice = [&](bool wanted, const char* shot) {
            st.activeTab = MenuTab::Settings;
            draw();
            if (listed(sourceRow) != wanted || !listed(collect)) return false;
            st.activeTab = MenuTab::Filters;
            draw();
            saveShot(d2dCtx.Get(), rt.Get(), shot);
            for (int id : {BTN_SRC_GAMERSKY, BTN_SRC_MAPGENIE, BTN_SRC_BOTH}) if (drawn(id) != wanted) return false;
            return drawn(BTN_PRESET_CORE) && drawn(BTN_HIDE_COLLECTED);
        };
        CHECK(choice(false, "filtres-sans-source"));
        // Its key can be another action's, and does one thing only
        st.activeTab = MenuTab::Settings;
        draw();
        CHECK(clickRow(collect));
        key('J');
        CHECK(st.keyCapture < 0 && st.cfg.quickCollectKey == 'J' && st.cfg.quickSourceKey == 0);
        st.animTime += 0.5;
        st.cfg.uiLanguage = "zh";
        CHECK(choice(true, "filtres-chinois"));
        st.cfg.setKey(KeyAction::Source, 'U' + 1);
        key('U' + 1);
        CHECK(st.cfg.source == MapSource::Both);
        // Another language with a source not converted yet: the choice stays until it is MapGenie
        st.cfg.uiLanguage = "en";
        CHECK(choice(true, "filtres-source-restante"));
        key('U' + 1);
        CHECK(st.cfg.source == MapSource::Gamersky);
        key('U' + 1);
        CHECK(st.cfg.source == MapSource::MapGenie && choice(false, "filtres-revenu"));

        st.menuOpen = false;
        st.pinnedMarker = {};
        st.toastTimer = 0.0;
        st.iniPath = oldIni;
        st.baseDir = oldBase;
        st.data.progressPath = oldProgress;
        st.cfg = oldCfg;
        st.nativeMap = oldMap;
        std::filesystem::remove_all(tmpDir);
        std::printf("[PASS] Keys chosen in the settings: taken, refused, removed, saved, used by the open menu\n");
    }

    // The theme: one click at the top of the settings, icons and menus follow; the settings in sections
    {
        const auto oldCfg = st.cfg;
        const auto oldIni = st.iniPath;
        const auto oldBase = st.baseDir;
        st.baseDir = assetsDir;
        st.iniPath = std::filesystem::temp_directory_path() / "leonidanativemap_theme_test.ini";
        lmap::SharedBridge bridge;
        lmap::InputController input;
        st.menuOpen = true;
        st.setupOpen = false;
        st.nativeMap.active = true;
        st.cfg.source = lmap::MapSource::MapGenie;
        st.cfg.hideCollected = false;
        st.cfg.showMapBanner = st.cfg.showTracker = true;
        st.cfg.iconStyle = 2;
        st.data.mapgenie.applyPresetCoreCollectibles();
        st.activeTab = lmap::MenuTab::Settings;
        st.settingsOpen = {true, true, false, false, false, false};
        st.listScroll = 0.0f;
        auto draw = [&] { for (int i = 0; i < 40; ++i) ui.render(d2dCtx.Get(), st, icons, tel, 1920.0f, 1080.0f); };
        auto click = [&](float x, float y) {
            input.onLButtonDown(st, bridge, tel, x, y);
            st.mouseX = st.mouseY = 0.0f;
            draw();
        };
        auto theme = [&](int i) {
            for (const auto& b : st.buttons) {
                if (b.id != lmap::BTN_THEME_0 + i) continue;
                if (b.rect.right > st.menuRect.right || b.rect.bottom > st.listRect.top) return false;
                click((b.rect.left + b.rect.right) * 0.5f, (b.rect.top + b.rect.bottom) * 0.5f);
                return st.cfg.iconStyle == i;
            }
            return false;
        };
        auto settings = [&] {
            return std::count_if(st.menuRows.begin(), st.menuRows.end(), [](const auto& r) { return r.kind == lmap::MenuListRow::Kind::SettingItem; });
        };
        draw();
        const auto atFirst = settings();
        for (int s = 0; s < lmap::OverlayAppState::kSettingSections; ++s) {  // each title opens and closes its section
            const auto before = settings();
            for (int twice = 0; twice < 2; ++twice) {
                const auto row = std::find_if(st.menuRows.begin(), st.menuRows.end(),
                    [&](const auto& r) { return r.kind == lmap::MenuListRow::Kind::Section && r.groupIdx == s; });
                CHECK(row != st.menuRows.end());
                click(st.listRect.left + 60.0f, st.listRect.top + (row - st.menuRows.begin()) * 31.0f - st.listScroll + 15.0f);
                CHECK((settings() != before) == (twice == 0));
            }
        }
        CHECK(settings() == atFirst);
        for (const std::string lang : {"en", "de", "ru", "zh", "es", "pt-BR", "it", "pl", "fr", "ar"}) {  // the version beside each title
            st.texts.load(assetsDir / "data" / "lang", lang);
            draw();
            saveShot(d2dCtx.Get(), rt.Get(), "reglages-version-" + lang);
        }
        st.texts.load(assetsDir / "data" / "lang", st.cfg.uiLanguage);
        st.settingsOpen.fill(true);
        draw();
        CHECK(settings() == 41);  // none lost (the achievements' messages: 41; the badges': 40; before: the Route key: 32, the controller menu: 33, the search circle: 34, the districts: 35, the copies: 36, the resync: 37, the surveys and their key: 39, the key for the found markers: 40; one less without the source key, in Chinese only)
        {
            const auto row = std::find_if(st.menuRows.begin(), st.menuRows.end(),
                [](const auto& r) { return r.kind == lmap::MenuListRow::Kind::SettingItem && r.settingId == lmap::SET_SURVEYS; });
            CHECK(row != st.menuRows.end() && !st.cfg.surveys);
            const float scroll = st.listScroll;
            const float at = (row - st.menuRows.begin()) * 31.0f + 15.0f;
            st.listScroll = std::max(0.0f, at - 100.0f);  // in view
            draw();
            click(st.listRect.left + 60.0f, st.listRect.top + at - st.listScroll);
            CHECK(st.cfg.surveys);
            saveShot(d2dCtx.Get(), rt.Get(), "releves-reglage");
            click(st.listRect.left + 60.0f, st.listRect.top + at - st.listScroll);
            CHECK(!st.cfg.surveys);
            st.listScroll = scroll;
            draw();
        }
        {
            // The card shows its whole text: over the game's map it cannot be scrolled
            using namespace lmap;
            const auto pinnedBefore = st.pinnedMarker, hoveredBefore = st.hoveredMarker;
            const bool menuBefore = st.menuOpen, hoverBefore = st.cfg.showDetailOnHover;
            const float mxBefore = st.mouseX, myBefore = st.mouseY;
            CHECK(st.data.applyMarkerLanguage(assetsDir / "data", "fr"));
            st.cfg.showDetailOnHover = true;
            st.pinnedMarker = {};
            st.menuOpen = false;
            st.mouseX = st.mouseY = 1.0f;
            const auto hover = [&](const std::string& key, float w, float h) {
                st.hoveredMarker = st.data.refOf(key);
                st.detailScroll = 0.0f;
                ui.render(d2dCtx.Get(), st, icons, tel, w, h);
                return st.hoveredMarker.valid();
            };
            const auto tall = [&] { return st.detailRect.bottom - st.detailRect.top; };
            int guides = 0;
            for (const auto& m : st.data.mapgenie.markers) {
                if (m.displayDescription().size() < 700) continue;
                ++guides;
                for (const auto& [w, h] : {std::pair{1920.0f, 1080.0f}, std::pair{3412.0f, 960.0f}}) {
                    CHECK(hover(m.progressKey, w, h) && st.detailRect.bottom <= h && st.detailRect.left >= 0.0f && st.detailRect.right <= w);
                    if (st.detailMaxScroll > 0.0f) std::printf("card cut: %s at %.0fx%.0f, %.0f left\n", m.progressKey.c_str(), w, h, st.detailMaxScroll);
                    CHECK(st.detailMaxScroll == 0.0f);
                }
            }
            CHECK(guides > 50);
            {
                // What there is to do (issue 52): a text in every language, shown whole, and no row when the name says enough
                const Translations saved = st.texts;
                std::set<std::string> keys;
                for (const auto* set : {&st.data.mapgenie, &st.data.gamersky})
                    for (const auto& c : set->categories)
                        if (const char* k = todoKey(c.id)) keys.insert(k);
                CHECK(keys.size() == 30);  // each text has a category
                CHECK(std::string(todoKey(29060)) == "todo.bridge" && std::string(todoKey(29155)) == "todo.collect" &&
                      std::string(todoKey(29163)) == "todo.scan" && !todoKey(29021) && !todoKey(29036));
                for (const std::string lang : {"fr", "en", "de", "ru", "zh", "es", "pt-BR", "it", "pl", "ar"}) {
                    st.texts.load(assetsDir / "data" / "lang", "en");
                    std::vector<std::wstring> english;
                    for (const auto& k : keys) english.push_back(st.texts.text(k.c_str()));
                    st.texts.load(assetsDir / "data" / "lang", lang);
                    size_t i = 0;
                    for (const auto& k : keys) CHECK((st.texts.text(k.c_str()) == english[i++]) == (lang == "en"));
                    for (const int cat : {29060, 29059, 29019, 29065, 29182, 29270, 29021}) {
                        for (const auto& m : st.data.mapgenie.markers) {
                            if (m.catId != cat) continue;
                            CHECK(hover(m.progressKey, 1920.0f, 1080.0f) && st.detailMaxScroll == 0.0f);
                            saveShot(d2dCtx.Get(), rt.Get(), "a-faire-" + lang + "-" + std::to_string(cat));
                            break;
                        }
                    }
                }
                st.texts = saved;
            }
            CHECK(hover("mg:1090136", 3412.0f, 960.0f) && tall() > 400.0f);  // a long bank guide
            CHECK(hover("mg:1090136", 1920.0f, 1080.0f));
            saveShot(d2dCtx.Get(), rt.Get(), "fiche-longue");
            CHECK(hover("mg:1090136", 3412.0f, 960.0f));
            // Under the pointer: on the other side. A short text keeps the card as it was
            const auto was = st.detailRect;
            st.mouseX = (was.left + was.right) * 0.5f;
            st.mouseY = was.top + 200.0f;
            CHECK(hover("mg:1090136", 3412.0f, 960.0f) && st.detailRect.right < was.left && st.detailRect.left > 0.0f);
            st.mouseX = st.mouseY = 1.0f;
            std::string brief;
            for (const auto& m : st.data.mapgenie.markers) if (brief.empty() && m.displayDescription().size() < 60) brief = m.progressKey;
            CHECK(hover(brief, 1920.0f, 1080.0f) && tall() == 310.0f);
            // A small window: what is left is scrolled in the menu, no further than the end
            st.menuOpen = true;
            st.pinnedMarker = st.data.refOf("mg:1090136");
            ui.render(d2dCtx.Get(), st, icons, tel, 1024.0f, 576.0f);
            CHECK(st.detailMaxScroll > 100.0f && st.detailRect.bottom <= 576.0f);
            for (int i = 0; i < 200; ++i) input.onMouseWheel(st, st.detailRect.left + 40.0f, st.detailRect.top + 120.0f, -120);
            CHECK(st.detailScroll == st.detailMaxScroll);
            st.data.applyMarkerLanguage(assetsDir / "data", st.cfg.uiLanguage);
            st.pinnedMarker = pinnedBefore;
            st.hoveredMarker = hoveredBefore;
            st.menuOpen = menuBefore;
            st.cfg.showDetailOnHover = hoverBefore;
            st.mouseX = mxBefore;
            st.mouseY = myBefore;
            st.detailScroll = 0.0f;
            draw();
        }
        {
            // The card: pictures, place and note of the player's own (marker_edits.h)
            using namespace lmap;
            const auto baseBefore = st.baseDir;
            const auto pinnedBefore = st.pinnedMarker;
            const int circleBefore = st.data.searchCircleM;
            st.baseDir = std::filesystem::temp_directory_path() / "leonida_test_card";
            std::filesystem::remove_all(st.baseDir);
            std::filesystem::create_directories(st.baseDir / "releves" / "photos");
            st.edits.load(st.baseDir / "releves" / "fiches.json");
            const std::string key = "mg:1097923";
            const MarkerRef ref = st.data.refOf(key);
            CHECK(ref.valid());
            const Marker origin = *st.data.getMarker(ref);
            const auto has = [&](int id) { return std::any_of(st.buttons.begin(), st.buttons.end(), [&](const auto& b) { return b.id == id; }); };
            const auto press = [&](int id) {
                const auto b = std::find_if(st.buttons.begin(), st.buttons.end(), [&](const auto& x) { return x.id == id; });
                if (b == st.buttons.end()) return false;
                click((b->rect.left + b->rect.right) * 0.5f, (b->rect.top + b->rect.bottom) * 0.5f);
                return true;
            };
            const auto drawPhoto = [&] { for (int i = 0; i < 40; ++i) { draw(); if (!ui.pictureUnfinished()) return true; Sleep(5); } return false; };
            st.detailScroll = 0.0f;
            st.pinnedMarker = ref;
            draw();
            CHECK(!has(BTN_PHOTO_DELETE) && !has(BTN_PLACE_HERE) && !has(BTN_PLACE_ORIGINAL) && has(BTN_NOTE_EDIT));
            const float plain = st.detailRect.bottom - st.detailRect.top;
            {
                // The picture delivered with the mod: shown while the player has none, never his to delete
                CHECK(st.loadShippedPhotos() == 0);
                const auto folder = st.baseDir / "data" / "photos";
                std::filesystem::create_directories(folder);
                std::filesystem::copy_file(assetsDir / "data" / "photos" / "1097923.jpg", folder / "1097923.jpg");
                CHECK(st.loadShippedPhotos() == 1 && drawPhoto());
                CHECK(st.card.shipped && st.card.photos.size() == 1 && st.detailRect.bottom - st.detailRect.top > plain + 60.0f);
                CHECK(!has(BTN_PHOTO_DELETE) && !has(BTN_PHOTO_MAIN) && !has(BTN_PHOTO_NEXT) && !has(BTN_PHOTO_SHARE) && has(BTN_NOTE_EDIT));
                saveShot(d2dCtx.Get(), rt.Get(), "fiche-photo-livree");
                SurveyIndex none = st.surveys;
                SurveyRecord own;
                own.id = "own"; own.marker = key; own.link = MarkerLink::Near; own.photos = {"own-0.jpg"};
                const auto ownFile = st.baseDir / "releves" / "photos" / "own-0.jpg";
                std::filesystem::copy_file(folder / "1097923.jpg", ownFile);
                st.surveys.add(own);
                CHECK(drawPhoto());
                CHECK(!st.card.shipped && st.card.photos == std::vector<std::string>{"own-0.jpg"} && has(BTN_PHOTO_DELETE));  // his own first
                {
                    // Shared: a copy ready for data/photos, under the marker's number; the next one takes its place
                    const auto shared = st.baseDir / OverlayAppState::kShareFolder / "1097923.jpg";
                    Picture big;
                    big.w = 1280; big.h = 720;
                    big.bgra.assign(static_cast<size_t>(big.w) * big.h * 4, 255);
                    for (int y = 0; y < 40; ++y) for (int x = 0; x < big.w; ++x) big.bgra[(static_cast<size_t>(y) * big.w + x) * 4 + 1] = 0;  // the compass
                    const auto asJpeg = encodeJpeg(big);
                    std::ofstream(ownFile, std::ios::binary | std::ios::trunc).write(reinterpret_cast<const char*>(asJpeg.data()), static_cast<std::streamsize>(asJpeg.size()));
                    CHECK(st.shareName() == "1097923.jpg" && has(BTN_PHOTO_SHARE) && !std::filesystem::exists(shared));
                    saveShot(d2dCtx.Get(), rt.Get(), "fiche-photo-partager");
                    CHECK(press(BTN_PHOTO_SHARE) && std::filesystem::exists(shared));
                    Picture back;
                    CHECK(decodePhoto(shared, 2000, back) && back.w == kCardPhotoW && back.h == kCardPhotoH && back.bgra[1] > 230);
                    CHECK(st.toastText.find(L"photos-to-share\\1097923.jpg") != std::wstring::npos);
                    draw();
                    saveShot(d2dCtx.Get(), rt.Get(), "fiche-photo-partagee");
                    CHECK(press(BTN_PHOTO_SHARE));
                    std::filesystem::remove(ownFile);  // nothing to copy: said, and the copy already there is kept
                    CHECK(press(BTN_PHOTO_SHARE) && st.toastText == L"Photo not copied: photos-to-share\\1097923.jpg" && std::filesystem::exists(shared));
                    std::filesystem::copy_file(folder / "1097923.jpg", ownFile);
                    st.toastTimer = 0.0;
                }
                st.badPhotos.insert("own-0.jpg");  // his own gone: the one delivered again
                CHECK(drawPhoto() && st.card.shipped && !has(BTN_PHOTO_DELETE));
                std::filesystem::remove(ownFile);
                st.surveys = none;
                st.badPhotos.clear();
                st.searchDirty = true;
                st.data.searchCircleM = 200;  // its place still to be found: no picture
                draw();
                CHECK(!has(BTN_PHOTO_NEXT) && std::fabs(st.detailRect.bottom - st.detailRect.top) < plain + 60.0f);
                st.data.searchCircleM = circleBefore;
                std::filesystem::remove_all(folder);
                CHECK(st.loadShippedPhotos() == 0);
                draw();
                CHECK(!st.card.shipped && st.card.photos.empty());
                // Every one in the mod is a marker's, and can be read
                size_t shipped = 0;
                for (const auto& f : std::filesystem::directory_iterator(assetsDir / "data" / "photos")) {
                    Picture p;
                    CHECK(st.data.refOf("mg:" + f.path().stem().string()).valid());
                    CHECK(decodePhoto(f.path(), 780, p) && p.w == 768 && p.h == 432);
                    ++shipped;
                }
                CHECK(shipped >= 36);
            }
            SurveyRecord r;
            r.id = "a"; r.marker = key; r.link = MarkerLink::Near; r.x = origin.wx + 12.0; r.y = origin.wy; r.z = 5.0;
            for (int i = 0; i < 3; ++i) {
                Picture p;
                p.w = 640; p.h = 360;
                for (int y = 0; y < p.h; ++y) for (int x = 0; x < p.w; ++x) {
                    const uint8_t v = static_cast<uint8_t>(60 + 40 * i + (x / 40 + y / 40) % 2 * 60);
                    p.bgra.insert(p.bgra.end(), {v, static_cast<uint8_t>(v / 2), static_cast<uint8_t>(255 - v), 255});
                }
                const auto jpeg = encodeJpeg(p);
                r.photos.push_back("a-" + std::to_string(i) + ".jpg");
                std::ofstream(st.baseDir / "releves" / "photos" / r.photos.back(), std::ios::binary).write(reinterpret_cast<const char*>(jpeg.data()), static_cast<std::streamsize>(jpeg.size()));
            }
            r.photos.push_back("gone.jpg");
            st.surveys.add(r);
            for (int look = 0; look < 4; ++look) {
                st.cfg.iconStyle = look;
                CHECK(drawPhoto());
                saveShot(d2dCtx.Get(), rt.Get(), ("fiche-photo-" + std::to_string(look)).c_str());
            }
            CHECK(st.detailRect.bottom - st.detailRect.top > plain + 150.0f && st.detailRect.bottom <= st.viewH);
            CHECK(st.card.photos.size() == 4 && press(BTN_PHOTO_NEXT) && st.card.index == 1);
            CHECK(press(BTN_PHOTO_MAIN) && st.card.index == 0);
            draw();
            CHECK(st.card.photos.front() == "a-1.jpg" && st.edits.find(key)->mainPhoto == "a-1.jpg");
            CHECK(press(BTN_PHOTO_DELETE) && st.photoToDelete.empty());
            draw();
            CHECK(press(BTN_PHOTO_NEXT));  // something else: no longer armed
            draw();
            CHECK(press(BTN_PHOTO_PREV) && press(BTN_PHOTO_DELETE) && st.photoToDelete.empty());
            draw();
            CHECK(press(BTN_PHOTO_DELETE) && st.photoToDelete == "a-1.jpg");
            draw();
            CHECK(st.card.photos.size() == 3 && !(st.edits.find(key) && !st.edits.find(key)->mainPhoto.empty()));
            CHECK(press(BTN_PHOTO_PREV));  // to the one that is gone
            CHECK(drawPhoto());
            CHECK(st.card.photos.size() == 2);  // passed over

            CHECK(press(BTN_PLACE_HERE) && st.data.getMarker(ref)->wx == r.x && st.data.getMarker(ref)->moved);
            draw();
            saveShot(d2dCtx.Get(), rt.Get(), "fiche-precisee");
            RouteRequest route;
            bridge.takeRoute(route);
            st.routeMarker = ref;
            CHECK(!has(BTN_PLACE_HERE) && press(BTN_PLACE_ORIGINAL) && st.data.getMarker(ref)->wx == origin.wx);
            CHECK(bridge.takeRoute(route) && std::fabs(route.wx - origin.wx - st.cfg.offsetWx) < 0.01);  // the route follows
            st.routeMarker = {};
            draw();
            CHECK(has(BTN_PLACE_HERE));
            {
                // The same in each language, every one with these texts of its own
                const lmap::Translations savedTexts = st.texts;
                st.texts.load(assetsDir / "data" / "lang", "en");
                const std::wstring english = st.texts.text("ui.note_edit");
                for (const std::string lang : {"fr", "en", "de", "ru", "zh", "es", "pt-BR", "it", "pl", "ar"}) {
                    st.texts.load(assetsDir / "data" / "lang", lang);
                    CHECK((st.texts.text("ui.note_edit") == english) == (lang == "en"));
                    st.card.index = 1;
                    CHECK(drawPhoto());
                    saveShot(d2dCtx.Get(), rt.Get(), "fiche-langue-" + lang);
                }
                st.card.index = 0;
                st.texts = savedTexts;
                draw();
            }

            // The note: every key is its own, given up only when asked twice, kept when the menu goes
            CHECK(press(BTN_NOTE_EDIT) && st.noteEditing && st.typingText());
            draw();
            const std::wstring guide = st.note.text();
            const bool collected = st.data.getMarker(ref)->collectedCached;
            for (wchar_t c : std::wstring(L"CGNUP")) {
                input.onKeyDown(st, bridge, tel, c);
                input.onChar(st, c);
            }
            input.onKeyDown(st, bridge, tel, VK_RETURN);
            input.onChar(st, L'\r');
            input.onChar(st, L'é');
            CHECK(st.note.text() == guide + L"CGNUP\né" && st.menuOpen && st.data.getMarker(ref)->collectedCached == collected);
            draw();
            CHECK(st.noteLines);
            saveShot(d2dCtx.Get(), rt.Get(), "fiche-note");
            input.onKeyDown(st, bridge, tel, VK_UP);
            CHECK(st.note.caret() < st.note.text().size());
            draw();
            input.onKeyDown(st, bridge, tel, VK_ESCAPE);
            CHECK(st.noteEditing);
            CHECK(!press(BTN_DETAIL_COLLECT) && st.noteEditing);
            click(st.listRect.left + 60.0f, st.listRect.top + 40.0f);
            CHECK(st.noteEditing && st.pinnedMarker == ref);
            st.leaveNote(true);  // as the menu closes
            draw();
            CHECK(press(BTN_NOTE_EDIT) && st.note.text() == guide + L"CGNUP\né");
            draw();
            CHECK(press(BTN_NOTE_SAVE) && !st.noteEditing && st.data.getMarker(ref)->displayDescription() == guide + L"CGNUP\né");
            draw();
            CHECK(press(BTN_NOTE_EDIT));
            input.onKeyDown(st, bridge, tel, VK_ESCAPE);  // nothing changed: at once
            CHECK(!st.noteEditing);
            draw();
            CHECK(press(BTN_NOTE_EDIT));
            draw();
            CHECK(press(BTN_NOTE_ORIGINAL) && st.data.getMarker(ref)->wnoteOwn.empty());
            // In a search circle: neither picture, place nor note
            st.data.searchCircleM = 100;
            draw();
            if (st.data.vague(*st.data.getMarker(ref))) CHECK(!has(BTN_PHOTO_DELETE) && !has(BTN_PLACE_HERE) && !has(BTN_NOTE_EDIT));
            st.data.searchCircleM = circleBefore;
            st.data.applyEdit(key, nullptr);
            st.surveys = {};
            st.edits = {};
            st.pinnedMarker = pinnedBefore;
            st.baseDir = baseBefore;
            draw();
            std::printf("[PASS] Card: pictures, place and note of the player's own\n");
        }
        {
            // The search circle in the settings: a click goes to the next size
            const auto row = std::find_if(st.menuRows.begin(), st.menuRows.end(),
                [](const auto& r) { return r.kind == lmap::MenuListRow::Kind::SettingItem && r.settingId == lmap::SET_SEARCH_CIRCLE; });
            CHECK(row != st.menuRows.end());
            st.cfg.searchCircleM = 0;
            click(st.listRect.left + 60.0f, st.listRect.top + (row - st.menuRows.begin()) * 31.0f - st.listScroll + 15.0f);
            CHECK(st.cfg.searchCircleM == 25 && st.data.searchCircleM == 25);
            // The card of a marker in a circle: no guide text, a button for the exact spot
            st.cfg.searchCircleM = st.data.searchCircleM = 100;
            lmap::MarkerRef vagueRef;
            for (int i = 0; i < static_cast<int>(st.data.mapgenie.markers.size()) && !vagueRef.valid(); ++i) {
                const auto& vm = st.data.mapgenie.markers[i];
                if (vm.catIndex >= 0 && st.data.vague(vm) && !vm.displayDescription().empty()) vagueRef = {lmap::MapSource::MapGenie, i};
            }
            CHECK(vagueRef.valid());
            st.pinnedMarker = vagueRef;
            draw();
            saveShot(d2dCtx.Get(), rt.Get(), "cercle-fiche");
            const auto reveal = std::find_if(st.buttons.begin(), st.buttons.end(), [](const auto& b) { return b.id == lmap::BTN_DETAIL_REVEAL; });
            CHECK(reveal != st.buttons.end());
            click((reveal->rect.left + reveal->rect.right) * 0.5f, (reveal->rect.top + reveal->rect.bottom) * 0.5f);
            CHECK(!st.data.vague(*st.data.getMarker(vagueRef)) &&
                  std::none_of(st.buttons.begin(), st.buttons.end(), [](const auto& b) { return b.id == lmap::BTN_DETAIL_REVEAL; }));
            st.data.mapgenie.markers[vagueRef.index].revealed = false;
            st.pinnedMarker = {};
            st.cfg.searchCircleM = st.data.searchCircleM = 0;
        }
        {
            // Going back to a copy of the progress, with real clicks: two for the copy, any other gives up
            namespace fs = std::filesystem;
            const auto dir = fs::temp_directory_path() / "leonida_restore_test";
            fs::remove_all(dir);
            fs::create_directories(dir / "backups");
            const auto savedPath = st.data.progressPath;
            const auto savedProgress = st.data.progress;
            const bool savedSync = st.cfg.gameSync;
            st.cfg.gameSync = true;
            st.data.progressPath = dir / "progress.json";
            std::vector<std::string> some;
            for (const auto& m : st.data.mapgenie.markers) if (m.catIndex >= 0 && some.size() < 40) some.push_back(m.progressKey);
            const auto recount = [&] { for (auto* ds : {&st.data.gamersky, &st.data.mapgenie}) ds->recountCollected(st.data.progress); };
            const auto counted = [&] { int n = 0; for (const auto& c : st.data.mapgenie.categories) n += c.collectedCount; return n; };
            const auto clickRow = [&](int id) {
                const auto row = std::find_if(st.menuRows.begin(), st.menuRows.end(),
                    [&](const auto& r) { return r.kind == lmap::MenuListRow::Kind::SettingItem && r.settingId == id; });
                if (row == st.menuRows.end()) return false;
                const float top = (row - st.menuRows.begin()) * 31.0f;
                st.listScroll = std::clamp(top - 60.0f, 0.0f, st.listMaxScroll);
                click(st.listRect.left + 60.0f, st.listRect.top + top - st.listScroll + 15.0f);
                return true;
            };
            st.data.progress = {};
            recount();
            CHECK(clickRow(lmap::SET_RESTORE) && !st.restoreOpen && st.toastText == st.texts.text("input.restore_none"));
            for (const auto& [day, n] : {std::pair{"20261220", 10}, std::pair{"20261221", 25}, std::pair{"20261222", 40}}) {
                st.data.progress.collected = {some.begin(), some.begin() + n};
                CHECK(st.data.saveProgress() && lmap::ProgressStore::keepDatedCopy(st.data.progressPath, day));
            }
            std::ofstream(dir / "backups" / "progress-20261219.json") << "{";
            recount();
            CHECK(counted() == 40);
            CHECK(clickRow(lmap::SET_RESTORE) && st.restoreOpen && st.progressCopies.size() == 4 && settings() == 46);  // and the note
            CHECK(clickRow(lmap::SET_RESTORE_NOTE) && st.restoreOpen);
            const int C0 = lmap::SET_RESTORE_COPY_0;
            CHECK(clickRow(C0) && st.restoreArmed < 0 && clickRow(C0 + 3) && st.restoreArmed < 0);  // the same as now, unreadable
            CHECK(clickRow(C0 + 1) && st.restoreArmed == 1 && clickRow(C0 + 1) && counted() == 40);   // a double click is one click
            CHECK(clickRow(C0 + 2) && st.restoreArmed == 2);                                          // another copy: asked again
            st.animTime += 1.0;
            CHECK(clickRow(lmap::SET_COLLECT_SOUND) && st.restoreArmed < 0 && clickRow(lmap::SET_COLLECT_SOUND));
            CHECK(clickRow(C0 + 2) && st.restoreArmed == 2);
            click(st.listRect.left + 60.0f, st.listRect.top - 4.0f);
            CHECK(st.restoreArmed < 0 && counted() == 40);
            // The progress of now, on no copy: put aside, in the list
            st.data.progress.collected = {some.begin(), some.begin() + 33};
            recount();
            CHECK(clickRow(C0 + 1));
            if (std::getenv("LEONIDA_SHOTS")) saveShot(d2dCtx.Get(), rt.Get(), "restaurer-demande");
            st.animTime += 1.0;
            CHECK(clickRow(C0 + 1) && counted() == 25 && st.data.progress.collected.size() == 25 && st.searchDirty);
            CHECK(st.progressCopies.size() == 5 && st.progressCopies[0].beforeRestore() && st.progressCopies[0].collected.size() == 33);
            CHECK(st.restoreArmed < 0 && st.restoreOpen);
            const lmap::Translations savedTexts = st.texts;
            for (const std::string lang : {"fr", "en", "de", "ru", "zh", "es", "pt-BR", "it", "pl", "ar"}) {
                st.texts.load(assetsDir / "data" / "lang", lang);
                const std::wstring months = st.texts.text("ui.restore_months");
                CHECK(std::count(months.begin(), months.end(), L'|') == 11);
                for (const char* format : {"ui.restore_day", "ui.restore_before"}) {
                    CHECK(lmap::copyLabel(st.texts.text(format), months, "20261221-140512").find(L'{') == std::wstring::npos);
                }
                st.toastTimer = 0.0;
                draw();
                saveShot(d2dCtx.Get(), rt.Get(), "restaurer-" + lang);
            }
            CHECK(lmap::copyLabel(L"{day} {month}, {time}", L"a|b", "20260203-140512") == L"3 02, 14:05");
            st.texts = savedTexts;
            // Back to where it was
            CHECK(clickRow(C0));
            st.animTime += 1.0;
            CHECK(clickRow(C0) && counted() == 33);
            // Closed with the menu, or by its own line
            CHECK(clickRow(lmap::SET_RESTORE) && !st.restoreOpen && settings() == 41);
            CHECK(clickRow(lmap::SET_RESTORE) && st.restoreOpen);
            st.leavePresetEditing();
            draw();
            CHECK(!st.restoreOpen && settings() == 41);
            {
                // Resync to the loaded save (#26): asked at the first click, sent to the game's side at the second
                CHECK(clickRow(lmap::SET_RESYNC) && st.resyncArmed && !st.resyncWaiting);
                CHECK(clickRow(lmap::SET_RESYNC) && st.resyncArmed && !st.resyncWaiting);  // a double click is one click
                CHECK(clickRow(lmap::SET_COLLECT_SOUND) && !st.resyncArmed && clickRow(lmap::SET_COLLECT_SOUND));
                CHECK(clickRow(lmap::SET_RESYNC) && st.resyncArmed && !bridge.resyncRequested.load());
                st.animTime += 1.0;
                CHECK(clickRow(lmap::SET_RESYNC) && st.resyncWaiting && !st.resyncArmed && bridge.resyncRequested.exchange(false));
                CHECK(clickRow(lmap::SET_RESYNC) && !st.resyncArmed);  // while the game is read: nothing more
                st.resyncWaiting = false;
                st.cfg.gameSync = false;
                st.toastTimer = 0.0;
                CHECK(clickRow(lmap::SET_RESYNC) && !st.resyncArmed && st.toastText == st.texts.text("input.resync_off"));
                st.cfg.gameSync = true;
                // The answer: the markers go, and the progress as it was is kept in the list of copies
                st.data.progress.collected = {some.begin(), some.begin() + 30};
                recount();
                CHECK(st.data.resyncProgress({some[0], some[1], some[35], "no such marker"}, "20991231-230000") == 2);
                CHECK(counted() == 28 && st.data.progress.collected.size() == 28 && !st.data.progress.isCollected(some[0]));
                st.readProgressCopies();
                CHECK(!st.progressCopies.empty() && st.progressCopies[0].beforeRestore() && st.progressCopies[0].collected.size() == 30);
                CHECK(st.data.resyncProgress({some[0], some[39]}, "20991231-230100") == 0 && counted() == 28);
                lmap::SharedBridge::ResyncAnswer sent, got;
                CHECK(!bridge.takeResync(got));
                sent.ok = true;
                sent.found = {1, 2};
                sent.notFound = {3};
                bridge.pushResync(sent);
                CHECK(bridge.takeResync(got) && got.ok && got.found.size() == 2 && got.notFound.size() == 1 && !bridge.takeResync(got));
            }
            st.cfg.gameSync = savedSync;
            st.data.progressPath = savedPath;
            st.data.progress = savedProgress;
            recount();
            st.toastTimer = 0.0;
            st.listScroll = 0.0f;
            draw();
            fs::remove_all(dir);
            std::printf("[PASS] Progress copies: listed, asked, restored and taken back from the menu\n");
        }
        if (std::getenv("LEONIDA_SHOTS")) {
            // The card with the controller's held buttons (map_pad.h), a hold under way, each language
            const lmap::Translations savedTexts = st.texts;
            st.menuOpen = false;
            st.mapPadInUse = true;
            st.mapPadHolding = 1;
            st.mapPadProgress = 0.6f;
            for (int i = 0; i < static_cast<int>(st.data.mapgenie.markers.size()); ++i) {
                if (st.data.mapgenie.markers[i].catIndex >= 0) { st.pinnedMarker = {lmap::MapSource::MapGenie, i}; break; }
            }
            for (const std::string lang : {"fr", "en", "de", "ru", "zh", "es", "pt-BR", "it", "pl", "ar"}) {
                st.texts.load(assetsDir / "data" / "lang", lang);
                draw();
                saveShot(d2dCtx.Get(), rt.Get(), "manette-carte-" + lang);
            }
            st.texts = savedTexts;
            st.pinnedMarker = {};
            st.mapPadInUse = false;
            st.mapPadHolding = 0;
            st.mapPadProgress = 0.0f;
            st.menuOpen = true;
        }

        // What is written can be read in every theme
        const auto light = [](uint32_t rgb) {
            const auto part = [](uint32_t v) { const double s = v / 255.0; return s <= 0.03928 ? s / 12.92 : std::pow((s + 0.055) / 1.055, 2.4); };
            return 0.2126 * part((rgb >> 16) & 0xFF) + 0.7152 * part((rgb >> 8) & 0xFF) + 0.0722 * part(rgb & 0xFF);
        };
        const auto contrast = [&](uint32_t a, uint32_t b) {
            const double x = light(a), y = light(b);
            return (std::max(x, y) + 0.05) / (std::min(x, y) + 0.05);
        };
        for (int l = 0; l < lmap::kUiLooks; ++l) {
            const auto look = static_cast<lmap::UiLook>(l);
            const uint32_t panel = lmap::themed(look, 0x0B101C);
            for (uint32_t ink : {0xFFFFFFu, 0xE8F1FFu, 0xC8D6EAu, 0x8FA5C8u, 0x7C8CA8u, 0x7084A6u, 0x38E8FFu, 0x38D9A9u, 0xFFAA3Bu, 0xFFD166u, 0xFF5E7Eu}) {
                const double ratio = contrast(lmap::themed(look, ink), panel);
                if (ratio < 4.5) std::fprintf(stderr, "theme %d: %06X is hard to read (%.1f)\n", l, ink, ratio);
                CHECK(ratio >= 4.5);
            }
            for (const auto& c : st.data.mapgenie.categories) {
                const double ratio = contrast(lmap::inkOn(look, c.rgb), panel);
                if (ratio < 3.0) std::fprintf(stderr, "theme %d: family %06X is hard to read (%.1f)\n", l, c.rgb, ratio);
                CHECK(ratio >= 3.0);
            }
        }

        st.settingsOpen = {true, true, false, false, false, false};
        for (int style = 0; style < lmap::Config::kIconStyles; ++style) {
            st.activeTab = lmap::MenuTab::Settings;
            draw();
            CHECK(theme(style));
            CHECK(!st.visiblePins.empty());
            const std::string n = std::to_string(style);
            for (const std::string lang : {"fr", "en", "ru", "zh", "de", "es", "pt-BR", "it", "pl", "ar"}) {
                st.texts.load(assetsDir / "data" / "lang", lang);
                draw();
                saveShot(d2dCtx.Get(), rt.Get(), "theme-" + n + "-reglages-" + lang);
            }
            st.texts.load(assetsDir / "data" / "lang", "fr");
            st.pinnedMarker = {lmap::MapSource::MapGenie, 700};
            st.activeTab = lmap::MenuTab::Filters;
            st.showToast(L"Filtres appliqués : essai", 5.0);
            draw();
            saveShot(d2dCtx.Get(), rt.Get(), "theme-" + n + "-filtres");
            st.activeTab = lmap::MenuTab::Progress;
            draw();
            saveShot(d2dCtx.Get(), rt.Get(), "theme-" + n + "-100");
            st.toastTimer = 0.0;
            st.pinnedMarker = {};
            const auto filters = lmap::shownInAll(st);
            lmap::startSetup(st, false);
            for (int step : {1, 3, 8}) {
                st.setupStep = step;
                draw();
                saveShot(d2dCtx.Get(), rt.Get(), "theme-" + n + "-guide-" + std::to_string(step));
            }
            st.setupOpen = false;
            CHECK(lmap::shownInAll(st) == filters);
        }
        {  // The pages of the menu (1.55)
            const auto keptBoard = st.board;
            const auto keptFiltersPath = std::exchange(st.data.filtersPath, std::filesystem::temp_directory_path() / "leonida-menu-filters.txt");
            const auto keptProgress = st.gameProgress;
            const auto keptFilters = lmap::shownInAll(st);
            const auto& lines = lmap::progressLines();
            auto press = [&](int wanted) {
                draw();
                for (const auto& b : st.buttons) {
                    if (b.id != wanted) continue;
                    click((b.rect.left + b.rect.right) * 0.5f, (b.rect.top + b.rect.bottom) * 0.5f);
                    return true;
                }
                return false;
            };
            auto goTo = [&](const lmap::PlayerTelemetry& here) {
                draw();
                for (const auto& b : st.buttons) {
                    if (b.id != lmap::BTN_HOME_GOAL_0) continue;
                    const D2D1_RECT_F r = b.rect;
                    input.onLButtonDown(st, bridge, here, (r.left + r.right) * 0.5f, (r.top + r.bottom) * 0.5f);
                    return true;
                }
                return false;
            };
            auto drawnNow = [&](int wanted) { return std::any_of(st.buttons.begin(), st.buttons.end(), [&](const auto& b) { return b.id == wanted; }); };
            st.pinnedMarker = {};
            // Nothing known yet: every page still draws
            st.board = lmap::PlayBoard{};
            st.gameProgress = lmap::GameProgress{};
            for (int page : {lmap::BTN_TAB_HOME, lmap::BTN_TAB_FILTERS, lmap::BTN_TAB_PROGRESS, lmap::BTN_TAB_STATS, lmap::BTN_STATS_SESSION, lmap::BTN_STATS_ALL, lmap::BTN_TAB_BADGES, lmap::BTN_TAB_SETTINGS}) CHECK(press(page));
            CHECK(press(lmap::BTN_TAB_HOME) && st.activeTab == lmap::MenuTab::Home && st.homeGoals.empty());
            saveShot(d2dCtx.Get(), rt.Get(), "menu-vide");

            st.gameProgress.total = 48.5f;
            for (size_t i = 0; i < lines.size(); ++i) st.gameProgress.share[i] = static_cast<float>((i * 37) % 101);
            lmap::GameStats stats;
            for (size_t i = 0; i < lmap::kStats; ++i) stats.value[i] = 10.0;
            stats.set(lmap::StatId::Driven, 814004);
            stats.set(lmap::StatId::Earned, 1493458);
            stats.set(lmap::StatId::WheelieTotal, 28345);
            stats.set(lmap::StatId::WheelieLongest, 295.7);
            stats.set(lmap::StatId::PlayTime, 268936886);
            stats.set(lmap::StatId::Shots, 4609);
            stats.set(lmap::StatId::Accuracy, 48.07);
            st.board.gameStats(stats, 0);
            stats.set(lmap::StatId::Driven, 837100);
            stats.set(lmap::StatId::Earned, 1505858);
            stats.set(lmap::StatId::StarsLost, 13);
            stats.set(lmap::StatId::PlayTime, 268936886 + 4320000);
            st.board.gameStats(stats, 0);
            const int today = lmap::localDay();
            for (int i = 0; i < 7; ++i) st.board.store.days.add(lmap::dayBefore(today, i), (i * 17) % 42);
            st.badgeNow = st.badgeInput();
            st.board.award(st.badgeNow, lmap::dayBefore(today, 1));
            for (int i = 0; i < 14; ++i) st.board.found(true, today, i * 20.0);
            st.board.found(false, today, 300.0);
            st.board.settle(1000.0);
            CHECK(st.board.sessionObjects == 14 && st.board.sessionPlaces == 1);

            // Almost done: begun, not finished, with a marker left, the nearest to its end first
            draw();
            CHECK(!st.homeGoals.empty() && st.homeGoals.size() <= 3);
            float before = 100.0f;
            for (int i : st.homeGoals) {
                const float share = st.gameProgress.share[i];
                const auto n = st.progressMarkers(lines[i]);
                CHECK(share > 0.0f && share < 100.0f && share <= before && n.total > n.collected);
                before = share;
            }
            // "Go there": a route to one of its markers, the filters left alone; again: no route
            {
                lmap::PlayerTelemetry here = tel;
                here.valid = true;
                here.wx = here.wy = 0.0;
                bridge.routesAvailable.store(true);
                CHECK(goTo(here));
                const auto* to = st.data.getCategory(st.routeMarker);
                const auto& cats = lines[st.homeGoals[0]].categories;
                CHECK(to && std::find(cats.begin(), cats.end(), to->id) != cats.end() && st.routeOfLine(lines[st.homeGoals[0]], here));
                CHECK(lmap::shownInAll(st) == keptFilters);
                CHECK(goTo(here));
                CHECK(!st.routeMarker.valid());
                bridge.routesAvailable.store(false);
                CHECK(goTo(here));
                CHECK(!st.routeMarker.valid());
            }

            // With a district chosen, "Go there" still looks everywhere, and the district stays chosen
            {
                int district = -1;
                const auto& line = lines[st.homeGoals[0]];
                for (int d = 0; d < static_cast<int>(st.data.districts.size()) && district < 0; ++d) {
                    bool has = false;
                    for (int m : st.data.districts[d].markers) {
                        const int of = st.data.mapgenie.markers[m].catId;
                        has |= std::find(line.categories.begin(), line.categories.end(), of) != line.categories.end();
                    }
                    if (!has) district = d;
                }
                CHECK(district >= 0);
                st.data.districtFilter = district;
                lmap::PlayerTelemetry here = tel;
                here.valid = true;
                here.wx = here.wy = 0.0;
                bridge.routesAvailable.store(true);
                CHECK(goTo(here));
                CHECK(st.routeMarker.valid() && st.data.districtFilter == district);
                CHECK(goTo(here) && !st.routeMarker.valid());
                st.data.districtFilter = -1;
            }
            // The Map page never opens on filters that are set aside
            {
                st.cfg.source = lmap::MapSource::MapGenie;
                CHECK(st.startProgressFocus(st.homeGoals[0]) && st.focusActive());
                CHECK(press(lmap::BTN_TAB_HOME));
                input.onKeyDown(st, bridge, tel, VK_OEM_2);
                draw();
                CHECK(st.activeTab == lmap::MenuTab::Search && st.focusActive());
                CHECK(press(lmap::BTN_SEARCH_CLEAR) && !st.focusActive() && lmap::shownInAll(st) == keptFilters);
                CHECK(st.startProgressFocus(st.homeGoals[0]));
                input.onKeyDown(st, bridge, tel, VK_OEM_2);
                for (wchar_t ch : st.data.mapgenie.categories[st.data.mapgenie.catIdToIndex.at(29182)].displayName()) input.onChar(st, ch);
                draw();
                CHECK(st.menuRows[0].kind == lmap::MenuListRow::Kind::Category);
                click(st.listRect.left + 60.0f, st.listRect.top + 12.0f);
                CHECK(!st.focusActive() && lmap::shownInAll(st) != keptFilters);
                click(st.listRect.left + 60.0f, st.listRect.top + 12.0f);
                CHECK(lmap::shownInAll(st) == keptFilters);
                CHECK(press(lmap::BTN_SEARCH_CLEAR));
                // What the game says is finished is a finished category, as in the districts
                const int doneBefore = st.badgeInput().categoriesDone;
                const float share = std::exchange(st.gameProgress.share[st.homeGoals[0]], 100.0f);
                CHECK(st.badgeInput().categoriesDone > doneBefore);
                st.gameProgress.share[st.homeGoals[0]] = share;
            }

            // The nearest stars lead to their badges
            CHECK(press(lmap::BTN_TAB_HOME) && st.homeStars.size() == 2);
            {
                const auto family = static_cast<int>(lmap::badges()[st.homeStars[1].badge].family);
                CHECK(press(lmap::BTN_HOME_STAR_0 + 1) && st.activeTab == lmap::MenuTab::Badges && st.badgeFamily == family);
            }
            stats.set(lmap::StatId::WheelieLongest, 312.4);
            st.board.gameStats(stats, 0);
            CHECK(!st.takeRecordNotice(lmap::StatFormat{}).empty() && st.takeRecordNotice(lmap::StatFormat{}).empty());

            // The families of the Map page: each category in one, and one only
            std::unordered_map<int, int> placed;
            for (const auto& tile : lmap::menuTiles()) for (int category : tile.categories) ++placed[category];
            for (const auto& c : st.data.mapgenie.categories) CHECK(placed[c.id] == 1);
            CHECK(placed.size() == st.data.mapgenie.categories.size());
            const int others = static_cast<int>(lmap::menuTiles().size());
            CHECK(st.tileCategories(others).empty());
            st.data.mapgenie.categories.back().id += 5000000;  // a later map's
            CHECK(st.tileCategories(others).size() == 1);
            st.data.mapgenie.categories.back().id -= 5000000;
            CHECK(press(lmap::BTN_TAB_FILTERS) && !drawnNow(lmap::BTN_TILE_0 + others));
            st.data.mapgenie.setAllCategories(false);
            auto shownOf = [&](int tile) {
                int n = 0;
                for (int c : st.tileCategories(tile)) n += st.data.mapgenie.categories[c].enabled ? 1 : 0;
                return n;
            };
            const int all0 = static_cast<int>(st.tileCategories(0).size());
            CHECK(press(lmap::BTN_TILE_0) && shownOf(0) == all0 && shownOf(1) == 0);
            CHECK(press(lmap::BTN_TILE_OPEN_0) && st.openTile == 0 && st.menuRows.size() == static_cast<size_t>(all0) + 1);
            {
                const auto& row = st.menuRows[2];
                click(st.listRect.left + 60.0f, st.listRect.top + row.y + 12.0f);
                CHECK(shownOf(0) == all0 - 1);
            }
            saveShot(d2dCtx.Get(), rt.Get(), "menu-tuile");
            CHECK(press(lmap::BTN_TILE_BACK) && st.openTile < 0);
            CHECK(press(lmap::BTN_TILE_0) && shownOf(0) == 0);  // some shown: all hidden
            CHECK(press(lmap::BTN_TILE_OPEN_0 + 3) && press(lmap::BTN_TILE_ONLY) && shownOf(3) == static_cast<int>(st.tileCategories(3).size()) && shownOf(0) == 0);
            CHECK(press(lmap::BTN_TILE_BACK));
            // What the families write is what the categories' own lines wrote: the file's format has not moved
            {
                const auto path = std::filesystem::temp_directory_path() / "leonida-tiles.txt";
                st.data.saveFilters(path);
                const auto now = lmap::shownInAll(st);
                st.data.mapgenie.setAllCategories(true);
                CHECK(st.data.loadFilters(path) && lmap::shownInAll(st) == now);
                std::filesystem::remove(path);
            }
            // Search: categories first, then places; Enter goes to the first place; the cross goes back
            CHECK(press(lmap::BTN_SEARCH_BOX) && st.activeTab == lmap::MenuTab::Search && st.searchFocused);
            const std::wstring flamingo = st.data.mapgenie.categories[st.data.mapgenie.catIdToIndex.at(29182)].displayName();  // as this language has it
            for (wchar_t ch : flamingo) input.onChar(st, ch);
            draw();
            CHECK(st.menuRows.size() > 1 && st.menuRows[0].kind == lmap::MenuListRow::Kind::Category);
            saveShot(d2dCtx.Get(), rt.Get(), "menu-recherche");
            input.onKeyDown(st, bridge, tel, VK_RETURN);
            CHECK(st.pinnedMarker.valid());
            st.pinnedMarker = {};
            CHECK(press(lmap::BTN_SEARCH_CLEAR) && st.activeTab == lmap::MenuTab::Filters && st.searchW.empty());

            // Statistics: only what the game answered
            CHECK(press(lmap::BTN_TAB_STATS) && st.activeTab == lmap::MenuTab::Stats && !st.statsSession);
            auto statRows = [&] { return std::count_if(st.menuRows.begin(), st.menuRows.end(), [](const auto& r) { return r.kind == lmap::MenuListRow::Kind::StatItem; }); };
            CHECK(statRows() == static_cast<long>(lmap::kStats) - 7 && st.menuRows[0].kind == lmap::MenuListRow::Kind::StatsTop && st.menuRows[2].kind == lmap::MenuListRow::Kind::Record && st.menuRows[1].kind == lmap::MenuListRow::Kind::Title);
            st.board.stats.set(lmap::StatId::Fish, -1.0);
            draw();
            CHECK(statRows() == static_cast<long>(lmap::kStats) - 8);
            // This session: only what has moved since the game was started, and the records beaten
            CHECK(press(lmap::BTN_STATS_SESSION) && st.statsSession);
            CHECK(statRows() == 4);  // driven, earned, stars lost, time played
            CHECK(std::count_if(st.menuRows.begin(), st.menuRows.end(), [](const auto& r) { return r.kind == lmap::MenuListRow::Kind::Record; }) == 1);
            saveShot(d2dCtx.Get(), rt.Get(), "menu-session");
            CHECK(st.statShown(lmap::StatId::StarsLost) == 3 && st.statShown(lmap::StatId::Fish) < 0 && st.statShown(lmap::StatId::Accuracy) < 0);
            {
                const auto played = std::exchange(st.board, lmap::PlayBoard{});
                lmap::GameStats once = stats;
                st.board.gameStats(once, 0);
                draw();
                CHECK(st.menuRows.size() == 2 && st.menuRows[1].kind == lmap::MenuListRow::Kind::StatsNone);
                st.board = played;
            }
            // The home's session leads there
            CHECK(press(lmap::BTN_STATS_ALL) && !st.statsSession && press(lmap::BTN_TAB_HOME) && press(lmap::BTN_STATS_SESSION));
            CHECK(st.activeTab == lmap::MenuTab::Stats && st.statsSession && press(lmap::BTN_STATS_ALL));
            CHECK(press(lmap::BTN_TAB_PROGRESS) && press(lmap::BTN_PROGRESS_DISTRICTS) && st.progressByDistrict);
            CHECK(press(lmap::BTN_PROGRESS_GOALS) && !st.progressByDistrict);

            // Badges: all the families, the hidden one only once won
            CHECK(press(lmap::BTN_TAB_BADGES) && press(lmap::BTN_BADGES_GAME) && !st.modBadges);
            CHECK(st.menuRows.size() == 1 && st.menuRows[0].kind == lmap::MenuListRow::Kind::AchievementNone);  // nothing told yet
            saveShot(d2dCtx.Get(), rt.Get(), "menu-succes-attente");
            {
                // As the game tells them: 12 won, 14 begun
                for (int won : {1, 2, 3, 7, 19, 22, 23, 26, 34, 42, 45, 52}) st.board.store.achievements[won] = {100, won == 42 ? 20270101 : 1};
                const int begun[][2] = {{13, 49}, {14, 4}, {15, 77}, {17, 7}, {18, 5}, {24, 12}, {27, 11}, {30, 31}, {31, 38}, {41, 26}, {47, 49}, {51, 9}, {53, 37}, {54, 60}};
                for (const auto& b : begun) st.board.store.achievements[b[0]] = {b[1], 0};
                draw();
                CHECK(std::count_if(st.menuRows.begin(), st.menuRows.end(), [](const auto& r) { return r.kind == lmap::MenuListRow::Kind::Achievement; }) == lmap::kAchievements);
                CHECK(st.menuRows[1].progressIdx == 15 && st.menuRows.back().progressIdx != 42 && st.menuRows[st.menuRows.size() - 12].progressIdx == 42);
                // A secret one is shown when asked, not before
                CHECK(st.secretKept(lmap::achievement(37)) && !st.secretKept(lmap::achievement(45)));
                const auto rowOf = [&](int number) { return *std::find_if(st.menuRows.begin(), st.menuRows.end(), [&](const auto& r) { return r.kind == lmap::MenuListRow::Kind::Achievement && r.progressIdx == number; }); };
                st.listScroll = rowOf(37).y;
                draw();
                saveShot(d2dCtx.Get(), rt.Get(), "menu-succes-secrets");
                CHECK(press(lmap::BTN_ACHIEVEMENT_0 + 37) && !st.secretKept(lmap::achievement(37)));
                draw();
                CHECK(!drawnNow(lmap::BTN_ACHIEVEMENT_0 + 37));
                // The way to the nearest place of one
                st.listScroll = rowOf(27).y;
                CHECK(st.anyLeft(lmap::achievement(27).categories) && !st.anyLeft(lmap::achievement(13).categories));
                CHECK(press(lmap::BTN_ACHIEVEMENT_GO_0 + 27));
                st.listScroll = 1.0e6f;
                draw();
                draw();
                saveShot(d2dCtx.Get(), rt.Get(), "menu-succes-gagnes");
                // From the home, the two nearest to their end
                CHECK(press(lmap::BTN_TAB_HOME) && st.homeAchievements == (std::vector<int>{15, 54}));
                st.listScroll = 1.0e6f;
                CHECK(press(lmap::BTN_HOME_ACHIEVEMENT_0) && st.activeTab == lmap::MenuTab::Badges && !st.modBadges);
            }
            CHECK(press(lmap::BTN_BADGES_MOD) && st.modBadges);
            size_t seen = 0;
            for (int f = 0; f < lmap::kBadgeFamilies; ++f) {
                CHECK(press(lmap::BTN_BADGE_FAMILY_0 + f) && st.badgeFamily == f);
                for (const auto& r : st.menuRows) seen += 1 + (r.catIdx >= 0 ? 1 : 0);
                CHECK(st.listMaxScroll < 200.0f);
            }
            CHECK(seen == lmap::badges().size());
            st.board.store.stars[lmap::kHiddenBadge] = {today, 0, 0};
            draw();
            CHECK(st.menuRows.back().progressIdx == static_cast<int>(lmap::badges().size()));
            st.board.store.stars.erase(lmap::kHiddenBadge);

            // A small screen: the bottom of each page is reached by scrolling, no button is caught outside the list
            for (const auto tab : {lmap::MenuTab::Home, lmap::MenuTab::Filters, lmap::MenuTab::Badges}) {
                st.activeTab = tab;
                st.listScroll = 1.0e6f;
                ui.render(d2dCtx.Get(), st, icons, tel, 1067.0f, 600.0f);
                ui.render(d2dCtx.Get(), st, icons, tel, 1067.0f, 600.0f);
                const auto& last = st.menuRows.back();
                CHECK(last.y + last.h - st.listScroll <= st.listRect.bottom - st.listRect.top + 1.0f);
                for (const auto& b : st.buttons) {
                    if (b.id < lmap::BTN_HOME_BADGE || b.id == lmap::SET_BADGE_NOTICE || b.id == lmap::SET_ACHIEVEMENT_NOTICE || b.id == lmap::BTN_BADGES_GAME || b.id == lmap::BTN_BADGES_MOD || (b.id >= lmap::BTN_BADGE_FAMILY_0 && b.id < lmap::BTN_TILE_0)) continue;
                    CHECK(b.rect.top >= st.listRect.top && b.rect.bottom <= st.listRect.bottom);
                }
                saveShot(d2dCtx.Get(), rt.Get(), "menu-petit-" + std::to_string(static_cast<int>(tab)));
            }
            st.listScroll = 0.0f;
            // The figures grow as a page opens, then the page is as without it: the same buttons, whenever it is clicked
            {
                st.activeTab = lmap::MenuTab::Badges;
                draw();
                const size_t still = st.buttons.size();
                st.activeTab = lmap::MenuTab::Home;
                ui.setMotion(true);
                draw();
                const size_t atStart = st.buttons.size();
                st.animTime += 0.12;
                draw();
                saveShot(d2dCtx.Get(), rt.Get(), "menu-anime");
                CHECK(st.buttons.size() == atStart);
                st.animTime += 2.0;
                draw();
                saveShot(d2dCtx.Get(), rt.Get(), "menu-anime-fin");
                CHECK(st.buttons.size() == atStart);
                st.activeTab = lmap::MenuTab::Badges;
                draw();
                CHECK(st.buttons.size() == still);
                ui.setMotion(false);
            }
            for (int style = 0; style < lmap::Config::kIconStyles; ++style) {
                st.cfg.iconStyle = style;
                for (const std::string lang : {"fr", "en", "ru", "zh", "de", "es", "pt-BR", "it", "pl", "ar"}) {
                    if (style != 2 && lang != "fr" && lang != "en" && lang != "de") continue;
                    st.texts.load(assetsDir / "data" / "lang", lang);
                    for (const auto& [tab, name] : {std::pair{lmap::MenuTab::Home, "accueil"}, {lmap::MenuTab::Filters, "carte"},
                                                    {lmap::MenuTab::Progress, "progres"},
                                                    {lmap::MenuTab::Stats, "stats"}, {lmap::MenuTab::Badges, "succes"}, {lmap::MenuTab::Settings, "reglages"}}) {
                        st.activeTab = tab;
                        st.badgeFamily = 1;
                        st.modBadges = true;
                        draw();
                        saveShot(d2dCtx.Get(), rt.Get(), "menu-" + std::to_string(style) + "-" + lang + "-" + name);
                        if (tab != lmap::MenuTab::Badges) continue;
                        st.modBadges = false;
                        draw();
                        saveShot(d2dCtx.Get(), rt.Get(), "menu-" + std::to_string(style) + "-" + lang + "-jeu");
                        st.secretsShown = {37, 45, 46, 48, 49};  // the longest texts, each language
                        st.listScroll = 2250.0f;
                        draw();
                        saveShot(d2dCtx.Get(), rt.Get(), "menu-" + std::to_string(style) + "-" + lang + "-jeu-bas");
                        st.secretsShown.clear();
                        st.listScroll = 0.0f;
                    }
                }
            }
            st.texts.load(assetsDir / "data" / "lang", "fr");
            st.cfg.iconStyle = lmap::Config::kIconStyles - 1;
            st.board = keptBoard;
            std::filesystem::remove(st.data.filtersPath);
            st.data.filtersPath = keptFiltersPath;
            st.gameProgress = keptProgress;
            for (auto* ds : {&st.data.gamersky, &st.data.mapgenie}) ds->setAllCategories(false);
            st.data.mapgenie.applyPresetCoreCollectibles();
            st.toastTimer = 0.0;
            std::puts("[PASS] Menu pages: home and its routes, families of filters, search, statistics, badges, small screen");
        }
        // The icons apart from the theme: first line of the settings, each click the next set
        st.activeTab = lmap::MenuTab::Settings;
        st.listScroll = 0.0f;
        draw();
        for (int i = 1; i <= lmap::Config::kIconSets; ++i) {
            const auto row = std::find_if(st.menuRows.begin(), st.menuRows.end(), [](const auto& r) { return r.settingId == lmap::SET_ICON_SET; });
            CHECK(row != st.menuRows.end());
            click(st.listRect.left + 60.0f, st.listRect.top + (row - st.menuRows.begin()) * 31.0f - st.listScroll + 15.0f);
            CHECK(st.cfg.iconSet == i % lmap::Config::kIconSets && st.cfg.iconStyle == lmap::Config::kIconStyles - 1);
            for (const std::string lang : {"de", "en", "fr"}) {
                st.texts.load(assetsDir / "data" / "lang", lang);
                draw();
                saveShot(d2dCtx.Get(), rt.Get(), "icons-" + std::to_string(st.cfg.iconSet) + "-" + lang);
            }
        }
        lmap::Config kept;
        CHECK(kept.load(st.iniPath) && kept.iconStyle == lmap::Config::kIconStyles - 1 && kept.iconSet == 0);
        std::filesystem::remove(st.iniPath);
        st.iniPath = oldIni;
        st.baseDir = oldBase;
        st.cfg = oldCfg;
        st.menuOpen = false;
        st.texts.load(assetsDir / "data" / "lang", "en");
        std::printf("[PASS] Themes: chosen in one click, kept, readable, icons and menus drawn in four languages; settings in sections\n");
    }

    {
        // The mod's icons on the minimap: drawn in its frame only in "mod" mode, never over the map, menu or a black screen
        auto& mg = st.data.mapgenie;
        const auto at = std::find_if(mg.markers.begin(), mg.markers.end(), [&](const auto& m) {
            return mg.categories[m.catIndex].enabled && !m.collectedCached;
        });
        CHECK(at != mg.markers.end());
        const auto oldSource = st.cfg.source;
        const auto oldTel = tel;
        st.cfg.source = lmap::MapSource::MapGenie;
        st.nativeMap.active = false;
        st.menuOpen = false;
        st.cfg.overlayEnabled = true;
        tel.valid = true;
        tel.screenFadedOut = false;
        tel.wx = at->wx + st.cfg.offsetWx;
        tel.wy = at->wy + st.cfg.offsetWy;
        tel.wz = 10.0;
        auto& radar = st.minimapSnap;  // 1 target pixel per metre, the player in the middle, north up
        radar = lmap::MinimapSnapshot{};
        radar.active = true;
        radar.vpW = 994.0f;
        radar.vpH = 624.0f;
        radar.zScale = 0.0f;
        radar.fullComposite.c[0][0] = 1.0f;
        radar.fullComposite.c[3][0] = 497.0f - static_cast<float>(tel.wx);
        radar.fullComposite.c[1][1] = -1.0f;
        radar.fullComposite.c[3][1] = 312.0f + static_cast<float>(tel.wy);
        radar.fullComposite.c[3][3] = 1.0f;
        radar.hasPlayer = true;
        radar.playerWx = tel.wx;
        radar.playerWy = tel.wy;
        auto drawn = [&] { ui.render(d2dCtx.Get(), st, icons, tel, 1920.0f, 1080.0f); return st.minimapPinsDrawn; };
        st.cfg.minimapMode = lmap::MinimapMode::Mod;
        const int modCount = drawn();
        CHECK(modCount > 0);
        const auto oldBlips = st.cfg.minimapBlips;
        const auto oldRenderer = st.cfg.nativeMapPins;
        st.viseFound = st.liveWorld = true;
        st.cfg.minimapBlips = 5;
        for (bool gameMap : {false, true}) {
            st.cfg.nativeMapPins = gameMap;
            st.cfg.minimapMode = lmap::MinimapMode::Game;
            CHECK(drawn() == 0);
            st.cfg.minimapMode = lmap::MinimapMode::Off;
            CHECK(drawn() == 0);
            // The game can keep a previously visible blip until its next script tick.
            st.setGamePins({{std::hash<std::string>{}(at->progressKey), float(at->wx), float(at->wy)}});
            st.cfg.minimapMode = lmap::MinimapMode::Mod;
            CHECK(drawn() == modCount - 1);
            st.setGamePins({});
            CHECK(drawn() == modCount);
        }
        st.cfg.nativeMapPins = oldRenderer;
        st.cfg.minimapBlips = oldBlips;
        std::puts("[PASS] Mod minimap draws once per visible marker across both pause renderers and native retirement");
        st.cfg.overlayEnabled = false;
        CHECK(drawn() == 0);  // key O hides them too
        st.cfg.overlayEnabled = true;
        tel.screenFadedOut = true;
        CHECK(drawn() == 0);
        tel.screenFadedOut = false;
        tel.idleCam = true;
        CHECK(drawn() == 0);  // the idle camera hides the game's HUD
        tel.idleCam = false;
        st.gamePaused = true;
        CHECK(drawn() == 0);  // pause menu
        st.gamePaused = false;
        st.nativeMap.active = true;
        CHECK(drawn() == 0);  // the pause map is open: the game has no minimap then
        st.nativeMap.active = false;
        st.menuOpen = true;
        CHECK(drawn() == 0);
        st.menuOpen = false;
        radar.playerWx += 100000.0;  // the arrow far from every marker: all off the frame
        CHECK(drawn() == 0);
        radar.playerWx -= 100000.0;
        radar.hasPlayer = false;  // the player not read: the fixed part of the target, as before
        radar.fullComposite.c[3][0] += 100000.0f;
        CHECK(drawn() == 0);
        radar.fullComposite.c[3][0] -= 100000.0f;
        CHECK(drawn() > 0);
        radar.hasPlayer = true;
        radar.active = false;
        CHECK(drawn() == 0);  // no camera read: nothing rather than something wrong
        st.viseFound = st.liveWorld = false;
        st.cfg.minimapMode = lmap::MinimapMode::Game;
        st.cfg.source = oldSource;
        tel = oldTel;
    }
    {
        // The minimap's frame follows the game's "Minimap size" and the height of the screen (#12):
        // measured in game at 3440 x 1440 in both sizes; the normal one matches Logard0's 16:9 values
        lmap::Config c;
        float x = 0.0f, y = 0.0f, w = 0.0f, h = 0.0f;
        const auto within = [](float a, float b, float tol) { return std::fabs(a - b) <= tol; };
        c.minimapSize = lmap::MinimapSize::Large;
        c.minimapFrame(3440.0f, 1440.0f, x, y, w, h);
        CHECK(within(x, 42.0f, 3.0f) && within(y, 1093.0f, 3.0f) && within(w, 556.0f, 3.0f) && within(h, 308.0f, 3.0f));
        c.minimapSize = lmap::MinimapSize::Normal;
        c.minimapFrame(3440.0f, 1440.0f, x, y, w, h);
        CHECK(within(x, 44.0f, 3.0f) && within(y + h, 1401.0f, 3.0f) && within(w, 399.0f, 3.0f) && within(h, 222.0f, 3.0f));
        c.minimapFrame(1920.0f, 1080.0f, x, y, w, h);  // Logard0's 16:9 frame
        CHECK(within(x / 1920.0f, 0.0175f, 0.002f) && within(y / 1080.0f, 0.822f, 0.006f) &&
              within(w / 1920.0f, 0.1551f, 0.003f) && within(h / 1080.0f, 0.1564f, 0.004f));
        c.minimapFrame(1600.0f, 1200.0f, x, y, w, h);  // narrower than 16:9: it still fits the screen
        CHECK(x > 0.0f && x + w < 800.0f && y > 900.0f && y + h < 1200.0f);
        c.minimapRectX = 0.02f;  // a frame set by hand wins
        c.minimapFrame(1000.0f, 500.0f, x, y, w, h);
        CHECK(within(x, 20.0f, 0.01f) && within(y, c.minimapRectY * 500.0f, 0.01f) && within(w, c.minimapRectW * 1000.0f, 0.01f));
    }
    std::printf("[PASS] Minimap: the mod's icons in its frame in mod mode only, never over the map, menu or black screen\n");

    // Minimap 3D Z projection, pickRaisedSpot underwater baseZ guard, Location channel kind 'b', and CObject fwPool scan
    {
        // 1. MinimapSnapshot::projectToFrame projects marker at markerProjZ while keeping player arrow at playerProjZ
        lmap::MinimapSnapshot r3d;
        r3d.active = true;
        r3d.vpW = 1000.0f;
        r3d.vpH = 1000.0f;
        r3d.zScale = 1.0f;
        r3d.hasPlayer = true;
        r3d.playerWx = 0.0;
        r3d.playerWy = 0.0;
        r3d.fullComposite.c[0][0] = 1.0f;
        r3d.fullComposite.c[1][1] = -1.0f;
        r3d.fullComposite.c[2][1] = -0.5f;  // tilted radar: higher Z moves up screen (smaller ny)
        r3d.fullComposite.c[3][0] = 500.0f;
        r3d.fullComposite.c[3][1] = 500.0f;
        r3d.fullComposite.c[3][3] = 1.0f;
        float fxLow = 0.0f, fyLow = 0.0f, fxHigh = 0.0f, fyHigh = 0.0f;
        const double playerZ = r3d.projZ(5.0);
        CHECK(r3d.projectToFrame(20.0, 20.0, r3d.projZ(5.0), 0.5f, 0.7f, 0.4f, 0.4f, 0.3f, 0.3f, fxLow, fyLow, playerZ));
        CHECK(r3d.projectToFrame(20.0, 20.0, r3d.projZ(85.0), 0.5f, 0.7f, 0.4f, 0.4f, 0.3f, 0.3f, fxHigh, fyHigh, playerZ));
        // Overpass marker (+80 m above player) must shift upward on tilted 3D radar instead of collapsing to player's Z
        CHECK(std::fabs(fxHigh - fxLow) < 1e-5f && fyHigh < fyLow - 0.08f);

        // 2. pickRaisedSpot underwater marker (baseZ < terrainZ) expands downward allowance to 60 m
        lmap::NativeMapSnapshot mapTilt;
        mapTilt.active = true;
        mapTilt.vpW = 2560.0f;
        mapTilt.vpH = 1440.0f;
        mapTilt.zPlane = 0.22f;
        mapTilt.fullComposite.c[0][0] = 1.0f;
        mapTilt.fullComposite.c[1][1] = -1.0f;
        mapTilt.fullComposite.c[2][1] = -8.69f;
        mapTilt.fullComposite.c[3][0] = 1280.0f;
        mapTilt.fullComposite.c[3][1] = 720.0f;
        mapTilt.fullComposite.c[3][3] = 1.0f;
        std::vector<std::pair<double, double>> surfSpots{{-17.0, 237.0}};
        std::vector<float> surfZs{7.10f};
        CHECK(lmap::pickRaisedSpot(mapTilt, 2560.0f, 1440.0f, 1280.0f, 760.0f, surfSpots, 14.0f, 320.0f, 18.0f, nullptr, &surfZs) == -1);
        std::vector<float> seaZs{-25.0f};
        float seaH = 0.0f;
        CHECK(lmap::pickRaisedSpot(mapTilt, 2560.0f, 1440.0f, 1263.0f, 1004.4f, surfSpots, 14.0f, 320.0f, 18.0f, &seaH, &seaZs) == 0);
        CHECK(seaH < -30.0f);

        // 3. Path-3 Runtime3dRefiner Location channel supports kind 'b' Discovery locations
        {
            lmap::Runtime3dNatives p3;
            p3.hasLocation = true;
            p3.getLocationPos = [](uint32_t h, vh::Vector3& out) {
                if (h == 0x0FF67528u) { out = {104.25f, 203.50f, 18.75f, 0.0f}; return true; }
                return false;
            };
            lmap::Runtime3dRefiner refB;
            refB.setTargets({{0x0FF67528u, 'b', "mg:1097639", 100.0, 200.0, 15.0f, true, 0x0FF67528u}});
            std::vector<lmap::RuntimeRefinedCoord> outB;
            refB.tick(1000, 102.0, 201.0, 15.0, p3, {}, outB);
            CHECK(outB.size() == 1 && outB[0].progressKey == "mg:1097639" &&
                  outB[0].channel == lmap::RefineChannel::Location && std::fabs(outB[0].wx - 104.25) < 1e-4);
        }

        // 4. SEH-guarded findNearestObjectInPoolByModel64 on synthetic CObject fwPool (RVA 0x0ABBE2E8) + CModelInfo table
        {
            constexpr size_t kPoolImgSize = 0x0ACC0000;
            auto* img = static_cast<uint8_t*>(VirtualAlloc(nullptr, kPoolImgSize, MEM_RESERVE, PAGE_READWRITE));
            auto* heap = static_cast<uint8_t*>(VirtualAlloc(nullptr, 0x4000, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE));
            CHECK(img && heap);
            CHECK(VirtualAlloc(img + 0x076D5000, 0x1000, MEM_COMMIT, PAGE_READWRITE) != nullptr);
            CHECK(VirtualAlloc(img + 0x0ABBE000, 0x1000, MEM_COMMIT, PAGE_READWRITE) != nullptr);

            uint8_t* poolHdr    = heap + 0x0000;
            auto* slots         = reinterpret_cast<uint32_t*>(heap + 0x0100);
            uint8_t* storage    = heap + 0x0200;
            uint8_t* archetypes = heap + 0x0C00;
            uint8_t* bitmap     = heap + 0x0E00;
            auto* modelArray    = reinterpret_cast<uintptr_t*>(heap + 0x0E40);
            uint8_t* modelInfos = heap + 0x0F00;
            const uintptr_t fakeVtable = reinterpret_cast<uintptr_t>(heap + 0x1200);

            constexpr uint64_t kCrystalCardModel64 = 0xA5DB08D2796DF217ull;
            constexpr uint64_t kChairModel64       = 0x1122334455667788ull;

            bitmap[3 >> 3] |= static_cast<uint8_t>(1u << (3 & 7));
            bitmap[5 >> 3] |= static_cast<uint8_t>(1u << (5 & 7));
            modelArray[3] = reinterpret_cast<uintptr_t>(modelInfos + 0 * 0x80);
            modelArray[5] = reinterpret_cast<uintptr_t>(modelInfos + 1 * 0x80);
            std::memcpy(modelInfos + 0 * 0x80 + 0x60, &kCrystalCardModel64, 8);
            std::memcpy(modelInfos + 1 * 0x80 + 0x60, &kChairModel64, 8);

            const uint32_t archIdx3 = 0x80000003u;
            const uint32_t archIdx5 = 5u;
            std::memcpy(archetypes + 0 * 0x80 + 0x5C, &archIdx3, 4);
            std::memcpy(archetypes + 1 * 0x80 + 0x5C, &archIdx5, 4);

            const uintptr_t poolHdrAddr = reinterpret_cast<uintptr_t>(poolHdr);
            const uintptr_t modelArrAddr = reinterpret_cast<uintptr_t>(modelArray);
            const uint32_t modelStride = sizeof(uintptr_t);
            const uintptr_t bitmapAddr = reinterpret_cast<uintptr_t>(bitmap);
            std::memcpy(img + 0x0ABBE2E8, &poolHdrAddr, sizeof(uintptr_t));
            std::memcpy(img + 0x076D5C98, &modelArrAddr, sizeof(uintptr_t));
            std::memcpy(img + 0x076D5CA0, &modelStride, sizeof(uint32_t));
            std::memcpy(img + 0x076D5CC0, &bitmapAddr, sizeof(uintptr_t));

            const uintptr_t storageAddr = reinterpret_cast<uintptr_t>(storage);
            const uintptr_t slotsAddr = reinterpret_cast<uintptr_t>(slots);
            const uint32_t objStride = 0x110u, cap = 6u, used = 5u, mask = 0x0001FFFFu;
            std::memcpy(poolHdr + 0x00, &storageAddr, sizeof(uintptr_t));
            std::memcpy(poolHdr + 0x08, &objStride, 4);
            std::memcpy(poolHdr + 0x0C, &cap, 4);
            std::memcpy(poolHdr + 0x10, &used, 4);
            std::memcpy(poolHdr + 0x28, &slotsAddr, sizeof(uintptr_t));
            std::memcpy(poolHdr + 0x30, &mask, 4);

            auto writeObjSlot = [&](size_t slot, bool occupied, uint8_t entType, size_t archSlot,
                                    float wx, float wy, float wz) {
                slots[slot] = occupied ? (0x00240000u | mask) : 0x00240002u;
                uint8_t* ent = storage + slot * objStride;
                const uintptr_t archPtr = reinterpret_cast<uintptr_t>(archetypes + archSlot * 0x80);
                std::memcpy(ent + 0x00, &fakeVtable, sizeof(uintptr_t));
                std::memcpy(ent + 0x20, &archPtr, sizeof(uintptr_t));
                ent[0x30] = entType;
                const int16_t sx = static_cast<int16_t>(std::floor(wx / 32.0f));
                const int16_t sy = static_cast<int16_t>(std::floor(wy / 32.0f));
                const float lx = wx - 32.0f * static_cast<float>(sx);
                const float ly = wy - 32.0f * static_cast<float>(sy);
                const uint32_t sector = (static_cast<uint32_t>(static_cast<uint16_t>(sy)) << 16u) |
                                        static_cast<uint32_t>(static_cast<uint16_t>(sx));
                std::memcpy(ent + 0x70, &lx, 4);
                std::memcpy(ent + 0x74, &ly, 4);
                std::memcpy(ent + 0x78, &wz, 4);
                std::memcpy(ent + 0x7C, &sector, 4);
            };

            writeObjSlot(0, true, 4u, 1, -484.56f, -157.53f, 4.94f);
            writeObjSlot(1, false, 4u, 0, -484.38f, -161.76f, 4.94f);
            writeObjSlot(2, true, 3u, 0, -484.40f, -161.70f, 4.94f);
            writeObjSlot(3, true, 4u, 0, -490.00f, -154.00f, 4.94f);
            writeObjSlot(4, true, 4u, 0, -485.1573f, -157.8114f, 4.9362f);
            writeObjSlot(5, true, 4u, 0, -510.00f, -161.76f, 4.94f);

            lmap::ObjectPoolMatch hit{};
            CHECK(lmap::findNearestObjectInPoolByModel64(img, lmap::kKnownGameBuild,
                                                         -484.375f, -161.759f, 4.936f, 15.0f,
                                                         kCrystalCardModel64, hit));
            CHECK(std::fabs(hit.wx - (-485.1573f)) < 1e-3f &&
                  std::fabs(hit.wy - (-157.8114f)) < 1e-3f &&
                  std::fabs(hit.wz - 4.9362f) < 1e-3f &&
                  hit.dist3d > 3.9f && hit.dist3d < 4.1f);

            CHECK(!lmap::findNearestObjectInPoolByModel64(img, 1234u, -484.375f, -161.759f, 4.936f, 15.0f, kCrystalCardModel64, hit));
            CHECK(!lmap::findNearestObjectInPoolByModel64(img, lmap::kKnownGameBuild, -484.375f, -161.759f, 4.936f, 2.0f, kCrystalCardModel64, hit));
            CHECK(!lmap::findNearestObjectInPoolByModel64(img, lmap::kKnownGameBuild, -484.375f, -161.759f, 4.936f, 15.0f, 0xCAFEBABEull, hit));

            lmap::Runtime3dNatives poolP3;
            poolP3.hasSpawnModel = true;
            poolP3.getSpawnModel = [](uint32_t h) { return h == 0x721099CDu ? kCrystalCardModel64 : 0ull; };
            poolP3.snapClosestModel = [img](const vh::Vector3& c, float rad, uint64_t m64, vh::Vector3& out) {
                lmap::ObjectPoolMatch m{};
                if (!lmap::findNearestObjectInPoolByModel64(img, lmap::kKnownGameBuild, c.x, c.y, c.z, rad, m64, m)) return false;
                out = {m.wx, m.wy, m.wz, 0.0f};
                return true;
            };
            lmap::Runtime3dRefiner cardRefiner;
            cardRefiner.setTargets({{0x721099CDu, 'c', "mg:1091901", -484.38, -161.76, 4.94f, true}});
            std::vector<lmap::RuntimeRefinedCoord> snappedOut;
            cardRefiner.tick(2000, -485.47, -158.28, 5.87, poolP3, {}, snappedOut);
            CHECK(snappedOut.size() == 1 && snappedOut[0].progressKey == "mg:1091901" &&
                  snappedOut[0].channel == lmap::RefineChannel::SpawnModel &&
                  std::fabs(snappedOut[0].wx - (-485.16)) < 1e-4 &&
                  std::fabs(snappedOut[0].wy - (-157.81)) < 1e-4);

            const uintptr_t badPoolPtr = reinterpret_cast<uintptr_t>(img + 0x02000000);
            std::memcpy(img + 0x0ABBE2E8, &badPoolPtr, sizeof(uintptr_t));
            CHECK(!lmap::findNearestObjectInPoolByModel64(img, lmap::kKnownGameBuild, -484.375f, -161.759f, 4.936f, 15.0f, kCrystalCardModel64, hit));

            VirtualFree(heap, 0, MEM_RELEASE);
            VirtualFree(img, 0, MEM_RELEASE);
        }
        std::printf("[PASS] Minimap 3D Z, pickRaisedSpot underwater guard, and CObject fwPool scan verified\n");
    }

    // Test optional nearby gameplay HUD
    st.nativeMap.active = false;
    st.menuOpen = false;
    st.cfg.showNearbyHud = true;
    ui.render(d2dCtx.Get(), st, icons, tel, 1920.0f, 1080.0f);
    {
        // The list of what is near: under the money, moved with the mouse with the menu open, kept (#48)
        const auto savedTel = tel;
        const auto savedIni = st.iniPath;
        st.iniPath = std::filesystem::temp_directory_path() / "leonida_nearby_test.ini";
        auto draw = [&] { ui.render(d2dCtx.Get(), st, icons, tel, 1920.0f, 1080.0f); };
        tel.valid = true;
        tel.wx = tel.wy = 60000.0;  // nothing around
        st.setupOpen = false;
        st.cfg.nearbyX = st.cfg.nearbyY = -1.0f;
        draw();
        CHECK(st.nearbyRect.right == 0.0f);
        st.menuOpen = true;  // there all the same, to be placed
        draw();
        CHECK(st.nearbyRect.top == 200.0f && st.nearbyRect.right == 1900.0f && st.nearbyRect.bottom > 230.0f);
        lmap::InputController mouse;
        lmap::SharedBridge nb;
        const float trackerX = st.cfg.trackerX, trackerY = st.cfg.trackerY;
        mouse.onLButtonDown(st, nb, tel, st.nearbyRect.left + 30.0f, st.nearbyRect.top + 10.0f);
        CHECK(mouse.draggingPanel());
        mouse.onMouseMove(st, 830.0f, 610.0f);
        draw();
        CHECK(st.nearbyRect.left == 800.0f && st.nearbyRect.top == 600.0f);
        mouse.onMouseMove(st, 5000.0f, 5000.0f);  // off the screen: kept whole inside it
        draw();
        CHECK(st.nearbyRect.right == 1920.0f && st.nearbyRect.bottom == 1080.0f);
        mouse.onLButtonUp(st);
        CHECK(!mouse.draggingPanel() && st.cfg.nearbyX == st.nearbyRect.left && st.cfg.nearbyY == st.nearbyRect.top);
        CHECK(st.cfg.trackerX == trackerX && st.cfg.trackerY == trackerY);
        lmap::Config kept;
        CHECK(kept.load(st.iniPath) && std::fabs(kept.nearbyX - st.cfg.nearbyX) < 0.1f && std::fabs(kept.nearbyY - st.cfg.nearbyY) < 0.1f);
        st.nativeMap.active = true;  // not on the map: the collection tracker is there
        draw();
        CHECK(st.nearbyRect.right == 0.0f);
        st.nativeMap.active = false;
        std::error_code ec;
        std::filesystem::remove(st.iniPath, ec);
        st.iniPath = savedIni;
        st.cfg.nearbyX = st.cfg.nearbyY = -1.0f;
        st.menuOpen = false;
        tel = savedTel;
        std::puts("[PASS] The list of what is near stays off the money, is moved with the mouse and stays there");
    }

    ui.shutdown();
    icons.shutdown();
    CoUninitialize();
    // Test pause-map hover & info-card UX fixes: drag-pan inertia guard, center deadzone,
    // pinned card, post-render syncHoverToVisiblePins. The icons stay in the safehouses' family (parent 0) for the map's filters.
    {
        CHECK(fakevise::lastParentStyle == 0u);
        using lmap::MapPointer;
        bool pad = false;
        CHECK(lmap::chooseMapPointer(pad, false, true, false, true, true, false) == MapPointer::GameCursor && !pad);
        CHECK(lmap::chooseMapPointer(pad, false, false, false, true, true, false) == MapPointer::Windows && !pad);
        CHECK(lmap::chooseMapPointer(pad, false, true, false, false, false, true) == MapPointer::PadSelector && pad);
        pad = false;
        CHECK(lmap::chooseMapPointer(pad, false, true, false, true, false, false) == MapPointer::PadSelector && pad);
        CHECK(lmap::chooseMapPointer(pad, true, false, false, true, true, true) == MapPointer::Windows && !pad);

        lmap::NativeMapSnapshot curSnap{};
        curSnap.active = true;
        curSnap.vpW = 3840.0f;
        curSnap.vpH = 2160.0f;
        curSnap.cursorX = 1920.0f;
        curSnap.cursorY = 1080.0f;
        float gx = 0.0f, gy = 0.0f;
        CHECK(!lmap::steeredMapCursor(curSnap, false, 2560.0f, 1440.0f, gx, gy, false));
        CHECK(lmap::steeredMapCursor(curSnap, false, 2560.0f, 1440.0f, gx, gy, true));
        CHECK(std::fabs(gx - 1280.0f) <= 0.5f && std::fabs(gy - 720.0f) <= 0.5f);

        lmap::OverlayAppState hSt{};
        hSt.viewW = 2560.0f;
        hSt.viewH = 1440.0f;
        hSt.cfg.overlayEnabled = true;
        hSt.cfg.showDetailOnHover = true;
        hSt.nativeMap.active = true;
        hSt.nativeMap.vpW = 2560.0f;
        hSt.nativeMap.vpH = 1440.0f;
        hSt.mouseX = 1280.0f;
        hSt.mouseY = 720.0f;
        hSt.menuOpen = true;
        hSt.menuRect = D2D1::RectF(16.0f, 16.0f, 400.0f, 900.0f);
        hSt.detailRect = D2D1::RectF(2100.0f, 16.0f, 2540.0f, 900.0f);
        const lmap::MarkerRef pinA{lmap::MapSource::MapGenie, 0};
        const lmap::MarkerRef pinB{lmap::MapSource::MapGenie, 1};
        hSt.pinnedMarker = pinA;
        hSt.hoveredMarker = pinB;
        CHECK(hSt.activeDetailMarker() == pinA);

        hSt.menuOpen = false;
        hSt.pinnedMarker = {};
        hSt.hoveredMarker = {};
        hSt.visiblePins.clear();
        lmap::InputController hInput;
        CHECK(!hInput.syncHoverToVisiblePins(hSt) && !hSt.hoveredMarker.valid());
        hSt.visiblePins.push_back({pinB, 1280.0f, 720.0f, false});
        CHECK(hInput.syncHoverToVisiblePins(hSt) && hSt.hoveredMarker == pinB);
    }
    std::printf("[PASS] Pause-map hover UX: drag inertia, center deadzone, pinned card, syncHoverToVisiblePins, VISE parent style 0\n");
    std::printf("[PASS] All Direct2D render passes succeeded (NativeMap + 3-Tab Menu + DetailCard + NearbyHUD)\n");
    return 0;
}
