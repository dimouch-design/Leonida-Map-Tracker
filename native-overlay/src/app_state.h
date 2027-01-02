#pragma once
#include <windows.h>
#include <d2d1_1.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <limits>
#include <optional>
#include <unordered_map>
#include <unordered_set>
#include <string>
#include <vector>
#include "blip_text.h"
#include "config.h"
#include "delay_keys.h"
#include "game_progress.h"
#include "play_board.h"
#include "menu_tiles.h"
#include "map_data.h"
#include "survey_index.h"
#include "text_box.h"
#include "minimap_cam.h"
#include "native_map_cam.h"
#include "pad_menu.h"
#include "pause_map_mask.h"
#include "pause_pin_selection.h"
#include "shared_state.h"
#include "ui_strings.h"

namespace lmap {

// Unified 3D elevation resolution for pause-map projection and native blip creation:
// 1. Interior pause-map floor plan flattens to fallbackZ (zPlane, matching RVA 0x022C82C0); flat override uses flatZ.
// 2. Surveyed/player-placed markers (m.moved && !vagueSpot) use exact m.oz.
// 3. Exact engine 3D markers (m.exact3d && m.hasWz && !vagueSpot) use exact m.wz directly, preserving
//    multi-story indoor floors (+148 m), mid-air knife flights (+145 m), parking decks, and seafloor (-105 m).
// 4. Exterior live MapHeightGrid (mapCam + 0x280): uses baked m.wz when it marks an elevated rooftop/bridge
//    significantly above terrain (m.wz > gridZ + 4.0f), otherwise exact pause-map terrain gridZ.
// 5. Fallback when live grid is absent: baked m.wz (from SGGR 8 m navmesh grid), else fallbackZ.
inline float returnElevation(float z, bool known, bool* outKnown) {
    if (outKnown) *outKnown = known;
    return z;
}

inline bool hasMovedSurveyZ(const Marker& m, bool vagueSpot) {
    return !vagueSpot && m.moved && std::isfinite(m.oz);
}

inline bool hasUsableBakedWz(const Marker& m, bool vagueSpot) {
    if (vagueSpot || !m.hasWz || !std::isfinite(m.wz)) return false;
    return m.wz >= -250.0f && m.wz <= 1000.0f;
}

inline bool trySampleLiveTerrainZ(const MapHeightGrid* liveGrid, double wx, double wy, float& outGridZ) {
    if (!liveGrid || !liveGrid->valid) return false;
    return liveGrid->sample(wx, wy, outGridZ) && std::isfinite(outGridZ);
}

inline float resolveMarkerElevation(const Marker& m, bool vagueSpot, double wx, double wy,
                                    const MapHeightGrid* liveGrid, bool inInterior,
                                    bool hasFlatZ, float flatZ, float fallbackZ,
                                    bool* outKnown = nullptr) {
    if (inInterior) return returnElevation(fallbackZ, true, outKnown);
    if (hasFlatZ && std::isfinite(flatZ)) return returnElevation(flatZ, true, outKnown);
    if (hasMovedSurveyZ(m, vagueSpot)) return returnElevation(m.oz, true, outKnown);

    const bool validBaked = hasUsableBakedWz(m, vagueSpot);
    if (m.exact3d && validBaked) return returnElevation(m.wz, true, outKnown);

    float gridZ = 0.0f;
    if (trySampleLiveTerrainZ(liveGrid, wx, wy, gridZ)) {
        const float chosen = (validBaked && m.wz > gridZ + 4.0f) ? m.wz : gridZ;
        return returnElevation(chosen, true, outKnown);
    }
    if (validBaked) return returnElevation(m.wz, true, outKnown);
    return returnElevation(fallbackZ, false, outKnown);
}

enum class MenuTab : int {
    Filters  = 0,  // 分类筛选
    Search   = 1,  // 搜索点位
    Settings = 2,  // 显示与校准
    Progress = 3,  // the game's 100% checklist, by goal or by district, and the statistics
    Home = 4,      // the player's game at a glance: where the menu opens
    Badges = 5,    // the mod's badges
    Stats = 6,     // what the game counts
};

constexpr float kMenuRowH = 31.0f;

struct MenuListRow {
    enum class Kind { Section, Group, Category, SearchResult, SettingItem, ProgressGroup, ProgressItem, District,
                      Title, HomeHero, HomeSession, HomeGoal, HomeStars, HomeWeek, Record, StatsTop, StatsNone, Tile, TileHead, StatItem, Badge,
                      AchievementHead, Achievement, AchievementNone, HomeAchievements };
    Kind kind = Kind::Group;
    MapSource source = MapSource::Gamersky;
    int groupIdx = -1;
    int catIdx = -1;
    int settingId = 0;
    int progressIdx = -1;  // group or line of the 100% checklist, or district
    MarkerRef markerRef{};
    const char* textKey = nullptr;  // Title
    float h = kMenuRowH;
    float y = 0.0f;  // from the top of the list, set by layoutMenuRows
};

struct HitButton {
    int id = 0;
    D2D1_RECT_F rect{};
};

enum ButtonId : int {
    BTN_NONE = 0,
    BTN_CLOSE_MENU = 1,
    BTN_TAB_FILTERS = 2,
    BTN_TAB_SEARCH = 3,
    BTN_TAB_SETTINGS = 4,
    BTN_LANG_TOGGLE = 5,
    BTN_TAB_PROGRESS = 6,

    // Source & filter presets
    BTN_SRC_GAMERSKY = 10,
    BTN_SRC_MAPGENIE = 11,
    BTN_SRC_BOTH = 12,
    BTN_PRESET_CORE = 13,
    BTN_PRESET_ALL = 14,
    BTN_PRESET_NONE = 15,
    BTN_HIDE_COLLECTED = 16,
    BTN_PRESET_PROGRESS = 17,

    // The 100% tab: its two views, and a tour of the district chosen
    BTN_PROGRESS_GOALS = 18,
    BTN_PROGRESS_DISTRICTS = 19,
    BTN_DISTRICT_TOUR = 27,

    // Search
    BTN_SEARCH_BOX = 20,
    BTN_SEARCH_CLEAR = 21,
    BTN_QUICK_TAG_0 = 22,
    BTN_QUICK_TAG_1 = 23,
    BTN_QUICK_TAG_2 = 24,
    BTN_QUICK_TAG_3 = 25,
    BTN_QUICK_TAG_4 = 26,

    // Detail card actions
    BTN_DETAIL_COLLECT = 30,
    BTN_DETAIL_TELEPORT = 31,
    BTN_DETAIL_UNPIN = 32,
    BTN_DETAIL_ALIGN_PLAYER = 33,
    BTN_DETAIL_ROUTE = 34,
    BTN_DETAIL_TOUR = 35,
    // Its pictures, place and note (surveys, marker_edits.h)
    BTN_PHOTO_PREV = 210,
    BTN_PHOTO_NEXT = 211,
    BTN_PHOTO_MAIN = 212,
    BTN_PHOTO_DELETE = 213,  // twice
    BTN_PLACE_HERE = 214,
    BTN_PLACE_ORIGINAL = 215,
    BTN_NOTE_EDIT = 216,
    BTN_NOTE_SAVE = 217,
    BTN_NOTE_CANCEL = 218,
    BTN_NOTE_ORIGINAL = 219,
    BTN_NOTE_BOX = 220,
    BTN_PHOTO_SHARE = 221,
    BTN_DETAIL_REVEAL = 36,  // the exact spot of a marker shown in a search circle

    // Settings items (clickable + keyboard adjustable)
    SET_OVERLAY_ENABLED = 40,
    SET_PAUSE_MAP_RENDERER = 161,
    SET_PAUSE_MAP_OVERFLOW = 162,
    SET_DETAIL_ON_HOVER = 41,
    SET_HIDE_COLLECTED = 42,
    SET_SHOW_BANNER = 43,
    SET_SHOW_NEARBY_HUD = 44,
    SET_ICON_SCALE = 45,
    SET_OVERLAY_OPACITY = 46,
    SET_SYNC_DELAY_MINUS = 47,
    SET_SYNC_DELAY_PLUS = 48,
    SET_OFFSET_X_MINUS = 49,
    SET_OFFSET_X_PLUS = 50,
    SET_OFFSET_Y_MINUS = 51,
    SET_OFFSET_Y_PLUS = 52,
    SET_OFFSET_RESET = 53,
    SET_UI_LANGUAGE = 54,
    SET_SHOW_TRACKER = 55,
    SET_TRACKER_CORNER = 56,
    SET_GAME_SYNC = 57,
    SET_MINIMAP_BLIPS = 58,
    SET_AUTO_SYNC = 59,
    SET_COLLECT_SOUND = 60,
    SET_BADGE_NOTICE = 1006,
    SET_ACHIEVEMENT_NOTICE = 1009,
    SET_SURVEYS = 79,         // a picture and the position of each object taken (survey_desk.h)
    SET_UPDATE_CHECK = 61,
    SET_SETUP_GUIDE = 62,
    SET_PAD_MENU = 69,      // the controller menu while playing, and its shortcut
    SET_KEY_0 = 170,  // one for each KeyAction
    SET_KEYS_RESET = 179,
    BTN_THEME_0 = 180,  // one for each icon style
    SET_ICON_STYLE = 63,
    SET_ICON_SET = 68,      // the icons, apart from the theme
    SET_UI_SCALE = 64,
    SET_PIN_REST = 65,
    SET_SEARCH_CIRCLE = 74,  // anti-spoiler: uncollected markers as a circle that holds them
    SET_RESTORE = 76,         // opens the list of the progress's copies
    SET_RESTORE_NOTE = 77,    // a line of text under them
    SET_RESYNC = 78,          // unticks what the game does not say is found in the loaded save (#26)
    SET_RESTORE_COPY_0 = 190,  // one for each copy listed (kMaxCopies)
    SET_SHOW_DISTRICTS = 75,  // the districts' names and progress on the map
    SET_MINIMAP_SIZE = 67,  // the game's minimap size, for the mod's icons on it
    SET_MINIMAP_MODE = 66,  // game blips, the mod's icons or nothing on the minimap  // delay before the pins fade under a resting pointer  // size of the menu, card, tracker and messages

