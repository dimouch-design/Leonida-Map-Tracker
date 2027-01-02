#pragma once
#include <array>
#include <d2d1_1.h>
#include <dwrite.h>
#include <wrl/client.h>
#include "app_state.h"
#include "photo_view.h"
#include "pin_sprites.h"
#include "tile_manager.h"
#include "ui_theme.h"

namespace lmap {

class UiRenderer {
public:
    bool init(ID2D1Factory1* d2dFactory, ID2D1DeviceContext* dc);
    void shutdown();
    void updateLiveHits(OverlayAppState& st, float w, float h, bool force);
    static std::wstring nativeMapBannerText(const OverlayAppState& st);

    void render(ID2D1DeviceContext* dc, OverlayAppState& st, IconAtlasManager& icons,
                const PlayerTelemetry& tel, float viewW, float viewH);

    // Figures and bars that grow as a page opens. Off at first: the tests look at pages that are still.
    void setMotion(bool on) { m_motion = on; }

    // The last picture still has stand-ins for some pins: it must be drawn again even if nothing moves
    bool pictureUnfinished() const { return m_pinSprites.waiting() || m_photoMissing; }
    // Alpha of the black the picture starts from (0: see-through)
    void setBackdrop(float alpha) { m_backdrop = alpha; }

private:
    bool hitViewMatches(const NativeMapSnapshot& cam, float w, float h) const;
    void renderDistrictNames(ID2D1DeviceContext* dc, OverlayAppState& st);
    void renderNativeMapPins(ID2D1DeviceContext* dc, OverlayAppState& st, IconAtlasManager& icons,
                             const PlayerTelemetry& tel);
    void renderNativeMapBanner(ID2D1DeviceContext* dc, OverlayAppState& st);
    float renderUserPresets(ID2D1DeviceContext* dc, OverlayAppState& st, float x0, float x1, float y);
    // The pages of the menu (menu_pages.cpp)
    void renderMenuTabs(ID2D1DeviceContext* dc, OverlayAppState& st, IconAtlasManager& icons, float x0, float x1, float& y);
    void renderBadgesHead(ID2D1DeviceContext* dc, OverlayAppState& st, IconAtlasManager& icons, float x0, float x1, float& y);
    void renderMenuRow(ID2D1DeviceContext* dc, OverlayAppState& st, IconAtlasManager& icons, const PlayerTelemetry& tel,
                       const MenuListRow& row, const D2D1_RECT_F& r);
    void renderStatsHead(ID2D1DeviceContext* dc, OverlayAppState& st, float x0, float x1, float& y);
    void drawChartIcon(ID2D1DeviceContext* dc, float x, float y, float size);
    struct Figure { MenuIcon icon; std::wstring value; const char* key; };
    void drawFigures(ID2D1DeviceContext* dc, OverlayAppState& st, IconAtlasManager& icons, const std::array<Figure, 4>& cells, const D2D1_RECT_F& r);
    void renderHero(ID2D1DeviceContext* dc, OverlayAppState& st, const D2D1_RECT_F& r);
    void renderWeek(ID2D1DeviceContext* dc, OverlayAppState& st, IconAtlasManager& icons, const D2D1_RECT_F& r);
    void renderTile(ID2D1DeviceContext* dc, OverlayAppState& st, IconAtlasManager& icons, int tile, const D2D1_RECT_F& r);
    void renderAwardsTabs(ID2D1DeviceContext* dc, OverlayAppState& st, float x0, float x1, float& y);
    void renderAchievementsHead(ID2D1DeviceContext* dc, OverlayAppState& st, float x0, float x1, float& y);
    void renderAchievement(ID2D1DeviceContext* dc, OverlayAppState& st, IconAtlasManager& icons, const PlayerTelemetry& tel, int id, const D2D1_RECT_F& r);
    void renderNearAchievement(ID2D1DeviceContext* dc, OverlayAppState& st, IconAtlasManager& icons, int id, const D2D1_RECT_F& r);
    void renderBadge(ID2D1DeviceContext* dc, OverlayAppState& st, IconAtlasManager& icons, int idx, const D2D1_RECT_F& r);
    void drawCell(ID2D1DeviceContext* dc, OverlayAppState& st, IconAtlasManager& icons, MenuIcon icon, float x, float y, float size,
                  float alpha = 1.0f);
    void drawMapIcon(ID2D1DeviceContext* dc, float x, float y, float size);
    void drawWords(ID2D1DeviceContext* dc, const std::wstring& text, IDWriteTextFormat* font, const D2D1_RECT_F& r, uint32_t rgb,
                   float alpha = 1.0f);
    std::vector<OverlayAppState::DistrictCount> m_districtCounts;  // for this picture
    void renderLine(ID2D1DeviceContext* dc, OverlayAppState& st, IconAtlasManager& icons, const PlayerTelemetry& tel, int lineIdx, const D2D1_RECT_F& r);
    void renderDistrict(ID2D1DeviceContext* dc, OverlayAppState& st, int district, const D2D1_RECT_F& r);
    void drawPadTarget(ID2D1DeviceContext* dc, OverlayAppState& st, IconAtlasManager& icons, const PlayerTelemetry& tel, bool routing, const D2D1_RECT_F& r);
    bool m_motion = false;
    int m_page = -1;         // what was shown last, to tell when another page opens
    double m_pageSince = 0.0;
    float m_grown = 1.0f;    // 0 to 1, for this picture
    void drawStars(ID2D1DeviceContext* dc, int won, int of, float x, float y, float size);
    void renderRecord(ID2D1DeviceContext* dc, OverlayAppState& st, IconAtlasManager& icons, StatId id, const D2D1_RECT_F& r);
    void renderNearStar(ID2D1DeviceContext* dc, OverlayAppState& st, IconAtlasManager& icons, const NearStar& star, const D2D1_RECT_F& r);
    void drawCard(ID2D1DeviceContext* dc, const D2D1_RECT_F& r, bool hovered = false);
    void drawBar(ID2D1DeviceContext* dc, const D2D1_RECT_F& r, float share, uint32_t rgb);
    void renderControlMenu(ID2D1DeviceContext* dc, OverlayAppState& st, IconAtlasManager& icons,
                           const PlayerTelemetry& tel);
    void renderSetup(ID2D1DeviceContext* dc, OverlayAppState& st, IconAtlasManager& icons);
    float textHeight(const std::wstring& text, IDWriteTextFormat* font, float width) const;
    float textWidth(const std::wstring& text, IDWriteTextFormat* font) const;
    void renderDetailCard(ID2D1DeviceContext* dc, OverlayAppState& st, IconAtlasManager& icons,
                          const PlayerTelemetry& tel);
    // The mod's icons on the game's minimap (minimap_mode=mod), in its frame on screen
    void renderMinimapIcons(ID2D1DeviceContext* dc, OverlayAppState& st, IconAtlasManager& icons,
                            const PlayerTelemetry& tel);
    void renderNearbyHud(ID2D1DeviceContext* dc, OverlayAppState& st, IconAtlasManager& icons,
                         const PlayerTelemetry& tel);
    void renderCollectTracker(ID2D1DeviceContext* dc, OverlayAppState& st, IconAtlasManager& icons);
    void renderToast(ID2D1DeviceContext* dc, const OverlayAppState& st);
    // The controller menu while playing (pad_menu.h)
    void renderPadMenu(ID2D1DeviceContext* dc, OverlayAppState& st, IconAtlasManager& icons, const PlayerTelemetry& tel);

