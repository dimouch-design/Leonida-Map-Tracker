#pragma once
// The mod's own icons on the game's blips, when VISE (github.com/letilav0/VISE) runs the game.
//
// VISE runs ViceHook plugins through its own ViceHook.dll, and its core (vise_core.dll) hands out a table of
// calls on the game's UI (vise_core_get_gameui_api). Two of them are used here: map_sprite_add bakes an
// RGBA picture into a sprite of the game's, map_style_add makes a blip style that draws that sprite. A blip
// added with that style (MAP::BLIP_ADD_FOR_COORDS, as the minimap blips already are) shows the mod's icon,
// drawn by the game itself on the minimap and on the pause map. Without VISE nothing here does anything.
//
// VISE keeps every name for the whole session and shares them between every mod: at most 64 sprite names and
// 64 style names in all. The mod takes up to kMaxNames of each, numbered, and gives them other pictures as
// the categories and the theme change: adding a name again replaces what it draws. A name whose style is still
// on a blip is left alone. VISE also keeps every picture made, 256 for all the mods: an icon goes back to the
// name it had, where its picture is already made, and the mod makes no more than kMaxPictures.
//
// VISE 1.0 on Windows can also prepare immutable variants of a held sprite. Those share the base
// name and style, but have their own picture pool. Keep the base held while its variants are in use.
//
// On PengVIn the same calls come by message from its own VISE (vise_link.h), maybe after the mod has started.
//
// Map registrations and the first claim of each label happen on the script
// thread. VISE also allows updates of an already claimed text in pause.
#include <windows.h>

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <memory>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

#include "icon_pixels.h"
#include "pin_art.h"
#include "vise/game_ui.hpp"

namespace lmap {

// Under Windows VISE is there before the plugins it loads; on PengVIn it is another mod, that may start later.
#ifdef _WIN32
inline constexpr bool kViseMayComeLater = false;
#else
inline constexpr bool kViseMayComeLater = true;
#endif

// Default parent style for VISE custom minimap/map icons: blip_style_pickup_object (0x7D199FA6).
// Leaving parent_style = 0 causes VISE to default to BLIP_STYLE_SAFEHOUSE (0xFA79D23F), whose
// blip_data.zmt record forces radar edge-clamping ("always"), pinning 100-300 m blips to the minimap rim.
inline constexpr uint32_t kDefaultViseParentStyle = 0x7D199FA6u;

class ViseMapIcons {
public:
    static constexpr int kMaxNames = 40;      // of VISE's 64, for the other mods
    static constexpr int kMaxPictures = 200;  // of VISE's 256
    static constexpr size_t kVariantCapacity = 2048;  // VISE 1.0, shared with other mods
    // At 96 designs, 19 complete passes leave 224 slots for other mods.
    static constexpr size_t kMaxVariants = kVariantCapacity - 224;

    using GetApiFn = int(VISE_CALL*)(void* out, uint32_t size);
    using VariantFn = vise_status_t(VISE_CALL*)(const vise_gameui_map_sprite_v1*, uint32_t*, const void**);

    // Finds VISE's core in the game. Cheap; true when it is there and hands out a table with the map calls.
    // Looked for once, or at each call where VISE may come later.
    bool attach() {
        if (m_tried) return m_ok;
        HMODULE core = GetModuleHandleW(L"vise_core.dll");
        m_tried = core != nullptr || !kViseMayComeLater;
        if (!core) return false;
        auto get = reinterpret_cast<GetApiFn>(GetProcAddress(core, "vise_core_get_gameui_api"));
        VariantFn variant = nullptr;
#ifdef _WIN32
        variant = reinterpret_cast<VariantFn>(GetProcAddress(core, "vise_world_map_variant_v1"));
#endif
        return attachTo(get, variant);
    }

    // The same, from a given function (the tests give their own).
    bool attachTo(GetApiFn get, VariantFn variant = nullptr) {
        m_tried = true;
        m_ok = false;
        if (!get) return false;
        vise_gameui_api_v1 api{};
        if (!get(&api, sizeof(api))) return false;
        constexpr size_t kNeeded = offsetof(vise_gameui_api_v1, map_sprite_remove) + sizeof(api.map_sprite_remove);
        if (api.size < kNeeded || !api.map_style_add || !api.map_style_remove || !api.map_sprite_add ||
            !api.map_sprite_remove) {
            return false;
        }
        m_api = api;
        m_variant = variant;
        m_ok = true;
        return true;
    }