    // Own filter presets (MapDataStore::kMaxPresets of each)
    BTN_USER_PRESET_ADD = 70,
    BTN_USER_PRESET_NAME = 71,
    BTN_USER_PRESET_OK = 72,
    BTN_USER_PRESET_CANCEL = 73,
    BTN_USER_PRESET_0 = 80,
    BTN_USER_PRESET_DEL_0 = 100,

    // Setup guide (setup_guide.h)
    BTN_SETUP_NEXT = 120,
    BTN_SETUP_BACK = 121,
    BTN_SETUP_CLOSE = 122,
    BTN_SETUP_NAME = 123,
    BTN_SETUP_CHOICE_0 = 130,
    BTN_SETUP_CHOICE_LAST = 159,

    BTN_OPEN_RELEASE_PAGE = 160,

    // The pages of the menu since 1.55
    BTN_TAB_HOME = 1000,
    BTN_TAB_BADGES = 1001,
    BTN_TAB_STATS = 1002,
    BTN_STATS_ALL = 1007,       // the whole save, or since the game was started
    BTN_STATS_SESSION = 1008,
    BTN_HOME_BADGE = 1003,
    BTN_TILE_BACK = 1004,
    BTN_TILE_ONLY = 1005,
    BTN_HOME_GOAL_0 = 1010,     // kHomeGoals of them
    BTN_HOME_STAR_0 = 1015,     // two
    BTN_BADGE_FAMILY_0 = 1020,  // kBadgeFamilies of them
    BTN_BADGES_GAME = 1030,     // the game's achievements, or the mod's badges
    BTN_BADGES_MOD = 1031,
    BTN_HOME_ACHIEVEMENT_0 = 1032,  // two
    BTN_TILE_0 = 1040,          // one per tile, then "others"
    BTN_TILE_OPEN_0 = 1060,
    BTN_LINE_0 = 1100,          // a line of the checklist: its markers alone, then back
    BTN_LINE_GO_0 = 1150,       // and the way to the nearest of them
    BTN_DISTRICT_0 = 1200,
    BTN_ACHIEVEMENT_0 = 1300,     // + its number: a secret one shown
    BTN_ACHIEVEMENT_GO_0 = 1360,  // + its number: the way to the nearest place
};

// The letters of `part` somewhere in `text`, whatever their case and accents
inline bool containsNoCase(const std::wstring& text, const std::wstring& part, const std::wstring& locale) {
    return !part.empty() && FindNLSStringEx(locale.c_str(), FIND_FROMSTART | NORM_IGNORECASE | NORM_IGNORENONSPACE,
                                            text.c_str(), static_cast<int>(text.size()), part.c_str(), static_cast<int>(part.size()),
                                            nullptr, nullptr, nullptr, 0) >= 0;
}

struct ProjectedPin {
    MarkerRef ref{};
    float sx = 0.0f;
    float sy = 0.0f;
    bool collected = false;
};

struct OverlayAppState {
    std::filesystem::path baseDir;
    std::filesystem::path iniPath;
    Config cfg;
    Translations texts;  // interface texts of cfg.uiLanguage over the built-in English
    MapDataStore data;
    MarkerEdits edits;    // what the player changed of the markers, over the data
    SurveyIndex surveys;

    // The pictures of the card shown
    struct Card {
        std::string key;
        std::vector<std::string> photos;
        int index = 0;
        std::string deleteArmed;  // the picture the button was pressed for once
        bool shipped = false;     // the mod's own picture (data/photos): not the player's to delete
    };
    Card card;
    std::unordered_set<std::string> badPhotos;  // gone or damaged: not shown again this session
    std::string photoToDelete;  // asked by the card, done by SurveyDesk
    std::unordered_set<std::string> shippedPhotos;  // data/photos/<MapGenie id>.jpg (scripts/make_card_photos.py)
    size_t loadShippedPhotos() {
        shippedPhotos.clear();
#ifdef _MSC_VER  // PengVIn: pictures cannot be read there (decodePhoto), an empty frame would show
        std::error_code ec;
        for (std::filesystem::directory_iterator it(baseDir / "data" / "photos", ec), end; !ec && it != end; it.increment(ec)) {
            if (it->path().extension() == ".jpg") shippedPhotos.insert(it->path().filename().string());
        }
#endif
        return shippedPhotos.size();
    }
    // Where "Share" puts the player's pictures, named as assets/data/photos wants them (PHOTOS.md). Nothing is sent.
    static constexpr const char* kShareFolder = "photos-to-share";
    // The file the picture on the card becomes there; empty: not one of his own, or not a marker of MapGenie
    std::string shareName() const {
        const Marker* m = card.shipped || card.photos.empty() ? nullptr : data.getMarker(data.refOf(card.key));
        return m && m->source == MapSource::MapGenie ? std::to_string(m->id) + ".jpg" : std::string();
    }
    std::filesystem::path cardPhotoFile(const std::string& name) const {
        return card.shipped ? baseDir / "data" / "photos" / name : baseDir / "releves" / "photos" / name;
    }
    void refreshCard(const Marker& m) {
        if (card.key != m.progressKey) card = Card{m.progressKey, {}, 0, {}, false};
        const MarkerEdit* e = edits.find(m.progressKey);
        card.photos = surveys.photos(m.progressKey, e ? e->mainPhoto : std::string{});
        std::erase_if(card.photos, [this](const std::string& p) { return badPhotos.count(p) != 0; });
        // The player has none: the one delivered with the mod
        card.shipped = false;
        if (card.photos.empty() && m.source == MapSource::MapGenie) {
            const std::string name = std::to_string(m.id) + ".jpg";
            if (shippedPhotos.count(name) != 0 && badPhotos.count(name) == 0) {
                card.photos.push_back(name);
                card.shipped = true;
            }
        }
        card.index = std::clamp(card.index, 0, std::max(0, static_cast<int>(card.photos.size()) - 1));
        if (card.photos.empty() || card.photos[static_cast<size_t>(card.index)] != card.deleteArmed) card.deleteArmed.clear();
    }

    // The note being written, on the card of the pinned marker
    bool noteEditing = false;
    bool noteLeaveAsked = false;
    std::string noteKey;
    std::wstring noteBefore;
    TextBox note;
    float noteScroll = 0.0f;
    size_t noteAbove = 0, noteBelow = 0;  // the caret one shown line up and down, worked out as it is drawn
    bool noteLines = false;               // those two are known
    bool noteClicked = false;             // a click in the box, turned into a caret as it is drawn
    float noteClickX = 0.0f, noteClickY = 0.0f;
    std::unordered_map<std::string, std::wstring> noteDrafts;  // left by the menu closing, not by the player
    void leaveNote(bool keepDraft) {
        if (!noteEditing) return;
        noteEditing = false;
        if (keepDraft && note.text() != noteBefore) noteDrafts[noteKey] = note.text();
        else noteDrafts.erase(noteKey);
    }

    // Live native world map camera snapshot (updated at display refresh rate)
    NativeMapSnapshot nativeMap;
    const MapHeightGrid* liveHeightGrid = nullptr;
    PauseMapMask mapMask;
    bool mapMaskChanged = false;
    void updatePauseMask(float w, float h, bool expanded, const MapPanels& panels = {}) {
        mapMask = PauseMapMask::layout(w, h, expanded, panels);
        mapMaskChanged = true;
    }
    int autoSyncDelayMs = 40;  // measured delay, never written over the player's own setting

    int syncDelayMs() const { return cfg.autoSync ? autoSyncDelayMs : cfg.syncDelayMs; }

    // Viewport geometry (DIPs)
    float viewW = 1920.0f;
    float viewH = 1080.0f;
    D2D1_RECT_F menuRect{};
    D2D1_RECT_F listRect{};
    D2D1_RECT_F detailRect{};
    D2D1_RECT_F trackerRect{};  // empty when the collection tracker is not drawn this frame
    D2D1_RECT_F nearbyRect{};   // the same for the list of what is near, while playing
    std::vector<HitButton> buttons;

    // Projected pins cached each frame for instant hover picking
    std::vector<ProjectedPin> visiblePins;
    // Where the game draws a blip for one of the mod's markers: world x, y (with offsetWx/Wy). On its 3D map the
    // game lifts a blip to the height of what stands there, off the mod's pin (pickRaisedSpot).
    std::vector<std::pair<double, double>> gameBlipSpots;
    std::vector<float> gameBlipSpotZs;
    std::vector<uint64_t> gameBlipSpotIds;
    std::unordered_map<uint64_t, float> pauseHeights;  // Game mode: markerId -> its height on the 3D pause map
    std::unordered_map<uint64_t, float> gameBlipTargetZs;  // markerId -> resolved 3D blip Z from last publication
    uint64_t gameBlipRevision = 0;
    std::unordered_set<uint64_t> gamePinIds;
    std::unordered_set<uint64_t> dotPinIds;  // among them, those without a picture (GamePin::dot)
    std::unordered_set<uint64_t> overflowPinIds;
    size_t hiddenByLimit = 0;
    PausePinSelection pauseSelection;
    std::array<std::vector<uint32_t>, 2> pauseIndices;
    MapSource indexedSource{};
    int indexedDistrict = -2;
    uint64_t indexedCollection = 0;
    bool indexedHide = false;
    bool usePauseIndex = false, verifyOwners = true, ownersMatch = false;

