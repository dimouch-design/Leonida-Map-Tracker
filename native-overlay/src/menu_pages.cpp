// The pages of the menu since 1.55: the player's game first, the filters as families, the badges.
// Plain shapes only (lines, discs, rectangles, pictures): the PengVIn build draws nothing else.
#include "ui_renderer.h"
#include "ui_text.h"
#include "pad_menu.h"
#include "todo_line.h"
#include <algorithm>
#include <cmath>
#include <string_view>
#include <unordered_map>

namespace lmap {

namespace {
constexpr uint32_t kMain = 0xFF4DA6, kInfo = 0x38E8FF, kDone = 0x38D9A9, kWarn = 0xFFAA3B;
constexpr uint32_t kInk = 0xEDF5FF, kSoft = 0x9BB0CE;

D2D1_RECT_F inset(const D2D1_RECT_F& r, float x, float y) { return D2D1::RectF(r.left + x, r.top + y, r.right - x, r.bottom - y); }

// A button inside the list: only the part in sight takes the click
void clipLastButton(OverlayAppState& st, size_t before) {
    if (st.buttons.size() <= before) return;
    D2D1_RECT_F& r = st.buttons.back().rect;
    r.top = std::max(r.top, st.listRect.top);
    r.bottom = std::min(r.bottom, st.listRect.bottom);
    if (r.bottom <= r.top) st.buttons.pop_back();
}

bool hoveredInList(const OverlayAppState& st, const D2D1_RECT_F& r) {
    return ptIn(r, st.mouseX, st.mouseY) && ptIn(st.listRect, st.mouseX, st.mouseY);
}

// The picture of a line of the checklist: its first category's, or one for those that have nothing on the map
MenuIcon lineIcon(const OverlayAppState& st, const ProgressLine& line) {
    static const std::unordered_map<std::string_view, MenuIcon> own = {
        {"progress.story", {1, 1}}, {"progress.tasks", {8, 5}}, {"progress.drugs", {7, 4}}, {"progress.jewelry", {6, 2}}, {"progress.bills", {9, 4}},
        {"progress.vaults", {2, 6}}, {"progress.vehicles_sold", {6, 4}}, {"progress.styles", {5, 6}}, {"progress.challenges", {9, 6}},
        {"progress.bret", {5, 2}}, {"progress.vehicles_scanned", {7, 1}}, {"progress.weapons", {9, 3}}, {"progress.animals", {5, 5}}};
    if (const auto it = own.find(line.textKey); it != own.end()) return it->second;
    if (!line.categories.empty()) {
        const auto it = st.data.mapgenie.catIdToIndex.find(line.categories.front());
        if (it != st.data.mapgenie.catIdToIndex.end()) {
            const auto& own1 = st.data.mapgenie.categories[static_cast<size_t>(it->second)].ownRect;
            if (own1.valid()) return {own1.x / static_cast<int>(kAtlasCell), own1.y / static_cast<int>(kAtlasCell)};
        }
    }
    return {9, 6};
}

// A day (20270102) as the language writes it, in figures
std::wstring dayText(int day, const std::string& language) {
    const int y = day / 10000, m = day / 100 % 100, d = day % 100;
    wchar_t text[16];
    if (language.starts_with("en") || language.starts_with("zh")) std::swprintf(text, 16, L"%04d-%02d-%02d", y, m, d);
    else if (language.starts_with("de") || language.starts_with("pl") || language.starts_with("ru")) std::swprintf(text, 16, L"%02d.%02d.%04d", d, m, y);
    else std::swprintf(text, 16, L"%02d/%02d/%04d", d, m, y);
    return text;
}

void listButton(OverlayAppState& st, int id, const D2D1_RECT_F& r) {
    if (!st.menuOpen) return;
    const size_t before = st.buttons.size();
    st.buttons.push_back({id, r});
    clipLastButton(st, before);
}
}  // namespace

void UiRenderer::drawWords(ID2D1DeviceContext* dc, const std::wstring& text, IDWriteTextFormat* font, const D2D1_RECT_F& r, uint32_t rgb, float alpha) {
    m_brush->SetColor(rgba(rgb, alpha));
    dc->DrawText(text.c_str(), static_cast<UINT32>(text.size()), font, r, m_brush.Get(), D2D1_DRAW_TEXT_OPTIONS_CLIP);
}

void UiRenderer::drawCard(ID2D1DeviceContext* dc, const D2D1_RECT_F& r, bool hovered) {
    m_brush->SetColor(rgba(hovered ? 0x1C2840 : 0x131B2C, 0.92f));
    dc->FillRoundedRectangle(round(r, 8.0f), m_brush.Get());
}

void UiRenderer::drawBar(ID2D1DeviceContext* dc, const D2D1_RECT_F& r, float share, uint32_t rgb) {
    const float radius = (r.bottom - r.top) * 0.5f;
    m_brush->SetColor(rgba(0x24314A, 1.0f));
    dc->FillRoundedRectangle(round(r, radius), m_brush.Get());
    if (share <= 0.0f) return;
    const float w = std::max(r.bottom - r.top, (r.right - r.left) * std::min(share, 1.0f) * m_grown);
    m_brush->SetColor(rgba(rgb, 1.0f));
    dc->FillRoundedRectangle(round(D2D1::RectF(r.left, r.top, r.left + w, r.bottom), radius), m_brush.Get());
}

// A picture of the menu's theme, whatever icons are chosen for the map
void UiRenderer::drawCell(ID2D1DeviceContext* dc, OverlayAppState& st, IconAtlasManager& icons, MenuIcon icon, float x, float y, float size, float alpha) {
    icons.setAtlas(static_cast<int>(m_look));
    if (ID2D1Bitmap* atlas = icons.ownAtlas()) {
        const float left = static_cast<float>(icon.col) * kAtlasCell, top = static_cast<float>(icon.row) * kAtlasCell;
        dc->DrawBitmap(atlas, D2D1::RectF(x, y, x + size, y + size), alpha, D2D1_BITMAP_INTERPOLATION_MODE_LINEAR,
                       D2D1::RectF(left, top, left + kAtlasCell, top + kAtlasCell));
    }
    icons.setAtlas(st.cfg.iconAtlas());
}

// A folded map with a pin: the themes' own "cards" picture would be taken for the trading cards
void UiRenderer::drawMapIcon(ID2D1DeviceContext* dc, float x, float y, float size) {
    const float u = size / 30.0f;
    const auto fold = [&](float left, float lift, uint32_t rgb) {
        const D2D1_RECT_F r = D2D1::RectF(x + left * u, y + (8.0f - lift) * u, x + (left + 8.4f) * u, y + (26.0f - lift) * u);
        m_brush->SetColor(raw(rgb));
        dc->FillRectangle(r, m_brush.Get());
        m_brush->SetColor(raw(0x1D3B2A));
        dc->DrawRectangle(r, m_brush.Get(), 1.3f * u);
    };
    fold(2.4f, 0.0f, 0x7CC77A);
    fold(10.8f, 2.0f, 0xA5DB9B);
    fold(19.2f, 0.0f, 0x7CC77A);
    const float cx = x + 15.0f * u, cy = y + 9.5f * u;
    for (const bool edge : {true, false}) {  // white round it, so that it stands out on every theme
        const float more = edge ? 1.5f * u : 0.0f;
        m_brush->SetColor(raw(edge ? 0xFFFFFF : 0xE8344E));
        for (int i = 0; i <= 8; ++i) {  // narrower and narrower down to the point
            const float t = static_cast<float>(i) / 8.0f;
            dc->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy + t * 9.5f * u), (5.6f * (1.0f - t) + 0.5f) * u + more, (5.6f * (1.0f - t) + 0.5f) * u + more), m_brush.Get());
        }
    }
    m_brush->SetColor(raw(0xFFFFFF));
    dc->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), 2.2f * u, 2.2f * u), m_brush.Get());
}

// Three bars that climb
void UiRenderer::drawChartIcon(ID2D1DeviceContext* dc, float x, float y, float size) {
    const float u = size / 30.0f;
    constexpr struct { float left, top; uint32_t rgb; } bars[] = {{3.0f, 17.0f, 0x2FA8DC}, {11.5f, 10.0f, 0xF5B91E}, {20.0f, 3.0f, 0xE8344E}};
    for (const auto& bar : bars) {
        const D2D1_RECT_F r = D2D1::RectF(x + bar.left * u, y + bar.top * u, x + (bar.left + 7.0f) * u, y + 27.0f * u);
        m_brush->SetColor(raw(0xFFFFFF));
        dc->FillRectangle(D2D1::RectF(r.left - 1.4f * u, r.top - 1.4f * u, r.right + 1.4f * u, r.bottom + 1.4f * u), m_brush.Get());
        m_brush->SetColor(raw(bar.rgb));
        dc->FillRectangle(r, m_brush.Get());
    }
}

