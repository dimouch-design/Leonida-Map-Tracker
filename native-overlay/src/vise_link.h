#pragma once
// VISE's table of calls on the game's UI (vise/game_ui.hpp) where it comes by message instead of from vise_core.dll:
// the VISE of PengVIn's mod catalogue (libvise.so) tells the other mods where its table is, as "vise.gameui.ready"
// with {"api":"0x...","ticks":"0x..."}, when it starts and each time "vise.gameui.query" is sent.
//
// The mod does not get that table but one of its own with the four map calls it uses (vise_icons.h), each going
// through a gate: once closed, at the mod's shutdown, VISE is no longer called (it may have stopped before the mod).
#include <algorithm>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <string>
#include <string_view>

#include "vise/game_ui.hpp"

namespace lmap {

inline constexpr char kViseQueryTopic[] = "vise.gameui.query";
inline constexpr char kViseReadyTopic[] = "vise.gameui.ready";

// The address under "api" in VISE's message; 0 when there is none that can be a table.
inline uintptr_t viseTableAddress(std::string_view payload) {
    constexpr std::string_view kKey = "\"api\"";
    size_t at = payload.find(kKey);
    if (at == std::string_view::npos) return 0;
    at += kKey.size();
    const auto skip = [&](char c) {
        while (at < payload.size() && payload[at] == ' ') ++at;
        if (at >= payload.size() || payload[at] != c) return false;
        ++at;
        return true;
    };
    if (!skip(':') || !skip('"')) return 0;
    const size_t end = payload.find('"', at);
    if (end == std::string_view::npos) return 0;
    const std::string digits(payload.substr(at, end - at));  // "0x..."
    if (digits.size() < 3 || digits.size() > 18 || digits[0] != '0' || digits[1] != 'x' ||
        digits.find_first_not_of("0123456789abcdefABCDEF", 2) != std::string::npos) {
        return 0;
    }
    const auto address = static_cast<uintptr_t>(std::strtoull(digits.c_str() + 2, nullptr, 16));
    return address % alignof(vise_gameui_api_v1) == 0 ? address : 0;
}

class ViseLink {
public:
    using VariantFn = vise_status_t(VISE_CALL*)(const vise_gameui_map_sprite_v1*, uint32_t*, const void**);

    // Accept VISE's ready message and optionally resolve vise_world_map_variant_v1.
    template <typename ResolveVariant>
    bool onReadyWith(std::string_view payload, ResolveVariant&& resolveVariant) {
        const auto* api = reinterpret_cast<const vise_gameui_api_v1*>(viseTableAddress(payload));
        std::lock_guard<std::mutex> lk(m_mtx);
        if (!api || m_closed || m_open.load(std::memory_order_relaxed)) return false;
        if (api->size < kNeeded) return false;  // older VISE without the map calls
        const uint32_t copySize = std::min<uint32_t>(api->size, static_cast<uint32_t>(sizeof(m_vise)));
        std::memset(&m_vise, 0, sizeof(m_vise));
        std::memcpy(&m_vise, api, copySize);
        if (!m_vise.map_style_add || !m_vise.map_style_remove || !m_vise.map_sprite_add || !m_vise.map_sprite_remove) return false;
        m_hasText = copySize >= kWithText && m_vise.text_set && m_vise.text_clear;
        m_variant = resolveVariant(&m_vise);
        m_open.store(true, std::memory_order_release);
        return true;
    }

    // Compatibility overload for callers that only forward the base map table without variants.
    bool onReady(std::string_view payload) {
        return onReadyWith(payload, [](const vise_gameui_api_v1*) -> VariantFn { return nullptr; });
    }

    bool open() const { return m_open.load(std::memory_order_acquire); }
    bool hasText() const { return open() && m_hasText; }
    bool hasVariant() const { return open() && m_variant != nullptr; }

    // Permanently close the gate so VISE is never called after shutdown.
    void close() {
        std::lock_guard<std::mutex> lk(m_mtx);
        m_closed = true;
        m_open.store(false, std::memory_order_release);
    }