    bool ready() const { return m_ok && !m_off; }
    bool nativeVariants() const { return ready() && m_variant; }
    bool canLabelPins() const {
        return nativeVariants() && m_api.size >= offsetof(vise_gameui_api_v1, text_clear) + sizeof(m_api.text_clear)
               && m_api.text_set && m_api.text_clear;
    }
    bool setLabel(uint32_t key, const std::string& text) const {
        return key && canLabelPins() && !text.empty() && m_api.text_set(m_api.ctx, key, text.c_str()) == VISE_OK;
    }
    bool claimLabel(uint32_t key, const std::string& text) {
        if (!setLabel(key, text)) return false;
        m_labels.insert(key);
        return true;
    }
    int namesUsed() const { return static_cast<int>(m_slots.size()); }
    int picturesMade() const { return m_pictures; }
    // Why the last icon could not be made, for the log ("" when none failed).
    const std::string& lastError() const { return m_lastError; }

    // The style hash that draws this icon, made when no name draws it yet. inUse(style) tells whether a blip may
    // still show a style. parentStyle defaults to blip_style_pickup_object (short-range, non-edge-clamped); 0 also
    // normalizes to kDefaultViseParentStyle so minimap blips never inherit BLIP_STYLE_SAFEHOUSE edge-clamping.
    template <class InUse>
    uint32_t styleFor(const std::string& name, const IconPixels& icon, InUse&& inUse,
                      uint32_t parentStyle = kDefaultViseParentStyle) {
        return styleForLive(name, icon, 1.0f, inUse, parentStyle);
    }

    template <class InUse>
    uint32_t styleForLive(const std::string& name, const IconPixels& icon, float scale, InUse&& inUse,
                          uint32_t parentStyle = kDefaultViseParentStyle) {
        const uint32_t parent = parentStyle != 0 ? parentStyle : kDefaultViseParentStyle;
        const std::string key = homeKey(name, parent);
        if (!ready() || name.empty() || icon.rgba.empty() || m_refused.contains(key)) return 0;
        // VISE deduplicates by (sprite name, picture). A second slot can
        // be necessary if two designs that once shared a name meet on the
        // minimap. Keep every previous assignment so none is charged twice.
        const auto home = m_homes.find(key);
        if (home != m_homes.end()) {
            for (int i : home->second) {
                Slot& slot = m_slots[i];
                if (slot.key != key) continue;
                if (slot.requestedScale != scale) setStyle(slot, slotName(i), scale, parent);
                slot.used = ++m_clock;
                return slot.style;
            }
            for (int i : home->second)
                if (slotFree(i, inUse)) return put(i, key, icon, scale, parent) == VISE_OK ? m_slots[i].style : 0;
        }
        return allocateStyle(key, icon, scale, parent, inUse);
    }

    uint32_t styleFor(const std::string& name, const IconPixels& icon,
                      uint32_t parentStyle = kDefaultViseParentStyle) {
        return styleFor(name, icon, [](uint32_t) { return false; }, parentStyle);
    }

    // Release only after the last handle using a style has gone, including
    // deferred removals. VISE retains picture records until the game exits.
    template <class InUse>
    void releaseUnused(bool gameMap, InUse&& inUse) {
        for (auto& slot : m_slots) {
            if (!slot.style || (gameMap && slot.style == m_worldStyle) || inUse(slot.style)) continue;
            if (slot.style == m_worldStyle) {
                for (const auto key : m_labels) m_api.text_clear(m_api.ctx, key);
                m_labels.clear();
                m_worldStyle = 0;
            }
            empty(slot);
        }
    }

    // Always use the same base name. A minimap-only session can borrow all
    // 40 slots, but variants are immutable and belong to their original slot.
    bool startCatalog(const IconCatalog& catalog) {
        if (m_worldStyle) return true;
        if (!nativeVariants() || catalog.empty()) return false;
        const auto& first = catalog.front().second;
        if (!first || first->initial < 0 || first->initial >= IconFamily::sheets) return false;
        const int initial = first->initial;
        const auto& base = first->cells[initial];
        if (!base) return false;
        if (m_slots.empty()) m_slots.emplace_back();
        auto& slot = m_slots.front();
        if (slot.style) {
            m_lastError = "waiting for a minimap blip to retire";
            return false;
        }
        if (put(0, kWorldOwner, *base, 1.f, 0u) != VISE_OK || !slot.revision) {
            empty(slot);
            return false;
        }
        m_worldStyle = slot.style;
        m_worldName = slotName(0);
        if (m_designs.empty()) {
            addCategoryArt(catalog, slot, initial);
            planPicturePasses(initial);
        } else {
            // Resume the same pass, even if the player left Game halfway through.
            for (auto& design : m_designs) design.art->parentRevision = slot.revision;
        }
        return true;
    }