// The Stats page: the whole save, or this session
void UiRenderer::renderStatsHead(ID2D1DeviceContext* dc, OverlayAppState& st, float x0, float x1, float& y) {
    const float half = (x1 - x0 - 5.0f) * 0.5f;
    const D2D1_RECT_F all = D2D1::RectF(x0, y, x0 + half, y + 30.0f), session = D2D1::RectF(x1 - half, y, x1, y + 30.0f);
    drawPillButton(dc, st, BTN_STATS_ALL, all, tr(st, "stats.all"), !st.statsSession, ptIn(all, st.mouseX, st.mouseY), kInfo);
    drawPillButton(dc, st, BTN_STATS_SESSION, session, tr(st, "home.session"), st.statsSession, ptIn(session, st.mouseX, st.mouseY), kInfo);
    y += 35.0f;
    drawWords(dc, tr(st, st.board.stats.any() ? "stats.legend" : st.unsupportedGame ? "progress.unsupported" : "progress.unknown"), m_fontSmall.Get(), D2D1::RectF(x0 + 2.0f, y, x1, y + 18.0f), kSoft);
    y += 23.0f;
}

void UiRenderer::drawFigures(ID2D1DeviceContext* dc, OverlayAppState& st, IconAtlasManager& icons, const std::array<Figure, 4>& cells, const D2D1_RECT_F& r) {
    const float w = (r.right - r.left - 18.0f) / 4.0f;
    for (size_t i = 0; i < cells.size(); ++i) {
        const float left = r.left + static_cast<float>(i) * (w + 6.0f);
        const D2D1_RECT_F c = D2D1::RectF(left, r.top, left + w, r.bottom);
        drawCard(dc, c);
        drawCell(dc, st, icons, cells[i].icon, left + (w - 28.0f) * 0.5f, c.top + 7.0f, 28.0f);
        drawWords(dc, cells[i].value, cells[i].value.size() > 10 ? m_fontBodyCenter.Get() : m_fontFigure.Get(), D2D1::RectF(left + 1.0f, c.top + 35.0f, left + w - 1.0f, c.top + 58.0f), kInk);
        drawWords(dc, tr(st, cells[i].key), m_fontSmallCenter.Get(), D2D1::RectF(left + 2.0f, c.top + 58.0f, left + w - 2.0f, c.top + 78.0f), kSoft);
    }
}

void UiRenderer::renderMenuTabs(ID2D1DeviceContext* dc, OverlayAppState& st, IconAtlasManager& icons, float x0, float x1, float& y) {
    struct Tab { int id; const char* key; MenuIcon icon; bool on; };
    const Tab tabs[] = {
        {BTN_TAB_HOME, "menu.home", {9, 6}, st.activeTab == MenuTab::Home},
        {BTN_TAB_FILTERS, "menu.map", {-1, 0}, st.activeTab == MenuTab::Filters || st.activeTab == MenuTab::Search},
        {BTN_TAB_PROGRESS, "menu.progress", {0, 7}, st.activeTab == MenuTab::Progress},
        {BTN_TAB_STATS, "menu.stats", {-2, 0}, st.activeTab == MenuTab::Stats},
        {BTN_TAB_BADGES, "menu.badges", {2, 2}, st.activeTab == MenuTab::Badges},
        {BTN_TAB_SETTINGS, "menu.settings", {10, 7}, st.activeTab == MenuTab::Settings},
    };
    constexpr float kGap = 4.0f, kH = 52.0f, kIcon = 26.0f;
    const float w = (x1 - x0 - kGap * (std::size(tabs) - 1)) / static_cast<float>(std::size(tabs));
    for (size_t i = 0; i < std::size(tabs); ++i) {
        const float left = x0 + static_cast<float>(i) * (w + kGap);
        const D2D1_RECT_F r = D2D1::RectF(left, y, left + w, y + kH);
        drawPillButton(dc, st, tabs[i].id, r, L"", tabs[i].on, ptIn(r, st.mouseX, st.mouseY), kMain);
        const float ix = left + (w - kIcon) * 0.5f;
        if (tabs[i].icon.col == -1) drawMapIcon(dc, ix, y + 5.0f, kIcon);
        else if (tabs[i].icon.col == -2) drawChartIcon(dc, ix, y + 5.0f, kIcon);
        else drawCell(dc, st, icons, tabs[i].icon, ix, y + 5.0f, kIcon);
        m_brush->SetColor(raw(buttonInk(m_look, tabs[i].on)));
        const std::wstring name = tr(st, tabs[i].key);
        dc->DrawText(name.c_str(), static_cast<UINT32>(name.size()), m_fontSmallCenter.Get(),
                     D2D1::RectF(left + 1.0f, y + 32.0f, left + w - 1.0f, y + kH - 2.0f), m_brush.Get(), D2D1_DRAW_TEXT_OPTIONS_CLIP);
    }
    y += kH + 9.0f;
}

// The Awards page: the game's achievements, or the mod's badges
void UiRenderer::renderAwardsTabs(ID2D1DeviceContext* dc, OverlayAppState& st, float x0, float x1, float& y) {
    const float half = (x1 - x0 - 5.0f) * 0.5f;
    const D2D1_RECT_F game = D2D1::RectF(x0, y, x0 + half, y + 30.0f), mod = D2D1::RectF(x1 - half, y, x1, y + 30.0f);
    drawPillButton(dc, st, BTN_BADGES_GAME, game, tr(st, "ach.tab_game"), !st.modBadges, ptIn(game, st.mouseX, st.mouseY), kInfo);
    drawPillButton(dc, st, BTN_BADGES_MOD, mod, tr(st, "ach.tab_mod"), st.modBadges, ptIn(mod, st.mouseX, st.mouseY), kInfo);
    y += 39.0f;
}

void UiRenderer::renderAchievementsHead(ID2D1DeviceContext* dc, OverlayAppState& st, float x0, float x1, float& y) {
    const int won = achievementsWon(st.board.store.achievements);
    const bool known = st.achievementsKnown();
    drawWords(dc, known ? std::to_wstring(won) : L"?", m_fontBig.Get(), D2D1::RectF(x0, y, x0 + 62.0f, y + 36.0f), kMain);
    wchar_t text[160];
    std::swprintf(text, 160, tr(st, "ach.total"), kAchievements);
    drawWords(dc, text, m_fontBody.Get(), D2D1::RectF(x0 + 70.0f, y, x1, y + 20.0f), kInk);
    drawBar(dc, D2D1::RectF(x0 + 70.0f, y + 25.0f, x1, y + 33.0f), static_cast<float>(won) / kAchievements, kMain);
    y += 42.0f;
}

// One to a row: its name, what it asks, how far it is, and the way to the nearest place where it is done
void UiRenderer::renderAchievement(ID2D1DeviceContext* dc, OverlayAppState& st, IconAtlasManager& icons, const PlayerTelemetry& tel, int id, const D2D1_RECT_F& row) {
    const Achievement& a = achievement(id);
    const auto it = st.board.store.achievements.find(id);
    const AchievementMark m = it == st.board.store.achievements.end() ? AchievementMark{} : it->second;
    const bool won = m.won(), kept = st.secretKept(a);
    const D2D1_RECT_F r = D2D1::RectF(row.left, row.top, row.right, row.bottom - 4.0f);
    const bool canGo = !won && st.anyLeft(a.categories);
    const D2D1_RECT_F go = D2D1::RectF(r.right - 36.0f, r.top + 27.0f, r.right - 8.0f, r.top + 53.0f);
    const bool overGo = canGo && hoveredInList(st, go);
    drawCard(dc, r, kept && hoveredInList(st, r));
    if (won) {
        m_brush->SetColor(rgba(kWarn, 0.9f));
        dc->DrawRoundedRectangle(round(inset(r, 0.8f, 0.8f), 8.0f), m_brush.Get(), 1.6f);
    }
    if (canGo) {
        const size_t before = st.buttons.size();
        drawPillButton(dc, st, BTN_ACHIEVEMENT_GO_0 + id, go, figure(L"➜"), st.routeOfCategories(a.categories, tel), overGo, kMain);
        clipLastButton(st, before);
    }
    if (kept) listButton(st, BTN_ACHIEVEMENT_0 + id, r);
    drawCell(dc, st, icons, kept ? MenuIcon{11, 5} : a.icon, r.left + 8.0f, r.top + 11.0f, 40.0f, won ? 1.0f : m.percent > 0 ? 0.85f : 0.45f);
    const float left = r.left + 57.0f, right = r.right - 10.0f;
    const std::wstring side = won ? (m.day > AchievementMark::kLongAgo ? figure(dayText(m.day, st.cfg.uiLanguage)) : std::wstring(L"✓"))
                                  : m.percent > 0 ? figure(percentText(st, static_cast<float>(m.percent), 0)) : std::wstring();
    drawWords(dc, side, m_fontEnd.Get(), D2D1::RectF(right - 84.0f, r.top + 5.0f, right, r.top + 25.0f), won ? kDone : kInk);
    drawWords(dc, kept ? std::wstring(tr(st, "ach.secret")) : std::wstring(a.name), m_fontBody.Get(),
              D2D1::RectF(left, r.top + 5.0f, side.empty() ? right : right - (side.size() > 5 ? 84.0f : 46.0f), r.top + 25.0f), kInk);
    drawWords(dc, tr(st, kept ? "ach.secret.about" : ("ach." + std::to_string(id) + ".about").c_str()), m_fontNote.Get(),
              D2D1::RectF(left, r.top + 25.0f, canGo ? go.left - 6.0f : right, r.top + 59.0f), kSoft);
    if (!won && m.percent > 0) drawBar(dc, D2D1::RectF(left, r.bottom - 11.0f, right, r.bottom - 5.0f), static_cast<float>(m.percent) / 100.0f, kInfo);
}

