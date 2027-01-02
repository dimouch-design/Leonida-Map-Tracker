#include "map_data.h"
#include "box_watch.h"
#include "gamersky_fold.h"
#include "icon_pixels.h"
#include "game_progress.h"
#include "search_circle.h"
#include "json_mini.h"
#include "safe_file.h"
#include "vicehook_dyn.h"
#include <windows.h>
#include <algorithm>
#include <cmath>
#include <fstream>
#include <limits>
#include <map>
#include <sstream>

namespace lmap {

std::wstring MapDataStore::utf8ToWide(const std::string& s) {
    if (s.empty()) return {};
    int len = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
    if (len <= 0) return {};
    std::wstring w(static_cast<size_t>(len), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), w.data(), len);
    return w;
}

std::string MapDataStore::wideToUtf8(const std::wstring& w) {
    if (w.empty()) return {};
    int len = WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), nullptr, 0, nullptr, nullptr);
    if (len <= 0) return {};
    std::string s(static_cast<size_t>(len), '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), s.data(), len, nullptr, nullptr);
    return s;
}

std::string MapDataStore::toLowerAscii(const std::string& s) {
    std::string r = s;
    for (char& c : r) {
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    }
    return r;
}

namespace {
uint32_t parseHexRgb(const std::string& hex, uint32_t def = 0x38E8FF) {
    if (hex.empty()) return def;
    const char* p = hex.c_str();
    if (*p == '#') ++p;
    char* end = nullptr;
    unsigned long v = std::strtoul(p, &end, 16);
    if (end == p) return def;
    return static_cast<uint32_t>(v & 0xFFFFFFu);
}

bool containsAny(const std::string& hay, std::initializer_list<const char*> needles) {
    for (const char* n : needles) {
        if (hay.find(n) != std::string::npos) return true;
    }
    return false;
}
}  // namespace

// MapGenie's texts mark bold with ** and spoilers with ||: the card has neither
static std::string withoutMarks(const std::string& text) {
    std::string out;
    for (size_t i = 0; i < text.size(); ++i) {
        if (i + 1 < text.size() && text[i] == text[i + 1] && (text[i] == '*' || text[i] == '|')) ++i;
        else out += text[i];
    }
    return out;
}

bool Dataset::loadFromJson(const std::filesystem::path& path, MapSource src, const ProgressStore& progress) {
    source = src;
    loaded = false;
    groups.clear();
    categories.clear();
    catIdToIndex.clear();
    regions.clear();
    markers.clear();
    for (auto& cell : grid) cell.clear();
    worldGrid.clear();
    worldGridW = 0;
    worldGridH = 0;

    // Held by another program at launch (antivirus, sync): waited for, not taken as missing. The log names the
    // file only: the full path holds the Windows user name, and players paste this log in their reports
    std::string text;
    const FileRead read = readWholeFile(path, text, 2000);
    const std::string name = MapDataStore::pathToUtf8(path.filename());
    if (read != FileRead::Read) {
        vh::log(read == FileRead::Absent ? "Data file not found: %s" : "Data file held by another program: %s", name.c_str());
        return false;
    }
    Json root;
    if (!Json::parse(text, root) || !root.isObject()) {
        vh::log("Failed to parse JSON: %s", name.c_str());
        return false;
    }

    if (auto* jGroups = root.get("groups"); jGroups && jGroups->isArray()) {
        groups.reserve(jGroups->arr.size());
        for (const auto& jg : jGroups->arr) {
            CategoryGroup g;
            g.id = static_cast<int>(jg.getInt("id"));
            g.source = src;
            g.name = jg.getString("name");
            g.wname = MapDataStore::utf8ToWide(g.name);
            g.rgb = parseHexRgb(jg.getString("color"), 0x38E8FF);
            g.expanded = false;
            int gIdx = static_cast<int>(groups.size());

            if (auto* jCats = jg.get("categories"); jCats && jCats->isArray()) {
                for (const auto& jc : jCats->arr) {
                    Category c;
                    c.id = static_cast<int>(jc.getInt("id"));
                    c.groupIndex = gIdx;
                    c.source = src;
                    c.name = jc.getString("name");
                    c.wname = MapDataStore::utf8ToWide(c.name);
                    c.rgb = parseHexRgb(jc.getString("color"), g.rgb);
                    if (auto* r = jc.get("iconRect"); r && r->isArray() && r->arr.size() == 4) {
                        c.iconRect.x = static_cast<int>(r->arr[0].num);
                        c.iconRect.y = static_cast<int>(r->arr[1].num);
                        c.iconRect.w = static_cast<int>(r->arr[2].num);
                        c.iconRect.h = static_cast<int>(r->arr[3].num);
                    }
                    int cIdx = static_cast<int>(categories.size());
                    catIdToIndex[c.id] = cIdx;
                    g.categoryIndices.push_back(cIdx);
                    categories.push_back(std::move(c));
                }
            }
            groups.push_back(std::move(g));
        }
    }

    if (auto* jRegs = root.get("regions"); jRegs && jRegs->isArray()) {
        regions.reserve(jRegs->arr.size());
        for (const auto& jr : jRegs->arr) {
            RegionLabel r;
            r.name = jr.getString("name");
            if (r.name.empty()) continue;
            r.wname = MapDataStore::utf8ToWide(r.name);
            r.tx = jr.getNumber("tx");
            r.ty = jr.getNumber("ty");
            r.wx = jr.getNumber("wx");
            r.wy = jr.getNumber("wy");
            regions.push_back(std::move(r));
        }
    }

    const char* prefix = (src == MapSource::Gamersky) ? "gs:" : "mg:";
    if (auto* jMarkers = root.get("markers"); jMarkers && jMarkers->isArray()) {
        markers.reserve(jMarkers->arr.size());
        int nowhere = 0;
        for (const auto& jm : jMarkers->arr) {
            // Far off any map (Leonida fits in 20 km): it would size the search grid, and its memory, by itself
            const auto within = [&](const char* key, double most) { return std::fabs(jm.getNumber(key)) <= most; };
            if (!within("wx", 50000.0) || !within("wy", 50000.0) || !within("tx", 10.0) || !within("ty", 10.0)) {
                ++nowhere;
                continue;
            }
            Marker m;
            m.id = jm.getInt("id");
            m.source = src;
            m.catId = static_cast<int>(jm.getInt("catId"));
            auto it = catIdToIndex.find(m.catId);
            if (it != catIdToIndex.end()) {
                m.catIndex = it->second;
            }
            m.progressKey = std::string(prefix) + std::to_string(m.id);
            m.title = jm.getString("title");
            m.wtitle = MapDataStore::utf8ToWide(m.title);
            m.titleLower = MapDataStore::toLowerAscii(m.title);
            m.desc = jm.getString("desc");
            m.wdesc = MapDataStore::utf8ToWide(withoutMarks(m.desc));
            m.tx = jm.getNumber("tx");
            m.ty = jm.getNumber("ty");
            m.wx = jm.getNumber("wx");
            m.wy = jm.getNumber("wy");
            if (const Json* jwz = jm.get("wz"); jwz && jwz->isNumber() && std::isfinite(jwz->num)) {
                m.wz = static_cast<float>(jwz->num);
                m.hasWz = true;
            }
            m.exact3d = jm.getBool("exact3d", false);
            m.ox = m.wx;
            m.oy = m.wy;

            int mIdx = static_cast<int>(markers.size());
            int gx = std::clamp(static_cast<int>(m.tx * kGridN), 0, kGridN - 1);
            int gy = std::clamp(static_cast<int>(m.ty * kGridN), 0, kGridN - 1);
            grid[gy * kGridN + gx].push_back(mIdx);

            m.collectedCached = progress.isCollected(m.progressKey);
            if (m.catIndex >= 0) {
                categories[m.catIndex].totalCount++;
                if (m.collectedCached) {
                    categories[m.catIndex].collectedCount++;
                }
            }
            markers.push_back(std::move(m));
        }
        if (nowhere > 0) vh::log("%s: %d marker(s) with an impossible position left out", name.c_str(), nowhere);
    }

    applyPresetCoreCollectibles();
    buildWorldGrid();
    loaded = true;
    vh::log("Loaded %s: %zu groups, %zu categories, %zu markers, %zu regions",
            src == MapSource::Gamersky ? "Gamersky(ZH)" : "MapGenie(EN)",
            groups.size(), categories.size(), markers.size(), regions.size());
    return true;
}

