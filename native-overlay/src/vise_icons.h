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
// All the calls are made on the script thread: VISE refuses its map calls anywhere else.
#include <windows.h>

#include <cstdint>
#include <cstdio>
#include <deque>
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

class ViseMapIcons {
public:
    static constexpr int kMaxNames = 40;      // of VISE's 64, for the other mods
    static constexpr int kMaxPictures = 200;  // of VISE's 256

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
    int namesUsed() const { return static_cast<int>(m_slots.size()); }
    int picturesMade() const { return m_pictures; }
    // Why the last icon could not be made, for the log ("" when none failed).
    const std::string& lastError() const { return m_lastError; }

    // The style hash that draws this icon, made when no name draws it yet. inUse(style) tells whether a blip may
    // still show a style. 0: none (VISE absent, no name free, or VISE refused it), and the blip keeps the game's icon.
    template <class InUse>
    uint32_t styleFor(const std::string& name, const IconPixels& icon, InUse&& inUse) {
        return styleForLive(name, icon, 1.0f, inUse);
    }

    template <class InUse>
    uint32_t styleForLive(const std::string& name, const IconPixels& icon, float scale, InUse&& inUse) {
        if (!ready() || name.empty() || icon.rgba.empty() || m_refused.contains(name)) return 0;
        const auto home = m_homes.find(name);
        const int old = home != m_homes.end() ? home->second : -1;
        if (old >= 0 && m_slots[old].icon == name) {
            Slot& slot = m_slots[old];
            if (slot.requestedScale != scale) setStyle(slot, slotName(old), scale);
            slot.used = ++m_clock;
            return slot.style;
        }
        if (old >= 0 && slotFree(old, inUse)) return put(old, name, icon, scale) == VISE_OK ? m_slots[old].style : 0;
        return allocateStyle(name, icon, scale, inUse);
    }

    uint32_t styleFor(const std::string& name, const IconPixels& icon) {
        return styleFor(name, icon, [](uint32_t) { return false; });
    }

    // Queue one family per distinct atlas cell. The logical icon name is not
    // the numbered name VISE holds, and the variant call needs the latter.
    std::shared_ptr<const PinArt> artwork(const std::string& name, const std::shared_ptr<const IconPixels>& original,
                                          const std::shared_ptr<const IconFamily>& family) {
        if (!nativeVariants() || !family || !original || family->initial < 0 ||
            family->initial >= IconFamily::sheets || family->cells[family->initial] != original) return {};
        const auto home = m_homes.find(name);
        if (home == m_homes.end()) return {};
        Slot& slot = m_slots[home->second];
        if (slot.icon != name || !slot.style || !slot.revision) return {};
        if (!slot.art) {
            slot.art = std::make_shared<PinArt>();
            slot.art->baseKey = slot.sprite;
            slot.art->pictures[0].revision = slot.revision;
            slot.art->initial = family->initial;
            if (!m_limited) m_jobs.push_back({slot.art, family, slotName(home->second)});
        }
        return slot.art;
    }

    size_t pendingArtwork() const { return nativeVariants() ? m_jobs.size() : 0; }
    size_t readyPictures() const { return m_created; }
    bool limited() const { return m_limited; }
    vise_status_t lastRegistration() const { return m_registration; }

    // One picture per call, rotating through families so the script can set a
    // time budget. Prepare the other themes first, then checked and resting
    // states, then intermediate fade levels. The original needs no variant.
    bool preparePicture() {
        if (!pendingArtwork()) return false;
        constexpr int sheets = IconFamily::sheets;
        constexpr int order[PinArt::count] = {0, 1, 6, 7, 2, 4, 3, 5};
        auto job = std::move(m_jobs.front());
        m_jobs.pop_front();
        const int atlas = (job.family->initial + job.step) % sheets;
        const int index = order[job.step / sheets];
        const auto& cell = job.family->cells[atlas];
        const auto pixels = cell ? PinArt::make(*cell, index) : IconPixels{};
        const bool ok = registerPicture(job, atlas, index, pixels);
        if (!ok && (m_registration == VISE_ERR_OUT_OF_MEMORY || (!pixels.rgba.empty() && ++m_failures >= 6))) {
            m_limited = true;
            m_jobs.clear();
            return false;
        }
        if (ok || pixels.rgba.empty() || ++job.tries >= 3) {
            ++job.step;
            job.tries = 0;
        }
        if (job.step < sheets * PinArt::count) m_jobs.push_back(std::move(job));
        return ok;
    }

