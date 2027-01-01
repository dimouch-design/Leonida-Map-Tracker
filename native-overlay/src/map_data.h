#pragma once
#include <cstdint>
#include <filesystem>
#include <mutex>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>
#include "config.h"
#include "marker_edits.h"

namespace lmap {

struct IconRect {
    int x = 0, y = 0, w = 0, h = 0;
    bool valid() const { return w > 0 && h > 0; }
};

struct Category {
    int id = 0;
    int groupIndex = 0;
    MapSource source = MapSource::Gamersky;
    std::string name;
    std::wstring wname;
    std::wstring wnameLocal;  // name in the interface language (markers.<code>.json), empty: wname
    const std::wstring& displayName() const { return wnameLocal.empty() ? wname : wnameLocal; }
    uint32_t rgb = 0x38E8FF;
    IconRect iconRect;
    IconRect ownRect;  // in the mod's own atlas (data/arcade_icons.txt), not valid: the source's icon
    bool enabled = false;
    int totalCount = 0;
    int collectedCount = 0;
    std::string nativeIcon;  // shared by categories using the same atlas cell
};

struct CategoryGroup {
    int id = 0;
    MapSource source = MapSource::Gamersky;
    std::string name;
    std::wstring wname;
    std::wstring wnameLocal;  // name in the interface language (markers.<code>.json), empty: wname
    const std::wstring& displayName() const { return wnameLocal.empty() ? wname : wnameLocal; }
    uint32_t rgb = 0x38E8FF;
    bool expanded = false;
    std::vector<int> categoryIndices;  // indices into Dataset::categories
};

struct RegionLabel {
    std::string name;
    std::wstring wname;
    double tx = 0.0;
    double ty = 0.0;
    double wx = 0.0;
    double wy = 0.0;
};

struct Marker {
    int64_t id = 0;
    MapSource source = MapSource::Gamersky;
    int catId = 0;
    int catIndex = -1;     // index into Dataset::categories
    int district = -1;     // index into MapDataStore::districts; only MapGenie's markers of the 100% have one
    std::string progressKey;
    std::string title;
    std::wstring wtitle;
    std::wstring wtitleLocal;  // texts in the interface language (markers.<code>.json), empty: the data's
    std::string titleLower;
    std::string desc;
    std::wstring wdesc;
    std::wstring wdescLocal;
    bool hideData = false;  // wdescLocal stands even when empty: the data's text is in another language
    double tx = 0.0;       // normalized [0,1] in z=8 tile (127,127)
    double ty = 0.0;
    double wx = 0.0;       // calibrated game world coords
    double wy = 0.0;
    float wz = 0.0f;       // baked 3D ground/rooftop or exact engine 3D elevation when hasWz is true
    bool hasWz = false;
    bool exact3d = false;         // wx, wy, wz are exact engine/RPF 3D world coords
    bool runtimeRefined = false;  // refined in memory during this session by Path-3 runtime native auto-correction
    double ox = 0.0, oy = 0.0;  // the data's own place; wx, wy are the corrected one when moved
    bool moved = false;
    float oz = 0.0f;            // moved: the height the player stood at there
    std::wstring wnoteOwn;      // the player's own note, shown in place of the guide's text
    // Mirror of ProgressStore::isCollected(progressKey), kept in sync at every
    // progress mutation (load, toggleCollected, markCollectedKeys,
    // recountCollected) so per-frame render paths never hash the key string.
    bool collectedCached = false;
    // The player asked for its exact spot (the card's button): no search circle for it this session
    bool revealed = false;
    // A robbery place the game keeps closed now (place_state.h), and when it opens again on the game's clock, -1: not known
    bool closedNow = false;
    int reopenMinute = -1;