void UiRenderer::renderNearAchievement(ID2D1DeviceContext* dc, OverlayAppState& st, IconAtlasManager& icons, int id, const D2D1_RECT_F& r) {
    const Achievement& a = achievement(id);
    const auto it = st.board.store.achievements.find(id);
    const int percent = it == st.board.store.achievements.end() ? 0 : it->second.percent;
    const bool kept = st.secretKept(a);
    drawCard(dc, r, hoveredInList(st, r));
    drawCell(dc, st, icons, kept ? MenuIcon{11, 5} : a.icon, r.left + 8.0f, r.top + 9.0f, 36.0f);
    const float left = r.left + 52.0f, right = r.right - 10.0f;
    const std::wstring name = kept ? std::wstring(tr(st, "ach.secret")) : std::wstring(a.name);
    drawWords(dc, name, name.size() > 20 ? m_fontSmall.Get() : m_fontBody.Get(), D2D1::RectF(left, r.top + 5.0f, r.right - 4.0f, r.top + 24.0f), kInk);
    drawWords(dc, figure(percentText(st, static_cast<float>(percent), 0)), m_fontSmall.Get(), D2D1::RectF(left, r.top + 24.0f, right, r.top + 42.0f), kWarn);
    drawBar(dc, D2D1::RectF(r.left + 10.0f, r.bottom - 15.0f, right, r.bottom - 9.0f), static_cast<float>(percent) / 100.0f, kWarn);
}

void UiRenderer::renderBadgesHead(ID2D1DeviceContext* dc, OverlayAppState& st, IconAtlasManager& icons, float x0, float x1, float& y) {
    const int stars = totalStars(st.board.store);
    drawWords(dc, std::to_wstring(stars), m_fontBig.Get(), D2D1::RectF(x0, y, x0 + 62.0f, y + 36.0f), kMain);
    wchar_t text[160];
    std::swprintf(text, 160, tr(st, "badge.total"), kAllStars);
    drawWords(dc, text, m_fontBody.Get(), D2D1::RectF(x0 + 70.0f, y, x1, y + 20.0f), kInk);
    drawBar(dc, D2D1::RectF(x0 + 70.0f, y + 25.0f, x1, y + 33.0f), static_cast<float>(stars) / kAllStars, kMain);
    y += 44.0f;
    static constexpr const char* kFamilies[kBadgeFamilies] = {"badge.family.collection", "badge.family.road", "badge.family.shooting",
                                                              "badge.family.stunts", "badge.family.police", "badge.family.life"};
    static constexpr MenuIcon kIcons[kBadgeFamilies] = {{11, 1}, {1, 6}, {9, 3}, {4, 5}, {10, 4}, {11, 7}};
    const float w = (x1 - x0 - 10.0f) / 3.0f;
    for (int i = 0; i < kBadgeFamilies; ++i) {
        const float left = x0 + static_cast<float>(i % 3) * (w + 5.0f), top = y + static_cast<float>(i / 3) * 36.0f;
        const D2D1_RECT_F r = D2D1::RectF(left, top, left + w, top + 31.0f);
        const bool on = st.badgeFamily == i;
        drawPillButton(dc, st, BTN_BADGE_FAMILY_0 + i, r, L"", on, ptIn(r, st.mouseX, st.mouseY), kMain);
        drawCell(dc, st, icons, kIcons[i], left + 5.0f, top + 4.0f, 23.0f);
        m_brush->SetColor(raw(buttonInk(m_look, on)));
        const std::wstring name = tr(st, kFamilies[i]);
        dc->DrawText(name.c_str(), static_cast<UINT32>(name.size()), m_fontSmall.Get(), D2D1::RectF(left + 32.0f, top, left + w - 3.0f, top + 31.0f),
                     m_brush.Get(), D2D1_DRAW_TEXT_OPTIONS_CLIP);
    }
    y += 78.0f;
}

void UiRenderer::renderHero(ID2D1DeviceContext* dc, OverlayAppState& st, const D2D1_RECT_F& r) {
    const float total = st.gameProgress.total;
    const float cx = r.left + 68.0f, cy = r.top + 69.0f, radius = 56.0f, width = 13.0f;
    m_brush->SetColor(rgba(0x24314A, 1.0f));
    dc->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), radius, radius), m_brush.Get(), width);
    if (total > 0.0f) {  // the arc as short strokes, each a little over the next
        constexpr float kStep = 3.0f, kOver = 0.7f, kRad = 3.14159265f / 180.0f;
        const float end = std::min(total, 100.0f) * 3.6f * m_grown;
        m_brush->SetColor(rgba(kMain, 1.0f));
        for (float a = 0.0f; a < end; a += kStep) {
            const float from = (a - (a > 0.0f ? kOver : 0.0f) - 90.0f) * kRad, to = (std::min(a + kStep, end) - 90.0f) * kRad;
            dc->DrawLine(D2D1::Point2F(cx + std::cos(from) * radius, cy + std::sin(from) * radius),
                         D2D1::Point2F(cx + std::cos(to) * radius, cy + std::sin(to) * radius), m_brush.Get(), width);
        }
    }
    drawWords(dc, figure(percentText(st, total > 0.0f ? total * m_grown : total, 1)), m_fontBig.Get(), D2D1::RectF(cx - 48.0f, cy - 24.0f, cx + 48.0f, cy + 10.0f), kInk);
    drawWords(dc, tr(st, "home.of_game"), m_fontSmallCenter.Get(), D2D1::RectF(cx - 44.0f, cy + 9.0f, cx + 44.0f, cy + 26.0f), kSoft);

    const float left = r.left + 148.0f, right = r.right - 6.0f;
    if (!st.gameProgress.known()) {
        drawWords(dc, tr(st, st.unsupportedGame ? "progress.unsupported" : "progress.unknown"), m_fontDesc.Get(), D2D1::RectF(left, r.top + 50.0f, right, r.bottom), kSoft);
        return;
    }
    static constexpr const char* kGroups[kProgressGroups] = {"progress.group.0", "progress.group.1", "progress.group.2"};
    for (int g = 0; g < kProgressGroups; ++g) {
        const float top = r.top + 10.0f + static_cast<float>(g) * 42.0f, share = groupShare(st.gameProgress, g);
        drawWords(dc, tr(st, kGroups[g]), m_fontBody.Get(), D2D1::RectF(left, top, right - 52.0f, top + 22.0f), kInk);
        drawWords(dc, figure(percentText(st, share, 0)), m_fontEnd.Get(), D2D1::RectF(right - 52.0f, top, right, top + 22.0f), kInk);
        drawBar(dc, D2D1::RectF(left, top + 25.0f, right, top + 32.0f), share / 100.0f, kInfo);
    }
}

void UiRenderer::renderWeek(ID2D1DeviceContext* dc, OverlayAppState& st, IconAtlasManager& icons, const D2D1_RECT_F& r) {
    const float split = r.left + (r.right - r.left) * 0.56f;
    const D2D1_RECT_F week = D2D1::RectF(r.left, r.top + 8.0f, split - 4.0f, r.bottom);
    drawCard(dc, week);
    drawWords(dc, tr(st, "home.week"), m_fontBody.Get(), D2D1::RectF(week.left + 12.0f, week.top + 5.0f, week.right - 8.0f, week.top + 25.0f), kInk);
    if (const int record = st.board.store.days.record(); record > 0) {
        wchar_t text[96];
        std::swprintf(text, 96, tr(st, "home.record"), record);
        drawWords(dc, text, m_fontEnd.Get(), D2D1::RectF(week.right - 110.0f, week.top + 5.0f, week.right - 10.0f, week.top + 25.0f), kSoft);
    } else {  // nothing counted yet: what it will show, rather than an empty chart
        drawCell(dc, st, icons, {11, 1}, week.left + 12.0f, week.top + 38.0f, 40.0f, 0.55f);
        drawWords(dc, tr(st, "home.week_empty"), m_fontNote.Get(), D2D1::RectF(week.left + 62.0f, week.top + 40.0f, week.right - 10.0f, week.bottom - 4.0f), kSoft);
    }
    const int today = localDay();
    const auto days = st.board.store.days.lastWeek(today);
    const int most = std::max(1, *std::max_element(days.begin(), days.end()));
    const float w = (week.right - week.left - 20.0f) / 7.0f;
    const std::wstring names = tr(st, "home.weekdays");  // "D|L|M..." from Sunday
    std::vector<std::wstring> letters(1);
    for (wchar_t c : names) {
        if (c == L'|') letters.emplace_back();
        else letters.back() += c;
    }
    letters.resize(7);
    for (int i = 0; i < 7 && st.board.store.days.record() > 0; ++i) {
        const float left = week.left + 10.0f + static_cast<float>(i) * w, base = week.bottom - 21.0f;
        const float h = days[static_cast<size_t>(i)] == 0 ? 2.0f : std::max(4.0f, 40.0f * m_grown * static_cast<float>(days[static_cast<size_t>(i)]) / static_cast<float>(most));
        m_brush->SetColor(rgba(i == 6 ? kMain : kInfo, 1.0f));
        dc->FillRectangle(D2D1::RectF(left + 3.0f, base - h, left + w - 3.0f, base), m_brush.Get());
        if (days[static_cast<size_t>(i)] > 0) {
            drawWords(dc, std::to_wstring(days[static_cast<size_t>(i)]), m_fontSmallCenter.Get(), D2D1::RectF(left - 2.0f, base - h - 16.0f, left + w + 2.0f, base - h), kInk);
        }
        drawWords(dc, letters[static_cast<size_t>(weekday(dayBefore(today, 6 - i)))], m_fontSmallCenter.Get(), D2D1::RectF(left - 2.0f, base + 2.0f, left + w + 2.0f, base + 18.0f), kSoft);
    }

    const D2D1_RECT_F last = D2D1::RectF(split + 4.0f, r.top + 8.0f, r.right, r.bottom);
    drawCard(dc, last, hoveredInList(st, last));
    listButton(st, BTN_HOME_BADGE, last);
    drawWords(dc, tr(st, "home.last_badge"), m_fontBody.Get(), D2D1::RectF(last.left + 12.0f, last.top + 5.0f, last.right - 8.0f, last.top + 25.0f), kInk);
    const std::string id = latestBadge(st.board.store);
    if (id.empty()) {
        drawWords(dc, tr(st, "home.no_badge"), m_fontNote.Get(), D2D1::RectF(last.left + 12.0f, last.top + 36.0f, last.right - 10.0f, last.bottom - 4.0f), kSoft);
        return;
    }
    MenuIcon icon{9, 6};
    for (const auto& b : badges()) if (id == b.id) icon = b.icon;
    drawCell(dc, st, icons, icon, last.left + 10.0f, last.top + 30.0f, 38.0f);
    drawWords(dc, tr(st, ("badge." + id).c_str()), m_fontNote.Get(), D2D1::RectF(last.left + 54.0f, last.top + 34.0f, last.right - 6.0f, last.top + 68.0f), kInk);
    wchar_t text[160];
    std::swprintf(text, 160, tr(st, "badge.total_short"), totalStars(st.board.store), kAllStars);
    drawWords(dc, text, m_fontSmall.Get(), D2D1::RectF(last.left + 12.0f, last.bottom - 30.0f, last.right - 8.0f, last.bottom - 10.0f), kSoft);
}