void Dataset::applyPresetCoreCollectibles() {
    for (auto& c : categories) c.enabled = false;
    for (auto& g : groups) g.expanded = false;

    if (source == MapSource::Gamersky) {
        // Enable high-value groups/categories: 重要 & 收藏
        for (size_t gi = 0; gi < groups.size(); ++gi) {
            auto& g = groups[gi];
            if (g.name.find("重要") != std::string::npos ||
                g.name.find("收藏") != std::string::npos) {
                g.expanded = (gi == 0);
                for (int ci : g.categoryIndices) {
                    const auto& nm = categories[ci].name;
                    // Keep core collectibles & key spots enabled by default without flooding map
                    if (containsAny(nm, {"藏身处", "随机事件", "彩蛋", "出众载具", "改款武器",
                                         "收藏卡", "雕塑", "壁画", "火烈鸟", "达布隆", "冥想",
                                         "广告牌", "水下发现", "杂志", "Ahol", "街头艺术", "独特歌单"})) {
                        categories[ci].enabled = true;
                    }
                }
            }
        }
    } else {
        // MapGenie core collectibles + safehouses + standout vehicles
        for (size_t gi = 0; gi < groups.size(); ++gi) {
            auto& g = groups[gi];
            std::string gl = MapDataStore::toLowerAscii(g.name);
            if (containsAny(gl, {"collectible", "treasure", "waink", "ahol", "stunt", "exploration"})) {
                if (gi < 2) g.expanded = true;
                for (int ci : g.categoryIndices) {
                    categories[ci].enabled = true;
                }
            } else if (gl.find("points of interest") != std::string::npos) {
                g.expanded = true;
                for (int ci : g.categoryIndices) {
                    std::string cl = MapDataStore::toLowerAscii(categories[ci].name);
                    if (containsAny(cl, {"safehouse", "ammu", "bank"})) {
                        categories[ci].enabled = true;
                    }
                }
            }
        }
    }

    // Fallback: if nothing matched, turn on first group
    bool anyOn = false;
    for (const auto& c : categories) if (c.enabled) { anyOn = true; break; }
    if (!anyOn && !groups.empty()) {
        groups[0].expanded = true;
        for (int ci : groups[0].categoryIndices) categories[ci].enabled = true;
    }
}

void Dataset::setAllCategories(bool enabled) {
    for (auto& c : categories) c.enabled = enabled;
}

void Dataset::toggleGroup(int groupIdx) {
    if (groupIdx < 0 || groupIdx >= static_cast<int>(groups.size())) return;
    bool anyOn = false;
    for (int ci : groups[groupIdx].categoryIndices) {
        if (categories[ci].enabled) { anyOn = true; break; }
    }
    bool next = !anyOn;
    for (int ci : groups[groupIdx].categoryIndices) {
        categories[ci].enabled = next;
    }
}

void Dataset::recountCollected(const ProgressStore& progress) {
    for (auto& c : categories) c.collectedCount = 0;
    for (auto& m : markers) {
        m.collectedCached = progress.isCollected(m.progressKey);
        if (m.catIndex >= 0 && m.collectedCached) {
            categories[m.catIndex].collectedCount++;
        }
    }
}

void Dataset::buildWorldGrid() {
    worldGrid.clear();
    worldGridW = 0;
    worldGridH = 0;
    if (markers.empty()) return;

    double minX = markers.front().wx, maxX = markers.front().wx;
    double minY = markers.front().wy, maxY = markers.front().wy;
    for (const auto& m : markers) {
        minX = std::min(minX, m.wx);
        maxX = std::max(maxX, m.wx);
        minY = std::min(minY, m.wy);
        maxY = std::max(maxY, m.wy);
    }
    worldGridMinX = minX;
    worldGridMinY = minY;
    worldGridW = static_cast<int>((maxX - minX) / kWorldCellMeters) + 1;
    worldGridH = static_cast<int>((maxY - minY) / kWorldCellMeters) + 1;
    worldGrid.assign(static_cast<size_t>(worldGridW) * static_cast<size_t>(worldGridH), {});

    for (int i = 0; i < static_cast<int>(markers.size()); ++i) {
        const auto& m = markers[i];
        int gx = std::clamp(static_cast<int>((m.wx - worldGridMinX) / kWorldCellMeters), 0, worldGridW - 1);
        int gy = std::clamp(static_cast<int>((m.wy - worldGridMinY) / kWorldCellMeters), 0, worldGridH - 1);
        worldGrid[static_cast<size_t>(gy) * static_cast<size_t>(worldGridW) + static_cast<size_t>(gx)].push_back(i);
    }
}

void Dataset::queryWorldRect(double minWx, double minWy, double maxWx, double maxWy, std::vector<int>& outIndices) const {
    outIndices.clear();
    if (!loaded || worldGridW <= 0 || worldGridH <= 0) return;
    if (maxWx < worldGridMinX || maxWy < worldGridMinY) return;
    int gx0 = std::clamp(static_cast<int>(std::floor((minWx - worldGridMinX) / kWorldCellMeters)), 0, worldGridW - 1);
    int gx1 = std::clamp(static_cast<int>(std::floor((maxWx - worldGridMinX) / kWorldCellMeters)), 0, worldGridW - 1);
    int gy0 = std::clamp(static_cast<int>(std::floor((minWy - worldGridMinY) / kWorldCellMeters)), 0, worldGridH - 1);
    int gy1 = std::clamp(static_cast<int>(std::floor((maxWy - worldGridMinY) / kWorldCellMeters)), 0, worldGridH - 1);
    for (int gy = gy0; gy <= gy1; ++gy) {
        for (int gx = gx0; gx <= gx1; ++gx) {
            const auto& cell = worldGrid[static_cast<size_t>(gy) * static_cast<size_t>(worldGridW) + static_cast<size_t>(gx)];
            // Interior cells lie fully inside the rect (gx0/gx1/gy0/gy1 come from
            // floor() of the rect bounds, and only edge cells can hold clamped
            // out-of-grid markers), so their markers need no bounds test.
            if (gx > gx0 && gx < gx1 && gy > gy0 && gy < gy1) {
                outIndices.insert(outIndices.end(), cell.begin(), cell.end());
                continue;
            }
            for (int idx : cell) {
                const auto& m = markers[idx];
                if (m.wx >= minWx && m.wx <= maxWx && m.wy >= minWy && m.wy <= maxWy) {
                    outIndices.push_back(idx);
                }
            }
        }
    }
}

void Dataset::queryRect(double minTx, double minTy, double maxTx, double maxTy, std::vector<int>& outIndices) const {
    outIndices.clear();
    if (!loaded) return;
    int gx0 = std::clamp(static_cast<int>(std::floor(minTx * kGridN)), 0, kGridN - 1);
    int gx1 = std::clamp(static_cast<int>(std::floor(maxTx * kGridN)), 0, kGridN - 1);
    int gy0 = std::clamp(static_cast<int>(std::floor(minTy * kGridN)), 0, kGridN - 1);
    int gy1 = std::clamp(static_cast<int>(std::floor(maxTy * kGridN)), 0, kGridN - 1);
    for (int gy = gy0; gy <= gy1; ++gy) {
        for (int gx = gx0; gx <= gx1; ++gx) {
            const auto& cell = grid[gy * kGridN + gx];
            for (int idx : cell) {
                const auto& m = markers[idx];
                if (m.tx >= minTx && m.tx <= maxTx && m.ty >= minTy && m.ty <= maxTy) {
                    outIndices.push_back(idx);
                }
            }
        }
    }
}

int MapDataStore::loadOwnIcons(const std::filesystem::path& path) {
    std::ifstream f(path);
    int served = 0;
    std::string line;
    while (std::getline(f, line)) {
        if (line.empty() || line[0] == '#') continue;
        std::istringstream words(line);
        std::string source;
        int id = 0;
        IconRect r;
        if (!(words >> source >> id >> r.x >> r.y >> r.w >> r.h) || !r.valid() || r.x < 0 || r.y < 0) continue;
        if (source != "mg" && source != "gs") continue;
        Dataset& ds = source == "mg" ? mapgenie : gamersky;
        const auto it = ds.catIdToIndex.find(id);
        if (it == ds.catIdToIndex.end()) continue;
        auto& category = ds.categories[it->second];
        category.ownRect = r;
        category.nativeIcon = viseIconName("cell", std::to_string(r.x) + "," + std::to_string(r.y)
                                           + "," + std::to_string(r.w) + "," + std::to_string(r.h));
        ++served;
    }
    return served;
}

bool MapDataStore::loadAll(const std::filesystem::path& baseDir) {
    ++collectionRevision;
    progressPath = baseDir / "progress.json";
    const ProgressLoad read = progress.load(progressPath);
    if (read == ProgressLoad::Damaged) {
        progressNotice = progress.collected.empty() ? ProgressNotice::Lost : ProgressNotice::Recovered;
        progressRecovered = static_cast<int>(progress.collected.size());
        vh::log("Progress: progress.json was damaged, a copy of it was kept beside it; %d marker(s) recovered", progressRecovered);
    } else if (read == ProgressLoad::Restored) {
        progressNotice = ProgressNotice::Restored;
        progressRecovered = static_cast<int>(progress.collected.size());
        vh::log("Progress: progress.json was gone, its backup progress.json.bak is taken back; %d marker(s) recovered", progressRecovered);
    } else if (read == ProgressLoad::Locked) {
        m_progressUnsaved = true;  // read, then saved, as soon as it can be
        vh::log("Progress: progress.json is held by another program, nothing is written over it");
    }
    // After a file found damaged, the copies of the days before are worth more than what was saved of it
    if ((read == ProgressLoad::Read || read == ProgressLoad::Restored) && !progress.collected.empty() &&
        ProgressStore::keepDatedCopy(progressPath, ProgressStore::today())) {
        vh::log("Progress: copy of the day kept in the backups folder");
    }
    bool ok1 = gamersky.loadFromJson(baseDir / "data" / "gamersky.json", MapSource::Gamersky, progress);
    bool ok2 = mapgenie.loadFromJson(baseDir / "data" / "mapgenie.json", MapSource::MapGenie, progress);
    vh::log("Own icons: %d categories", loadOwnIcons(baseDir / "data" / "arcade_icons.txt"));
    vh::log("Gamersky: %d markers with MapGenie's texts", loadGamerskyLinks(baseDir / "data" / "gamersky_links.txt"));
    vh::log("Same objects: %d with several places", loadSameObjects(baseDir / "data" / "same_objects.txt"));
    if (!loadDistricts(baseDir / "data" / "districts.txt")) vh::log("Districts: none, no progress by district");
    filtersPath = baseDir / "filters.txt";
    if (loadFilters(filtersPath)) vh::log("Filters restored from filters.txt");
    presetsPath = baseDir / "presets.txt";
    if (loadPresets(presetsPath)) vh::log("Filter presets: %zu read from presets.txt", presets.size());
    return ok1 || ok2;
}

