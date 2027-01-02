#pragma once
#include <windows.h>
#include <cstdint>
#include <filesystem>
#include <string>
#include <unordered_set>
#include <vector>
#include <utility>
#include "coords.h"

namespace lmap {

enum class MapSource : int {
    Gamersky = 0,  // 游民星空 中文
    MapGenie = 1,  // MapGenie EN
    Both     = 2,  // 双源合并
};


// What has a key of its own, chosen in the settings
// The game's "Minimap size" (Settings > Interface): default or large
enum class MinimapSize { Normal, Large };

// Who draws on the minimap: the game's blips (minimap_blips), the mod's own icons, or nobody
enum class MinimapMode : int { Game, Mod, Off };

// VISE supplies artwork for Game blips. Mod icons always use the overlay.
enum class MinimapRenderer { None, Overlay, Game };

enum class KeyAction : int { Menu, Overlay, Collect, Teleport, Source, Route, Photo, HideFound, Count };
constexpr int kKeyActions = static_cast<int>(KeyAction::Count);

struct Config {
    UINT menuKey          = 'N';     // Open/close Control Menu
    UINT overlayToggleKey = 'O';     // Show/hide markers on native game map
#ifdef _WIN32
    UINT quickCollectKey  = 'C';     // Toggle collected on hovered marker (on native map)
#else
    // PengVIn binds C to the pause map's 2D view by default; use T instead to avoid a conflict.
    UINT quickCollectKey  = 'T';
#endif
    UINT quickTeleportKey = 'G';     // Teleport to hovered marker (on native map)
    UINT quickSourceKey   = VK_TAB;  // Next marker source (on native map)
    UINT routeKey         = 'U';     // Route: to the hovered marker on the map, else to the nearest one left
    UINT photoKey         = 0;       // Surveys: a picture and the position, while playing; none by default
    UINT hideFoundKey     = 0;       // Hide or show the found markers (on native map); none by default (#50)
    std::string menuKeyName          = "N";
    std::string overlayToggleKeyName = "O";
#ifdef _WIN32
    std::string quickCollectKeyName  = "C";
#else
    std::string quickCollectKeyName  = "T";
#endif
    std::string quickTeleportKeyName = "G";
    std::string quickSourceKeyName   = "TAB";
    std::string routeKeyName         = "U";
    std::string photoKeyName         = "none";
    std::string hideFoundKeyName     = "none";
    bool routeNext = true;  // the marker routed to is found: a route to the nearest one left of its category
    int routeSlot = 2;      // the mod's own route in this GPS slot of the game, under VISE 0.9.8+ (gps_route.h); 0: the player's destination
    int tourLength = 10;    // stops of a tour (Shift + Route key), 5 to 20
    bool padMenu = true;    // the controller menu while playing (pad_menu.h)
    int padMenuCombo = 0;   // its shortcut, PadCombo: R3 + down, up, left, right, or L3 + R3
    bool playstationHid = true;  // direct DS4/DualSense input on the pause map
    // On the game's map, the controller button HELD on the card's marker (map_pad.h, XInput bits; 0 = none):
    // found, as C, and teleport, as G
    uint32_t mapPadCollect = 0x8000;   // Y / triangle
    uint32_t mapPadTeleport = 0x4000;  // X / square
    // Anti-spoiler: an uncollected marker shows only a circle of this many metres that holds it, never in its
    // middle; 0 = the exact spot. The card's button shows one marker's exact spot.
    int searchCircleM = 0;
    bool showDistricts = true;  // the districts' names and progress on the game's map, seen from far
    static constexpr int kSearchCircles[] = {0, 25, 50, 100, 150};