void UiRenderer::renderTile(ID2D1DeviceContext* dc, OverlayAppState& st, IconAtlasManager& icons, int tile, const D2D1_RECT_F& r) {
    const auto& tiles = menuTiles();
    const bool others = tile >= static_cast<int>(tiles.size());
    int total = 0, found = 0, shown = 0;
    const auto cats = st.tileCategories(tile);
    for (int c : cats) {
        const auto& category = st.data.mapgenie.categories[static_cast<size_t>(c)];
        total += category.totalCount;
        found += category.collectedCount;
        shown += category.enabled ? 1 : 0;
    }
    const bool on = shown > 0;
    const D2D1_RECT_F more = D2D1::RectF(r.right - 32.0f, r.top + 7.0f, r.right - 6.0f, r.bottom - 7.0f);
    const bool overMore = hoveredInList(st, more);
    drawCard(dc, r, hoveredInList(st, r) && !overMore);
    if (on) {
        m_brush->SetColor(rgba(kInfo, 1.0f));
        dc->DrawRoundedRectangle(round(inset(r, 0.8f, 0.8f), 8.0f), m_brush.Get(), 1.8f);
    }
    // the small button first: it takes the click over the tile below it
    const size_t before = st.buttons.size();
    drawPillButton(dc, st, BTN_TILE_OPEN_0 + tile, more, figure(L"›"), false, overMore, kInfo);
    clipLastButton(st, before);
    listButton(st, BTN_TILE_0 + tile, r);
    const float alpha = on ? 1.0f : 0.72f;
    drawCell(dc, st, icons, others ? MenuIcon{11, 5} : tiles[static_cast<size_t>(tile)].icon, r.left + 7.0f, r.top + (r.bottom - r.top - 36.0f) * 0.5f, 36.0f, on ? 1.0f : 0.6f);
    const float left = r.left + 49.0f, right = more.left - 6.0f;
    drawWords(dc, tr(st, others ? "tile.others" : tiles[static_cast<size_t>(tile)].textKey), m_fontBody.Get(), D2D1::RectF(left, r.top + 4.0f, right, r.top + 23.0f), kInk, alpha);
    drawBar(dc, D2D1::RectF(left, r.top + 26.0f, right, r.top + 31.0f), total > 0 ? static_cast<float>(found) / static_cast<float>(total) : 0.0f, found >= total && total > 0 ? kDone : kInfo);
    wchar_t text[96];
    if (shown > 0 && shown < static_cast<int>(cats.size())) {
        std::swprintf(text, 96, tr(st, "tile.some_shown"), shown, static_cast<int>(cats.size()));
    } else {
        const bool comma = !decimalComma(st);
        const std::wstring count = groupedNumber(found, comma) + L" / " + groupedNumber(total, comma);
        std::swprintf(text, 96, L"%ls", figure(count).c_str());
    }
    drawWords(dc, text, m_fontSmall.Get(), D2D1::RectF(left, r.top + 34.0f, right, r.bottom - 4.0f), kSoft, alpha);
}

void UiRenderer::renderBadge(ID2D1DeviceContext* dc, OverlayAppState& st, IconAtlasManager& icons, int idx, const D2D1_RECT_F& r) {
    drawCard(dc, r);
    const bool hidden = idx >= static_cast<int>(badges().size());
    const std::string id = hidden ? kHiddenBadge : badges()[static_cast<size_t>(idx)].id;
    const int won = starsWon(st.board.store, id), of = hidden ? 1 : 3;
    drawCell(dc, st, icons, hidden ? MenuIcon{9, 6} : badges()[static_cast<size_t>(idx)].icon, r.left + 9.0f, r.top + 8.0f, 40.0f, won > 0 ? 1.0f : 0.38f);
    drawWords(dc, tr(st, ("badge." + id).c_str()), m_fontBody.Get(), D2D1::RectF(r.left + 55.0f, r.top + 7.0f, r.right - 6.0f, r.top + 27.0f), kInk);
    drawStars(dc, won, of, r.left + 53.0f, r.top + 27.0f, 20.0f);
    if (won == of) {  // nothing left to win: framed
        m_brush->SetColor(rgba(kWarn, 0.9f));
        dc->DrawRoundedRectangle(round(inset(r, 0.8f, 0.8f), 8.0f), m_brush.Get(), 1.6f);
    }
    drawWords(dc, tr(st, ("badge." + id + ".about").c_str()), m_fontNote.Get(), D2D1::RectF(r.left + 10.0f, r.top + 53.0f, r.right - 8.0f, r.top + 87.0f), kSoft);
    if (hidden) return;
    const Badge& b = badges()[static_cast<size_t>(idx)];
    const BadgeInput in = st.badgeInputNow();
    const double v = badgeValue(b, in);
    const double step = b.steps[static_cast<size_t>(std::min(won, 2))];
    const bool done = won >= 3;
    drawBar(dc, D2D1::RectF(r.left + 10.0f, r.bottom - 32.0f, r.right - 10.0f, r.bottom - 26.0f), done ? 1.0f : v > 0.0 ? static_cast<float>(v / step) : 0.0f, done ? kDone : kInfo);
    const StatFormat f = statFormat(st);
    std::wstring text = figure(statText(b.kind, v, f));
    if (!done) text += L" / " + figure(statText(b.kind, step, f));
    drawWords(dc, text, m_fontSmall.Get(), D2D1::RectF(r.left + 10.0f, r.bottom - 23.0f, r.right - 8.0f, r.bottom - 5.0f), done ? kDone : kInk);
    if (!done && b.kind != StatKind::Percent && v >= step * 0.8 && v < step) {  // so near: what is left
        wchar_t left[96];
        std::swprintf(left, 96, tr(st, "badge.left"), statText(b.kind, leftTo(b.kind, v, step), f).c_str());
        drawWords(dc, left, m_fontEnd.Get(), D2D1::RectF((r.left + r.right) * 0.5f, r.bottom - 23.0f, r.right - 10.0f, r.bottom - 5.0f), kWarn);
    }
}

// One after the other as the page opens
void UiRenderer::drawStars(ID2D1DeviceContext* dc, int won, int of, float x, float y, float size) {
    for (int s = 0; s < of; ++s) {
        const bool on = s < won && m_grown >= 0.25f * static_cast<float>(s + 1);
        const float left = x + static_cast<float>(s) * (size - 1.0f);
        drawWords(dc, L"★", m_fontFigure.Get(), D2D1::RectF(left, y, left + size, y + size + 1.0f), on ? kWarn : 0x475A7B, on ? 1.0f : 0.55f);
    }
}