void MapDataStore::applyCalibration(const Calibration& cal) {
    if (cal.isDefault()) return;
    bool changed = false;
    for (Dataset* ds : {&gamersky, &mapgenie}) {
        if (!ds->loaded) continue;
        for (auto& r : ds->regions) {
            cal.tile01ToWorld(r.tx, r.ty, r.wx, r.wy);
        }
        for (auto& m : ds->markers) {
            if (m.exact3d) continue;  // exact engine 3D world coords do not come from 2D web tiles
            cal.tile01ToWorld(m.tx, m.ty, m.ox, m.oy);
            if (!m.moved) {
                m.wx = m.ox;
                m.wy = m.oy;
                changed = true;
            }
        }
        ds->buildWorldGrid();
    }
    for (auto& d : districts) {
        if (d.markers.empty()) continue;
        std::vector<double> xs, ys;
        xs.reserve(d.markers.size());
        ys.reserve(d.markers.size());
        for (int i : d.markers) {
            if (i >= 0 && i < static_cast<int>(mapgenie.markers.size())) {
                xs.push_back(mapgenie.markers[static_cast<size_t>(i)].wx);
                ys.push_back(mapgenie.markers[static_cast<size_t>(i)].wy);
            }
        }
        if (xs.empty()) continue;
        const auto mid = static_cast<std::ptrdiff_t>(xs.size() / 2);
        std::nth_element(xs.begin(), xs.begin() + mid, xs.end());
        std::nth_element(ys.begin(), ys.begin() + mid, ys.end());
        d.wx = xs[static_cast<size_t>(mid)];
        d.wy = ys[static_cast<size_t>(mid)];
    }
    if (changed) ++collectionRevision;
}

bool MapDataStore::loadDistricts(const std::filesystem::path& path) {
    districts.clear();
    districtFilter = -1;
    for (auto& m : mapgenie.markers) m.district = -1;
    std::ifstream in(path, std::ios::binary);
    if (!in) return false;

    const auto trimmed = [](std::string s) {
        const char* blanks = " \t\r";
        const size_t a = s.find_first_not_of(blanks);
        return a == std::string::npos ? std::string() : s.substr(a, s.find_last_not_of(blanks) - a + 1);
    };
    std::map<std::string, int> districtOfPlace;
    std::map<std::string, std::string> moved;  // marker id -> district
    std::string line;
    bool first = true;
    while (std::getline(in, line)) {
        if (first && line.rfind("\xEF\xBB\xBF", 0) == 0) line.erase(0, 3);
        first = false;
        line = trimmed(line);
        if (line.empty() || line[0] == '#') continue;
        if (const size_t bar = line.find('|'); bar != std::string::npos) {
            District d;
            d.name = trimmed(line.substr(0, bar));
            if (d.name.empty()) continue;
            d.wname = utf8ToWide(d.name);
            const int index = static_cast<int>(districts.size());
            std::istringstream places(line.substr(bar + 1));
            for (std::string place; std::getline(places, place, ',');) {
                place = trimmed(place);
                if (!place.empty() && !districtOfPlace.emplace(place, index).second) {
                    vh::log("Districts: %s is in two districts, the first one is kept", place.c_str());
                }
            }
            districts.push_back(std::move(d));
        } else if (const size_t eq = line.find('='); eq != std::string::npos) {
            moved[trimmed(line.substr(0, eq))] = trimmed(line.substr(eq + 1));
        }
    }

    struct Place { double wx, wy; int district; };
    std::vector<Place> places;
    for (const auto& r : mapgenie.regions) {
        if (const auto it = districtOfPlace.find(r.name); it != districtOfPlace.end()) places.push_back({r.wx, r.wy, it->second});
    }
    if (places.empty()) {
        districts.clear();
        return false;
    }
    std::vector<bool> counted(mapgenie.categories.size(), false);
    for (const auto& l : progressLines()) {
        for (int id : l.categories) {
            if (const auto it = mapgenie.catIdToIndex.find(id); it != mapgenie.catIdToIndex.end()) counted[it->second] = true;
        }
    }
    int markers = 0;
    for (int i = 0; i < static_cast<int>(mapgenie.markers.size()); ++i) {
        Marker& m = mapgenie.markers[i];
        if (m.catIndex < 0 || !counted[m.catIndex]) continue;
        const auto nearest = std::min_element(places.begin(), places.end(), [&](const Place& a, const Place& b) {
            return std::hypot(a.wx - m.wx, a.wy - m.wy) < std::hypot(b.wx - m.wx, b.wy - m.wy);
        });
        m.district = nearest->district;
        if (const auto it = moved.find(std::to_string(m.id)); it != moved.end()) {
            const auto to = std::find_if(districts.begin(), districts.end(), [&](const District& d) { return d.name == it->second; });
            if (to != districts.end()) m.district = static_cast<int>(to - districts.begin());
            else vh::log("Districts: marker %s is sent to an unknown district, %s", it->first.c_str(), it->second.c_str());
        }
        districts[m.district].markers.push_back(i);
        ++markers;
    }
    for (auto& d : districts) {
        if (d.markers.empty()) continue;
        // The median, not the mean: a marker far out at sea does not pull the name with it
        std::vector<double> xs, ys;
        for (int i : d.markers) {
            xs.push_back(mapgenie.markers[i].wx);
            ys.push_back(mapgenie.markers[i].wy);
        }
        const auto mid = static_cast<std::ptrdiff_t>(xs.size() / 2);
        std::nth_element(xs.begin(), xs.begin() + mid, xs.end());
        std::nth_element(ys.begin(), ys.begin() + mid, ys.end());
        d.wx = xs[mid];
        d.wy = ys[mid];
    }
    if (!m_markerLangCode.empty()) applyDistrictLanguage(m_markerLangCode);
    vh::log("Districts: %zu, %d markers", districts.size(), markers);
    return true;
}

void MapDataStore::applyDistrictLanguage(const std::string& code) {
    for (auto& d : districts) {
        const auto it = m_districtNames.find(d.name);
        d.wnameLocal = it != m_districtNames.end() ? it->second : std::wstring();
    }
    if (code != "zh") return;
    static const std::pair<const char*, const wchar_t*> kDistrictsZh[] = {
        {"Port Gellhorn", L"盖尔霍恩港"},
        {"Gellhorn", L"盖尔霍恩"},
        {"Crude Islands", L"原油群岛"},
        {"Grayson", L"格里森"},
        {"Bonanza", L"博南扎"},
        {"Kalaga", L"卡拉加"},
        {"Millport", L"米尔波特"},
        {"Waning Sands", L"晚宁沙地"},
        {"Ambrosia", L"安柏西亚"},
        {"Kelly County", L"凯利郡"},
        {"Emerald Springs", L"翡翠泉"},
        {"Capri", L"卡普里"},
        {"Belville", L"贝尔镇"},
        {"Vice Beach", L"罪恶海滩"},
        {"Leaf Links", L"叶链岛"},
        {"Starfish Island", L"海星岛"},
        {"Downtown", L"市中心"},
        {"Stockyard", L"牲畜场区"},
        {"Little Cuba", L"小古巴"},
        {"Rockridge", L"洛克里奇"},
        {"Balsero", L"巴尔塞罗"},
        {"VCIA", L"罪恶城国际机场"},
        {"Tequesta", L"泰奎斯塔"},
        {"Gloriana Key", L"葛落丽亚纳礁岛"},
        {"Southside", L"南区"},
        {"Hamlet", L"哈姆雷特"},
        {"Grassrivers", L"大草泽"},
        {"Key Lento", L"兰托礁岛"},
        {"Riquezas Keys", L"里克萨斯礁岛"},
    };
    for (auto& d : districts) {
        for (const auto& [en, zh] : kDistrictsZh) {
            if (d.name == en && d.wnameLocal.empty()) {
                d.wnameLocal = zh;
                break;
            }
        }
    }
}

void MapDataStore::categoryCounts(MapSource source, int catIndex, int& outCollected, int& outTotal) const {
    const Dataset& ds = datasetFor(source);
    outCollected = outTotal = 0;
    if (catIndex < 0 || catIndex >= static_cast<int>(ds.categories.size())) return;
    if (districtFilter < 0 || districtFilter >= static_cast<int>(districts.size())) {
        outCollected = ds.categories[catIndex].collectedCount;
        outTotal = ds.categories[catIndex].totalCount;
        return;
    }
    if (source != MapSource::MapGenie) return;
    for (int i : districts[districtFilter].markers) {
        if (ds.markers[i].catIndex != catIndex) continue;
        ++outTotal;
        outCollected += ds.markers[i].collectedCached ? 1 : 0;
    }
}