    // Overlay display & motion-sync settings
    // Code of a data/lang/<code>.txt file ("en", "fr", "zh", "pt-BR"…); empty until chosen
    std::string uiLanguage;
    MapSource source       = MapSource::MapGenie;
    bool sourceInIni       = false;  // "source" read from the .ini: the language does not choose it
    bool overlayEnabled    = true;
    bool nativeMapPins     = false;  // opt in to Game on the pause map, independent of VISE minimap icons
    bool overlayOverflow   = true;   // draw only visible pins that lost a native slot
    bool showDetailOnHover = true;
    bool hideCollected     = false;
    bool showNearbyHud     = false;
    bool showMapBanner     = true;
    bool showTracker       = true;
    bool gameSync          = true;   // tick markers the game itself reports as found
    bool blipNames         = true;   // the game's card on a blip of the mod's shows the marker's name (blip_names=0: "Pick-up")
    bool viseIcons         = true;   // under VISE, the game's blips show the mod's own icons (vise_icons=0: the game's)
    int minimapBlips       = 0;      // game blips on the nearest uncollected markers (0 = off, max 40)
    int minimapBlipRange   = 300;    // metres around the player
    std::string minimapBlipStyle = "blip_style_pickup_object";
    MinimapMode minimapMode = MinimapMode::Game;
    MinimapSize minimapSize = MinimapSize::Normal;  // the game's own "Minimap size" setting (#12)
    // Frame set by hand (minimap_rect_*), 0..1 of the window. Left at these values (those 1.27 wrote),
    // the frame follows minimapSize and the screen's height instead
    float minimapRectX = 0.0122f, minimapRectY = 0.759f, minimapRectW = 0.1616f, minimapRectH = 0.214f;
    bool minimapRectCustom() const;
    // The game's minimap on a view of viewW x viewH (any unit), set by hand or from its size
    void minimapFrame(float viewW, float viewH, float& x, float& y, float& w, float& h) const;
    float minimapIconScale = 0.78f;  // the mod's icons on the minimap
    bool liveWorldPins(bool viseReady, bool supported) const {
        // A radius blip uses a different game record. Leave those to the script.
        // The pause map is independent of the selected HUD minimap mode.
        return supported && viseReady && viseIcons && searchCircleM == 0;
    }
    MinimapRenderer minimapRenderer() const {
        if (minimapMode == MinimapMode::Game && minimapBlips > 0) return MinimapRenderer::Game;
        if (minimapMode == MinimapMode::Mod && overlayEnabled) return MinimapRenderer::Overlay;
        return MinimapRenderer::None;
    }
    // Part of the radar's 994 x 624 target the HUD frame shows, 0..1 (measured in game against the game's own blips)
    // (only its size is used while the player is read: the HUD keeps the arrow at minimapAnchor of the frame)
    float minimapViewX0 = 0.0866f, minimapViewY0 = 0.0937f, minimapViewX1 = 0.874f, minimapViewY1 = 0.881f;
    float minimapAnchorX = 0.5f, minimapAnchorY = 0.755f;  // the game's arrow, 0..1 of the frame (measured in game)
    // How far the HUD moves the minimap at a full "look left/right" (screen heights)
    float minimapSwayX = -0.0188f, minimapSwayY = 0.0070f;
    // Research: 1 marks the map centre and pan target on the map, 2 also logs map object changes (cursor_probe.txt).
    // Only in a build made with LMAP_RESEARCH (build-fr/compile-local.cmd, never the published one): 3 also copies
    // the radar's memory every second and keeps the game's blips (minimap_probe, about 44 MB), 4 does it ten times
    // a second with the minimap's turn at every read (about 131 MB)
#ifdef LMAP_RESEARCH
    static constexpr int kCursorProbeMax = 4;
#else
    static constexpr int kCursorProbeMax = 2;
#endif
    int cursorProbe = 0;
    int overlayCopy = -1;  // picture copied to the window (as under Wine): 1 always, 0 not for ReShade, -1 the mod decides (reshade.h)
    bool statProbe = false;  // research: read the statistics of data/stat_probe.txt once, results to stat_probe_results.txt
    bool minimapBlipCatalog = false;  // research: show the candidates of data/minimap_catalog.txt around the player once
    float trackerX         = -1.0f;  // free position in DIPs after a mouse drag; negative = use trackerCorner
    float trackerY         = -1.0f;
    float nearbyX          = -1.0f;  // the same for the list of what is near; negative = top right, under the money
    float nearbyY          = -1.0f;
    int trackerCorner      = 1;  // 0 top-left, 1 top-right, 2 bottom-left, 3 bottom-right
    float iconScale        = 1.0f;
    float uiScale          = 1.0f;   // menu, card, tracker and messages; the pins keep iconScale alone
    static constexpr float kUiScales[] = {0.8f, 0.9f, 1.0f, 1.15f, 1.3f, 1.5f};
    float pinRestSec       = 1.0f;   // the pins fade after the pointer rests this long off them on the map; 0 = never
    static constexpr float kPinRests[] = {0.0f, 0.5f, 1.0f, 2.0f};
    static constexpr int kIconStyles = 4;
    static const char* iconStyleName(int style);  // "neon", "arcade", "stickers", "ember": in the .ini
    int iconStyle          = 0;      // the theme, menu and icons: 0 neon, 1 arcade, 2 stickers, 3 ember
    // The icons can be chosen apart from the theme
    static constexpr int kIconSets = 4;
    static constexpr int kIconAtlases = kIconStyles + 2;  // one per theme, then "game" and "dots"
    static const char* iconSetName(int set);      // "theme", "game", "dots", "dark": in the .ini
    static const char* iconAtlasName(int atlas);  // icons/<name>_atlas.png
    int iconSet            = 0;      // 0 the theme's own, 1 as the game's, 2 round dots, 3 dark (Ember's)
    int iconAtlas() const { return iconSet == 1 ? kIconStyles : iconSet == 2 ? kIconStyles + 1 : iconSet == 3 ? 3 : iconStyle; }
    float overlayOpacity   = 0.94f;
    float menuOpacity      = 0.94f;
    int minimapDelayMs     = 40;     // the same for the player's move on the minimap (0..150, '[' / ']' while playing)
    int minimapTurnDelayMs = 0;      // and for its turn, which the game shows sooner (-100..150, Shift+'[' / ']')
    int syncDelayMs        = 40;     // Pipeline latency compensation in ms (-50..150, live-tunable via '[' / ']')
    bool achievementNotice = true;   // a message of the game for an achievement won, as it is won
    bool badgeNotice       = true;   // a message for a star won, once the map or the menu is open
    bool collectSound      = true;   // sound when the game sync ticks a marker while playing
    bool surveys           = false;  // a picture and the position of each object taken, kept on this computer (survey_desk.h)
    bool autoSync          = false;  // delay worked out from the game's frame time instead of syncDelayMs
    int updateCheck        = -1;     // look for a newer version at each start: 1 yes, 0 no, -1 never asked
    bool setupDone         = true;   // false: new installation, the setup guide opens by itself
    bool minimapAsked      = false;  // the guide's minimap pages were seen (an installation from before 1.29: once)
    bool trueKeysTold      = false;  // the keys shared with TrueKeys were named once
    double offsetWx        = 0.0;
    double offsetWy        = 0.0;