    // Emulate vise_core_get_gameui_api: write the gated table matching VISE's actual table size.
    int copyTable(void* out, uint32_t size) {
        if (!out || size < kNeeded || !open()) return 0;
        const bool withText = m_hasText && size >= kWithText;
        const uint32_t tableSize = withText ? kWithText : kNeeded;
        vise_gameui_api_v1 api{};
        api.size = tableSize;
        api.version = m_vise.version;
        api.available = m_vise.available;
        api.ctx = this;
        api.map_style_add = styleAdd;
        api.map_style_remove = styleRemove;
        api.map_sprite_add = spriteAdd;
        api.map_sprite_remove = spriteRemove;
        if (withText) {
            api.text_set = textSet;
            api.text_clear = textClear;
        }
        std::memcpy(out, &api, tableSize);
        return 1;
    }

    // Shutdown-gated forwarding for vise_world_map_variant_v1.
    vise_status_t callVariant(const vise_gameui_map_sprite_v1* sprite, uint32_t* outKey, const void** outRecord) const {
        return (open() && m_variant) ? m_variant(sprite, outKey, outRecord) : VISE_ERR_UNAVAILABLE;
    }

private:
    static constexpr uint32_t kNeeded =
        static_cast<uint32_t>(offsetof(vise_gameui_api_v1, map_sprite_remove) + sizeof(vise_gameui_api_v1::map_sprite_remove));
    static constexpr uint32_t kWithText =
        static_cast<uint32_t>(offsetof(vise_gameui_api_v1, text_clear) + sizeof(vise_gameui_api_v1::text_clear));

    static ViseLink& self(void* ctx) { return *static_cast<ViseLink*>(ctx); }
    static vise_status_t VISE_CALL styleAdd(void* ctx, const vise_gameui_map_style_v1* style, uint32_t* out) {
        ViseLink& l = self(ctx);
        return l.open() ? l.m_vise.map_style_add(l.m_vise.ctx, style, out) : VISE_ERR_UNAVAILABLE;
    }
    static vise_status_t VISE_CALL styleRemove(void* ctx, uint32_t style) {
        ViseLink& l = self(ctx);
        return l.open() ? l.m_vise.map_style_remove(l.m_vise.ctx, style) : VISE_ERR_UNAVAILABLE;
    }
    static vise_status_t VISE_CALL spriteAdd(void* ctx, const vise_gameui_map_sprite_v1* sprite, uint32_t* out) {
        ViseLink& l = self(ctx);
        return l.open() ? l.m_vise.map_sprite_add(l.m_vise.ctx, sprite, out) : VISE_ERR_UNAVAILABLE;
    }
    static vise_status_t VISE_CALL spriteRemove(void* ctx, uint32_t sprite) {
        ViseLink& l = self(ctx);
        return l.open() ? l.m_vise.map_sprite_remove(l.m_vise.ctx, sprite) : VISE_ERR_UNAVAILABLE;
    }
    static vise_status_t VISE_CALL textSet(void* ctx, uint32_t hash, const char* text) {
        ViseLink& l = self(ctx);
        return (l.open() && l.m_hasText) ? l.m_vise.text_set(l.m_vise.ctx, hash, text) : VISE_ERR_UNAVAILABLE;
    }
    static vise_status_t VISE_CALL textClear(void* ctx, uint32_t hash) {
        ViseLink& l = self(ctx);
        return (l.open() && l.m_hasText) ? l.m_vise.text_clear(l.m_vise.ctx, hash) : VISE_ERR_UNAVAILABLE;
    }

    std::mutex m_mtx;
    vise_gameui_api_v1 m_vise{};  // written once before m_open becomes true
    VariantFn m_variant = nullptr;
    bool m_hasText = false;
    std::atomic<bool> m_open{false};
    bool m_closed = false;
};

}  // namespace lmap
