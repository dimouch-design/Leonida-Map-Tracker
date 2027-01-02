// Offline regression tests. Route the production tracker through a fake ViceHook
// with owner-only existence/removal and game-wide coordinate lookup.
#include "../src/blip_tracker.h"
#include "../src/coords.h"
#include "../src/pin_art.h"
#include "../src/pause_pin_selection.h"
#include "../src/vise_icons.h"
#include "../src/world_blips.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <map>
#include <memory>
#include <unordered_set>

namespace vh {
Api& api() { static Api a{}; return a; }
void log(const char*, ...) {}
}
#define CHECK(expr) do { if (!(expr)) { std::fprintf(stderr, "Line %d: %s\n", __LINE__, #expr); std::exit(1); } } while (0)

namespace {
using Target = lmap::SharedBridge::MinimapTarget;
struct Blip { int owner; vh::Vector3 pos; };
std::map<int, Blip> world;
std::map<int, int> coordReads;
int checks = 0;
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
        ++checks;
        ++coordReads[id];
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

// Model VISE's name reuse, immutable revisions and hold counts. One active
// name may have many published pictures. Only the stored picture varies.
struct ArtApi {
    std::map<std::string, uint32_t> names;
    std::map<uint32_t, std::string> labels;
    size_t labelChanges = 0;
    uint32_t rejectLabelOnce = 0;
    uint32_t revision = 0;
    uint32_t parent = ~0u;  // of the last style
    int sprites = 0, styles = 0;
    static int VISE_CALL attach(void* out, uint32_t size) {
        vise_gameui_api_v1 api{};
        if (size != sizeof(api)) return 0;
        api.size = size;
        api.ctx = instance;
        api.text_set = [](void* ctx, uint32_t key, const char* text) {
            auto& rejected = static_cast<ArtApi*>(ctx)->rejectLabelOnce;
            if (key && key == rejected) {
                rejected = 0;
                return VISE_ERR_UNAVAILABLE;
            }
            ++static_cast<ArtApi*>(ctx)->labelChanges;
            static_cast<ArtApi*>(ctx)->labels[key] = text;
            return VISE_OK;
        };
        api.text_clear = [](void* ctx, uint32_t key) {
            static_cast<ArtApi*>(ctx)->labels.erase(key);
            return VISE_OK;
        };
        api.map_sprite_add = [](void* ctx, const vise_gameui_map_sprite_v1* in, uint32_t* key) {
            auto& a = *static_cast<ArtApi*>(ctx);
            CHECK(in->out_revision && in->rgba && in->width == 32 && in->height == 32);
            *key = a.names.emplace(in->name, 0x4D535052u + uint32_t(a.names.size())).first->second;
            *in->out_revision = ++a.revision;
            ++a.sprites;
            return VISE_OK;
        };
        api.map_style_add = [](void* ctx, const vise_gameui_map_style_v1* in, uint32_t* key) {
            auto& a = *static_cast<ArtApi*>(ctx);
            CHECK(in->sprite == a.names.at(in->name));
            a.parent = in->parent_style;
            *key = in->sprite + 512u;
            ++a.styles;
            return VISE_OK;
        };
        api.map_sprite_remove = [](void* ctx, uint32_t) {
            CHECK(--static_cast<ArtApi*>(ctx)->sprites >= 0);
            return VISE_OK;
        };
        api.map_style_remove = [](void* ctx, uint32_t) {
            CHECK(--static_cast<ArtApi*>(ctx)->styles >= 0);
            return VISE_OK;
        };
        std::memcpy(out, &api, size);
        return 1;
    }
    inline static ArtApi* instance = nullptr;
};

// The VISE variant pool publishes immutable records without new sprite
// names, style holds, or a temporary blip. Keep returned pointers stable.
struct VariantApi : ArtApi {
    struct Image {
        alignas(16) uint8_t record[0x70]{};
        std::string name;
        std::vector<uint8_t> pixels;
    };
    std::deque<Image> images;
    uint32_t first = 0, calls = 0;
    static vise_status_t VISE_CALL add(const vise_gameui_map_sprite_v1* in, uint32_t* key, const void** record) {
        auto& api = *static_cast<VariantApi*>(instance);
        CHECK(in && in->size == sizeof(*in) && key && record && in->out_revision);
        CHECK(in->name && api.names.contains(in->name) && in->rgba && in->width == 32 && in->height == 32);
        CHECK(in->shape == VISE_GAMEUI_MAP_SPRITE_FRAME_NONE);
        ++api.calls;
        const auto index = api.first + uint32_t(api.images.size());
        if (index >= 2048) return VISE_ERR_OUT_OF_MEMORY;
        auto& image = api.images.emplace_back();
        image.name = in->name;
        image.pixels.assign(in->rgba, in->rgba + 32*32*4);
        *key = 0x51AC0000u + index * 3u;
        std::memcpy(image.record + 0x5C, key, 4);
        *record = image.record;
        *in->out_revision = 257 + index;
        return VISE_OK;
    }
};

void checkNativeArtQueue() {
    using Art = lmap::PinArt;
    using Family = lmap::IconFamily;
    constexpr int cells = 29, variants = cells * Family::sheets * Art::count;
    static_assert(variants == 1392);
    VariantApi api;
    ArtApi::instance = &api;
    lmap::ViseMapIcons bank;
    CHECK(bank.attachTo(ArtApi::attach, VariantApi::add) && bank.nativeVariants());
    lmap::IconCatalog catalog;
    std::vector<std::shared_ptr<Family>> families;
    std::vector<std::shared_ptr<const Art>> registered;
    const auto cellName = [](int i) { return lmap::viseIconName("cell", std::to_string(i)); };
    for (int i = 0; i < cells; ++i) {
        auto family = std::make_shared<Family>();
        family->initial = 4;
        for (int sheet = 0; sheet < Family::sheets; ++sheet) {
            auto src = std::make_shared<lmap::IconPixels>(lmap::IconPixels{std::vector<uint8_t>(32*32*4, 255), 32, 32});
            for (size_t j = 0; j < src->rgba.size(); j += 4) {
                src->rgba[j] = uint8_t(i + 1);
                src->rgba[j + 1] = uint8_t(sheet + 1);
            }
            family->cells[sheet] = src;
        }
        catalog.emplace_back(cellName(i), family);
        families.push_back(family);
    }
    CHECK(bank.startCatalog(catalog) && bank.worldStyle());
    CHECK(api.parent == 0);  // Game mode: with the safehouses, for the map's filters
    for (int i = 0; i < cells; ++i) {
        registered.push_back(bank.categoryArt(cellName(i)));
        CHECK(registered.back() && registered.back()->initial == 4);
    }
    while (bank.pendingArtwork()) {
        CHECK(api.calls < variants && bank.preparePicture());
    }
    std::unordered_set<uint32_t> seen;
    std::vector<uint32_t> revisions;
    for (int pass = 0; pass < 10; ++pass) {
        size_t ordinal = 0;
        for (int sheet : {4,0,5,1,3,2}) {
            for (int i = 0; i < cells; ++i) {
                const auto& family = families[i];
                const auto name = cellName(i);
                const auto slot = "leonida_icon_00";
                const auto art = bank.categoryArt(name);
                CHECK(art == registered[i] && art->baseKey == api.names.at(slot) && art->parentRevision == 1);
                for (int index = 0; index < Art::count; ++index) {
                    const auto& pic = art->pictureFor(sheet, index);
                    CHECK(pic.revision >= 257 && pic.revision - 257 < api.images.size());
                    const auto& image = api.images[pic.revision - 257];
                    CHECK(pic.record == reinterpret_cast<uintptr_t>(image.record));
                    CHECK(pic.key == 0x51AC0000u + 3u * (pic.revision - 257));
                    if (!pass) {
                        CHECK(seen.insert(pic.revision).second && image.name == slot);
                        CHECK(image.pixels == Art::make(*family->cells[sheet], index).rgba);
                        revisions.push_back(pic.revision);
                    }
                    CHECK(pic.revision == revisions[ordinal++]);
                }
            }
            CHECK(bank.nativeVariants() && bank.lastRegistration() == VISE_OK);
            CHECK(bank.ready() && !bank.limited() && !bank.pendingArtwork());
            CHECK(bank.readyPictures() == variants && api.calls == variants && api.images.size() == variants);
            CHECK(bank.namesUsed() == 1 && api.names.size() == 1 && api.revision == 1);
            CHECK(api.sprites == 1 && api.styles == 1 && bank.readyDesigns() == cells);
        }
        CHECK(ordinal == variants);
    }
    bank.releaseAll();
    CHECK(!api.sprites && !api.styles);
    std::puts("[PASS] 29 native cells, six sheets and 1392 pixel-verified variants reuse a single held style");

    VariantApi almostFull;
    almostFull.first = 2048 - 3;
    ArtApi::instance = &almostFull;
    lmap::ViseMapIcons bounded;
    CHECK(bounded.attachTo(ArtApi::attach, VariantApi::add));
    CHECK(bounded.startCatalog(catalog));
    for (int i = 0; i < 3; ++i) CHECK(bounded.preparePicture());
    CHECK(!bounded.preparePicture() && bounded.limited() && !bounded.pendingArtwork());
    CHECK(bounded.lastRegistration() == VISE_ERR_OUT_OF_MEMORY && bounded.namesUsed() == 1);
    CHECK(!bounded.preparePicture());
    CHECK(almostFull.calls == 4 && bounded.readyPictures() == 3 && almostFull.revision == 1);
    bounded.releaseAll();
    CHECK(!almostFull.sprites && !almostFull.styles);
    ArtApi::instance = nullptr;
    std::puts("[PASS] The VISE variant pool stops at 2048 variants without spending standard revisions or retrying");
}

void checkRendererArtwork() {
    using Icons = lmap::ViseMapIcons;
    VariantApi api;
    ArtApi::instance = &api;
    Icons bank;
    CHECK(bank.attachTo(ArtApi::attach, VariantApi::add));
    const auto free = [](uint32_t) { return false; };
    auto family = std::make_shared<lmap::IconFamily>();
    for (auto& cell : family->cells)
        cell = std::make_shared<lmap::IconPixels>(lmap::IconPixels{std::vector<uint8_t>(32*32*4, 255), 32, 32});
    lmap::IconCatalog catalog;
    for (int i = 0; i < 96; ++i) catalog.emplace_back(std::to_string(i), family);

    // Default Overlay and Mod icons need no sprite holds or world variants.
    bank.releaseUnused(false, free);
    CHECK(!api.sprites && !api.styles && !api.calls && !bank.pendingArtwork());
    auto pixel = *family->cells[0];
    const auto nearby = [&](int i) {
        pixel.rgba[0] = uint8_t(i);
        return bank.styleFor("near" + std::to_string(i), pixel);
    };
    for (int i = 0; i < 20; ++i) CHECK(nearby(i));
    const auto first = nearby(0);
    CHECK(first && api.styles == 20 && api.sprites == 20 && !api.calls && bank.picturesMade() == 20);
    bank.releaseUnused(false, [first](uint32_t s) { return s != first; });
    CHECK(nearby(20) && api.styles == 20 && bank.picturesMade() == 21 && !api.calls);
    bank.releaseUnused(false, free);
    CHECK(nearby(0) == first && bank.picturesMade() == 21);
    // Keep an owner through the handoff. Its name must not be overwritten.
    bank.releaseUnused(true, [first](uint32_t s) { return s == first; });
    CHECK(!bank.startCatalog(catalog) && api.styles == 1 && !api.calls);
    bank.releaseUnused(true, free);
    CHECK(!api.sprites && !api.styles);
    // One design can move to a second slot when the first is busy. Both
    // assignments must remain reusable without spending more picture slots.
    for (int i = 21; i < Icons::kMaxNames; ++i) CHECK(nearby(i));
    CHECK(nearby(0) == first);
    for (int i = 1; i < Icons::kMaxNames; ++i) CHECK(nearby(i));
    CHECK(nearby(40) == first);
    pixel.rgba[0] = 0;
    const auto second = bank.styleFor("near0", pixel, [first](uint32_t s) { return s == first; });
    CHECK(second && second != first);
    const int spent = bank.picturesMade();
    for (int i = 0; i < 10; ++i) {
        bank.releaseUnused(false, free);
        CHECK(nearby(0) == first);
        bank.releaseUnused(false, free);
        CHECK(nearby(40) == first);
        pixel.rgba[0] = 0;
        CHECK(bank.styleFor("near0", pixel, [first](uint32_t s) { return s == first; }) == second);
        CHECK(bank.picturesMade() == spent);
    }
    // Even after the minimap has exhausted its own allowance, Game can start.
    for (int i = spent; i < Icons::kMaxPictures - 1; ++i) CHECK(nearby(i));
    CHECK(!nearby(Icons::kMaxPictures) && bank.namesUsed() == Icons::kMaxNames);
    bank.releaseUnused(true, free);
    CHECK(bank.startCatalog(catalog) && bank.picturesMade() == Icons::kMaxPictures);
    const auto worldStyle = bank.worldStyle();
    for (int i = 0; i < 12; ++i) CHECK(bank.preparePicture());
    const auto firstImage = bank.categoryArt("0")->pictureFor(0, 0).record;
    CHECK(firstImage && api.calls == 12);
    bank.releaseUnused(false, [worldStyle](uint32_t s) { return s == worldStyle; });
    CHECK(api.styles == 1 && bank.worldStyle() == worldStyle);
    bank.releaseUnused(false, free);
    CHECK(!api.styles && !api.sprites && !bank.worldStyle() && !bank.pendingArtwork());
    CHECK(!bank.preparePicture() && api.calls == 12);
    CHECK(nearby(0) == first && !bank.pendingArtwork());
    bank.releaseUnused(true, free);
    CHECK(bank.startCatalog(catalog) && bank.worldStyle() == worldStyle);
    while (bank.pendingArtwork()) CHECK(bank.preparePicture());
    CHECK(api.calls == 1824 && bank.categoryArt("0")->pictureFor(0, 0).record == firstImage);
    bank.releaseUnused(false, free);
    CHECK(!api.styles && !api.sprites && bank.startCatalog(catalog));
    CHECK(!bank.pendingArtwork() && bank.readyPictures() == 1824 && api.calls == 1824);
    bank.releaseAll();
    CHECK(!api.sprites && !api.styles);
    ArtApi::instance = nullptr;
    std::puts("[PASS] Overlay starts empty, 20 nearest use standard sprites, Game resumes 1824 variants without duplicates");
}

void checkPinPixels() {
    using Art = lmap::PinArt;
    lmap::IconPixels source{std::vector<uint8_t>(96 * 96 * 4, 0), 96, 96};
    for (size_t i = 0; i < source.rgba.size(); i += 4) {
        source.rgba[i] = 192;
        source.rgba[i + 3] = 255;
    }
    source.rgba[3] = 0;
    const auto original = source.rgba;
    const int alpha[] = {255, 180, 105, 31};
    for (int step = 0; step < 4; ++step) {
        CHECK(Art::fadeStep(Art::opacity(step)) == step);
        const auto plain = Art::make(source, 2 * step);
        const auto marked = Art::make(source, 2 * step + 1);
        CHECK(plain.rgba.size() == original.size() && marked.rgba.size() == original.size());
        CHECK(plain.rgba[3] == 0 && marked.rgba[3] == 0);
        CHECK(plain.rgba[4] == 192 && plain.rgba[7] == alpha[step]);
        CHECK(marked.rgba[4] == 192 && marked.rgba[7] == std::round(alpha[step] * .4f));
        // The badge and tick fade along with the body in straight RGBA.
        const auto* green = &marked.rgba[(9 * 96 + 78) * 4];
        const auto* tick = &marked.rgba[(17 * 96 + 81) * 4];
        CHECK(green[0] == 40 && green[1] == 209 && green[2] == 124 && green[3] == alpha[step]);
        CHECK(tick[0] == 255 && tick[1] == 255 && tick[2] == 255 && tick[3] == alpha[step]);
    }
    CHECK(source.rgba == original && Art::make(source, 0).rgba == original);
    CHECK(Art::fadeStep(.12f) == 3 && Art::fadeStep(1.f) == 0);
    std::puts("[PASS] Normal and checked art preserve RGB and transparency through all four fade levels");
}

#ifdef _WIN32
void checkMapImageLayouts() {
    using Pool = lmap::LiveMapPool;
    constexpr DWORD legacy = 0x0B06D000, nativeSize = 0x0B073000;
    // Reserve the image, committing only the header and fixed-location table pages.
    auto* image = static_cast<uint8_t*>(VirtualAlloc(nullptr, nativeSize, MEM_RESERVE, PAGE_NOACCESS));
    CHECK(image && VirtualAlloc(image, 0x1000, MEM_COMMIT, PAGE_READWRITE));
    CHECK(VirtualAlloc(image + Pool::fixedTableRva, 0x68, MEM_COMMIT, PAGE_READWRITE));
    auto* dos = reinterpret_cast<IMAGE_DOS_HEADER*>(image);
    dos->e_magic = IMAGE_DOS_SIGNATURE;
    dos->e_lfanew = 0x80;
    auto* nt = reinterpret_cast<IMAGE_NT_HEADERS64*>(image + dos->e_lfanew);
    nt->Signature = IMAGE_NT_SIGNATURE;
    nt->FileHeader.Machine = IMAGE_FILE_MACHINE_AMD64;
    nt->FileHeader.TimeDateStamp = 0x6AF783D4;
    auto* table = image + Pool::fixedTableRva;
    auto& get = *reinterpret_cast<uintptr_t*>(table + 0x28);
    auto& set = *reinterpret_cast<uintptr_t*>(table + 0x60);
    get = reinterpret_cast<uintptr_t>(image) + 0x427C50;
    set = reinterpret_cast<uintptr_t>(image) + 0x584A5A0;
    const auto supported = [&] { return Pool::supported(image, lmap::kKnownGameBuild); };
    for (DWORD size : {legacy, nativeSize}) {
        nt->OptionalHeader.SizeOfImage = size;
        CHECK(supported());
        CHECK(!Pool::supported(image, 0));
        ++nt->FileHeader.TimeDateStamp;
        CHECK(!supported());
        --nt->FileHeader.TimeDateStamp;
        ++get;
        CHECK(!supported());
        --get;
        ++set;
        CHECK(!supported());
        --set;
    }
    nt->OptionalHeader.SizeOfImage = nativeSize + 0x1000;
    CHECK(!supported());
    CHECK(VirtualFree(image, 0, MEM_RELEASE));
    std::puts("[PASS] Legacy and Vodka Native map images require the verified build and both location methods");
}
#endif

// A coordinate blip has a separate world position. The game refreshes the
// displayed XY from this object even when no script tick or view edit runs.
struct alignas(16) TestLocation {
    static constexpr uintptr_t fixedTable = 0x10000;
    uintptr_t table = fixedTable;
    uint64_t tag = 0x168;
    lmap::LiveMapPin::Bits xy = 0;
    float z = 42.f, w = 0.f;