namespace {
const char* filterSourceName(MapSource src) {
    return src == MapSource::MapGenie ? "mapgenie" : "gamersky";
}

// "<source>\t<group>\t<category>", the name of a category in filters.txt and presets.txt
std::string filterKey(const Dataset& ds, const Category& c) {
    if (c.groupIndex < 0 || c.groupIndex >= static_cast<int>(ds.groups.size())) return {};
    return std::string(filterSourceName(ds.source)) + '\t' + ds.groups[c.groupIndex].name + '\t' + c.name;
}

std::vector<bool> shownCategories(const Dataset& ds) {
    std::vector<bool> shown;
    shown.reserve(ds.categories.size());
    for (const auto& c : ds.categories) shown.push_back(c.enabled);
    return shown;
}

// Printable characters only, no spaces around, at most kMaxPresetName
std::wstring cleanPresetName(const std::wstring& name) {
    std::wstring out;
    for (wchar_t c : name) if (c >= 32 && c != 127) out.push_back(c);
    const size_t first = out.find_first_not_of(L' ');
    if (first == std::wstring::npos) return {};
    out = out.substr(first, MapDataStore::kMaxPresetName);
    if (!out.empty() && IS_HIGH_SURROGATE(out.back())) out.pop_back();
    out.erase(out.find_last_not_of(L' ') + 1);
    return out;
}

bool sameName(const std::wstring& a, const std::wstring& b) {
    return CompareStringOrdinal(a.c_str(), static_cast<int>(a.size()), b.c_str(), static_cast<int>(b.size()), TRUE) == CSTR_EQUAL;
}

// Written beside the file then swapped in, never left half written
template <typename Write>
bool writeTextFile(const std::filesystem::path& path, Write write) {
    std::ostringstream f;
    write(f);
    return writeWholeFile(path, f.str());
}
}  // namespace

bool MapDataStore::loadFilters(const std::filesystem::path& path) {
    std::string content;
    const FileRead read = readWholeFile(path, content, 1000);
    m_filtersLocked = read == FileRead::Locked;  // not read: never written over
    if (read != FileRead::Read) return false;
    std::istringstream f(content);
    std::map<std::string, bool> states;  // "<source>\t<group>\t<category>" -> shown
    std::map<std::string, std::string> lines;  // the same key -> the line as read
    m_otherFilterLines.clear();
    std::string line;
    while (std::getline(f, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.empty() || line[0] == '#') continue;
        std::vector<std::string> parts;
        size_t start = 0;
        for (size_t tab; (tab = line.find('\t', start)) != std::string::npos; start = tab + 1) {
            parts.push_back(line.substr(start, tab - start));
        }
        parts.push_back(line.substr(start));
        if (parts.size() != 4 || (parts[1] != "0" && parts[1] != "1")) continue;
        const std::string key = parts[0] + '\t' + parts[2] + '\t' + parts[3];
        states[key] = parts[1] == "1";
        lines[key] = line;
    }
    for (Dataset* ds : {&gamersky, &mapgenie}) {
        const std::string prefix = std::string(filterSourceName(ds->source)) + '\t';
        for (auto& c : ds->categories) {
            if (c.groupIndex < 0 || c.groupIndex >= static_cast<int>(ds->groups.size())) continue;
            const std::string key = prefix + ds->groups[c.groupIndex].name + '\t' + c.name;
            auto it = states.find(key);
            if (it != states.end()) c.enabled = it->second;
            lines.erase(key);
        }
    }
    // Categories not loaded this time (a data file held at launch, an update that renamed one): kept as they
    // were, so the next save does not forget them
    for (auto& [key, kept] : lines) m_otherFilterLines.push_back(std::move(kept));
    return true;
}

bool MapDataStore::saveFilters(const std::filesystem::path& path) const {
    if (m_filtersLocked) return false;
    return writeTextFile(path, [this](std::ostream& f) {
        f << "# LeonidaMap filters: <source> TAB <1 shown, 0 hidden> TAB <group> TAB <category>\n";
        for (const Dataset* ds : {&gamersky, &mapgenie}) {
            for (const auto& c : ds->categories) {
                if (c.groupIndex < 0 || c.groupIndex >= static_cast<int>(ds->groups.size())) continue;
                f << filterSourceName(ds->source) << '\t' << (c.enabled ? '1' : '0') << '\t'
                  << ds->groups[c.groupIndex].name << '\t' << c.name << '\n';
            }
        }
        for (const auto& kept : m_otherFilterLines) f << kept << '\n';
    });
}

bool MapDataStore::loadPresets(const std::filesystem::path& path) {
    presets.clear();
    std::string content;
    const FileRead read = readWholeFile(path, content, 1000);
    m_presetsLocked = read == FileRead::Locked;  // not read: never written over
    if (read != FileRead::Read) return false;
    std::istringstream f(content);
    std::map<std::string, std::pair<bool, size_t>> index;  // key -> (MapGenie, category index)
    for (const Dataset* ds : {&gamersky, &mapgenie}) {
        for (size_t i = 0; i < ds->categories.size(); ++i) {
            index[filterKey(*ds, ds->categories[i])] = {ds == &mapgenie, i};
        }
    }
    bool reading = false;  // false after a preset line that is not usable: its categories are skipped
    std::string line;
    while (std::getline(f, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.empty() || line[0] == '#') continue;
        if (line.rfind("preset\t", 0) == 0) {
            const std::wstring name = cleanPresetName(utf8ToWide(line.substr(7)));
            reading = !name.empty() && presets.size() < kMaxPresets;
            for (const auto& p : presets) reading = reading && !sameName(p.name, name);
            if (reading) {
                presets.push_back({name, std::vector<bool>(gamersky.categories.size()),
                                   std::vector<bool>(mapgenie.categories.size()), {}});
            }
        } else if (reading && std::count(line.begin(), line.end(), '\t') == 2) {
            const auto it = index.find(line);
            if (it == index.end()) presets.back().unknown.push_back(line);
            else (it->second.first ? presets.back().mapgenie : presets.back().gamersky)[it->second.second] = true;
        }
    }
    return true;
}

bool MapDataStore::savePresets(const std::filesystem::path& path) const {
    if (m_presetsLocked) return false;
    return writeTextFile(path, [this](std::ostream& f) {
        f << "# LeonidaMap filter presets: preset TAB <name>, then <source> TAB <group> TAB <category> for each one shown\n";
        for (const auto& p : presets) {
            f << "preset\t" << wideToUtf8(p.name) << '\n';
            for (const Dataset* ds : {&gamersky, &mapgenie}) {
                const auto& shown = ds == &mapgenie ? p.mapgenie : p.gamersky;
                for (size_t i = 0; i < ds->categories.size() && i < shown.size(); ++i) {
                    if (shown[i]) f << filterKey(*ds, ds->categories[i]) << '\n';
                }
            }
            for (const auto& key : p.unknown) f << key << '\n';
        }
    });
}

MapDataStore::PresetStored MapDataStore::storePreset(const std::wstring& rawName) {
    const std::wstring name = cleanPresetName(rawName);
    if (name.empty()) return PresetStored::Invalid;
    FilterPreset preset{name, shownCategories(gamersky), shownCategories(mapgenie), {}};
    for (auto& p : presets) {
        if (!sameName(p.name, name)) continue;
        p = std::move(preset);
        return PresetStored::Replaced;
    }
    if (presets.size() >= kMaxPresets) return PresetStored::Full;
    presets.push_back(std::move(preset));
    return PresetStored::Added;
}

bool MapDataStore::applyPreset(int idx) {
    if (idx < 0 || idx >= static_cast<int>(presets.size())) return false;
    const auto& p = presets[idx];
    for (size_t i = 0; i < gamersky.categories.size(); ++i) gamersky.categories[i].enabled = i < p.gamersky.size() && p.gamersky[i];
    for (size_t i = 0; i < mapgenie.categories.size(); ++i) mapgenie.categories[i].enabled = i < p.mapgenie.size() && p.mapgenie[i];
    return true;
}

bool MapDataStore::removePreset(int idx) {
    if (idx < 0 || idx >= static_cast<int>(presets.size())) return false;
    presets.erase(presets.begin() + idx);
    return true;
}

bool MapDataStore::presetShown(int idx) const {
    if (idx < 0 || idx >= static_cast<int>(presets.size())) return false;
    return presets[idx].gamersky == shownCategories(gamersky) && presets[idx].mapgenie == shownCategories(mapgenie);
}

// Names and texts of one source, as a language file gives them. onlyMissing: those already there stay
static void applyTexts(Dataset& ds, const Json& from, bool onlyMissing = false) {
    if (const Json* names = from.get("groups"); names && names->isObject()) {
        for (auto& g : ds.groups) {
            if (const Json* t = names->get(g.name); t && t->isString() && !(onlyMissing && !g.wnameLocal.empty())) g.wnameLocal = MapDataStore::utf8ToWide(t->str);
        }
    }
    if (const Json* names = from.get("categories"); names && names->isObject()) {
        for (auto& c : ds.categories) {
            if (const Json* t = names->get(c.name); t && t->isString() && !(onlyMissing && !c.wnameLocal.empty())) c.wnameLocal = MapDataStore::utf8ToWide(t->str);
        }
    }
    if (const Json* texts = from.get("markers"); texts && texts->isObject()) {
        for (auto& m : ds.markers) {
            const Json* entry = texts->get(std::to_string(m.id));
            if (!entry || !entry->isObject()) continue;
            if (const Json* t = entry->get("title"); t && !(onlyMissing && !m.wtitleLocal.empty())) {
                m.wtitleLocal = MapDataStore::utf8ToWide(t->str);
            }
            if (const Json* t = entry->get("desc"); t && !(onlyMissing && !m.wdescLocal.empty())) {
                m.wdescLocal = MapDataStore::utf8ToWide(withoutMarks(t->str));
                m.hideData = m.source == MapSource::Gamersky;
            }
        }
    }
    // "<kind> – <place>" without a text of its own (the groups Loot and More Places, a few thousand): the kind's name alone is translated
    if (const Json* names = from.get("categories"); names && names->isObject() && ds.source == MapSource::MapGenie) {
        const Json* phrases = from.get("phrases");
        constexpr std::string_view kDash = " \xE2\x80\x93 ";
        for (auto& m : ds.markers) {
            if (!m.wtitleLocal.empty() || m.id < kLootIdBase) continue;
            const size_t dash = m.title.rfind(kDash);
            if (dash == std::string::npos) continue;
            const std::string kind = m.title.substr(0, dash);
            const Json* t = names->get(kind);
            if (!t && phrases) t = phrases->get(kind);
            if (t && t->isString()) m.wtitleLocal = MapDataStore::utf8ToWide(t->str + m.title.substr(dash));
        }
        // Their texts are a few sentences said again and again, and "Code: 1234"
        for (auto& m : ds.markers) {
            if (!phrases || m.id < kLootIdBase || m.desc.empty() || !m.wdescLocal.empty()) continue;
            const size_t colon = m.desc.find(": ");
            if (const Json* t = phrases->get(m.desc); t && t->isString()) m.wdescLocal = MapDataStore::utf8ToWide(t->str);
            else if (colon == std::string::npos) continue;
            else if (const Json* word = phrases->get(m.desc.substr(0, colon)); word && word->isString()) {
                m.wdescLocal = MapDataStore::utf8ToWide(word->str + m.desc.substr(colon));
            }
        }
    }
}