    // Dataset order stays fixed while filters change the sorted list of choices.
    void indexPauseChoices() {
        for (const Dataset* ds : {&data.gamersky, &data.mapgenie}) {
            auto& indices = pauseIndices[static_cast<size_t>(ds->source)];
            indices.clear();
            indices.reserve(ds->markers.size());
            for (const auto& m : ds->markers)
                indices.push_back(pauseSelection.indexFor(std::hash<std::string>{}(m.progressKey)));
        }
        indexedCollection = data.collectionRevision;
        indexedSource = cfg.source;
        indexedDistrict = data.districtFilter;
        indexedHide = hidingCollected();
        verifyOwners = true;
    }
    bool indexedViewMatches() const {
        return indexedSource == cfg.source && indexedDistrict == data.districtFilter &&
               indexedCollection == data.collectionRevision && indexedHide == hidingCollected() &&
               pauseSelection.matches(nativeMap, cfg.offsetWx, cfg.offsetWy);
    }
    size_t overflowCount() const {
        if (!cfg.overlayOverflow) return 0;
        return usePauseIndex ? pauseSelection.overflowCount() : overflowPinIds.size();
    }
    // Only the overlay thread reads these arrays. Unpublished or stale owners
    // must use actual game IDs, including while the game is rebuilding the pool.
    bool pauseIndexReady() {
        if (!pauseSelection.limited() || !pauseSelection.capacity() || !indexedViewMatches()) return false;
        if (verifyOwners) {
            ownersMatch = pauseSelection.ownsWinners(gamePinIds);
            verifyOwners = false;
        }
        return ownersMatch;
    }
    void resolvePauseLayers(bool ready, bool ranked, bool pending) {
        const bool previous = usePauseIndex;
        // Count only in-view pins beyond the actual allowance. Waiting pins are drawn while paused.
        hiddenByLimit = ready && !cfg.overlayOverflow && !drawMissingPins ? pauseSelection.overflowCount() : 0;
        waitingPins = ready && pauseSelection.waitingCount() != 0;
        usePauseIndex = ready && !pending && pauseIndexReady();
        if (!usePauseIndex && ready && cfg.overlayOverflow && pauseSelection.overflowCount()) {
            if (ranked || previous || overflowPinIds.empty()) pauseSelection.collectOverflow(overflowPinIds);
        } else if (!overflowPinIds.empty()) overflowPinIds.clear();
    }
    bool liveWorld = false;  // capability only, also enables masks and the renderer setting in Overlay
    bool drawMissingPins = false;
    bool waitingPins = false;
    bool nativePauseMap() const { return liveWorld && cfg.nativeMapPins; }
    bool nativeOnly() const {
        return nativePauseMap() && !drawMissingPins && !waitingPins && !overflowCount();
    }
    // Game mode aligns overflow icons and hit targets with the game's blip pictures.
    // Overlay mode centres pins directly on the projected map coordinates.
    float pausePinLift() const { return nativePauseMap() ? viewH * MapPinView::anchorLift : 0.f; }
    bool projectPausePin(double wx, double wy, double wz, float& sx, float& sy) const {
        if (!nativeMap.projectWorldToDip(wx, wy, wz, viewW, viewH, sx, sy)) return false;
        sy -= pausePinLift();
        return true;
    }
    bool projectPausePin(double wx, double wy, float& sx, float& sy) const {
        return projectPausePin(wx, wy, static_cast<double>(nativeMap.zPlane), sx, sy);
    }
    // Interior floor plans and the flat map: every pin at one height. None: each marker at its own.
    std::optional<float> pausePlane() const {
        if (nativeMap.inInterior) return nativeMap.zPlane;
        if (nativeMap.hasFlatZ && std::isfinite(nativeMap.flatZ)) return nativeMap.flatZ;
        return std::nullopt;
    }
    // Game mode: the game keeps the height it is given while the map moves. Of a marker whose ground is not
    // known, the sea's, never the map's centre: that one changes.
    float pauseMarkerZ(const Marker& m, double wx, double wy) const {
        if (!nativePauseMap()) return resolveMarkerMapZ(m, wx, wy);
        if (const auto plane = pausePlane()) return *plane;
        return resolveMarkerWorldZ(m, wx, wy, nativeMap.heightGrid.get());
    }
    // Once per opening of the map, and when a marker, the offsets or the map's relief change
    void resolvePauseHeights() {
        pauseHeights.clear();
        pauseHeights.reserve(data.gamersky.markers.size() + data.mapgenie.markers.size());
        for (const Dataset* ds : {&data.gamersky, &data.mapgenie}) {
            for (const auto& m : ds->markers) {
                double wx = 0.0, wy = 0.0;
                markerWorldPos(m, wx, wy);
                pauseHeights[std::hash<std::string>{}(m.progressKey)] =
                    resolveMarkerWorldZ(m, wx, wy, nativeMap.heightGrid.get());
            }
        }
        for (size_t i = 0; i < gameBlipSpotIds.size(); ++i) gameBlipSpotZs[i] = gameBlipHeight(gameBlipSpotIds[i]);
        ++gameBlipRevision;
    }
    float gameBlipHeight(uint64_t markerId) const {
        const auto& from = nativePauseMap() && pauseHeights.contains(markerId) ? pauseHeights : gameBlipTargetZs;
        const auto z = from.find(markerId);
        return z != from.end() ? z->second : std::numeric_limits<float>::quiet_NaN();
    }
    // The height the mod's own pin of a published blip is projected at
    double gameBlipSpotZ(int spot) const {
        if (const auto plane = pausePlane()) return *plane;
        const auto i = static_cast<size_t>(spot);
        if (i >= gameBlipSpotZs.size() || !std::isfinite(gameBlipSpotZs[i])) return nativeMap.zPlane;
        return aboveMapSurface(gameBlipSpotZs[i], gameBlipSpots[i].first, gameBlipSpots[i].second);
    }
    bool projectPausePin(const Marker& m, float& sx, float& sy) const {
        double wx = 0.0, wy = 0.0;
        markerWorldPos(m, wx, wy);
        return projectPausePin(wx, wy, pauseMarkerZ(m, wx, wy), sx, sy);
    }
    // The places closed now that the map shows, whoever draws their icon, with where it is on screen
    template<class Fn>
    void eachClosedPin(Fn fn) const {
        if (!nativeMap.active || !cfg.overlayEnabled) return;
        for (const MarkerRef& ref : data.closedMarkers()) {
            const Marker* m = data.getMarker(ref);
            if (!m || (cfg.source != ref.source && cfg.source != MapSource::Both) || data.vague(*m)) continue;
            const Category* cat = data.getCategory(ref);
            if ((cat && !cat->enabled) || !data.inDistrict(*m) || (hidingCollected() && m->collectedCached)) continue;
            const PinLayer layer = pinLayer(*m);
            float sx = 0.0f, sy = 0.0f;
            if (layer == PinLayer::Hidden || !projectPausePin(*m, sx, sy)) continue;
            if (sx < 0.0f || sy < 0.0f || sx > viewW || sy > viewH || mapMask.hidesPin(sx, sy, layer == PinLayer::Game)) continue;
            fn(sx, sy);
        }
    }
    int closedPinsShown() const {
        int shown = 0;
        eachClosedPin([&](float, float) { ++shown; });
        return shown;
    }
    bool liveDrawDistricts = false;
    bool patchGamePins(SharedBridge& bridge, const std::vector<SharedBridge::PinEdit>& updates) {
        const auto count = pauseSelection.capacity();
        if (!usePauseIndex || !ownersMatch || !indexedViewMatches() || updates.empty() ||
            gamePinIds.size() != count || gameBlipSpots.size() != count ||
            gameBlipSpotIds.size() != count || gameBlipSpotZs.size() != count ||
            updates.size() != pauseSelection.entering.size()) return false;
        for (const auto& edit : updates)
            if (!gamePinIds.contains(edit.previous) || gamePinIds.contains(edit.next.markerId)) return false;
        if (!bridge.patchGamePins(updates, count)) return false;
        // The previous set was verified and every entering and leaving ID
        // has been applied once. Preserve the order used by the hit test.
        for (const auto& edit : updates) {
            auto node = gamePinIds.extract(edit.previous);
            node.value() = edit.next.markerId;
            gamePinIds.insert(std::move(node));
            gameBlipSpots[edit.ordinal] = {edit.next.x,edit.next.y};
            gameBlipSpotIds[edit.ordinal] = edit.next.markerId;
            gameBlipSpotZs[edit.ordinal] = gameBlipHeight(edit.next.markerId);
        }
        ++gameBlipRevision;
        verifyOwners = false;
        return true;
    }
    void setGamePins(const std::vector<SharedBridge::GamePin>& pins) {
        ++gameBlipRevision;
        verifyOwners = true;
        gamePinIds.clear();
        dotPinIds.clear();
        gameBlipSpots.clear();
        gameBlipSpotZs.clear();
        gameBlipSpotIds.clear();
        gameBlipSpotIds.reserve(pins.size());
        gamePinIds.reserve(pins.size());
        gameBlipSpots.reserve(pins.size());
        gameBlipSpotZs.reserve(pins.size());
        for (const auto& pin : pins) {
            gamePinIds.insert(pin.markerId);
            if (pin.dot) dotPinIds.insert(pin.markerId);
            gameBlipSpots.emplace_back(pin.x, pin.y);
            gameBlipSpotIds.push_back(pin.markerId);
            gameBlipSpotZs.push_back(gameBlipHeight(pin.markerId));
        }
    }
    // Real game ownership wins during a handoff. A pending native pin is
    // neither an overflow icon nor a clickable target until it is published.
    enum class PinLayer { Hidden, Game, Overlay };
    PinLayer pinLayer(const Marker& m) const {
        const bool managed = nativePauseMap() && !drawMissingPins;
        if (!managed && gamePinIds.empty()) return PinLayer::Overlay;
        const auto id = std::hash<std::string>{}(m.progressKey);
        // Nothing is seen there on the pause map: the mod's icon stays (#42)
        if (gamePinIds.contains(id)) return !managed && dotPinIds.contains(id) ? PinLayer::Overlay : PinLayer::Game;
        if (waitingPins) {
            const auto* p = pauseSelection.point(pauseSelection.indexFor(id));
            if (p && p->waiting) return PinLayer::Overlay;
        }
        if (!managed || (cfg.overlayOverflow && (usePauseIndex ? pauseSelection.overLimit(id)
                                                               : overflowPinIds.contains(id)))) return PinLayer::Overlay;
        return PinLayer::Hidden;
    }
    // The mod's own icon is not drawn for this marker
    bool gameDraws(const Marker& m) const {
        return pinLayer(m) != PinLayer::Overlay;
    }
    // The game has a blip there, its card can open on it: a dot counts too
    bool underGameBlip(const Marker& m) const {
        return gameDraws(m) || (!dotPinIds.empty() && dotPinIds.contains(std::hash<std::string>{}(m.progressKey)));
    }