    uint32_t worldStyle() const { return m_worldStyle; }
    std::shared_ptr<const PinArt> categoryArt(const std::string& name) const {
        const auto it = m_categories.find(name);
        return it == m_categories.end() ? nullptr : it->second;
    }

    const PinArt* filterArt(const std::string& name, int atlas, int index) const {
        if (atlas < 0 || atlas >= IconFamily::sheets || index < 0 || index >= PinArt::count) return nullptr;
        const auto it = m_categories.find(name);
        if (it == m_categories.end() || !it->second->pictureFor(atlas, index & 1).record) return nullptr;
        return it->second.get();
    }

    size_t readyDesigns(size_t count = SIZE_MAX) const {
        size_t ready = 0;
        for (size_t i = 0; i < std::min(count, m_designs.size()); ++i) {
            const auto& art = *m_designs[i].art;
            bool complete = true;
            for (int atlas = 0; atlas < IconFamily::sheets; ++atlas)
                if (!art.pictureFor(atlas, 0).record || !art.pictureFor(atlas, 1).record) complete = false;
            if (complete) ++ready;
        }
        return ready;
    }
    size_t pendingArtwork() const {
        return m_worldStyle && nativeVariants() && !m_limited ? m_passes.size() * m_designs.size() - m_step : 0;
    }
    size_t readyPictures() const { return m_created; }
    bool limited() const { return m_limited; }
    vise_status_t lastRegistration() const { return m_registration; }

    // One picture per script-thread call. A temporarily unavailable VISE
    // record stays at the head of the queue until the next tick.
    bool preparePicture() {
        if (!pendingArtwork()) return false;
        const auto& design = m_designs[m_step % m_designs.size()];
        const auto [atlas, index] = m_passes[m_step / m_designs.size()];
        const auto& cell = design.family->cells[atlas];
        const auto pixels = cell ? PinArt::make(*cell, index) : IconPixels{};
        const bool ok = registerPicture(*design.art, atlas, index, pixels);
        if (!ok) {
            if (m_registration == VISE_ERR_UNAVAILABLE) return false;
            if (m_registration == VISE_ERR_OUT_OF_MEMORY || ++m_failures >= 6) {
                m_limited = true;
                return false;
            }
            if (cell && ++m_tries < 3) return false;
        }
        ++m_step;
        m_tries = 0;
        return ok;
    }

    // Gives VISE its holds back: the blips of these styles must be gone first.
    void releaseAll() {
        if (!m_ok) return;
        for (const auto key : m_labels) m_api.text_clear(m_api.ctx, key);
        m_labels.clear();
        m_categories.clear();
        m_designs.clear();
        m_passes.clear();
        m_worldName.clear();
        m_worldStyle = 0;
        m_step = m_tries = 0;
        m_limited = false;
        m_created = m_failures = 0;
        m_registration = VISE_OK;
        for (Slot& s : m_slots) empty(s);
        m_slots.clear();
        m_homes.clear();
        m_refused.clear();
        m_pictures = 0;
    }

private:
    static constexpr const char* kWorldOwner = "leonida_world";
    struct Slot {
        std::string key;  // what it draws now (icon + parentStyle), "" for nothing
        uint32_t sprite = 0;
        uint32_t style = 0;
        uint64_t used = 0;
        float requestedScale = 1.0f;
        uint32_t revision = 0;
    };

    static std::string homeKey(const std::string& icon, uint32_t parent) {
        if (icon.empty() || parent == kDefaultViseParentStyle) return icon;
        char hex[12];
        std::snprintf(hex, sizeof(hex), "#%08X", parent);
        return icon + hex;
    }

    struct Design {
        std::shared_ptr<PinArt> art;
        std::shared_ptr<const IconFamily> family;
    };
    struct Pass { int atlas, index; };

    void addCategoryArt(const IconCatalog& catalog, const Slot& slot, int initial) {
        for (const auto& [name, family] : catalog) {
            if (!family || m_categories.contains(name)) continue;
            auto art = std::make_shared<PinArt>();
            art->baseKey = slot.sprite;
            art->parentRevision = slot.revision;
            art->initial = initial;
            m_categories.emplace(name, art);
            m_designs.push_back({std::move(art), family});
        }
    }