static bool readMarkerTexts(const std::filesystem::path& dataDir, const std::string& code, Json& root) {
    std::ifstream f(dataDir / ("markers." + code + ".json"), std::ios::binary);
    if (!f.is_open()) return false;
    std::ostringstream ss;
    ss << f.rdbuf();
    if (Json::parse(ss.str(), root) && root.isObject()) return true;
    vh::log("Failed to parse JSON: markers.%s.json", code.c_str());
    return false;
}

int MapDataStore::loadSameObjects(const std::filesystem::path& path) {
    sameObjects.clear();
    m_twinIndexBuilt = false;
    std::ifstream in(path, std::ios::binary);
    std::string line;
    while (std::getline(in, line)) {
        std::istringstream fields(line.substr(0, line.find('#')));
        std::vector<std::string> keys;
        for (int64_t id = 0; fields >> id;) {
            std::string key = "mg:" + std::to_string(id);
            if (std::find(keys.begin(), keys.end(), key) == keys.end()) keys.push_back(std::move(key));
        }
        // A place no longer on the map stays in its group: a tick it had goes to the others
        const bool onMap = std::any_of(keys.begin(), keys.end(), [this](const std::string& key) { return refOf(key).valid(); });
        if (onMap && keys.size() > 1) sameObjects.push_back(std::move(keys));
    }
    return static_cast<int>(sameObjects.size());
}

int MapDataStore::loadGamerskyLinks(const std::filesystem::path& path) {
    gamerskyLinks.clear();
    m_twinKeys.clear();
    m_twinIndexBuilt = false;
    std::ifstream in(path, std::ios::binary);
    if (!in) return 0;
    std::unordered_map<int64_t, int> gs, mg;
    for (size_t i = 0; i < gamersky.markers.size(); ++i) gs.emplace(gamersky.markers[i].id, static_cast<int>(i));
    for (size_t i = 0; i < mapgenie.markers.size(); ++i) mg.emplace(mapgenie.markers[i].id, static_cast<int>(i));
    std::string line;
    while (std::getline(in, line)) {
        std::istringstream fields(line);
        int64_t from = 0, to = 0;
        if (!(fields >> from >> to)) continue;  // comment or blank line
        const auto a = gs.find(from), b = mg.find(to);
        if (a != gs.end() && b != mg.end()) gamerskyLinks.emplace_back(a->second, b->second);
    }
    return static_cast<int>(gamerskyLinks.size());
}

static void clearLocalTexts(Dataset& ds) {
    for (auto& g : ds.groups) g.wnameLocal.clear();
    for (auto& c : ds.categories) c.wnameLocal.clear();
    for (auto& m : ds.markers) {
        m.wtitleLocal.clear();
        m.wdescLocal.clear();
        m.hideData = false;
    }
}

static void applyGamerskyPart(Dataset& gamersky, const Json& root, bool onlyMissing = false) {
    if (const Json* part = root.get("gamersky"); part && part->isObject()) {
        applyTexts(gamersky, *part, onlyMissing);
    }
}

static void copyLinkedMapgenieTextsToGamersky(Dataset& gamersky, const Dataset& mapgenie,
                                              const std::vector<std::pair<int, int>>& links) {
    for (const auto& [from, to] : links) {
        Marker& m = gamersky.markers[static_cast<size_t>(from)];
        const Marker& same = mapgenie.markers[static_cast<size_t>(to)];
        m.wtitleLocal = same.displayTitle();
        m.wdescLocal = same.guideText();
        m.hideData = true;
    }
}

bool MapDataStore::applyMarkerLanguage(const std::filesystem::path& dataDir, const std::string& code) {
    m_markerLangCode = code;
    clearLocalTexts(mapgenie);
    clearLocalTexts(gamersky);
    m_districtNames.clear();
    applyDistrictLanguage(code);
    const bool isZh = !code.empty() && code.rfind("zh", 0) == 0;
    foldGamersky = !code.empty() && !isZh;
    m_twinSyncActive = isZh;
    m_twinIndexBuilt = false;  // Gamersky's pairs are in it in Chinese only
    if (code.empty()) return false;

    Json root;
    const bool found = readMarkerTexts(dataDir, code, root);
    if (found) {
        applyTexts(mapgenie, root);
        if (const Json* names = root.get("districts")) {
            for (const auto& [name, text] : names->obj) if (text.isString()) m_districtNames[name] = utf8ToWide(text.str);
        }
        applyDistrictLanguage(code);
    }
    if (isZh) {
        if (found) applyGamerskyPart(gamersky, root);
        return found;  // Gamersky's own language
    }
    // Gamersky is in Chinese (#32). In the other languages, the most precise text first: this language's own,
    // the one of the same object at MapGenie (gamersky_links.txt), then the English one
    copyLinkedMapgenieTextsToGamersky(gamersky, mapgenie, gamerskyLinks);
    // Some ids exist in both sources: Gamersky has its own part of the file
    if (found) applyGamerskyPart(gamersky, root);
    if (Json english; code != "en" && readMarkerTexts(dataDir, "en", english)) {
        applyGamerskyPart(gamersky, english, true);
    }
    return found;
}

void MapDataStore::ensureTwinIndex() const {
    if (m_twinIndexBuilt) return;
    m_twinKeys.clear();
    for (const auto& places : sameObjects) {
        for (const auto& key : places) {
            for (const auto& other : places) if (other != key) m_twinKeys[key].push_back(other);
        }
    }
    static const std::vector<std::pair<int, int>> kNoLinks;
    for (const auto& [gsIdx, mgIdx] : gamerskyMirrored() ? gamerskyLinks : kNoLinks) {
        if (gsIdx < 0 || gsIdx >= static_cast<int>(gamersky.markers.size()) ||
            mgIdx < 0 || mgIdx >= static_cast<int>(mapgenie.markers.size())) continue;
        const std::string& gsKey = gamersky.markers[static_cast<size_t>(gsIdx)].progressKey;
        const std::string& mgKey = mapgenie.markers[static_cast<size_t>(mgIdx)].progressKey;
        auto& gList = m_twinKeys[gsKey];
        if (std::find(gList.begin(), gList.end(), mgKey) == gList.end()) gList.push_back(mgKey);
        auto& mList = m_twinKeys[mgKey];
        if (std::find(mList.begin(), mList.end(), gsKey) == mList.end()) mList.push_back(gsKey);
    }
    // The same object can have several Gamersky markers: every marker of the group knows all the others,
    // or one left ticked would bring the others back at the next start
    std::unordered_map<std::string, std::vector<std::string>> groups;
    for (const auto& [key, direct] : m_twinKeys) {
        std::vector<std::string> group{key};
        for (size_t i = 0; i < group.size(); ++i) {
            const auto it = m_twinKeys.find(group[i]);
            if (it == m_twinKeys.end()) continue;
            for (const auto& twin : it->second) {
                if (std::find(group.begin(), group.end(), twin) == group.end()) group.push_back(twin);
            }
        }
        group.erase(group.begin());
        groups.emplace(key, std::move(group));
    }
    m_twinKeys = std::move(groups);
    m_twinIndexBuilt = true;
}

bool MapDataStore::setKeyCollected(const std::string& key, bool wantCollected) {
    ensureKeyIndex();
    auto it = m_keyIndex.find(key);
    if (it == m_keyIndex.end()) {
        if (!wantCollected) progress.collected.erase(key);  // a place no longer on the map: it would tick its twins again
        return false;
    }
    auto& ds = datasetFor(it->second.source);
    Marker& marker = ds.markers[static_cast<size_t>(it->second.index)];
    if (marker.collectedCached == wantCollected && progress.isCollected(key) == wantCollected) return false;
    if (wantCollected) progress.collected.insert(key);
    else progress.collected.erase(key);
    if (marker.collectedCached != wantCollected) {
        marker.collectedCached = wantCollected;
        if (marker.catIndex >= 0 && marker.catIndex < static_cast<int>(ds.categories.size())) {
            ds.categories[marker.catIndex].collectedCount += wantCollected ? 1 : -1;
            if (ds.categories[marker.catIndex].collectedCount < 0) ds.categories[marker.catIndex].collectedCount = 0;
        }
    }
    return true;
}