    // Control Menu & Interaction State (pure Keyboard & Mouse)
    bool menuOpen = false;
    MenuTab activeTab = MenuTab::Home;

    // Setup guide, shown instead of the menu (setup_guide.h)
    bool setupOpen = false;
    bool setupUpdatesOnly = false;
    bool viseFound = false;  // VISE runs the game: the game's blips can show the mod's icons (vise_icons.h)
    bool setupMinimapOnly = false;  // an installation from before 1.29: only the minimap's pages
    bool setupKeepFilters = false;
    int setupStep = 0;
    int setupMarkers = 0;                  // SetupMarkers
    std::vector<bool> setupFiltersBefore;  // categories shown when the guide opened, both sources
    std::wstring setupFilterName;          // first preset made in the guide
    bool setupNaming = false;              // its name has the keyboard
    std::vector<std::pair<std::string, std::wstring>> setupLanguages;  // code, name

    bool unsupportedGame = false;  // another build of the game than the one the mod knows
    std::wstring newerVersion;  // "1.17", empty when this one is the latest or nobody asked

    // Live cursor position in overlay DIPs (tracked even when click-through!)
    float mouseX = 0.0f;
    float mouseY = 0.0f;

    // Marker selection: hovered on native map OR pinned from search/menu
    MarkerRef hoveredMarker{};
    // The pins fade while the pointer rests on the map off them: the game's own card is read there,
    // and the pins, drawn over the game, would cover it. Back as soon as the pointer or the map moves.
    static constexpr float kPinRestAlpha = 0.12f;
    MinimapSnapshot minimapSnap;  // the game's minimap, read while the pause map is closed
    int districtNamesDrawn = 0;    // names the last picture put on the game's map
    int minimapPinsDrawn = 0;      // icons the last picture put on the minimap
    // The minimap shows about 300 m around the player: markers farther than this are not looked at
    static constexpr double kMinimapIconRange = 350.0;
    // Whether a marker to find is near enough for the minimap. Without one the mod's icons draw nothing, and
    // a player on the move need not have the overlay drawn again at every frame. Looked up four times a
    // second, a little farther than the icons go: what the player can cover meanwhile.
    bool minimapNear = true;
    double minimapNearSec = -1.0;
    void refreshMinimapNear(double nowSec, double playerWx, double playerWy) {
        if (minimapNearSec >= 0.0 && nowSec >= minimapNearSec && nowSec < minimapNearSec + 0.25) return;
        minimapNearSec = nowSec;
        data.nearestUncollected(cfg.source, playerWx - cfg.offsetWx, playerWy - cfg.offsetWy, kMinimapIconRange + 50.0, 1, m_minimapNearProbe);
        minimapNear = !m_minimapNearProbe.empty();
    }
    std::vector<MapDataStore::NearbyMarker> m_minimapNearProbe;
    bool gamePaused = false;       // the game's scripts stopped (pause menu): its HUD is hidden
    float pinFade = 1.0f;        // drawn alpha of the pins, times their opacity
    double pointerStillSec = 0.0;
    float stillX = 0.0f, stillY = 0.0f, stillCx = 0.0f, stillCy = 0.0f, stillZoom = 0.0f;
    MarkerRef pinnedMarker{};
    // The marker the mod put the game's destination on (key Route, the card's button), to follow it: when it is
    // found, on to the nearest one left of its category (cfg.routeNext). Not valid: no route of the mod's.
    MarkerRef routeMarker{};
    bool routeWaiting = false;    // asked on the map: put in the game as it closes (SharedBridge::routePending)
    bool routeReplaces = false;   // meanwhile the game still shows the mod's route before that one
    double routeAppliedAt = 0.0;  // the last time it was still waiting
    // The mod has a route: in the game, or on its way there. Its buttons then take it off.
    bool routeOn(const PlayerTelemetry& tel) const {
        return routeMarker.valid() && (tel.waypointActive || routeWaiting);
    }
    double routeWx = 0.0, routeWy = 0.0;
    double routeSetAt = -1.0;  // animTime of the request: the game's destination is read back a little later
    // A tour (Shift + Route key): its stops in order, the one routed to now, and whether the player reached it
    // (then went on: the stop is left behind, found or not, and the route goes to the next).
    std::vector<MarkerRef> tourStops;
    size_t tourIndex = 0;
    bool tourReached = false;
    bool tourActive() const { return !tourStops.empty(); }
    // The controller menu while playing (pad_menu.h): open and its line, as the script thread has them, and the
    // category its route, tour and "found" are about (padCat -1: the filters)
    bool padMenuAvailable = false;
    // On the game's map (map_pad.h): the controller is what moves the selector, so the card shows its buttons;
    // the action of the button being held (1 found, 2 teleport, 0 none) and how far (0..1)
    bool mapPadInUse = false;
    int mapPadHolding = 0;
    float mapPadProgress = 0.0f;
    bool padMenuOpen = false;
    int padMenuRow = 0;
    MapSource padCatSource = MapSource::MapGenie;
    int padCat = -1;
    // The controller menu's lines not shown now (padRowBit): Reveal only while the route goes to a search circle
    uint32_t padHiddenRows(bool waypointActive) const {
        const Marker* m = waypointActive && routeMarker.valid() ? data.getMarker(routeMarker) : nullptr;
        return (m && data.vague(*m) ? 0u : padRowBit(PadRow::Reveal)) | (districtsAvailable() ? 0u : padRowBit(PadRow::District));
    }
    // padCat, or -1 when it is not a category of the source shown (the source changed meanwhile)
    const Category* padCategory() const {
        if (padCat < 0) return nullptr;
        if (cfg.source != MapSource::Both && padCatSource != cfg.source) return nullptr;
        const Dataset& ds = data.datasetFor(padCatSource);
        return padCat < static_cast<int>(ds.categories.size()) ? &ds.categories[padCat] : nullptr;
    }
    float detailScroll = 0.0f;
    float detailMaxScroll = 0.0f;  // what of the card's text does not fit, once drawn

    // Sections of the settings: most used, look, map, keys, game sync, advanced
    static constexpr int kSettingSections = 6;  // the most used ones first
    std::array<bool, kSettingSections> settingsOpen{true, false, false, false, false, false};

    // Menu list scroll
    float listScroll = 0.0f;
    float listMaxScroll = 0.0f;
    int listCursor = 0;
    std::vector<MenuListRow> menuRows;
    float layoutMenuRows() {  // the height of them all
        float y = 0.0f;
        for (auto& row : menuRows) {
            row.y = y;
            y += row.h;
        }
        return y;
    }
    int menuRowAt(float y) const {  // -1: none
        for (size_t i = 0; i < menuRows.size(); ++i) {
            if (y >= menuRows[i].y && y < menuRows[i].y + menuRows[i].h) return static_cast<int>(i);
        }
        return -1;
    }

    // Search state
    std::wstring searchW;
    bool searchFocused = false;
    bool photoAsked = false;  // the photo key was pressed while playing (survey_desk.h)
    bool searchDirty = false;
    std::vector<MarkerRef> searchResults;

    // Own filter presets: the name being typed, and the one whose deletion waits for a second click
    bool presetNaming = false;
    std::wstring presetName;
    int presetDeleteArmed = -1;

    // Going back to a copy of the progress: the list, read when it is opened, and the copy that waits for a
    // second click. The second click of a double one does not count.
    static constexpr int kMaxCopies = 10;
    static constexpr double kRestoreWaitSec = 0.4;
    bool restoreOpen = false;
    std::vector<ProgressCopy> progressCopies;
    int restoreArmed = -1;
    double restoreArmedAt = 0.0;  // on animTime

    // Resync to the loaded save (#26): asked at the first click, done at the second; then the game is read
    // again, which takes a few seconds (resyncWaiting until its answer comes).
    bool resyncArmed = false;
    double resyncArmedAt = 0.0;  // on animTime
    bool resyncWaiting = false;

    void readProgressCopies() {
        progressCopies = ProgressStore::copies(data.progressPath);
        if (progressCopies.size() > static_cast<size_t>(kMaxCopies)) progressCopies.resize(kMaxCopies);
        restoreArmed = -1;
    }
    bool isCurrentProgress(const ProgressCopy& copy) const { return copy.readable && copy.collected == data.progress.collected; }