    // Gives VISE its holds back: the blips of these styles must be gone first.
    void releaseAll() {
        if (!m_ok) return;
        m_jobs.clear();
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
    struct Slot {
        std::string icon;  // what it draws now, "" for nothing
        uint32_t sprite = 0;
        uint32_t style = 0;
        uint64_t used = 0;
        float requestedScale = 1.0f;
        uint32_t revision = 0;
        std::shared_ptr<PinArt> art;
    };

    struct Job {
        std::shared_ptr<PinArt> art;
        std::shared_ptr<const IconFamily> family;
        std::string name;
        int step = 1, tries = 0;
    };

    bool registerPicture(const Job& job, int atlas, int index, const IconPixels& pixels) {
        uint32_t key = 0, revision = 0;
        const void* record = nullptr;
        vise_gameui_map_sprite_v1 desc{};
        desc.size = sizeof(desc);
        desc.name = job.name.c_str();
        desc.shape = VISE_GAMEUI_MAP_SPRITE_FRAME_NONE;
        desc.rgba = pixels.rgba.data();
        desc.width = static_cast<uint32_t>(pixels.width);
        desc.height = static_cast<uint32_t>(pixels.height);
        desc.out_revision = &revision;
        m_registration = pixels.rgba.empty() ? VISE_ERR_INVALID_ARG : m_variant(&desc, &key, &record);
        if (m_registration == VISE_OK && (!key || !record || !revision)) m_registration = VISE_ERR_INVALID_ARG;
        if (m_registration != VISE_OK) return false;
        job.art->pictureFor(atlas, index) = {reinterpret_cast<uintptr_t>(record), revision, key};
        ++m_created;
        m_failures = 0;
        return true;
    }

    template <class InUse>
    bool slotFree(int i, InUse& inUse) const {
        const auto& slot = m_slots[i];
        return !slot.art && (!slot.style || !inUse(slot.style));
    }

    template <class InUse>
    int oldestFree(InUse& inUse) const {
        int best = -1;
        for (int i = 0; i < namesUsed(); ++i)
            if (slotFree(i, inUse) && (best < 0 || m_slots[i].used < m_slots[best].used)) best = i;
        return best;
    }

    template <class InUse>
    uint32_t allocateStyle(const std::string& name, const IconPixels& icon, float scale, InUse& inUse) {
        if (m_pictures >= kMaxPictures) {
            m_lastError = "all the pictures the mod may make are made";
            return 0;
        }
        if (namesUsed() < kMaxNames) {
            m_slots.emplace_back();
            const int fresh = namesUsed() - 1;
            const vise_status_t made = put(fresh, name, icon, scale);
            if (made == VISE_OK) return m_slots[fresh].style;
            m_slots.pop_back();
            // The other mods took VISE's last names: on with those the mod has
            if (made != VISE_ERR_OUT_OF_MEMORY || oldestFree(inUse) < 0) return 0;
            m_refused.erase(name);
        }
        const int slot = oldestFree(inUse);
        if (slot < 0) {
            m_lastError = "every name is on a blip";
            return 0;
        }
        return put(slot, name, icon, scale) == VISE_OK ? m_slots[slot].style : 0;
    }

    void empty(Slot& s) {
        if (s.style) m_api.map_style_remove(m_api.ctx, s.style);
        if (s.sprite) m_api.map_sprite_remove(m_api.ctx, s.sprite);
        s.style = s.sprite = 0;
        s.revision = 0;
        s.art.reset();
        s.icon.clear();
    }

    static std::string slotName(int index) {
        char name[32];
        std::snprintf(name, sizeof(name), "leonida_icon_%02d", index);
        return name;
    }

    // Makes this name draw this icon, instead of what it drew.
    vise_status_t put(int index, const std::string& icon, const IconPixels& pixels, float scale) {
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
        if (made != VISE_OK || s.sprite == 0) return fail(s, icon, "map_sprite_add", made);

        const vise_status_t styled = setStyle(s, name, scale);
        if (styled != VISE_OK || s.style == 0) return fail(s, icon, "map_style_add", styled);

        const auto [home, isNew] = m_homes.try_emplace(icon, index);
        if (isNew || home->second != index) ++m_pictures;
        home->second = index;
        s.icon = icon;
        s.used = ++m_clock;
        return VISE_OK;
    }

    vise_status_t setStyle(Slot& s, const std::string& name, float scale) {
        vise_gameui_map_style_v1 style{};
        style.size = sizeof(style);
        style.name = name.c_str();
        style.sprite = s.sprite;  // parent 0: the safehouse's style, so the map's filters show it with those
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
    std::deque<Job> m_jobs;
    size_t m_created = 0;
    unsigned m_failures = 0;
    vise_status_t m_registration = VISE_OK;
    bool m_limited = false;
    bool m_tried = false;
    bool m_ok = false;
    bool m_off = false;
    std::vector<Slot> m_slots;                     // the names taken, by number
    std::unordered_map<std::string, int> m_homes;  // icon -> the last name that drew it
    std::unordered_set<std::string> m_refused;
    uint64_t m_clock = 0;
    int m_pictures = 0;
    std::string m_lastError;
};

}  // namespace lmap