    const std::wstring& displayTitle() const { return wtitleLocal.empty() ? wtitle : wtitleLocal; }
    // "<translated> (<English>)", as the Arabic titles: the length of the translated part, 0 for any other title
    size_t translatedPart() const {
        const std::wstring both = L" (" + wtitle + L")";
        return !wtitle.empty() && wtitleLocal.size() > both.size() && wtitleLocal.ends_with(both) ? wtitleLocal.size() - both.size() : 0;
    }
    const std::wstring& displayDescription() const { return !wnoteOwn.empty() ? wnoteOwn : guideText(); }
    const std::wstring& guideText() const { return wdescLocal.empty() && !hideData ? wdesc : wdescLocal; }
};

struct Dataset {
    static constexpr int kGridN = 64;
    MapSource source = MapSource::Gamersky;
    bool loaded = false;
    std::vector<CategoryGroup> groups;
    std::vector<Category> categories;
    std::unordered_map<int, int> catIdToIndex;
    std::vector<RegionLabel> regions;
    std::vector<Marker> markers;
    std::vector<int> grid[kGridN * kGridN];

    // World-space grid over marker wx/wy, built once at load. The native map
    // renders in world coordinates, so its per-frame culling queries this
    // grid instead of scanning every marker (the tx/ty grid above serves
    // tile-space queries).
    static constexpr double kWorldCellMeters = 512.0;
    double worldGridMinX = 0.0;
    double worldGridMinY = 0.0;
    int worldGridW = 0;
    int worldGridH = 0;
    std::vector<std::vector<int>> worldGrid;

    bool loadFromJson(const std::filesystem::path& path, MapSource src, const ProgressStore& progress);
    void applyPresetCoreCollectibles();
    void setAllCategories(bool enabled);
    void toggleGroup(int groupIdx);
    void recountCollected(const ProgressStore& progress);
    void queryRect(double minTx, double minTy, double maxTx, double maxTy, std::vector<int>& outIndices) const;
    void buildWorldGrid();
    void queryWorldRect(double minWx, double minWy, double maxWx, double maxWy, std::vector<int>& outIndices) const;
};

struct MarkerRef {
    MapSource source = MapSource::Gamersky;
    int index = -1;
    bool valid() const { return index >= 0; }
    bool operator==(const MarkerRef& o) const { return source == o.source && index == o.index; }
    bool operator!=(const MarkerRef& o) const { return !(*this == o); }
};

class MapDataStore {
public:
    Dataset gamersky;
    Dataset mapgenie;
    ProgressStore progress;
    uint64_t collectionRevision = 0;  // also tracks same-count restores and merges
    std::filesystem::path progressPath;
    std::filesystem::path filtersPath;  // baseDir/filters.txt, the categories shown on the map
    // Anti-spoiler (Config::searchCircleM, copied here by the overlay): an uncollected marker that is not revealed
    // is shown at the centre of a circle of this radius that holds it. Everything the player sees of a marker's
    // place (the map, the minimap, routes, tours, distances) goes through shownPos; 0 = the exact spot.
    int searchCircleM = 0;
    // Every language but Chinese: what was done with Gamersky's markers goes to MapGenie's (gamersky_fold.h)
    bool foldGamersky = false;
    bool vague(const Marker& m) const { return searchCircleM > 0 && !m.collectedCached && !m.revealed; }
    void shownPos(const Marker& m, double& wx, double& wy) const;
    // Shows this marker's exact spot from now on (this session); false when it is not one shown in a circle
    bool reveal(const MarkerRef& ref);

    bool loadAll(const std::filesystem::path& baseDir);
    // Recomputes non-surveyed marker/region world coords from normalized tile (tx, ty) when cal != DEFAULT_CAL.
    void applyCalibration(const Calibration& cal);

    // The player's own changes (marker_edits.h) over the data: all of them, or one marker's. False: no such marker
    static constexpr double kMaxMoveM = 2000.0;  // farther: a file changed by hand, or damaged
    void applyEdits(const MarkerEdits& edits);
    bool applyEdit(const std::string& key, const MarkerEdit* edit);
    MarkerRef refOf(const std::string& key) const;
    // The places closed now and the minute each opens again, in place of those told before
    void setClosed(const std::vector<std::pair<std::string, int>>& places);
    const std::vector<MarkerRef>& closedMarkers() const { return m_closed; }