std::string MapDataStore::nearestKeyOfCategory(int catId, double wx, double wy, double maxDist) const {
    const Marker* best = nullptr;
    for (const auto& m : mapgenie.markers) {
        if (m.catId != catId) continue;
        const double d = std::hypot(m.wx - wx, m.wy - wy);
        if (d > maxDist) continue;
        maxDist = d;
        best = &m;
    }
    return best ? best->progressKey : std::string{};
}

int MapDataStore::syncTwins(bool saveToDisk) {
    if (!mirrorTwinsEnabled()) return 0;
    int mirrored = 0;
    ensureTwinIndex();
    for (const auto& [key, twins] : m_twinKeys) {
        if (!progress.isCollected(key)) continue;
        for (const auto& twin : twins) {
            if (setKeyCollected(twin, true)) ++mirrored;
        }
    }
    if (mirrored > 0) {
        ++collectionRevision;
        if (saveToDisk) saveProgress();
    }
    return mirrored;
}

bool MapDataStore::toggleCollected(const MarkerRef& ref) {
    const Marker* m = getMarker(ref);
    if (!m) return false;
    const std::string key = m->progressKey;
    const bool nowCollected = !m->collectedCached;
    setKeyCollected(key, nowCollected);
    ++collectionRevision;
    if (mirrorTwinsEnabled()) {
        ensureTwinIndex();
        if (auto it = m_twinKeys.find(key); it != m_twinKeys.end()) {
            for (const auto& twin : it->second) setKeyCollected(twin, nowCollected);
        }
    }
    saveProgress();
    return nowCollected;
}

bool MapDataStore::saveProgress(int tries) {
    std::lock_guard<std::mutex> lk(m_saveMtx);
    const bool saved = progress.save(progressPath, tries);
    if (progress.takeMerged()) {
        ++collectionRevision;
        for (Dataset* ds : {&gamersky, &mapgenie}) ds->recountCollected(progress);
    }
    if (saved && m_saveFailures > 0) vh::log("Progress: saved again");
    if (!saved && m_saveFailures == 0) vh::log("Progress: progress.json could not be written, tried again every few seconds");
    m_saveFailures = saved ? 0 : m_saveFailures + 1;
    if (m_saveFailures == 3) progressNotice = ProgressNotice::NotSaved;  // not for a short hold by an antivirus
    m_progressUnsaved = !saved;
    return saved;
}

bool MapDataStore::restoreProgress(const ProgressCopy& from, const std::string& stamp) {
    ProgressCopy copy = from;
    foldProgress(*this, copy.collected);  // one of before 1.47
    std::lock_guard<std::mutex> lk(m_saveMtx);
    if (!progress.restore(progressPath, copy, stamp)) {
        vh::log("Progress: the copy %s could not be restored, nothing changed", copy.stamp.c_str());
        return false;
    }
    for (Dataset* ds : {&gamersky, &mapgenie}) ds->recountCollected(progress);
    ++collectionRevision;
    m_saveFailures = 0;
    m_progressUnsaved = false;
    vh::log("Progress: copy %s restored, %zu marker(s)", copy.stamp.c_str(), progress.collected.size());
    return true;
}

int MapDataStore::resyncProgress(const std::vector<std::string>& untick, const std::string& stamp) {
    ProgressCopy after;
    after.stamp = stamp;
    after.readable = true;
    after.collected = progress.collected;
    const bool mirrorTwins = mirrorTwinsEnabled();
    if (mirrorTwins) ensureTwinIndex();
    int removed = 0;
    for (const auto& key : untick) {
        removed += static_cast<int>(after.collected.erase(key));
        if (mirrorTwins) {
            if (auto it = m_twinKeys.find(key); it != m_twinKeys.end()) {
                for (const auto& twin : it->second) after.collected.erase(twin);
            }
        }
    }
    if (removed == 0) return 0;
    if (!restoreProgress(after, stamp)) return -1;
    vh::log("Progress: resync to the loaded save, %d marker(s) unticked, %zu left", removed, progress.collected.size());
    return removed;
}

void MapDataStore::retryProgressSave() {
    if (m_progressUnsaved) saveProgress(1);  // again soon: the icons do not wait for it
}

void MapDataStore::ensureKeyIndex() const {
    if (!m_keyIndex.empty()) return;
    for (const Dataset* ds : {&gamersky, &mapgenie}) {
        for (int i = 0; i < static_cast<int>(ds->markers.size()); ++i) {
            m_keyIndex.emplace(ds->markers[i].progressKey, MarkerRef{ds->source, i});
        }
    }
}

std::string MapDataStore::nearestUncollectedKey(const std::vector<std::string>& keys, double wx, double wy,
                                                double maxDist, double* outDist) {
    ensureKeyIndex();
    std::string best;
    double bestDist = maxDist;
    for (const auto& key : keys) {
        auto it = m_keyIndex.find(key);
        if (it == m_keyIndex.end() || datasetFor(it->second.source).markers[it->second.index].collectedCached) continue;
        const Marker& m = datasetFor(it->second.source).markers[it->second.index];
        const double dist = std::hypot(m.wx - wx, m.wy - wy);
        if (dist <= bestDist) {
            bestDist = dist;
            best = key;
        }
    }
    if (outDist && !best.empty()) *outDist = bestDist;
    return best;
}

MarkerRef MapDataStore::refOf(const std::string& key) const {
    ensureKeyIndex();
    const auto it = m_keyIndex.find(key);
    return it == m_keyIndex.end() ? MarkerRef{} : it->second;
}

void MapDataStore::setClosed(const std::vector<std::pair<std::string, int>>& places) {
    const auto at = [&](const MarkerRef& ref) -> Marker& {
        return (ref.source == MapSource::MapGenie ? mapgenie : gamersky).markers[ref.index];
    };
    for (const auto& ref : m_closed) {
        at(ref).closedNow = false;
        at(ref).reopenMinute = -1;
    }
    m_closed.clear();
    for (const auto& [key, minute] : places) {
        const MarkerRef ref = refOf(key);
        if (!ref.valid()) continue;
        at(ref).closedNow = true;
        at(ref).reopenMinute = minute;
        m_closed.push_back(ref);
    }
}

bool MapDataStore::setEdit(Marker& m, const MarkerEdit* edit) {
    const bool place = edit && edit->hasPlace && !edit->original && std::isfinite(edit->x) && std::isfinite(edit->y) && std::isfinite(edit->z) &&
                       std::hypot(edit->x - m.ox, edit->y - m.oy) <= kMaxMoveM;
    const double wx = place ? edit->x : m.ox, wy = place ? edit->y : m.oy;
    const bool changed = wx != m.wx || wy != m.wy;
    m.wx = wx;
    m.wy = wy;
    m.moved = place;
    m.oz = place ? static_cast<float>(edit->z) : 0.0f;
    m.wnoteOwn = edit ? utf8ToWide(edit->note) : std::wstring{};
    return changed;
}

void MapDataStore::applyEdits(const MarkerEdits& edits) {
    bool gridOf[2] = {false, false};
    for (const auto& [key, edit] : edits.all()) {
        const MarkerRef ref = refOf(key);
        if (ref.valid() && setEdit(datasetFor(ref.source).markers[static_cast<size_t>(ref.index)], &edit)) {
            gridOf[ref.source == MapSource::MapGenie ? 1 : 0] = true;
        }
    }
    if (gridOf[0] || gridOf[1]) ++collectionRevision;
    if (gridOf[0]) gamersky.buildWorldGrid();
    if (gridOf[1]) mapgenie.buildWorldGrid();
}

bool MapDataStore::applyEdit(const std::string& key, const MarkerEdit* edit) {
    const MarkerRef ref = refOf(key);
    if (!ref.valid()) return false;
    Dataset& ds = datasetFor(ref.source);
    if (setEdit(ds.markers[static_cast<size_t>(ref.index)], edit)) {
        ds.buildWorldGrid();
        ++collectionRevision;
    }
    return true;
}