    void planPicturePasses(int initial) {
        // Fill complete passes. All designs get the plain and checked pictures
        // of every sheet before spending any of the shared pool on fade steps.
        // Dimmed endpoints take priority over intermediate animation frames.
        constexpr int sheets = IconFamily::sheets;
        const auto add = [&](int offset, int index) {
            if ((m_passes.size() + 1) * m_designs.size() <= kMaxVariants)
                m_passes.push_back({(initial + offset) % sheets, index});
        };
        for (int offset = 0; offset < sheets; ++offset) {
            add(offset, 0);
            add(offset, 1);
        }
        for (int offset = 0; offset < sheets; ++offset) add(offset, 6);
        add(0, 7);
        add(0, 2);
        add(0, 4);
        for (int offset = 1; offset < sheets; ++offset) add(offset, 7);
        for (int offset = 1; offset < sheets; ++offset) {
            add(offset, 2);
            add(offset, 4);
        }
        for (int offset = 0; offset < sheets; ++offset) {
            add(offset, 3);
            add(offset, 5);
        }
    }

    bool registerPicture(PinArt& art, int atlas, int index, const IconPixels& pixels) {
        uint32_t key = 0, revision = 0;
        const void* record = nullptr;
        vise_gameui_map_sprite_v1 desc{};
        desc.size = sizeof(desc);
        desc.name = m_worldName.c_str();
        desc.shape = VISE_GAMEUI_MAP_SPRITE_FRAME_NONE;
        desc.rgba = pixels.rgba.data();
        desc.width = static_cast<uint32_t>(pixels.width);
        desc.height = static_cast<uint32_t>(pixels.height);
        desc.out_revision = &revision;
        m_registration = pixels.rgba.empty() ? VISE_ERR_INVALID_ARG : m_variant(&desc, &key, &record);
        if (m_registration == VISE_OK && (!key || !record || !revision)) m_registration = VISE_ERR_INVALID_ARG;
        if (m_registration != VISE_OK) return false;
        art.pictureFor(atlas, index) = {reinterpret_cast<uintptr_t>(record), revision, key};
        ++m_created;
        m_failures = 0;
        return true;
    }

    template <class InUse>
    bool slotFree(int i, InUse& inUse) const {
        const auto& slot = m_slots[i];
        return (!m_worldStyle || slot.style != m_worldStyle) && (!slot.style || !inUse(slot.style));
    }

    template <class InUse>
    int oldestFree(InUse& inUse) const {
        int best = -1;
        for (int i = 0; i < namesUsed(); ++i)
            if (slotFree(i, inUse) && (best < 0 || m_slots[i].used < m_slots[best].used)) best = i;
        return best;
    }

    template <class InUse>
    uint32_t allocateStyle(const std::string& key, const IconPixels& icon, float scale, uint32_t parentStyle,
                           InUse& inUse) {
        // Leave one standard picture for Game even after a long minimap-only session.
        const int reserve = nativeVariants() && !m_homes.contains(kWorldOwner) ? 1 : 0;
        if (m_pictures >= kMaxPictures - reserve) {
            m_lastError = "all the pictures the mod may make are made";
            return 0;
        }
        if (namesUsed() < kMaxNames) {
            m_slots.emplace_back();
            const int fresh = namesUsed() - 1;
            const vise_status_t made = put(fresh, key, icon, scale, parentStyle);
            if (made == VISE_OK) return m_slots[fresh].style;
            m_slots.pop_back();
            // The other mods took VISE's last names: on with those the mod has
            if (made != VISE_ERR_OUT_OF_MEMORY || oldestFree(inUse) < 0) return 0;
            m_refused.erase(key);
        }
        const int slot = oldestFree(inUse);
        if (slot < 0) {
            m_lastError = "every name is on a blip";
            return 0;
        }
        return put(slot, key, icon, scale, parentStyle) == VISE_OK ? m_slots[slot].style : 0;
    }

    void empty(Slot& s) {
        if (s.style) m_api.map_style_remove(m_api.ctx, s.style);
        if (s.sprite) m_api.map_sprite_remove(m_api.ctx, s.sprite);
        s.style = s.sprite = 0;
        s.revision = 0;
        s.key.clear();
    }