    // Choosing a key: the KeyAction that waits for one, or -1. The press that answers must do nothing else.
    int keyCapture = -1;
    double keyQuietUntil = 0.0;  // on animTime

    std::wstring actionLabel(KeyAction a) const { return Config::keyLabel(cfg.keyNameOf(a)); }
    // "Teleport Here (G)"
    std::wstring withKey(const wchar_t* text, KeyAction a) const {
        return cfg.key(a) == 0 ? std::wstring(text) : text + (L" (" + actionLabel(a) + L")");
    }
    // The same with Shift before the key (a tour: Shift + Route key)
    std::wstring withShiftKey(const wchar_t* text, const wchar_t* shiftName, KeyAction a) const {
        return cfg.key(a) == 0 ? std::wstring(text) : text + (L" (" + std::wstring(shiftName) + L"+" + actionLabel(a) + L")");
    }

    bool typingText() const {
        return noteEditing || searchFocused || presetNaming || setupNaming || keyCapture >= 0 || animTime < keyQuietUntil;
    }
    void leavePresetEditing() {
        presetNaming = false;
        presetName.clear();
        presetDeleteArmed = -1;
        restoreOpen = false;
        restoreArmed = -1;
        keyCapture = -1;
    }

    // The game's 100% checklist. A click on a line shows only its uncollected markers until the next
    // click on it; the player's filters wait meanwhile and are never written over.
    GameProgress gameProgress;
    int progressFocus = -1;
    std::vector<bool> progressFiltersBefore;  // both sources, by category
    // The same by district: the district chosen is data.districtFilter, a line and a district are never chosen together
    bool progressByDistrict = false;  // the view of the 100% tab
    bool statsSession = false;        // the Stats page: this session rather than the whole save
    // A figure as that page shows it; -1: not known, or nothing to say of a session
    double statShown(StatId id) const {
        if (!statsSession) return board.stats.get(id);
        const StatLine& line = statLine(id);
        if (line.group == StatGroup::Records) return board.recordsBefore.count(id) ? board.stats.get(id) : -1.0;
        if (line.kind == StatKind::Percent || id == StatId::LongestWanted) return -1.0;
        const double won = board.session.gained(id);
        return won > 0.0 ? won : -1.0;
    }
    // The largest of its group and kind: what the bars are measured against. 0: no bar
    double statScale(StatId id) const {
        const StatLine& line = statLine(id);
        if (line.kind == StatKind::Percent) return 100.0;
        if (line.kind != StatKind::Dollars && !(line.group == StatGroup::Travel && line.kind == StatKind::Metres)) return 0.0;
        double most = 0.0;
        for (const auto& l : statLines()) if (l.group == line.group && l.kind == line.kind) most = std::max(most, statShown(l.id));
        return most;
    }
    int badgeFamily = 0;
    bool modBadges = false;                  // the page's second half: the mod's own
    bool achievementsRefused = false;        // the game's cannot be listened to
    std::unordered_set<int> secretsShown;    // those the player asked to see
    std::vector<int> homeAchievements;       // as last drawn
    bool secretKept(const Achievement& a) const {
        const auto it = board.store.achievements.find(a.id);
        return a.secret && !secretsShown.contains(a.id) && (it == board.store.achievements.end() || !it->second.won());
    }
    // Something can be said of them: told once in some session, or there is nothing to tell
    bool achievementsKnown() const { return !board.store.achievements.empty() || (!achievementsRefused && board.feed.settled()); }
    std::vector<NearStar> homeStars;  // as last drawn
    BadgeInput badgeInputNow() const {  // with today's figures
        BadgeInput in = badgeNow;
        in.bestDay = board.store.days.record();
        in.stats = board.stats;
        return in;
    }
    int openTile = -1;  // the family of the Map page whose categories are shown

    // The lines of the checklist nearest to their end, among those begun that still have a marker to go to
    static constexpr int kHomeGoals = 3;
    std::vector<int> almostDone() const {
        std::vector<int> order;
        const auto& lines = progressLines();
        for (int i = 0; i < static_cast<int>(lines.size()); ++i) {
            const float share = gameProgress.share[static_cast<size_t>(i)];
            if (share <= 0.0f || share >= 99.999f) continue;
            const auto n = progressMarkers(lines[static_cast<size_t>(i)]);
            if (n.total > n.collected) order.push_back(i);
        }
        std::stable_sort(order.begin(), order.end(), [&](int a, int b) { return gameProgress.share[a] > gameProgress.share[b]; });
        if (order.size() > static_cast<size_t>(kHomeGoals)) order.resize(kHomeGoals);
        return order;
    }
    std::vector<int> homeGoals;  // as last drawn: what the buttons stand for

    // Whether the mod's route goes to a marker of this line
    bool routeOfLine(const ProgressLine& line, const PlayerTelemetry& tel) const { return routeOfCategories(line.categories, tel); }
    bool routeOfCategories(const std::vector<int>& categories, const PlayerTelemetry& tel) const {
        if (!routeMarker.valid() || routeMarker.source != MapSource::MapGenie || (!tel.waypointActive && !routeWaiting)) return false;
        const Category* c = data.getCategory(routeMarker);
        return c && std::find(categories.begin(), categories.end(), c->id) != categories.end();
    }
    // A place of these categories still to be found
    bool anyLeft(const std::vector<int>& categories) const {
        return cfg.source != MapSource::Gamersky && std::any_of(categories.begin(), categories.end(), [&](int id) {
            const auto it = data.mapgenie.catIdToIndex.find(id);
            if (it == data.mapgenie.catIdToIndex.end()) return false;
            const auto& c = data.mapgenie.categories[static_cast<size_t>(it->second)];
            return c.totalCount > c.collectedCount;
        });
    }

    // MapGenie's categories of a family of the Map page; past the last one, those in none
    std::vector<int> tileCategories(int tile) const {
        std::vector<int> out;
        const auto& tiles = menuTiles();
        if (tile >= 0 && tile < static_cast<int>(tiles.size())) {
            for (int id : tiles[static_cast<size_t>(tile)].categories) {
                const auto it = data.mapgenie.catIdToIndex.find(id);
                if (it != data.mapgenie.catIdToIndex.end()) out.push_back(it->second);
            }
        } else if (tile == static_cast<int>(tiles.size())) {
            std::unordered_set<int> placed;
            for (const auto& t : tiles) placed.insert(t.categories.begin(), t.categories.end());
            for (int i = 0; i < static_cast<int>(data.mapgenie.categories.size()); ++i) {
                if (!placed.count(data.mapgenie.categories[static_cast<size_t>(i)].id)) out.push_back(i);
            }
        }
        return out;
    }
    // Anything of it shown: all hidden; nothing shown: all shown
    void toggleTile(int tile) {
        const auto cats = tileCategories(tile);
        const bool any = std::any_of(cats.begin(), cats.end(), [&](int c) { return data.mapgenie.categories[static_cast<size_t>(c)].enabled; });
        for (int c : cats) data.mapgenie.categories[static_cast<size_t>(c)].enabled = !any;
    }
    void showOnlyTile(int tile) {
        data.gamersky.setAllCategories(false);
        data.mapgenie.setAllCategories(false);
        for (int c : tileCategories(tile)) data.mapgenie.categories[static_cast<size_t>(c)].enabled = true;
    }

    // The game's statistics, this session and the badges (play_board.h)
    PlayBoard board;
    BadgeInput badgeNow;  // as last looked at

    // How many districts and categories of MapGenie's map have nothing left to find, and how many are ticked
    BadgeInput badgeInput() const {
        BadgeInput in;
        int total = 0;
        data.totalsFor(MapSource::MapGenie, in.found, total);
        if (!data.mapgenie.loaded) in.found = -1;
        in.gameTotal = gameProgress.known() ? gameProgress.total : -1.0;
        in.categoriesDone = 0;
        // Finished too when the game says so of all the lines it is in, as in the districts
        std::unordered_map<int, bool> finished;
        const auto& lines = progressLines();
        for (size_t i = 0; i < lines.size(); ++i) {
            for (int id : lines[i].categories) {
                const auto [it, first] = finished.try_emplace(id, true);
                it->second = it->second && gameProgress.share[i] >= 99.999f;
            }
        }
        for (const auto& c : data.mapgenie.categories) {
            const auto line = finished.find(c.id);
            in.categoriesDone += c.totalCount > 0 && (c.collectedCount >= c.totalCount || (line != finished.end() && line->second)) ? 1 : 0;
        }
        if (!data.districts.empty()) {
            in.districtsDone = 0;
            for (const auto& d : districtCounts()) in.districtsDone += d.total > 0 && d.left == 0 ? 1 : 0;
        }
        return in;
    }

    // Transient toast feedback
    std::wstring toastText;
    double toastTimer = 0.0;
    double animTime = 0.0;

    // Estimate live pause-map pin radius (DIPs), matching UiRenderer::renderNativeMapPins.
    float estimateMapPinRadiusDip() const {
        float p0x = 0.0f, p0y = 0.0f, p1x = 0.0f, p1y = 0.0f;
        float pxPer100m = 18.0f;
        if (nativeMap.active &&
            nativeMap.projectWorldToDip(nativeMap.camCenterX, nativeMap.camCenterY, viewW, viewH, p0x, p0y) &&
            nativeMap.projectWorldToDip(nativeMap.camCenterX + 100.0, nativeMap.camCenterY, viewW, viewH, p1x, p1y)) {
            pxPer100m = std::hypot(p1x - p0x, p1y - p0y);
        }
        float baseR = std::clamp(7.5f + std::log2(std::max(1.0f, pxPer100m)) * 1.15f, 7.5f, 13.5f) * cfg.iconScale;
        return baseR / std::max(0.5f, cfg.uiScale);
    }

