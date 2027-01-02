#include "config.h"
#include "ui_strings.h"
#include "json_mini.h"
#include "pad_menu.h"
#include "map_pad.h"
#include "safe_file.h"
#include "vicehook_dyn.h"
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <sstream>

namespace lmap {

namespace {
std::string trim(const std::string& s) {
    size_t a = 0;
    while (a < s.size() && std::isspace(static_cast<unsigned char>(s[a]))) ++a;
    size_t b = s.size();
    while (b > a && std::isspace(static_cast<unsigned char>(s[b - 1]))) --b;
    return s.substr(a, b - a);
}

std::string toLower(std::string s) {
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

bool parseBool(const std::string& v, bool def) {
    std::string l = toLower(trim(v));
    if (l == "1" || l == "true" || l == "yes" || l == "on") return true;
    if (l == "0" || l == "false" || l == "no" || l == "off") return false;
    return def;
}
}  // namespace

UINT Config::parseKeyName(const std::string& name, UINT fallback) {
    std::string u = trim(name);
    for (char& c : u) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    if (u.empty() || u == "NONE") return 0;
    if (u.size() == 1 && ((u[0] >= 'A' && u[0] <= 'Z') || (u[0] >= '0' && u[0] <= '9'))) {
        return static_cast<UINT>(u[0]);
    }
    if (u.size() >= 2 && u[0] == 'F') {
        int n = std::atoi(u.c_str() + 1);
        if (n >= 1 && n <= 12) return static_cast<UINT>(VK_F1 + n - 1);
    }
    if (u == "HOME") return VK_HOME;
    if (u == "END") return VK_END;
    if (u == "PGUP" || u == "PAGEUP") return VK_PRIOR;
    if (u == "PGDN" || u == "PAGEDOWN") return VK_NEXT;
    if (u == "TAB") return VK_TAB;
    if (u == "DELETE" || u == "DEL") return VK_DELETE;
    if (u.rfind("0X", 0) == 0) {
        return static_cast<UINT>(std::strtoul(u.c_str() + 2, nullptr, 16));
    }
    return fallback;
}

std::string Config::keyName(UINT vk) {
    if (vk == 0) return "none";
    if ((vk >= 'A' && vk <= 'Z') || (vk >= '0' && vk <= '9')) return std::string(1, static_cast<char>(vk));
    if (vk >= VK_F1 && vk <= VK_F12) return "F" + std::to_string(vk - VK_F1 + 1);
    switch (vk) {
        case VK_HOME: return "HOME";
        case VK_END: return "END";
        case VK_PRIOR: return "PAGEUP";
        case VK_NEXT: return "PAGEDOWN";
        case VK_TAB: return "TAB";
        case VK_DELETE: return "DELETE";
        default: break;
    }
    char buf[8];
    std::snprintf(buf, sizeof(buf), "0x%02X", vk & 0xFF);
    return buf;
}

std::wstring Config::keyLabel(const std::string& name) {
    const UINT vk = parseKeyName(name, 0);
    if (vk == 0) return L"\x2013";
    if (name.size() > 2 && (name[1] == 'x' || name[1] == 'X')) {
        wchar_t text[32] = {};
        if (GetKeyNameTextW(static_cast<LONG>(MapVirtualKeyW(vk, MAPVK_VK_TO_VSC) << 16), text, 32) > 0) return text;
    }
    return std::wstring(name.begin(), name.end());
}

namespace {
struct KeySlot {
    UINT Config::*key;
    std::string Config::*name;
    const char* iniKey;
};
constexpr KeySlot kKeySlots[kKeyActions] = {
    {&Config::menuKey, &Config::menuKeyName, "menu_key"},
    {&Config::overlayToggleKey, &Config::overlayToggleKeyName, "overlay_toggle_key"},
    {&Config::quickCollectKey, &Config::quickCollectKeyName, "quick_collect_key"},
    {&Config::quickTeleportKey, &Config::quickTeleportKeyName, "quick_teleport_key"},
    {&Config::quickSourceKey, &Config::quickSourceKeyName, "quick_source_key"},
    {&Config::routeKey, &Config::routeKeyName, "route_key"},
    {&Config::photoKey, &Config::photoKeyName, "photo_key"},
    {&Config::hideFoundKey, &Config::hideFoundKeyName, "hide_found_key"},
};
const KeySlot& slotOf(KeyAction a) { return kKeySlots[static_cast<int>(a)]; }
}  // namespace

UINT Config::key(KeyAction a) const { return this->*slotOf(a).key; }
const std::string& Config::keyNameOf(KeyAction a) const { return this->*slotOf(a).name; }

void Config::setKey(KeyAction a, UINT vk) {
    this->*slotOf(a).key = vk;
    this->*slotOf(a).name = keyName(vk);
}

void Config::resetKeys() {
    const Config fresh;
    for (const auto& s : kKeySlots) {
        this->*s.key = fresh.*s.key;
        this->*s.name = fresh.*s.name;
    }
}

void Config::parseKeys() {
    menuKey          = parseKeyName(menuKeyName, 'N');
    overlayToggleKey = parseKeyName(overlayToggleKeyName, 'O');
#ifdef _WIN32
    quickCollectKey  = parseKeyName(quickCollectKeyName, 'C');
#else
    quickCollectKey  = parseKeyName(quickCollectKeyName, 'T');
#endif
    quickTeleportKey = parseKeyName(quickTeleportKeyName, 'G');
    quickSourceKey   = parseKeyName(quickSourceKeyName, VK_TAB);
    routeKey         = parseKeyName(routeKeyName, 'U');
    photoKey         = parseKeyName(photoKeyName, 0);
    hideFoundKey     = parseKeyName(hideFoundKeyName, 0);
    dropSharedKeys();
}

// The menu never gives one key to two actions, a hand-written .ini can. The menu keeps its key (nothing else
// opens it), then a key the player chose goes before a default one; the other action is left without.
void Config::dropSharedKeys() {
    const Config fresh;
    const auto rank = [&](int i) {
        if (static_cast<KeyAction>(i) == KeyAction::Menu) return 0;
        if (static_cast<KeyAction>(i) == KeyAction::Source && !sourceChoice()) return 3;  // no source to change
        return this->*kKeySlots[i].key != fresh.*kKeySlots[i].key ? 1 : 2;
    };
    for (int i = 0; i < kKeyActions; ++i) {
        for (int j = i + 1; j < kKeyActions; ++j) {
            const UINT vk = this->*kKeySlots[i].key;
            if (vk == 0 || vk != this->*kKeySlots[j].key) continue;
            const int out = rank(j) < rank(i) ? i : j, kept = out == i ? j : i;
            vh::log("Settings: %s and %s have the same key, only %s keeps it", kKeySlots[i].iniKey, kKeySlots[j].iniKey,
                    kKeySlots[kept].iniKey);
            setKey(static_cast<KeyAction>(out), 0);
        }
    }
}

std::string Config::normalizeLanguage(const std::string& value) {
    std::string v = value;
    while (!v.empty() && (v.back() == ' ' || v.back() == '\t' || v.back() == '\r')) v.pop_back();
    while (!v.empty() && (v.front() == ' ' || v.front() == '\t')) v.erase(v.begin());
    std::string l = v;
    std::transform(l.begin(), l.end(), l.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    if (l == "en" || l == "english") return "en";
    if (l == "fr" || l == "french") return "fr";
    if (l == "de" || l == "german" || l == "deutsch") return "de";
    if (l == "ru" || l == "russian") return "ru";
    if (l == "zh" || l == "cn" || l == "chinese" || l == "zh-cn" || l == "zh_cn" || l == "zh-hans") return "zh";
    return v;
}

void Config::resolveLanguage(const std::filesystem::path& langDir) {
    if (uiLanguage.empty()) uiLanguage = chooseInitialLanguage(langDir);
    if (!sourceInIni && isChinese()) source = MapSource::Gamersky;
}

const char* Config::iconStyleName(int style) {
    constexpr const char* names[kIconStyles] = {"neon", "arcade", "stickers", "ember"};
    return names[std::clamp(style, 0, kIconStyles - 1)];
}

const char* Config::iconSetName(int set) {
    constexpr const char* names[kIconSets] = {"theme", "game", "dots", "dark"};
    return names[std::clamp(set, 0, kIconSets - 1)];
}

const char* Config::iconAtlasName(int atlas) {
    return atlas < kIconStyles ? iconStyleName(atlas) : atlas == kIconStyles ? "game" : "dots";
}

bool Config::load(const std::filesystem::path& iniPath) {
    parseKeys();
    std::string content;
    const FileRead read = readWholeFile(iniPath, content, 2000);
    unread = read == FileRead::Locked;
    if (unread) {
        // Held by another program (antivirus, sync): the defaults for this session, nothing written, and no
        // question of the guide asked again over answers that are in the file
        minimapAsked = true;
        if (updateCheck < 0) updateCheck = 0;
        return false;
    }
    content = textAsUtf8(content);
    std::istringstream f(content);
    if (read == FileRead::Absent) {
        setupDone = false;  // an .ini without "setup_done" is from before the guide: already set up
        save(iniPath);
        return false;
    }
    int known = 0, written = 0;  // lines with a setting the mod knows, lines other than empty ones and comments
    std::string line;
    while (std::getline(f, line)) {
        std::string t = trim(line);
        if (t.empty() || t[0] == '#' || t[0] == ';' || t[0] == '[') continue;
        ++written;
        size_t eq = t.find('=');
        if (eq == std::string::npos) continue;
        std::string k = toLower(trim(t.substr(0, eq)));
        std::string v = trim(t.substr(eq + 1));

        bool isKey = false;
        for (const auto& s : kKeySlots) {
            if (k != s.iniKey) continue;
            this->*s.name = v;
            isKey = true;
        }
        if (isKey) {
            ++known;
            continue;
        }
        // "nan" or "inf" written by hand would pass through the bounds below
        if (const std::string l = toLower(v); l.find("nan") != std::string::npos || l.find("inf") != std::string::npos) continue;
        ++known;
        if (k == "ui_language" || k == "language") {
            uiLanguage = normalizeLanguage(v);
        } else if (k == "source") {
            sourceInIni = true;
            std::string l = toLower(v);
            if (l == "mapgenie" || l == "en") source = MapSource::MapGenie;
            else if (l == "both" || l == "all") source = MapSource::Both;
            else source = MapSource::Gamersky;
        } else if (k == "overlay_enabled") {
            overlayEnabled = parseBool(v, true);
        } else if (k == "pause_map_renderer") {
            nativeMapPins = toLower(v) == "game";
        } else if (k == "pause_map_overflow") {
            overlayOverflow = toLower(v) != "hide";
        } else if (k == "show_detail_on_hover") {
            showDetailOnHover = parseBool(v, true);
        } else if (k == "hide_collected") {
            hideCollected = parseBool(v, false);
        } else if (k == "show_nearby_hud") {
            showNearbyHud = parseBool(v, false);
        } else if (k == "show_map_banner") {
            showMapBanner = parseBool(v, true);
        } else if (k == "show_tracker") {
            showTracker = parseBool(v, true);
        } else if (k == "minimap_mode") {
            const std::string l = toLower(v);
            minimapMode = l == "mod" ? MinimapMode::Mod : l == "off" ? MinimapMode::Off : MinimapMode::Game;
        } else if (k == "minimap_size") {
            minimapSize = toLower(v) == "large" ? MinimapSize::Large : MinimapSize::Normal;
        } else if (k == "minimap_rect_x") {
            minimapRectX = std::clamp(static_cast<float>(std::atof(v.c_str())), 0.0f, 1.0f);
        } else if (k == "minimap_rect_y") {
            minimapRectY = std::clamp(static_cast<float>(std::atof(v.c_str())), 0.0f, 1.0f);
        } else if (k == "minimap_rect_w") {
            minimapRectW = std::clamp(static_cast<float>(std::atof(v.c_str())), 0.05f, 0.5f);
        } else if (k == "minimap_rect_h") {
            minimapRectH = std::clamp(static_cast<float>(std::atof(v.c_str())), 0.05f, 0.5f);
        } else if (k == "minimap_sway") {
            float s2[2] = {};
            if (std::sscanf(v.c_str(), "%f %f", &s2[0], &s2[1]) == 2) {
                minimapSwayX = std::clamp(s2[0], -0.1f, 0.1f);
                minimapSwayY = std::clamp(s2[1], -0.1f, 0.1f);
            }
        } else if (k == "minimap_anchor") {
            float a2[2] = {};
            if (std::sscanf(v.c_str(), "%f %f", &a2[0], &a2[1]) == 2) {
                minimapAnchorX = std::clamp(a2[0], 0.0f, 1.0f);
                minimapAnchorY = std::clamp(a2[1], 0.0f, 1.0f);
            }
        } else if (k == "minimap_view") {
            float v4[4] = {};
            if (std::sscanf(v.c_str(), "%f %f %f %f", &v4[0], &v4[1], &v4[2], &v4[3]) == 4 && v4[2] > v4[0] + 0.05f &&
                v4[3] > v4[1] + 0.05f) {
                minimapViewX0 = v4[0]; minimapViewY0 = v4[1]; minimapViewX1 = v4[2]; minimapViewY1 = v4[3];
            }
        } else if (k == "minimap_icon_scale") {
            minimapIconScale = std::clamp(static_cast<float>(std::atof(v.c_str())), 0.4f, 2.0f);
        } else if (k == "route_next") {
            routeNext = parseBool(v, true);
        } else if (k == "route_slot") {
            routeSlot = std::clamp(std::atoi(v.c_str()), 0, 255);
        } else if (k == "tour_length") {
            tourLength = std::clamp(std::atoi(v.c_str()), 5, 20);
        } else if (k == "pad_menu") {
            padMenu = parseBool(v, true);
        } else if (k == "pad_menu_combo") {
            padMenuCombo = padComboFromName(v, 0);
        } else if (k == "playstation_hid") {
            playstationHid = parseBool(v, true);
        } else if (k == "map_pad_collect") {
            mapPadCollect = mapPadButtonFromName(v, 0x8000);
        } else if (k == "map_pad_teleport") {
            mapPadTeleport = mapPadButtonFromName(v, 0x4000);
        } else if (k == "show_districts") {
            showDistricts = parseBool(v, true);
        } else if (k == "search_circle") {
            searchCircleM = std::clamp(std::atoi(v.c_str()), 0, 500);
        } else if (k == "blip_names") {
            blipNames = parseBool(v, true);
        } else if (k == "vise_icons") {
            viseIcons = parseBool(v, true);
        } else if (k == "minimap_blips") {
            minimapBlips = std::clamp(std::atoi(v.c_str()), 0, 40);
        } else if (k == "minimap_blip_range") {
            minimapBlipRange = std::clamp(std::atoi(v.c_str()), 20, 5000);
        } else if (k == "minimap_blip_style") {
            if (!v.empty()) minimapBlipStyle = v;
        } else if (k == "cursor_probe") {
            cursorProbe = std::clamp(std::atoi(v.c_str()), 0, kCursorProbeMax);
        } else if (k == "overlay_copy") {
            overlayCopy = parseBool(v, false) ? 1 : 0;
        } else if (k == "stat_probe") {
            statProbe = parseBool(v, false);
        } else if (k == "minimap_blip_catalog") {
            minimapBlipCatalog = parseBool(v, false);
        } else if (k == "game_sync") {
            gameSync = parseBool(v, true);
        } else if (k == "tracker_x") {
            trackerX = std::clamp(static_cast<float>(std::atof(v.c_str())), -1.0f, 16384.0f);
        } else if (k == "tracker_y") {
            trackerY = std::clamp(static_cast<float>(std::atof(v.c_str())), -1.0f, 16384.0f);
        } else if (k == "nearby_x") {
            nearbyX = std::clamp(static_cast<float>(std::atof(v.c_str())), -1.0f, 16384.0f);
        } else if (k == "nearby_y") {
            nearbyY = std::clamp(static_cast<float>(std::atof(v.c_str())), -1.0f, 16384.0f);
        } else if (k == "tracker_corner") {
            if (v == "top-left") trackerCorner = 0;
            else if (v == "bottom-left") trackerCorner = 2;
            else if (v == "bottom-right") trackerCorner = 3;
            else trackerCorner = 1;
        } else if (k == "icon_style") {
            for (int i = 0; i < kIconStyles; ++i) if (v == iconStyleName(i)) iconStyle = i;
        } else if (k == "icon_set") {
            for (int i = 0; i < kIconSets; ++i) if (v == iconSetName(i)) iconSet = i;
        } else if (k == "pin_rest") {
            pinRestSec = std::clamp(static_cast<float>(std::atof(v.c_str())), 0.0f, 5.0f);
        } else if (k == "ui_scale") {
            uiScale = std::clamp(static_cast<float>(std::atof(v.c_str())), 0.8f, 1.5f);
        } else if (k == "icon_scale") {
            iconScale = std::clamp(static_cast<float>(std::atof(v.c_str())), 0.5f, 2.0f);
        } else if (k == "overlay_opacity") {
            overlayOpacity = std::clamp(static_cast<float>(std::atof(v.c_str())), 0.3f, 1.0f);
        } else if (k == "menu_opacity") {
            menuOpacity = std::clamp(static_cast<float>(std::atof(v.c_str())), 0.4f, 1.0f);
        } else if (k == "minimap_turn_delay_ms") {
            minimapTurnDelayMs = std::clamp(std::atoi(v.c_str()), -100, 150);
        } else if (k == "minimap_delay_ms") {
            minimapDelayMs = std::clamp(std::atoi(v.c_str()), 0, 150);
        } else if (k == "sync_delay_ms") {
            syncDelayMs = std::clamp(std::atoi(v.c_str()), -50, 150);
        } else if (k == "update_check") {
            updateCheck = parseBool(v, false) ? 1 : 0;
        } else if (k == "minimap_asked") {
            minimapAsked = parseBool(v, false);
        } else if (k == "setup_done") {
            setupDone = parseBool(v, true);
        } else if (k == "truekeys_told") {
            trueKeysTold = parseBool(v, false);
        } else if (k == "surveys") {
            surveys = parseBool(v, false);
        } else if (k == "achievement_notice") {
            achievementNotice = parseBool(v, true);
        } else if (k == "badge_notice") {
            badgeNotice = parseBool(v, true);
        } else if (k == "collect_sound") {
            collectSound = parseBool(v, true);
        } else if (k == "auto_sync") {
            autoSync = parseBool(v, false);
        } else if (k == "offset_wx") {
            offsetWx = std::clamp(std::atof(v.c_str()), -500.0, 500.0);
        } else if (k == "offset_wy") {
            offsetWy = std::clamp(std::atof(v.c_str()), -500.0, 500.0);
        } else if (k == "cal_ax") {
            double val = std::atof(v.c_str());
            if (std::fabs(val) > 1e-9) cal.ax = val;
        } else if (k == "cal_bx") {
            cal.bx = std::atof(v.c_str());
        } else if (k == "cal_ay") {
            double val = std::atof(v.c_str());
            if (std::fabs(val) > 1e-9) cal.ay = val;
        } else if (k == "cal_by") {
            cal.by = std::atof(v.c_str());
        } else {
            --known;
        }
    }
    // Something there, but nothing the mod knows (empty lines aside): kept beside it before the first save
    // writes the defaults over it
    if (known == 0 && written > 0) {
        unreadable = writeWholeFile(withSuffix(iniPath, L".unreadable"), content);
    }
    parseKeys();
    return true;
}

std::string Config::textAsUtf8(const std::string& text) {
    if (text.size() >= 3 && text.compare(0, 3, "\xEF\xBB\xBF") == 0) return text.substr(3);
    // UTF-16 as Notepad can save it: turned into UTF-8
    if (text.size() >= 2 && static_cast<unsigned char>(text[0]) == 0xFF && static_cast<unsigned char>(text[1]) == 0xFE) {
        std::wstring wide((text.size() - 2) / 2, L'\0');
        for (size_t i = 0; i < wide.size(); ++i) {
            wide[i] = static_cast<wchar_t>(static_cast<unsigned char>(text[2 + 2 * i]) |
                                           (static_cast<unsigned char>(text[3 + 2 * i]) << 8));
        }
        const int n = WideCharToMultiByte(CP_UTF8, 0, wide.data(), static_cast<int>(wide.size()), nullptr, 0, nullptr, nullptr);
        std::string out(n > 0 ? n : 0, '\0');
        if (n > 0) WideCharToMultiByte(CP_UTF8, 0, wide.data(), static_cast<int>(wide.size()), out.data(), n, nullptr, nullptr);
        return out;
    }
    return text;
}

bool Config::minimapRectCustom() const {
    const Config def;
    const auto differs = [](float a, float b) { return std::fabs(a - b) > 1e-4f; };
    return differs(minimapRectX, def.minimapRectX) || differs(minimapRectY, def.minimapRectY) ||
           differs(minimapRectW, def.minimapRectW) || differs(minimapRectH, def.minimapRectH);
}

void Config::minimapFrame(float viewW, float viewH, float& x, float& y, float& w, float& h) const {
    if (minimapRectCustom()) {
        x = minimapRectX * viewW;
        y = minimapRectY * viewH;
        w = minimapRectW * viewW;
        h = minimapRectH * viewH;
        return;
    }
    // The game's HUD is sized by the screen's height and set in its bottom left corner, whatever the
    // width (measured at 3440 x 1440, and Logard0's 16:9 frame agrees). Narrower than 16:9, the width rules.
    const float unit = std::min(viewH, viewW * 9.0f / 16.0f);
    const bool large = minimapSize == MinimapSize::Large;
    x = (large ? 0.0292f : 0.0306f) * unit;
    w = (large ? 0.3861f : 0.2771f) * unit;
    h = (large ? 0.2139f : 0.1542f) * unit;
    y = viewH - 0.0271f * unit - h;
}

bool Config::save(const std::filesystem::path& iniPath) const {
    if (unread) return false;
    std::ostringstream f;

    const char* srcStr = source == MapSource::MapGenie ? "mapgenie"
                       : (source == MapSource::Both ? "both" : "gamersky");

    f << "# LeonidaNativeMap configuration (Native World Map Overlay - Keyboard & Mouse)\n";
    f << "# Hotkeys: A-Z, 0-9, F1-F12, Home, End, PageUp, PageDown, Tab, or none. Also chosen in the menu, Settings tab\n";
    f << "# Live motion-sync tuning on native map: '[' (-5ms) and ']' (+5ms)\n\n";
    f << "[keys]\n";
    for (const auto& s : kKeySlots) f << s.iniKey << "=" << this->*s.name << "\n";
    f << "\n";

    f << "[overlay]\n";
    f << "ui_language=" << (uiLanguage.empty() ? "en" : uiLanguage) << "\n";
    f << "source=" << srcStr << "\n";
    f << "overlay_enabled=" << (overlayEnabled ? 1 : 0) << "\n";
    f << "pause_map_renderer=" << (nativeMapPins ? "game" : "overlay") << "\n";
    f << "pause_map_overflow=" << (overlayOverflow ? "overlay" : "hide") << "\n";
    f << "show_detail_on_hover=" << (showDetailOnHover ? 1 : 0) << "\n";
    f << "hide_collected=" << (hideCollected ? 1 : 0) << "\n";
    f << "show_nearby_hud=" << (showNearbyHud ? 1 : 0) << "\n";
    f << "show_map_banner=" << (showMapBanner ? 1 : 0) << "\n";
    f << "show_tracker=" << (showTracker ? 1 : 0) << "\n";
    {
        const char* corners[] = {"top-left", "top-right", "bottom-left", "bottom-right"};
        f << "tracker_corner=" << corners[std::clamp(trackerCorner, 0, 3)] << "\n";
    }
    f << "game_sync=" << (gameSync ? 1 : 0) << "\n";
    {
        const char* modes[] = {"game", "mod", "off"};
        f << "minimap_mode=" << modes[static_cast<int>(minimapMode)] << "\n";
    }
    f << "minimap_size=" << (minimapSize == MinimapSize::Large ? "large" : "normal") << "\n";
    if (minimapRectCustom()) {
        f << "minimap_rect_x=" << minimapRectX << "\n";
        f << "minimap_rect_y=" << minimapRectY << "\n";
        f << "minimap_rect_w=" << minimapRectW << "\n";
        f << "minimap_rect_h=" << minimapRectH << "\n";
    }
    f << "minimap_icon_scale=" << minimapIconScale << "\n";
    f << "minimap_view=" << minimapViewX0 << " " << minimapViewY0 << " " << minimapViewX1 << " " << minimapViewY1 << "\n";
    f << "minimap_anchor=" << minimapAnchorX << " " << minimapAnchorY << "\n";
    f << "minimap_sway=" << minimapSwayX << " " << minimapSwayY << "\n";
    if (!blipNames) f << "blip_names=0\n";
    if (!viseIcons) f << "vise_icons=0\n";
    if (!routeNext) f << "route_next=0\n";
    if (routeSlot != 2) f << "route_slot=" << routeSlot << "\n";
    if (tourLength != 10) f << "tour_length=" << tourLength << "\n";
    f << "pad_menu=" << (padMenu ? 1 : 0) << "\n";
    f << "pad_menu_combo=" << padComboName(padMenuCombo) << "\n";
    f << "playstation_hid=" << (playstationHid ? 1 : 0) << "\n";
    f << "map_pad_collect=" << mapPadButtonName(mapPadCollect) << "\n";
    f << "map_pad_teleport=" << mapPadButtonName(mapPadTeleport) << "\n";
    if (!showDistricts) f << "show_districts=0\n";
    if (searchCircleM != 0) f << "search_circle=" << searchCircleM << "\n";
    f << "minimap_blips=" << minimapBlips << "\n";
    f << "minimap_blip_range=" << minimapBlipRange << "\n";
    f << "minimap_blip_style=" << minimapBlipStyle << "\n";
    if (minimapBlipCatalog) f << "minimap_blip_catalog=1\n";
    if (overlayCopy >= 0) f << "overlay_copy=" << overlayCopy << "\n";
    if (statProbe) f << "stat_probe=1\n";
    if (cursorProbe) f << "cursor_probe=" << cursorProbe << "\n";
    f << "tracker_x=" << trackerX << "\n";
    f << "tracker_y=" << trackerY << "\n";
    if (nearbyX >= 0.0f && nearbyY >= 0.0f) f << "nearby_x=" << nearbyX << "\nnearby_y=" << nearbyY << "\n";
    f << "icon_scale=" << iconScale << "\n";
    f << "ui_scale=" << uiScale << "\n";
    f << "pin_rest=" << pinRestSec << "\n";
    f << "icon_style=" << iconStyleName(iconStyle) << "\n";
    f << "icon_set=" << iconSetName(iconSet) << "\n";
    f << "overlay_opacity=" << overlayOpacity << "\n";
    f << "menu_opacity=" << menuOpacity << "\n";
    f << "sync_delay_ms=" << syncDelayMs << "\n";
    f << "minimap_delay_ms=" << minimapDelayMs << "\n";
    f << "minimap_turn_delay_ms=" << minimapTurnDelayMs << "\n";
    if (updateCheck >= 0) f << "update_check=" << updateCheck << "\n";
    f << "setup_done=" << (setupDone ? 1 : 0) << "\n";
    f << "minimap_asked=" << (minimapAsked ? 1 : 0) << "\n";
    if (trueKeysTold) f << "truekeys_told=1\n";
    f << "surveys=" << (surveys ? 1 : 0) << "\n";
    f << "achievement_notice=" << (achievementNotice ? 1 : 0) << "\n";
    f << "badge_notice=" << (badgeNotice ? 1 : 0) << "\n";
    f << "collect_sound=" << (collectSound ? 1 : 0) << "\n";
    f << "auto_sync=" << (autoSync ? 1 : 0) << "\n\n";

    f << "[calibration]\n";
    char buf[256];
    std::snprintf(buf, sizeof(buf),
                  "offset_wx=%.2f\noffset_wy=%.2f\ncal_ax=%.12e\ncal_bx=%.10f\ncal_ay=%.12e\ncal_by=%.10f\n",
                  offsetWx, offsetWy, cal.ax, cal.bx, cal.ay, cal.by);
    f << buf;
    std::string content;
    for (const char c : f.str()) {
        if (c == '\n') content += '\r';
        content += c;
    }
    return writeWholeFile(iniPath, content, true);  // the settings before this change stay in "<name>.bak"
}

bool ProgressStore::parse(const std::string& text, std::unordered_set<std::string>& out) {
    Json root;
    if (!Json::parse(text, root)) return false;
    const auto* arr = root.get("collected");
    if (!arr || !arr->isArray()) return false;
    for (const auto& el : arr->arr) {
        if (el.isString()) out.insert(el.str);
    }
    return true;
}

void ProgressStore::salvage(const std::string& text, std::unordered_set<std::string>& out) {
    // Keys look like "mg:1091661": letters, a colon, digits, both quotes there
    for (size_t at = text.find('"'); at != std::string::npos; at = text.find('"', at + 1)) {
        size_t i = at + 1;
        const size_t letters = i;
        while (i < text.size() && text[i] >= 'a' && text[i] <= 'z') ++i;
        if (i == letters || i - letters > 4 || i >= text.size() || text[i] != ':') continue;
        const size_t digits = ++i;
        while (i < text.size() && text[i] >= '0' && text[i] <= '9') ++i;
        if (i == digits || i - digits > 12 || i >= text.size() || text[i] != '"') continue;
        out.insert(text.substr(letters, i - letters));
    }
}

ProgressLoad ProgressStore::load(const std::filesystem::path& jsonPath, DWORD waitMs) {
    collected.clear();
    std::string content, other;
    const FileRead read = readWholeFile(jsonPath, content, waitMs);
    const auto tmp = withSuffix(jsonPath, L".tmp"), bak = withSuffix(jsonPath, L".bak");
    m_locked = read == FileRead::Locked;
    if (m_locked) {  // the backup meanwhile, to have something to show
        if (readWholeFile(bak, other) == FileRead::Read) salvage(other, collected);
        return ProgressLoad::Locked;
    }
    if (read == FileRead::Read && parse(content, collected)) {
        DeleteFileW(tmp.c_str());  // left by a save cut short: out of date now
        return ProgressLoad::Read;
    }

    if (read == FileRead::Absent) {
        // Stopped in the middle of a save, between the old file and the new one. Without its
        // temporary file, the file was taken away (antivirus, sync, by hand) and its backup is the progress:
        // left there, the second save from now would replace it with a nearly empty one. Without a backup
        // either it is a new installation, or a progress deleted on purpose (both files, as the README says).
        if (readWholeFile(tmp, other, waitMs) != FileRead::Read) {
            if (readWholeFile(bak, other, waitMs) != FileRead::Read) return ProgressLoad::Absent;
            if (!parse(other, collected)) {
                collected.clear();
                salvage(other, collected);
            }
            if (collected.empty()) return ProgressLoad::Absent;
            writeWholeFile(jsonPath, text());  // the .bak stays as it is
            return ProgressLoad::Restored;
        }
        if (!parse(other, collected)) {
            collected.clear();
            salvage(other, collected);
            if (readWholeFile(bak, other, waitMs) == FileRead::Read) salvage(other, collected);
        }
    } else {
        SYSTEMTIME t{};
        GetLocalTime(&t);
        wchar_t suffix[64];
        std::swprintf(suffix, 64, L".damaged-%04u%02u%02u-%02u%02u%02u", t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond);
        CopyFileW(jsonPath.c_str(), withSuffix(jsonPath, suffix).c_str(), FALSE);
        collected.clear();
        salvage(content, collected);
        if (readWholeFile(bak, other, waitMs) == FileRead::Read) salvage(other, collected);
    }
    if (!collected.empty()) writeWholeFile(jsonPath, text());  // the .bak stays as it is
    return ProgressLoad::Damaged;
}

std::string ProgressStore::today() {
    SYSTEMTIME t{};
    GetLocalTime(&t);
    char day[16];
    std::snprintf(day, sizeof(day), "%04u%02u%02u", static_cast<unsigned>(t.wYear), static_cast<unsigned>(t.wMonth),
                  static_cast<unsigned>(t.wDay));
    return day;
}

std::string ProgressStore::now() {
    SYSTEMTIME t{};
    GetLocalTime(&t);
    char text[32];
    std::snprintf(text, sizeof(text), "%04u%02u%02u-%02u%02u%02u", static_cast<unsigned>(t.wYear), static_cast<unsigned>(t.wMonth),
                  static_cast<unsigned>(t.wDay), static_cast<unsigned>(t.wHour), static_cast<unsigned>(t.wMinute),
                  static_cast<unsigned>(t.wSecond));
    return text;
}

namespace {

constexpr const char* kDatedHead = "progress-";
constexpr const char* kBeforeHead = "before-restore-";

// The stamp of a copy's file name, digits where `shape` has a 0; empty for any other file
std::string copyStamp(const std::string& name, const std::string& head, const std::string& shape) {
    static const std::string tail = ".json";
    if (name.size() != head.size() + shape.size() + tail.size()) return {};
    if (name.compare(0, head.size(), head) != 0 || name.compare(head.size() + shape.size(), tail.size(), tail) != 0) return {};
    const std::string stamp = name.substr(head.size(), shape.size());
    for (size_t i = 0; i < shape.size(); ++i) {
        if (shape[i] == '0' ? stamp[i] < '0' || stamp[i] > '9' : stamp[i] != shape[i]) return {};
    }
    return stamp;
}
std::string datedStamp(const std::string& name) { return copyStamp(name, kDatedHead, "00000000"); }
std::string beforeStamp(const std::string& name) { return copyStamp(name, kBeforeHead, "00000000-000000"); }

// In UTF-8: string() throws for a name the system's code page does not have
std::vector<std::string> fileNames(const std::filesystem::path& dir) {
    std::vector<std::string> names;
    std::error_code ec;
    for (std::filesystem::directory_iterator it(dir, ec), end; !ec && it != end; it.increment(ec)) {
        const auto name = it->path().filename().u8string();
        names.emplace_back(name.begin(), name.end());
    }
    std::sort(names.begin(), names.end());
    return names;
}

// Only the names given by the mod are ever deleted: what the player puts there stays
void keepLast(const std::filesystem::path& dir, std::string (*stampOf)(const std::string&), int keep) {
    std::vector<std::string> found;
    for (auto& name : fileNames(dir)) {
        if (!stampOf(name).empty()) found.push_back(std::move(name));
    }
    for (size_t i = 0; i + static_cast<size_t>(keep > 1 ? keep : 1) < found.size(); ++i) {
        const auto old = dir / found[i];
        DeleteFileW(old.c_str());
    }
}

}  // namespace

std::vector<ProgressCopy> ProgressStore::copies(const std::filesystem::path& jsonPath) {
    const auto dir = jsonPath.parent_path() / "backups";
    std::vector<ProgressCopy> out;
    for (const auto& name : fileNames(dir)) {
        ProgressCopy copy;
        copy.stamp = datedStamp(name);
        if (copy.stamp.empty()) copy.stamp = beforeStamp(name);
        if (copy.stamp.empty()) continue;
        std::string content;
        copy.readable = readWholeFile(dir / name, content) == FileRead::Read && parse(content, copy.collected) && !copy.collected.empty();
        out.push_back(std::move(copy));
    }
    std::sort(out.begin(), out.end(), [](const ProgressCopy& a, const ProgressCopy& b) { return a.stamp > b.stamp; });
    return out;
}

bool ProgressStore::restore(const std::filesystem::path& jsonPath, const ProgressCopy& copy, const std::string& stamp, int keep) {
    if (m_locked || !copy.readable) return false;  // locked: what would be replaced was never read
    const auto dir = jsonPath.parent_path() / "backups";
    const auto before = dir / (kBeforeHead + stamp + ".json");
    const auto kept = copies(jsonPath);
    const bool aside = !collected.empty() && std::none_of(kept.begin(), kept.end(), [&](const ProgressCopy& c) {
        return c.readable && c.collected == collected;
    });
    if (aside && !writeWholeFile(before, text())) return false;
    ProgressStore restored;
    restored.collected = copy.collected;
    if (!restored.save(jsonPath)) {
        if (aside) DeleteFileW(before.c_str());
        return false;
    }
    collected = std::move(restored.collected);
    keepLast(dir, beforeStamp, keep);
    return true;
}

bool ProgressStore::keepDatedCopy(const std::filesystem::path& jsonPath, const std::string& day, int keep) {
    namespace fs = std::filesystem;
    const fs::path dir = jsonPath.parent_path() / "backups";
    const std::string name = kDatedHead + day + ".json";
    if (datedStamp(name).empty()) return false;
    std::error_code ec;
    if (fs::exists(dir / name, ec)) return false;
    fs::create_directories(dir, ec);
    // Copied under another name first: a copy cut short is never taken for the copy of that day
    const fs::path target = dir / name, part = dir / (name + ".tmp");
    if (!CopyFileW(jsonPath.c_str(), part.c_str(), FALSE)) return false;
    SetFileAttributesW(part.c_str(), FILE_ATTRIBUTE_NORMAL);  // a copy of a protected file is protected too
    if (!MoveFileExW(part.c_str(), target.c_str(), MOVEFILE_REPLACE_EXISTING)) {
        DeleteFileW(part.c_str());
        return false;
    }
    keepLast(dir, datedStamp, keep);
    return true;
}

std::string ProgressStore::text() const {
    std::string out = "{\"collected\":[";
    bool first = true;
    for (const auto& k : collected) {
        if (!first) out += ',';
        first = false;
        out += Json::escape(k);
    }
    return out + "]}";
}

bool ProgressStore::save(const std::filesystem::path& jsonPath, int tries) {
    if (m_locked) {  // what it holds was never read: taken in first
        ProgressStore disk;
        if (disk.load(jsonPath, 0) == ProgressLoad::Locked) return false;
        m_locked = false;
        m_merged = true;
        collected.insert(disk.collected.begin(), disk.collected.end());
    }
    return writeWholeFile(jsonPath, text(), true, tries);
}

}  // namespace lmap