namespace {
void moveTileGridEntry(Dataset& ds, int markerIdx, double oldTx, double oldTy, double newTx, double newTy) {
    const int oldGx = std::clamp(static_cast<int>(oldTx * Dataset::kGridN), 0, Dataset::kGridN - 1);
    const int oldGy = std::clamp(static_cast<int>(oldTy * Dataset::kGridN), 0, Dataset::kGridN - 1);
    const int newGx = std::clamp(static_cast<int>(newTx * Dataset::kGridN), 0, Dataset::kGridN - 1);
    const int newGy = std::clamp(static_cast<int>(newTy * Dataset::kGridN), 0, Dataset::kGridN - 1);
    if (oldGx == newGx && oldGy == newGy) return;
    auto& from = ds.grid[oldGy * Dataset::kGridN + oldGx];
    from.erase(std::remove(from.begin(), from.end(), markerIdx), from.end());
    ds.grid[newGy * Dataset::kGridN + newGx].push_back(markerIdx);
}

void assignRefinedMarkerCoords(Dataset& ds, int markerIdx, Marker& m,
                               double wx, double wy, float wz, double newTx, double newTy) {
    moveTileGridEntry(ds, markerIdx, m.tx, m.ty, newTx, newTy);
    m.tx = newTx;
    m.ty = newTy;
    m.wx = wx;
    m.wy = wy;
    m.ox = wx;
    m.oy = wy;
    m.wz = wz;
    m.hasWz = true;
    m.exact3d = true;
    m.runtimeRefined = true;
}

bool isFiniteRefineInput(double wx, double wy, float wz) {
    return std::isfinite(wx) && std::isfinite(wy) && std::isfinite(wz);
}

bool isAlreadySettledExact3d(const Marker& m, double dxy, double dz) {
    return m.hasWz && m.exact3d && std::hypot(dxy, dz) < 0.02;
}

std::string mirrorRuntimeRefinementToTwins(MapDataStore& store, const std::vector<std::string>& twinKeys,
                                           double oldWx, double oldWy, double wx, double wy, float wz,
                                           double newTx, double newTy, double maxTwinGapM) {
    std::string firstTwinKey;
    bool twinGridDirty[2] = {false, false};
    for (const auto& twinKey : twinKeys) {
        const MarkerRef tref = store.refOf(twinKey);
        if (!tref.valid()) continue;
        Dataset& tds = store.datasetFor(tref.source);
        Marker& tm = tds.markers[static_cast<size_t>(tref.index)];
        if (tm.moved || std::hypot(tm.wx - oldWx, tm.wy - oldWy) > maxTwinGapM) continue;
        assignRefinedMarkerCoords(tds, tref.index, tm, wx, wy, wz, newTx, newTy);
        twinGridDirty[tref.source == MapSource::MapGenie ? 1 : 0] = true;
        if (firstTwinKey.empty()) firstTwinKey = twinKey;
    }
    if (twinGridDirty[0]) store.gamersky.buildWorldGrid();
    if (twinGridDirty[1]) store.mapgenie.buildWorldGrid();
    return firstTwinKey;
}
}  // namespace

MapDataStore::RuntimeRefineResult MapDataStore::applyRuntimeRefinement(const std::string& key,
                                                                       double wx, double wy, float wz,
                                                                       double maxTwinGapM) {
    RuntimeRefineResult res;
    if (!isFiniteRefineInput(wx, wy, wz)) return res;
    const MarkerRef ref = refOf(key);
    if (!ref.valid()) return res;
    Dataset& ds = datasetFor(ref.source);
    Marker& m = ds.markers[static_cast<size_t>(ref.index)];
    if (m.moved) return res;  // Never overwrite a player's own survey placement

    const double oldWx = m.wx;
    const double oldWy = m.wy;
    res.dxy = std::hypot(wx - oldWx, wy - oldWy);
    res.dz = m.hasWz ? (static_cast<double>(wz) - static_cast<double>(m.wz)) : 0.0;
    if (isAlreadySettledExact3d(m, res.dxy, res.dz)) return res;

    double newTx = m.tx, newTy = m.ty;
    Calibration{}.worldToTile01(wx, wy, newTx, newTy);
    assignRefinedMarkerCoords(ds, ref.index, m, wx, wy, wz, newTx, newTy);
    ds.buildWorldGrid();
    ++collectionRevision;

    res.updated = true;
    res.progressKey = m.progressKey;

    // Only the markers linked to this one in the other source. The groups of ensureTwinIndex also hold
    // its neighbours of the same source: moved with it, they would all end up on the same spot.
    std::vector<std::string> linked;
    for (const auto& [gsIdx, mgIdx] : gamerskyLinks) {
        const bool fromMg = ref.source == MapSource::MapGenie;
        if ((fromMg ? mgIdx : gsIdx) != ref.index) continue;
        const Dataset& other = fromMg ? gamersky : mapgenie;
        const int otherIdx = fromMg ? gsIdx : mgIdx;
        if (otherIdx < 0 || otherIdx >= static_cast<int>(other.markers.size())) continue;
        linked.push_back(other.markers[static_cast<size_t>(otherIdx)].progressKey);
    }
    if (!linked.empty()) {
        res.twinKey = mirrorRuntimeRefinementToTwins(*this, linked, oldWx, oldWy, wx, wy, wz, newTx, newTy, maxTwinGapM);
    }
    return res;
}

MarkerRef MapDataStore::nearestMarker(MapSource source, double wx, double wy, double maxDist) const {
    MarkerRef best;
    double bestDist = maxDist;
    for (const Dataset* ds : {&gamersky, &mapgenie}) {
        if (source != MapSource::Both && source != ds->source) continue;
        for (int i = 0; i < static_cast<int>(ds->markers.size()); ++i) {
            const double dist = std::hypot(ds->markers[i].wx - wx, ds->markers[i].wy - wy);
            if (dist > bestDist) continue;
            bestDist = dist;
            best = MarkerRef{ds->source, i};
        }
    }
    return best;
}

std::string MapDataStore::nearestUncollectedKeyAlong(const std::vector<std::string>& keys,
                                                     const std::vector<std::pair<double, double>>& path,
                                                     double maxDist, double* outDist) {
    std::string best;
    double bestDist = maxDist;
    for (const auto& [wx, wy] : path) {
        double dist = 0.0;
        const std::string key = nearestUncollectedKey(keys, wx, wy, bestDist, &dist);
        if (!key.empty() && dist <= bestDist) {
            bestDist = dist;
            best = key;
        }
    }
    if (outDist && !best.empty()) *outDist = bestDist;
    return best;
}

std::string MapDataStore::nearestKeyAlong(const std::vector<std::string>& keys,
                                          const std::vector<std::pair<double, double>>& path, double wx, double wy,
                                          double maxFromPlayer, double maxDist, double* outDist) {
    ensureKeyIndex();
    std::string best;
    double bestDist = maxDist;
    for (const auto& key : keys) {
        auto it = m_keyIndex.find(key);
        if (it == m_keyIndex.end()) continue;
        const Marker& m = datasetFor(it->second.source).markers[it->second.index];
        if (std::hypot(m.wx - wx, m.wy - wy) > maxFromPlayer) continue;
        for (const auto& [px, py] : path) {
            const double dist = std::hypot(m.wx - px, m.wy - py);
            if (dist <= bestDist) {
                bestDist = dist;
                best = key;
            }
        }
    }
    if (outDist && !best.empty()) *outDist = bestDist;
    return best;
}

void MapDataStore::worldBlips(MapSource activeSource, double wx, double wy, std::vector<NearbyMarker>& out,
                              bool includeCollected) const {
    selectBlips(activeSource, wx, wy, std::numeric_limits<double>::infinity(), out.max_size(), out, includeCollected);
}

void MapDataStore::nearestUncollected(MapSource activeSource, double wx, double wy, double maxDist,
                                      size_t maxCount, std::vector<NearbyMarker>& out) const {
    selectBlips(activeSource, wx, wy, maxDist, maxCount, out, false);
}

template <class Append>
static void visitBlipCandidates(const Dataset& ds, double wx, double wy, double maxDist,
                                std::vector<int>& candidates, const Append& append) {
    if (maxDist == std::numeric_limits<double>::infinity()) {
        // No spatial culling for the world map. Never convert infinite bounds to grid indices.
        for (const Marker& m : ds.markers) append(m);
    } else {
        ds.queryWorldRect(wx - maxDist, wy - maxDist, wx + maxDist, wy + maxDist, candidates);
        for (int idx : candidates) append(ds.markers[idx]);
    }
}

static void keepNearestBlips(std::vector<MapDataStore::NearbyMarker>& out, size_t maxCount) {
    const auto nearer = [](const MapDataStore::NearbyMarker& a, const MapDataStore::NearbyMarker& b) {
        if (a.collected != b.collected) return !a.collected;
        return a.dist != b.dist ? a.dist < b.dist : a.progressKey < b.progressKey;
    };
    if (out.size() > maxCount) {
        std::nth_element(out.begin(), out.begin() + static_cast<std::ptrdiff_t>(maxCount), out.end(), nearer);
        out.resize(maxCount);
    }
    std::sort(out.begin(), out.end(), nearer);
}

void MapDataStore::selectBlips(MapSource activeSource, double wx, double wy, double maxDist,
                              size_t maxCount, std::vector<NearbyMarker>& out, bool includeCollected) const {
    out.clear();
    if (maxCount == 0) return;
    std::vector<int> candidates;
    for (const Dataset* ds : {&gamersky, &mapgenie}) {
        if (!ds->loaded || (activeSource != MapSource::Both && activeSource != ds->source)) continue;
        const auto append = [&](const Marker& m) {
            if ((!includeCollected && m.collectedCached) || !shown(*ds, m)) return;
            double sx = 0.0, sy = 0.0;
            shownPos(m, sx, sy);
            const double dist = std::hypot(sx - wx, sy - wy);
            if (!std::isfinite(dist) || dist > maxDist) return;
            const Category& cat = ds->categories[m.catIndex];
            const CategoryGroup* group = cat.groupIndex >= 0 && cat.groupIndex < static_cast<int>(ds->groups.size())
                ? &ds->groups[cat.groupIndex] : nullptr;
            out.push_back({m.progressKey, sx, sy, dist, &cat, group, vague(m), wideToUtf8(m.displayTitle()),
                           m.collectedCached, m.wz, m.hasWz, m.exact3d || m.runtimeRefined});
        };
        visitBlipCandidates(*ds, wx, wy, maxDist, candidates, append);
    }
    keepNearestBlips(out, maxCount);
}