    // The marker the card, and the keys to tick it or go there, are about. With the menu open the pinned one
    // stays, so that the mouse can reach the card; closed, the pin under the mouse comes first (#7).
    MarkerRef activeDetailMarker() const {
        if (!cfg.overlayEnabled && nativeMap.active && !menuOpen) return {};
        const bool hover = cfg.overlayEnabled && cfg.showDetailOnHover && hoveredMarker.valid();
        if (pinnedMarker.valid() && (menuOpen || !hover)) return pinnedMarker;
        return hover ? hoveredMarker : MarkerRef{};
    }
    // Another pin under the pointer. The card goes back to its top only when it is the hovered pin's.
    void setHovered(MarkerRef ref) {
        if (ref == hoveredMarker) return;
        hoveredMarker = ref;
        if (!menuOpen || !pinnedMarker.valid()) detailScroll = 0.0f;
    }

    // Where the player is shown the marker: its search circle's centre while it is vague (MapDataStore::shownPos)
    void markerWorldPos(const Marker& m, double& wx, double& wy) const {
        data.shownPos(m, wx, wy);
        wx += cfg.offsetWx;
        wy += cfg.offsetWy;
    }

    // The route's marker, or another one on the same spot: a shop's ATM, a metre away, may be the one picked
    static constexpr double kRouteSpotM = 5.0;
    bool onRouteSpot(const MarkerRef& ref) const {
        if (!routeMarker.valid() || !ref.valid()) return false;
        if (ref == routeMarker) return true;
        const Marker* m = data.getMarker(ref);
        if (!m) return false;
        double wx = 0.0, wy = 0.0;
        markerWorldPos(*m, wx, wy);
        return std::hypot(wx - routeWx, wy - routeWy) <= kRouteSpotM;
    }
    // No marker picked, and the pointer on the route's own mark (its marker hidden by a filter, say). The game
    // draws the mark up to a building's height above its spot.
    bool pointerOnRoute() const {
        if (!nativeMap.active || menuOpen || !cfg.overlayEnabled || !routeMarker.valid() || hoveredMarker.valid()) return false;
        float sx = 0.0f, sy = 0.0f;
        if (!nativeMap.projectWorldToDip(routeWx, routeWy, nativeMap.terrainOrPlaneZ(routeWx, routeWy), viewW, viewH, sx, sy)) return false;
        return std::fabs(mouseX - sx) <= 28.0f && mouseY - sy <= 28.0f && sy - mouseY <= 52.0f;
    }

    // The game font lacks Arabic. MapGenie's base names are English, but
    // Gamersky needs the same English links and overrides as the regular UI.
    std::unordered_map<std::string, std::string> englishGamerskyNames;

    void loadMarkerLanguage() {
        englishGamerskyNames.clear();
        if (rightToLeft(texts.locale()) && cfg.blipNames) {
            data.applyMarkerLanguage(baseDir / "data", "en");
            for (const auto& m : data.gamersky.markers)
                englishGamerskyNames.emplace(m.progressKey, blipTextFor(MapDataStore::wideToUtf8(m.displayTitle())));
        }
        data.applyMarkerLanguage(baseDir / "data", cfg.uiLanguage);
    }

    std::string gameName(const std::string& key, const std::string& title) const {
        if (rightToLeft(texts.locale())) {
            const auto en = englishGamerskyNames.find(key);
            if (en != englishGamerskyNames.end()) return en->second;
            if (const Marker* m = data.getMarker(data.refOf(key))) return blipTextFor(m->title);
        }
        return blipTextFor(title);
    }

    std::string gameName(const MapDataStore::NearbyMarker& n) const {
        return gameName(n.progressKey, n.title);
    }

    // Called only on a language switch. A marker lending its handle may
    // belong to a hidden category or even to the other data source.
    std::unordered_map<uint64_t, std::string> homeLabels() const {
        std::unordered_map<uint64_t, std::string> names;
        names.reserve(data.gamersky.markers.size() + data.mapgenie.markers.size());
        for (const auto* ds : {&data.gamersky, &data.mapgenie}) {
            for (const auto& m : ds->markers) {
                auto name = gameName(m.progressKey, MapDataStore::wideToUtf8(m.displayTitle()));
                if (name.empty()) name = "Leonida";
                names.emplace(std::hash<std::string>{}(m.progressKey), std::move(name));
            }
        }
        return names;
    }

    // The map shows the sea's surface and the ground, not what is below: a pin projected at the bottom
    // of the sea would be drawn away from its place once the map is tilted and zoomed in.
    float aboveMapSurface(float z, double wx, double wy) const {
        return aboveSurface(z, wx, wy, nativeMap.heightGrid.get());
    }
    static float aboveSurface(float z, double wx, double wy, const MapHeightGrid* grid) {
        float ground = 0.0f;
        return trySampleLiveTerrainZ(grid, wx, wy, ground) ? std::max({z, ground, 0.0f}) : std::max(z, 0.0f);
    }

    float resolveMarkerMapZ(const Marker& m, double wx, double wy, bool* outKnown = nullptr) const {
        const float z = resolveMarkerElevation(m, data.vague(m), wx, wy,
                                               nativeMap.heightGrid.get(), nativeMap.inInterior,
                                               nativeMap.hasFlatZ, nativeMap.flatZ, nativeMap.zPlane, outKnown);
        if (nativeMap.inInterior || (nativeMap.hasFlatZ && std::isfinite(nativeMap.flatZ))) return z;
        return aboveMapSurface(z, wx, wy);
    }

    float resolveMarkerWorldZ(const Marker& m, double wx, double wy, const MapHeightGrid* liveGrid,
                              float fallbackZ = 0.0f, bool* outKnown = nullptr) const {
        bool known = false;
        const float z = resolveMarkerElevation(m, data.vague(m), wx, wy, liveGrid, false, false, 0.0f, fallbackZ, &known);
        if (outKnown) *outKnown = known;
        // The game draws a blip of the minimap at its own height on the paused map as well: at the bottom of
        // the sea, it would be away from its place
        return known ? aboveSurface(z, wx, wy, liveGrid) : z;
    }

    void markerWorldPos3D(const Marker& m, double& wx, double& wy, float& wz) const {
        markerWorldPos(m, wx, wy);
        wz = resolveMarkerMapZ(m, wx, wy);
    }

    void showToast(const std::wstring& msg, double seconds = 2.4) {
        toastText = msg;
        toastTimer = seconds;
    }

    // The stars won since the last message, or nothing to say. Several at once make one message.
    std::wstring takeBadgeNotice() {
        const int first = std::exchange(board.firstStars, 0);
        const auto news = std::exchange(board.news, {});
        if (!cfg.badgeNotice) return {};
        wchar_t text[256];
        if (first > 0) {
            std::swprintf(text, 256, texts.text("badge.first_stars"), first + static_cast<int>(news.size()));
            return text;
        }
        if (news.empty()) return {};
        if (news.size() == 1) {
            std::swprintf(text, 256, texts.text("badge.new_star"), texts.text(("badge." + news.front().id).c_str()), news.front().star);
            return text;
        }
        std::swprintf(text, 256, texts.text("badge.new_stars"), static_cast<int>(news.size()));
        return text;
    }

    // The achievements to tell in the mod's window: those found again at the first start, or won when the game's own
    // message could not be shown
    std::wstring takeAchievementNotice() {
        const auto news = std::exchange(board.achievementNews, {});
        wchar_t text[256];
        if (!news.empty() && cfg.achievementNotice) {
            if (news.size() == 1) std::swprintf(text, 256, texts.text("ach.notice"), achievement(news.front()).name);
            else std::swprintf(text, 256, texts.text("ach.notices"), static_cast<int>(news.size()));
            return std::wstring(L"\u2605 ") + text;
        }
        if (!board.feed.settled() || std::exchange(foundAgainTold, true) || board.feed.foundAgain() == 0 || !cfg.achievementNotice) return {};
        std::swprintf(text, 256, texts.text("ach.first"), board.feed.foundAgain());
        return std::wstring(L"\u2605 ") + text;
    }
    bool foundAgainTold = false;

    // The latest record beaten since the last message; the others are marked in the statistics
    std::wstring takeRecordNotice(const StatFormat& format) {
        const auto news = std::exchange(board.recordNews, {});
        if (news.empty() || !cfg.badgeNotice) return {};
        const StatLine& line = statLine(news.back());
        wchar_t text[256];
        std::swprintf(text, 256, texts.text("record.new"), texts.text(line.textKey), statText(line.kind, board.stats.get(line.id), format).c_str());
        return text;
    }

    void saveConfig() const {
        cfg.save(iniPath);
    }

    // The categories shown, kept for the next session (filters.txt)
    void saveFilters() const {
        if (focusActive()) return;  // what is shown now is not the player's choice
        if (!data.filtersPath.empty()) data.saveFilters(data.filtersPath);
    }

    bool focusActive() const { return progressFocus >= 0 || data.districtFilter >= 0; }
    // Whether the mod has something to show in its window. Over the map with the markers hidden (O), only the
    // banner: without it the window goes, a see-through one over the game still has a cost (#30)
    bool windowWanted() const {
        const bool onMap = nativeMap.active && (cfg.overlayEnabled || cfg.showMapBanner || cfg.cursorProbe > 0);
        return onMap || menuOpen || minimapSnap.active || cfg.showNearbyHud || toastTimer > 0.0 || padMenuOpen;
    }
    bool hidingCollected() const { return cfg.hideCollected || focusActive(); }