    Calibration cal;

    void parseKeys();
    void dropSharedKeys();
    bool load(const std::filesystem::path& iniPath);
    // After load: the Windows language when none is set, and Gamersky by default for Chinese
    void resolveLanguage(const std::filesystem::path& langDir);
    bool isChinese() const { return uiLanguage == "zh"; }
    // Whether the player chooses between MapGenie and Gamersky: in Chinese only, elsewhere MapGenie has it all. Also
    // while another source is still set (gamersky_fold.h could not copy the files, or the language has just been
    // changed): without the choice there would be no way back to MapGenie before the next start.
    bool sourceChoice() const { return isChinese() || source != MapSource::MapGenie; }
    // "english", "French", "cn"… -> "en", "fr", "zh"; any other code kept as written
    static std::string normalizeLanguage(const std::string& value);
    bool save(const std::filesystem::path& iniPath) const;
    bool unread = false;  // the file is there but could not be read: never written over with the defaults
    bool unreadable = false;  // read, but nothing known in it: a copy was kept as "<name>.unreadable"
    // Without the UTF-8 mark, and UTF-16 (as Notepad can save it) turned into UTF-8
    static std::string textAsUtf8(const std::string& text);

    static UINT parseKeyName(const std::string& name, UINT fallback);
    // "N", "F9", "TAB"; "0xDE" for a key without a name of its own
    static std::string keyName(UINT vk);
    // As shown to the player: the 0x.. ones as printed on their keyboard
    static std::wstring keyLabel(const std::string& name);

    UINT key(KeyAction a) const;
    const std::string& keyNameOf(KeyAction a) const;
    void setKey(KeyAction a, UINT vk);
    void resetKeys();
};

// Absent: a new player. Damaged: what could be saved of it was, the damaged file is kept under another name.
// Restored: the file was gone (antivirus, sync) but its backup was there, and is the progress again.
// Locked: not read, so never written over before it could be.
enum class ProgressLoad { Absent, Read, Damaged, Locked, Restored };

// A copy of the progress the player can go back to (the "backups" folder)
struct ProgressCopy {
    std::string stamp;            // "20261221": as that day began, "20261223-140512": just before a restoration
    std::unordered_set<std::string> collected;
    bool readable = false;        // false too when it holds nothing
    bool beforeRestore() const { return stamp.size() > 8; }
};

struct ProgressStore {
    std::unordered_set<std::string> collected;

    bool isCollected(const std::string& key) const {
        return collected.find(key) != collected.end();
    }

    bool toggle(const std::string& key) {
        auto it = collected.find(key);
        if (it != collected.end()) {
            collected.erase(it);
            return false;
        }
        collected.insert(key);
        return true;
    }

    ProgressLoad load(const std::filesystem::path& jsonPath, DWORD waitMs = 3000);
    // False: not written, the file is as it was. The file it replaces is kept as "<name>.bak".
    bool save(const std::filesystem::path& jsonPath, int tries = 6);
    // True once after a save that first had to take in a file locked until then.
    bool takeMerged() { return std::exchange(m_merged, false); }

    // A copy of the progress as it is at the first start of each day, in "backups" beside it
    // ("progress-20261219.json"), the last `keep` days kept. The .bak is replaced at every mark, so it does
    // not protect from many marks set by mistake; these do. Taken back from the menu (restore), or by hand
    // over progress.json. False: no copy made (there is one for that day, or it failed).
    static bool keepDatedCopy(const std::filesystem::path& jsonPath, const std::string& day, int keep = 5);
    static std::string today();  // "20261219"
    static std::string now();    // "20261219-140512"

    // The copies of the "backups" folder, newest first; the files with other names are left out.
    static std::vector<ProgressCopy> copies(const std::filesystem::path& jsonPath);
    // The copy takes the place of the whole progress, on the disk then here. The progress it replaces is first
    // written beside the others ("before-restore-<stamp>.json", the last `keep` kept), unless a copy already holds
    // the same: trying several copies in turn must not push out the one of the start. False: nothing changed.
    bool restore(const std::filesystem::path& jsonPath, const ProgressCopy& copy, const std::string& stamp, int keep = 3);

    static bool parse(const std::string& text, std::unordered_set<std::string>& out);
    // The whole keys still readable in a cut or damaged file
    static void salvage(const std::string& text, std::unordered_set<std::string>& out);

private:
    std::string text() const;
    bool m_locked = false;
    bool m_merged = false;
};

}  // namespace lmap