    struct RuntimeRefineResult {
        bool updated = false;
        std::string progressKey;
        std::string twinKey;
        double dxy = 0.0;
        double dz = 0.0;
    };
    // Updates a non-surveyed marker in memory to a runtime-refined 3D position, recomputes DEFAULT_CAL (tx, ty)
    // and spatial grids, and mirrors to any consistent gs <-> mg twin within maxTwinGapM.
    RuntimeRefineResult applyRuntimeRefinement(const std::string& key, double wx, double wy, float wz,
                                               double maxTwinGapM = 45.0);

    // The districts of the progress by district (data/districts.txt): each groups places of MapGenie, and a
    // marker counted in the game's 100% belongs to the one of the nearest place.
    struct District {
        std::string name;
        std::wstring wname;
        std::wstring wnameLocal;  // name in the interface language, empty: wname
        const std::wstring& displayName() const { return wnameLocal.empty() ? wname : wnameLocal; }
        std::vector<int> markers;    // indices into mapgenie.markers
        double wx = 0.0, wy = 0.0;   // the middle of them, where its name goes on the map
    };
    std::vector<District> districts;
    int districtFilter = -1;  // only this district's markers are shown and routed to, -1: all
    // False when the file is missing or names no district: there is then no progress by district.
    bool loadDistricts(const std::filesystem::path& path);
    // Whether the filters show this marker (its category, and the district chosen), found or not
    bool shown(const Dataset& ds, const Marker& m) const {
        return m.catIndex >= 0 && m.catIndex < static_cast<int>(ds.categories.size()) &&
               ds.categories[m.catIndex].enabled && inDistrict(m);
    }
    bool inDistrict(const Marker& m) const { return districtFilter < 0 || m.district == districtFilter; }
    // The markers of a category, and the found ones, in the district chosen (everywhere without one)
    void categoryCounts(MapSource source, int catIndex, int& outCollected, int& outTotal) const;

    // The mod's own icons: "<mg|gs> <category id> <x> <y> <w> <h>" per line, places in
    // icons/arcade_atlas.png. Lines that make no sense are skipped. Returns the categories served.
    int loadOwnIcons(const std::filesystem::path& path);
    // Category filters of both sources, one line "<source>\t<0|1>\t<group>\t<category>" (UTF-8,
    // English/original names). Loading applies only the categories found in the file: the others
    // keep their current state (the default preset). false when the file is missing or unreadable.
    bool loadFilters(const std::filesystem::path& path);
    bool saveFilters(const std::filesystem::path& path) const;

    // The user's own filter presets: the shown categories of both sources under a name
    // (presets.txt: a "preset\t<name>" line, then one "<source>\t<group>\t<category>" per shown one).
    // Applying one hides every category it does not name.
    struct FilterPreset {
        std::wstring name;
        std::vector<bool> gamersky;         // shown, by category index
        std::vector<bool> mapgenie;
        std::vector<std::string> unknown;   // categories this version does not have, written back
    };
    enum class PresetStored { Added, Replaced, Full, Invalid };
    static constexpr size_t kMaxPresets = 8;
    static constexpr size_t kMaxPresetName = 20;
    std::vector<FilterPreset> presets;
    std::filesystem::path presetsPath;  // baseDir/presets.txt

