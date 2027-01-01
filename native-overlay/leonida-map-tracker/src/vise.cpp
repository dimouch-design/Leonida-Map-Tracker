// VISE as the mod sees it: GetModuleHandleW(L"vise_core.dll") and GetProcAddress on it, once the VISE of PengVIn's
// mod catalogue has said over PengVIn's events where its table is (../../src/vise_link.h). VISE stays optional:
// mod.toml does not require it, and without it no message comes.
#include <dlfcn.h>
#include <windows.h>

#include <atomic>
#include <cstring>
#include <string>
#include <string_view>

#include "pengvin.h"
#include "../../src/vise_link.h"

namespace {

lmap::ViseLink g_link;
// Its address is the module handle, as ViceHook's
char g_viseTag;
std::atomic<uint64_t> g_subscription{0};
std::atomic<bool> g_asked{false};

int VISE_CALL getGameUiApi(void* out, uint32_t size) { return g_link.copyTable(out, size); }

vise_status_t VISE_CALL worldMapVariant(const vise_gameui_map_sprite_v1* sprite, uint32_t* outKey, const void** outRecord) {
    return g_link.callVariant(sprite, outKey, outRecord);
}

// Resolve libvise.so from a verified pointer in VISE's table and look up the variant export via
// RTLD_NOLOAD so it stays reachable even when PengVIn loads libvise.so with RTLD_LOCAL.
lmap::ViseLink::VariantFn resolveVariantSymbol(const vise_gameui_api_v1* api) {
    if (!api || !api->map_style_add) return nullptr;
    Dl_info info{};
    if (!dladdr(reinterpret_cast<const void*>(api->map_style_add), &info) || !info.dli_fname || !info.dli_fname[0]) {
        return nullptr;
    }
    void* handle = dlopen(info.dli_fname, RTLD_NOLOAD | RTLD_LAZY);
    if (!handle) return nullptr;
    auto fn = reinterpret_cast<lmap::ViseLink::VariantFn>(dlsym(handle, "vise_world_map_variant_v1"));
    dlclose(handle);
    return fn;
}

// No exception may leave it (PengVIn's SDK)
void onReady(uintptr_t, pengvin_utf8_t, pengvin_utf8_t payload) {
    try {
        if (!payload.data || g_link.open()) return;
        const bool opened = g_link.onReadyWith(
            std::string_view(reinterpret_cast<const char*>(payload.data), payload.len),
            resolveVariantSymbol);
        if (opened) {
            std::string msg = "[LeonidaMap] VISE answered: its map calls can be used";
            if (g_link.hasVariant()) msg += g_link.hasText() ? " (with world map variants and labels)" : " (with world map variants)";
            lmap_pv::log(PENGVIN_LOG_INFO, msg);
        } else {
            lmap_pv::log(PENGVIN_LOG_WARN,
                         "[LeonidaMap] VISE answered without the map calls: the blips keep the game's icons");
        }
    } catch (...) {
    }
}

}  // namespace

namespace lmap_pv {

void viseSubscribe() {
    const auto* h = host();
    if (!h || !h->events.subscribe || g_subscription.load()) return;
    g_subscription.store(h->events.subscribe(h->events.ctx, utf8(lmap::kViseReadyTopic), onReady, 0));
}

void viseAsk() {
    const auto* h = host();
    if (!h || !h->events.emit || !g_subscription.load() || g_asked.exchange(true)) return;
    if (!g_link.open()) h->events.emit(h->events.ctx, utf8(lmap::kViseQueryTopic), utf8("{}"), PENGVIN_EVENT_EXCLUDE_SELF);
}

void viseClose() {
    g_link.close();
    const auto* h = host();
    const uint64_t subscription = g_subscription.exchange(0);
    if (subscription && h && h->events.unsubscribe) h->events.unsubscribe(h->events.ctx, subscription);
}

HMODULE viseModule() { return g_link.open() ? reinterpret_cast<HMODULE>(&g_viseTag) : nullptr; }

bool isViseModule(HMODULE module) { return module == reinterpret_cast<HMODULE>(&g_viseTag); }

FARPROC viseProc(const char* name) {
    if (std::strcmp(name, "vise_core_get_gameui_api") == 0) return reinterpret_cast<FARPROC>(&getGameUiApi);
    if (std::strcmp(name, "vise_world_map_variant_v1") == 0 && g_link.hasVariant()) {
        return reinterpret_cast<FARPROC>(&worldMapVariant);
    }
    return nullptr;
}

}  // namespace lmap_pv