void UiRenderer::renderNearStar(ID2D1DeviceContext* dc, OverlayAppState& st, IconAtlasManager& icons, const NearStar& star, const D2D1_RECT_F& r) {
    const Badge& b = badges()[static_cast<size_t>(star.badge)];
    drawCard(dc, r, hoveredInList(st, r));
    drawCell(dc, st, icons, b.icon, r.left + 8.0f, r.top + 9.0f, 36.0f);
    const float left = r.left + 52.0f, right = r.right - 10.0f;
    drawWords(dc, tr(st, (std::string("badge.") + b.id).c_str()), m_fontBody.Get(), D2D1::RectF(left, r.top + 5.0f, right, r.top + 24.0f), kInk);
    wchar_t text[96];
    std::swprintf(text, 96, tr(st, "badge.left"), statText(b.kind, leftTo(b.kind, star.value, star.step), statFormat(st)).c_str());
    drawWords(dc, text, m_fontSmall.Get(), D2D1::RectF(left, r.top + 24.0f, right, r.top + 42.0f), kWarn);
    drawBar(dc, D2D1::RectF(r.left + 10.0f, r.bottom - 15.0f, right, r.bottom - 9.0f), static_cast<float>(star.value / star.step), kWarn);
}

// A goal of the game's checklist: what is done, what is left, and the way to the nearest one
void UiRenderer::renderLine(ID2D1DeviceContext* dc, OverlayAppState& st, IconAtlasManager& icons, const PlayerTelemetry& tel, int lineIdx, const D2D1_RECT_F& r) {
    const auto& line = progressLines()[static_cast<size_t>(lineIdx)];
    const float share = st.gameProgress.share[static_cast<size_t>(lineIdx)];
    const int count = progressCount(line, share);
    const bool done = share >= 99.999f, focused = st.progressFocus == lineIdx;
    const auto ours = st.progressMarkers(line);
    const bool onMap = ours.total > 0 && st.cfg.source != MapSource::Gamersky;
    const bool canGo = onMap && !done && ours.total > ours.collected;
    const D2D1_RECT_F go = D2D1::RectF(r.right - 30.0f, r.top + 9.0f, r.right - 6.0f, r.top + 35.0f);
    const bool overGo = canGo && hoveredInList(st, go);
    drawCard(dc, r, onMap && hoveredInList(st, r) && !overGo);
    if (focused) {
        m_brush->SetColor(rgba(kWarn, 0.95f));
        dc->DrawRoundedRectangle(round(inset(r, 0.8f, 0.8f), 8.0f), m_brush.Get(), 1.8f);
    }
    if (canGo) {  // pushed first: it takes the click over the card below it
        const bool going = st.routeOfLine(line, tel);
        const size_t before = st.buttons.size();
        drawPillButton(dc, st, BTN_LINE_GO_0 + lineIdx, go, figure(L"➜"), going, overGo, kMain);
        clipLastButton(st, before);
    }
    listButton(st, BTN_LINE_0 + lineIdx, r);
    drawCell(dc, st, icons, lineIcon(st, line), r.left + 6.0f, r.top + 6.0f, 34.0f, done ? 0.75f : 1.0f);
    const float left = r.left + 44.0f, right = canGo ? go.left - 1.0f : r.right - (done ? 26.0f : 8.0f);
    const std::wstring name = tr(st, line.textKey);  // a long one a little smaller, rather than cut
    drawWords(dc, name, name.size() > 22 ? m_fontSmall.Get() : m_fontBody.Get(), D2D1::RectF(left, r.top + 4.0f, right, r.top + 23.0f), done ? kDone : kInk);
    if (done) drawWords(dc, L"✓", m_fontFigure.Get(), D2D1::RectF(r.right - 29.0f, r.top + 7.0f, r.right - 7.0f, r.top + 31.0f), kDone);
    const bool comma = !decimalComma(st), dollars = line.unit == ProgressUnit::Dollars;
    std::wstring value = L"?";
    if (line.unit == ProgressUnit::Percent) value = percentText(st, share, 0);
    else if (count >= 0) value = groupedNumber(count, comma) + L" / " + groupedNumber(line.goal, comma) + (dollars ? L" $" : L"");
    drawWords(dc, figure(value), m_fontSmall.Get(), D2D1::RectF(left, r.top + 23.0f, right, r.top + 41.0f), done ? kDone : kSoft);
    // The game counts some that are not ticked on the map: that is for the player to settle
    if (line.comparable && onMap && count > ours.collected) {
        wchar_t text[96];
        std::swprintf(text, 96, tr(st, "progress.to_tick"), count - ours.collected);
        drawWords(dc, text, m_fontEnd.Get(), D2D1::RectF(left + 52.0f, r.top + 23.0f, right - 5.0f, r.top + 41.0f), kWarn);
    }
    drawBar(dc, D2D1::RectF(r.left + 10.0f, r.bottom - 15.0f, r.right - 10.0f, r.bottom - 8.0f), share / 100.0f, done ? kDone : kInfo);
}

void UiRenderer::renderDistrict(ID2D1DeviceContext* dc, OverlayAppState& st, int district, const D2D1_RECT_F& r) {
    if (district >= static_cast<int>(m_districtCounts.size())) return;
    const auto& count = m_districtCounts[static_cast<size_t>(district)];
    const bool done = count.left == 0, focused = st.data.districtFilter == district;
    drawCard(dc, r, !done && hoveredInList(st, r));
    if (focused) {
        m_brush->SetColor(rgba(kWarn, 0.95f));
        dc->DrawRoundedRectangle(round(inset(r, 0.8f, 0.8f), 8.0f), m_brush.Get(), 1.8f);
    }
    listButton(st, BTN_DISTRICT_0 + district, r);
    const float left = r.left + 12.0f, right = r.right - 10.0f;
    drawWords(dc, st.data.districts[static_cast<size_t>(district)].displayName(), m_fontBody.Get(), D2D1::RectF(left, r.top + 4.0f, right - 48.0f, r.top + 23.0f), done ? kDone : kInk);
    drawWords(dc, figure(percentText(st, static_cast<float>(count.percent()), 0)), m_fontEnd.Get(), D2D1::RectF(right - 50.0f, r.top + 4.0f, right, r.top + 23.0f), done ? kDone : kInk);
    wchar_t text[96] = L"✓";
    if (!done) std::swprintf(text, 96, tr(st, "progress.left_d"), count.left);
    drawWords(dc, text, m_fontSmall.Get(), D2D1::RectF(left, r.top + 23.0f, right, r.top + 41.0f), done ? kDone : kSoft);
    drawBar(dc, D2D1::RectF(left, r.bottom - 14.0f, right, r.bottom - 8.0f), static_cast<float>(count.percent()) / 100.0f, done ? kDone : kInfo);
}

void UiRenderer::renderRecord(ID2D1DeviceContext* dc, OverlayAppState& st, IconAtlasManager& icons, StatId id, const D2D1_RECT_F& r) {
    static constexpr MenuIcon kIcons[] = {{1, 6}, {8, 7}, {7, 1}, {0, 4}, {4, 5}, {6, 6}, {7, 2}};
    const auto& line = statLine(id);
    const auto before = st.board.recordsBefore.find(id);
    const bool fresh = before != st.board.recordsBefore.end();
    drawCard(dc, r);
    if (fresh) {
        m_brush->SetColor(rgba(kWarn, 0.95f));
        dc->DrawRoundedRectangle(round(inset(r, 0.8f, 0.8f), 8.0f), m_brush.Get(), 1.6f);
    }
    drawCell(dc, st, icons, kIcons[std::min<size_t>(static_cast<size_t>(id), std::size(kIcons) - 1)], r.left + 8.0f, r.top + 10.0f, 38.0f);
    const StatFormat f = statFormat(st);
    drawWords(dc, figure(statText(line.kind, st.board.stats.get(id), f)), m_fontHead.Get(), D2D1::RectF(r.left + 54.0f, r.top + 6.0f, r.right - (fresh ? 70.0f : 6.0f), r.top + 28.0f), kInk);
    if (fresh) drawWords(dc, tr(st, "record.tag"), m_fontEnd.Get(), D2D1::RectF(r.right - 74.0f, r.top + 6.0f, r.right - 9.0f, r.top + 28.0f), kWarn);
    drawWords(dc, tr(st, line.textKey), m_fontNote.Get(), D2D1::RectF(r.left + 54.0f, r.top + 28.0f, r.right - 6.0f, r.bottom - 2.0f), kSoft);
}