    void attach(uint8_t* slot) {
        auto* self = this;
        std::memcpy(slot + 0xB0, &self, sizeof(self));
        xy = lmap::LiveMapPin::load(slot + 0xD0);
        std::memcpy(slot + 0xD8, &z, sizeof(z));
    }

    void refresh(uint8_t* slot, float expectedZ = 42.f) const {
        std::memcpy(slot + 0xD0, &xy, sizeof(xy));
        std::memcpy(slot + 0xD8, &z, sizeof(z));
        CHECK(table == fixedTable && tag == 0x168 && z == expectedZ && w == 0.f);
    }
};

void checkViewPriority() {
    lmap::NativeMapSnapshot cam;
    cam.active = true;
    cam.vpW = 2000;
    cam.vpH = 1000;
    auto& m = cam.fullComposite.c;
    m[0][0] = m[1][1] = m[3][3] = 1;
    lmap::MapPinView view{true, -10, -5, 1, true, 0, 4, false, true};
    std::vector<lmap::PausePin> pins{
        {10, 1010, 522, {}, {}, true},  // collected at centre
        {20, 1310, 522, {}, {}},       // 300 pixels right
        {30, 1010, 322, {}, {}},       // 200 pixels above
        {40, 2015, 522, {}, {}},       // outside right edge
        {50, 1010, 1020, {}, {}},      // icon centre just inside the bottom
        {60, 1010, 15, {}, {}},        // icon above top
        {70, 710, 522, {}, {}}};       // tie with 20
    std::unordered_set<uint64_t> selected;
    lmap::PausePinSelection selection;
    CHECK(selection.update(cam, view, 2, pins, selected, true));
    CHECK(selection.inView == 5 && selected.size() == 2 && selected.contains(30) && selected.contains(20));
    std::unordered_set<uint64_t> overflow;
    selection.collectOverflow(overflow);
    CHECK(overflow.size() == 3 && overflow.contains(10) && overflow.contains(50) && overflow.contains(70));
    CHECK(!overflow.contains(40) && !overflow.contains(60)); // off screen
    CHECK(!selection.needsUpdate(cam, view, 2));
    std::reverse(pins.begin(), pins.end());
    CHECK(selection.update(cam, view, 2, pins, selected, true));
    CHECK(selected.contains(30) && selected.contains(20));
    CHECK(selection.update(cam, view, 5, pins, selected, false));
    CHECK(selected.contains(10) && selected.contains(50) && !selected.contains(60) && !selected.contains(40));
    selection.collectOverflow(overflow);
    CHECK(overflow.empty()); // seven filtered, five visible, five slots
    m[3][0] = -.1f;
    CHECK(selection.needsUpdate(cam, view, 5) && !selection.update(cam, view, 5, pins, selected, false));
    view.dx -= 10;
    CHECK(selection.update(cam, view, 5, pins, selected, false));
    CHECK(selected.contains(40) && !selected.contains(10));
    selection.collectOverflow(overflow);
    CHECK(overflow.size() == 1 && overflow.contains(10));
    CHECK(selection.update(cam, view, 0, pins, selected, false) && selected.empty());
    selection.collectOverflow(overflow);
    CHECK(overflow.empty()); // initial registration cannot flash an entire overlay
    CHECK(selection.update(cam, view, 10, pins, selected, false) && selected.size() == pins.size());
    selection.collectOverflow(overflow);
    CHECK(overflow.empty());
    m[3][1] += 200;
    CHECK(!selection.needsUpdate(cam, view, 10)); // all filters fit, no work while panning
    std::puts("[PASS] Native screen priority, centre distance, deterministic ties, anchors, offsets and slot changes");
    {
        // Two pins at the same place on the ground, one 600 m up: off the top of the tilted map. The height of
        // the map's centre changes neither, except where every pin is on it.
        auto tilted = cam;
        tilted.fullComposite.c[3][0] = tilted.fullComposite.c[3][1] = 0;
        tilted.fullComposite.c[2][1] = -1;
        const float nan = std::numeric_limits<float>::quiet_NaN();
        const std::vector<lmap::PausePin> two{{1, 1000, 500, {}, {}, false, 600.f}, {2, 1000, 500, {}, {}, false, 0.f},
                                              {3, 1000, 500, {}, {}, false, nan}};
        lmap::MapPinView flat{true};
        std::unordered_set<uint64_t> chosen;
        lmap::PausePinSelection ranked;
        for (float centre : {0.f, 90.f}) {
            tilted.zPlane = centre;
            ranked.update(tilted, flat, 1, two, chosen, true);
            CHECK(!ranked.point(0)->inside && ranked.point(1)->inside);
            CHECK(std::abs(ranked.point(1)->ny * tilted.vpH - 500.f) < .01f);
            CHECK(std::abs(ranked.point(2)->ny * tilted.vpH - (500.f - centre)) < .01f);
        }
        flat.mapZ = 90.f;
        ranked.update(tilted, flat, 1, two, chosen, true);
        for (uint32_t i = 0; i < 3; ++i) CHECK(std::abs(ranked.point(i)->ny * tilted.vpH - 410.f) < .01f);
        std::puts("[PASS] The ranking projects each icon at the height the game is given");
    }
    // Keep the native winner while a different overflow marker enters the screen.
    pins = {{1, 1000, 500, {}, {}}, {2, 20, 500, {}, {}}, {3, 2020, 500, {}, {}}};
    m[3][0] = m[3][1] = 0;
    view.dx = view.dy = 0;
    CHECK(selection.update(cam, view, 1, pins, selected, true));
    selection.collectOverflow(overflow);
    CHECK(selected.contains(1) && overflow.size() == 1 && overflow.contains(2));
    m[3][0] = -50;
    CHECK(!selection.update(cam, view, 1, pins, selected, false));
    selection.collectOverflow(overflow);
    CHECK(selected.contains(1) && overflow.size() == 1 && overflow.contains(3));
    std::puts("[PASS] Only visible overflow IDs change at the map edge even with unchanged native winners");

    // Reproduce two observed slot budgets with a single category, plus off-screen pins.
    pins.clear();
    m[3][0] = 0;
    for (unsigned i = 0; i < 3906; ++i)
        pins.push_back({i, i < 2103 ? 100. + i % 1800 : 2100., 500., "same", {}, i < 100});
    CHECK(selection.update(cam, view, 2020, pins, selected, true));
    selection.collectOverflow(overflow);
    CHECK(selection.inView == 2103 && selected.size() == 2020 && overflow.size() == 83);
    pins[2101].x = pins[2102].x = 2100.;
    CHECK(selection.update(cam, view, 2016, pins, selected, true));
    selection.collectOverflow(overflow);
    CHECK(selection.inView == 2101 && selected.size() == 2016 && overflow.size() == 85);
    for (const auto& pin : pins) {
        CHECK(!overflow.contains(pin.marker) || pin.collected);
        CHECK(selected.count(pin.marker) + overflow.count(pin.marker) == size_t(pin.marker < 2101));
    }
    std::puts("[PASS] Dynamic game capacity splits a single category into 2020 + 83 and 2016 + 85");
}

void checkFilterSwap() {
    using Pin = lmap::LiveMapPin;
    using Pool = lmap::LiveMapPool;
    constexpr unsigned count = 2018, first = 261, second = 1994;
    std::vector<uint8_t> slots(count * Pool::stride);
    std::vector<TestLocation> locations(count);
    std::vector<uint32_t> flags(count, 0x01000001);
    alignas(8) uint8_t header[0x38]{};
    const uint8_t* addr = header;
    Pool pool{&addr, header, slots.data(), flags.data(), count, 1, TestLocation::fixedTable};
    std::memcpy(header, &pool.slots, 8);
    std::memcpy(header + 0x28, &pool.flags, 8);
    VariantApi api;
    api.first = 224; // Other mods have already used the reserved share.
    ArtApi::instance = &api;
    lmap::ViseMapIcons bank;
    CHECK(bank.attachTo(ArtApi::attach, VariantApi::add));
    auto family = std::make_shared<lmap::IconFamily>();
    family->initial = 4;
    for (auto& cell : family->cells)
        cell = std::make_shared<lmap::IconPixels>(lmap::IconPixels{std::vector<uint8_t>(32*32*4, 255), 32, 32});
    lmap::IconCatalog catalog{{"home", family}};
    for (int i = 0; i < 95; ++i) catalog.emplace_back(std::to_string(i), family);
    CHECK(bank.startCatalog(catalog));
    const auto style = bank.worldStyle();
    const auto art = bank.categoryArt("home");
    CHECK(style && art);
    while (bank.pendingArtwork()) CHECK(bank.preparePicture());
    CHECK(bank.namesUsed() == 1 && !bank.limited() && bank.readyPictures() == 1824);
    CHECK(api.calls == 1824 && api.calls + api.first == lmap::ViseMapIcons::kVariantCapacity);
    CHECK(bank.readyDesigns(93) == 93 && bank.readyDesigns() == 96);
    for (const auto& entry : catalog) {
        const auto pictures = bank.categoryArt(entry.first);
        CHECK(pictures);
        for (int sheet = 0; sheet < lmap::IconFamily::sheets; ++sheet) {
            for (int index = 0; index < lmap::PinArt::count; ++index) {
                const bool expected = index < 2 || index == 6 || (index == 7 && sheet == family->initial);
                CHECK(bool(pictures->pictureFor(sheet, index).record) == expected);
            }
        }
    }
    alignas(16) uint8_t original[0x70]{};
    const auto record = reinterpret_cast<uintptr_t>(original);
    const uint32_t revisionKey = 0x4D535092;
    std::memcpy(original + 0x5C, &revisionKey, 4);
    // Simulate a full pool retained across a paused filter change. Unused
    // slots exercise borrowing and label restoration without any new ADDs.
    lmap::BlipTracker tracker;
    tracker.setIcons(bank);
    std::unordered_set<uint64_t> home, other, done;
    std::vector<lmap::PausePin> choices;
    for (unsigned i = 0; i < count; ++i) {
        const bool spare = i >= first;
        const auto idAtHome = spare ? UINT64_MAX - i : uint64_t(i);
        if (!spare) home.insert(idAtHome);
        const float x = spare ? 24576.f + 32.f * (i % 64) : float(i);
        const float y = spare ? 24576.f + 32.f * (i / 64) : -8.f;
        const int h = (i << 8) | 1;
        auto* p = pool.slots + i * Pool::stride;
        const auto xy = Pin::bits(x, y), scale = Pin::bits(1, 1);
        std::memcpy(p + 0x140, &h, 4);
        std::memcpy(p + 0x88, &style, 4);
        p[0x114] = 1;
        std::memcpy(p + 0xD0, &xy, 8);
        std::memcpy(p + 0xE8, &scale, 8);
        std::memcpy(p + 0xE0, &record, 8);
        std::memcpy(p + 0x100, &art->baseKey, 4);
        locations[i].attach(p);
        auto pin = Pin::pending(style, x, y, 1, 42.f);
        pin.art = art;
        CHECK(bank.claimLabel(i+1, "Original"));
        tracker.track(idAtHome, i + 99, {x,y,42}, h, 0, style, pin, i+1, "Original", spare);
        if (i >= second) continue;
        const auto id = 10000u + i;
        choices.push_back({id, 500. + i, -3., std::to_string(i % 95), "New " + std::to_string(i)});
        other.insert(id);
        if (i >= 1700) done.insert(id);
    }
    const auto before = api.calls;
    lmap::MapPinView view{true, -1.66, -1.56, 1, true, 0, 4, false, true};
    view.mapZ = -.3921557f;
    auto select = [&](const auto& filter, size_t expected) {
        size_t skipped = 0;
        CHECK(tracker.present(pool, view, skipped, done, {2}, nullptr, &filter, &choices) == count && !skipped);
        const auto pins = tracker.gamePins();
        CHECK(pins.size() == expected && tracker.handleCount() == count && api.calls == before);
        std::unordered_set<uint64_t> ids;
        for (const auto& p : pins) {
            CHECK(ids.insert(p.markerId).second);
            if (p.markerId >= 10000) {
                const auto& choice = choices.at(p.markerId - 10000);
                CHECK(p.x == float(choice.x + view.dx) && p.y == float(choice.y + view.dy));
                const auto index = view.fade * 2 + int(done.contains(p.markerId));
                CHECK(api.labels.at(unsigned(p.markerId-10000)+1) == choice.name);
                const auto picture = bank.filterArt(choice.icon, 4, index)->pictures[index].record;
                CHECK(Pin::load(pool.slots + (p.markerId-10000)*Pool::stride + 0xE0) == Pin::Bits(picture));
            } else {
                CHECK(home.contains(p.markerId) && p.x == float(p.markerId + view.dx) && p.y == float(-8 + view.dy));
                CHECK(api.labels.at(unsigned(p.markerId)+1) == "Original");
            }
        }
    };
    select(home, first);
    select(other, second);
    {
        // While paused the script cannot refresh targets. Slot 1 is on loan
        // and its original marker is absent from the current filter.
        const auto initial = api.labelChanges;
        const auto oldName = choices[0].name;
        tracker.refreshHomeLabels({{0, "Brücke"}});
        choices[0].name = "Pont";
        api.rejectLabelOnce = 1;
        size_t skipped = 0;
        CHECK(tracker.present(pool, view, skipped, done, {}, nullptr, &other, &choices) == count - 1);
        CHECK(skipped == 1 && api.labels.at(1) == oldName && tracker.gamePins().size() == second - 1);
        select(other, second);
        select(other, second);
        CHECK(api.labelChanges == initial + 1 && api.labels.at(1) == "Pont");
        CHECK(tracker.present(pool, view, skipped, done, {}, nullptr, &home, &choices) == count && !skipped);
        CHECK(api.labels.at(1) == "Brücke");
        tracker.refreshHomeLabels({{0, "Мост"}});
        const auto beforeSwitch = api.labelChanges;
        CHECK(tracker.present(pool, view, skipped, done, {}, nullptr, &home, &choices) == count && !skipped);
        CHECK(api.labels.at(1) == "Мост" && api.labelChanges == beforeSwitch + 1);
        tracker.refreshHomeLabels({{0, "Original"}});
        choices[0].name = oldName;
        select(home, first);
        select(other, second);
        std::puts("[PASS] Paused language switch updates home and borrowed labels, retries failed writes and keeps handles");
    }
    for (const auto& loc : locations) CHECK(loc.z == *view.mapZ);
    {
        // The 3D map: each marker at its own height, one lent another's slot included
        const auto plane = std::exchange(view.mapZ, std::nullopt);
        std::unordered_map<uint64_t, float> heights;
        for (unsigned i = 0; i < first; ++i) heights[i] = 100.f + i;
        for (unsigned i = 0; i < second; ++i) heights[choices[i].marker] = 5000.f + i;
        tracker.setHeights(heights);
        select(home, first);
        for (unsigned i = 0; i < first; ++i) CHECK(locations[i].z == 100.f + i);
        select(other, second);
        for (unsigned i = 0; i < second; ++i) CHECK(locations[i].z == 5000.f + i);
        // An interior or the flat map: one height again
        view.mapZ = plane;
        select(other, second);
        for (const auto& loc : locations) CHECK(loc.z == *view.mapZ);
        // The map closed: the altitude each was added with, for the radar
        auto closed = view;
        closed.visible = closed.pauseMap = false;
        closed.mapZ.reset();
        size_t skipped = 0;
        CHECK(tracker.present(pool, closed, skipped, done, {}, nullptr, &other, &choices) == count && !skipped);
        for (const auto& loc : locations) CHECK(loc.z == 42.f);
        tracker.setHeights({});
        select(other, second);
        std::puts("[PASS] Game icons stand at their own ground's height on the 3D map, lent slots included");
    }
    view.fade = 3;
    view.showCollected = false;
    select(other, 1700);
    view.fade = 0;
    select(home, first);
    select(other, 1700);
    view.visible = false;
    select(other, 1);
    // No additional registrations are allowed when changing filters or sheets.
    CHECK(bank.startCatalog(catalog) && bank.readyPictures() == before && !bank.pendingArtwork());
    CHECK(!bank.filterArt("unknown", 4, 0));
    for (int i = 0; i < lmap::IconFamily::sheets; ++i) {
        view.visible = true;
        view.atlas = i;
        view.showCollected = true;
        for (int fade : {0, 1, 2, 3, 0}) {
            view.fade = fade;
            size_t skipped = 0;
            CHECK(tracker.present(pool, view, skipped, done, {}, nullptr, &other, &choices) == count);
            CHECK(!skipped && tracker.gamePins().size() == second && api.calls == before);
            std::unordered_set<uint32_t> plain, checked;
            for (unsigned j = 0; j < second; ++j) {
                const auto& c = choices[j];
                const auto pixels = bank.categoryArt(c.icon);
                const auto badge = int(done.contains(c.marker));
                auto* slot = pool.slots + j * Pool::stride;
                const auto image = Pin::load(slot + 0xE0);
                bool matches = false;
                for (int k = badge; k < lmap::PinArt::count; k += 2) {
                    const auto& pic = pixels->pictureFor(i, k);
                    if (!pic.record || Pin::Bits(pic.record) != image) continue;
                    CHECK(*reinterpret_cast<const uint32_t*>(slot + 0x100) == pic.key);
                    (badge ? checked : plain).insert(pic.key);
                    matches = true;
                }
                CHECK(matches);
            }
            CHECK(plain.size() == 95 && checked.size() == 95);
        }
    }
    std::puts("[PASS] 96 designs share one style, all six icon sets show the right category and collection state at every fade");
    // Add the second filter without disabling the first. Both groups must
    // compete for the same handles on every pan, including occupied originals.
    for (auto& choice : choices) choice.collected = done.contains(choice.marker);
    for (unsigned i = 0; i < first; ++i) choices.push_back({i, double(i), -8., "home", "Original"});
    view.atlas = 4;
    lmap::NativeMapSnapshot cam;
    cam.active = true;
    cam.vpW = 1000;
    cam.vpH = 500;
    auto& m = cam.fullComposite.c;
    m[1][1] = m[3][3] = 1;
    m[3][1] = 250;
    lmap::PausePinSelection selection;
    std::unordered_set<uint64_t> wanted;
    auto pan = [&](float left, float span, bool reset = false) {
        m[0][0] = cam.vpW / span;
        m[3][0] = -left * m[0][0];
        const auto calls = api.calls;
        if (selection.update(cam, view, count, choices, wanted, reset)) {
            size_t skipped = 0;
            CHECK(tracker.present(pool, view, skipped, done, {}, nullptr, &wanted, &choices) == count && !skipped);
        }
        CHECK(api.calls == calls && tracker.handleCount() == count);
        const auto pins = tracker.gamePins();
        CHECK(pins.size() == count);
        auto missing = wanted;
        for (size_t j = 0; j < pins.size(); ++j) {
            const auto& p = pins[j];
            CHECK(missing.erase(p.markerId) == 1);
            const auto& c = choices.at(p.markerId >= 10000 ? p.markerId - 10000 : second + p.markerId);
            CHECK(p.x == float(c.x + view.dx) && p.y == float(c.y + view.dy));
            CHECK(api.labels.at(unsigned(j + 1)) == c.name);
            CHECK(locations[j].xy == Pin::bits(p.x, p.y));
        }
        CHECK(missing.empty());
        std::unordered_set<uint64_t> overflow;
        selection.collectOverflow(overflow);
        CHECK(overflow.size() == (selection.inView > count ? selection.inView - count : 0));
        for (const auto& c : choices) {
            const bool inside = c.x + view.dx >= left && c.x + view.dx < left + span;
            CHECK(overflow.contains(c.marker) == (inside && !wanted.contains(c.marker)));
            if (inside && (selection.inView <= count || !c.collected)) CHECK(wanted.contains(c.marker));
        }
    };
    pan(1500, 1000, true);
    CHECK(!wanted.contains(0) && wanted.contains(10000 + second - 1));
    const auto writes = api.labelChanges;
    pan(1499, 1000);
    CHECK(api.labelChanges - writes <= 2);
    pan(-10, 1000);
    CHECK(wanted.contains(0) && !wanted.contains(10000 + second - 1));
    pan(-10, 3000);
    CHECK(selection.inView == first + second && wanted.contains(10000 + 1700));
    CHECK(!wanted.contains(10000 + second - 1));
    const auto wide = wanted;
    pan(1500, 1000);
    pan(-10, 3000, true);
    CHECK(wanted == wide);
    view.visible = false;
    view.mapZ.reset();
    size_t missed = 0;
    CHECK(tracker.present(pool, view, missed, done, {2}, nullptr, &wanted, &choices) == count && !missed);
    for (const auto& loc : locations) CHECK(loc.z == 42.f);
    const auto radar = tracker.gamePins();
    CHECK(radar.size() == 1 && radar.front().markerId == 2 && api.labels.at(3) == "Original");
    std::puts("[PASS] Combined 2255 markers, native-only pan/zoom, full viewport, live title reuse and radar restore");
    bank.releaseAll();
    CHECK(api.labels.empty());
    std::puts("[PASS] Paused filter swap 261 -> 1994 -> 1700 -> 261, titles, XY, pictures, selector and radar");
}

void checkOffsetRefresh(const lmap::LiveMapPool& pool, uint32_t style, TestLocation& location) {
    using Pin = lmap::LiveMapPin;
    constexpr float x = .25f, y = -5000.5f;
    lmap::BlipTracker single;
    single.track(111, 77, {x, y, 42}, 1, 0, style, Pin::pending(style, x, y, .78f, 42.f));
    lmap::MapPinView view{true, 0, 0, .78f};
    view.pauseMap = true;
    size_t skipped = 0;
    for (double offset : {-1.66, 8.34, 18.34, -1.66, 0.0}) {
        view.dx = offset;
        view.dy = offset == 0 ? 0 : -1.56;
        CHECK(single.present(pool, view, skipped) == 1 && !skipped);
        const auto expected = Pin::bits(float(x + view.dx), float(y + view.dy));
        CHECK(Pin::load(pool.slots + 0xD0) == expected);
        location.refresh(pool.slots);
        CHECK(Pin::load(pool.slots + 0xD0) == expected);
        const auto pins = single.gamePins();
        CHECK(pins.size() == 1 && Pin::bits(pins[0].x, pins[0].y) == expected);
    }
    std::puts("[PASS] Two 10 m edits and reset survive game refresh without another view change or script tick");
}

void checkMapHeight(const lmap::LiveMapPool& pool, uint32_t style, TestLocation& location) {
    using Pin = lmap::LiveMapPin;
    float x = .25f, y = -5000.5f;
    auto* p = pool.slots;
    auto pin = Pin::pending(style, x, y, .78f, location.z);
    lmap::MapPinView view{true, 0, 0, .78f};
    view.pauseMap = true;
    lmap::NativeMapSnapshot cam;
    cam.active = true;
    auto& m = cam.fullComposite.c;
    m[0][0] = m[1][1] = m[3][3] = 1;
    m[3][0] = 800; m[3][1] = 5500;
    m[2][1] = -4; m[2][3] = -.00025f;
    const auto xy = location.xy;
    const auto originalZ = location.z;
    const auto cached = [&] { return std::bit_cast<float>(Pin::heightBits(p + 0xD0)); };
    for (float plane : {-.3921557f, 16.f, 0.f}) {
        cam.zPlane = plane;
        view.mapZ = cam.zPlane;
        CHECK(pin.update(pool, 1, x, y, view));
        CHECK(location.z == plane && cached() == plane && location.xy == xy);
        location.refresh(p, plane);
        float sx, sy, u, v;
        CHECK(cam.projectWorldToDip(x, y, cam.vpW, cam.vpH, sx, sy));
        CHECK(cam.projectWorldToNorm(x, y, cached(), u, v));
        CHECK(u * cam.vpW == sx && v * cam.vpH == sy);
    }
    // Neither a changed source nor a changed display may be overwritten.
    view.dx = 10;
    for (float plane : {0.f, 3.f}) {
        view.mapZ = plane;
        location.z = 8.f;
        CHECK(!pin.update(pool, 1, x, y, view) && location.z == 8.f && cached() == 0.f);
        location.z = 0.f;
        const float other = 9.f;
        std::memcpy(p + 0xD8, &other, sizeof(other));
        CHECK(!pin.update(pool, 1, x, y, view) && location.z == 0.f && cached() == other);
        CHECK(location.xy == xy && Pin::load(p + 0xD0) == xy);
        location.refresh(p, 0.f);
    }
    view.dx = 0;
    view.mapZ = std::numeric_limits<float>::infinity();
    CHECK(!pin.update(pool, 1, x, y, view) && cached() == 0.f);
    view.mapZ.reset();
    view.pauseMap = false;
    CHECK(pin.update(pool, 1, x, y, view));
    CHECK(location.z == originalZ && cached() == originalZ && location.xy == xy);
    std::puts("[PASS] Tilted Game icons use Overlay's world height and restore the radar altitude");
}

void checkLocationGuards(const lmap::LiveMapPool& pool, uint32_t style, TestLocation& location) {
    using Pin = lmap::LiveMapPin;
    float x = .25f, y = -5000.5f;
    const auto initial = Pin::bits(x, y);
    auto pin = Pin::pending(style, x, y, .78f, 42.f);
    auto* p = pool.slots;
    lmap::MapPinView view{true, 10, -10, 1};
    const auto rejectMove = [&] {
        const auto before = location.xy;
        CHECK(!pin.update(pool, 1, x, y, view));
        CHECK(location.xy == before && Pin::bits(x, y) == initial);
        CHECK(Pin::load(p + 0xD0) == initial && Pin::load(p + 0xE8) == Pin::bits(.78f, .78f));
    };
    location.table ^= 8;
    rejectMove();
    location.table = TestLocation::fixedTable;
    location.xy ^= 1;
    rejectMove();
    CHECK(!pin.slot);
    location.xy = initial;
    CHECK(pin.bind(pool, 1, style, x, y, x, y, .78f, 42.f));
    location.table ^= 8;
    rejectMove();
    location.table = TestLocation::fixedTable;
    location.xy ^= 1;
    rejectMove();
    location.xy = initial;
    TestLocation replacement;
    replacement.attach(p);
    rejectMove();
    CHECK(replacement.xy == initial);
    location.attach(p);
    CHECK(pin.update(pool, 1, x, y, view));
    CHECK(location.xy == Pin::bits(10.25f, -5010.5f));
    CHECK(pin.update(pool, 1, x, y, {true, 0, 0, .78f}));
    CHECK(location.xy == initial);
    std::puts("[PASS] Invalid, moved or replaced location objects block edits even when display XY still matches");
}

bool outsidePauseMap(uint8_t* slot) {
    using Pin = lmap::LiveMapPin;
    const auto xy = std::bit_cast<Pin::Pair>(Pin::load(slot + 0xD0));
    double u = 0, v = 0;
    lmap::Calibration{}.worldToTile01(xy.a, xy.b, u, v);
    return std::isfinite(u) && std::isfinite(v) && (u < 0 || u > 1 || v < 0 || v > 1);
}

void checkHiddenTarget(const lmap::LiveMapPool& pool, uint32_t style, const TestLocation& location) {
    using Pin = lmap::LiveMapPin;
    constexpr int handle = 1;
    const vh::Vector3 add{.25f, -5000.5f, 42};
    auto* p = pool.slots;
    auto pin = Pin::pending(style, add.x, add.y, .78f, 42.f);
    auto pos = add;
    lmap::MapPinView view{false, 0, 0, .78f};
    view.pauseMap = true;
    CHECK(pin.update(pool, handle, pos.x, pos.y, view));
    CHECK(Pin::load(p + 0xE8) == 0);
    location.refresh(p);
    CHECK(outsidePauseMap(p));
    lmap::BlipTracker single;
    single.track(111, 77, pos, handle, 0, style, pin);
    size_t skipped = 0;
    CHECK(single.present(pool, view, skipped) == 1 && single.gamePins().empty());
    // Both GET_BLIP_COORDS responses must remain valid during and after a hide.
    world[handle] = {script, add};
    CHECK(!single.validateSome(1) && single.handleCount() == 1);
    world[handle].pos = pos;
    CHECK(!single.validateSome(1) && single.handleCount() == 1);
    world[handle].pos = add;
    view.dx = 13;
    view.dy = -2;
    const auto moved = Pin::bits(add.x + 13, add.y - 2);
    CHECK(single.present(pool, view, skipped, {}, {111}) == 1);
    location.refresh(p);
    CHECK(Pin::load(p + 0xD0) == moved && single.gamePins().size() == 1);
    CHECK(single.present(pool, view, skipped, {111}, {111}) == 1 && outsidePauseMap(p));
    view.visible = true;
    view.useOverlayAlpha = true;
    CHECK(single.present(pool, view, skipped) == 1);
    CHECK(Pin::load(p + 0xD0) == moved && Pin::load(p + 0xE8) == 0);
    view.useOverlayAlpha = false;
    const std::unordered_set<uint64_t> none;
    CHECK(single.present(pool, view, skipped, {}, {}, nullptr, &none) == 1 && outsidePauseMap(p));
    CHECK(single.present(pool, view, skipped) == 1 && Pin::load(p + 0xD0) == moved);
    CHECK(Pin::load(p + 0xE8) == Pin::bits(.78f, .78f));
    view.visible = false;
    CHECK(single.present(pool, view, skipped) == 1 && outsidePauseMap(p));
    auto gameplay = view;
    gameplay.pauseMap = false;
    CHECK(gameplay != view);
    CHECK(single.present(pool, gameplay, skipped) == 1);
    location.refresh(p);
    CHECK(Pin::load(p + 0xD0) == moved && Pin::load(p + 0xE8) == 0);
    CHECK(single.present(pool, view, skipped) == 1 && outsidePauseMap(p));
    single.retireAll();
    CHECK(single.retryRemovals());
    CHECK(single.empty() && world.empty() && removes == 1);
    coordReads.clear();
    removes = checks = 0;
    std::puts("[PASS] Hidden native targets leave the pause map, nearest pins stay selectable and resume restores XY");
}

void refreshLocations(const lmap::LiveMapPool& pool, const std::vector<TestLocation>& locations) {
    for (unsigned i = 0; i < pool.count; ++i) {
        auto* p = pool.slots + i * lmap::LiveMapPool::stride;
        const auto xy = lmap::LiveMapPin::load(p + 0xD0);
        locations[i].refresh(p);
        CHECK(lmap::LiveMapPin::load(p + 0xD0) == xy);
    }
}

void checkHiddenSlots(const lmap::LiveMapPool& pool) {
    for (unsigned i = 0; i < pool.count; ++i) {
        auto* p = pool.slots + i * lmap::LiveMapPool::stride;
        CHECK(outsidePauseMap(p));
        CHECK(lmap::LiveMapPin::load(p + 0xE8) == 0);
    }
}

void checkCollectedPin(const lmap::LiveMapPool& pool, uint32_t style) {
    using Pin = lmap::LiveMapPin;
    using Art = lmap::PinArt;
    constexpr int handle = 1;
    constexpr uint32_t key = 0x4D535052;
    constexpr uint64_t marker = 111;
    auto* p = pool.slots;
    auto art = std::make_shared<Art>();
    art->baseKey = key;
    alignas(16) uint8_t records[Art::count][0x70]{};
    for (int i = 0; i < Art::count; ++i) {
        const uint32_t secondary = key + 64 + i;
        std::memcpy(records[i] + 0x5C, &secondary, 4);
        art->pictures[i] = {reinterpret_cast<uintptr_t>(records[i]), uint32_t(i + 1), secondary};
    }
    const auto picture = [&] { return static_cast<uintptr_t>(Pin::load(p + 0xE0)); };
    const auto image = [&] {
        uint32_t value = 0;
        std::memcpy(&value, p + 0x100, 4);
        return value;
    };
    std::memcpy(p + 0xE0, &art->pictures[0].record, 8);
    std::memcpy(p + 0x100, &key, 4);
    const auto normal = art->pictures[0].record;
    CHECK(Pin::validBase(normal, 1) && !Pin::validBase(normal + 1, 1) && !Pin::validBase(normal, 257));
    art->initial = 4;
    lmap::BlipTracker single;
    auto live = Pin::pending(style, .25, -5000.5, .78f, 42.f);
    live.art = art;
    single.track(marker, 22, {.25f, -5000.5f, 42}, handle, 0, style, live);
    lmap::MapPinView view{true, 0, 0, .78f, true, 0, 4};
    std::unordered_set<uint64_t> collected;
    size_t skipped = 0;
    const auto present = [&](int expected, bool visible = true) {
        CHECK(single.present(pool, view, skipped, collected) == 1 && skipped == 0);
        CHECK(single.handleCount() == 1 && single.liveCount() == 1);
        CHECK(picture() == art->pictures[expected].record);
        CHECK(image() == (expected ? key + 64u + uint32_t(expected) : key));
        CHECK(Pin::load(p + 0xE8) == (visible ? Pin::bits(.78f, .78f) : 0));
        const auto hits = single.gamePins();
        CHECK(visible ? hits.size() == 1 && hits[0].markerId == marker : hits.empty());
    };
    for (int fade : {0, 1, 2, 3, 0}) {
        view.fade = fade;
        present(fade * 2);
        collected.insert(marker);
        present(fade * 2 + 1);
        view.showCollected = false;
        present(0, false);
        view.showCollected = true;
        present(fade * 2 + 1);
        collected.clear();
        present(fade * 2);
    }
    CHECK(!checks && !removes && !ownerChecks);
    std::puts("[PASS] Mark, hide, show and undo retain one native handle and one visible hit target while paused");
    art->initial = 4;
    for (int i = 0; i < 6; ++i) art->alternatives[i] = art->pictures[i + 1];
    for (int pass = 0; pass < 12; ++pass) {
        for (int i : {4,5,3,0,1,2,4}) {
            view.atlas = i;
            present(i == 4 ? 0 : i+1);
            collected.insert(marker);
            if (i == 4) present(1);
            else present(0, false);  // no cached checked image for this sheet
            collected.clear();
        }
    }
    std::unordered_set<uint64_t> allowed;
    CHECK(single.present(pool, view, skipped, {}, {}, nullptr, &allowed) == 1);
    CHECK(single.gamePins().empty());
    allowed.insert(marker);
    CHECK(single.present(pool, view, skipped, {}, {}, nullptr, &allowed) == 1);
    CHECK(single.gamePins().size() == 1);
    CHECK(!checks && !removes && !ownerChecks);
    std::puts("[PASS] Native image and ID switch together while paused, filters and missing variants hide the pin");

    // Pausing, changing the theme, switching radar mode and resuming
    // must keep the same handle. Verify the selected picture, not just
    // whether something was visible. Exercise both ends of a fade.
    {
        const auto oldArt = *art;
        alignas(16) uint8_t themeRecords[6][8][0x70]{};
        for (int a = 0; a < 6; ++a) for (int i = 0; i < 8; ++i) {
            if (a == art->initial && i == 0) continue;
            auto& cell = art->pictureFor(a, i);
            cell = {reinterpret_cast<uintptr_t>(themeRecords[a][i]), uint32_t(257 + 8*a + i)};
            const auto secondary = cell.key = 0x51AC0000u + uint32_t(a * 31 + i);
            std::memcpy(themeRecords[a][i] + 0x5C, &secondary, 4);
        }
        lmap::MapPinView v{true, 0, 0, .78f, true, 0, 4, false};
        const auto xy = Pin::load(p + 0xD0);
        const auto verify = [&](int i) {
            const auto& cell = art->pictureFor(v.atlas, i);
            CHECK(single.gamePins().size() == 1 && single.handleCount() == 1);
            CHECK(picture() == cell.record);
            CHECK(image() == (v.atlas == art->initial && i == 0 ? key : cell.key));
            CHECK(Pin::load(p + 0xE8) == Pin::bits(.78f, .78f));
            CHECK(Pin::load(p + 0xD0) == xy);
        };
        for (int a : {4,0,1,2,3,5,4,3,2,1,0,4}) {
            v.atlas = a;
            v.visible = true;
            for (int step : {0,1,2,3,2,1,0}) {
                v.fade = step;
                CHECK(single.present(pool, v, skipped, {}) == 1 && !skipped);
                verify(step * 2);
                CHECK(single.present(pool, v, skipped, {marker}) == 1 && !skipped);
                verify(step * 2 + 1);
            }
            v.visible = false;
            v.dx = -1.17;
            v.dy = -6.16;
            CHECK(single.present(pool, v, skipped) == 1 && single.gamePins().empty());
            std::memcpy(p + 0xD0, &xy, 8);  // the game republishes the registered XY
            v.dx = v.dy = 0;
            CHECK(single.present(pool, v, skipped, {}, {marker}) == 1 && !skipped);
            verify(0);
            CHECK(single.present(pool, v, skipped, {marker}, {marker}) == 1 && single.gamePins().empty());
        }
        *art = oldArt;
        present(0);
        std::puts("[PASS] All six themes keep the exact native picture and anchor through fade, check, HUD hide and resume");
    }

    // The anchor stays fixed at every native fade step.
    view.dx = 1.17;
    view.dy = 6.16;
    const auto aligned = Pin::bits(float(.25 + view.dx), float(-5000.5 + view.dy));
    for (int step : {0, 1, 2, 3, 2, 1, 0}) {
        view.fade = step;
        present(2 * step);
        CHECK(Pin::load(p + 0xD0) == aligned);
    }
    view.dx = view.dy = 0;
    present(0);
    std::puts("[PASS] Uncollected fade in both directions retains one native pin, size and aligned XY");

    // A changed lookup key invalidates the slot even when its record matches.
    const uint32_t substituted = key + 1;
    std::memcpy(p + 0x100, &substituted, 4);
    CHECK(single.present(pool, {false, 0, 0, .78f}, skipped, collected) == 0 && skipped == 1);
    CHECK(picture() == normal && image() == substituted && Pin::load(p + 0xE8) == Pin::bits(.78f, .78f));
    std::memcpy(p + 0x100, &key, 4);
    const auto setRevision = [&](int index, uint32_t rev) {
        const uint32_t id = 0x4D535092u + rev - 1;
        std::memcpy(records[index] + 0x5C, &id, 4);
        art->pictures[index].revision = rev;
        art->pictures[index].key = id;
    };
    setRevision(6, 36);
    setRevision(7, 63);
    view.fade = 3;
    CHECK(single.present(pool, view, skipped) == 1 && image() == 0x4D5350B5u);
    CHECK(single.present(pool, view, skipped, {marker}) == 1 && image() == 0x4D5350D0u);
    view.fade = 0;
    present(0);
    setRevision(6, 7);
    setRevision(7, 8);
    std::puts("[PASS] Rest, check and undo switch the image ID and record together, rejecting a foreign ID");

    // Reject a substituted record, even another known valid one. Neither
    // reposition nor rescale the slot if its image changed behind our back.
    std::memcpy(p + 0xE0, &art->pictures[5].record, 8);
    const auto before = Pin::load(p + 0xD0);
    CHECK(single.present(pool, {false, 1, 1, .78f}, skipped, collected) == 0 && skipped == 1);
    CHECK(picture() == art->pictures[5].record && Pin::load(p + 0xD0) == before);
    CHECK(Pin::load(p + 0xE8) == Pin::bits(.78f, .78f));
    std::memcpy(p + 0xE0, &normal, 8);
    view.fade = 3;
    ++art->pictures[6].key;
    present(0, false);  // reject a mismatched record and lookup key
    --art->pictures[6].key;
    present(6);
    view.fade = 0;
    ++art->pictures[0].revision;
    CHECK(single.present(pool, view, skipped) == 0 && skipped == 1 && picture() == art->pictures[6].record);
    --art->pictures[0].revision;
    present(0);
    std::puts("[PASS] Live updates reject stale handles, mismatched revisions and substituted artwork");
}

void checkLockedBlipUnlock() {
    using Pin = lmap::LiveMapPin;
    using Pool = lmap::LiveMapPool;
    using State = lmap::BlipTracker::LiveHandleState;
    constexpr unsigned count = 2;
    std::vector<uint8_t> slots(count * Pool::stride);
    std::vector<TestLocation> locations(count);
    std::vector<uint32_t> flags(count, 0x01000001u);
    alignas(8) uint8_t header[0x38]{};
    const uint8_t* addr = header;
    Pool pool{&addr, header, slots.data(), flags.data(), count, 1u, TestLocation::fixedTable};
    std::memcpy(header, &pool.slots, 8);
    std::memcpy(header + 0x28, &pool.flags, 8);

    VariantApi api;
    ArtApi::instance = &api;
    lmap::ViseMapIcons bank;
    CHECK(bank.attachTo(ArtApi::attach, VariantApi::add));
    auto family = std::make_shared<lmap::IconFamily>();
    family->initial = 4;
    for (auto& cell : family->cells)
        cell = std::make_shared<lmap::IconPixels>(lmap::IconPixels{std::vector<uint8_t>(32 * 32 * 4, 255), 32, 32});
    lmap::IconCatalog catalog{{"eggs", family}, {"other", family}};
    CHECK(bank.startCatalog(catalog));
    const auto style = bank.worldStyle();
    const auto art = bank.categoryArt("eggs");
    CHECK(style && art);
    while (bank.pendingArtwork()) CHECK(bank.preparePicture());

    alignas(16) uint8_t original[0x70]{};
    const auto record = reinterpret_cast<uintptr_t>(original);
    const uint32_t revisionKey = 0x4D535092u;
    std::memcpy(original + 0x5C, &revisionKey, 4);

    lmap::BlipTracker tracker;
    tracker.setIcons(bank);
    const int h0 = (0 << 8) | 1;
    const int h1 = (1 << 8) | 1;
    const int stockHandle = (99 << 8) | 1;
    for (unsigned i = 0; i < count; ++i) {
        const int h = (int(i) << 8) | 1;
        auto* p = pool.slots + i * Pool::stride;
        const auto xy = Pin::bits(float(100 + i * 50), -200.f), scale = Pin::bits(1.f, 1.f);
        std::memcpy(p + 0x140, &h, 4);
        std::memcpy(p + 0x88, &style, 4);
        p[0x114] = 1;
        std::memcpy(p + 0xD0, &xy, 8);
        std::memcpy(p + 0xE8, &scale, 8);
        std::memcpy(p + 0xE0, &record, 8);
        std::memcpy(p + 0x100, &art->baseKey, 4);
        locations[i].attach(p);
        auto pin = Pin::pending(style, float(100 + i * 50), -200.f, 1.f, 42.f);
        pin.art = art;
        CHECK(bank.claimLabel(i + 1, "Marker " + std::to_string(i)));
        tracker.track(1000u + i, 2000u + i, {float(100 + i * 50), -200.f, 42.f}, h, 0, style, pin, i + 1,
                      "Marker " + std::to_string(i));
    }

    lmap::MapPinView view{true, 0, 0, 1.f, true, 0, 4, false, true};
    std::unordered_set<uint64_t> collected;
    std::unordered_set<uint64_t> filtered{1000u, 1001u};
    std::vector<lmap::PausePin> choices{
        {1000u, 100., -200., "eggs", "Ritual"},
        {1001u, 150., -200., "other", "Other"},
    };
    size_t skipped = 0;
    CHECK(tracker.present(pool, view, skipped, collected, {}, nullptr, &filtered, &choices) == count && !skipped);

    // 1. Stock game blip (unowned) never triggers an unlock.
    const State stockBefore = tracker.liveHandleState(stockHandle);
    CHECK(!stockBefore.owned && !lmap::BlipTracker::shouldUnlockBlip(stockBefore, stockBefore));

    // 2. Collecting a hovered marker while showCollected is true keeps the pin visible -> no unlock.
    State before = tracker.liveHandleState(h0);
    CHECK(before.owned && before.visible && before.marker == 1000u);
    collected.insert(1000u);
    CHECK(tracker.present(pool, view, skipped, collected, {}, nullptr, &filtered, &choices) == count && !skipped);
    State after = tracker.liveHandleState(h0);
    CHECK(after.owned && after.visible && after.marker == 1000u);
    CHECK(!lmap::BlipTracker::shouldUnlockBlip(before, after));

    // 3. Toggling an unrelated category while h0 stays visible -> no unlock.
    before = tracker.liveHandleState(h0);
    filtered = {1000u};
    choices = {{1000u, 100., -200., "eggs", "Ritual", true}};
    CHECK(tracker.present(pool, view, skipped, collected, {}, nullptr, &filtered, &choices) == count && !skipped);
    after = tracker.liveHandleState(h0);
    CHECK(after.owned && after.visible && after.marker == 1000u);
    CHECK(!lmap::BlipTracker::shouldUnlockBlip(before, after));

    // 4. Hiding collected markers (or pressing quick-collect with hideCollected on) parks h0 -> unlock.
    before = tracker.liveHandleState(h0);
    view.showCollected = false;
    filtered.clear();
    choices.clear();
    CHECK(tracker.present(pool, view, skipped, collected, {}, nullptr, &filtered, &choices) == count && !skipped);
    after = tracker.liveHandleState(h0);
    CHECK(after.owned && !after.visible);
    CHECK(lmap::BlipTracker::shouldUnlockBlip(before, after));

    // 5. Category disabled and slot immediately borrowed by another marker -> same handle, new marker -> unlock.
    view.showCollected = true;
    collected.clear();
    filtered = {1000u, 1001u};
    choices = {{1000u, 100., -200., "eggs", "Ritual"}, {1001u, 150., -200., "other", "Other"}};
    CHECK(tracker.present(pool, view, skipped, collected, {}, nullptr, &filtered, &choices) == count && !skipped);
    before = tracker.liveHandleState(h0);
    CHECK(before.owned && before.visible && before.marker == 1000u);
    filtered = {1001u, 3000u};
    choices = {{1001u, 150., -200., "other", "Other"}, {3000u, 900., 900., "other", "Borrowed"}};
    CHECK(tracker.present(pool, view, skipped, collected, {}, nullptr, &filtered, &choices) == count && !skipped);
    after = tracker.liveHandleState(h0);
    CHECK(after.owned && after.visible && after.marker == 3000u);
    CHECK(lmap::BlipTracker::shouldUnlockBlip(before, after));

    // 6. Disabling category without replacement parks h1 -> unlock.
    before = tracker.liveHandleState(h1);
    CHECK(before.owned && before.visible && before.marker == 1001u);
    filtered = {3000u};
    choices = {{3000u, 900., 900., "other", "Borrowed"}};
    CHECK(tracker.present(pool, view, skipped, collected, {}, nullptr, &filtered, &choices) == count && !skipped);
    after = tracker.liveHandleState(h1);
    CHECK(after.owned && !after.visible);
    CHECK(lmap::BlipTracker::shouldUnlockBlip(before, after));

    bank.releaseAll();
    ArtApi::instance = nullptr;
    std::puts("[PASS] Hiding, collecting-to-hide, or borrowing a locked live blip requests pause-map unlock while keeping visible and stock blips intact");
}
}