    struct ProgressMarkers { int total = 0; int collected = 0; };
    ProgressMarkers progressMarkers(const ProgressLine& line) const {
        ProgressMarkers n;
        for (int id : line.categories) {
            const auto it = data.mapgenie.catIdToIndex.find(id);
            if (it == data.mapgenie.catIdToIndex.end()) continue;
            n.total += data.mapgenie.categories[it->second].totalCount;
            n.collected += data.mapgenie.categories[it->second].collectedCount;
        }
        return n;
    }

    // Categories of the lines of the 100% checklist, without the lines the game says are finished
    std::vector<bool> progressFilter() const {
        std::vector<bool> shown(data.mapgenie.categories.size(), false);
        const auto& lines = progressLines();
        for (size_t i = 0; i < lines.size(); ++i) {
            if (gameProgress.share[i] >= 99.999f) continue;
            for (int id : lines[i].categories) {
                const auto it = data.mapgenie.catIdToIndex.find(id);
                if (it != data.mapgenie.catIdToIndex.end()) shown[it->second] = true;
            }
        }
        return shown;
    }

    void applyProgressFilter() {
        const auto shown = progressFilter();
        data.gamersky.setAllCategories(false);
        for (size_t i = 0; i < shown.size(); ++i) data.mapgenie.categories[i].enabled = shown[i];
    }

    bool progressFilterShown() const {
        if (cfg.source == MapSource::Gamersky) return false;
        for (const auto& c : data.gamersky.categories) if (c.enabled) return false;
        const auto shown = progressFilter();
        for (size_t i = 0; i < shown.size(); ++i) if (data.mapgenie.categories[i].enabled != shown[i]) return false;
        return !shown.empty();
    }

    void endProgressFocus() {
        if (!focusActive()) return;
        progressFocus = -1;
        data.districtFilter = -1;
        size_t i = 0;
        for (Dataset* ds : {&data.gamersky, &data.mapgenie}) {
            for (auto& c : ds->categories) {
                if (i < progressFiltersBefore.size()) c.enabled = progressFiltersBefore[i];
                ++i;
            }
        }
        progressFiltersBefore.clear();
    }

    // False when the line has no marker on the map as it is set.
    bool startProgressFocus(int lineIdx) {
        const auto& lines = progressLines();
        if (lineIdx < 0 || lineIdx >= static_cast<int>(lines.size()) || cfg.source == MapSource::Gamersky) return false;
        if (progressMarkers(lines[lineIdx]).total == 0) return false;
        endProgressFocus();
        setFiltersAside();
        for (int id : lines[lineIdx].categories) {
            const auto it = data.mapgenie.catIdToIndex.find(id);
            if (it != data.mapgenie.catIdToIndex.end()) data.mapgenie.categories[it->second].enabled = true;
        }
        progressFocus = lineIdx;
        return true;
    }

    void setFiltersAside() {
        for (Dataset* ds : {&data.gamersky, &data.mapgenie}) {
            for (auto& c : ds->categories) {
                progressFiltersBefore.push_back(c.enabled);
                c.enabled = false;
            }
        }
    }

    // The districts are made of MapGenie's markers
    bool districtsAvailable() const { return !data.districts.empty() && cfg.source != MapSource::Gamersky; }

    struct DistrictCount {
        int total = 0;
        int left = 0;
        // Rounded down: 100 only when nothing is left
        int percent() const { return total > 0 ? (total - left) * 100 / total : 0; }
    };
    // By district. What the game says is finished (50 robberies out of all the shops) leaves nothing to do.
    std::vector<DistrictCount> districtCounts() const {
        std::vector<DistrictCount> out(data.districts.size());
        const auto toDo = progressFilter();
        for (size_t d = 0; d < out.size(); ++d) {
            for (int i : data.districts[d].markers) {
                const Marker& m = data.mapgenie.markers[i];
                ++out[d].total;
                if (!m.collectedCached && toDo[m.catIndex]) ++out[d].left;
            }
        }
        return out;
    }

    // The nearest to their end first, the finished ones last
    std::vector<int> districtOrder(const std::vector<DistrictCount>& counts) const {
        std::vector<int> order;
        for (int d = 0; d < static_cast<int>(counts.size()); ++d) if (counts[d].total > 0) order.push_back(d);
        std::stable_sort(order.begin(), order.end(), [&](int a, int b) {
            const bool doneA = counts[a].left == 0, doneB = counts[b].left == 0;
            return doneA != doneB ? doneB : counts[a].percent() > counts[b].percent();
        });
        return order;
    }

    // Only what is left in this district, whatever the player's filters. False when there is nothing left.
    bool startDistrictFocus(int district) {
        if (!districtsAvailable() || district < 0 || district >= static_cast<int>(data.districts.size())) return false;
        if (districtCounts()[district].left == 0) return false;
        endProgressFocus();
        setFiltersAside();
        data.districtFilter = district;
        refreshDistrictFocus();
        return true;
    }

    // The game may finish one of its lines while a district is chosen
    void refreshDistrictFocus() {
        if (data.districtFilter < 0) return;
        const auto toDo = progressFilter();
        for (size_t i = 0; i < toDo.size(); ++i) data.mapgenie.categories[i].enabled = toDo[i];
    }

    bool savePresets() const {
        return data.presetsPath.empty() || data.savePresets(data.presetsPath);
    }

    std::filesystem::path langDir() const { return baseDir / "data" / "lang"; }

    // The language after the current one among the files of data/lang (sorted by code)
    std::string nextLanguage() const {
        const auto codes = Translations::availableCodes(langDir());
        if (codes.empty()) return cfg.uiLanguage;
        // Compared without case: "pt-BR" in the .ini is the file "pt-br.txt"
        auto lower = [](std::string s) {
            for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
            return s;
        };
        const std::string current = lower(cfg.uiLanguage);
        for (const auto& code : codes) {
            if (lower(code) > current) return code;
        }
        return codes.front();
    }

    // The search tab's five quick tags: Gamersky's (its data is in Chinese) or MapGenie's
    bool gamerskyTags() const {
        return cfg.source == MapSource::Gamersky || (cfg.source == MapSource::Both && cfg.isChinese());
    }
    const wchar_t* quickTagLabel(int i) const {
        return texts.text((std::string(gamerskyTags() ? "search.tag.zh." : "search.tag.en.") + std::to_string(i)).c_str());
    }
    // What a tag searches: the data's own word, or outside Chinese the name shown of Gamersky's category or group
    std::wstring quickTagTerm(int i) const {
        static constexpr const wchar_t* kMapGenie[5] = {L"Card", L"Mural", L"Stunt", L"Safehouse", L"ATM"};
        static constexpr const wchar_t* kGamersky[5] = {L"收藏卡", L"火烈鸟", L"改款武器", L"藏身处", L"出众载具"};
        if (!gamerskyTags()) return cfg.isChinese() ? std::wstring(quickTagLabel(i)) : std::wstring(kMapGenie[i]);
        if (cfg.isChinese()) return kGamersky[i];
        for (const auto& c : data.gamersky.categories) {
            if (c.wname.find(kGamersky[i]) != std::wstring::npos) return c.displayName();
        }
        for (const auto& g : data.gamersky.groups) {
            if (g.wname == kGamersky[i]) return g.displayName();
        }
        return quickTagLabel(i);
    }

    void setLanguage(const std::string& code) {
        cfg.uiLanguage = code;
        texts.load(langDir(), code);
        loadMarkerLanguage();
        searchDirty = true;
        saveConfig();
    }