// The controller menu's head: where the route goes, or the nearest one left, and what it asks to do
void UiRenderer::drawPadTarget(ID2D1DeviceContext* dc, OverlayAppState& st, IconAtlasManager& icons, const PlayerTelemetry& tel, bool routing, const D2D1_RECT_F& r) {
    const Category* chosen = st.padCategory();
    MarkerRef ref = routing ? st.routeMarker : MarkerRef{};
    double distance = -1.0;
    if (routing) {
        if (tel.valid) distance = std::hypot(st.routeWx - tel.wx, st.routeWy - tel.wy);
    } else if (tel.valid) {
        ref = st.data.nearestUncollectedRef(st.cfg.source, tel.wx - st.cfg.offsetWx, tel.wy - st.cfg.offsetWy,
                                            chosen ? st.padCatSource : st.cfg.source, chosen ? st.padCat : -1);
    }
    drawCard(dc, r);
    const Marker* m = st.data.getMarker(ref);
    const Category* cat = m ? st.data.getCategory(ref) : nullptr;
    if (!m) {
        drawWords(dc, tr(st, tel.valid ? "input.route_none" : "progress.unknown"), m_fontDesc.Get(), D2D1::RectF(r.left + 12.0f, r.top + 22.0f, r.right - 12.0f, r.bottom), kSoft);
        return;
    }
    if (distance < 0.0 && tel.valid) {
        double wx = 0.0, wy = 0.0;
        st.markerWorldPos(*m, wx, wy);
        distance = std::hypot(wx - tel.wx, wy - tel.wy);
    }
    if (routing) {
        m_brush->SetColor(rgba(kMain, 0.95f));
        dc->DrawRoundedRectangle(round(inset(r, 0.8f, 0.8f), 8.0f), m_brush.Get(), 1.6f);
    }
    renderMarkerIcon(dc, icons, ref.source, cat, r.left + 31.0f, r.top + 35.0f, 18.0f, false, false);
    const float left = r.left + 60.0f, right = r.right - 84.0f;
    wchar_t head[160];
    if (routing && st.tourActive()) std::swprintf(head, 160, tr(st, "pad.card_stop"), static_cast<int>(st.tourIndex + 1), static_cast<int>(st.tourStops.size()));
    else std::swprintf(head, 160, L"%ls", tr(st, routing ? "pad.card_route" : "pad.card_near"));
    drawWords(dc, head, m_fontSmall.Get(), D2D1::RectF(left, r.top + 5.0f, right, r.top + 22.0f), routing ? kMain : kSoft);
    drawWords(dc, m->displayTitle(), m_fontBody.Get(), D2D1::RectF(left, r.top + 21.0f, r.right - 84.0f, r.top + 41.0f), kInk);
    const char* todo = cat ? todoKey(cat->id) : nullptr;
    const bool named = cat && cat->displayName() != m->displayTitle();  // else the same words twice
    drawWords(dc, todo ? std::wstring(tr(st, todo)) : named ? cat->displayName() : std::wstring(), m_fontSmall.Get(), D2D1::RectF(left, r.top + 41.0f, r.right - 10.0f, r.top + 60.0f), todo ? kWarn : kSoft);
    if (distance >= 0.0) {
        StatFormat f = statFormat(st);
        f.miles = false;  // as on the cards
        drawWords(dc, figure(statText(StatKind::Metres, distance, f)), m_fontFigure.Get(), D2D1::RectF(r.right - 86.0f, r.top + 12.0f, r.right - 6.0f, r.top + 40.0f), kInk);
    }
}

// The controller menu while playing (pad_menu.h). Its lines and what the buttons do are there; this only draws them.
void UiRenderer::renderPadMenu(ID2D1DeviceContext* dc, OverlayAppState& st, IconAtlasManager& icons, const PlayerTelemetry& tel) {
    constexpr float kW = 400.0f, kLineH = 30.0f, kGap = 3.0f, kPad = 14.0f, kHead = 34.0f, kCard = 72.0f, kCount = 24.0f, kFigures = 32.0f, kStar = 38.0f, kSectionH = 24.0f, kFoot = 40.0f;
    m_grown = 1.0f;
    const bool routing = st.routeOn(tel);
    const Category* cat = st.padCategory();
    const uint32_t hidden = st.padHiddenRows(routing);
    int shown = 0;
    for (int i = 0; i < kPadRows; ++i) shown += (hidden & (1u << i)) ? 0 : 1;
    const auto stars = st.board.stats.any() ? nearestStars(st.board.store, st.badgeInputNow(), 1) : std::vector<NearStar>{};
    bool withFigures = st.board.stats.any(), withStar = !stars.empty();
    const auto height = [&] {
        return kPad * 2.0f + kHead + kCard + kCount + (withFigures ? kFigures : 0.0f) + (withStar ? kStar : 0.0f) + kSectionH +
               static_cast<float>(shown) * (kLineH + kGap) + kFoot;
    };
    if (height() > st.viewH - 16.0f) withStar = false;  // a low screen, or a large interface: the lines first
    if (height() > st.viewH - 16.0f) withFigures = false;
    const float h = height();
    const float top = std::max(8.0f, std::min(std::max(16.0f, st.viewH * 0.5f - h * 0.5f), st.viewH - h - 8.0f));
    const D2D1_RECT_F r = D2D1::RectF(28.0f, top, 28.0f + kW, top + h);
    drawPanel(dc, r, 12.0f, 0.95f, kMain);
    const float x0 = r.left + kPad, x1 = r.right - kPad;
    float y = r.top + kPad - 4.0f;

    // The mod, and where the game stands: its own figure, and the stars
    drawWords(dc, tr(st, "pad.title"), m_fontTitle.Get(), D2D1::RectF(x0, y, x1 - 150.0f, y + 26.0f), m_look == UiLook::Neon ? kInfo : m_look == UiLook::Ember ? 0xFFFFFF : kMain);
    std::wstring state;
    if (st.gameProgress.known()) state = figure(percentText(st, st.gameProgress.total, 1));
    if (const int won = totalStars(st.board.store); won > 0) state += (state.empty() ? L"" : L"   ") + std::to_wstring(won) + L" ★";
    drawWords(dc, state, m_fontEnd.Get(), D2D1::RectF(x1 - 150.0f, y, x1, y + 26.0f), kInk);
    y += kHead;

    drawPadTarget(dc, st, icons, tel, routing, D2D1::RectF(x0, y, x1, y + kCard - 6.0f));
    y += kCard;

    // What is left, of the category chosen or of all those shown, and close by
    int found = 0, total = 0;
    if (cat) {
        st.data.categoryCounts(st.padCatSource, st.padCat, found, total);
    } else {
        std::vector<MapDataStore::TrackerEntry> entries;
        st.data.trackerEntries(st.cfg.source, entries, found, total);
    }
    wchar_t text[256];
    drawWords(dc, figure(std::to_wstring(found) + L" / " + std::to_wstring(total)), m_fontEnd.Get(), D2D1::RectF(x1 - 110.0f, y - 2.0f, x1, y + 14.0f), kInk);
    if (tel.valid) {
        st.data.nearestUncollected(st.cfg.source, tel.wx - st.cfg.offsetWx, tel.wy - st.cfg.offsetWy, kPadNearbyM, 999, m_padNearby);
        int n = 0;
        for (const auto& it : m_padNearby) n += !cat || it.category == cat;
        std::swprintf(text, 256, tr(st, "pad.nearby"), n, kPadNearbyM);
        drawWords(dc, text, m_fontSmall.Get(), D2D1::RectF(x0 + 2.0f, y - 2.0f, x1 - 110.0f, y + 14.0f), kSoft);
    }
    drawBar(dc, D2D1::RectF(x0, y + 17.0f, x1, y + 22.0f), total > 0 ? static_cast<float>(found) / static_cast<float>(total) : 0.0f, kDone);
    y += kCount + 2.0f;

    if (withFigures) {  // this session, without words
        const StatFormat f = statFormat(st);
        const auto gained = [&](StatId id) { return figure(statText(statLine(id).kind, st.board.session.gained(id), f)); };
        const std::pair<MenuIcon, std::wstring> cells[] = {{{11, 1}, std::to_wstring(st.board.sessionObjects)}, {{7, 1}, gained(StatId::Driven)},
                                                           {{2, 2}, gained(StatId::Earned)}, {{9, 6}, gained(StatId::StarsLost)}};
        const float w = (x1 - x0) / 4.0f;
        for (int i = 0; i < 4; ++i) {
            const float left = x0 + static_cast<float>(i) * w;
            drawCell(dc, st, icons, cells[i].first, left, y + 2.0f, 22.0f);
            drawWords(dc, cells[i].second, m_fontBody.Get(), D2D1::RectF(left + 26.0f, y, left + w - 2.0f, y + 26.0f), kInk);
        }
        y += kFigures - 2.0f;
    }
    if (withStar) {
        const Badge& b = badges()[static_cast<size_t>(stars[0].badge)];
        drawCell(dc, st, icons, b.icon, x0, y + 1.0f, 26.0f);
        drawWords(dc, tr(st, (std::string("badge.") + b.id).c_str()), m_fontBody.Get(), D2D1::RectF(x0 + 32.0f, y, x1 - 130.0f, y + 19.0f), kInk);
        std::swprintf(text, 256, tr(st, "badge.left"), statText(b.kind, leftTo(b.kind, stars[0].value, stars[0].step), statFormat(st)).c_str());
        drawWords(dc, text, m_fontEnd.Get(), D2D1::RectF(x1 - 130.0f, y, x1, y + 19.0f), kWarn);
        drawBar(dc, D2D1::RectF(x0 + 32.0f, y + 21.0f, x1, y + 26.0f), static_cast<float>(stars[0].value / stars[0].step), kWarn);
        y += kStar - 2.0f;
    }

    // The texts of the actions start with a sign: the picture takes its place
    const auto words = [](const std::wstring& t) { return t.size() > 2 && t[1] == L' ' ? t.substr(2) : t; };
    for (int i = 0; i < kPadRows; ++i) {
        if (hidden & (1u << i)) continue;
        const auto which = static_cast<PadRow>(i);
        if (which == PadRow::MapIcons) {  // the display section: what the mod shows
            drawWords(dc, tr(st, "pad.display"), m_fontSmall.Get(), D2D1::RectF(x0 + 2.0f, y + 5.0f, x1, y + kSectionH - 2.0f), kSoft);
            y += kSectionH;
        }
        std::wstring label, value;
        bool choice = true;  // left and right change it
        MenuIcon icon{-3, 0};
        uint32_t accent = kInfo;
        switch (which) {
            case PadRow::Route:
                label = words(tr(st, routing ? "ui.route_clear" : "pad.route"));
                icon = {-1, 0};
                accent = kMain;
                choice = false;
                break;
            case PadRow::Tour: label = words(tr(st, "pad.tour")); icon = {3, 3}; accent = kMain; choice = false; break;
            case PadRow::Teleport: label = words(tr(st, routing ? "pad.teleport_target" : "pad.teleport")); icon = {10, 5}; accent = kMain; choice = false; break;
            case PadRow::District:
                label = tr(st, "pad.district");
                value = tr(st, "pad.all_districts");
                if (const int d = st.data.districtFilter; d >= 0) {
                    value = st.data.districts[static_cast<size_t>(d)].displayName() + L"  " + figure(percentText(st, static_cast<float>(st.districtCounts()[static_cast<size_t>(d)].percent()), 0));
                }
                icon = {3, 4};
                accent = kWarn;
                break;
            case PadRow::Category: label = tr(st, "ui.filters"); value = cat ? cat->displayName() : std::wstring(tr(st, "pad.all_filters")); icon = {6, 1}; break;
            case PadRow::TourLength: std::swprintf(text, 256, tr(st, "pad.tour_length"), std::clamp(st.cfg.tourLength, 5, 20)); label = text; icon = {5, 1}; break;
            case PadRow::SearchCircle:
                label = tr(st, "ui.search_circle");
                if (st.cfg.searchCircleM > 0) {
                    StatFormat f = statFormat(st);
                    f.miles = false;
                    value = figure(statText(StatKind::Metres, st.cfg.searchCircleM, f));
                } else {
                    value = tr(st, "ui.search_circle.exact");
                }
                icon = {0, 7};
                break;
            case PadRow::Reveal: label = words(tr(st, "pad.reveal")); icon = {3, 1}; accent = kWarn; choice = false; break;
            case PadRow::Collect: label = words(tr(st, "pad.collect")); icon = {11, 1}; accent = kDone; choice = false; break;
            case PadRow::MapIcons: label = tr(st, "pad.map_icons"); value = tr(st, st.cfg.overlayEnabled ? "pad.icons_shown" : "pad.icons_hidden"); icon = {-1, 0}; break;
            case PadRow::Minimap: {
                static constexpr const char* kModes[] = {"ui.minimap_mode.game", "ui.minimap_mode.mod", "ui.minimap_mode.off"};
                const int mode = std::clamp(static_cast<int>(st.cfg.minimapMode), 0, 2);
                label = tr(st, "ui.minimap_mode");
                value = tr(st, mode == 0 && st.viseFound ? "ui.minimap_mode.game_vise" : kModes[mode]);
                icon = {8, 4};
                break;
            }
            case PadRow::Collected: label = tr(st, "pad.collected"); value = tr(st, st.cfg.hideCollected ? "pad.found_hidden" : "pad.found_shown"); icon = {10, 0}; break;
            case PadRow::Close: label = words(tr(st, "pad.close")); accent = 0xFF5E7E; choice = false; break;
        }
        const D2D1_RECT_F row = D2D1::RectF(x0, y, x1, y + kLineH);
        const bool chosen = i == st.padMenuRow;
        if (chosen) drawPillButton(dc, st, BTN_NONE, row, L"", true, true, accent);
        else drawCard(dc, row);
        const float ix = row.left + 7.0f, iy = row.top + 3.5f;
        if (which == PadRow::Category && cat) renderMarkerIcon(dc, icons, st.padCatSource, cat, ix + 11.5f, iy + 11.5f, 11.0f, false, false);
        else if (icon.col == -1) drawMapIcon(dc, ix, iy, 23.0f);
        else if (icon.col >= 0) drawCell(dc, st, icons, icon, ix, iy, 23.0f);
        else drawWords(dc, L"✕", m_fontBodyCenter.Get(), D2D1::RectF(ix, row.top, ix + 23.0f, row.bottom), accent);
        if (chosen && choice) value = (m_rtl ? L"▶  " : L"◀  ") + value + (value.empty() ? L"" : L"  ") + (m_rtl ? L"◀" : L"▶");
        m_brush->SetColor(chosen ? raw(buttonInk(m_look, true)) : rgba(kInk, 1.0f));
        const float split = value.empty() ? row.right - 8.0f : row.left + 38.0f + (row.right - row.left) * 0.42f;
        dc->DrawText(label.c_str(), static_cast<UINT32>(label.size()), m_fontBody.Get(), D2D1::RectF(row.left + 38.0f, row.top, split, row.bottom), m_brush.Get(), D2D1_DRAW_TEXT_OPTIONS_CLIP);
        if (!value.empty()) {
            if (!chosen) m_brush->SetColor(rgba(kSoft, 1.0f));
            dc->DrawText(value.c_str(), static_cast<UINT32>(value.size()), m_fontEnd.Get(), D2D1::RectF(split + 4.0f, row.top, row.right - 10.0f, row.bottom), m_brush.Get(), D2D1_DRAW_TEXT_OPTIONS_CLIP);
        }
        y += kLineH + kGap;
    }
    drawWords(dc, tr(st, "pad.hint"), m_fontSmallCenter.Get(), D2D1::RectF(r.left + 6.0f, y + 1.0f, r.right - 6.0f, y + 20.0f), kSoft);
    std::swprintf(text, 256, tr(st, "pad.keyboard"), st.actionLabel(KeyAction::Menu).c_str());  // the whole mod: its menu, at the keyboard
    drawWords(dc, text, m_fontSmallCenter.Get(), D2D1::RectF(r.left + 6.0f, y + 19.0f, r.right - 6.0f, y + 38.0f), kSoft);
}