    bool loadPresets(const std::filesystem::path& path);
    bool savePresets(const std::filesystem::path& path) const;
    // One of the two is held by another program: not read, never written over
    bool filtersHeld() const { return m_filtersLocked || m_presetsLocked; }
    // Keeps the current filters under this name; the same name (whatever its case) is replaced.
    PresetStored storePreset(const std::wstring& name);
    bool applyPreset(int idx);
    bool removePreset(int idx);
    bool presetShown(int idx) const;  // the current filters are exactly this preset
    // Texts of the markers in another language, from dataDir/markers.<code>.json: MapGenie's, and
    // Gamersky's under "gamersky" when the file has them, else those of the same object at MapGenie, else English.
    // Clears the previous language first; false when the file is missing or unreadable.
    bool applyMarkerLanguage(const std::filesystem::path& dataDir, const std::string& code);
    // data/gamersky_links.txt, "<Gamersky id> <MapGenie id>" per line: the same object in both sources. How many were read.
    int loadGamerskyLinks(const std::filesystem::path& path);
    std::vector<std::pair<int, int>> gamerskyLinks;  // index in gamersky.markers -> index in mapgenie.markers
    // data/same_objects.txt, MapGenie ids: the places of one and the same object, a group per line. How many groups.
    int loadSameObjects(const std::filesystem::path& path);
    std::vector<std::vector<std::string>> sameObjects;  // their progress keys
    // What is ticked at one place is at the others: the groups of same_objects.txt and, in Chinese
    // (foldGamersky == false), the linked "gs:" <-> "mg:" pairs.
    int syncTwins(bool saveToDisk = true);
    // MapGenie's marker of that category nearest to a place, ticked or not; empty: none within MAXDIST metres
    std::string nearestKeyOfCategory(int catId, double wx, double wy, double maxDist) const;
    bool toggleCollected(const MarkerRef& ref);
    // Something to tell the player about progress.json, once
    enum class ProgressNotice { None, Recovered, Restored, Lost, NotSaved };
    // The text told to the player; the first two take the number of markers
    static const char* progressNoticeKey(ProgressNotice n) {
        switch (n) {
            case ProgressNotice::Recovered: return "progress_file.recovered";
            case ProgressNotice::Restored:  return "progress_file.restored";
            case ProgressNotice::Lost:      return "progress_file.lost";
            case ProgressNotice::NotSaved:  return "progress_file.not_saved";
            default:                        return nullptr;
        }
    }
    ProgressNotice progressNotice = ProgressNotice::None;
    int progressRecovered = 0;
    bool saveProgress(int tries = 6);
    // Goes back to a copy (ProgressStore::restore), markers and counts included
    bool restoreProgress(const ProgressCopy& copy, const std::string& stamp);
    // Resync to the loaded save (#26): unticks these markers. The progress as it was is kept first, as before
    // a restoration, so the player can go back to it. Returns how many were unticked, -1 if nothing could be written.
    int resyncProgress(const std::vector<std::string>& untick, const std::string& stamp);
    // Called every few seconds: writes what an earlier save could not
    void retryProgressSave();
    bool isCollected(const MarkerRef& ref) const;
    // Among these progress keys, the uncollected marker nearest to (wx, wy) within maxDist metres;
    // empty if none. outDist receives its distance.
    std::string nearestUncollectedKey(const std::vector<std::string>& keys, double wx, double wy,
                                      double maxDist, double* outDist = nullptr);
    // The marker shown from that source nearest to (wx, wy) within maxDist metres, collected or not
    MarkerRef nearestMarker(MapSource source, double wx, double wy, double maxDist) const;
    // The same along a path: the uncollected marker nearest to any of its points (a base jump is
    // reported at the landing, its marker is the take-off). Empty path or nothing in range: empty.
    std::string nearestUncollectedKeyAlong(const std::vector<std::string>& keys,
                                           const std::vector<std::pair<double, double>>& path,
                                           double maxDist, double* outDist = nullptr);
    // Collected or not, the marker nearest to any point of the path, among those within maxFromPlayer
    // metres of where the player is now (a towed ATM can be towed again: its neighbour must not be taken).
    std::string nearestKeyAlong(const std::vector<std::string>& keys, const std::vector<std::pair<double, double>>& path,
                                double wx, double wy, double maxFromPlayer, double maxDist, double* outDist = nullptr);
    // Uncollected markers of the enabled categories of the active source within maxDist metres
    // of (wx, wy), nearest first, at most maxCount.
    struct NearbyMarker {
        std::string progressKey;
        double wx = 0.0;
        double wy = 0.0;
        double dist = 0.0;
        const Category* category = nullptr;
        const CategoryGroup* group = nullptr;
        bool vague = false;  // wx, wy are the centre of its search circle (searchCircleM)
        std::string title;   // its name as the card shows it, UTF-8
        bool collected = false;
        float wz = 0.0f;     // marker's baked/exact/runtime-refined 3D elevation
        bool hasWz = false;
        bool exact3d = false;
    };
    void nearestUncollected(MapSource activeSource, double wx, double wy, double maxDist,
                            size_t maxCount, std::vector<NearbyMarker>& out) const;
    // Keep completed pins registered for live undo/hide. Uncollected pins get slots first.
    void worldBlips(MapSource activeSource, double wx, double wy, std::vector<NearbyMarker>& out,
                    bool includeCollected = false) const;
    // The uncollected marker nearest to (wx, wy) for a route: among the enabled categories of the active
    // source, or only in one category (onlySource and onlyCat, any category with onlyCat -1, enabled or not),
    // never `skip`. Not valid when there is none. outDist receives its distance. From the places the player is
    // shown (search circles' centres), or from the exact spots with `exact` (ticking what the player stands on).
    MarkerRef nearestUncollectedRef(MapSource activeSource, double wx, double wy, MapSource onlySource, int onlyCat,
                                    const MarkerRef& skip = {}, double* outDist = nullptr, bool exact = false) const;
    // Every uncollected marker the same choice gives (for a tour), in no particular order.
    void uncollectedRefs(MapSource activeSource, MapSource onlySource, int onlyCat, std::vector<MarkerRef>& out) const;
    // Add-only: marks the markers owning these progress keys, never unmarks. Returns how many were new.
    int markCollectedKeys(const std::vector<std::string>& keys, bool saveToDisk = true);

