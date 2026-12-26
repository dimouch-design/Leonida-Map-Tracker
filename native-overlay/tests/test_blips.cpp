// Offline regression tests. Route the production tracker through a fake ViceHook
// with owner-only existence/removal and game-wide coordinate lookup.
#include "../src/blip_tracker.h"
#include "../src/coords.h"
#include "../src/pin_art.h"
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
    uint32_t revision = 0;
    int sprites = 0, styles = 0;
    static int VISE_CALL attach(void* out, uint32_t size) {
        vise_gameui_api_v1 api{};
        if (size != sizeof(api)) return 0;
        api.size = size;
        api.ctx = instance;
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
    constexpr int cells = 29, variants = cells * (Family::sheets * Art::count - 1);
    static_assert(variants == 1363);
    VariantApi api;
    ArtApi::instance = &api;
    lmap::ViseMapIcons bank;
    CHECK(bank.attachTo(ArtApi::attach, VariantApi::add) && bank.nativeVariants());
    const auto unused = [](uint32_t) { return false; };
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
        const auto& base = family->cells[family->initial];
        CHECK(bank.styleForLive(cellName(i), *base, 1.f, unused));
        families.push_back(family);
        registered.push_back(bank.artwork(cellName(i), base, family));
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
                char slot[32];
                std::snprintf(slot, sizeof(slot), "leonida_icon_%02d", i);
                const auto art = bank.artwork(name, family->cells[family->initial], family);
                CHECK(art == registered[i] && art->baseKey == api.names.at(slot));
                for (int index = 0; index < Art::count; ++index) {
                    const auto& pic = art->pictureFor(sheet, index);
                    if (sheet == family->initial && !index) {
                        CHECK(!pic.record && pic.revision == uint32_t(i + 1));
                        continue;
                    }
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
            CHECK(bank.namesUsed() == cells && api.names.size() == cells && api.revision == cells);
            CHECK(api.sprites == cells && api.styles == cells);
        }
        CHECK(ordinal == variants);
    }
    bank.releaseAll();
    CHECK(!api.sprites && !api.styles);
    std::puts("[PASS] 29 native cells, six sheets and 1363 pixel-verified variants reuse 29 names with no blip probes");

    VariantApi almostFull;
    almostFull.first = 2048 - 3;
    ArtApi::instance = &almostFull;
    lmap::ViseMapIcons bounded;
    CHECK(bounded.attachTo(ArtApi::attach, VariantApi::add));
    const auto& family = families.front();
    const auto& base = family->cells[family->initial];
    CHECK(bounded.styleForLive(cellName(0), *base, 1.f, unused));
    CHECK(bounded.artwork(cellName(0), base, family));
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
    }

    void refresh(uint8_t* slot) const {
        std::memcpy(slot + 0xD0, &xy, sizeof(xy));
        CHECK(table == fixedTable && tag == 0x168 && z == 42.f && w == 0.f);
    }
};

void checkOffsetRefresh(const lmap::LiveMapPool& pool, uint32_t style, TestLocation& location) {
    using Pin = lmap::LiveMapPin;
    constexpr float x = .25f, y = -5000.5f;
    lmap::BlipTracker single;
    single.track(111, 77, {x, y, 42}, 1, 0, style, Pin::pending(style, x, y, .78f));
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

void checkLocationGuards(const lmap::LiveMapPool& pool, uint32_t style, TestLocation& location) {
    using Pin = lmap::LiveMapPin;
    float x = .25f, y = -5000.5f;
    const auto initial = Pin::bits(x, y);
    auto pin = Pin::pending(style, x, y, .78f);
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
    CHECK(pin.bind(pool, 1, style, x, y, x, y, .78f));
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
    auto pin = Pin::pending(style, add.x, add.y, .78f);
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
    auto live = Pin::pending(style, .25, -5000.5, .78f);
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
}

int main() {
    checkPinPixels();
    checkNativeArtQueue();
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
            CHECK(!pin.bind(pool, h, style + 1, x, y, x, y, .78f));
            CHECK(!pin.bind(pool, h, style, x + 1, y, x, y, .78f));
            CHECK(pin.bind(pool, h, style, x, y, x, y, .78f));
            tracker.track(i, i + 99, {x, y, 42}, h, 0, style, pin);
            targets.push_back(target(i, i + 99));
        }
        const auto initial = slots;
        checkOffsetRefresh(pool, style, locations.front());
        checkLocationGuards(pool, style, locations.front());
        checkHiddenTarget(pool, style, locations.front());
        std::memcpy(slotsPtr, initial.data(), Pool::stride);
        locations.front().attach(slotsPtr);
        checkCollectedPin(pool, style);
        std::memcpy(slotsPtr, initial.data(), Pool::stride);
        CHECK(initial == slots);
        {
            Pin late = Pin::pending(style, .25, -5000.5, .78f);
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
                lmap::BlipTracker::DisplayCounts counts;
                CHECK(tracker.present(pool, {full, 0, 0, .78f, showDone, 0}, skipped, done, nearby, &counts) == n);
                CHECK(skipped == 0 && counts.visible == expected && tracker.gamePins().size() == expected);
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
}