    static std::string slotName(int index) {
        char name[32];
        std::snprintf(name, sizeof(name), "leonida_icon_%02d", index);
        return name;
    }

    // Makes this name draw this icon, instead of what it drew.
    vise_status_t put(int index, const std::string& key, const IconPixels& pixels, float scale, uint32_t parentStyle) {
        Slot& s = m_slots[index];
        empty(s);
        const auto name = slotName(index);

        vise_gameui_map_sprite_v1 sprite{};
        sprite.size = sizeof(sprite);
        sprite.name = name.c_str();
        if (m_variant) sprite.out_revision = &s.revision;
        sprite.rgba = pixels.rgba.data();
        sprite.width = static_cast<uint32_t>(pixels.width);
        sprite.height = static_cast<uint32_t>(pixels.height);
        sprite.shape = VISE_GAMEUI_MAP_SPRITE_FRAME_NONE;  // the icon as it is: the themes draw their own frame
        const vise_status_t made = m_api.map_sprite_add(m_api.ctx, &sprite, &s.sprite);
        if (made != VISE_OK || s.sprite == 0) return fail(s, key, "map_sprite_add", made);

        const vise_status_t styled = setStyle(s, name, scale, parentStyle);
        if (styled != VISE_OK || s.style == 0) return fail(s, key, "map_style_add", styled);

        auto& homes = m_homes[key];
        if (std::find(homes.begin(), homes.end(), index) == homes.end()) {
            homes.push_back(index);
            ++m_pictures;
        }
        s.key = key;
        s.used = ++m_clock;
        return VISE_OK;
    }

    vise_status_t setStyle(Slot& s, const std::string& name, float scale, uint32_t parentStyle) {
        vise_gameui_map_style_v1 style{};
        style.size = sizeof(style);
        style.name = name.c_str();
        style.sprite = s.sprite;
        // World catalog uses parent 0 (safehouse filter group on pause map); minimap styles use short-range pickup parent.
        style.parent_style = parentStyle;
        if (scale != 1.0f) {
            style.flags = VISE_GAMEUI_MAP_STYLE_SCALE;
            style.scale = scale;
        }
        uint32_t hash = 0;
        auto result = m_api.map_style_add(m_api.ctx, &style, &hash);
        if (style.flags && result != VISE_OK) {
            // Some hosts can register a sprite but lack the sizing hook.
            style.flags = 0;
            style.scale = 0.f;
            hash = 0;
            result = m_api.map_style_add(m_api.ctx, &style, &hash);
        }
        if (result == VISE_OK && hash) {
            // Re-adding a name takes another hold even if its hash is unchanged.
            if (s.style) m_api.map_style_remove(m_api.ctx, s.style);
            s.style = hash;
            s.requestedScale = scale;
        }
        return result;
    }

    vise_status_t fail(Slot& s, const std::string& icon, const char* call, vise_status_t status) {
        char buf[160];
        std::snprintf(buf, sizeof(buf), "%s refused %s (%d)", call, icon.c_str(), static_cast<int>(status));
        m_lastError = buf;
        empty(s);
        // Off for the session when VISE says its map surfaces are not there at all
        if (status == VISE_ERR_NOT_SUPPORTED) m_off = true;
        // Not asked for again, unless VISE is only not ready (the game still loading) or not on the script thread
        if (status != VISE_ERR_UNAVAILABLE) m_refused.insert(icon);
        return status == VISE_OK ? VISE_ERR_UNAVAILABLE : status;
    }

    vise_gameui_api_v1 m_api{};
    VariantFn m_variant = nullptr;
    std::vector<Design> m_designs;
    std::vector<Pass> m_passes;
    size_t m_step = 0;
    unsigned m_tries = 0;
    std::string m_worldName;
    uint32_t m_worldStyle = 0;
    std::unordered_set<uint32_t> m_labels;
    std::unordered_map<std::string, std::shared_ptr<PinArt>> m_categories;
    size_t m_created = 0;
    unsigned m_failures = 0;
    vise_status_t m_registration = VISE_OK;
    bool m_limited = false;
    bool m_tried = false;
    bool m_ok = false;
    bool m_off = false;
    std::vector<Slot> m_slots;                     // the names taken, by number
    std::unordered_map<std::string, std::vector<int>> m_homes;  // icon -> slots that have drawn it
    std::unordered_set<std::string> m_refused;
    uint64_t m_clock = 0;
    int m_pictures = 0;
    std::string m_lastError;
};

}  // namespace lmap