    const Dataset& datasetFor(MapSource src) const {
        return src == MapSource::MapGenie ? mapgenie : gamersky;
    }
    Dataset& datasetFor(MapSource src) {
        return src == MapSource::MapGenie ? mapgenie : gamersky;
    }

    const Marker* getMarker(const MarkerRef& ref) const;
    const Category* getCategory(const MarkerRef& ref) const;

    void search(MapSource activeSource, const std::string& utf8Query,
                double playerWx, double playerWy, bool hideCollected,
                std::vector<MarkerRef>& outResults, size_t maxResults = 120,
                const std::wstring& locale = L"") const;

    void totalsFor(MapSource activeSource, int& outCollected, int& outTotal) const;

    // One row per category group of the active source for the on-map collection tracker,
    // counting only its enabled categories: started groups first, then untouched, completed last.
    struct TrackerEntry {
        MapSource source = MapSource::Gamersky;
        int groupIdx = -1;
        int catIdx = -1;      // first enabled category of the group, used for the row icon
        int collected = 0;
        int total = 0;
    };
    void trackerEntries(MapSource activeSource, std::vector<TrackerEntry>& out,
                        int& outCollected, int& outTotal) const;

    static std::wstring utf8ToWide(const std::string& s);
    static std::string wideToUtf8(const std::wstring& w);
    // A path as UTF-8 text, for the log: never throws (wstring() can, on Linux, for a name beyond ASCII)
    static std::string pathToUtf8(const std::filesystem::path& p) {
        const auto text = p.u8string();
        return std::string(text.begin(), text.end());
    }
    static std::string toLowerAscii(const std::string& s);

private:
    void selectBlips(MapSource activeSource, double wx, double wy, double maxDist, size_t maxCount,
                     std::vector<NearbyMarker>& out, bool includeCollected) const;
    mutable std::mutex m_saveMtx;
    bool m_progressUnsaved = false;
    int m_saveFailures = 0;
    bool m_presetsLocked = false;
    bool m_filtersLocked = false;
    std::vector<std::string> m_otherFilterLines;  // filters.txt lines of categories not loaded, written back as read
    static bool setEdit(Marker& m, const MarkerEdit* edit);  // true: its place changed
    void applyDistrictLanguage(const std::string& code);
    std::string m_markerLangCode;
    std::vector<MarkerRef> m_closed;
    std::unordered_map<std::string, std::wstring> m_districtNames;  // "districts" of markers.<code>.json
    mutable std::unordered_map<std::string, MarkerRef> m_keyIndex;  // built on first use
    mutable std::unordered_map<std::string, std::vector<std::string>> m_twinKeys;
    mutable bool m_twinIndexBuilt = false;
    bool m_twinSyncActive = false;
    bool gamerskyMirrored() const { return m_twinSyncActive && !foldGamersky && !gamerskyLinks.empty(); }
    bool mirrorTwinsEnabled() const { return gamerskyMirrored() || !sameObjects.empty(); }
    void ensureKeyIndex() const;
    void ensureTwinIndex() const;
    bool setKeyCollected(const std::string& key, bool wantCollected);
};

}  // namespace lmap
