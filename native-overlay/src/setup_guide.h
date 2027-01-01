#pragma once
#include <algorithm>
#include <string>
#include <vector>
#include "box_watch.h"
#include "app_state.h"
#include "collect_notice.h"

namespace lmap {

// The setup guide: one question per page, each answer applied at once. Opened by itself on a new
// installation, again from the settings. An installation from before the guide only gets the
// question about updates, once; one from before 1.29 the minimap's pages, once.
// Some pages only follow an answer: Filter (create my filter), MinimapSize (the mod's icons),
// MinimapBlips (the game's blips).
enum class SetupStep : int {
    Language, Markers, Filter, Style, Minimap, MinimapSize, MinimapBlips, Sync, Sound, Updates, Keys, Count
};

// Answers of the markers page, in the order shown. Create opens the Filter page, skipped otherwise.
enum SetupMarkers : int { kMarkersCore = 0, kMarkersAll = 1, kMarkersCreate = 2, kMarkersKeep = 3 };

struct SetupPage {
    const char* title;
    const char* text;
};

// Whether this build can reach VISE, which puts the mod's icons on the game's blips: through vise_core.dll under
// Windows, by message on PengVIn (vise_link.h, issue 28). Where it cannot, the texts must not advise VISE.
inline constexpr bool kViseReachable = true;
// The note shown when the mod's own icons are chosen for the minimap.
inline const char* minimapModNote(bool viseReachable = kViseReachable) {
    return viseReachable ? "input.minimap_mod_experimental" : "input.minimap_mod_experimental_no_vise";
}

inline SetupPage setupPage(SetupStep step, bool viseFound = false, bool viseReachable = kViseReachable) {
    switch (step) {
        case SetupStep::Language: return {"setup.language.title", "setup.language.text"};
        case SetupStep::Markers: return {"setup.markers.title", "setup.markers.text"};
        case SetupStep::Filter: return {"setup.filter.title", "setup.filter.text"};
        case SetupStep::Style: return {"setup.style.title", "setup.style.text"};
        case SetupStep::Minimap: return {"setup.minimap.title", viseFound ? "setup.minimap.text_vise" : viseReachable ? "setup.minimap.text" : "setup.minimap.text_no_vise"};
        case SetupStep::MinimapSize: return {"setup.minimap_size.title", "setup.minimap_size.text"};
        case SetupStep::MinimapBlips: return {"setup.minimap_blips.title", "setup.minimap_blips.text"};
        case SetupStep::Sync: return {"setup.sync.title", "setup.sync.text"};
        case SetupStep::Sound: return {"setup.sound.title", "setup.sound.text"};
        case SetupStep::Updates: return {"setup.updates.title", "setup.updates.text"};
        default: return {"setup.keys.title", "setup.keys.text"};
    }
}

struct SetupChoice {
    std::wstring label;
    bool active = false;
};

// The filters as the guide found them, to go back to
inline std::vector<bool> shownInAll(const OverlayAppState& st) {
    std::vector<bool> out;
    for (const Dataset* ds : {&st.data.gamersky, &st.data.mapgenie}) {
        for (const auto& c : ds->categories) out.push_back(c.enabled);
    }
    return out;
}

inline void restoreSetupFilters(OverlayAppState& st) {
    size_t i = 0;
    for (Dataset* ds : {&st.data.gamersky, &st.data.mapgenie}) {
        for (auto& c : ds->categories) {
            if (i < st.setupFiltersBefore.size()) c.enabled = st.setupFiltersBefore[i];
            ++i;
        }
    }
}

// The families of markers offered on the Filter page: the groups of the source shown
struct SetupFamily {
    Dataset* data = nullptr;
    const CategoryGroup* group = nullptr;
};

inline std::vector<SetupFamily> setupFamilies(OverlayAppState& st) {
    std::vector<SetupFamily> out;
    for (Dataset* ds : {&st.data.mapgenie, &st.data.gamersky}) {
        if (!ds->loaded || (st.cfg.source != MapSource::Both && st.cfg.source != ds->source)) continue;
        for (const auto& g : ds->groups) {
            if (ds->source == MapSource::MapGenie && g.id >= kFirstExtraGroup) continue;  // an extra, for the Filters tab: not to start with
            out.push_back({ds, &g});
        }
    }
    return out;
}

inline bool familyShown(const SetupFamily& f) {
    for (int ci : f.group->categoryIndices) if (f.data->categories[ci].enabled) return true;
    return false;
}

inline bool anyFamilyShown(OverlayAppState& st) {
    for (const auto& f : setupFamilies(st)) if (familyShown(f)) return true;
    return false;
}

// "My filter", or "My filter 2" when the player already has one: never replaces it unasked
inline std::wstring freeFilterName(const OverlayAppState& st) {
    const std::wstring base = std::wstring(st.texts.text("setup.filter.name")).substr(0, MapDataStore::kMaxPresetName - 2);
    for (int n = 1;; ++n) {
        const std::wstring name = n == 1 ? base : base + L" " + std::to_wstring(n);
        bool taken = false;
        for (const auto& p : st.data.presets) taken = taken || CompareStringOrdinal(p.name.c_str(), -1, name.c_str(), -1, TRUE) == CSTR_EQUAL;
        if (!taken) return name;
    }
}

inline void startSetup(OverlayAppState& st, bool updatesOnly) {
    st.setupOpen = true;
    st.setupUpdatesOnly = updatesOnly;
    st.setupMinimapOnly = false;
    st.setupStep = static_cast<int>(updatesOnly ? SetupStep::Updates : SetupStep::Language);
    st.searchFocused = false;
    st.leavePresetEditing();
    // Filters of an installation already in use are only touched when asked
    st.setupKeepFilters = st.cfg.setupDone;
    st.setupMarkers = st.setupKeepFilters ? kMarkersKeep : kMarkersCore;
    st.endProgressFocus();
    st.setupFiltersBefore = shownInAll(st);
    st.setupFilterName.clear();
    st.setupNaming = false;
    st.setupLanguages.clear();
    for (const auto& code : Translations::availableCodes(st.langDir())) {
        LanguageFile file;
        if (parseLanguageFile(st.langDir() / (code + ".txt"), file)) {
            st.setupLanguages.push_back({code, file.name.empty() ? std::wstring(code.begin(), code.end()) : file.name});
        }
    }
}

// An installation from before 1.29: the minimap's pages only
inline void startSetupMinimap(OverlayAppState& st) {
    startSetup(st, false);
    st.setupMinimapOnly = true;
    st.setupStep = static_cast<int>(SetupStep::Minimap);
}

// Nothing on the minimap: off, or the game's blips with none asked for
inline bool minimapShowsNothing(const OverlayAppState& st) {
    return st.cfg.minimapMode == MinimapMode::Off || (st.cfg.minimapMode == MinimapMode::Game && st.cfg.minimapBlips == 0);
}

inline std::vector<SetupChoice> setupChoices(OverlayAppState& st) {
    auto tr = [&](const char* key) { return std::wstring(st.texts.text(key)); };
    std::vector<SetupChoice> out;
    switch (static_cast<SetupStep>(st.setupStep)) {
        case SetupStep::Language:
            for (const auto& [code, name] : st.setupLanguages) out.push_back({name, code == st.cfg.uiLanguage});
            break;
        case SetupStep::Markers:
            out = {{tr("setup.markers.core"), st.setupMarkers == kMarkersCore},
                   {tr("setup.markers.all"), st.setupMarkers == kMarkersAll},
                   {tr("setup.markers.create"), st.setupMarkers == kMarkersCreate}};
            if (st.setupKeepFilters) out.push_back({tr("setup.markers.keep"), st.setupMarkers == kMarkersKeep});
            break;
        case SetupStep::Filter:  // several can be ticked
            for (const auto& f : setupFamilies(st)) out.push_back({f.group->displayName(), familyShown(f)});
            break;
        case SetupStep::Style:
            for (int i = 0; i < Config::kIconStyles; ++i) {
                out.push_back({tr((std::string("icon_style.") + Config::iconStyleName(i)).c_str()), st.cfg.iconStyle == i});
            }
            break;
        case SetupStep::Minimap: {
            const bool nothing = minimapShowsNothing(st);
            out = {{tr("setup.minimap.mod"), st.cfg.minimapMode == MinimapMode::Mod},
                   {tr(st.viseFound ? "setup.minimap.game_vise" : "setup.minimap.game"),
                    st.cfg.minimapMode == MinimapMode::Game && !nothing},
                   {tr("setup.minimap.none"), nothing}};
            break;
        }
        case SetupStep::MinimapSize:
            out = {{tr("ui.minimap_size.normal"), st.cfg.minimapSize == MinimapSize::Normal},
                   {tr("ui.minimap_size.large"), st.cfg.minimapSize == MinimapSize::Large}};
            break;
        case SetupStep::MinimapBlips:
            for (int n : {5, 10, 20}) out.push_back({std::to_wstring(n), st.cfg.minimapBlips == n});
            break;
        case SetupStep::Sync:
            out = {{tr("setup.sync.auto"), st.cfg.autoSync}, {showDelayKeys(tr("setup.sync.fixed")), !st.cfg.autoSync}};
            break;
        case SetupStep::Sound:
            out = {{tr("ui.on_2"), st.cfg.collectSound}, {tr("ui.off"), !st.cfg.collectSound}};
            break;
        case SetupStep::Updates:
            out = {{tr("setup.yes"), st.cfg.updateCheck == 1}, {tr("setup.no"), st.cfg.updateCheck == 0}};
            break;
        default:
            break;
    }
    return out;
}

inline void applySetupChoice(OverlayAppState& st, int index) {
    if (index < 0 || index >= static_cast<int>(setupChoices(st).size())) return;
    switch (static_cast<SetupStep>(st.setupStep)) {
        case SetupStep::Language:
            st.setLanguage(st.setupLanguages[index].first);
            break;
        case SetupStep::Markers:
            if (index == kMarkersCreate && st.setupMarkers != kMarkersCreate) {  // from nothing: what is ticked is what is shown
                st.data.gamersky.setAllCategories(false);
                st.data.mapgenie.setAllCategories(false);
            }
            st.setupMarkers = index;
            if (index == kMarkersCore) {
                st.data.gamersky.applyPresetCoreCollectibles();
                st.data.mapgenie.applyPresetCoreCollectibles();
            } else if (index == kMarkersAll) {
                st.data.gamersky.setAllCategories(true);
                st.data.mapgenie.setAllCategories(true);
            }
            if (index == kMarkersKeep) restoreSetupFilters(st);
            if (index != kMarkersCreate) st.saveFilters();
            break;
        case SetupStep::Filter: {
            const SetupFamily f = setupFamilies(st)[index];
            const bool show = !familyShown(f);
            for (int ci : f.group->categoryIndices) f.data->categories[ci].enabled = show;
            break;
        }
        case SetupStep::Style:
            st.cfg.iconStyle = index;
            break;
        case SetupStep::Minimap:
            st.cfg.minimapMode = index == 0 ? MinimapMode::Mod : index == 1 ? MinimapMode::Game : MinimapMode::Off;
            if (index == 1 && st.cfg.minimapBlips == 0) st.cfg.minimapBlips = 5;  // the game's blips: some
            break;
        case SetupStep::MinimapSize:
            st.cfg.minimapSize = index == 0 ? MinimapSize::Normal : MinimapSize::Large;
            break;
        case SetupStep::MinimapBlips: {
            const int counts[] = {5, 10, 20};
            st.cfg.minimapBlips = counts[index];
            break;
        }
        case SetupStep::Sync:
            st.cfg.autoSync = index == 0;
            break;
        case SetupStep::Sound:
            st.cfg.collectSound = index == 0;
            if (st.cfg.collectSound) playCollectChime();
            break;
        case SetupStep::Updates:
            st.cfg.updateCheck = index == 0 ? 1 : 0;
            break;
        default:
            break;
    }
    st.saveConfig();
}

// Up and down keys
inline void moveSetupChoice(OverlayAppState& st, int by) {
    if (static_cast<SetupStep>(st.setupStep) == SetupStep::Filter) return;
    const auto choices = setupChoices(st);
    if (choices.empty()) return;
    const int count = static_cast<int>(choices.size());
    int at = by > 0 ? -1 : count;
    for (int i = 0; i < count; ++i) if (choices[i].active) at = i;
    applySetupChoice(st, std::clamp(at + by, 0, count - 1));
}

// Finished or closed: not shown by itself again. No answer about updates is a no.
inline void finishSetup(OverlayAppState& st) {
    if (!st.setupOpen) return;
    st.setupOpen = false;
    st.setupNaming = false;
    if (st.setupMarkers == kMarkersCreate && !anyFamilyShown(st)) restoreSetupFilters(st);  // given up: no empty map
    st.saveFilters();
    st.cfg.setupDone = true;
    if (!st.setupUpdatesOnly) st.cfg.minimapAsked = true;
    if (st.cfg.updateCheck < 0) st.cfg.updateCheck = 0;
    st.saveConfig();
}

// Pages of this run: the part opened, and the pages that follow an answer only when it was given
inline bool setupStepShown(const OverlayAppState& st, int step) {
    if (step < 0 || step >= static_cast<int>(SetupStep::Count)) return false;
    const auto s = static_cast<SetupStep>(step);
    if (st.setupUpdatesOnly) return s == SetupStep::Updates;
    if (st.setupMinimapOnly && (s < SetupStep::Minimap || s > SetupStep::MinimapBlips)) return false;
    switch (s) {
        case SetupStep::Filter: return st.setupMarkers == kMarkersCreate;
        case SetupStep::MinimapSize: return st.cfg.minimapMode == MinimapMode::Mod;
        case SetupStep::MinimapBlips: return st.cfg.minimapMode == MinimapMode::Game && st.cfg.minimapBlips > 0;
        default: return true;
    }
}

inline bool setupAtEnd(const OverlayAppState& st) {
    for (int i = st.setupStep + 1; i < static_cast<int>(SetupStep::Count); ++i) if (setupStepShown(st, i)) return false;
    return true;
}

inline bool setupHasPrevious(const OverlayAppState& st) {
    for (int i = st.setupStep - 1; i >= 0; --i) if (setupStepShown(st, i)) return true;
    return false;
}

// Keeps what is ticked under its name, with the player's presets. False: nothing ticked, stay here.
inline bool keepSetupFilter(OverlayAppState& st) {
    using Stored = MapDataStore::PresetStored;
    st.setupNaming = false;
    if (!anyFamilyShown(st)) {
        st.showToast(st.texts.text("setup.filter.none"), 3.0);
        return false;
    }
    if (st.setupFilterName.find_first_not_of(L' ') == std::wstring::npos) st.setupFilterName = freeFilterName(st);
    st.saveFilters();
    const Stored stored = st.data.storePreset(st.setupFilterName);
    if (stored == Stored::Full) {  // shown all the same, only not kept under a name
        wchar_t buf[160];
        std::swprintf(buf, 160, st.texts.text("input.preset_limit_d"), static_cast<int>(MapDataStore::kMaxPresets));
        st.showToast(buf, 3.5);
    } else if (!st.savePresets()) {
        st.showToast(st.texts.text("input.preset_not_written"), 4.0);
    } else {
        st.showToast(st.texts.text(stored == Stored::Added ? "input.preset_saved" : "input.preset_replaced") + st.setupFilterName);
    }
    return true;
}

// How many pages this run has, and which one is shown
inline int setupPageCount(const OverlayAppState& st) {
    int n = 0;
    for (int i = 0; i < static_cast<int>(SetupStep::Count); ++i) n += setupStepShown(st, i) ? 1 : 0;
    return n;
}
inline int setupPageIndex(const OverlayAppState& st) {
    int n = 0;
    for (int i = 0; i < st.setupStep; ++i) n += setupStepShown(st, i) ? 1 : 0;
    return n;
}

// False when that was the last page: the guide is finished.
inline bool nextSetupStep(OverlayAppState& st) {
    if (setupAtEnd(st)) {
        finishSetup(st);
        return false;
    }
    if (static_cast<SetupStep>(st.setupStep) == SetupStep::Filter && !keepSetupFilter(st)) return true;
    do ++st.setupStep; while (!setupStepShown(st, st.setupStep));
    if (static_cast<SetupStep>(st.setupStep) == SetupStep::Filter && st.setupFilterName.empty()) {
        st.setupFilterName = freeFilterName(st);
    }
    return true;
}

inline void previousSetupStep(OverlayAppState& st) {
    if (!setupHasPrevious(st)) return;
    st.setupNaming = false;
    do --st.setupStep; while (!setupStepShown(st, st.setupStep));
}

}  // namespace lmap