void UiRenderer::renderMenuRow(ID2D1DeviceContext* dc, OverlayAppState& st, IconAtlasManager& icons, const PlayerTelemetry& tel, const MenuListRow& row, const D2D1_RECT_F& r) {
    using K = MenuListRow::Kind;
    const float middle = (r.left + r.right) * 0.5f;
    const auto pair = [&](int which) {
        return which == 0 ? D2D1::RectF(r.left, r.top + 1.0f, middle - 3.0f, r.bottom - 2.0f) : D2D1::RectF(middle + 3.0f, r.top + 1.0f, r.right, r.bottom - 2.0f);
    };
    switch (row.kind) {
        case K::Title:
            if (row.progressIdx >= 0 && row.progressIdx < kStatGroups) {  // a group of figures, with its picture
                static constexpr MenuIcon kIcons[kStatGroups] = {{9, 6}, {9, 3}, {7, 7}, {2, 2}, {2, 5}, {10, 4}, {11, 7}};
                drawCell(dc, st, icons, kIcons[row.progressIdx], r.left, r.bottom - 25.0f, 23.0f);
                drawWords(dc, tr(st, row.textKey), m_fontHead.Get(), D2D1::RectF(r.left + 30.0f, r.bottom - 26.0f, r.right, r.bottom), kInk);
                break;
            }
            drawWords(dc, tr(st, row.textKey), m_fontHead.Get(), D2D1::RectF(r.left + 2.0f, r.top + 4.0f, row.progressIdx == 100 ? r.left + 150.0f : r.right, r.bottom), kInk);
            if (row.progressIdx == 100) {  // the session: the places done, and how long it has lasted
                wchar_t places[96] = L"";
                if (st.board.sessionPlaces > 0) std::swprintf(places, 96, tr(st, "home.places"), st.board.sessionPlaces);
                std::wstring text = places;
                if (st.board.session.gained(StatId::PlayTime) >= 60000.0) {
                    if (!text.empty()) text += L"  ·  ";
                    text += figure(statText(StatKind::Milliseconds, st.board.session.gained(StatId::PlayTime), statFormat(st)));
                }
                drawWords(dc, text, m_fontEnd.Get(), D2D1::RectF(r.left + 150.0f, r.top + 4.0f, r.right - 4.0f, r.bottom), kSoft);
            }
            break;
        case K::ProgressGroup: {
            static constexpr const char* kGroups[kProgressGroups] = {"progress.group.0", "progress.group.1", "progress.group.2"};
            static constexpr MenuIcon kIcons[kProgressGroups] = {{1, 1}, {2, 5}, {3, 1}};
            int done = 0, all = 0;
            for (size_t i = 0; i < kProgressLines; ++i) {
                if (progressLines()[i].group != row.progressIdx) continue;
                ++all;
                done += st.gameProgress.share[i] >= 99.999f ? 1 : 0;
            }
            drawCell(dc, st, icons, kIcons[row.progressIdx], r.left, r.bottom - 27.0f, 24.0f);
            drawWords(dc, tr(st, kGroups[row.progressIdx]), m_fontHead.Get(), D2D1::RectF(r.left + 31.0f, r.bottom - 28.0f, r.right - 190.0f, r.bottom), kInk);
            wchar_t text[96];
            std::swprintf(text, 96, tr(st, "progress.done_of"), done, all);
            drawWords(dc, figure(percentText(st, groupShare(st.gameProgress, row.progressIdx), 0)) + L"  ·  " + text, m_fontEnd.Get(),
                      D2D1::RectF(r.right - 190.0f, r.bottom - 28.0f, r.right - 4.0f, r.bottom), kSoft);
            break;
        }
        case K::ProgressItem:
            renderLine(dc, st, icons, tel, row.progressIdx, pair(0));
            if (row.catIdx >= 0) renderLine(dc, st, icons, tel, row.catIdx, pair(1));
            break;
        case K::District:
            renderDistrict(dc, st, row.progressIdx, pair(0));
            if (row.catIdx >= 0) renderDistrict(dc, st, row.catIdx, pair(1));
            break;
        case K::HomeHero:
            renderHero(dc, st, r);
            break;
        case K::HomeStars:
            for (size_t i = 0; i < st.homeStars.size() && i < 2; ++i) {
                const D2D1_RECT_F c = pair(static_cast<int>(i));
                renderNearStar(dc, st, icons, st.homeStars[i], c);
                listButton(st, BTN_HOME_STAR_0 + static_cast<int>(i), c);
            }
            break;
        case K::HomeAchievements:
            for (size_t i = 0; i < st.homeAchievements.size() && i < 2; ++i) {
                const D2D1_RECT_F c = pair(static_cast<int>(i));
                renderNearAchievement(dc, st, icons, st.homeAchievements[i], c);
                listButton(st, BTN_HOME_ACHIEVEMENT_0 + static_cast<int>(i), c);
            }
            break;
        case K::AchievementHead:
            drawWords(dc, tr(st, row.textKey), m_fontHead.Get(), D2D1::RectF(r.left + 2.0f, r.top + 5.0f, r.right - 60.0f, r.bottom), kInk);
            drawWords(dc, std::to_wstring(row.progressIdx), m_fontEnd.Get(), D2D1::RectF(r.right - 60.0f, r.top + 5.0f, r.right - 10.0f, r.bottom), kSoft);
            break;
        case K::Achievement:
            renderAchievement(dc, st, icons, tel, row.progressIdx, r);
            break;
        case K::AchievementNone:
            drawWords(dc, tr(st, st.achievementsRefused ? "ach.unavailable" : "ach.waiting"), m_fontDesc.Get(), D2D1::RectF(r.left + 10.0f, r.top + 14.0f, r.right - 10.0f, r.bottom), kSoft);
            break;
        case K::StatsTop: {
            const StatFormat f = statFormat(st);
            const auto value = [&](StatId id) { return st.statsSession ? st.board.session.gained(id) : st.board.stats.get(id); };
            double travelled = st.board.stats.travelled();
            if (st.statsSession) {
                travelled = 0.0;
                for (StatId id : {StatId::Driven, StatId::Walked, StatId::Run, StatId::Swum, StatId::Sailed, StatId::Flown, StatId::Parachuted}) travelled += std::max(0.0, value(id));
            }
            drawFigures(dc, st, icons, {{
                {{7, 7}, figure(statText(StatKind::Milliseconds, value(StatId::PlayTime), f)), "stats.played"},
                {{2, 5}, figure(statText(StatKind::Metres, travelled, f)), "stats.travelled"},
                {{2, 2}, figure(statText(StatKind::Dollars, value(StatId::Earned), f)), "home.earned"},
                {{9, 3}, figure(statText(StatKind::Count, value(StatId::Shots), f)), "stats.fired"},
            }}, r);
            break;
        }
        case K::StatsNone:
            drawWords(dc, tr(st, "stats.nothing"), m_fontDesc.Get(), D2D1::RectF(r.left + 10.0f, r.top + 14.0f, r.right - 10.0f, r.bottom), kSoft);
            break;
        case K::Record:
            renderRecord(dc, st, icons, static_cast<StatId>(row.progressIdx), pair(0));
            if (row.catIdx >= 0) renderRecord(dc, st, icons, static_cast<StatId>(row.catIdx), pair(1));
            break;
        case K::HomeWeek:
            renderWeek(dc, st, icons, r);
            break;
        case K::HomeSession: {
            const StatFormat f = statFormat(st);
            const auto gained = [&](StatId id) { return figure(statText(statLine(id).kind, st.board.session.gained(id), f)); };
            drawFigures(dc, st, icons, {{
                {{11, 1}, std::to_wstring(st.board.sessionObjects), "home.objects"},
                {{7, 1}, gained(StatId::Driven), "home.driven"},
                {{2, 2}, gained(StatId::Earned), "home.earned"},
                {{9, 6}, gained(StatId::StarsLost), "home.stars_lost"},
            }}, r);
            listButton(st, BTN_STATS_SESSION, r);  // all the rest of the session
            break;
        }
        case K::HomeGoal: {
            if (row.progressIdx >= static_cast<int>(st.homeGoals.size())) break;
            const int lineIdx = st.homeGoals[static_cast<size_t>(row.progressIdx)];
            const auto& line = progressLines()[static_cast<size_t>(lineIdx)];
            const float share = st.gameProgress.share[static_cast<size_t>(lineIdx)];
            const D2D1_RECT_F c = D2D1::RectF(r.left, r.top, r.right, r.bottom - 3.0f);
            drawCard(dc, c);
            drawCell(dc, st, icons, lineIcon(st, line), c.left + 8.0f, c.top + 9.0f, 36.0f);
            const float left = c.left + 52.0f, right = c.right - 92.0f;
            const int count = progressCount(line, share);
            wchar_t text[96] = L"";
            if (line.unit == ProgressUnit::Count && count >= 0) std::swprintf(text, 96, tr(st, "progress.left_d"), std::max(1, line.goal - count));
            drawWords(dc, tr(st, line.textKey), m_fontBody.Get(), D2D1::RectF(left, c.top + 6.0f, right - 62.0f, c.top + 29.0f), kInk);
            drawWords(dc, text[0] ? std::wstring(text) : figure(percentText(st, share, 0)), m_fontEnd.Get(), D2D1::RectF(right - 62.0f, c.top + 6.0f, right, c.top + 29.0f), kSoft);
            drawBar(dc, D2D1::RectF(left, c.top + 34.0f, right, c.top + 41.0f), share / 100.0f, kInfo);
            const bool going = st.routeOfLine(line, tel);
            const D2D1_RECT_F go = D2D1::RectF(c.right - 84.0f, c.top + 11.0f, c.right - 8.0f, c.bottom - 11.0f);
            const size_t before = st.buttons.size();
            drawPillButton(dc, st, BTN_HOME_GOAL_0 + row.progressIdx, go, tr(st, going ? "home.going" : "home.go"), going, hoveredInList(st, go), kMain);
            clipLastButton(st, before);
            break;
        }
        case K::Tile:
            renderTile(dc, st, icons, row.progressIdx, pair(0));
            if (row.catIdx >= 0) renderTile(dc, st, icons, row.catIdx, pair(1));
            break;
        case K::TileHead: {
            const D2D1_RECT_F back = D2D1::RectF(r.left, r.top + 3.0f, r.left + 84.0f, r.bottom - 4.0f);
            const D2D1_RECT_F only = D2D1::RectF(r.right - 104.0f, r.top + 3.0f, r.right, r.bottom - 4.0f);
            size_t before = st.buttons.size();
            drawPillButton(dc, st, BTN_TILE_BACK, back, figure(L"‹ ") + tr(st, "setup.back"), false, hoveredInList(st, back), kInfo);
            clipLastButton(st, before);
            before = st.buttons.size();
            drawPillButton(dc, st, BTN_TILE_ONLY, only, tr(st, "tile.only"), false, hoveredInList(st, only), kInfo);
            clipLastButton(st, before);
            const auto& tiles = menuTiles();
            drawWords(dc, tr(st, row.progressIdx < static_cast<int>(tiles.size()) ? tiles[static_cast<size_t>(row.progressIdx)].textKey : "tile.others"),
                      m_fontHead.Get(), D2D1::RectF(back.right + 10.0f, r.top, only.left - 6.0f, r.bottom), kInk);
            break;
        }
        case K::StatItem: {
            const auto& line = statLine(static_cast<StatId>(row.progressIdx));
            const double value = st.statShown(line.id), scale = st.statScale(line.id);
            const float bottom = scale > 0.0 ? r.bottom - 10.0f : r.bottom;
            drawWords(dc, tr(st, line.textKey), m_fontBody.Get(), D2D1::RectF(r.left + 10.0f, r.top, r.right - 130.0f, bottom), kInk);
            drawWords(dc, (st.statsSession ? L"+ " : L"") + figure(statText(line.kind, value, statFormat(st))), m_fontEnd.Get(), D2D1::RectF(r.right - 140.0f, r.top, r.right - 8.0f, bottom), kInk);
            if (scale > 0.0) {
                drawBar(dc, D2D1::RectF(r.left + 10.0f, r.bottom - 9.0f, r.right - 8.0f, r.bottom - 4.0f), static_cast<float>(value / scale), line.kind == StatKind::Dollars ? kDone : kInfo);
            } else {
                m_brush->SetColor(rgba(0x24314A, 0.7f));
                dc->DrawLine(D2D1::Point2F(r.left + 10.0f, r.bottom), D2D1::Point2F(r.right - 8.0f, r.bottom), m_brush.Get(), 1.0f);
            }
            break;
        }
        case K::Badge:
            renderBadge(dc, st, icons, row.progressIdx, pair(0));
            if (row.catIdx >= 0) renderBadge(dc, st, icons, row.catIdx, pair(1));
            break;
        default: break;
    }
}

}  // namespace lmap