    // Anti-spoiler: the search circle of a marker shown vaguely, radius in view units
    void drawSearchCircle(ID2D1DeviceContext* dc, float x, float y, float radius, uint32_t rgb, float alpha);
    void renderMarkerIcon(ID2D1DeviceContext* dc, IconAtlasManager& icons, MapSource src,
                          const Category* cat, float x, float y, float radius,
                          bool collected, bool highlighted, float alpha = 1.0f);
    void drawPillButton(ID2D1DeviceContext* dc, OverlayAppState& st, int btnId,
                        const D2D1_RECT_F& r, const std::wstring& label,
                        bool active, bool hovered, uint32_t accentRgb = 0x38E8FF);

    // rgba: a colour of the interface, as the theme has it. raw: the colour itself (pins, families)
    D2D1_COLOR_F rgba(uint32_t rgb, float a = 1.0f) const { return raw(themed(m_look, rgb), a); }
    static D2D1_COLOR_F raw(uint32_t rgb, float a = 1.0f);

    void useLook(int iconStyle);
    void rebuildFonts(const std::wstring& locale);
    D2D1_ROUNDED_RECT round(const D2D1_RECT_F& r, float radius) const;
    void drawGlow(ID2D1DeviceContext* dc, const D2D1_ROUNDED_RECT& r, uint32_t rgb, float strength = 1.0f);
    void drawBevel(ID2D1DeviceContext* dc, const D2D1_RECT_F& r, uint32_t lightRgb, float alpha);
    // border: a colour of the interface, or a family's. marked: the border stands out in every theme
    void drawPanel(ID2D1DeviceContext* dc, const D2D1_RECT_F& r, float radius, float alpha, uint32_t border,
                   float fade = 1.0f, bool marked = false);
    void drawValue(ID2D1DeviceContext* dc, const D2D1_RECT_F& r, const std::wstring& text, bool on);
    void drawSection(ID2D1DeviceContext* dc, const D2D1_RECT_F& r, const std::wstring& text, bool open, bool hovered);
    void drawThemeButtons(ID2D1DeviceContext* dc, OverlayAppState& st, IconAtlasManager& icons, float x0, float x1, float y);