    void rebuildMenuRows(const PlayerTelemetry& tel) {
        menuRows.clear();
        const auto add = [this](MenuListRow::Kind kind, float h, int idx = -1, const char* textKey = nullptr) {
            MenuListRow r;
            r.kind = kind;
            r.h = h;
            r.progressIdx = idx;
            r.textKey = textKey;
            menuRows.push_back(r);
        };
        const auto addCategory = [this](int cat) {
            MenuListRow r;
            r.kind = MenuListRow::Kind::Category;
            r.source = MapSource::MapGenie;
            r.groupIdx = data.mapgenie.categories[static_cast<size_t>(cat)].groupIndex;
            r.catIdx = cat;
            menuRows.push_back(r);
        };
        using K = MenuListRow::Kind;
        if (activeTab == MenuTab::Home) {
            add(K::HomeHero, 140.0f);
            add(K::Title, 30.0f, 100, "home.session");
            add(K::HomeSession, 92.0f);
            homeGoals = cfg.source == MapSource::Gamersky ? std::vector<int>{} : almostDone();
            if (!homeGoals.empty()) add(K::Title, 32.0f, -1, "home.almost");
            for (int i = 0; i < static_cast<int>(homeGoals.size()); ++i) add(K::HomeGoal, 57.0f, i);
            homeStars = nearestStars(board.store, badgeInputNow(), 2);
            if (!homeStars.empty()) {
                add(K::Title, 32.0f, -1, "home.near_star");
                add(K::HomeStars, 72.0f);
            }
            homeAchievements = nearestAchievements(board.store.achievements, 2);
            if (!homeAchievements.empty()) {
                add(K::Title, 32.0f, -1, "home.near_achievement");
                add(K::HomeAchievements, 72.0f);
            }
            add(K::HomeWeek, 128.0f);
        } else if (activeTab == MenuTab::Badges && !modBadges) {
            if (!achievementsKnown()) {
                add(K::AchievementNone, 70.0f);
            } else {
                const AchievementGroups groups = groupAchievements(board.store.achievements);
                const auto part = [&](const std::vector<int>& ids, const char* key, float h) {
                    if (ids.empty()) return;
                    add(K::AchievementHead, 34.0f, static_cast<int>(ids.size()), key);
                    for (int id : ids) add(K::Achievement, h, id);
                };
                part(groups.begun, "ach.begun", 76.0f);
                part(groups.todo, "ach.todo", 66.0f);
                part(groups.won, "ach.won", 66.0f);
            }
        } else if (activeTab == MenuTab::Badges) {
            std::vector<int> mine;
            for (int i = 0; i < static_cast<int>(badges().size()); ++i) {
                if (static_cast<int>(badges()[static_cast<size_t>(i)].family) == badgeFamily) mine.push_back(i);
            }
            for (size_t i = 0; i < mine.size(); i += 2) {  // two to a row
                add(K::Badge, 130.0f, mine[i]);
                menuRows.back().catIdx = i + 1 < mine.size() ? mine[i + 1] : -1;
            }
            if (starsWon(board.store, kHiddenBadge) > 0) add(K::Badge, 130.0f, static_cast<int>(badges().size()));
        } else if (activeTab == MenuTab::Stats) {
            if (board.stats.any()) add(K::StatsTop, 92.0f);
            static constexpr const char* kHeads[kStatGroups] = {"stats.records", "stats.shooting", "stats.general", "stats.money",
                                                                "stats.travel", "stats.police", "stats.activities"};
            for (int g = 0; g < kStatGroups; ++g) {
                bool titled = false;
                if (g == static_cast<int>(StatGroup::Records)) {  // as cards, two to a row
                    std::vector<int> known;
                    for (const auto& line : statLines()) {
                        if (static_cast<int>(line.group) == g && statShown(line.id) >= 0.0) known.push_back(static_cast<int>(line.id));
                    }
                    if (!known.empty()) add(K::Title, 32.0f, g, kHeads[g]);
                    for (size_t i = 0; i < known.size(); i += 2) {
                        add(K::Record, 70.0f, known[i]);
                        menuRows.back().catIdx = i + 1 < known.size() ? known[i + 1] : -1;
                    }
                    continue;
                }
                for (const auto& line : statLines()) {
                    if (static_cast<int>(line.group) != g || statShown(line.id) < 0.0) continue;
                    if (!titled) add(K::Title, 36.0f, g, kHeads[g]);
                    titled = true;
                    add(K::StatItem, statScale(line.id) > 0.0 ? 38.0f : 27.0f, static_cast<int>(line.id));
                }
            }
            if (statsSession && board.stats.any() && menuRows.size() == 1) add(K::StatsNone, 60.0f);  // nothing yet
        } else if (activeTab == MenuTab::Filters) {
            const bool tiles = data.mapgenie.loaded && cfg.source != MapSource::Gamersky;
            const int others = static_cast<int>(menuTiles().size());
            if (!tiles || openTile > others || (openTile >= 0 && tileCategories(openTile).empty())) openTile = -1;
            if (openTile >= 0) {
                add(K::TileHead, 38.0f, openTile);
                for (int c : tileCategories(openTile)) addCategory(c);
            } else if (tiles) {
                const int count = tileCategories(others).empty() ? others : others + 1;
                for (int i = 0; i < count; i += 2) {
                    add(K::Tile, 62.0f, i);
                    menuRows.back().catIdx = i + 1 < count ? i + 1 : -1;
                }
            }
            auto appendDs = [&](const Dataset& ds) {
                if (!ds.loaded) return;
                for (int gi = 0; gi < static_cast<int>(ds.groups.size()); ++gi) {
                    MenuListRow gr;
                    gr.kind = MenuListRow::Kind::Group;
                    gr.source = ds.source;
                    gr.groupIdx = gi;
                    menuRows.push_back(gr);
                    if (ds.groups[gi].expanded) {
                        for (int ci : ds.groups[gi].categoryIndices) {
                            MenuListRow cr;
                            cr.kind = MenuListRow::Kind::Category;
                            cr.source = ds.source;
                            cr.groupIdx = gi;
                            cr.catIdx = ci;
                            menuRows.push_back(cr);
                        }
                    }
                }
            };
            if (openTile < 0 && (cfg.source == MapSource::Gamersky || cfg.source == MapSource::Both)) appendDs(data.gamersky);
        } else if (activeTab == MenuTab::Search) {
            if (searchDirty) {
                std::string q = MapDataStore::wideToUtf8(searchW);
                data.search(cfg.source, q, tel.wx, tel.wy, cfg.hideCollected, searchResults, 120, texts.locale());
                searchDirty = false;
            }
            // The categories of that name first, to show or hide, then the places
            if (cfg.source != MapSource::Gamersky && searchW.size() >= 2) {
                int shown = 0;
                for (int c = 0; c < static_cast<int>(data.mapgenie.categories.size()) && shown < 6; ++c) {
                    if (!containsNoCase(data.mapgenie.categories[static_cast<size_t>(c)].displayName(), searchW, texts.locale())) continue;
                    addCategory(c);
                    ++shown;
                }
            }
            for (const auto& ref : searchResults) {
                MenuListRow sr;
                sr.kind = MenuListRow::Kind::SearchResult;
                sr.source = ref.source;
                sr.markerRef = ref;
                menuRows.push_back(sr);
            }
        } else if (activeTab == MenuTab::Progress && progressByDistrict && districtsAvailable()) {
            const auto order = districtOrder(districtCounts());
            for (size_t i = 0; i < order.size(); i += 2) {  // two to a row
                add(K::District, 62.0f, order[i]);
                menuRows.back().catIdx = i + 1 < order.size() ? order[i + 1] : -1;
            }
        } else if (activeTab == MenuTab::Progress) {
            const auto& lines = progressLines();
            for (int g = 0; g < kProgressGroups; ++g) {
                add(K::ProgressGroup, 38.0f, g);
                std::vector<int> order;
                for (int i = 0; i < static_cast<int>(lines.size()); ++i) if (lines[i].group == g) order.push_back(i);
                // What is left first, the nearest to its end before the others; what is finished closes the group
                const auto rank = [&](int i) { return gameProgress.share[i] >= 99.999f ? -2.0f : gameProgress.share[i]; };
                std::stable_sort(order.begin(), order.end(), [&](int a, int b) { return rank(a) > rank(b); });
                for (size_t i = 0; i < order.size(); i += 2) {  // two to a row
                    add(K::ProgressItem, 66.0f, order[i]);
                    menuRows.back().catIdx = i + 1 < order.size() ? order[i + 1] : -1;
                }
            }
        } else {
            // Settings rows, by section; the icon style has its own buttons above the list
            const std::vector<int> sections[kSettingSections] = {
                {SET_HIDE_COLLECTED, SET_SEARCH_CIRCLE, SET_SHOW_TRACKER, SET_COLLECT_SOUND, SET_MINIMAP_MODE, SET_ACHIEVEMENT_NOTICE, SET_BADGE_NOTICE},
                {SET_ICON_SET, SET_UI_SCALE, SET_ICON_SCALE, SET_OVERLAY_OPACITY, SET_SHOW_BANNER, SET_UI_LANGUAGE},
                {SET_OVERLAY_ENABLED, SET_PAUSE_MAP_RENDERER, SET_DETAIL_ON_HOVER, SET_PIN_REST,
                 SET_SHOW_DISTRICTS, SET_TRACKER_CORNER,
                 SET_MINIMAP_SIZE, SET_MINIMAP_BLIPS, SET_SHOW_NEARBY_HUD},
                {SET_KEY_0 + static_cast<int>(KeyAction::Menu), SET_KEY_0 + static_cast<int>(KeyAction::Collect),
                 SET_KEY_0 + static_cast<int>(KeyAction::Teleport), SET_KEY_0 + static_cast<int>(KeyAction::Overlay),
                 SET_KEY_0 + static_cast<int>(KeyAction::Source), SET_KEY_0 + static_cast<int>(KeyAction::Route),
                 SET_KEY_0 + static_cast<int>(KeyAction::HideFound), SET_KEY_0 + static_cast<int>(KeyAction::Photo), SET_PAD_MENU, SET_KEYS_RESET},
                {SET_GAME_SYNC, SET_SURVEYS, SET_RESTORE, SET_RESYNC},
                {SET_PAUSE_MAP_OVERFLOW, SET_AUTO_SYNC, SET_SYNC_DELAY_PLUS, SET_OFFSET_X_PLUS, SET_OFFSET_Y_PLUS,
                 SET_OFFSET_RESET, SET_UPDATE_CHECK, SET_SETUP_GUIDE},
            };
            for (int s = 0; s < kSettingSections; ++s) {
                MenuListRow head;
                head.kind = MenuListRow::Kind::Section;
                head.groupIdx = s;
                menuRows.push_back(head);
                if (!settingsOpen[s]) continue;
                for (int id : sections[s]) {
                    if (!liveWorld && id == SET_PAUSE_MAP_RENDERER) continue;
                    if (id == SET_PAUSE_MAP_OVERFLOW && !nativePauseMap()) continue;
                    if (id == SET_KEY_0 + static_cast<int>(KeyAction::Source) && !cfg.sourceChoice()) continue;
                    MenuListRow r;
                    r.kind = MenuListRow::Kind::SettingItem;
                    r.settingId = id;
                    menuRows.push_back(r);
                    if (id != SET_RESTORE || !restoreOpen) continue;
                    for (int c = 0; c < static_cast<int>(progressCopies.size()); ++c) {
                        r.settingId = SET_RESTORE_COPY_0 + c;
                        menuRows.push_back(r);
                    }
                    if (!cfg.gameSync) continue;
                    r.settingId = SET_RESTORE_NOTE;
                    menuRows.push_back(r);
                }
            }
        }

        layoutMenuRows();
        if (menuRows.empty()) {
            listCursor = 0;
        } else {
            listCursor = std::clamp(listCursor, 0, static_cast<int>(menuRows.size()) - 1);
        }
    }
};

}  // namespace lmap
