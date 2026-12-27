#pragma once
// Gamersky became a part of MapGenie (scripts/merge_gamersky.py): what the player did with its markers follows.
// data/gamersky_links.txt says which MapGenie marker stands for each of Gamersky's. In every language but Chinese,
// where Gamersky stays a source of its own:
// - a found "gs:" marker ticks its "mg:" one, and notes, places and photos go with it;
// - the filters and presets of who used Gamersky, alone or merged, show the same things at MapGenie.
// Each file is first copied to backups/before-1.47-<date>, and stays as it is when it cannot be. What has no
// equivalent is kept as it was, never dropped. There is no "done" mark: a converted key is no longer there to
// convert, so an old copy of the progress taken back is converted too.
#include <algorithm>
#include <filesystem>
#include <string>
#include <system_error>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>
#include "config.h"
#include "map_data.h"
#include "marker_edits.h"
#include "survey_store.h"
#include "vicehook_dyn.h"

namespace lmap {

// Not to be shown on its own: nothing says these markers are real (scripts/merge_gamersky.py)
inline constexpr char kUnverifiedCategory[] = "Other Find (unverified)";

// "gs:<id>" -> "mg:<id>"
inline std::unordered_map<std::string, std::string> foldedKeys(const MapDataStore& data) {
    std::unordered_map<std::string, std::string> out;
    for (const auto& [from, to] : data.gamerskyLinks) {
        out.emplace(data.gamersky.markers[static_cast<size_t>(from)].progressKey, data.mapgenie.markers[static_cast<size_t>(to)].progressKey);
    }
    return out;
}

// How many were converted. A key without an equivalent stays.
inline int foldProgress(const MapDataStore& data, std::unordered_set<std::string>& collected) {
    int folded = 0;
    if (!data.foldGamersky) return 0;
    for (const auto& [from, to] : foldedKeys(data)) {
        if (collected.erase(from) == 0) continue;
        collected.insert(to);
        ++folded;
    }
    return folded;
}

// The file as it is, beside the copies of the progress. True too when there is no such file.
inline bool keepBeforeFold(const std::filesystem::path& baseDir, const std::filesystem::path& name, const std::string& stamp) {
    std::error_code ec;
    const auto from = baseDir / name;
    if (!std::filesystem::exists(from, ec)) return !ec;
    const auto dir = baseDir / "backups" / ("before-1.47-" + stamp);
    std::filesystem::create_directories(dir, ec);
    std::filesystem::copy_file(from, dir / name.filename(), std::filesystem::copy_options::overwrite_existing, ec);
    if (ec) vh::log("Gamersky: %s could not be copied, not converted this time", name.filename().string().c_str());
    return !ec;
}

// The MapGenie categories that show what each Gamersky category shows: by index, those of its markers' equivalents.
// Not for a stray marker or two (a bar that is a club at MapGenie), unless they are half of that category.
inline std::vector<std::vector<int>> foldedCategories(const MapDataStore& data) {
    const size_t from = data.gamersky.categories.size(), to = data.mapgenie.categories.size();
    std::vector<std::vector<int>> pairs(from, std::vector<int>(to));
    std::vector<int> linked(from), total(to);
    for (const auto& m : data.mapgenie.markers) if (m.catIndex >= 0) ++total[static_cast<size_t>(m.catIndex)];
    for (const auto& [a, b] : data.gamerskyLinks) {
        const int gs = data.gamersky.markers[static_cast<size_t>(a)].catIndex, mg = data.mapgenie.markers[static_cast<size_t>(b)].catIndex;
        if (gs < 0 || mg < 0) continue;
        ++pairs[static_cast<size_t>(gs)][static_cast<size_t>(mg)];
        ++linked[static_cast<size_t>(gs)];
    }
    std::vector<std::vector<int>> out(from);
    for (size_t gs = 0; gs < from; ++gs) {
        for (size_t mg = 0; mg < to; ++mg) {
            const int n = pairs[gs][mg];
            if (n == 0 || data.mapgenie.categories[mg].name == kUnverifiedCategory) continue;
            if (n * 20 >= linked[gs] || n * 2 >= total[mg]) out[gs].push_back(static_cast<int>(mg));
        }
    }
    return out;
}

// The source, the filters and the presets, once: the source is then MapGenie. Who had MapGenie alone keeps theirs:
// Gamersky's filters have a state there too, but it was never shown.
inline bool foldFilters(MapDataStore& data, Config& cfg, const std::filesystem::path& iniPath, const std::string& stamp) {
    if (!data.foldGamersky || data.gamerskyLinks.empty() || cfg.unread || cfg.source == MapSource::MapGenie || data.filtersHeld()) return false;
    const auto baseDir = iniPath.parent_path();
    for (const auto& file : {iniPath.filename(), data.filtersPath.filename(), data.presetsPath.filename()}) {
        if (!keepBeforeFold(baseDir, file, stamp)) return false;
    }
    const bool alone = cfg.source == MapSource::Gamersky;
    const auto categories = foldedCategories(data);
    const auto fold = [&](const auto& shownAtGamersky, std::vector<bool>& shown) {
        if (alone) shown.assign(shown.size(), false);
        for (size_t gs = 0; gs < categories.size(); ++gs) {
            if (shownAtGamersky(gs)) for (const int mg : categories[gs]) shown[static_cast<size_t>(mg)] = true;
        }
    };
    std::vector<bool> shown;
    for (const auto& c : data.mapgenie.categories) shown.push_back(c.enabled);
    fold([&](size_t i) { return data.gamersky.categories[i].enabled; }, shown);
    for (size_t i = 0; i < shown.size(); ++i) data.mapgenie.categories[i].enabled = shown[i];
    for (auto& p : data.presets) {
        // One with nothing of Gamersky was made for MapGenie
        if (std::find(p.gamersky.begin(), p.gamersky.end(), true) == p.gamersky.end()) continue;
        p.mapgenie.resize(data.mapgenie.categories.size());
        fold([&](size_t i) { return i < p.gamersky.size() && p.gamersky[i]; }, p.mapgenie);
    }
    // The .ini last: until it says MapGenie, all this is done again at the next start
    if (!data.saveFilters(data.filtersPath) || (!data.presets.empty() && !data.savePresets(data.presetsPath))) return false;
    cfg.source = MapSource::MapGenie;
    cfg.save(iniPath);
    vh::log("Gamersky: its filters are MapGenie's now, %zu preset(s) read again", data.presets.size());
    return true;
}

// At the start, once the data and the language are read
inline void foldGamersky(MapDataStore& data, Config& cfg, const std::filesystem::path& iniPath, const std::string& stamp) {
    auto collected = data.progress.collected;
    if (const int folded = foldProgress(data, collected); folded > 0) {
        // Without that copy the source stays too: at MapGenie, what was found would seem lost
        if (!keepBeforeFold(iniPath.parent_path(), "progress.json", stamp)) return;
        data.progress.collected = std::move(collected);
        for (Dataset* ds : {&data.gamersky, &data.mapgenie}) ds->recountCollected(data.progress);
        data.saveProgress();  // not written now: tried again by itself
        vh::log("Gamersky: %d found marker(s) are now their MapGenie ones, %zu found in all", folded, data.progress.collected.size());
    }
    foldFilters(data, cfg, iniPath, stamp);
}

// The notes, places and photos (releves/fiches.json). Both markers have some: MapGenie's first, and both notes.
inline int foldEdits(const MapDataStore& data, MarkerEdits& edits, const std::filesystem::path& baseDir, const std::string& stamp) {
    if (!data.foldGamersky || edits.locked()) return 0;
    std::vector<std::pair<std::string, std::string>> found;
    if (!edits.all().empty()) {
        for (auto& pair : foldedKeys(data)) if (const auto* e = edits.find(pair.first); e && !e->empty()) found.push_back(pair);
    }
    if (found.empty() || !keepBeforeFold(baseDir, std::filesystem::path("releves") / "fiches.json", stamp)) return 0;
    std::sort(found.begin(), found.end());
    for (const auto& [from, to] : found) {
        const MarkerEdit old = *edits.find(from);
        MarkerEdit& now = edits.edit(to);
        if (!now.hasPlace && !now.original) {
            now.hasPlace = old.hasPlace;
            now.byHand = old.byHand;
            now.original = old.original;
            now.x = old.x;
            now.y = old.y;
            now.z = old.z;
            now.survey = old.survey;
        }
        if (now.note.empty()) {
            now.note = old.note;
            now.noteLanguage = old.noteLanguage;
            now.noteDate = old.noteDate;
        } else if (!old.note.empty() && now.note.find(old.note) == std::string::npos) {
            now.note += "\n" + old.note;
        }
        if (now.mainPhoto.empty()) now.mainPhoto = old.mainPhoto;
        edits.edit(from) = {};  // left out of the file
    }
    edits.save();  // not written now: tried again by itself
    vh::log("Gamersky: %zu changed card(s) are now their MapGenie ones", found.size());
    return static_cast<int>(found.size());
}

// The surveys' file is only ever added to: their markers are read as MapGenie's
inline void foldSurveys(const MapDataStore& data, std::vector<SurveyRecord>& records) {
    if (!data.foldGamersky || records.empty()) return;
    const auto keys = foldedKeys(data);
    for (auto& r : records) if (const auto it = keys.find(r.marker); it != keys.end()) r.marker = it->second;
}

}  // namespace lmap