int main() {
#ifdef _WIN32
    checkMapImageLayouts();
#endif
    checkPinPixels();
    checkNativeArtQueue();
    checkRendererArtwork();
    checkViewPriority();
    checkFilterSwap();
    checkLockedBlipUnlock();
    vh::api().nativeInit = [](uint64_t id) { native = id; argCount = 0; };
    vh::api().nativePush64 = [](uint64_t v) { arg = v; ++argCount; };
    vh::api().nativeCall = call;
    {
        using Pin = lmap::LiveMapPin;
        using Pool = lmap::LiveMapPool;
        constexpr unsigned n = 1770, style = 0x4D53544C;
        std::vector<uint8_t> slots(n * Pool::stride);
        std::vector<TestLocation> locations(n);
        std::vector<uint32_t> flags(n, 0x01000001);
        alignas(8) uint8_t header[0x38]{};
        const uint8_t* addr = header;
        auto* slotsPtr = slots.data();
        auto* flagsPtr = flags.data();
        std::memcpy(header, &slotsPtr, 8);
        std::memcpy(header + 0x28, &flagsPtr, 8);
        Pool pool{&addr, header, slotsPtr, flagsPtr, n, 1, TestLocation::fixedTable};
        CHECK(!Pool::supported(nullptr, lmap::kKnownGameBuild));
        CHECK(!Pool::supported(header, 0) && !Pool::open(header, lmap::kKnownGameBuild).slots);
        lmap::BlipTracker tracker;
        std::vector<Target> targets;
        for (unsigned i = 0; i < n; ++i) {
            auto* p = slotsPtr + i * Pool::stride;
            const int h = (i << 8) | 1;
            const float x = i + .25f, y = -5000.5f;
            const auto xy = Pin::bits(x, y), scale = Pin::bits(.78f, .78f);
            std::memcpy(p + 0x140, &h, 4);
            std::memcpy(p + 0x88, &style, 4);
            p[0x114] = 1;
            std::memcpy(p + 0xD0, &xy, 8);
            std::memcpy(p + 0xE8, &scale, 8);
            locations[i].attach(p);
            Pin pin;
            CHECK(!pin.bind(pool, h, style + 1, x, y, x, y, .78f, 42.f));
            CHECK(!pin.bind(pool, h, style, x + 1, y, x, y, .78f, 42.f));
            CHECK(pin.bind(pool, h, style, x, y, x, y, .78f, 42.f));
            tracker.track(i, i + 99, {x, y, 42}, h, 0, style, pin);
            targets.push_back(target(i, i + 99));
        }
        const auto initial = slots;
        checkOffsetRefresh(pool, style, locations.front());
        checkMapHeight(pool, style, locations.front());
        checkLocationGuards(pool, style, locations.front());
        checkHiddenTarget(pool, style, locations.front());
        std::memcpy(slotsPtr, initial.data(), Pool::stride);
        locations.front().attach(slotsPtr);
        checkCollectedPin(pool, style);
        std::memcpy(slotsPtr, initial.data(), Pool::stride);
        CHECK(initial == slots);
        {
            Pin late = Pin::pending(style, .25, -5000.5, .78f, 42.f);
            float x = .25f, y = -5000.5f;
            slots[0x114] = 0;
            CHECK(!late.update(pool, 1, x, y, {false, 0, 0, .78f}) && !late.slot);
            slots[0x114] = 1;
            CHECK(late.update(pool, 1, x, y, {false, 0, 0, .78f}) && late.slot);
            CHECK(Pin::load(slotsPtr + 0xE8) == 0);
            CHECK(!late.update({}, 1, x, y, {true, 0, 0, .78f}));
            CHECK(late.update(pool, 1, x, y, {true, 0, 0, .78f}) && initial == slots);
            std::puts("[PASS] Late publication and temporary pool loss can recover while paused");
        }
        size_t skipped = 0;
        {
            std::unordered_set<uint64_t> nearby{0,1,2,3,4};
            const std::unordered_set<uint64_t> done{10,11,12};
            const auto select = [&](bool full, bool showDone, size_t expected) {
                CHECK(tracker.present(pool, {full, 0, 0, .78f, showDone, 0}, skipped, done, nearby) == n);
                CHECK(skipped == 0 && tracker.gamePins().size() == expected);
                CHECK(tracker.liveCount() == n && tracker.handleCount() == n);
            };
            select(false, false, 5);
            select(true, false, n - 3);
            select(true, true, n);
            select(false, true, 5);
            nearby.insert(10); // stale nearest membership never revives a collected pin
            select(false, false, 5);
            nearby.clear();
            select(false, false, 0);
            select(true, false, n - 3);
            select(true, true, n);
            CHECK(tracker.present(pool, {true, 0, 0, .78f}, skipped) == n && slots == initial);
            std::puts("[PASS] Independent nearest and full-map switches while paused, no duplicate handles");
        }
        for (int j = 0; j < 20; ++j) {
            lmap::MapPinView hidden{false, 0, 0, .78f};
            hidden.pauseMap = true;
            CHECK(tracker.present(pool, hidden, skipped) == n && skipped == 0);
            refreshLocations(pool, locations);
            checkHiddenSlots(pool);
            CHECK(tracker.present(pool, {true, 0, 0, .78f}, skipped) == n && initial == slots);
            refreshLocations(pool, locations);
            CHECK(tracker.handleCount() == n && tracker.liveCount() == n);
        }
        std::puts("[PASS] 1770 retained pins: 20 pause OFF/ON cycles restore every byte without a script tick");
        const double playerX = 217.313, playerY = -4982.84;
        const double dx = playerX - .25, dy = playerY + 5000.5;
        for (int j = 0; j < 20; ++j) {
            CHECK(tracker.present(pool, {true, 10, -10, .78f}, skipped) == n);
            CHECK(Pin::load(slotsPtr + 0xD0) == Pin::bits(10.25f, -5010.5f));
            CHECK(tracker.present(pool, {false, dx, dy, .78f}, skipped) == n);
            CHECK(Pin::load(slotsPtr + 0xE8) == 0);
            CHECK(tracker.present(pool, {true, dx, dy, .78f * 1.5f}, skipped) == n);
            refreshLocations(pool, locations);
            CHECK(Pin::load(slotsPtr + 0xD0) == Pin::bits(float(playerX), float(playerY)));
            CHECK(Pin::load(slotsPtr + 0xE8) == Pin::bits(.78f * 1.5f, .78f * 1.5f));
            const auto pins = tracker.gamePins();
            CHECK(pins.size() == n && pins[0].x == float(playerX) && pins[0].y == float(playerY));
            tracker.refresh(targets, 0);
            CHECK(tracker.liveCount() == n && tracker.present(pool, {true, 0, 0, .78f}, skipped) == n);
            refreshLocations(pool, locations);
            CHECK(initial == slots);
        }
        std::puts("[PASS] Manual offsets, align to player while hidden, scale and reset stay in sync with hit targets");
        auto rejectEdit = [&] {
            const auto before = slots;
            CHECK(tracker.present(pool, {false, 10, 0, .78f}, skipped) == n - 1 && skipped == 1);
            CHECK(!std::memcmp(before.data(), slotsPtr, Pool::stride));
            CHECK(tracker.present(pool, {true, 0, 0, .78f}, skipped) == n - 1 && slots == before);
        };
        for (const int off : {0x88, 0xB0, 0xD0, 0xE0, 0xE8, 0x114, 0x140, 0x14A}) {
            slots[off] ^= 1;
            rejectEdit();
            slots[off] ^= 1;
        }
        for (uint32_t flag : {0x81000001u, 0x01000000u, 0x02000001u}) {
            flags[0] = flag;
            rejectEdit();
        }
        flags[0] = 0x01000001u;
        addr = nullptr;
        CHECK(tracker.present(pool, {false, 0, 0, 1}, skipped) == 0 && skipped == n);
        CHECK(slots == initial && !checks && !removes && !ownerChecks);
        std::puts("[PASS] Changed ownership, coordinates, sprite, size, slot flags or pool block live edits");

        // GET_BLIP_COORDS may keep returning ADD's XY across mode changes.
        // Exercise the real validation cursor, including non-owner scripts.
        addr = header;
        const auto id = [](unsigned i) { return int((i << 8) | 1); };
        for (unsigned i = 0; i < n; ++i)
            world[id(i)] = {1, {i + .25f, -5000.5f, 42}};
        const auto sweep = [&] {
            tracker.refresh(targets, 24);
            for (unsigned i = 0; i < n; i += 24) CHECK(!tracker.validateSome(24));
            CHECK(tracker.liveCount() == n && tracker.handleCount() == n);
            CHECK(tracker.occupied(0) && tracker.occupied(n-1) && !removes);
        };
        script = 2;
        CHECK(tracker.present(pool, {false, -1.17, -6.16, .78f}, skipped, {}, {0, 1}) == n);
        sweep();
        CHECK(coordReads.size() == n && tracker.gamePins().size() == 2);
        CHECK(tracker.present(pool, {true, 0, 0, .78f}, skipped) == n && slots == initial);
        sweep();
        CHECK(tracker.present(pool, {true, -1.17, -6.16, .78f}, skipped) == n);
        const auto shown = tracker.gamePins();
        CHECK(shown.size() == n && shown[0].x == float(.25 - 1.17) && shown[0].y == float(-5000.5 - 6.16));

        // Model the game restoring the actual +D0 bytes on resume, not just
        // returning ADD's coordinates from the native call.
        const auto restoreAddXY = [&](unsigned i) {
            const auto offset = i * Pool::stride + 0xD0;
            std::memcpy(slotsPtr + offset, initial.data() + offset, 8);
        };
        const auto mixXY = [&](unsigned i) {
            std::memcpy(slotsPtr + i * Pool::stride + 0xD4, &shown[i].y, 4);
        };
        for (unsigned i = 0; i < n; ++i) restoreAddXY(i);
        sweep();
        const std::unordered_set<uint64_t> five{0,1,2,3,4}, ten{0,1,2,3,4,5,6,7,8,9};
        const lmap::MapPinView gameRadar{false, -1.17, -6.16, .78f * 1.5f};
        slots[0xD0] ^= 1;                   // one bit away from ADD
        mixXY(1);                          // ADD X and display Y
        slots[2 * Pool::stride + 0xE8] ^= 1; // exact ADD XY, foreign scale
        const auto altered = slots;
        CHECK(tracker.present(pool, gameRadar, skipped, {}, five) == n - 3 && skipped == 3);
        CHECK(!std::memcmp(slotsPtr, altered.data(), 3 * Pool::stride));
        restoreAddXY(0);
        restoreAddXY(1);
        slots[2 * Pool::stride + 0xE8] ^= 1;
        CHECK(tracker.present(pool, gameRadar, skipped, {}, five) == n && !skipped);
        CHECK(tracker.gamePins().size() == 5);
        for (unsigned i = 0; i < n; ++i) {
            auto* p = slotsPtr + i * Pool::stride;
            CHECK(Pin::load(p + 0xD0) == Pin::bits(shown[i].x, shown[i].y));
            CHECK(Pin::load(p + 0xE8) == (i < 5 ? Pin::bits(.78f * 1.5f, .78f * 1.5f) : 0));
            restoreAddXY(i);
        }
        sweep();
        CHECK(tracker.present(pool, {false, 0, 0, .78f}, skipped, {}, ten) == n && !skipped);
        CHECK(tracker.gamePins().size() == 10);
        for (unsigned i = 0; i < n; ++i)
            CHECK(Pin::load(slotsPtr + i * Pool::stride + 0xE8) == (i < 10 ? Pin::bits(.78f, .78f) : 0));
        CHECK(tracker.present(pool, {true, -1.17, -6.16, .78f}, skipped) == n && !skipped);
        std::puts("[PASS] Republished ADD XY recover across 5 and 10 radar pins, rejecting mixed XY, one bit and scale changes");

        for (unsigned i = 1; i < n; i += 2)
            world[id(i)].pos = {shown[i].x, shown[i].y, 42};
        sweep();
        std::puts("[PASS] Native ADD and display XY survive full validation sweeps, refresh and map re-entry");

        restoreAddXY(4); // exact ADD in the slot must allow native cleanup
        restoreAddXY(5);
        slots[5 * Pool::stride + 0xD0] ^= 1;
        restoreAddXY(6);
        mixXY(6);
        tracker.retireAll();
        addr = nullptr;
        CHECK(!tracker.retryRemovals() && !removes && tracker.handleCount() == n);
        addr = header;
        CHECK(!tracker.retryRemovals() && removes == n - 2 && tracker.handleCount() == n);
        restoreAddXY(5);
        restoreAddXY(6);
        script = 1;
        flags[0] = 0x02000001u;            // new generation at identical ADD XY
        slots[Pool::stride + 0x88] ^= 1;    // foreign style at identical display XY
        world[id(2)].pos.y = shown[2].y;   // never mix an ADD axis and a display axis
        world[id(3)].pos.x += 3.f;         // neither location
        CHECK(tracker.retryRemovals() && tracker.empty() && removes == 2*n - 6);
        CHECK(world.size() == 4);
        for (unsigned i = 0; i < 4; ++i) CHECK(world.contains(id(i)));
        world.clear();
        coordReads.clear();
        checks = removes = ownerChecks = 0;
        std::puts("[PASS] Calibrated cleanup retries the owner and leaves recycled or unrelated handles alone");
    }
    {
        using Pool = lmap::WorldBlipPool;
        std::vector<uint32_t> flags(3300, 0x80000000u);
        std::fill_n(flags.begin(), 737, 0x01000001u);
        auto pool = Pool::countFlags(flags.data(), 3300, 1);
        CHECK(pool.capacity == 3300 && pool.used == 737 && pool.reserve() == 660);
        auto retained = pool;
        retained.includeCompleted = true;
        CHECK(retained.reserve() == 550 && retained.allowance(0) == 2013);
        CHECK(retained.fit(std::vector<Target>(1994), 0, false) == 1994);
        retained.used += 1994;
        CHECK(retained.allowance(1994) == 2013 && retained.allowance(0) == 19);
        std::puts("[PASS] Retained collection pins fit the sample selection while reserving 550 mission slots");
        using PinPool = lmap::SharedBridge::PinPool;
        lmap::SharedBridge demand;
        CHECK(demand.worldAllowance.load() == 0);
        const auto radar = demand.liveBudget(PinPool::Radar, pool, 0);
        CHECK(radar.reserve() == 660 && radar.allowance(0) == 1903 && demand.worldAllowance.load() == 2013);
        const auto full = demand.liveBudget(PinPool::World, retained, 1994);
        CHECK(full.reserve() == 550 && demand.worldAllowance.load() == 2013);
        for (size_t wanted : {0u, 5u, 261u, 1994u, 2013u, 5007u, 9659u})
            CHECK(full.fit(std::vector<Target>(wanted), 1994, false) == std::min<size_t>(wanted, 2013));
        CHECK(demand.liveBudget(PinPool::Radar, {3300, 745}, 5).allowance(5) == 1900);
        CHECK(demand.worldAllowance.load() == 2010);
        CHECK(demand.liveBudget(PinPool::World, {}, 0).allowance(0) == Pool::fallback);
        CHECK(demand.worldAllowance.load() == 2010);
        demand.liveBudget(PinPool::World, {3300, 2750}, 0);
        CHECK(demand.worldAllowance.load() == 0);
        std::puts("[PASS] Sparse Game lists fit exact demand, Radar keeps its reserve and publishes the latest World limit");
        std::vector<Target> pins(1776);
        CHECK(pool.fit(pins, 0, true) == 1776);
        pool.used += pins.size();
        CHECK(pool.fit(pins, 1776, true) == 1776 && pool.allowance(0) == 127);
        pool.used += 180;
        CHECK(pool.fit(pins, 1776, false) == 1723 && pool.allowance(0) == 0);
        for (auto& pin : pins) pin.radius = 50;
        CHECK(pool.fit(pins, 1776, true) == 861);
        CHECK(!Pool::read(nullptr, 0).valid() && !Pool::countFlags(nullptr, 121, 1).valid());
        CHECK(Pool{}.fit(pins, 0, false) == 40 && Pool{}.fit(pins, 0, true) == 20);
        std::puts("[PASS] World pins reserve mission slots, account for areas and stop on invalid capacity");
    }
    constexpr vh::Vector3 a{-6453.7f, 2825.0f, 75.0f};
    constexpr vh::Vector3 b{-6404.0f, 2775.3f, 75.0f};
    lmap::BlipTracker map;
    const auto first = target(1, 11), second = target(2, 22);
    world[17] = {1, a};
    world[-33] = {2, b};
    map.track(1, 11, a, 17);
    map.track(2, 22, b, -33);
    lmap::SharedBridge bridge;
    std::vector<lmap::SharedBridge::GamePin> pins;
    bridge.setGamePins(map.gamePins());
    CHECK(bridge.takeGamePins(pins) && pins.size() == 2 && pins[0].markerId == 1 && pins[1].x == b.x);
    CHECK(!bridge.takeGamePins(pins));
    for (int i = 0; i < 1000; ++i) {
        script = 1 + i % 3;
        map.refresh({first, second});
        map.retryRemovals();
        CHECK(map.occupied(1) && map.occupied(2));
    }
    CHECK(!removes && !ownerChecks && world.size() == 2 && map.liveCount() == 2);
    {
        // Without VISE, a blip with no sprite is a dot: said to the overlay, which keeps its icon (#42)
        lmap::BlipTracker plain;
        plain.track(1, 11, a, 17, 0, 0, {}, 0, {}, false, true);
        plain.track(2, 22, b, -33);
        const auto shown = plain.gamePins();
        CHECK(shown.size() == 2 && shown[0].dot && !shown[1].dot);
    }
    std::puts("[PASS] 1000 refreshes under alternating scripts keep both pins without duplicates");

    script = 2;
    map.refresh({second});  // collected the first
    map.retryRemovals();
    CHECK(map.occupied(1) && map.liveCount() == 1 && world.size() == 2 && removes == 1);
    bridge.setGamePins(map.gamePins());
    CHECK(!bridge.takeGamePins(pins) && pins.size() == 2);
    script = 1;
    CHECK(map.retryRemovals()); // no additional publication
    bridge.setGamePins(map.gamePins());
    CHECK(bridge.takeGamePins(pins) && pins.size() == 1 && pins.front().markerId == 2);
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
    bridge.setGamePins(map.gamePins());
    CHECK(bridge.takeGamePins(pins) && pins.empty());
    std::puts("[PASS] Pause map tracks actual pins until removal, without hiding requested replacements");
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
    CHECK(map.gamePins().empty());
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

    {
        // A live world list can be queued when pause stops the script. The
        // next valid tick must receive the empty list without any spare fill.
        lmap::SharedBridge commands;
        uint64_t seen = 0;
        using PinPool = lmap::SharedBridge::PinPool;
        auto list = PinPool::Legacy;
        std::vector<Target> pending;
        constexpr int count = 2020;
        for (int i = 1; i <= count; ++i) {
            const vh::Vector3 point{float(i), a.y, a.z};
            pending.push_back(target(i, 2*i));
            world[i] = {1, point};
            map.track(i, 2*i, point, i);
        }
        commands.setMinimapTargets(std::move(pending), PinPool::World);
        commands.setMinimapTargets({}, PinPool::World);
        CHECK(commands.takeMinimapTargets(seen, pending, &list) && list == PinPool::World && pending.empty());
        map.refresh(pending);
        CHECK(map.liveCount() == 0 && map.handleCount() == count);
        reject = true;
        map.retryRemovals(lmap::WorldBlipPool::batch);
        CHECK(map.handleCount() == count);
        reject = false;
        for (int i = 0; i < count; i += lmap::WorldBlipPool::batch)
            map.retryRemovals(lmap::WorldBlipPool::batch);
        CHECK(map.handleCount() == 0 && map.empty() && world.empty());
        CHECK(!commands.takeMinimapTargets(seen, pending, &list));
        commands.setMinimapTargets({target(1, 2)}, PinPool::World);
        CHECK(commands.takeMinimapTargets(seen, pending, &list) && list == PinPool::World && pending.size() == 1);
        seen = ~0ull;  // A new consumer can request the last publication again.
        pending.clear();
        CHECK(commands.takeMinimapTargets(seen, pending, &list) && list == PinPool::World && pending.size() == 1);
        CHECK(pending.front().markerId == 1);
        std::puts("[PASS] Empty selection replaces queued targets, drains all 2020 handles and accepts fresh targets on restore");
        // Simulate the script getting a full pool, then only the nearest five.
        // Retiring in batches must leave those five handles alone.
        std::vector<Target> full;
        for (int i = 1; i <= count; ++i) {
            const vh::Vector3 point{float(i), a.y, a.z};
            full.push_back(target(i, 2*i));
            world[i] = {1, point};
            map.track(i, 2*i, point, i);
        }
        commands.setMinimapTargets(std::vector<Target>(full.begin(), full.begin()+5), PinPool::Radar);
        CHECK(commands.takeMinimapTargets(seen, pending, &list) && list == PinPool::Radar);
        map.refresh(pending, 0);
        CHECK(map.liveCount() == 5 && map.handleCount() == count);
        for (int i = 0; i < count; i += lmap::WorldBlipPool::batch)
            map.retryRemovals(lmap::WorldBlipPool::batch);
        CHECK(map.handleCount() == 5 && world.size() == 5);
        for (int i = 1; i <= 5; ++i) CHECK(map.occupied(i) && world.contains(i));
        for (const auto emptyMode : {PinPool::World, PinPool::Radar}) {
            commands.setMinimapTargets(std::vector<Target>(full), PinPool::World);
            CHECK(commands.takeMinimapTargets(seen, pending, &list) && list == PinPool::World);
            map.refresh(pending, 0);
            for (const auto& t : pending) {
                if (map.occupied(t.markerId)) continue;
                const auto i = static_cast<int>(t.markerId);
                const vh::Vector3 point{float(i), a.y, a.z};
                world[i] = {1, point};
                map.track(i, t.id, point, i);
            }
            CHECK(map.liveCount() == count && map.handleCount() == count);
            commands.setMinimapTargets({}, emptyMode);
            CHECK(commands.takeMinimapTargets(seen, pending, &list) && pending.empty() && list == emptyMode);
            const auto budget = commands.liveBudget(list, {3300, 730 + count}, map.handleCount());
            pending.resize(budget.fit(pending, map.handleCount(), false));
            map.refresh(pending, 0);
            CHECK(map.liveCount() == 0 && map.handleCount() == count && commands.worldAllowance.load() == count);
            for (int i = 0; i < count; i += lmap::WorldBlipPool::batch)
                map.retryRemovals(lmap::WorldBlipPool::batch);
            CHECK(map.empty() && world.empty());
        }
        std::puts("[PASS] Game and Radar changes retain five nearby pins. Empty filters and minimap Off each drain 2020 handles");
    }
    constexpr int n = 2000;
    std::vector<Target> targets;
    for (int i = 1; i <= n; ++i) {
        const vh::Vector3 point{float(i), a.y, a.z};
        targets.push_back(target(i, 2 * i));
        world[i] = {1, point};
        map.track(i, 2 * i, point, i);
    }
    coordReads.clear();
    checks = 0;
    map.refresh(targets, 0);
    CHECK(!map.validateSome(0) && checks == 0 && map.liveCount() == n && map.handleCount() == n);
    for (int i = 0; i < n / 25; ++i) {
        if (i % 7 == 0) map.refresh(targets, 25);
        else CHECK(!map.validateSome(25));
        CHECK(checks == 25 * (i + 1));
    }
    for (int i = 1; i <= n; ++i) CHECK(coordReads[i] == 1 && map.occupied(i));
    // Drop a save's pin. A single oversized pass still counts as only one miss.
    world.erase(1);
    CHECK(!map.validateSome(n * 2) && map.handleCount() == n && coordReads[1] == 2);
    CHECK(map.validateSome(1) && map.handleCount() == n - 1 && map.liveCount() == n - 1);
    map.retryRemovals(1);
    CHECK(!map.occupied(1) && map.occupied(2));
    std::puts("[PASS] 2000 pins checked incrementally without restarting the sweep on new lists");

    // The cursor is on #2 and that owner will refuse. #3 must still get a turn.
    world[2].owner = 2;
    targets.erase(targets.begin(), targets.begin() + 3);
    const int beforeRetire = checks;
    map.refresh(targets, 0);
    CHECK(!map.retryRemovals(0) && checks == beforeRetire && map.liveCount() == n - 3);
    CHECK(!map.retryRemovals(1) && map.occupied(2) && checks == beforeRetire + 1);
    CHECK(map.retryRemovals(1) && !map.occupied(3) && checks == beforeRetire + 2);
    script = 2;
    CHECK(map.retryRemovals(1) && !map.occupied(2) && map.handleCount() == n - 3);
    CHECK(!map.validateSome(1) && coordReads[4] == 3);
    script = 1;
    map.retireAll();
    CHECK(!map.validateSome(100) && map.liveCount() == 0);
    while (!map.empty()) {
        const auto count = map.handleCount();
        const int start = checks;
        CHECK(map.retryRemovals(19) && checks - start <= 19 && map.handleCount() < count);
    }
    CHECK(world.empty() && map.handleCount() == 0);
    std::puts("[PASS] Removals have a per-handle budget and skip blocked owners without losing the sweep");

    world[55] = {2, a};
    world[56] = {1, a};
    map.track(10, 11, a, 55, 56);
    map.refresh({target(10, 12)}, 0);
    CHECK(!map.retryRemovals(1) && map.handleCount() == 2);
    CHECK(!map.retryRemovals(1) && map.handleCount() == 1 && !world.contains(56) && map.occupied(10));
    world[55] = {1, b};
    map.track(10, 12, b, 55);
    CHECK(!map.retryRemovals(1) && map.occupied(10) && map.liveCount() == 1 && map.handleCount() == 1);
    CHECK(world.contains(55) && map.gamePins().size() == 1);
    map.retireAll();
    CHECK(map.retryRemovals(1) && world.empty() && map.empty() && !map.occupied(10));
    std::puts("[PASS] Area and pin share the budget and recycled handles preserve the new reservation");

    // Same-tick in-place coordinate update via moveCoords (MAP::SET_BLIP_COORDS)
    world[60] = {2, a};
    map.track(20, 21, a, 60, 0, 0x4D535400u, lmap::LiveMapPin{});
    script = 1;
    Target snapped = target(20, 99);
    snapped.wx = -6450.25;
    snapped.wy = 2828.75;
    int movedCount = 0;
    const int removesBeforeMove = removes;
    map.refresh({snapped}, 0, [&](int pinId, const Target& t, uint32_t ownStyle) {
        CHECK(pinId == 60 && ownStyle == 0x4D535400u);
        world[pinId].pos = {static_cast<float>(t.wx), static_cast<float>(t.wy), 0.0f, 0.0f};
        ++movedCount;
        return true;
    });
    map.retryRemovals();
    CHECK(movedCount == 1 && removes == removesBeforeMove && map.liveCount() == 1 && map.occupied(20));
    script = 3;
    map.refresh({snapped}, 0);
    map.retryRemovals();
    CHECK(map.liveCount() == 1 && std::abs(world[60].pos.x - (-6450.25f)) < 1e-3f);
    {
        static int renamed = 0;
        const auto rename = [](int id, const std::string& name) {
            CHECK(id == 60 && name == "Puente");
            ++renamed;
        };
        const auto noMove = [](int, const Target&, uint32_t) { return false; };
        snapped.name = "Puente";
        failCoords = true;
        map.refresh({snapped}, 0, noMove, rename);
        CHECK(!renamed);
        failCoords = false;
        map.refresh({snapped}, 0, noMove, rename);
        map.refresh({snapped}, 0, noMove, rename);
        CHECK(renamed == 1 && map.liveCount() == 1 && removes == removesBeforeMove);
        std::puts("[PASS] Keyless label refresh checks ownership and writes once on the script thread");
    }
    script = 2;
    map.retireAll();
    map.retryRemovals();
    CHECK(map.empty() && world.empty());
    std::puts("[PASS] Same-tick coordinate refresh moves active blip in place without deferred cross-script removal");
}