MarkerRef MapDataStore::nearestUncollectedRef(MapSource activeSource, double wx, double wy, MapSource onlySource,
                                              int onlyCat, const MarkerRef& skip, double* outDist, bool exact) const {
    MarkerRef best;
    double bestDist = 0.0;
    for (const Dataset* ds : {&gamersky, &mapgenie}) {
        if (!ds->loaded) continue;
        if (onlyCat >= 0 ? ds->source != onlySource
                         : (activeSource != MapSource::Both && activeSource != ds->source)) continue;
        for (int idx = 0; idx < static_cast<int>(ds->markers.size()); ++idx) {
            const Marker& m = ds->markers[idx];
            if (m.collectedCached || m.catIndex < 0 || m.catIndex >= static_cast<int>(ds->categories.size())) continue;
            if (onlyCat >= 0 ? m.catIndex != onlyCat || !inDistrict(m) : !shown(*ds, m)) continue;
            const MarkerRef ref{ds->source, idx};
            if (ref == skip) continue;
            double sx = m.wx, sy = m.wy;
            if (!exact) shownPos(m, sx, sy);
            const double dist = std::hypot(sx - wx, sy - wy);
            if (!best.valid() || dist < bestDist) {
                best = ref;
                bestDist = dist;
            }
        }
    }
    if (outDist) *outDist = bestDist;
    return best;
}

void MapDataStore::uncollectedRefs(MapSource activeSource, MapSource onlySource, int onlyCat,
                                   std::vector<MarkerRef>& out) const {
    out.clear();
    for (const Dataset* ds : {&gamersky, &mapgenie}) {
        if (!ds->loaded) continue;
        if (onlyCat >= 0 ? ds->source != onlySource
                         : (activeSource != MapSource::Both && activeSource != ds->source)) continue;
        for (int idx = 0; idx < static_cast<int>(ds->markers.size()); ++idx) {
            const Marker& m = ds->markers[idx];
            if (m.collectedCached || m.catIndex < 0 || m.catIndex >= static_cast<int>(ds->categories.size())) continue;
            if (onlyCat >= 0 ? m.catIndex != onlyCat || !inDistrict(m) : !shown(*ds, m)) continue;
            out.push_back({ds->source, idx});
        }
    }
}

int MapDataStore::markCollectedKeys(const std::vector<std::string>& keys, bool saveToDisk) {
    if (keys.empty()) return 0;
    ensureKeyIndex();
    const bool mirrorTwins = mirrorTwinsEnabled();
    if (mirrorTwins) ensureTwinIndex();
    int added = 0;
    int mirrored = 0;
    for (const auto& key : keys) {
        if (setKeyCollected(key, true)) ++added;
        if (mirrorTwins) {
            if (auto it = m_twinKeys.find(key); it != m_twinKeys.end()) {
                for (const auto& twin : it->second) {
                    if (setKeyCollected(twin, true)) ++mirrored;
                }
            }
        }
    }
    if (added > 0 || mirrored > 0) {
        ++collectionRevision;
        if (saveToDisk) saveProgress();
    }
    return added;
}

bool MapDataStore::isCollected(const MarkerRef& ref) const {
    const Marker* m = getMarker(ref);
    return m && m->collectedCached;
}

void MapDataStore::shownPos(const Marker& m, double& wx, double& wy) const {
    if (vague(m)) {
        searchCircleCenter(m.wx, m.wy, static_cast<double>(searchCircleM), wx, wy);
    } else {
        wx = m.wx;
        wy = m.wy;
    }
}

bool MapDataStore::reveal(const MarkerRef& ref) {
    if (!getMarker(ref)) return false;
    Marker& m = datasetFor(ref.source).markers[static_cast<size_t>(ref.index)];
    const bool was = vague(m);
    m.revealed = true;
    return was;
}

const Marker* MapDataStore::getMarker(const MarkerRef& ref) const {
    if (!ref.valid()) return nullptr;
    const auto& ds = datasetFor(ref.source);
    if (ref.index < 0 || ref.index >= static_cast<int>(ds.markers.size())) return nullptr;
    return &ds.markers[ref.index];
}

const Category* MapDataStore::getCategory(const MarkerRef& ref) const {
    const Marker* m = getMarker(ref);
    if (!m || m->catIndex < 0) return nullptr;
    const auto& ds = datasetFor(ref.source);
    if (m->catIndex >= static_cast<int>(ds.categories.size())) return nullptr;
    return &ds.categories[m->catIndex];
}

void MapDataStore::search(MapSource activeSource, const std::string& utf8Query,
                          double playerWx, double playerWy, bool hideCollected,
                          std::vector<MarkerRef>& outResults, size_t maxResults, const std::wstring& locale) const {
    outResults.clear();
    std::string q = toLowerAscii(utf8Query);
    if (q.empty()) return;
    // Texts of the interface language: accent- and case-blind, with the language's locale
    const std::wstring localQuery = locale.empty() ? std::wstring{} : utf8ToWide(q);
    auto matchLocal = [&](const std::wstring& text) {
        if (localQuery.empty() || text.empty()) return -1;
        return FindNLSStringEx(locale.c_str(), FIND_FROMSTART | NORM_IGNORECASE | NORM_IGNORENONSPACE,
                               text.c_str(), static_cast<int>(text.size()),
                               localQuery.c_str(), static_cast<int>(localQuery.size()),
                               nullptr, nullptr, nullptr, 0);
    };

    struct Scored {
        MarkerRef ref;
        int score;
        double dist;
    };
    std::vector<Scored> hits;

    auto scanDataset = [&](const Dataset& ds) {
        if (!ds.loaded) return;
        std::vector<bool> inGroup(ds.categories.size(), false);  // the group's name: found last, with the descriptions
        for (const auto& g : ds.groups) {
            if (toLowerAscii(g.name).find(q) == std::string::npos && matchLocal(g.wnameLocal) < 0) continue;
            for (const int c : g.categoryIndices) inGroup[static_cast<size_t>(c)] = true;
        }
        for (int i = 0; i < static_cast<int>(ds.markers.size()); ++i) {
            const auto& m = ds.markers[i];
            if (hideCollected && m.collectedCached) continue;
            int score = 0;
            const auto titleMatch = m.titleLower.find(q);
            const int localTitleMatch = matchLocal(m.wtitleLocal);
            if (titleMatch != std::string::npos || localTitleMatch >= 0) {
                score = (titleMatch == 0 || localTitleMatch == 0) ? 3 : 2;
            } else if (m.catIndex >= 0 && (toLowerAscii(ds.categories[m.catIndex].name).find(q) != std::string::npos ||
                                          matchLocal(ds.categories[m.catIndex].wnameLocal) >= 0)) {
                score = 2;
            } else if ((!m.desc.empty() && toLowerAscii(m.desc).find(q) != std::string::npos) ||
                       matchLocal(m.wdescLocal) >= 0 || matchLocal(m.wnoteOwn) >= 0 ||
                       (m.catIndex >= 0 && inGroup[static_cast<size_t>(m.catIndex)])) {
                score = 1;
            }
            if (score > 0) {
                double d = std::hypot(m.wx - playerWx, m.wy - playerWy);
                hits.push_back({{ds.source, i}, score, d});
            }
        }
    };

    if (activeSource == MapSource::Gamersky || activeSource == MapSource::Both) scanDataset(gamersky);
    if (activeSource == MapSource::MapGenie || activeSource == MapSource::Both) scanDataset(mapgenie);

    std::sort(hits.begin(), hits.end(), [](const Scored& a, const Scored& b) {
        if (a.score != b.score) return a.score > b.score;
        return a.dist < b.dist;
    });

    if (hits.size() > maxResults) hits.resize(maxResults);
    outResults.reserve(hits.size());
    for (const auto& h : hits) outResults.push_back(h.ref);
}

void MapDataStore::totalsFor(MapSource activeSource, int& outCollected, int& outTotal) const {
    outCollected = 0;
    outTotal = 0;
    auto addDs = [&](const Dataset& ds) {
        for (const auto& c : ds.categories) {
            outTotal += c.totalCount;
            outCollected += c.collectedCount;
        }
    };
    if (activeSource == MapSource::Gamersky || activeSource == MapSource::Both) addDs(gamersky);
    if (activeSource == MapSource::MapGenie || activeSource == MapSource::Both) addDs(mapgenie);
}

void MapDataStore::trackerEntries(MapSource activeSource, std::vector<TrackerEntry>& out,
                                  int& outCollected, int& outTotal) const {
    out.clear();
    outCollected = 0;
    outTotal = 0;
    auto addDs = [&](const Dataset& ds) {
        if (!ds.loaded) return;
        for (int gi = 0; gi < static_cast<int>(ds.groups.size()); ++gi) {
            TrackerEntry e{ds.source, gi, -1, 0, 0};
            for (int ci : ds.groups[gi].categoryIndices) {
                const auto& c = ds.categories[ci];
                if (!c.enabled || c.totalCount <= 0) continue;
                if (e.catIdx < 0) e.catIdx = ci;
                int found = 0, total = 0;
                categoryCounts(ds.source, ci, found, total);
                e.total += total;
                e.collected += std::min(found, total);
            }
            if (e.catIdx < 0 || e.total == 0) continue;
            out.push_back(e);
            outTotal += e.total;
            outCollected += e.collected;
        }
    };
    if (activeSource == MapSource::Gamersky || activeSource == MapSource::Both) addDs(gamersky);
    if (activeSource == MapSource::MapGenie || activeSource == MapSource::Both) addDs(mapgenie);

    auto rank = [](const TrackerEntry& e) {
        if (e.collected >= e.total) return 2;
        return e.collected > 0 ? 0 : 1;
    };
    std::stable_sort(out.begin(), out.end(),
                     [&](const TrackerEntry& a, const TrackerEntry& b) { return rank(a) < rank(b); });
}

}  // namespace lmap