    float cardPhoto(ID2D1DeviceContext* dc, OverlayAppState& st, float x0, float x1, float y, float h);
    void renderNoteBox(ID2D1DeviceContext* dc, OverlayAppState& st, const D2D1_RECT_F& box);
    PhotoView m_photo;
    std::shared_ptr<const Picture> m_photoOf;  // what the bitmap was made from
    Microsoft::WRL::ComPtr<ID2D1Bitmap1> m_photoBitmap;
    bool m_photoMissing = false;  // the card was drawn while its picture was still being read

    UiLook m_look = UiLook::Neon;
    // Ember's textures, small pictures rather than brushes: the PengVIn build only draws pictures and plain colours
    Microsoft::WRL::ComPtr<ID2D1Bitmap1> m_dots;       // the ground of the large panels
    Microsoft::WRL::ComPtr<ID2D1Bitmap1> m_emberGlow;  // the light in their corner, stretched
    Microsoft::WRL::ComPtr<ID2D1Bitmap1> m_emberLine;  // and along their top, stretched
    void initEmber(ID2D1DeviceContext* dc);
    void drawEmberPanel(ID2D1DeviceContext* dc, const D2D1_RECT_F& r, float alpha, uint32_t edge, float fade, bool marked);
    float m_backdrop = 0.0f;
    static constexpr int kFonts = 15;
    std::array<Microsoft::WRL::ComPtr<IDWriteTextFormat>*, kFonts> fontSlots();
    Microsoft::WRL::ComPtr<IDWriteTextFormat> m_lookFonts[kUiLooks][kFonts];
    std::wstring m_fontLocale;
    bool m_rtl = false;  // m_fontLocale is read from right to left
    // A figure with its unit or sign, in the order it is written whatever the language
    std::wstring figure(const std::wstring& text) const { return m_rtl ? leftToRightRun(text) : text; }
    bool m_fontsBuilt = false;

    Microsoft::WRL::ComPtr<ID2D1Factory1> m_d2dFactory;
    Microsoft::WRL::ComPtr<IDWriteFactory> m_dwrite;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> m_fontTitle;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> m_fontBody;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> m_fontBodyCenter;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> m_fontSmall;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> m_fontSmallCenter;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> m_fontDesc;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> m_fontSetupTitle;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> m_fontSetupText;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> m_fontSetupChoice;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> m_fontSetupButton;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> m_fontBig;     // the menu's pages: one figure, in the middle
    Microsoft::WRL::ComPtr<IDWriteTextFormat> m_fontFigure;  // smaller figures, in the middle
    Microsoft::WRL::ComPtr<IDWriteTextFormat> m_fontHead;    // titles
    Microsoft::WRL::ComPtr<IDWriteTextFormat> m_fontEnd;     // values, at the end of their line
    Microsoft::WRL::ComPtr<IDWriteTextFormat> m_fontNote;    // small, on two lines if need be

    Microsoft::WRL::ComPtr<ID2D1SolidColorBrush> m_brush;

    // Scratch buffer for grid query results in renderNativeMapPins (reused per frame).
    std::vector<int> m_candidatesScratch;
    NativeMapSnapshot m_hitCamera{};
    uint64_t m_hitRevision = 0, m_hitProgress = 0;
    float m_hitW = 0, m_hitH = 0;
    double m_hitX = 0, m_hitY = 0;
    MapSource m_hitSource{};
    int m_hitDistrict = -1;
    bool m_hitHide = false, m_haveHits = false;
    std::vector<MapDataStore::NearbyMarker> m_minimapNear;
    std::vector<MapDataStore::NearbyMarker> m_padNearby;  // the controller menu's count of those close by
    static constexpr double kPadNearbyM = 200.0;

    // Pre-rendered pins for the native map hot loop (point 2 of issue #3).
    // Menu, detail card and HUD icons keep the direct drawing: a handful
    // per frame, at arbitrary radii.
    PinSprites m_pinSprites;
};

}  // namespace lmap
