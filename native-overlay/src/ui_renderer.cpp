#include "ui_renderer.h"
#include "ui_text.h"
#include "pad_menu.h"
#include "map_pad.h"
#include "setup_guide.h"
#include "update_check.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <memory>

namespace lmap {

namespace {
std::wstring formatDist(double meters) {
    wchar_t buf[64];
    if (meters >= 1000.0) {
        std::swprintf(buf, 64, L"%.2f km", meters / 1000.0);
    } else {
        std::swprintf(buf, 64, L"%.0f m", meters);
    }
    return buf;
}

const wchar_t* colonSep(const OverlayAppState& st) {
    return st.cfg.isChinese() ? L"：" : L" : ";
}

std::wstring formatMetersValue(const OverlayAppState& st, int metres) {
    wchar_t buf[32];
    std::swprintf(buf, 32, st.cfg.isChinese() ? L"%d 米" : L"%d m", metres);
    return buf;
}

std::wstring formatSecondsValue(const OverlayAppState& st, float sec) {
    wchar_t buf[32];
    std::swprintf(buf, 32, st.cfg.isChinese() ? L"%g 秒" : L"%g s", sec);
    return buf;
}

float districtPillHalfWidth(const std::wstring& name) {
    float half = 10.0f;
    for (wchar_t ch : name) half += (ch >= 0x2E80) ? 7.2f : 3.6f;
    return std::clamp(half, 34.0f, 105.0f);
}

#ifdef _MSC_VER
bool isChineseLocalePrefix(const std::wstring& locale) {
    if (locale.size() < 2) return false;
    const bool z = (locale[0] == L'z' || locale[0] == L'Z');
    const bool h = (locale[1] == L'h' || locale[1] == L'H');
    return z && h;
}
#endif

const wchar_t* selectUiFontFamily(IDWriteFactory* dwrite, const std::wstring& locale) {
#ifdef _MSC_VER
    if (dwrite && isChineseLocalePrefix(locale)) {
        Microsoft::WRL::ComPtr<IDWriteFontCollection> sysFonts;
        if (SUCCEEDED(dwrite->GetSystemFontCollection(&sysFonts, FALSE)) && sysFonts) {
            constexpr const wchar_t* kZhFamilies[] = {
                L"Microsoft YaHei UI", L"Microsoft YaHei", L"SimHei", L"SimSun"
            };
            for (const wchar_t* cand : kZhFamilies) {
                UINT32 idx = 0;
                BOOL exists = FALSE;
                if (SUCCEEDED(sysFonts->FindFamilyName(cand, &idx, &exists)) && exists) {
                    return cand;
                }
            }
        }
    }
#else
    (void)dwrite;
    (void)locale;
#endif
    return L"Segoe UI";
}

struct FontLookSpec {
    const wchar_t* family;
    const wchar_t* localeName;
    float scale;
    DWRITE_FONT_WEIGHT boldWeight;
    bool rtl = false;  // the language is written from right to left
};

// The panels keep their layout in every language: a line stays on the side of its icon. Read from right to
// left, the "leading" side is the right one, so the two are swapped.
DWRITE_TEXT_ALIGNMENT sideAlignment(DWRITE_TEXT_ALIGNMENT align, bool rtl) {
    if (!rtl) return align;
    if (align == DWRITE_TEXT_ALIGNMENT_LEADING) return DWRITE_TEXT_ALIGNMENT_TRAILING;
    if (align == DWRITE_TEXT_ALIGNMENT_TRAILING) return DWRITE_TEXT_ALIGNMENT_LEADING;
    return align;
}

FontLookSpec makeFontLookSpec(int look, const wchar_t* uiFamily, const wchar_t* localeName) {
    const bool pixel = (look == static_cast<int>(UiLook::Arcade));
    DWRITE_FONT_WEIGHT bold = DWRITE_FONT_WEIGHT_BOLD;
    if (look == static_cast<int>(UiLook::Stickers)) bold = DWRITE_FONT_WEIGHT_BLACK;
    else if (look == static_cast<int>(UiLook::Ember)) bold = DWRITE_FONT_WEIGHT_SEMI_BOLD;
    return {pixel ? L"Consolas" : uiFamily, localeName, pixel ? 0.95f : 1.0f, bold,
            rightToLeft(localeName ? localeName : L"")};
}

void createFormattedFont(IDWriteFactory* dwrite, const FontLookSpec& spec,
                         float size, DWRITE_FONT_WEIGHT weight, DWRITE_TEXT_ALIGNMENT align,
                         DWRITE_PARAGRAPH_ALIGNMENT valign, bool wrap,
                         Microsoft::WRL::ComPtr<IDWriteTextFormat>& out) {
    out.Reset();
    const DWRITE_FONT_WEIGHT actualWeight = (weight == DWRITE_FONT_WEIGHT_BOLD) ? spec.boldWeight : weight;
    dwrite->CreateTextFormat(spec.family, nullptr, actualWeight,
                             DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL,
                             size * spec.scale, spec.localeName, &out);
    if (!out) return;
    if (spec.rtl) out->SetReadingDirection(DWRITE_READING_DIRECTION_RIGHT_TO_LEFT);
    out->SetTextAlignment(wrap ? align : sideAlignment(align, spec.rtl));  // a guide starts at its own side
    out->SetParagraphAlignment(valign);
    out->SetWordWrapping(wrap ? DWRITE_WORD_WRAPPING_WRAP : DWRITE_WORD_WRAPPING_NO_WRAP);
    if (!wrap) {
        DWRITE_TRIMMING trim{DWRITE_TRIMMING_GRANULARITY_CHARACTER, 0, 0};
        // "0/20…", never "0/20" for 0/202
        Microsoft::WRL::ComPtr<IDWriteInlineObject> dots;
        dwrite->CreateEllipsisTrimmingSign(out.Get(), &dots);
        out->SetTrimming(&trim, dots.Get());
    }
}

}  // namespace

D2D1_COLOR_F UiRenderer::raw(uint32_t rgb, float a) {
    return D2D1::ColorF(
        static_cast<float>((rgb >> 16) & 0xFF) / 255.0f,
        static_cast<float>((rgb >> 8) & 0xFF) / 255.0f,
        static_cast<float>(rgb & 0xFF) / 255.0f,
        a
    );
}

void UiRenderer::rebuildFonts(const std::wstring& locale) {
    if (!m_dwrite) return;
    const wchar_t* uiFamily = selectUiFontFamily(m_dwrite.Get(), locale);
    const wchar_t* localeName = locale.empty() ? L"" : locale.c_str();
    IDWriteFactory* dw = m_dwrite.Get();

    for (int look = 0; look < kUiLooks; ++look) {
        const FontLookSpec spec = makeFontLookSpec(look, uiFamily, localeName);
        createFormattedFont(dw, spec, 15.5f, DWRITE_FONT_WEIGHT_BOLD, DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER, false, m_fontTitle);
        createFormattedFont(dw, spec, 13.0f, DWRITE_FONT_WEIGHT_MEDIUM, DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER, false, m_fontBody);
        createFormattedFont(dw, spec, 12.5f, DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_TEXT_ALIGNMENT_CENTER, DWRITE_PARAGRAPH_ALIGNMENT_CENTER, false, m_fontBodyCenter);
        createFormattedFont(dw, spec, 11.0f, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER, false, m_fontSmall);
        createFormattedFont(dw, spec, 11.0f, DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_TEXT_ALIGNMENT_CENTER, DWRITE_PARAGRAPH_ALIGNMENT_CENTER, false, m_fontSmallCenter);
        createFormattedFont(dw, spec, 12.5f, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_NEAR, true, m_fontDesc);
        createFormattedFont(dw, spec, 22.0f, DWRITE_FONT_WEIGHT_BOLD, DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER, false, m_fontSetupTitle);
        createFormattedFont(dw, spec, 14.5f, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_NEAR, true, m_fontSetupText);
        createFormattedFont(dw, spec, 14.5f, DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER, false, m_fontSetupChoice);
        createFormattedFont(dw, spec, 14.5f, DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_TEXT_ALIGNMENT_CENTER, DWRITE_PARAGRAPH_ALIGNMENT_CENTER, false, m_fontSetupButton);
        createFormattedFont(dw, spec, 27.0f, DWRITE_FONT_WEIGHT_BOLD, DWRITE_TEXT_ALIGNMENT_CENTER, DWRITE_PARAGRAPH_ALIGNMENT_CENTER, false, m_fontBig);
        createFormattedFont(dw, spec, 16.0f, DWRITE_FONT_WEIGHT_BOLD, DWRITE_TEXT_ALIGNMENT_CENTER, DWRITE_PARAGRAPH_ALIGNMENT_CENTER, false, m_fontFigure);
        createFormattedFont(dw, spec, 14.5f, DWRITE_FONT_WEIGHT_BOLD, DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER, false, m_fontHead);
        createFormattedFont(dw, spec, 12.5f, DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_TEXT_ALIGNMENT_TRAILING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER, false, m_fontEnd);
        createFormattedFont(dw, spec, 11.5f, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_NEAR, true, m_fontNote);
        if (m_fontNote) m_fontNote->SetTextAlignment(sideAlignment(DWRITE_TEXT_ALIGNMENT_LEADING, spec.rtl));  // beside its picture, like the titles
        const auto slots = fontSlots();
        for (int i = 0; i < kFonts; ++i) m_lookFonts[look][i] = *slots[i];
    }
    m_fontLocale = locale;
    m_rtl = rightToLeft(locale);
    m_fontsBuilt = true;
    const auto slots = fontSlots();
    const int cur = std::clamp(static_cast<int>(m_look), 0, kUiLooks - 1);
    for (int i = 0; i < kFonts; ++i) *slots[i] = m_lookFonts[cur][i];
}

bool UiRenderer::init(ID2D1Factory1* d2dFactory, ID2D1DeviceContext* dc) {
    shutdown();
    m_d2dFactory = d2dFactory;
    if (!d2dFactory || !dc) return false;

    HRESULT hr = DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory),
                                     reinterpret_cast<IUnknown**>(m_dwrite.GetAddressOf()));
    if (FAILED(hr)) return false;

    m_look = UiLook::Neon;
    rebuildFonts(L"");

    dc->CreateSolidColorBrush(D2D1::ColorF(1, 1, 1, 1), &m_brush);
    initEmber(dc);          // optional: without it, its panels are plain
    m_pinSprites.init(dc);  // optional: without it, pins keep the direct drawing
    return (m_brush != nullptr);
}

void UiRenderer::shutdown() {
    for (auto& fonts : m_lookFonts) for (auto& f : fonts) f.Reset();
    m_fontLocale.clear();
    m_fontsBuilt = false;
    m_pinSprites.shutdown();
    m_photoBitmap.Reset();
    m_photoOf.reset();
    m_dots.Reset();
    m_emberGlow.Reset();
    m_emberLine.Reset();
    m_brush.Reset();
    m_fontTitle.Reset();
    m_fontBody.Reset();
    m_fontBodyCenter.Reset();
    m_fontSmall.Reset();
    m_fontSmallCenter.Reset();
    m_fontSetupTitle.Reset();
    m_fontSetupText.Reset();
    m_fontSetupChoice.Reset();
    m_fontSetupButton.Reset();
    m_fontBig.Reset();
    m_fontFigure.Reset();
    m_fontHead.Reset();
    m_fontEnd.Reset();
    m_fontNote.Reset();
    m_fontDesc.Reset();
    m_dwrite.Reset();
    m_d2dFactory.Reset();
}

void UiRenderer::render(ID2D1DeviceContext* dc, OverlayAppState& st, IconAtlasManager& icons,
                        const PlayerTelemetry& tel, float viewW, float viewH) {
    st.viewW = viewW;
    st.viewH = viewH;
    st.buttons.clear();
    if (!st.menuOpen) m_page = -1;
    if (!st.nativeOnly() || !st.nativeMap.active || !st.cfg.overlayEnabled || tel.screenFadedOut) {
        st.visiblePins.clear();
        m_haveHits = false;
    }
    st.minimapPinsDrawn = 0;
    if (!m_fontsBuilt || st.texts.locale() != m_fontLocale) rebuildFonts(st.texts.locale());
    useLook(st.cfg.iconStyle);
    icons.setAtlas(st.cfg.iconAtlas());
    m_pinSprites.beginFrame();
    m_photoMissing = false;
    st.trackerRect = st.nearbyRect = D2D1::RectF(0.0f, 0.0f, 0.0f, 0.0f);

    dc->BeginDraw();
    dc->SetTransform(D2D1::Matrix3x2F::Identity());
    dc->Clear(D2D1::ColorF(0, 0, 0, m_backdrop));

    if (!tel.screenFadedOut) {
        // 1. Direct projection overlay onto the game's NATIVE world map!
        if (st.nativeMap.active) {
            if (st.cfg.overlayEnabled) {
                renderNativeMapPins(dc, st, icons, tel);
                if (!st.nativeOnly() || st.districtNamesDrawn || st.pinnedMarker.valid())
                    st.mapMask.clearPanels(dc, m_backdrop);
            }
            if (st.cfg.showMapBanner) {
                renderNativeMapBanner(dc, st);
            }
            if (st.cfg.showTracker && st.cfg.overlayEnabled) {
                renderCollectTracker(dc, st, icons);
            }
            if (st.cfg.cursorProbe > 0) {
                // Research: cyan = map centre, magenta = map manager +0x430 (pan target)
                auto mark = [&](double wx, double wy, double wz, uint32_t rgb, float r) {
                    float sx = 0.0f, sy = 0.0f;
                    if (!st.nativeMap.projectWorldToDip(wx, wy, wz, st.viewW, st.viewH, sx, sy)) return;
                    m_brush->SetColor(raw(rgb, 0.95f));
                    dc->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(sx, sy), r, r), m_brush.Get(), 2.0f);
                    dc->DrawLine(D2D1::Point2F(sx - r - 6.0f, sy), D2D1::Point2F(sx + r + 6.0f, sy), m_brush.Get(), 1.5f);
                    dc->DrawLine(D2D1::Point2F(sx, sy - r - 6.0f), D2D1::Point2F(sx, sy + r + 6.0f), m_brush.Get(), 1.5f);
                };
                mark(st.nativeMap.camCenterX, st.nativeMap.camCenterY, st.nativeMap.zPlane, 0x38E8FF, 10.0f);
                mark(st.nativeMap.targetX, st.nativeMap.targetY,
                     st.nativeMap.terrainOrPlaneZ(st.nativeMap.targetX, st.nativeMap.targetY), 0xFF2BD6, 6.0f);
            }
        } else {
            renderMinimapIcons(dc, st, icons, tel);
        }
        // With the menu open as well, to be moved
        if (!st.nativeMap.active && !(st.menuOpen && st.setupOpen) && st.cfg.showNearbyHud && tel.valid) {
            renderNearbyHud(dc, st, icons, tel);
        }
        if (!st.nativeMap.active && !st.menuOpen && st.padMenuOpen) {
            renderPadMenu(dc, st, icons, tel);
        }

        // 2. Floating Walkthrough Detail Card (shown when hovering a pin on native map OR pinning from menu)
        if (!(st.menuOpen && st.setupOpen) && st.activeDetailMarker().valid() &&
            ((st.nativeMap.active && st.cfg.overlayEnabled) || st.menuOpen)) {
            renderDetailCard(dc, st, icons, tel);
        }

        // 3. Compact Left-Side Control Menu (leaving the game's live native map visible beside it!)
        if (st.menuOpen && st.setupOpen) {
            renderSetup(dc, st, icons);
        } else if (st.menuOpen) {
            renderControlMenu(dc, st, icons, tel);
        }

        // 4. Transient toast feedback
        if (st.toastTimer > 0.0 && !st.toastText.empty()) {
            renderToast(dc, st);
        }
    }

    dc->EndDraw();
    // Sprites first needed by this frame are built now, outside BeginDraw;
    // that frame drew those pins directly, the next ones use the sprites.
    m_pinSprites.buildPending();
}

void UiRenderer::renderMinimapIcons(ID2D1DeviceContext* dc, OverlayAppState& st, IconAtlasManager& icons,
                                    const PlayerTelemetry& tel) {
    st.minimapPinsDrawn = 0;
    const MinimapSnapshot& radar = st.minimapSnap;
    if (st.cfg.minimapRenderer() != MinimapRenderer::Overlay || st.nativeMap.active || st.menuOpen ||
        !tel.valid || tel.screenFadedOut || tel.idleCam || st.gamePaused || !radar.active) {
        return;
    }
    float fx = 0.0f, fy = 0.0f, fw = 0.0f, fh = 0.0f;
    st.cfg.minimapFrame(st.viewW, st.viewH, fx, fy, fw, fh);
    // Where the HUD has the minimap now: it moves it aside while the camera turns
    fx += radar.hudX * st.viewH;
    fy += radar.hudY * st.viewH;
    const D2D1_RECT_F frame = D2D1::RectF(fx, fy, fx + fw, fy + fh);
    const float frameW = frame.right - frame.left, frameH = frame.bottom - frame.top;
    if (frameW < 16.0f || frameH < 16.0f) return;
    // Markers are stored without the calibration offsets; the minimap shows about 300 m around the player
    st.data.nearestUncollected(st.cfg.source, tel.wx - st.cfg.offsetWx, tel.wy - st.cfg.offsetWy, OverlayAppState::kMinimapIconRange, 40, m_minimapNear);
    if (m_minimapNear.empty()) return;
    const double playerProjZ = radar.projZ(tel.wz);
    // From the radar's target to the frame: the HUD shows only part of the target, around the player's arrow
    const float viewX0 = st.cfg.minimapViewX0, viewY0 = st.cfg.minimapViewY0;
    const float viewW = std::max(0.05f, st.cfg.minimapViewX1 - viewX0), viewH = std::max(0.05f, st.cfg.minimapViewY1 - viewY0);
    const auto toFrameAtZ = [&](double wx, double wy, double markerProjZ, float& outX, float& outY) {
        return radar.projectToFrame(wx, wy, markerProjZ, st.cfg.minimapAnchorX, st.cfg.minimapAnchorY,
                                    viewW, viewH, viewX0, viewY0, outX, outY, playerProjZ);
    };
    const float radius = frameH * 0.057f * st.cfg.minimapIconScale;  // follows the minimap's size, not the menu's
    // A search circle's radius on the minimap: from a point that far east of the player
    float circlePx = 0.0f;
    if (st.data.searchCircleM > 0) {
        float ax = 0.0f, ay = 0.0f, bx = 0.0f, by = 0.0f;
        if (toFrameAtZ(tel.wx, tel.wy, playerProjZ, ax, ay) &&
            toFrameAtZ(tel.wx + st.data.searchCircleM, tel.wy, playerProjZ, bx, by)) {
            circlePx = std::hypot((bx - ax) * frameW, (by - ay) * frameH);
        }
    }
    const float alpha = std::clamp(st.cfg.overlayOpacity, 0.25f, 1.0f);
    dc->PushAxisAlignedClip(frame, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
    // Farthest first: the nearest ones end up on top
    for (auto it = m_minimapNear.rbegin(); it != m_minimapNear.rend(); ++it) {
        // The game may still be retiring the previous mode's blips on its next script tick.
        if (st.cfg.cursorProbe < 3 && !st.gamePinIds.empty() &&
            st.gamePinIds.contains(std::hash<std::string>{}(it->progressKey))) continue;
        const double worldWx = it->wx + st.cfg.offsetWx;
        const double worldWy = it->wy + st.cfg.offsetWy;
        float markerWz = static_cast<float>(tel.wz);
        if (const Marker* marker = st.data.getMarker(st.data.refOf(it->progressKey))) {
            markerWz = st.resolveMarkerWorldZ(*marker, worldWx, worldWy, st.liveHeightGrid, markerWz);
        } else if (!it->vague && it->hasWz && std::isfinite(it->wz)) {
            markerWz = it->wz;
        }
        const double markerProjZ = radar.projZ(static_cast<double>(markerWz));
        float nx = 0.0f, ny = 0.0f;
        if (!toFrameAtZ(worldWx + radar.shiftWx, worldWy + radar.shiftWy, markerProjZ, nx, ny)) continue;
        if (nx < 0.0f || nx > 1.0f || ny < 0.0f || ny > 1.0f) continue;
        const MapSource src = it->category ? it->category->source : st.cfg.source;
        if (it->vague) {
            drawSearchCircle(dc, frame.left + nx * frameW, frame.top + ny * frameH, circlePx,
                             it->category ? it->category->rgb : 0x38E8FF, alpha);
        }
        renderMarkerIcon(dc, icons, src, it->category, frame.left + nx * frameW, frame.top + ny * frameH, radius,
                         false, false, alpha);
        ++st.minimapPinsDrawn;
    }
    if (st.cfg.cursorProbe > 0) {
        // Research: the player where the fixed part of the target would put it (magenta), and the north
        // from the arrow (cyan line), to compare with the game's arrow and its N
        float px = 0.0f, py = 0.0f;
        if (radar.projectWorldToNorm(tel.wx, tel.wy, playerProjZ, px, py)) {
            px = (px - viewX0) / viewW;
            py = (py - viewY0) / viewH;
            m_brush->SetColor(raw(0xFF2BD6, 0.95f));
            dc->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(frame.left + px * frameW, frame.top + py * frameH), 6.0f, 6.0f),
                            m_brush.Get(), 2.0f);
        }
        float ax = 0.0f, ay = 0.0f, nx = 0.0f, ny = 0.0f;
        if (radar.hasPlayer && toFrameAtZ(radar.playerWx, radar.playerWy, playerProjZ, ax, ay) &&
            toFrameAtZ(radar.playerWx, radar.playerWy + 400.0, playerProjZ, nx, ny)) {
            m_brush->SetColor(raw(0x38E8FF, 0.95f));
            dc->DrawLine(D2D1::Point2F(frame.left + ax * frameW, frame.top + ay * frameH),
                         D2D1::Point2F(frame.left + nx * frameW, frame.top + ny * frameH), m_brush.Get(), 1.5f);
        }
    }
    dc->PopAxisAlignedClip();
    if (st.cfg.cursorProbe > 0) {
        m_brush->SetColor(raw(0x38E8FF, 0.95f));
        dc->DrawRectangle(frame, m_brush.Get(), 1.5f);
    }
}

void UiRenderer::drawSearchCircle(ID2D1DeviceContext* dc, float x, float y, float radius, uint32_t rgb, float alpha) {
    if (radius < 2.0f) return;
    const auto e = D2D1::Ellipse(D2D1::Point2F(x, y), radius, radius);
    m_brush->SetColor(raw(rgb, 0.13f * alpha));
    dc->FillEllipse(e, m_brush.Get());
    m_brush->SetColor(raw(rgb, 0.80f * alpha));
    dc->DrawEllipse(e, m_brush.Get(), 1.6f);
}

void UiRenderer::renderMarkerIcon(ID2D1DeviceContext* dc, IconAtlasManager& icons, MapSource src,
                                  const Category* cat, float x, float y, float radius,
                                  bool collected, bool highlighted, float alpha) {
    float effAlpha = (collected ? 0.40f : 1.0f) * alpha;

    if (highlighted) {
        m_brush->SetColor(raw(0xFF4DA6, 0.34f * alpha));
        dc->FillEllipse(D2D1::Ellipse(D2D1::Point2F(x, y), radius + 7.5f, radius + 7.5f), m_brush.Get());
        m_brush->SetColor(raw(0x38E8FF, 0.96f * alpha));
        dc->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(x, y), radius + 4.2f, radius + 4.2f), m_brush.Get(), 2.2f);
    }

    const IconArt art = icons.art(src, cat);
    const bool atlasCase = art.atlas && cat && cat->iconRect.valid();
    PinSprites::drawBody(dc, m_brush.Get(), art.atlas, cat, x, y, radius,
                         atlasCase ? 0.84f * effAlpha : 0.88f * effAlpha,
                         atlasCase ? 0.90f * effAlpha : effAlpha,
                         effAlpha, art.own);

    if (collected) {
        PinSprites::drawBadge(dc, m_brush.Get(), x, y, radius, 0.96f * alpha);
    }
}

// Each district's name and progress in the middle of its markers, with the map seen from far: closer, they would
// cover the pins. One that would touch another is left out, the ones with the most to find first.
static bool drawDistrictsAtZoom(const OverlayAppState& st) {
    if (!st.cfg.showDistricts || !st.districtsAvailable() || st.nativeMap.inInterior) return false;
    float ax = 0.0f, ay = 0.0f, bx = 0.0f, by = 0.0f;
    const auto& cam = st.nativeMap;
    if (!cam.projectWorldToDip(cam.camCenterX, cam.camCenterY, st.viewW, st.viewH, ax, ay) ||
        !cam.projectWorldToDip(cam.camCenterX + 1000.0, cam.camCenterY, st.viewW, st.viewH, bx, by)) return false;
    // Judged by how much of the map is in sight, not in pixels: the game's farthest view shows about 5.7 km from top
    // to bottom whatever the screen, which a limit in pixels put out of reach on most of them
    constexpr float kFarKm = 4.0f;
    return st.viewH >= std::hypot(bx - ax, by - ay) * kFarKm;
}

void UiRenderer::renderDistrictNames(ID2D1DeviceContext* dc, OverlayAppState& st) {
    st.districtNamesDrawn = 0;
    if (!drawDistrictsAtZoom(st)) return;
    const auto& cam = st.nativeMap;

    const auto counts = st.districtCounts();
    std::vector<int> order;
    for (int d = 0; d < static_cast<int>(counts.size()); ++d) {
        if (counts[d].total > 0 && (st.data.districtFilter < 0 || st.data.districtFilter == d)) order.push_back(d);
    }
    std::stable_sort(order.begin(), order.end(), [&](int a, int b) { return counts[a].left > counts[b].left; });
    std::vector<D2D1_RECT_F> placed;
    for (int d : order) {
        const auto& district = st.data.districts[d];
        const std::wstring& dname = district.displayName();
        const double dwx = district.wx + st.cfg.offsetWx;
        const double dwy = district.wy + st.cfg.offsetWy;
        float sx = 0.0f, sy = 0.0f;
        if (!cam.projectWorldToDip(dwx, dwy, cam.terrainOrPlaneZ(dwx, dwy), st.viewW, st.viewH, sx, sy)) continue;
        const float half = districtPillHalfWidth(dname);
        const D2D1_RECT_F r = D2D1::RectF(sx - half, sy - 17.0f, sx + half, sy + 17.0f);
        if (r.right < 0.0f || r.left > st.viewW || r.bottom < 0.0f || r.top > st.viewH) continue;
        const bool taken = std::any_of(placed.begin(), placed.end(), [&](const D2D1_RECT_F& o) {
            return r.left < o.right && r.right > o.left && r.top < o.bottom && r.bottom > o.top;
        });
        if (taken) continue;
        placed.push_back(r);
        ++st.districtNamesDrawn;
        const bool done = counts[d].left == 0;
        m_brush->SetColor(raw(0x0B101C, 0.88f));
        dc->FillRoundedRectangle(D2D1::RoundedRect(r, 6.0f, 6.0f), m_brush.Get());
        m_brush->SetColor(raw(0xFFFFFF, 1.0f));
        dc->DrawText(dname.c_str(), static_cast<UINT32>(dname.size()), m_fontSmallCenter.Get(),
                     D2D1::RectF(r.left, r.top + 1.0f, r.right, r.top + 17.0f), m_brush.Get());
        const std::wstring share = percentText(st, static_cast<float>(counts[d].percent()), 0);
        m_brush->SetColor(raw(done ? 0x38D9A9 : 0x38E8FF, 1.0f));
        dc->DrawText(share.c_str(), static_cast<UINT32>(share.size()), m_fontSmallCenter.Get(),
                     D2D1::RectF(r.left, r.top + 16.0f, r.right, r.bottom - 1.0f), m_brush.Get());
    }
}

static bool outsideMap(const OverlayAppState& st, const ProjectedPin& pin, float margin) {
    return pin.sx < -margin || pin.sx > st.viewW + margin || pin.sy < -margin || pin.sy > st.viewH + margin;
}

static OverlayAppState::PinLayer projectMapPin(const OverlayAppState& st, const Dataset& ds, int i,
                                               float margin, ProjectedPin& pin) {
    using Layer = OverlayAppState::PinLayer;
    const auto& m = ds.markers[i];
    if ((m.catIndex >= 0 && !ds.categories[m.catIndex].enabled) || !st.data.inDistrict(m)) return Layer::Hidden;
    pin.collected = m.collectedCached;
    if (st.hidingCollected() && pin.collected) return Layer::Hidden;

    if (!st.projectPausePin(m, pin.sx, pin.sy) || outsideMap(st, pin, margin)) return Layer::Hidden;

    pin.ref = {ds.source, i};
    return st.pinLayer(m);
}

// Reuse the projection that assigned the native slots so drawing and hit testing agree.
static OverlayAppState::PinLayer projectIndexedPin(const OverlayAppState& st, const Dataset& ds, int i,
                                                   uint32_t index, float margin, ProjectedPin& pin) {
    using Layer = OverlayAppState::PinLayer;
    const auto* p = st.pauseSelection.point(index);
    if (!p || !p->projected) return Layer::Hidden;
    if (!p->winner && !p->waiting && !(p->inside && st.cfg.overlayOverflow)) return Layer::Hidden;
    const auto& m = ds.markers[i];
    if (m.catIndex >= 0 && !ds.categories[m.catIndex].enabled) return Layer::Hidden;
    st.nativeMap.normToDip(p->nx, p->ny, st.viewW, st.viewH, pin.sx, pin.sy);
    pin.sy -= st.pausePinLift();
    if (outsideMap(st, pin, margin)) return Layer::Hidden;
    pin.ref = {ds.source, i};
    pin.collected = p->collected;
    return p->winner ? Layer::Game : Layer::Overlay;
}

template<class Draw>
static void projectCandidates(OverlayAppState& st, const Dataset& ds, const std::vector<int>& candidates,
                              bool indexed, float margin, Draw& draw) {
    const auto& indices = st.pauseIndices[static_cast<size_t>(ds.source)];
    for (int i : candidates) {
        ProjectedPin pin;
        const auto layer = indexed && static_cast<size_t>(i) < indices.size()
            ? projectIndexedPin(st, ds, i, indices[i], margin, pin)
            : projectMapPin(st, ds, i, margin, pin);
        if (layer == OverlayAppState::PinLayer::Hidden) continue;
        const bool blip = layer != OverlayAppState::PinLayer::Overlay || (!st.dotPinIds.empty() && st.underGameBlip(ds.markers[i]));
        const bool hiddenByMask = st.mapMask.hidesPin(pin.sx, pin.sy, blip);
        if (!hiddenByMask) st.visiblePins.push_back(pin);
        if (layer == OverlayAppState::PinLayer::Overlay) {
#ifndef _WIN32
            // PengVIn's vector overlay cannot erase already-submitted meshes with a transparent clear,
            // so skip overlay icons covered by the game's pause-map panels directly.
            if (hiddenByMask) continue;
#endif
            draw(ds, ds.markers[i], pin.ref, pin.sx, pin.sy, pin.collected);
        }
    }
}

template<class Draw>
static void projectMapPins(OverlayAppState& st, std::vector<int>& candidates, Draw draw) {
    // Safe margin so icons don't overlap the game's very top/bottom edge HUD bars unnecessarily
    const float margin = 24.0f;
    if (st.visiblePins.capacity() < 512) st.visiblePins.reserve(512);

    // Candidate markers come from the dataset's world grid: only markers
    // inside the visible world rect (viewport + margin) are projected.
    // The rect is in display world coords; markers are stored without the
    // user's calibration offsets, so shift it back before querying. If the
    // rect cannot be computed, fall back to scanning every marker.
    double rectMinWx = 0.0, rectMinWy = 0.0, rectMaxWx = 0.0, rectMaxWy = 0.0;
    const bool haveRect = st.nativeMap.visibleWorldRect(st.viewW, st.viewH, margin + st.pausePinLift(),
                                                        rectMinWx, rectMinWy, rectMaxWx, rectMaxWy);
    // Markers in search circles are shown up to the radius away from their spot;
    // pad extra world bounds so elevated/valley 3D pins near screen edges are never culled early.
    const double circleM = static_cast<double>(st.data.searchCircleM);
    constexpr double kElevationCullPadM = 450.0;
    if (haveRect) {
        rectMinWx -= st.cfg.offsetWx + circleM + kElevationCullPadM;
        rectMaxWx -= st.cfg.offsetWx - circleM - kElevationCullPadM;
        rectMinWy -= st.cfg.offsetWy + circleM + kElevationCullPadM;
        rectMaxWy -= st.cfg.offsetWy - circleM - kElevationCullPadM;
    }

    const bool indexed = st.usePauseIndex && st.nativePauseMap() && !st.drawMissingPins &&
                         st.indexedViewMatches();
    // Reused across frames and datasets (queryWorldRect and the fallback clear it).
    auto projectDataset = [&](const Dataset& ds) {
        if (!ds.loaded) return;
        if (haveRect) {
            ds.queryWorldRect(rectMinWx, rectMinWy, rectMaxWx, rectMaxWy, candidates);
        } else {
            candidates.clear();
            candidates.reserve(ds.markers.size());
            for (int i = 0; i < static_cast<int>(ds.markers.size()); ++i) candidates.push_back(i);
        }
        projectCandidates(st, ds, candidates, indexed, margin, draw);
    };

    if (st.cfg.source == MapSource::Gamersky || st.cfg.source == MapSource::Both) projectDataset(st.data.gamersky);
    if (st.cfg.source == MapSource::MapGenie || st.cfg.source == MapSource::Both) projectDataset(st.data.mapgenie);
}

bool UiRenderer::hitViewMatches(const NativeMapSnapshot& cam, float w, float h) const {
    return m_hitW == w && m_hitH == h && m_hitCamera.zPlane == cam.zPlane &&
           m_hitCamera.vpW == cam.vpW && m_hitCamera.vpH == cam.vpH &&
           m_hitCamera.fullComposite.equals(cam.fullComposite);
}

// Hit testing must track a native pan or zoom even if the overlay itself
// has no visible change. The same projection and masks serve both paths.
void UiRenderer::updateLiveHits(OverlayAppState& st, float w, float h, bool force) {
    st.viewW = w;
    st.viewH = h;
    st.liveDrawDistricts = drawDistrictsAtZoom(st);
    const auto& cam = st.nativeMap;
    if (!force && m_haveHits && !st.menuOpen && !st.mapMaskChanged &&
        m_hitRevision == st.gameBlipRevision && m_hitProgress == st.data.collectionRevision &&
        hitViewMatches(cam, w, h) && m_hitSource == st.cfg.source &&
        m_hitDistrict == st.data.districtFilter && m_hitHide == st.hidingCollected() &&
        m_hitX == st.cfg.offsetWx && m_hitY == st.cfg.offsetWy) return;
    st.visiblePins.clear();
    projectMapPins(st, m_candidatesScratch, [](const Dataset&, const Marker&, MarkerRef, float, float, bool) {});
    m_hitCamera = cam;
    m_hitRevision = st.gameBlipRevision;
    m_hitProgress = st.data.collectionRevision;
    m_hitW = w;
    m_hitH = h;
    m_hitX = st.cfg.offsetWx;
    m_hitY = st.cfg.offsetWy;
    m_hitSource = st.cfg.source;
    m_hitDistrict = st.data.districtFilter;
    m_hitHide = st.hidingCollected();
    m_haveHits = !st.menuOpen;
}

void UiRenderer::renderNativeMapPins(ID2D1DeviceContext* dc, OverlayAppState& st, IconAtlasManager& icons,
                                     const PlayerTelemetry& /*tel*/) {
    // Estimate live zoom density in pixels per 100 world meters to auto-scale icon sizes gracefully
    float p0x = 0, p0y = 0, p1x = 0, p1y = 0;
    float pxPer100m = 18.0f;
    if (st.nativeMap.projectWorldToDip(st.nativeMap.camCenterX, st.nativeMap.camCenterY, st.viewW, st.viewH, p0x, p0y) &&
        st.nativeMap.projectWorldToDip(st.nativeMap.camCenterX + 100.0, st.nativeMap.camCenterY, st.viewW, st.viewH, p1x, p1y)) {
        pxPer100m = std::hypot(p1x - p0x, p1y - p0y);
    }

    float baseR = std::clamp(7.5f + std::log2(std::max(1.0f, pxPer100m)) * 1.15f, 7.5f, 13.5f) * st.cfg.iconScale;
    // The view is in units of the interface's size: the pins keep their own size whatever it is
    baseR /= std::max(0.5f, st.cfg.uiScale);
    float alpha = st.cfg.overlayOpacity * (st.nativeMap.inInterior ? 0.35f : 1.0f) * st.pinFade;

    if (!st.nativeOnly()) {
        const float circlePx = float(st.data.searchCircleM) * pxPer100m / 100.0f;
        projectMapPins(st, m_candidatesScratch, [&](const Dataset& ds, const Marker& m, MarkerRef ref,
                                                    float sx, float sy, bool coll) {
            const Category* cat = (m.catIndex >= 0) ? &ds.categories[m.catIndex] : nullptr;
            if (st.data.vague(m)) drawSearchCircle(dc, sx, sy, circlePx, cat ? cat->rgb : 0x38E8FF, alpha);
            if (ref == st.hoveredMarker || ref == st.pinnedMarker) return;  // draw highlighted on top later
            // One DrawBitmap per pin once its sprite exists (point 2 of #3);
            // the frame that first needs a sprite draws the pin directly.
            const IconArt art = icons.art(ds.source, cat);
            if (!m_pinSprites.draw(dc, art.atlas, cat, sx, sy, baseR, coll, alpha, art.own)) {
                renderMarkerIcon(dc, icons, ds.source, cat, sx, sy, baseR, coll, false, alpha);
            }
        });
    }

    st.eachClosedPin([&](float sx, float sy) { PinSprites::drawClosedBadge(dc, m_brush.Get(), sx, sy, baseR, 0.96f * alpha); });

    renderDistrictNames(dc, st);

    // Draw Hovered marker & tooltip on top
    if (st.hoveredMarker.valid() && st.hoveredMarker != st.pinnedMarker) {
        if (const Marker* m = st.data.getMarker(st.hoveredMarker); m && !st.gameDraws(*m)) {
            float sx = 0, sy = 0;
            if (st.projectPausePin(*m, sx, sy)) {
                const Category* cat = st.data.getCategory(st.hoveredMarker);
                renderMarkerIcon(dc, icons, st.hoveredMarker.source, cat, sx, sy, baseR,
                                 m->collectedCached, true, alpha);

                std::wstring tip = m->displayTitle();
                if (cat && !cat->displayName().empty()) {
                    tip = L"[" + cat->displayName() + L"] " + tip;
                }
                float w = std::clamp(static_cast<float>(tip.size()) * 11.5f + 22.0f, 110.0f, 360.0f);
                D2D1_RECT_F tr = D2D1::RectF(sx - w * 0.5f, sy - baseR - 34.0f, sx + w * 0.5f, sy - baseR - 10.0f);
                m_brush->SetColor(raw(0x0B101C, 0.94f));
                dc->FillRoundedRectangle(D2D1::RoundedRect(tr, 5.0f, 5.0f), m_brush.Get());
                m_brush->SetColor(raw(0x38E8FF, 0.90f));
                dc->DrawRoundedRectangle(D2D1::RoundedRect(tr, 5.0f, 5.0f), m_brush.Get(), 1.1f);
                m_brush->SetColor(raw(0xFFFFFF, 1.0f));
                dc->DrawText(tip.c_str(), static_cast<UINT32>(tip.size()), m_fontSmallCenter.Get(), tr, m_brush.Get());
            }
        }
    }

    // Draw Pinned / Searched marker with pulsing neon beacon (or edge pointer if currently off-screen!)
    if (st.pinnedMarker.valid() && !(st.hidingCollected() && st.data.isCollected(st.pinnedMarker))) {
        if (const Marker* m = st.data.getMarker(st.pinnedMarker)) {
            float sx = 0, sy = 0;
            if (st.projectPausePin(*m, sx, sy)) {
                const bool gameIcon = st.gameDraws(*m);
                // Overlay normally projects to the ground. A published Game blip is already raised.
                if (gameIcon && !st.nativePauseMap()) sy -= st.viewH * MapPinView::anchorLift;
                bool onScreen = (sx >= 16.0f && sx <= st.viewW - 16.0f && sy >= 16.0f && sy <= st.viewH - 16.0f);
                float pulse = 0.5f + 0.5f * static_cast<float>(std::sin(st.animTime * 5.0));
                if (onScreen) {
                    if (st.nativePauseMap() && gameIcon) return;
                    m_brush->SetColor(raw(0xFF4DA6, 0.25f + 0.35f * pulse));
                    dc->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(sx, sy), baseR + 10.0f + pulse * 8.0f, baseR + 10.0f + pulse * 8.0f),
                                    m_brush.Get(), 2.2f);
                    if (gameIcon) return;  // the pulsing ring surrounds the existing icon
                    const Category* cat = st.data.getCategory(st.pinnedMarker);
                    renderMarkerIcon(dc, icons, st.pinnedMarker.source, cat, sx, sy, baseR + 3.0f,
                                     m->collectedCached, true, 1.0f);
                } else {
                    // Clamped directional edge indicator pointing toward off-screen pinned target
                    float ex = std::clamp(sx, 36.0f, st.viewW - 36.0f);
                    float ey = std::clamp(sy, 56.0f, st.viewH - 36.0f);
                    m_brush->SetColor(raw(0xFF4DA6, 0.92f));
                    dc->FillEllipse(D2D1::Ellipse(D2D1::Point2F(ex, ey), 10.0f, 10.0f), m_brush.Get());
                    m_brush->SetColor(raw(0xFFFFFF, 1.0f));
                    dc->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(ex, ey), 10.0f + pulse * 4.0f, 10.0f + pulse * 4.0f), m_brush.Get(), 1.6f);
                }
            }
        }
    }
}

std::array<Microsoft::WRL::ComPtr<IDWriteTextFormat>*, UiRenderer::kFonts> UiRenderer::fontSlots() {  // addressof: "&" empties a ComPtr
    return {std::addressof(m_fontTitle), std::addressof(m_fontBody), std::addressof(m_fontBodyCenter), std::addressof(m_fontSmall), std::addressof(m_fontSmallCenter),
            std::addressof(m_fontDesc), std::addressof(m_fontSetupTitle), std::addressof(m_fontSetupText), std::addressof(m_fontSetupChoice), std::addressof(m_fontSetupButton),
            std::addressof(m_fontBig), std::addressof(m_fontFigure), std::addressof(m_fontHead), std::addressof(m_fontEnd), std::addressof(m_fontNote)};
}

void UiRenderer::useLook(int iconStyle) {
    const auto look = static_cast<UiLook>(std::clamp(iconStyle, 0, kUiLooks - 1));
    if (look == m_look) return;
    m_look = look;
    const auto slots = fontSlots();
    for (int i = 0; i < kFonts; ++i) *slots[i] = m_lookFonts[static_cast<int>(look)][i];
}

// Square in Arcade and Ember, rounder than usual for stickers
D2D1_ROUNDED_RECT UiRenderer::round(const D2D1_RECT_F& r, float radius) const {
    const float k = m_look == UiLook::Arcade || m_look == UiLook::Ember ? 0.0f : m_look == UiLook::Stickers ? 1.6f : 1.0f;
    const float most = std::max(0.0f, std::min(r.right - r.left, r.bottom - r.top) * 0.5f);
    return D2D1::RoundedRect(r, std::min(radius * k, most), std::min(radius * k, most));
}

void UiRenderer::drawGlow(ID2D1DeviceContext* dc, const D2D1_ROUNDED_RECT& r, uint32_t rgb, float strength) {
    const std::pair<float, float> rings[] = {{9.0f, 0.06f}, {6.0f, 0.10f}, {3.4f, 0.18f}};
    for (const auto& [width, alpha] : rings) {
        m_brush->SetColor(raw(rgb, alpha * strength));
        dc->DrawRoundedRectangle(r, m_brush.Get(), width);
    }
}

// A raised key: dark all around, lit from the top left
void UiRenderer::drawBevel(ID2D1DeviceContext* dc, const D2D1_RECT_F& r, uint32_t lightRgb, float alpha) {
    m_brush->SetColor(raw(0x10132B));
    dc->DrawRectangle(D2D1::RectF(r.left + 0.8f, r.top + 0.8f, r.right - 0.8f, r.bottom - 0.8f), m_brush.Get(), 1.6f);
    m_brush->SetColor(raw(lightRgb, alpha));
    dc->FillRectangle(D2D1::RectF(r.left + 1.6f, r.top + 1.6f, r.right - 1.6f, r.top + 3.2f), m_brush.Get());
    dc->FillRectangle(D2D1::RectF(r.left + 1.6f, r.top + 1.6f, r.left + 3.2f, r.bottom - 1.6f), m_brush.Get());
}

static constexpr int kDotStep = 22, kDotTile = kDotStep * 16;  // one dot every 22 px

void UiRenderer::initEmber(ID2D1DeviceContext* dc) {
    const auto picture = [&](int w, int h, auto&& at, Microsoft::WRL::ComPtr<ID2D1Bitmap1>& out) {
        std::vector<uint32_t> px(static_cast<size_t>(w) * h);
        for (int y = 0; y < h; ++y) {
            for (int x = 0; x < w; ++x) {
                const auto [rgb, alpha] = at(x, y);  // premultiplied below
                const auto part = [&, a = alpha](uint32_t v) { return static_cast<uint32_t>((v & 0xFF) * a + 0.5f); };
                px[static_cast<size_t>(y) * w + x] = part(0xFF) << 24 | part(rgb >> 16) << 16 | part(rgb >> 8) << 8 | part(rgb);
            }
        }
        const auto props = D2D1::BitmapProperties1(D2D1_BITMAP_OPTIONS_NONE,
            D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED), 96.0f, 96.0f);
        if (FAILED(dc->CreateBitmap(D2D1::SizeU(w, h), px.data(), w * 4, props, &out))) out.Reset();
    };
    using Dot = std::pair<uint32_t, float>;
    picture(kDotTile, kDotTile, [](int x, int y) {
        return Dot{0xFFFFFF, x % kDotStep == kDotStep / 2 && y % kDotStep == kDotStep / 2 ? 0.14f : 0.0f};
    }, m_dots);
    constexpr int kGlow = 96, kLine = 256;
    picture(kGlow, kGlow, [](int x, int y) {  // brightest at the bottom left, gone at one side's length
        const float dx = (x + 0.5f) / kGlow, dy = 1.0f - (y + 0.5f) / kGlow;
        return Dot{0xFF6A1A, std::max(0.0f, 1.0f - std::sqrt(dx * dx + dy * dy))};
    }, m_emberGlow);
    picture(kLine, 1, [](int x, int) {  // nothing, orange at 35 %, pale in the middle, and back
        const float t = 1.0f - std::fabs((x + 0.5f) / kLine * 2.0f - 1.0f);  // 0 at the ends, 1 in the middle
        if (t < 0.7f) return Dot{0xFF6A1A, t / 0.7f};
        const float k = (t - 0.7f) / 0.3f;
        const auto mix = [k](int from, int to) { return static_cast<uint32_t>(from + (to - from) * k + 0.5f); };
        return Dot{0xFF0000u | mix(0x6A, 0xD2) << 8 | mix(0x1A, 0xA6), 1.0f};
    }, m_emberLine);
}

// Black, square, a thin line around; the large panels get the dots, a light in the corner and along the top
void UiRenderer::drawEmberPanel(ID2D1DeviceContext* dc, const D2D1_RECT_F& r, float alpha, uint32_t edge, float fade, bool marked) {
    m_brush->SetColor(rgba(0x0B101C, std::max(alpha, 0.96f) * fade));
    dc->FillRectangle(r, m_brush.Get());
    const float w = r.right - r.left, h = r.bottom - r.top;
    if (h > 160.0f) {
        if (m_dots) {
            constexpr float kTile = static_cast<float>(kDotTile);
            for (float y = 0.0f; y < h; y += kTile) {
                for (float x = 0.0f; x < w; x += kTile) {
                    const float tw = std::min(kTile, w - x), th = std::min(kTile, h - y);
                    dc->DrawBitmap(m_dots.Get(), D2D1::RectF(r.left + x, r.top + y, r.left + x + tw, r.top + y + th), fade,
                                   D2D1_BITMAP_INTERPOLATION_MODE_LINEAR, D2D1::RectF(0.0f, 0.0f, tw, th));
                }
            }
        }
        if (m_emberGlow) {
            dc->DrawBitmap(m_emberGlow.Get(), D2D1::RectF(r.left, r.bottom - std::min(h * 0.4f, 320.0f), r.left + w * 0.9f, r.bottom),
                           0.26f * fade, D2D1_BITMAP_INTERPOLATION_MODE_LINEAR);
        }
    }
    m_brush->SetColor(marked ? raw(edge, fade) : raw(0xFFFFFF, 0.16f * fade));
    dc->DrawRectangle(D2D1::RectF(r.left + 0.5f, r.top + 0.5f, r.right - 0.5f, r.bottom - 0.5f), m_brush.Get(), marked ? 1.5f : 1.0f);
    if (m_emberLine && h > 60.0f) {
        dc->DrawBitmap(m_emberLine.Get(), D2D1::RectF(r.left, r.top, r.right, r.top + 2.0f), fade, D2D1_BITMAP_INTERPOLATION_MODE_LINEAR);
    }
}

void UiRenderer::drawPanel(ID2D1DeviceContext* dc, const D2D1_RECT_F& r, float radius, float alpha, uint32_t border,
                           float fade, bool marked) {
    const D2D1_ROUNDED_RECT rr = round(r, radius);
    const uint32_t edge = themed(m_look, border);
    const auto grown = [&](float by, float dx, float dy) {
        return round(D2D1::RectF(r.left - by + dx, r.top - by + dy, r.right + by + dx, r.bottom + by + dy), radius + by);
    };
    if (m_look == UiLook::Arcade) {
        m_brush->SetColor(raw(0x10132B, 0.50f * fade));
        dc->FillRoundedRectangle(grown(2.0f, 5.0f, 5.0f), m_brush.Get());
        m_brush->SetColor(rgba(0x0B101C, std::max(alpha, 0.97f) * fade));
        dc->FillRoundedRectangle(rr, m_brush.Get());
        m_brush->SetColor(raw(0x10132B, fade));
        dc->DrawRoundedRectangle(grown(-1.5f, 0.0f, 0.0f), m_brush.Get(), 3.0f);
        m_brush->SetColor(raw(edge, fade));
        dc->DrawRoundedRectangle(grown(1.0f, 0.0f, 0.0f), m_brush.Get(), marked ? 3.0f : 2.0f);
        return;
    }
    if (m_look == UiLook::Stickers) {
        const std::pair<float, float> shadow[] = {{5.0f, 0.06f}, {3.5f, 0.08f}, {2.0f, 0.10f}};
        for (const auto& [by, dark] : shadow) {
            m_brush->SetColor(raw(0x000000, dark * fade));
            dc->FillRoundedRectangle(grown(by, 0.0f, 2.5f), m_brush.Get());
        }
        m_brush->SetColor(rgba(0x0B101C, std::max(alpha, 0.985f) * fade));
        dc->FillRoundedRectangle(rr, m_brush.Get());
        m_brush->SetColor(raw(marked ? edge : 0xFFFFFF, fade));
        dc->DrawRoundedRectangle(rr, m_brush.Get(), 3.4f);
        return;
    }
    if (m_look == UiLook::Ember) {
        drawEmberPanel(dc, r, alpha, edge, fade, marked);
        return;
    }
    drawGlow(dc, rr, edge, fade);
    m_brush->SetColor(rgba(0x0B101C, alpha * fade));
    dc->FillRoundedRectangle(rr, m_brush.Get());
    m_brush->SetColor(raw(edge, 0.92f * fade));
    dc->DrawRoundedRectangle(rr, m_brush.Get(), marked ? 2.2f : 1.5f);
}

// What a setting is on, or a count
void UiRenderer::drawValue(ID2D1DeviceContext* dc, const D2D1_RECT_F& r, const std::wstring& text, bool on) {
    const D2D1_ROUNDED_RECT rr = round(r, 5.0f);
    uint32_t fill = 0x15112A, ink = on ? 0xAEF6FF : 0xA79FC8;
    if (m_look == UiLook::Arcade) fill = on ? 0x1C7A45 : 0x363D73, ink = on ? 0xFFFFFF : 0xD4DAF5;
    if (m_look == UiLook::Stickers) fill = on ? 0x0B72A2 : 0xEAE2D2, ink = on ? 0xFFFFFF : 0x4A4C63;
    if (m_look == UiLook::Ember) fill = on ? 0x31190E : 0x0A0A0C, ink = on ? 0xFFB48A : 0x9D9BA2;  // orange at 16 %
    m_brush->SetColor(raw(fill));
    dc->FillRoundedRectangle(rr, m_brush.Get());
    if (m_look == UiLook::Arcade) {
        drawBevel(dc, r, on ? 0x7EE081 : 0x5862A8, 1.0f);
    } else if (m_look == UiLook::Neon) {
        if (on) drawGlow(dc, rr, 0x38E8FF, 0.45f);
        m_brush->SetColor(raw(on ? 0x38E8FF : 0x3A3360, on ? 0.85f : 1.0f));
        dc->DrawRoundedRectangle(rr, m_brush.Get(), 1.0f);
    } else if (m_look == UiLook::Ember) {
        m_brush->SetColor(raw(on ? 0xFF6A1A : 0x2D2D2F));
        dc->DrawRoundedRectangle(rr, m_brush.Get(), 1.0f);
    }
    m_brush->SetColor(raw(ink));
    dc->DrawText(text.c_str(), static_cast<UINT32>(text.size()), m_fontSmallCenter.Get(), r, m_brush.Get(), D2D1_DRAW_TEXT_OPTIONS_CLIP);
}

// The title of a group of settings; a click opens or closes it
void UiRenderer::drawSection(ID2D1DeviceContext* dc, const D2D1_RECT_F& r, const std::wstring& text, bool open, bool hovered) {
    const D2D1_ROUNDED_RECT rr = round(r, 6.0f);
    uint32_t fill = hovered ? 0x2A1F48 : 0x1B1530, ink = 0xFFD166;
    if (m_look == UiLook::Arcade) fill = hovered ? 0x2A3060 : 0x10132B, ink = 0x7FD4FF;
    if (m_look == UiLook::Stickers) fill = hovered ? 0xFFE58F : 0xFFD95A, ink = 0x2B2D42;
    if (m_look == UiLook::Ember) fill = hovered ? 0x1B1B1F : 0x111114, ink = 0xF2F0EC;
    m_brush->SetColor(raw(fill));
    dc->FillRoundedRectangle(rr, m_brush.Get());
    if (m_look == UiLook::Neon) {
        m_brush->SetColor(raw(ink, 0.55f));
        dc->DrawLine(D2D1::Point2F(r.left + 6.0f, r.bottom), D2D1::Point2F(r.right - 6.0f, r.bottom), m_brush.Get(), 1.0f);
    } else if (m_look == UiLook::Ember && open) {  // as the chosen entry of a side bar
        m_brush->SetColor(raw(0xFF6A1A));
        dc->FillRectangle(D2D1::RectF(r.left, r.top, r.left + 2.0f, r.bottom), m_brush.Get());
    }
    const std::wstring label = (open ? L"\x25BE  " : m_rtl ? L"\x25C2  " : L"\x25B8  ") + text;
    m_brush->SetColor(raw(ink));
    dc->DrawText(label.c_str(), static_cast<UINT32>(label.size()), m_fontBody.Get(),
                 D2D1::RectF(r.left + 12.0f, r.top, r.right - 8.0f, r.bottom), m_brush.Get(), D2D1_DRAW_TEXT_OPTIONS_CLIP);
}

// One button for each theme, with its own icons on it
void UiRenderer::drawThemeButtons(ID2D1DeviceContext* dc, OverlayAppState& st, IconAtlasManager& icons, float x0, float x1, float y) {
    const std::wstring title = tr(st, "ui.icon_style");
    m_brush->SetColor(rgba(0xC8D6EA, 1.0f));
    dc->DrawText(title.c_str(), static_cast<UINT32>(title.size()), m_fontSmall.Get(), D2D1::RectF(x0 + 2.0f, y, x1 - 60.0f, y + 18.0f), m_brush.Get());
    // This build, at the right of the same line: a picture of the settings says which one it is
    const std::string build = std::string("v") + kVersion;
    const std::wstring version(build.begin(), build.end());
    m_brush->SetColor(rgba(0x9BB0CE, 0.95f));
    m_fontSmall->SetTextAlignment(sideAlignment(DWRITE_TEXT_ALIGNMENT_TRAILING, m_rtl));
    dc->DrawText(version.c_str(), static_cast<UINT32>(version.size()), m_fontSmall.Get(), D2D1::RectF(x1 - 58.0f, y, x1 - 2.0f, y + 18.0f), m_brush.Get());
    m_fontSmall->SetTextAlignment(sideAlignment(DWRITE_TEXT_ALIGNMENT_LEADING, m_rtl));
    y += 21.0f;
    const char* names[] = {"icon_style.neon", "icon_style.arcade", "icon_style.stickers", "icon_style.ember"};
    const int samples[] = {29120, 29182, 29166};  // book, flamingo, weapon
    static_assert(std::size(names) == Config::kIconStyles);
    const float w = (x1 - x0 - 6.0f * (Config::kIconStyles - 1)) / Config::kIconStyles;
    for (int i = 0; i < Config::kIconStyles; ++i) {
        const float left = x0 + i * (w + 6.0f);
        const D2D1_RECT_F r = D2D1::RectF(left, y, left + w, y + 62.0f);
        const bool chosen = st.cfg.iconStyle == i;
        drawPillButton(dc, st, BTN_THEME_0 + i, r, L"", chosen, ptIn(r, st.mouseX, st.mouseY), 0xFF4DA6);
        icons.setAtlas(i);
        constexpr float kStep = 25.0f;
        float sx = left + w * 0.5f - kStep;
        for (int id : samples) {
            const auto it = st.data.mapgenie.catIdToIndex.find(id);
            if (it != st.data.mapgenie.catIdToIndex.end()) {
                renderMarkerIcon(dc, icons, MapSource::MapGenie, &st.data.mapgenie.categories[it->second], sx, y + 23.0f, 10.5f, false, false);
            }
            sx += kStep;
        }
        const std::wstring name = tr(st, names[i]);
        m_brush->SetColor(raw(buttonInk(m_look, chosen)));
        dc->DrawText(name.c_str(), static_cast<UINT32>(name.size()), m_fontBodyCenter.Get(),
                     D2D1::RectF(left + 2.0f, y + 40.0f, left + w - 2.0f, y + 60.0f), m_brush.Get(), D2D1_DRAW_TEXT_OPTIONS_CLIP);
    }
    icons.setAtlas(st.cfg.iconAtlas());
}

std::wstring UiRenderer::nativeMapBannerText(const OverlayAppState& st) {
    int coll = 0, total = 0;
    st.data.totalsFor(st.cfg.source, coll, total);

    const wchar_t* srcLbl = (st.cfg.source == MapSource::MapGenie)
        ? ((st.cfg.sourceChoice() && !st.cfg.isChinese()) ? L"MapGenie EN" : L"MapGenie")
        : (st.cfg.source == MapSource::Both
            ? tr(st, "ui.gamersky_mapgenie")
            : tr(st, "ui.gamersky_zh"));

    wchar_t buf[256];
    const wchar_t* visibility = st.cfg.overlayEnabled
        ? tr(st, "ui.on")
        : tr(st, "ui.hidden");
    std::swprintf(buf, 256, showDelayKeys(tr(st, "ui.leonida_overlay_ls_ls_zu_d"), true).c_str(),
                  srcLbl, visibility, st.visiblePins.size(), coll, total,
                  st.actionLabel(KeyAction::Menu).c_str(),
                  st.actionLabel(KeyAction::Overlay).c_str(), st.syncDelayMs());

    std::wstring banner(buf);
    if (st.hiddenByLimit) {
        const auto hidden = tr(st, "ui.pause_map_hidden") + std::wstring(L" (") + std::to_wstring(st.hiddenByLimit) + L")";
        // Keep the existing language files, including the Chinese unit inside the parentheses.
        const auto end = banner.find(L')', banner.find(L"(" + std::to_wstring(st.visiblePins.size())));
        if (end != std::wstring::npos) banner.insert(end + 1, L", " + hidden);
        else banner += L"  |  " + hidden;
    }
    return banner;
}

void UiRenderer::renderNativeMapBanner(ID2D1DeviceContext* dc, OverlayAppState& st) {
    const auto banner = nativeMapBannerText(st);
    float w = std::min(st.viewW - 60.0f, st.hiddenByLimit ? 980.0f : 820.0f);
    float x = (st.viewW - w) * 0.5f;
    float y = 14.0f;
    D2D1_RECT_F r = D2D1::RectF(x, y, x + w, y + 30.0f);
    drawPanel(dc, r, 15.0f, 0.84f, st.cfg.overlayEnabled ? 0x38E8FF : 0xFF6B6B);
    m_brush->SetColor(rgba(0xE8F3FF, 0.96f));
    dc->DrawText(banner.c_str(), static_cast<UINT32>(banner.size()), m_fontSmallCenter.Get(), r, m_brush.Get());
}

void UiRenderer::drawPillButton(ID2D1DeviceContext* dc, OverlayAppState& st, int btnId,
                                const D2D1_RECT_F& r, const std::wstring& label,
                                bool active, bool hovered, uint32_t accentRgb) {
    if (st.menuOpen) st.buttons.push_back({btnId, r});
    const D2D1_ROUNDED_RECT rr = round(r, 6.0f);
    const uint32_t accent = themed(m_look, accentRgb);
    if (m_look == UiLook::Arcade) {
        m_brush->SetColor(raw(active ? accent : hovered ? 0x4B559C : 0x363D73));
        dc->FillRoundedRectangle(rr, m_brush.Get());
        drawBevel(dc, r, active ? 0xFFFFFF : 0x7680C8, active ? 0.55f : 1.0f);
        if (hovered && active) {
            m_brush->SetColor(raw(0xFFFFFF, 0.18f));
            dc->FillRoundedRectangle(rr, m_brush.Get());
        }
    } else if (m_look == UiLook::Stickers) {
        m_brush->SetColor(raw(active ? accent : hovered ? 0xF9DF8E : 0xEAE2D2));
        dc->FillRoundedRectangle(rr, m_brush.Get());
        m_brush->SetColor(raw(active && hovered ? 0xF9DF8E : 0xFFFFFF));
        dc->DrawRoundedRectangle(rr, m_brush.Get(), 1.8f);
    } else if (m_look == UiLook::Ember) {
        const bool leave = accentRgb == 0xFF5E7E;  // close, cancel, delete: always red
        m_brush->SetColor(raw(hovered ? 0x1B1B1F : 0x0A0A0C));
        dc->FillRectangle(r, m_brush.Get());
        if (active) {
            m_brush->SetColor(raw(accent, hovered ? 0.26f : 0.16f));
            dc->FillRectangle(r, m_brush.Get());
        }
        m_brush->SetColor(active ? raw(accent) : leave ? raw(accent, hovered ? 0.9f : 0.45f) : raw(0xFFFFFF, hovered ? 0.32f : 0.14f));
        dc->DrawRectangle(D2D1::RectF(r.left + 0.5f, r.top + 0.5f, r.right - 0.5f, r.bottom - 0.5f), m_brush.Get(), 1.0f);
        m_brush->SetColor(raw(active ? paler(accent) : leave ? accent : 0xF2F0EC));
        dc->DrawText(label.c_str(), static_cast<UINT32>(label.size()), m_fontSmallCenter.Get(), r, m_brush.Get());
        return;
    } else {
        m_brush->SetColor(raw(hovered ? 0x2A1F48 : 0x15112A, 0.94f));
        dc->FillRoundedRectangle(rr, m_brush.Get());
        if (active) {
            m_brush->SetColor(raw(accent, hovered ? 0.30f : 0.18f));
            dc->FillRoundedRectangle(rr, m_brush.Get());
            drawGlow(dc, rr, accent);
        }
        m_brush->SetColor(active ? raw(accent, 0.95f) : raw(hovered ? 0x9B86E0 : 0x4A4370, 0.95f));
        dc->DrawRoundedRectangle(rr, m_brush.Get(), active ? 1.5f : 1.0f);
    }

    m_brush->SetColor(raw(buttonInk(m_look, active)));
    dc->DrawText(label.c_str(), static_cast<UINT32>(label.size()), m_fontSmallCenter.Get(), r, m_brush.Get());
}

// The user's own filter presets, three to a row, then the button that keeps the current filters.
// Returns the top of what comes next.
float UiRenderer::renderUserPresets(ID2D1DeviceContext* dc, OverlayAppState& st, float x0, float x1, float y) {
    constexpr float kH = 25.0f, kGap = 4.0f;
    if (st.presetNaming) {
        const D2D1_RECT_F field = D2D1::RectF(x0, y, x1 - 2.0f * (28.0f + kGap), y + kH);
        st.buttons.push_back({BTN_USER_PRESET_NAME, field});
        m_brush->SetColor(rgba(0x161E2F, 0.96f));
        dc->FillRoundedRectangle(round(field, 6.0f), m_brush.Get());
        m_brush->SetColor(rgba(0x38E8FF, 1.0f));
        dc->DrawRoundedRectangle(round(field, 6.0f), m_brush.Get(), 1.5f);
        const std::wstring text = st.presetName.empty() ? L"|  " + std::wstring(tr(st, "ui.preset_name_hint")) : st.presetName + L"|";
        m_brush->SetColor(st.presetName.empty() ? rgba(0x7084A6, 0.95f) : rgba(0xFFFFFF, 1.0f));
        dc->DrawText(text.c_str(), static_cast<UINT32>(text.size()), m_fontSmall.Get(),
                     D2D1::RectF(field.left + 9.0f, field.top, field.right - 6.0f, field.bottom), m_brush.Get());
        const D2D1_RECT_F ok = D2D1::RectF(field.right + kGap, y, field.right + kGap + 28.0f, y + kH);
        drawPillButton(dc, st, BTN_USER_PRESET_OK, ok, L"✓", !st.presetName.empty(), ptIn(ok, st.mouseX, st.mouseY), 0x38D9A9);
        const D2D1_RECT_F cancel = D2D1::RectF(x1 - 28.0f, y, x1, y + kH);
        drawPillButton(dc, st, BTN_USER_PRESET_CANCEL, cancel, L"✕", false, ptIn(cancel, st.mouseX, st.mouseY), 0xFF5E7E);
        return y + kH + kGap;
    }

    const int count = static_cast<int>(std::min(st.data.presets.size(), MapDataStore::kMaxPresets));
    const float w = (x1 - x0 - 2.0f * kGap) / 3.0f;
    for (int i = 0; i <= count; ++i) {
        const float left = x0 + (i % 3) * (w + kGap);
        const float top = y + (i / 3) * (kH + kGap);
        if (i == count) {  // alone on its row, the button has room for its full text
            const bool wide = i % 3 == 0;
            const D2D1_RECT_F r = D2D1::RectF(left, top, wide ? x1 : left + w, top + kH);
            drawPillButton(dc, st, BTN_USER_PRESET_ADD, r, tr(st, wide ? "ui.preset_add_long" : "ui.preset_add"),
                           false, ptIn(r, st.mouseX, st.mouseY), 0x38E8FF);
            break;
        }
        const D2D1_RECT_F r = D2D1::RectF(left, top, left + w, top + kH);
        const bool hovered = ptIn(r, st.mouseX, st.mouseY);
        if (st.presetDeleteArmed == i) {
            drawPillButton(dc, st, BTN_USER_PRESET_DEL_0 + i, r, tr(st, "ui.preset_delete"), true, hovered, 0xFF5E7E);
            continue;
        }
        if (hovered) {  // pushed first: it takes the click over the preset below it
            const D2D1_RECT_F x = D2D1::RectF(r.right - 22.0f, top, r.right, top + kH);
            st.buttons.push_back({BTN_USER_PRESET_DEL_0 + i, x});
        }
        drawPillButton(dc, st, BTN_USER_PRESET_0 + i, r, L"", st.data.presetShown(i), hovered, 0xC070FF);
        const std::wstring& name = st.data.presets[i].name;
        m_brush->SetColor(raw(buttonInk(m_look, st.data.presetShown(i))));
        dc->DrawText(name.c_str(), static_cast<UINT32>(name.size()), m_fontSmallCenter.Get(),
                     D2D1::RectF(r.left + 5.0f, r.top, r.right - (hovered ? 22.0f : 5.0f), r.bottom), m_brush.Get());
        if (hovered) {
            const bool onX = st.mouseX >= r.right - 22.0f;
            m_brush->SetColor(rgba(onX ? 0xFF5E7E : 0x8FA5C8, 1.0f));
            dc->DrawText(L"✕", 1, m_fontSmallCenter.Get(), D2D1::RectF(r.right - 22.0f, r.top, r.right, r.bottom), m_brush.Get());
        }
    }
    return y + (count / 3 + 1) * (kH + kGap);
}

// The setup guide: a card in the middle, one question per page.
void UiRenderer::renderSetup(ID2D1DeviceContext* dc, OverlayAppState& st, IconAtlasManager& icons) {
    const auto choices = setupChoices(st);
    const auto step = static_cast<SetupStep>(st.setupStep);
    const bool keys = step == SetupStep::Keys;
    const bool filter = step == SetupStep::Filter;  // many families, several ticked, and a name
    const int columns = choices.size() > 18 ? 3 : choices.size() > 4 ? 2 : 1;
    const int rows = keys ? 4 : static_cast<int>((choices.size() + columns - 1) / columns);
    constexpr float kW = 620.0f, kPad = 34.0f, kTop = 112.0f, kFoot = 92.0f;
    const float kRow = filter ? (rows > 9 ? 30.0f : 34.0f) : 42.0f, kGap = filter ? 6.0f : 9.0f;
    const float kTextH = filter ? 100.0f : 96.0f;
    const float h = std::min(st.viewH - 40.0f, kTop + kTextH + std::max(4, rows) * (kRow + kGap) + kFoot);
    const float left = (st.viewW - kW) * 0.5f, top = (st.viewH - h) * 0.5f;
    st.menuRect = D2D1::RectF(left, top, left + kW, top + h);
    st.listRect = D2D1::RectF(0.0f, 0.0f, 0.0f, 0.0f);

    const auto text = [&](const std::wstring& s, IDWriteTextFormat* font, const D2D1_RECT_F& r, uint32_t rgb, float a = 1.0f) {
        m_brush->SetColor(rgba(rgb, a));
        dc->DrawText(s.c_str(), static_cast<UINT32>(s.size()), font, r, m_brush.Get(), D2D1_DRAW_TEXT_OPTIONS_CLIP);
    };

    m_brush->SetColor(rgba(0x04060C, 0.55f));  // the map steps back
    dc->FillRectangle(D2D1::RectF(0.0f, 0.0f, st.viewW, st.viewH), m_brush.Get());
    drawPanel(dc, st.menuRect, 16.0f, 0.98f, 0xFF4DA6);

    const float x0 = left + kPad, x1 = left + kW - kPad;
    if (setupPageCount(st) > 1) {
        const int count = setupPageCount(st), shown = setupPageIndex(st);
        const float segment = (x1 - x0 - 44.0f - 6.0f * (count - 1)) / count;
        for (int i = 0; i < count; ++i) {
            const float sx = x0 + i * (segment + 6.0f);
            m_brush->SetColor(i <= shown ? rgba(0x38E8FF, 0.95f) : rgba(0x2B3850, 1.0f));
            dc->FillRoundedRectangle(round(D2D1::RectF(sx, top + 34.0f, sx + segment, top + 39.0f), 2.5f), m_brush.Get());
        }
    }
    const D2D1_RECT_F closeR = D2D1::RectF(x1 - 28.0f, top + 22.0f, x1, top + 50.0f);
    drawPillButton(dc, st, BTN_SETUP_CLOSE, closeR, L"✕", false, ptIn(closeR, st.mouseX, st.mouseY), 0xFF5E7E);

    const SetupPage page = setupPage(step, st.viseFound);
    text(tr(st, page.title), m_fontSetupTitle.Get(), D2D1::RectF(x0, top + 64.0f, x1, top + 100.0f), 0xFFFFFF);
    float y = top + kTop;
    text(tr(st, page.text), m_fontSetupText.Get(), D2D1::RectF(x0, y, x1, y + kTextH), 0xB9C8E0);
    if (filter) {
        text(tr(st, "setup.filter.label"), m_fontSetupChoice.Get(), D2D1::RectF(x0, y + 50.0f, x0 + 130.0f, y + 84.0f), 0xE8F2FF);
        const D2D1_RECT_F field = D2D1::RectF(x0 + 138.0f, y + 50.0f, x1, y + 84.0f);
        st.buttons.push_back({BTN_SETUP_NAME, field});
        m_brush->SetColor(rgba(0x161E2F, 1.0f));
        dc->FillRoundedRectangle(round(field, 6.0f), m_brush.Get());
        m_brush->SetColor(rgba(st.setupNaming || ptIn(field, st.mouseX, st.mouseY) ? 0x38E8FF : 0x4A5F86, 1.0f));
        dc->DrawRoundedRectangle(round(field, 6.0f), m_brush.Get(), st.setupNaming ? 1.8f : 1.2f);
        text(st.setupFilterName + (st.setupNaming ? L"|" : L""), m_fontSetupChoice.Get(),
             D2D1::RectF(field.left + 12.0f, field.top, field.right - 10.0f, field.bottom), 0xFFFFFF);
    }
    y += kTextH;

    if (keys) {
        const std::pair<KeyAction, const char*> lines[] = {
            {KeyAction::Menu, "setup.keys.menu"}, {KeyAction::Collect, "setup.keys.collect"},
            {KeyAction::Teleport, "setup.keys.teleport"}, {KeyAction::Overlay, "setup.keys.overlay"}};
        for (const auto& [key, what] : lines) {
            const D2D1_RECT_F k = D2D1::RectF(x0, y + 3.0f, x0 + 62.0f, y + kRow - 3.0f);
            m_brush->SetColor(rgba(0x1B2336, 1.0f));
            dc->FillRoundedRectangle(round(k, 7.0f), m_brush.Get());
            m_brush->SetColor(rgba(0x4A5F86, 1.0f));
            dc->DrawRoundedRectangle(round(k, 7.0f), m_brush.Get(), 1.2f);
            text(st.actionLabel(key), m_fontSetupButton.Get(), k, 0x38E8FF);
            text(tr(st, what), m_fontSetupText.Get(), D2D1::RectF(x0 + 78.0f, y + 10.0f, x1, y + kRow), 0xE8F2FF);
            y += kRow + kGap;
        }
    }
    const float columnW = (x1 - x0 - (columns - 1) * kGap) / columns;
    for (size_t i = 0; i < choices.size() && i <= BTN_SETUP_CHOICE_LAST - BTN_SETUP_CHOICE_0; ++i) {
        const float cx = x0 + (i % columns) * (columnW + kGap);
        const float cy = y + (i / columns) * (kRow + kGap);
        const D2D1_RECT_F r = D2D1::RectF(cx, cy, cx + columnW, cy + kRow);
        if (r.bottom > st.menuRect.bottom - kFoot + kGap) break;
        drawPillButton(dc, st, BTN_SETUP_CHOICE_0 + static_cast<int>(i), r, L"", choices[i].active,
                       ptIn(r, st.mouseX, st.mouseY), 0x38E8FF);
        const D2D1_COLOR_F ink = raw(buttonInk(m_look, choices[i].active));
        m_brush->SetColor(!choices[i].active ? rgba(0x5A6C8C, 1.0f) : m_look == UiLook::Neon || m_look == UiLook::Ember ? rgba(0x38E8FF, 1.0f) : ink);
        const D2D1_POINT_2F at = D2D1::Point2F(cx + (filter ? 18.0f : 23.0f), cy + kRow * 0.5f);
        if (filter) {  // a box: several can be ticked
            const D2D1_ROUNDED_RECT box = round(D2D1::RectF(at.x - 7.5f, at.y - 7.5f, at.x + 7.5f, at.y + 7.5f), 3.0f);
            dc->DrawRoundedRectangle(box, m_brush.Get(), 1.6f);
            if (choices[i].active) {
                dc->FillRoundedRectangle(box, m_brush.Get());
                m_brush->SetColor(m_look == UiLook::Neon || m_look == UiLook::Ember ? rgba(0x0B101C, 1.0f) : rgba(0x38E8FF, 1.0f));
                dc->DrawLine(D2D1::Point2F(at.x - 4.0f, at.y), D2D1::Point2F(at.x - 1.0f, at.y + 3.2f), m_brush.Get(), 2.2f);
                dc->DrawLine(D2D1::Point2F(at.x - 1.0f, at.y + 3.2f), D2D1::Point2F(at.x + 4.4f, at.y - 3.6f), m_brush.Get(), 2.2f);
            }
        } else {
            dc->DrawEllipse(D2D1::Ellipse(at, 8.0f, 8.0f), m_brush.Get(), 1.8f);
            if (choices[i].active) dc->FillEllipse(D2D1::Ellipse(at, 4.2f, 4.2f), m_brush.Get());
        }
        m_brush->SetColor(ink);
        dc->DrawText(choices[i].label.c_str(), static_cast<UINT32>(choices[i].label.size()), (filter ? m_fontBody : m_fontSetupChoice).Get(),
                     D2D1::RectF(cx + (filter ? 34.0f : 44.0f), cy, r.right - (filter ? 6.0f : 12.0f), r.bottom), m_brush.Get(),
                     D2D1_DRAW_TEXT_OPTIONS_CLIP);
        if (step == SetupStep::Style) {  // what each style looks like
            icons.setAtlas(static_cast<int>(i));
            const int samples[] = {29120, 29182, 29166, 29022, 29019, 29052, 29036};  // book, flamingo, weapon, bank, jump, food, bus
            float sx = r.right - 24.0f;
            for (int n = static_cast<int>(std::size(samples)) - 1; n >= 0; --n) {
                const auto it = st.data.mapgenie.catIdToIndex.find(samples[n]);
                if (it == st.data.mapgenie.catIdToIndex.end()) continue;
                renderMarkerIcon(dc, icons, MapSource::MapGenie, &st.data.mapgenie.categories[it->second], sx, cy + kRow * 0.5f,
                                 14.0f, false, false);
                sx -= 40.0f;
            }
        }
    }
    icons.setAtlas(st.cfg.iconAtlas());

    const float by = st.menuRect.bottom - 64.0f;
    const auto button = [&](int id, const D2D1_RECT_F& r, const std::wstring& label, bool main) {
        drawPillButton(dc, st, id, r, L"", main, ptIn(r, st.mouseX, st.mouseY), 0xFF4DA6);
        m_brush->SetColor(raw(buttonInk(m_look, main)));
        dc->DrawText(label.c_str(), static_cast<UINT32>(label.size()), m_fontSetupButton.Get(), r, m_brush.Get(), D2D1_DRAW_TEXT_OPTIONS_CLIP);
    };
    if (setupHasPrevious(st)) {
        button(BTN_SETUP_BACK, D2D1::RectF(x0, by, x0 + 140.0f, by + 38.0f), tr(st, "setup.back"), false);
    }
    button(BTN_SETUP_NEXT, D2D1::RectF(x1 - 180.0f, by, x1, by + 38.0f),
           tr(st, !setupAtEnd(st) ? "setup.next" : st.setupUpdatesOnly || st.setupMinimapOnly ? "setup.ok" : "setup.start"), true);
}

void UiRenderer::renderControlMenu(ID2D1DeviceContext* dc, OverlayAppState& st, IconAtlasManager& icons,
                                   const PlayerTelemetry& tel) {
    // Another page, or the menu opened again: its figures grow for a moment
    const int page = static_cast<int>(st.activeTab) * 100 + (st.activeTab == MenuTab::Badges ? st.badgeFamily : st.progressMine ? 2 : st.progressByDistrict ? 1 : 0);
    if (page != m_page) {
        m_page = page;
        m_pageSince = st.animTime;
    }
    const float t = std::clamp(static_cast<float>((st.animTime - m_pageSince) / 0.55), 0.0f, 1.0f);
    m_grown = m_motion ? 1.0f - (1.0f - t) * (1.0f - t) * (1.0f - t) : 1.0f;
    float op = st.cfg.menuOpacity;
    float panelW = std::clamp(st.viewW * 0.35f, 330.0f, 480.0f);
    float marginX = 20.0f;
    float marginY = 54.0f;
    st.menuRect = D2D1::RectF(marginX, marginY, marginX + panelW, st.viewH - 26.0f);

    drawPanel(dc, st.menuRect, 12.0f, 0.95f * op, 0xFF4DA6);

    float x0 = st.menuRect.left + 12.0f;
    float x1 = st.menuRect.right - 12.0f;
    float y = st.menuRect.top + 12.0f;

    if (!st.newerVersion.empty()) {  // above the panel, until the player has it
        const D2D1_RECT_F up = D2D1::RectF(st.menuRect.left, 18.0f, st.menuRect.right, 46.0f);
        m_brush->SetColor(rgba(0x0B101C, 0.97f));  // the pill alone lets the pins through
        dc->FillRoundedRectangle(round(up, 6.0f), m_brush.Get());
        drawPillButton(dc, st, BTN_OPEN_RELEASE_PAGE, up,
                       tr(st, "update.available") + st.newerVersion + L"  ·  " + tr(st, "update.open"),
                       true, ptIn(up, st.mouseX, st.mouseY), 0x38D9A9);
    }

    // Header: Title, language selector and close button
    std::wstring titleStr = tr(st, "ui.leonida_overlay");
    m_brush->SetColor(rgba(m_look == UiLook::Neon ? 0x38E8FF : m_look == UiLook::Ember ? 0xFFFFFF : 0xFF4DA6, 1.0f));
    dc->DrawText(titleStr.c_str(), static_cast<UINT32>(titleStr.size()), m_fontTitle.Get(),
                 D2D1::RectF(x0, y, x1 - 76.0f, y + 24.0f), m_brush.Get());

    D2D1_RECT_F langR = D2D1::RectF(x1 - 74.0f, y, x1 - 30.0f, y + 24.0f);
    drawPillButton(dc, st, BTN_LANG_TOGGLE, langR, languageShortLabel(st.texts).c_str(), true,
                   ptIn(langR, st.mouseX, st.mouseY), 0x38E8FF);

    D2D1_RECT_F closeR = D2D1::RectF(x1 - 26.0f, y, x1, y + 24.0f);
    drawPillButton(dc, st, BTN_CLOSE_MENU, closeR, L"✕", false, ptIn(closeR, st.mouseX, st.mouseY), 0xFF5E7E);
    y += 26.0f;

    // Live sync status subline
    std::wstring syncText = st.nativeMap.active
        ? tr(st, "ui.synced_to_native_map")
            + std::to_wstring(st.visiblePins.size())
            + tr(st, "ui.pins_visible")
        : tr(st, st.unsupportedGame ? "game.unsupported" : "ui.open_world_map_hint");
    m_brush->SetColor(st.nativeMap.active ? rgba(0x38D9A9, 0.96f) : rgba(0x9BB0CE, 0.90f));
    dc->DrawText(syncText.c_str(), static_cast<UINT32>(syncText.size()), m_fontSmall.Get(),
                 D2D1::RectF(x0, y, x1, y + 18.0f), m_brush.Get());
    y += 24.0f;

    renderMenuTabs(dc, st, icons, x0, x1, y);

    const auto searchBox = [&] {
        // Search box
        D2D1_RECT_F sr = D2D1::RectF(x0, y, x1 - (st.activeTab == MenuTab::Search ? 28.0f : 0.0f), y + 30.0f);
        st.buttons.push_back({BTN_SEARCH_BOX, sr});
        m_brush->SetColor(rgba(0x161E2F, 0.96f));
        dc->FillRoundedRectangle(round(sr, 6.0f), m_brush.Get());
        m_brush->SetColor(st.searchFocused ? rgba(0x38E8FF, 1.0f) : rgba(0x2F3F5E, 1.0f));
        dc->DrawRoundedRectangle(round(sr, 6.0f), m_brush.Get(), st.searchFocused ? 1.5f : 1.0f);

        std::wstring disp = st.searchW.empty()
            ? (st.searchFocused ? L"|" : tr(st, "ui.search_markers_categories_or_click"))
            : (st.searchFocused ? (st.searchW + L"|") : st.searchW);
        m_brush->SetColor(st.searchW.empty() ? rgba(0x7084A6, 0.95f) : rgba(0xFFFFFF, 1.0f));
        dc->DrawText(disp.c_str(), static_cast<UINT32>(disp.size()), m_fontBody.Get(),
                     D2D1::RectF(sr.left + 9.0f, sr.top, sr.right - 8.0f, sr.bottom), m_brush.Get());
        if (st.activeTab == MenuTab::Search) {
            D2D1_RECT_F clr = D2D1::RectF(x1 - 24.0f, y + 2.0f, x1, y + 28.0f);
            drawPillButton(dc, st, BTN_SEARCH_CLEAR, clr, L"✕", false, ptIn(clr, st.mouseX, st.mouseY), 0xFF5E7E);
        }
        y += 36.0f;
    };

    // Tab-specific top controls
    if (st.activeTab == MenuTab::Badges) {
        renderBadgesHead(dc, st, icons, x0, x1, y);
    } else if (st.activeTab == MenuTab::Filters) {
        searchBox();
        // Groups of buttons, each under its title
        const auto heading = [&](const char* key) {
            const std::wstring text = tr(st, key);
            m_brush->SetColor(rgba(0xC8D6EA, 1.0f));
            dc->DrawText(text.c_str(), static_cast<UINT32>(text.size()), m_fontSmall.Get(),
                         D2D1::RectF(x0 + 2.0f, y, x1, y + 17.0f), m_brush.Get(), D2D1_DRAW_TEXT_OPTIONS_CLIP);
            y += 19.0f;
        };
        if (st.cfg.sourceChoice()) {
            heading("ui.filters.source");
            float sw = (x1 - x0 - 10.0f) / 3.0f;
            auto sbtn = [&](int idx, int id, const std::wstring& lbl, MapSource s, uint32_t acc) {
                D2D1_RECT_F r = D2D1::RectF(x0 + idx * (sw + 5.0f), y, x0 + idx * (sw + 5.0f) + sw, y + 26.0f);
                drawPillButton(dc, st, id, r, lbl, st.cfg.source == s, ptIn(r, st.mouseX, st.mouseY), acc);
            };
            sbtn(0, BTN_SRC_GAMERSKY, tr(st, "ui.gamersky"), MapSource::Gamersky, 0xFF4DA6);
            sbtn(1, BTN_SRC_MAPGENIE, L"MapGenie",                        MapSource::MapGenie, 0x38E8FF);
            sbtn(2, BTN_SRC_BOTH,     tr(st, "ui.merged"),  MapSource::Both,     0xC070FF);
            y += 34.0f;
        }

        heading("ui.filters.quick");
        float pw = (x1 - x0 - 12.0f) / 4.0f;
        auto pbtn = [&](int idx, int id, const std::wstring& lbl, bool act, uint32_t acc) {
            D2D1_RECT_F r = D2D1::RectF(x0 + idx * (pw + 4.0f), y, x0 + idx * (pw + 4.0f) + pw, y + 25.0f);
            drawPillButton(dc, st, id, r, lbl, act, ptIn(r, st.mouseX, st.mouseY), acc);
        };
        pbtn(0, BTN_PRESET_CORE,    tr(st, "ui.core"), false, 0xFF4DA6);
        pbtn(1, BTN_PRESET_PROGRESS, tr(st, "ui.progress"), st.progressFilterShown(), 0x38D9A9);
        pbtn(2, BTN_PRESET_ALL,     tr(st, "ui.all"),     false, 0x38D9A9);
        pbtn(3, BTN_PRESET_NONE,    tr(st, "ui.none"),     false, 0xFF6B6B);
        y += 29.0f;
        {
            const D2D1_RECT_F r = D2D1::RectF(x0, y, x1, y + 25.0f);
            drawPillButton(dc, st, BTN_HIDE_COLLECTED, r, tr(st, "ui.only_missing"), st.cfg.hideCollected, ptIn(r, st.mouseX, st.mouseY), 0xFFAA3B);
        }
        y += 30.0f;
        heading("ui.filters.mine");
        y = renderUserPresets(dc, st, x0, x1, y) + 3.0f;
    } else if (st.activeTab == MenuTab::Search) {
        searchBox();

        // Quick tags row
        float tw = (x1 - x0 - 16.0f) / 5.0f;
        for (int i = 0; i < 5; ++i) {
            D2D1_RECT_F r = D2D1::RectF(x0 + i * (tw + 4.0f), y, x0 + i * (tw + 4.0f) + tw, y + 24.0f);
            drawPillButton(dc, st, BTN_QUICK_TAG_0 + i, r, st.quickTagLabel(i), st.searchW == st.quickTagTerm(i),
                           ptIn(r, st.mouseX, st.mouseY), 0x38E8FF);
        }
        y += 30.0f;
    } else if (st.activeTab == MenuTab::Progress) {
        // The game's own figure, then how to read the lines
        const float total = st.gameProgress.total;
        const std::wstring big = percentText(st, total, 1);
        m_brush->SetColor(rgba(0x38D9A9, 1.0f));
        dc->DrawText(big.c_str(), static_cast<UINT32>(big.size()), m_fontTitle.Get(),
                     D2D1::RectF(x0, y, x0 + 78.0f, y + 24.0f), m_brush.Get());
        const std::wstring about = tr(st, st.gameProgress.known() ? "progress.from_game" : st.unsupportedGame ? "progress.unsupported" : "progress.unknown");
        m_brush->SetColor(rgba(0xC8D6EA, 0.95f));
        dc->DrawText(about.c_str(), static_cast<UINT32>(about.size()), m_fontSmall.Get(),
                     D2D1::RectF(x0 + 80.0f, y, x1, y + 24.0f), m_brush.Get());
        y += 27.0f;
        const D2D1_RECT_F bar = D2D1::RectF(x0, y, x1, y + 6.0f);
        m_brush->SetColor(rgba(0x1B2336, 1.0f));
        dc->FillRoundedRectangle(round(bar, 3.0f), m_brush.Get());
        if (total > 0.0f) {
            m_brush->SetColor(rgba(0x38D9A9, 1.0f));
            dc->FillRoundedRectangle(round(D2D1::RectF(x0, y, x0 + std::max(6.0f, (x1 - x0) * total / 100.0f), y + 6.0f), 3.0f), m_brush.Get());
        }
        y += 11.0f;
        const bool byDistrict = st.progressByDistrict && st.districtsAvailable();
        {
            const float half = (x1 - x0 - 10.0f) / 3.0f;
            const auto view = [&](float left, int id, const char* key, bool on) {
                const D2D1_RECT_F r = D2D1::RectF(left, y, left + half, y + 25.0f);
                drawPillButton(dc, st, id, r, tr(st, key), on, ptIn(r, st.mouseX, st.mouseY), 0x38E8FF);
            };
            view(x0, BTN_PROGRESS_GOALS, "progress.by_goal", !st.progressByDistrict && !st.progressMine);
            if (!st.data.districts.empty()) view(x0 + half + 5.0f, BTN_PROGRESS_DISTRICTS, "progress.by_district", st.progressByDistrict && !st.progressMine);
            view(x0 + 2.0f * (half + 5.0f), BTN_PROGRESS_MINE, "progress.mine", st.progressMine);
            y += 31.0f;
        }
        if (byDistrict && st.data.districtFilter >= 0) {
            const D2D1_RECT_F r = D2D1::RectF(x0, y, x1, y + 25.0f);
            drawPillButton(dc, st, BTN_DISTRICT_TOUR, r,
                           tr(st, "ui.district_tour") + std::wstring(colonSep(st)) + st.data.districts[st.data.districtFilter].displayName(), false,
                           ptIn(r, st.mouseX, st.mouseY), 0x9B7BFF);
            y += 31.0f;
        }
        const std::wstring legend = tr(st, st.progressMine ? (st.board.stats.any() ? "stats.legend" : st.unsupportedGame ? "progress.unsupported" : "progress.unknown")
                                           : st.focusActive() ? "progress.legend_focus"
                                           : byDistrict ? "progress.legend_district"
                                           : st.progressByDistrict ? "input.progress_needs_mapgenie" : "progress.legend");
        m_brush->SetColor(st.focusActive() ? rgba(0xFFAA3B, 1.0f) : rgba(0x9BB0CE, 0.95f));
        dc->DrawText(legend.c_str(), static_cast<UINT32>(legend.size()), m_fontSmall.Get(),
                     D2D1::RectF(x0, y, x1, y + 18.0f), m_brush.Get());
        y += 23.0f;
    }

    if (st.activeTab == MenuTab::Settings) {  // always in sight, whatever is open below
        drawThemeButtons(dc, st, icons, x0, x1, y);
        y += 92.0f;
    }

    // Bottom footer hints inside menu panel
    float footerH = 44.0f;
    D2D1_RECT_F footR = D2D1::RectF(st.menuRect.left + 10.0f, st.menuRect.bottom - footerH,
                                    st.menuRect.right - 10.0f, st.menuRect.bottom - 6.0f);

    // Scrollable main list region
    st.rebuildMenuRows(tel);
    const auto districtCounts = st.activeTab == MenuTab::Progress && st.progressByDistrict && !st.progressMine
        ? st.districtCounts() : std::vector<OverlayAppState::DistrictCount>{};
    st.listRect = D2D1::RectF(st.menuRect.left + 6.0f, y, st.menuRect.right - 6.0f, footR.top - 6.0f);
    float listH = std::max(1.0f, st.listRect.bottom - st.listRect.top);
    const float totalH = st.menuRows.empty() ? 0.0f : st.menuRows.back().y + st.menuRows.back().h;
    st.listMaxScroll = std::max(0.0f, totalH - listH);
    st.listScroll = std::clamp(st.listScroll, 0.0f, st.listMaxScroll);

    dc->PushAxisAlignedClip(st.listRect, D2D1_ANTIALIAS_MODE_ALIASED);

    const std::wstring chevron = figure(L"›");  // else turned round with the text
    for (int i = 0; i < static_cast<int>(st.menuRows.size()); ++i) {
        const auto& row = st.menuRows[i];
        float ry0 = st.listRect.top + row.y - st.listScroll;
        if (ry0 + row.h < st.listRect.top) continue;
        if (ry0 > st.listRect.bottom) break;
        D2D1_RECT_F rr = D2D1::RectF(st.listRect.left + 4.0f, ry0 + 1.0f,
                                     st.listRect.right - 8.0f, ry0 + row.h - 2.0f);
        if (row.kind >= MenuListRow::Kind::Title) {  // the pages' own rows
            renderMenuRow(dc, st, icons, tel, row, rr);
            continue;
        }

        bool hovered = ptIn(rr, st.mouseX, st.mouseY) && ptIn(st.listRect, st.mouseX, st.mouseY);

        if (row.kind == MenuListRow::Kind::Section) {
            const char* sections[] = {"ui.section.most", "ui.section.look", "ui.section.map", "ui.section.keys", "ui.section.sync", "ui.section.advanced"};
            drawSection(dc, rr, tr(st, sections[row.groupIdx]), st.settingsOpen[row.groupIdx], hovered);
            continue;
        }

        if (hovered) {
            m_brush->SetColor(rgba(0x1C2840, 0.94f));
            dc->FillRoundedRectangle(round(rr, 5.0f), m_brush.Get());
        } else if (row.kind == MenuListRow::Kind::Group || row.kind == MenuListRow::Kind::SettingItem ||
                   row.kind == MenuListRow::Kind::ProgressGroup) {
            m_brush->SetColor(rgba(0x131B2C, 0.85f));
            dc->FillRoundedRectangle(round(rr, 5.0f), m_brush.Get());
        }

        if (row.kind == MenuListRow::Kind::Group) {
            const auto& ds = st.data.datasetFor(row.source);
            const auto& g = ds.groups[row.groupIdx];
            int enabledCats = 0;
            for (int ci : g.categoryIndices) if (ds.categories[ci].enabled) ++enabledCats;

            m_brush->SetColor(raw(g.rgb, 0.95f));
            dc->FillRectangle(D2D1::RectF(rr.left + 3.0f, rr.top + 5.0f, rr.left + 6.0f, rr.bottom - 5.0f), m_brush.Get());

            std::wstring label = (g.expanded ? L"▾ " : m_rtl ? L"◂ " : L"▸ ") + g.displayName();
            if (st.cfg.source == MapSource::Both) {
                label += (row.source == MapSource::Gamersky) ? tr(st, "ui.gs") : L" [MG]";
            }
            m_brush->SetColor(rgba(0xEDF5FF, 1.0f));
            dc->DrawText(label.c_str(), static_cast<UINT32>(label.size()), m_fontBody.Get(),
                         D2D1::RectF(rr.left + 12.0f, rr.top, rr.right - 68.0f, rr.bottom), m_brush.Get());

            wchar_t cnt[32];
            std::swprintf(cnt, 32, L"%d/%zu", enabledCats, g.categoryIndices.size());
            D2D1_RECT_F br = D2D1::RectF(rr.right - 58.0f, rr.top + 4.0f, rr.right - 6.0f, rr.bottom - 4.0f);
            drawValue(dc, br, cnt, enabledCats > 0);
        } else if (row.kind == MenuListRow::Kind::Category) {
            const auto& ds = st.data.datasetFor(row.source);
            const auto& c = ds.categories[row.catIdx];
            D2D1_RECT_F cb = D2D1::RectF(rr.left + 16.0f, rr.top + 7.5f, rr.left + 29.0f, rr.top + 20.5f);
            if (c.enabled) {
                m_brush->SetColor(m_look == UiLook::Ember ? raw(0xFF6A1A) : raw(c.rgb, 0.95f));
                dc->FillRoundedRectangle(round(cb, 3.0f), m_brush.Get());
                m_brush->SetColor(rgba(0x090D16, 1.0f));
                dc->DrawLine(D2D1::Point2F(cb.left + 2.5f, cb.top + 6.5f), D2D1::Point2F(cb.left + 5.2f, cb.top + 9.5f), m_brush.Get(), 1.8f);
                dc->DrawLine(D2D1::Point2F(cb.left + 5.2f, cb.top + 9.5f), D2D1::Point2F(cb.left + 10.2f, cb.top + 3.2f), m_brush.Get(), 1.8f);
            } else {
                m_brush->SetColor(rgba(0x475A7B, 0.90f));
                dc->DrawRoundedRectangle(round(cb, 3.0f), m_brush.Get(), 1.2f);
            }

            renderMarkerIcon(dc, icons, row.source, &c, rr.left + 44.0f, (rr.top + rr.bottom) * 0.5f,
                             8.0f, false, false, c.enabled ? 1.0f : 0.45f);
            m_brush->SetColor(c.enabled ? rgba(0xE8F1FF, 1.0f) : rgba(0x7C8CA8, 0.92f));
            const auto& categoryName = c.displayName();
            dc->DrawText(categoryName.c_str(), static_cast<UINT32>(categoryName.size()), m_fontSmall.Get(),
                         D2D1::RectF(rr.left + 58.0f, rr.top, rr.right - 58.0f, rr.bottom), m_brush.Get());

            wchar_t cnt[32];
            std::swprintf(cnt, 32, L"%d/%d", c.collectedCount, c.totalCount);
            m_brush->SetColor(c.collectedCount == c.totalCount && c.totalCount > 0 ? rgba(0x38D9A9, 1.0f) : rgba(0x8CA0C2, 0.92f));
            dc->DrawText(cnt, static_cast<UINT32>(std::wcslen(cnt)), m_fontSmallCenter.Get(),
                         D2D1::RectF(rr.right - 56.0f, rr.top, rr.right - 4.0f, rr.bottom), m_brush.Get());
        } else if (row.kind == MenuListRow::Kind::SearchResult) {
            if (const Marker* m = st.data.getMarker(row.markerRef)) {
                const Category* cat = st.data.getCategory(row.markerRef);
                bool coll = m->collectedCached;
                renderMarkerIcon(dc, icons, row.source, cat, rr.left + 18.0f, (rr.top + rr.bottom) * 0.5f,
                                 8.0f, coll, row.markerRef == st.pinnedMarker);
                m_brush->SetColor(coll ? rgba(0x7D92A8, 0.85f) : rgba(0xFFFFFF, 1.0f));
                const auto& title = m->displayTitle();
                dc->DrawText(title.c_str(), static_cast<UINT32>(title.size()), m_fontSmall.Get(),
                             D2D1::RectF(rr.left + 32.0f, rr.top, rr.right - 58.0f, rr.bottom), m_brush.Get());
                if (tel.valid) {
                    double wx = 0, wy = 0;
                    st.markerWorldPos(*m, wx, wy);
                    const std::wstring dstr = figure(formatDist(distanceMeters(tel.wx, tel.wy, wx, wy)));
                    m_brush->SetColor(rgba(0x38E8FF, 0.92f));
                    dc->DrawText(dstr.c_str(), static_cast<UINT32>(dstr.size()), m_fontSmallCenter.Get(),
                                 D2D1::RectF(rr.right - 58.0f, rr.top, rr.right - 4.0f, rr.bottom), m_brush.Get());
                }
            }
        } else if (row.kind == MenuListRow::Kind::ProgressGroup) {
            const char* keys[] = {"progress.group.0", "progress.group.1", "progress.group.2"};
            const uint32_t colors[] = {0xFF4DA6, 0x38E8FF, 0xFFAA3B};
            m_brush->SetColor(rgba(colors[row.progressIdx], 0.95f));
            dc->FillRectangle(D2D1::RectF(rr.left + 3.0f, rr.top + 5.0f, rr.left + 6.0f, rr.bottom - 5.0f), m_brush.Get());
            const std::wstring name = tr(st, keys[row.progressIdx]);
            m_brush->SetColor(rgba(0xEDF5FF, 1.0f));
            dc->DrawText(name.c_str(), static_cast<UINT32>(name.size()), m_fontBody.Get(),
                         D2D1::RectF(rr.left + 12.0f, rr.top, rr.right - 68.0f, rr.bottom), m_brush.Get());
            const std::wstring share = percentText(st, groupShare(st.gameProgress, row.progressIdx), 0);
            m_brush->SetColor(rgba(0xC8D6EA, 1.0f));
            dc->DrawText(share.c_str(), static_cast<UINT32>(share.size()), m_fontSmallCenter.Get(),
                         D2D1::RectF(rr.right - 62.0f, rr.top, rr.right - 4.0f, rr.bottom), m_brush.Get());
        } else if (row.kind == MenuListRow::Kind::ProgressItem) {
            const auto& line = progressLines()[row.progressIdx];
            const float share = st.gameProgress.share[row.progressIdx];
            const int count = progressCount(line, share);
            const bool done = share >= 99.999f;
            const bool focused = st.progressFocus == row.progressIdx;
            if (focused) {
                m_brush->SetColor(rgba(0xFFAA3B, 0.20f));
                dc->FillRoundedRectangle(round(rr, 5.0f), m_brush.Get());
                m_brush->SetColor(rgba(0xFFAA3B, 0.95f));
                dc->DrawRoundedRectangle(round(rr, 5.0f), m_brush.Get(), 1.2f);
            }
            const bool dollars = line.unit == ProgressUnit::Dollars;
            const float valueW = dollars ? 124.0f : 66.0f;
            const std::wstring name = tr(st, line.textKey);
            m_brush->SetColor(done ? rgba(0x38D9A9, 1.0f) : rgba(0xE8F1FF, 1.0f));
            dc->DrawText(name.c_str(), static_cast<UINT32>(name.size()), m_fontSmall.Get(),
                         D2D1::RectF(rr.left + 12.0f, rr.top, rr.right - valueW - (line.comparable ? 42.0f : 2.0f), rr.bottom - 3.0f), m_brush.Get());

            const auto ours = st.progressMarkers(line);
            if (ours.total > 0 && st.cfg.source != MapSource::Gamersky) {  // a click shows its markers
                m_brush->SetColor(focused ? rgba(0xFFAA3B, 1.0f) : rgba(0x38E8FF, 0.9f));
                dc->DrawText(chevron.c_str(), static_cast<UINT32>(chevron.size()), m_fontBody.Get(), D2D1::RectF(rr.left + 3.0f, rr.top, rr.left + 12.0f, rr.bottom - 5.0f), m_brush.Get());
            }
            if (line.comparable && ours.total > 0) {  // ticked on the map; orange when the game has more
                const std::wstring ticked = L"✓" + std::to_wstring(ours.collected);
                m_brush->SetColor(count > ours.collected ? rgba(0xFFAA3B, 1.0f) : rgba(0x7C8CA8, 0.95f));
                dc->DrawText(ticked.c_str(), static_cast<UINT32>(ticked.size()), m_fontSmallCenter.Get(),
                             D2D1::RectF(rr.right - valueW - 40.0f, rr.top, rr.right - valueW, rr.bottom - 3.0f), m_brush.Get());
            }
            std::wstring value = L"?";
            const bool comma = !decimalComma(st);
            if (line.unit == ProgressUnit::Percent) value = percentText(st, share, 0);
            else if (count >= 0) value = groupedNumber(count, comma) + L"/" + groupedNumber(line.goal, comma) + (dollars ? L" $" : L"");
            m_brush->SetColor(done ? rgba(0x38D9A9, 1.0f) : rgba(0xC8D6EA, 1.0f));
            dc->DrawText(value.c_str(), static_cast<UINT32>(value.size()), m_fontSmallCenter.Get(),
                         D2D1::RectF(rr.right - valueW, rr.top, rr.right - 2.0f, rr.bottom - 3.0f), m_brush.Get());

            const float barL = rr.left + 12.0f, barR = rr.right - 8.0f;
            m_brush->SetColor(rgba(0x24314A, 1.0f));
            dc->FillRectangle(D2D1::RectF(barL, rr.bottom - 4.0f, barR, rr.bottom - 2.0f), m_brush.Get());
            if (share > 0.0f) {
                m_brush->SetColor(done ? rgba(0x38D9A9, 1.0f) : rgba(0x38E8FF, 0.85f));
                dc->FillRectangle(D2D1::RectF(barL, rr.bottom - 4.0f, barL + (barR - barL) * share / 100.0f, rr.bottom - 2.0f), m_brush.Get());
            }
        } else if (row.kind == MenuListRow::Kind::District) {
            const auto count = districtCounts[row.progressIdx];
            const bool done = count.left == 0;
            const bool focused = st.data.districtFilter == row.progressIdx;
            if (focused) {
                m_brush->SetColor(rgba(0xFFAA3B, 0.20f));
                dc->FillRoundedRectangle(round(rr, 5.0f), m_brush.Get());
                m_brush->SetColor(rgba(0xFFAA3B, 0.95f));
                dc->DrawRoundedRectangle(round(rr, 5.0f), m_brush.Get(), 1.2f);
            }
            if (!done) {  // a click shows what is left
                m_brush->SetColor(focused ? rgba(0xFFAA3B, 1.0f) : rgba(0x38E8FF, 0.9f));
                dc->DrawText(chevron.c_str(), static_cast<UINT32>(chevron.size()), m_fontBody.Get(), D2D1::RectF(rr.left + 3.0f, rr.top, rr.left + 12.0f, rr.bottom - 5.0f), m_brush.Get());
            }
            const std::wstring& name = st.data.districts[row.progressIdx].displayName();
            m_brush->SetColor(done ? rgba(0x38D9A9, 1.0f) : rgba(0xE8F1FF, 1.0f));
            dc->DrawText(name.c_str(), static_cast<UINT32>(name.size()), m_fontSmall.Get(),
                         D2D1::RectF(rr.left + 12.0f, rr.top, rr.right - 142.0f, rr.bottom - 3.0f), m_brush.Get());
            const std::wstring share = percentText(st, static_cast<float>(count.percent()), 0);
            dc->DrawText(share.c_str(), static_cast<UINT32>(share.size()), m_fontSmallCenter.Get(),
                         D2D1::RectF(rr.right - 142.0f, rr.top, rr.right - 92.0f, rr.bottom - 3.0f), m_brush.Get());
            wchar_t left[64] = L"✓";
            if (!done) std::swprintf(left, 64, tr(st, "progress.left_d"), count.left);
            m_brush->SetColor(done ? rgba(0x38D9A9, 1.0f) : rgba(0xC8D6EA, 1.0f));
            dc->DrawText(left, static_cast<UINT32>(std::wcslen(left)), m_fontSmallCenter.Get(),
                         D2D1::RectF(rr.right - 92.0f, rr.top, rr.right - 2.0f, rr.bottom - 3.0f), m_brush.Get());
            const float barL = rr.left + 12.0f, barR = rr.right - 8.0f;
            m_brush->SetColor(rgba(0x24314A, 1.0f));
            dc->FillRectangle(D2D1::RectF(barL, rr.bottom - 4.0f, barR, rr.bottom - 2.0f), m_brush.Get());
            m_brush->SetColor(done ? rgba(0x38D9A9, 1.0f) : rgba(0x38E8FF, 0.85f));
            dc->FillRectangle(D2D1::RectF(barL, rr.bottom - 4.0f, barL + (barR - barL) * static_cast<float>(count.percent()) / 100.0f,
                                          rr.bottom - 2.0f), m_brush.Get());
        } else if (row.kind == MenuListRow::Kind::SettingItem) {
            std::wstring name, val;
            bool on = false;
            int minusBtnId = BTN_NONE;
            int plusBtnId = BTN_NONE;
            float valueW = 66.0f;
            wchar_t vbuf[64];
            if (const int a = row.settingId - SET_KEY_0; a >= 0 && a < kKeyActions) {
                const char* names[] = {"ui.key_menu", "ui.key_overlay", "ui.key_collect", "ui.key_teleport", "ui.key_source",
                                       "ui.key_route", "ui.key_photo", "ui.key_hide_found"};
                static_assert(std::size(names) == kKeyActions, "a name for each key");
                const auto action = static_cast<KeyAction>(a);
                name = tr(st, names[a]);
                on = st.keyCapture == a;
                val = on ? tr(st, "ui.key_wait") : st.actionLabel(action);
                valueW = 100.0f;
            }
            if (const int c = row.settingId - SET_RESTORE_COPY_0; c >= 0 && c < static_cast<int>(st.progressCopies.size())) {
                const auto& copy = st.progressCopies[c];
                name = L"    " + copyLabel(tr(st, copy.beforeRestore() ? "ui.restore_before" : "ui.restore_day"), tr(st, "ui.restore_months"), copy.stamp);
                const int count = static_cast<int>(copy.collected.size());
                const int gap = count - static_cast<int>(st.data.progress.collected.size());
                on = st.restoreArmed == c;
                if (on) val = tr(st, "ui.restore_ask");
                else if (!copy.readable) val = tr(st, "ui.restore_bad");
                else if (st.isCurrentProgress(copy)) val = tr(st, "ui.restore_same");
                else {
                    if (gap == 0) std::swprintf(vbuf, 64, L"%d", count);
                    else std::swprintf(vbuf, 64, L"%d  (%lc%d)", count, static_cast<wint_t>(gap > 0 ? L'+' : L'−'), std::abs(gap));
                    val = vbuf;
                }
                valueW = 92.0f;
            }
            switch (row.settingId) {
                case SET_RESTORE:
                    name = (st.restoreOpen ? L"▾ " : m_rtl ? L"◂ " : L"▸ ") + std::wstring(tr(st, "ui.restore"));
                    on = st.restoreOpen;
                    std::swprintf(vbuf, 64, L"%d ✓", static_cast<int>(st.data.progress.collected.size()));
                    val = vbuf; break;
                case SET_UI_LANGUAGE:
                    name = tr(st, "ui.language"); on = true;
                    val = st.texts.displayName().c_str(); break;
                case SET_OVERLAY_ENABLED:
                    name = tr(st, "ui.native_map_marker_overlay");
                    on = st.cfg.overlayEnabled; val = on ? tr(st, "ui.on_2") : tr(st, "ui.off"); break;
                case SET_PAUSE_MAP_RENDERER:
                    name = tr(st, "ui.pause_map_markers");
                    on = st.cfg.nativeMapPins;
                    val = tr(st, on ? "ui.pause_map_markers.game" : "ui.pause_map_markers.overlay");
                    break;
                case SET_PAUSE_MAP_OVERFLOW:
                    name = tr(st, "ui.pause_map_overflow");
                    on = st.cfg.overlayOverflow;
                    val = tr(st, on ? "ui.pause_map_markers.overlay" : "ui.pause_map_overflow.hide");
                    break;
                case SET_DETAIL_ON_HOVER:
                    name = tr(st, "ui.show_detail_card_on_hover");
                    on = st.cfg.showDetailOnHover; val = on ? tr(st, "ui.on_2") : tr(st, "ui.off"); break;
                case SET_MINIMAP_MODE: {
                    name = tr(st, "ui.minimap_mode");
                    const char* keys[] = {st.viseFound ? "ui.minimap_mode.game_vise" : "ui.minimap_mode.game",
                                          "ui.minimap_mode.mod", "ui.minimap_mode.off"};
                    on = st.cfg.minimapMode != MinimapMode::Off;
                    val = tr(st, keys[static_cast<int>(st.cfg.minimapMode)]);
                    break;
                }
                case SET_MINIMAP_SIZE:
                    name = tr(st, "ui.minimap_size");
                    on = st.cfg.minimapSize == MinimapSize::Large;
                    val = tr(st, on ? "ui.minimap_size.large" : "ui.minimap_size.normal");
                    break;
                case SET_SHOW_DISTRICTS:
                    name = tr(st, "ui.show_districts");
                    on = st.cfg.showDistricts; val = on ? tr(st, "ui.on_2") : tr(st, "ui.off"); break;
                case SET_SEARCH_CIRCLE:
                    name = tr(st, "ui.search_circle");
                    on = st.cfg.searchCircleM > 0;
                    if (on) val = formatMetersValue(st, st.cfg.searchCircleM);
                    else val = tr(st, "ui.search_circle.exact");
                    break;
                case SET_PIN_REST:
                    name = tr(st, "ui.pin_rest");
                    on = st.cfg.pinRestSec > 0.0f;
                    if (on) val = figure(formatSecondsValue(st, st.cfg.pinRestSec));
                    else val = tr(st, "ui.off");
                    break;
                case SET_HIDE_COLLECTED:
                    name = tr(st, "ui.hide_collected_markers");
                    on = st.cfg.hideCollected; val = on ? tr(st, "ui.on_2") : tr(st, "ui.off"); break;
                case SET_SHOW_BANNER:
                    name = tr(st, "ui.top_status_banner_on_map");
                    on = st.cfg.showMapBanner; val = on ? tr(st, "ui.on_2") : tr(st, "ui.off"); break;
                case SET_SHOW_TRACKER:
                    name = tr(st, "ui.collection_tracker_on_map");
                    on = st.cfg.showTracker; val = on ? tr(st, "ui.on_2") : tr(st, "ui.off"); break;
                case SET_GAME_SYNC:
                    name = tr(st, "ui.sync_collected_items_from_game");
                    on = st.cfg.gameSync; val = on ? tr(st, "ui.on_2") : tr(st, "ui.off"); break;
                case SET_UPDATE_CHECK:
                    name = tr(st, "ui.update_check");
                    on = st.cfg.updateCheck == 1; val = on ? tr(st, "ui.on_2") : tr(st, "ui.off"); break;
                case SET_PAD_MENU:
                    name = tr(st, "ui.pad_menu");
                    on = st.cfg.padMenu;
                    val = on ? padComboLabel(st.cfg.padMenuCombo) : tr(st, "ui.off");
                    break;
                case SET_RESYNC:
                    name = tr(st, "ui.resync");
                    on = st.resyncArmed || st.resyncWaiting;
                    val = st.resyncWaiting ? tr(st, "ui.resync_wait") : st.resyncArmed ? tr(st, "ui.resync_ask") : L"";
                    valueW = 92.0f; break;
                case SET_KEYS_RESET:
                    name = tr(st, "ui.keys_reset");
                    on = false; val = tr(st, "ui.reset"); break;
                case SET_SETUP_GUIDE:
                    name = tr(st, "ui.setup_guide");
                    on = false; val = tr(st, "ui.open"); break;
                case SET_SURVEYS:
                    name = tr(st, "ui.surveys");
                    on = st.cfg.surveys; val = on ? tr(st, "ui.on_2") : tr(st, "ui.off"); break;
                case SET_BADGE_NOTICE:
                    name = tr(st, "ui.badge_notice");
                    on = st.cfg.badgeNotice; val = on ? tr(st, "ui.on_2") : tr(st, "ui.off"); break;
                case SET_COLLECT_SOUND:
                    name = tr(st, "ui.collect_sound");
                    on = st.cfg.collectSound; val = on ? tr(st, "ui.on_2") : tr(st, "ui.off"); break;
                case SET_MINIMAP_BLIPS:
                    name = tr(st, "ui.minimap_blips_nearest_uncollected");
                    on = st.cfg.minimapBlips > 0;
                    if (on) { std::swprintf(vbuf, 64, L"%d", st.cfg.minimapBlips); val = vbuf; }
                    else val = tr(st, "ui.off");
                    break;
                case SET_TRACKER_CORNER: {
                    name = tr(st, "ui.collection_tracker_position"); on = true;
                    const char* cornerKeys[] = {"tracker.corner.0", "tracker.corner.1", "tracker.corner.2", "tracker.corner.3"};
                    const int corner = std::clamp(st.cfg.trackerCorner, 0, 3);
                    val = (st.cfg.trackerX >= 0.0f && st.cfg.trackerY >= 0.0f)
                        ? tr(st, "ui.custom")
                        : tr(st, cornerKeys[corner]);
                    break;
                }
                case SET_SHOW_NEARBY_HUD:
                    name = tr(st, "ui.nearby_collectibles_hud");
                    on = st.cfg.showNearbyHud; val = on ? tr(st, "ui.on_2") : tr(st, "ui.off"); break;
                case SET_AUTO_SYNC:
                    name = tr(st, "ui.auto_sync_delay");
                    on = st.cfg.autoSync; val = on ? tr(st, "ui.on_2") : tr(st, "ui.off"); break;
                case SET_SYNC_DELAY_PLUS:
                    name = showDelayKeys(tr(st, "ui.motion_sync_delay"));
                    on = (st.syncDelayMs() != 0);
                    minusBtnId = SET_SYNC_DELAY_MINUS; plusBtnId = SET_SYNC_DELAY_PLUS;
                    std::swprintf(vbuf, 64, L"%dms", st.syncDelayMs()); val = figure(vbuf); break;
                case SET_UI_SCALE:
                    name = tr(st, "ui.ui_scale"); on = true;
                    std::swprintf(vbuf, 64, L"%.0f%%", st.cfg.uiScale * 100.0f); val = vbuf; break;
                case SET_ICON_SET: {
                    const char* sets[Config::kIconSets] = {"icon_set.theme", "icon_set.game", "icon_set.dots", "icon_set.dark"};
                    name = tr(st, "ui.icon_set");
                    on = st.cfg.iconSet != 0;
                    val = tr(st, sets[std::clamp(st.cfg.iconSet, 0, Config::kIconSets - 1)]);
                    break;
                }
                case SET_ICON_SCALE:
                    name = tr(st, "ui.marker_icon_scale"); on = true;
                    std::swprintf(vbuf, 64, L"%.2fx", st.cfg.iconScale); val = vbuf; break;
                case SET_OVERLAY_OPACITY:
                    name = tr(st, "ui.marker_opacity"); on = true;
                    std::swprintf(vbuf, 64, L"%.0f%%", st.cfg.overlayOpacity * 100.0f); val = vbuf; break;
                case SET_OFFSET_X_PLUS:
                    name = tr(st, "ui.world_x_offset_10m"); on = (st.cfg.offsetWx != 0.0);
                    minusBtnId = SET_OFFSET_X_MINUS; plusBtnId = SET_OFFSET_X_PLUS;
                    std::swprintf(vbuf, 64, L"%+.0fm", st.cfg.offsetWx); val = figure(vbuf); break;
                case SET_OFFSET_Y_PLUS:
                    name = tr(st, "ui.world_y_offset_10m"); on = (st.cfg.offsetWy != 0.0);
                    minusBtnId = SET_OFFSET_Y_MINUS; plusBtnId = SET_OFFSET_Y_PLUS;
                    std::swprintf(vbuf, 64, L"%+.0fm", st.cfg.offsetWy); val = figure(vbuf); break;
                case SET_OFFSET_RESET:
                    name = tr(st, "ui.reset_offset_sync_delay");
                    on = false; val = tr(st, "ui.reset"); break;
                default: break;
            }

            if (row.settingId == SET_RESTORE_NOTE) {
                name = tr(st, "ui.restore_note");
                m_brush->SetColor(rgba(0x8FA5C8, 1.0f));
                dc->DrawText(name.c_str(), static_cast<UINT32>(name.size()), m_fontSmall.Get(),
                             D2D1::RectF(rr.left + 12.0f, rr.top, rr.right - 6.0f, rr.bottom), m_brush.Get());
            } else if (minusBtnId != BTN_NONE && plusBtnId != BTN_NONE) {
                m_brush->SetColor(rgba(0xE8F2FF, 1.0f));
                dc->DrawText(name.c_str(), static_cast<UINT32>(name.size()), m_fontSmall.Get(),
                             D2D1::RectF(rr.left + 12.0f, rr.top, rr.right - 118.0f, rr.bottom), m_brush.Get());

                D2D1_RECT_F mr = D2D1::RectF(rr.right - 114.0f, rr.top + 3.0f, rr.right - 90.0f, rr.bottom - 3.0f);
                D2D1_RECT_F vr = D2D1::RectF(rr.right - 88.0f,  rr.top + 3.0f, rr.right - 32.0f, rr.bottom - 3.0f);
                D2D1_RECT_F pr = D2D1::RectF(rr.right - 30.0f,  rr.top + 3.0f, rr.right - 6.0f,  rr.bottom - 3.0f);
                bool rowVisible = (rr.top >= st.listRect.top - 1.0f && rr.bottom <= st.listRect.bottom + 1.0f);
                if (rowVisible) {
                    drawPillButton(dc, st, minusBtnId, mr, L"−", false, ptIn(mr, st.mouseX, st.mouseY), 0x38E8FF);
                    drawPillButton(dc, st, plusBtnId,  pr, L"+", false, ptIn(pr, st.mouseX, st.mouseY), 0x38E8FF);
                }
                drawValue(dc, vr, val, on);
            } else {
                m_brush->SetColor(rgba(0xE8F2FF, 1.0f));
                dc->DrawText(name.c_str(), static_cast<UINT32>(name.size()), m_fontSmall.Get(),
                             D2D1::RectF(rr.left + 12.0f, rr.top, rr.right - valueW - 12.0f, rr.bottom), m_brush.Get());

                D2D1_RECT_F vr = D2D1::RectF(rr.right - 6.0f - valueW, rr.top + 4.0f, rr.right - 6.0f, rr.bottom - 4.0f);
                drawValue(dc, vr, val, on);
            }
        }
    }

    // Scrollbar thumb
    if (st.listMaxScroll > 1.0f) {
        float thumbH = std::max(26.0f, listH * (listH / totalH));
        float thumbY = st.listRect.top + (st.listScroll / st.listMaxScroll) * (listH - thumbH);
        m_brush->SetColor(rgba(0x38E8FF, 0.45f));
        dc->FillRoundedRectangle(round(D2D1::RectF(st.listRect.right - 5.0f, thumbY, st.listRect.right - 1.0f, thumbY + thumbH), 2.0f), m_brush.Get());
    }
    dc->PopAxisAlignedClip();

    // Menu Footer: Keyboard & Mouse prompt summary
    m_brush->SetColor(rgba(0x24314A, 1.0f));
    dc->DrawLine(D2D1::Point2F(st.menuRect.left + 10.0f, footR.top),
                 D2D1::Point2F(st.menuRect.right - 10.0f, footR.top), m_brush.Get(), 1.0f);
    std::wstring footTxt = st.keyCapture >= 0 ? std::wstring(tr(st, "ui.key_footer"))
        : st.restoreOpen && st.activeTab == MenuTab::Settings ? std::wstring(tr(st, "ui.restore_footer"))
        : showDelayKeys(tr(st, "ui.click_map_to_return_tab_source"));
    m_brush->SetColor(rgba(0x8FA5C8, 0.95f));
    dc->DrawText(footTxt.c_str(), static_cast<UINT32>(footTxt.size()), m_fontSmallCenter.Get(), footR, m_brush.Get());
}

// The picture chosen, in 16:9 at that place; the menu open, what can be done with it
float UiRenderer::cardPhoto(ID2D1DeviceContext* dc, OverlayAppState& st, float x0, float x1, float y, float h) {
    const D2D1_RECT_F r = D2D1::RectF(x0, y, x1, y + h);
    m_brush->SetColor(rgba(0x162033, 0.90f));
    dc->FillRectangle(r, m_brush.Get());
    const std::string& name = st.card.photos[static_cast<size_t>(st.card.index)];
    m_photo.want(st.cardPhotoFile(name));
    const auto picture = m_photo.current();
    if (picture && picture != m_photoOf) {
        m_photoBitmap.Reset();
        const D2D1_BITMAP_PROPERTIES1 props = D2D1::BitmapProperties1(
            D2D1_BITMAP_OPTIONS_NONE, D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED), 96.0f, 96.0f);
        if (SUCCEEDED(dc->CreateBitmap(D2D1::SizeU(static_cast<UINT32>(picture->w), static_cast<UINT32>(picture->h)), picture->bgra.data(),
                                       static_cast<UINT32>(picture->w) * 4, props, &m_photoBitmap))) m_photoOf = picture;
    }
    if (picture && m_photoBitmap && picture == m_photoOf) {
        // The middle of it in the frame's shape
        const float pw = static_cast<float>(picture->w), ph = static_cast<float>(picture->h);
        const float shape = (x1 - x0) / h;
        const float w = std::min(pw, ph * shape), t = std::min(ph, pw / shape);
        const D2D1_RECT_F from = D2D1::RectF((pw - w) * 0.5f, (ph - t) * 0.5f, (pw + w) * 0.5f, (ph + t) * 0.5f);
        dc->DrawBitmap(m_photoBitmap.Get(), r, 1.0f, D2D1_BITMAP_INTERPOLATION_MODE_LINEAR, from);
    } else {
        m_photoMissing = true;
        if (m_photo.failed()) st.badPhotos.insert(name);  // the next one, or none, at the next picture
    }
    if (!st.menuOpen) return h;
    const int count = static_cast<int>(st.card.photos.size());
    const auto pill = [&](int id, float left, float top, float width, const std::wstring& label, bool on, uint32_t colour) {
        const D2D1_RECT_F b = D2D1::RectF(left, top, left + width, top + 24.0f);
        drawPillButton(dc, st, id, b, label, on, ptIn(b, st.mouseX, st.mouseY), colour);
    };
    if (count > 1) {
        pill(BTN_PHOTO_PREV, x0 + 6.0f, y + 6.0f, 26.0f, figure(L"‹"), false, 0x38E8FF);
        pill(BTN_PHOTO_NEXT, x1 - 32.0f, y + 6.0f, 26.0f, figure(L"›"), false, 0x38E8FF);
        const D2D1_RECT_F n = D2D1::RectF((x0 + x1) * 0.5f - 26.0f, y + 6.0f, (x0 + x1) * 0.5f + 26.0f, y + 24.0f);
        m_brush->SetColor(raw(0x000000, 0.55f));
        dc->FillRectangle(n, m_brush.Get());
        const std::wstring of = std::to_wstring(st.card.index + 1) + L"/" + std::to_wstring(count);
        m_brush->SetColor(raw(0xFFFFFF, 0.95f));
        dc->DrawText(of.c_str(), static_cast<UINT32>(of.size()), m_fontSmallCenter.Get(), n, m_brush.Get());
        if (st.card.index > 0) pill(BTN_PHOTO_MAIN, x0 + 6.0f, y + h - 30.0f, 96.0f, tr(st, "ui.photo_main"), false, 0x38D9A9);
    }
    if (st.card.shipped) return h;
    if (!st.shareName().empty()) {
        pill(BTN_PHOTO_SHARE, (x0 + x1) * 0.5f - 48.0f, y + h - 30.0f, 96.0f, tr(st, "ui.photo_share"), false, 0x38E8FF);
    }
    pill(BTN_PHOTO_DELETE, x1 - 102.0f, y + h - 30.0f, 96.0f, tr(st, !st.card.deleteArmed.empty() ? "ui.photo_sure" : "ui.photo_delete"),
         !st.card.deleteArmed.empty(), 0xFF5E7E);
    return h;
}

// The note being written, with its caret
void UiRenderer::renderNoteBox(ID2D1DeviceContext* dc, OverlayAppState& st, const D2D1_RECT_F& box) {
    st.buttons.push_back({BTN_NOTE_BOX, box});
    m_brush->SetColor(rgba(0x161E2F, 0.96f));
    dc->FillRectangle(box, m_brush.Get());
    m_brush->SetColor(rgba(0x38E8FF, 1.0f));
    dc->DrawRectangle(box, m_brush.Get(), 1.2f);
    const D2D1_RECT_F in = D2D1::RectF(box.left + 8.0f, box.top + 6.0f, box.right - 8.0f, box.bottom - 20.0f);
    const std::wstring& text = st.note.text();
    const std::wstring size = std::to_wstring(text.size()) + L"/" + std::to_wstring(TextBox::kMax);
    m_brush->SetColor(rgba(0x7083A3, 0.95f));
    dc->DrawText(size.c_str(), static_cast<UINT32>(size.size()), m_fontSmall.Get(),
                 D2D1::RectF(box.right - 74.0f, box.bottom - 18.0f, box.right - 4.0f, box.bottom - 2.0f), m_brush.Get());
    dc->PushAxisAlignedClip(in, D2D1_ANTIALIAS_MODE_ALIASED);
    m_brush->SetColor(rgba(0xDCE8F8, 0.96f));
    const bool caretOn = std::fmod(st.animTime, 1.0) < 0.6;
#ifdef _MSC_VER
    Microsoft::WRL::ComPtr<IDWriteTextLayout> layout;
    if (SUCCEEDED(m_dwrite->CreateTextLayout(text.c_str(), static_cast<UINT32>(text.size()), m_fontDesc.Get(), in.right - in.left, 20000.0f, &layout))) {
        const auto caretFrom = [&](float x, float y) {
            BOOL trailing = FALSE, inside = FALSE;
            DWRITE_HIT_TEST_METRICS hit{};
            layout->HitTestPoint(x, y, &trailing, &inside, &hit);
            return static_cast<size_t>(hit.textPosition) + (trailing ? hit.length : 0);
        };
        if (std::exchange(st.noteClicked, false)) st.note.caretAt(caretFrom(st.noteClickX - in.left, st.noteClickY - in.top + st.noteScroll));
        float cx = 0.0f, cy = 0.0f;
        DWRITE_HIT_TEST_METRICS at{};
        layout->HitTestTextPosition(static_cast<UINT32>(st.note.caret()), FALSE, &cx, &cy, &at);
        const float line = at.height > 0.0f ? at.height : 16.0f;
        DWRITE_TEXT_METRICS all{};
        layout->GetMetrics(&all);
        st.noteAbove = cy < line * 0.5f ? 0 : caretFrom(cx, cy - line * 0.5f);
        st.noteBelow = cy + line * 1.5f > all.height ? text.size() : caretFrom(cx, cy + line * 1.5f);
        st.noteLines = true;
        const float shown = in.bottom - in.top;
        st.noteScroll = std::max(0.0f, std::clamp(st.noteScroll, cy + line - shown, cy));
        dc->DrawTextLayout(D2D1::Point2F(in.left, in.top - st.noteScroll), layout.Get(), m_brush.Get());
        if (caretOn) {
            m_brush->SetColor(rgba(0x38E8FF, 1.0f));
            const float x = in.left + cx, y = in.top + cy - st.noteScroll;
            dc->FillRectangle(D2D1::RectF(x, y, x + 1.6f, y + line), m_brush.Get());
        }
    }
#else
    std::wstring shown = text;
    shown.insert(st.note.caret(), caretOn ? L"|" : L" ");
    dc->DrawText(shown.c_str(), static_cast<UINT32>(shown.size()), m_fontDesc.Get(), in, m_brush.Get());
    st.noteClicked = false;
#endif
    dc->PopAxisAlignedClip();
}

float UiRenderer::textHeight(const std::wstring& text, IDWriteTextFormat* font, float width) const {
#ifdef _MSC_VER
    Microsoft::WRL::ComPtr<IDWriteTextLayout> layout;
    DWRITE_TEXT_METRICS all{};
    if (SUCCEEDED(m_dwrite->CreateTextLayout(text.c_str(), static_cast<UINT32>(text.size()), font, width, 20000.0f, &layout)) &&
        SUCCEEDED(layout->GetMetrics(&all))) return all.height;
#endif
    // No measure on PengVIn: the lines counted, on the long side (m_fontDesc)
    (void)font;
    const size_t perLine = static_cast<size_t>(std::max(8.0f, width / 6.6f));
    size_t lines = 0;
    for (size_t at = 0; at <= text.size();) {
        const size_t end = std::min(text.find(L'\n', at), text.size());
        lines += 1 + (end - at) / perLine;
        at = end + 1;
    }
    return static_cast<float>(lines) * 17.0f;
}

void UiRenderer::renderDetailCard(ID2D1DeviceContext* dc, OverlayAppState& st, IconAtlasManager& icons,
                                  const PlayerTelemetry& tel) {
    MarkerRef ref = st.activeDetailMarker();
    const Marker* m = st.data.getMarker(ref);
    if (!m) return;
    const Category* cat = st.data.getCategory(ref);
    bool coll = m->collectedCached;
    bool isPinned = (ref == st.pinnedMarker);

    float cardW = std::clamp(st.viewW * 0.21f, 320.0f, 390.0f);
    const bool vague = st.data.vague(*m);
    const bool writing = st.menuOpen && st.noteEditing && st.noteKey == m->progressKey;
    st.refreshCard(*m);
    const bool hasPhoto = !vague && !writing && !st.card.photos.empty();
    const float room = st.viewH - 58.0f - 12.0f;
    const bool low = room < 444.0f;  // a low screen: without the row that aligns the map, seldom used
    const size_t translated = m->translatedPart();  // two names: the English one under the other, or it would be cut
    const float header = (translated ? 113.0f : 96.0f) + (m->closedNow ? 18.0f : 0.0f);
    const float bottomReserved = !st.menuOpen ? 34.0f : writing ? 76.0f : low ? 112.0f : 144.0f;
    float photoH = hasPhoto ? std::floor((cardW - 28.0f) * 9.0f / 16.0f) : 0.0f;
    float cardH = !st.menuOpen ? (hasPhoto ? 270.0f : 310.0f) : low ? std::min(412.0f, room) : hasPhoto ? 384.0f : 444.0f;
    if (hasPhoto) {
        // A low screen: the text gives way first, down to a few lines, then the picture
        const float least = header + bottomReserved + 64.0f;
        photoH = std::min(photoH, std::max(0.0f, room - least - 8.0f));
        cardH = std::min(cardH + photoH + 8.0f, std::max(cardH, room));
    }
    // The card grows with its text, then widens: over the game's map the wheel zooms, the rest could not be read
    const auto& description = m->displayDescription();
    const std::wstring body = description.empty() ? tr(st, "ui.no_extra_guide_text_for_this") : description;
    float bodyH = 0.0f;
    bool grown = false;
    if (!writing && !vague) {
        const float around = header + bottomReserved + (photoH >= 60.0f ? photoH + 8.0f : 0.0f) + (m->wnoteOwn.empty() ? 0.0f : 18.0f) + 4.0f;
        const float most = std::max(cardH, room);
        bodyH = textHeight(body, m_fontDesc.Get(), cardW - 28.0f);
        if (around + bodyH > most) {
            cardW = std::max(cardW, std::min(560.0f, st.viewW * 0.36f));
            bodyH = textHeight(body, m_fontDesc.Get(), cardW - 28.0f);
        }
        const float wanted = std::clamp(around + bodyH, cardH, most);
        grown = wanted > cardH;
        cardH = wanted;
    }
    st.detailRect = D2D1::RectF(st.viewW - cardW - 22.0f, 58.0f, st.viewW - 22.0f, 58.0f + cardH);
    // Keep the card beside the collection tracker instead of on top of it.
    const auto& tk = st.trackerRect;
    if (tk.right > tk.left && tk.left < st.detailRect.right && tk.right > st.detailRect.left &&
        tk.top < st.detailRect.bottom && tk.bottom > st.detailRect.top) {
        const float right = tk.left - 10.0f;
        st.detailRect.left = right - cardW;
        st.detailRect.right = right;
    }
    // A tall card over the marker pointed at: on the other side
    if (grown && !st.menuOpen && ptIn(st.detailRect, st.mouseX, st.mouseY)) {
        const bool trackerThere = tk.right > tk.left && tk.left < cardW + 22.0f && tk.top < st.detailRect.bottom && tk.bottom > st.detailRect.top;
        st.detailRect.left = trackerThere ? tk.right + 10.0f : 22.0f;
        st.detailRect.right = st.detailRect.left + cardW;
    }
    st.detailMaxScroll = 0.0f;

    drawPanel(dc, st.detailRect, 10.0f, 0.94f, cat ? cat->rgb : 0x38E8FF);

    float x0 = st.detailRect.left + 14.0f;
    float x1 = st.detailRect.right - 14.0f;
    float y = st.detailRect.top + 14.0f;

    renderMarkerIcon(dc, icons, ref.source, cat, x0 + 13.0f, y + 16.0f, 12.5f, coll, false);

    std::wstring srcTag = (ref.source == MapSource::Gamersky) ? tr(st, "ui.gamersky_2") : L"MapGenie";
    if (isPinned) srcTag += tr(st, "ui.pinned");
    std::wstring catLine = srcTag + (cat ? (L"  ·  " + cat->displayName()) : L"");
    if (cat && cat->totalCount > 0) {
        catLine += L"  ·  " + std::to_wstring(cat->collectedCount) + L"/" + std::to_wstring(cat->totalCount);
    }
    m_brush->SetColor(raw(m_look == UiLook::Ember ? 0xFFB48A : inkOn(m_look, cat ? cat->rgb : 0x38E8FF)));
    dc->DrawText(catLine.c_str(), static_cast<UINT32>(catLine.size()), m_fontSmall.Get(),
                 D2D1::RectF(x0 + 34.0f, y, x1 - 28.0f, y + 16.0f), m_brush.Get());

    if (st.menuOpen && isPinned) {
        D2D1_RECT_F cr = D2D1::RectF(x1 - 24.0f, y - 2.0f, x1, y + 20.0f);
        drawPillButton(dc, st, BTN_DETAIL_UNPIN, cr, L"✕", false, ptIn(cr, st.mouseX, st.mouseY), 0xFF5E7E);
    }

    m_brush->SetColor(rgba(0xFFFFFF, 1.0f));
    const auto& title = m->displayTitle();
    dc->DrawText(title.c_str(), static_cast<UINT32>(translated ? translated : title.size()), m_fontTitle.Get(),
                 D2D1::RectF(x0 + 34.0f, y + 16.0f, x1 - 24.0f, y + 38.0f), m_brush.Get());
    if (translated) {
        m_brush->SetColor(rgba(0xC8D6EA, 1.0f));
        dc->DrawText(m->wtitle.c_str(), static_cast<UINT32>(m->wtitle.size()), m_fontSmall.Get(),
                     D2D1::RectF(x0 + 34.0f, y + 40.0f, x1, y + 56.0f), m_brush.Get());
        y += 17.0f;
    }
    y += 44.0f;

    double wx = 0, wy = 0;
    st.markerWorldPos(*m, wx, wy);
    wchar_t meta[128];
    const wchar_t* status = coll ? tr(st, "ui.collected")
                                 : tr(st, "ui.uncollected");
    if (tel.valid) {
        std::swprintf(meta, 128, tr(st, "ui.coords_0f_0f_dist_ls_ls"),
                      wx, wy, figure(formatDist(distanceMeters(tel.wx, tel.wy, wx, wy))).c_str(), status);
    } else {
        std::swprintf(meta, 128, tr(st, "ui.coords_0f_0f_ls"), wx, wy, status);
    }
    std::wstring metaLine = meta;
    if (m->moved && !vague) metaLine += std::wstring(L"  ·  ") + tr(st, "ui.place_moved");
    m_brush->SetColor(coll ? rgba(0x38D9A9, 0.96f) : rgba(0x95B2D6, 0.95f));
    dc->DrawText(metaLine.c_str(), static_cast<UINT32>(metaLine.size()), m_fontSmall.Get(),
                 D2D1::RectF(x0, y, x1, y + 18.0f), m_brush.Get());
    if (m->closedNow) {
        y += 18.0f;
        wchar_t closed[160];
        if (m->reopenMinute >= 0) std::swprintf(closed, 160, tr(st, "ui.closed_until"), m->reopenMinute / 60, m->reopenMinute % 60);
        else std::swprintf(closed, 160, L"%ls", tr(st, "ui.closed_now"));
        m_brush->SetColor(rgba(0xFF8A8A, 0.98f));
        dc->DrawText(closed, static_cast<UINT32>(std::wcslen(closed)), m_fontSmall.Get(),
                     D2D1::RectF(x0, y, x1, y + 18.0f), m_brush.Get());
    }
    y += 22.0f;

    m_brush->SetColor(rgba(0x24314A, 1.0f));
    dc->DrawLine(D2D1::Point2F(x0, y), D2D1::Point2F(x1, y), m_brush.Get(), 1.0f);
    y += 8.0f;

    if (photoH >= 60.0f) y += cardPhoto(dc, st, x0, x1, y, photoH) + 8.0f;
    D2D1_RECT_F descClip = D2D1::RectF(x0, y, x1, st.detailRect.bottom - bottomReserved - 8.0f);
    if (writing) {
        renderNoteBox(dc, st, descClip);
    } else if (vague) {
        // Anti-spoiler: neither the spot nor the guide's text, which tells where it is
        wchar_t hint[320];
        std::swprintf(hint, 320, tr(st, "ui.search_circle_card"), st.data.searchCircleM);
        std::wstring text = hint;
        if (!st.menuOpen) {
            wchar_t more[160];
            std::swprintf(more, 160, tr(st, "ui.search_circle_card_menu"), st.actionLabel(KeyAction::Menu).c_str());
            text += L"\n\n";
            text += more;
        }
        m_brush->SetColor(rgba(0xDCE8F8, 0.96f));
        dc->DrawText(text.c_str(), static_cast<UINT32>(text.size()), m_fontDesc.Get(),
                     D2D1::RectF(descClip.left, descClip.top, descClip.right, descClip.bottom), m_brush.Get());
        if (st.menuOpen) {
            const float ry = std::min(descClip.top + 76.0f, descClip.bottom - 30.0f);
            const D2D1_RECT_F revR = D2D1::RectF(x0, ry, x1, ry + 28.0f);
            drawPillButton(dc, st, BTN_DETAIL_REVEAL, revR, tr(st, "ui.search_circle_reveal"), false,
                           ptIn(revR, st.mouseX, st.mouseY), 0xFFD43B);
        }
    } else {
    if (!m->wnoteOwn.empty()) {
        m_brush->SetColor(rgba(0x38D9A9, 0.96f));
        const std::wstring mine = tr(st, "ui.note_mine");
        dc->DrawText(mine.c_str(), static_cast<UINT32>(mine.size()), m_fontSmall.Get(), D2D1::RectF(x0, y, x1, y + 16.0f), m_brush.Get());
        descClip.top += 18.0f;
    }
    dc->PushAxisAlignedClip(descClip, D2D1_ANTIALIAS_MODE_ALIASED);
    const float shownH = descClip.bottom - descClip.top;
    st.detailMaxScroll = std::max(0.0f, bodyH - shownH);
    st.detailScroll = std::clamp(st.detailScroll, 0.0f, st.detailMaxScroll);
    m_brush->SetColor(description.empty() ? rgba(0x7083A3, 0.90f) : rgba(0xDCE8F8, 0.96f));
    dc->DrawText(body.c_str(), static_cast<UINT32>(body.size()), m_fontDesc.Get(),
                 D2D1::RectF(descClip.left, descClip.top - st.detailScroll, descClip.right, descClip.top - st.detailScroll + bodyH + 40.0f),
                 m_brush.Get());
    if (st.detailMaxScroll > 1.0f) {  // there is more: read with the wheel, the menu open
        const float thumbH = std::max(20.0f, shownH * shownH / bodyH);
        const float thumbY = descClip.top + st.detailScroll / st.detailMaxScroll * (shownH - thumbH);
        m_brush->SetColor(rgba(0x38E8FF, 0.45f));
        dc->FillRoundedRectangle(round(D2D1::RectF(x1 - 3.0f, thumbY, x1, thumbY + thumbH), 2.0f), m_brush.Get());
    }
    dc->PopAxisAlignedClip();
    }

    if (writing) {
        const float by = st.detailRect.bottom - bottomReserved, half = (x1 - x0 - 8.0f) * 0.5f;
        const D2D1_RECT_F saveR = D2D1::RectF(x0, by, x0 + half, by + 30.0f), cancelR = D2D1::RectF(x0 + half + 8.0f, by, x1, by + 30.0f);
        drawPillButton(dc, st, BTN_NOTE_SAVE, saveR, tr(st, "ui.note_save"), true, ptIn(saveR, st.mouseX, st.mouseY), 0x38D9A9);
        drawPillButton(dc, st, BTN_NOTE_CANCEL, cancelR, tr(st, "ui.note_cancel"), false, ptIn(cancelR, st.mouseX, st.mouseY), 0xFF5E7E);
        if (!m->wnoteOwn.empty()) {
            const D2D1_RECT_F o = D2D1::RectF(x0, by + 36.0f, x1, by + 62.0f);
            drawPillButton(dc, st, BTN_NOTE_ORIGINAL, o, tr(st, "ui.note_original"), false, ptIn(o, st.mouseX, st.mouseY), 0xFFAA3B);
        }
    } else if (st.menuOpen) {
        float by1 = st.detailRect.bottom - bottomReserved;
        float halfW = (x1 - x0 - 8.0f) * 0.5f;
        D2D1_RECT_F collR = D2D1::RectF(x0, by1, x0 + halfW, by1 + 32.0f);
        D2D1_RECT_F tpR   = D2D1::RectF(x0 + halfW + 8.0f, by1, x1, by1 + 32.0f);
        drawPillButton(dc, st, BTN_DETAIL_COLLECT, collR,
                       st.withKey(tr(st, coll ? "ui.collected_c" : "ui.mark_collected_c"), KeyAction::Collect),
                       coll, ptIn(collR, st.mouseX, st.mouseY), 0x38D9A9);
        drawPillButton(dc, st, BTN_DETAIL_TELEPORT, tpR,
                       st.withKey(tr(st, "ui.teleport_here_g"), KeyAction::Teleport),
                       true, ptIn(tpR, st.mouseX, st.mouseY), 0xFF4DA6);

        // The game's destination on this marker, or taken off it
        float byRoute = by1 + 38.0f;
        D2D1_RECT_F routeR = D2D1::RectF(x0, byRoute, x0 + halfW, byRoute + 28.0f);
        D2D1_RECT_F tourR = D2D1::RectF(x0 + halfW + 8.0f, byRoute, x1, byRoute + 28.0f);
        const bool routed = st.onRouteSpot(st.activeDetailMarker());
        drawPillButton(dc, st, BTN_DETAIL_ROUTE, routeR,
                       st.withKey(tr(st, routed ? "ui.route_clear" : "ui.route_here"), KeyAction::Route),
                       routed, ptIn(routeR, st.mouseX, st.mouseY), 0x4DA6FF);
        // A tour of this marker's category, from the player
        drawPillButton(dc, st, BTN_DETAIL_TOUR, tourR,
                       st.withShiftKey(tr(st, "ui.tour_here"), tr(st, "ui.shift"), KeyAction::Route),
                       st.tourActive(), ptIn(tourR, st.mouseX, st.mouseY), 0x9B7BFF);

        float by2 = byRoute + 34.0f;
        D2D1_RECT_F calR = D2D1::RectF(x0, by2, x1, by2 + 26.0f);
        if (!low) drawPillButton(dc, st, BTN_DETAIL_ALIGN_PLAYER, calR,
                       tr(st, "ui.calibrate_align_this_pin_to_player"),
                       false, ptIn(calR, st.mouseX, st.mouseY), 0xFFAA3B);

        // Its place by a survey, or back to the data's own, and its note. Hidden with the rest while in a circle
        if (!vague) {
            const float by3 = low ? by2 : by2 + 32.0f;
            const SurveyRecord* r = m->moved ? nullptr : st.surveys.best(*m);
            const bool place = m->moved || r;
            const D2D1_RECT_F placeR = D2D1::RectF(x0, by3, x0 + halfW, by3 + 26.0f);
            const D2D1_RECT_F noteR = D2D1::RectF(place ? x0 + halfW + 8.0f : x0, by3, x1, by3 + 26.0f);
            if (m->moved) {
                drawPillButton(dc, st, BTN_PLACE_ORIGINAL, placeR, tr(st, "ui.place_original"), false,
                               ptIn(placeR, st.mouseX, st.mouseY), 0xFFAA3B);
            } else if (r) {
                wchar_t label[96];
                std::swprintf(label, 96, tr(st, "ui.place_here"), std::hypot(r->x - m->wx, r->y - m->wy));
                drawPillButton(dc, st, BTN_PLACE_HERE, placeR, label, true, ptIn(placeR, st.mouseX, st.mouseY), 0x38D9A9);
            }
            drawPillButton(dc, st, BTN_NOTE_EDIT, noteR, tr(st, st.noteDrafts.count(m->progressKey) ? "ui.note_resume" : "ui.note_edit"), false, ptIn(noteR, st.mouseX, st.mouseY), 0x38E8FF);
        }
    } else {
        // Non-intrusive quick shortcut hint bar while hovering over native game map
        D2D1_RECT_F hr = D2D1::RectF(x0, st.detailRect.bottom - 30.0f, x1, st.detailRect.bottom - 6.0f);
        m_brush->SetColor(rgba(0x162033, 0.90f));
        dc->FillRoundedRectangle(round(hr, 5.0f), m_brush.Get());
        wchar_t qh[192];
        if (st.mapPadInUse && (st.cfg.mapPadCollect != 0 || st.cfg.mapPadTeleport != 0)) {
            // The controller moves the selector: its buttons, held (map_pad.h), the hold filling the bar
            if (st.mapPadHolding != 0 && st.mapPadProgress > 0.0f) {
                D2D1_RECT_F fill = hr;
                fill.right = hr.left + (hr.right - hr.left) * std::clamp(st.mapPadProgress, 0.0f, 1.0f);
                m_brush->SetColor(rgba(st.mapPadHolding == 1 ? 0x38D9A9 : 0xFFAA3B, 0.45f));
                dc->FillRoundedRectangle(round(fill, 5.0f), m_brush.Get());
            }
            std::swprintf(qh, 192, tr(st, "ui.hint_pad_collect_teleport"),
                          st.cfg.mapPadCollect ? mapPadButtonLabel(st.cfg.mapPadCollect) : L"—",
                          st.cfg.mapPadTeleport ? mapPadButtonLabel(st.cfg.mapPadTeleport) : L"—");
        } else {
            std::swprintf(qh, 192, tr(st, "ui.hint_collect_route_teleport"),
                          st.actionLabel(KeyAction::Collect).c_str(),
                          st.actionLabel(KeyAction::Route).c_str(),
                          st.actionLabel(KeyAction::Teleport).c_str());
        }
        m_brush->SetColor(rgba(0x38E8FF, 0.96f));
        dc->DrawText(qh, static_cast<UINT32>(std::wcslen(qh)), m_fontSmallCenter.Get(), hr, m_brush.Get());
    }
}

void UiRenderer::renderCollectTracker(ID2D1DeviceContext* dc, OverlayAppState& st, IconAtlasManager& icons) {
    std::vector<MapDataStore::TrackerEntry> entries;
    int coll = 0, total = 0;
    st.data.trackerEntries(st.cfg.source, entries, coll, total);
    if (entries.empty()) return;

    const float rowH = 24.0f;
    const float headerH = 46.0f;
    const float w = 292.0f;
    const int corner = std::clamp(st.cfg.trackerCorner, 0, 3);
    // Top right sits below the game's two money lines (cash and bank).
    const float topY = (corner == 1) ? 200.0f : 58.0f;
    const float bottomMargin = 64.0f;
    const float maxH = std::max(headerH + rowH, st.viewH - 58.0f - 120.0f);
    int maxRows = std::clamp(static_cast<int>((maxH - headerH - 8.0f) / rowH), 1, 12);
    const int count = static_cast<int>(entries.size());
    const bool overflow = count > maxRows;
    const int shown = overflow ? maxRows - 1 : count;
    const float h = headerH + static_cast<float>(shown + (overflow ? 1 : 0)) * rowH + 8.0f;

    float x = (corner == 1 || corner == 3) ? st.viewW - w - 22.0f : 22.0f;
    float y = (corner >= 2) ? std::max(topY, st.viewH - h - bottomMargin) : topY;
    if (st.cfg.trackerX >= 0.0f && st.cfg.trackerY >= 0.0f) {
        // Dragged with the mouse: keep the whole panel inside the view.
        x = std::clamp(st.cfg.trackerX, 0.0f, std::max(0.0f, st.viewW - w));
        y = std::clamp(st.cfg.trackerY, 0.0f, std::max(0.0f, st.viewH - h));
    }
    D2D1_RECT_F panel = D2D1::RectF(x, y, x + w, y + h);
    st.trackerRect = panel;
    const bool grabbable = st.menuOpen && ptIn(panel, st.mouseX, st.mouseY) && !ptIn(st.menuRect, st.mouseX, st.mouseY);
    drawPanel(dc, panel, 10.0f, 0.90f, grabbable ? 0xFF4DA6 : 0x38E8FF, 1.0f, grabbable);

    const float x0 = panel.left + 12.0f;
    const float x1 = panel.right - 12.0f;
    const float valueW = 104.0f;

    std::wstring title = st.menuOpen
        ? tr(st, "ui.tracker_drag_to_move")
        : tr(st, "ui.collection_tracker");
    m_brush->SetColor(rgba(0x38E8FF, 1.0f));
    dc->DrawText(title.c_str(), static_cast<UINT32>(title.size()), m_fontSmallCenter.Get(),
                 D2D1::RectF(x0, panel.top + 6.0f, x1, panel.top + 22.0f), m_brush.Get());

    wchar_t buf[96];
    std::swprintf(buf, 96, tr(st, "ui.d_left_d_d_collected"), total - coll, coll, total);
    m_brush->SetColor(rgba(0xFFFFFF, 1.0f));
    dc->DrawText(buf, static_cast<UINT32>(std::wcslen(buf)), m_fontBodyCenter.Get(),
                 D2D1::RectF(x0, panel.top + 22.0f, x1, panel.top + 40.0f), m_brush.Get());
    m_brush->SetColor(rgba(0x24314A, 1.0f));
    dc->DrawLine(D2D1::Point2F(x0, panel.top + headerH - 2.0f), D2D1::Point2F(x1, panel.top + headerH - 2.0f),
                 m_brush.Get(), 1.0f);

    float ry = panel.top + headerH;
    for (int i = 0; i < shown; ++i, ry += rowH) {
        const auto& ds = st.data.datasetFor(entries[i].source);
        const auto& c = ds.categories[entries[i].catIdx];
        const auto& g = ds.groups[entries[i].groupIdx];
        const int collected = entries[i].collected;
        const int totalCount = entries[i].total;
        const int left = std::max(0, totalCount - collected);
        const bool done = (left == 0);

        renderMarkerIcon(dc, icons, entries[i].source, &c, x0 + 8.0f, ry + rowH * 0.5f - 1.0f, 7.0f,
                         false, false, done ? 0.45f : 1.0f);

        const auto& name = g.displayName();
        m_brush->SetColor(done ? rgba(0x7C8CA8, 0.92f) : rgba(0xE8F1FF, 1.0f));
        dc->DrawText(name.c_str(), static_cast<UINT32>(name.size()), m_fontSmall.Get(),
                     D2D1::RectF(x0 + 22.0f, ry, x1 - valueW - 4.0f, ry + rowH - 4.0f), m_brush.Get(),
                     D2D1_DRAW_TEXT_OPTIONS_CLIP);

        if (done) {
            std::swprintf(buf, 96, L"✓ %d/%d", collected, totalCount);
        } else {
            std::swprintf(buf, 96, tr(st, "ui.d_left_d_d"),
                          left, collected, totalCount);
        }
        m_brush->SetColor(done ? rgba(0x38D9A9, 1.0f) : rgba(0xFFD166, 1.0f));
        dc->DrawText(buf, static_cast<UINT32>(std::wcslen(buf)), m_fontSmallCenter.Get(),
                     D2D1::RectF(x1 - valueW, ry, x1, ry + rowH - 4.0f), m_brush.Get(),
                     D2D1_DRAW_TEXT_OPTIONS_CLIP);

        // Thin per-category progress bar
        const float barY = ry + rowH - 4.0f;
        m_brush->SetColor(rgba(0x1B2336, 0.95f));
        dc->FillRectangle(D2D1::RectF(x0 + 22.0f, barY, x1, barY + 2.0f), m_brush.Get());
        const float frac = static_cast<float>(collected) / static_cast<float>(totalCount);
        if (frac > 0.0f) {
            m_brush->SetColor(done ? rgba(0x38D9A9, 0.95f) : raw(g.rgb, 0.95f));
            dc->FillRectangle(D2D1::RectF(x0 + 22.0f, barY, x0 + 22.0f + (x1 - x0 - 22.0f) * std::min(1.0f, frac),
                                          barY + 2.0f), m_brush.Get());
        }
    }

    if (overflow) {
        std::swprintf(buf, 96, tr(st, "ui.d_more_groups_see_filters"), count - shown);
        m_brush->SetColor(rgba(0x8FA5C8, 0.95f));
        dc->DrawText(buf, static_cast<UINT32>(std::wcslen(buf)), m_fontSmallCenter.Get(),
                     D2D1::RectF(x0, ry, x1, ry + rowH - 2.0f), m_brush.Get());
    }
}

void UiRenderer::renderNearbyHud(ID2D1DeviceContext* dc, OverlayAppState& st, IconAtlasManager& icons,
                                 const PlayerTelemetry& tel) {
    struct NearItem {
        MarkerRef ref;
        double dist;
        double dx, dy;
    };
    std::vector<NearItem> nearItems;
    nearItems.reserve(64);

    // World grid around the player (450 m reach): marker coords are the
    // display coords minus the calibration offsets.
    const double centerWx = tel.wx - st.cfg.offsetWx;
    const double centerWy = tel.wy - st.cfg.offsetWy;
    std::vector<int> candidates;
    auto scanDs = [&](const Dataset& ds) {
        if (!ds.loaded) return;
        ds.queryWorldRect(centerWx - 450.0, centerWy - 450.0, centerWx + 450.0, centerWy + 450.0, candidates);
        for (int i : candidates) {
            const auto& m = ds.markers[i];
            if ((m.catIndex >= 0 && !ds.categories[m.catIndex].enabled) || !st.data.inDistrict(m)) continue;
            if (m.collectedCached) continue;
            double wx = 0, wy = 0;
            st.markerWorldPos(m, wx, wy);
            double dx = wx - tel.wx;
            double dy = wy - tel.wy;
            double d = std::hypot(dx, dy);
            if (d <= 450.0) {
                nearItems.push_back({{ds.source, i}, d, dx, dy});
            }
        }
    };
    if (st.cfg.source == MapSource::Gamersky || st.cfg.source == MapSource::Both) scanDs(st.data.gamersky);
    if (st.cfg.source == MapSource::MapGenie || st.cfg.source == MapSource::Both) scanDs(st.data.mapgenie);
    if (nearItems.empty() && !st.menuOpen) return;

    std::sort(nearItems.begin(), nearItems.end(), [](const NearItem& a, const NearItem& b) { return a.dist < b.dist; });
    int showN = std::min(3, static_cast<int>(nearItems.size()));

    float w = 270.0f;
    float h = 28.0f + std::max(1, showN) * 28.0f + 8.0f;
    // Below the game's two money lines, as the collection tracker, unless it was moved with the mouse
    const bool moved = st.cfg.nearbyX >= 0.0f && st.cfg.nearbyY >= 0.0f;
    const float x = std::clamp(moved ? st.cfg.nearbyX : st.viewW - w - 20.0f, 0.0f, std::max(0.0f, st.viewW - w));
    const float y = std::clamp(moved ? st.cfg.nearbyY : 200.0f, 0.0f, std::max(0.0f, st.viewH - h));
    D2D1_RECT_F r = D2D1::RectF(x, y, x + w, y + h);
    st.nearbyRect = r;
    const bool grabbable = st.menuOpen && ptIn(r, st.mouseX, st.mouseY) && !ptIn(st.menuRect, st.mouseX, st.mouseY);
    drawPanel(dc, r, 9.0f, 0.80f, grabbable ? 0xFF4DA6 : 0x38E8FF, 1.0f, grabbable);

    std::wstring nearTitle = tr(st, "ui.nearby_collectibles");
    if (st.menuOpen) {
        if (nearItems.empty()) {  // its name in place of the first line
            m_brush->SetColor(rgba(0xEDF5FF, 0.95f));
            dc->DrawText(nearTitle.c_str(), static_cast<UINT32>(nearTitle.size()), m_fontSmall.Get(),
                         D2D1::RectF(r.left + 12.0f, r.top + 28.0f, r.right - 12.0f, r.top + 54.0f), m_brush.Get());
        }
        // "drag to move", as on the collection tracker, whose name comes before the dot
        const std::wstring hint = tr(st, "ui.tracker_drag_to_move");
        const size_t dot = hint.find(L'\u00B7');
        const size_t from = dot == std::wstring::npos ? 0 : hint.find_first_not_of(L' ', dot + 1);
        nearTitle = from == std::wstring::npos ? hint : hint.substr(from);
    }
    m_brush->SetColor(rgba(0x38E8FF, 0.95f));
    dc->DrawText(nearTitle.c_str(), static_cast<UINT32>(nearTitle.size()), m_fontSmall.Get(),
                 D2D1::RectF(r.left + 12.0f, r.top + 4.0f, r.right - 12.0f, r.top + 24.0f), m_brush.Get());

    for (int i = 0; i < showN; ++i) {
        const auto& it = nearItems[i];
        const Marker* m = st.data.getMarker(it.ref);
        const Category* cat = st.data.getCategory(it.ref);
        if (!m) continue;
        float ry = r.top + 28.0f + i * 28.0f;
        renderMarkerIcon(dc, icons, it.ref.source, cat, r.left + 20.0f, ry + 13.0f, 8.0f, false, false, 0.95f);
        m_brush->SetColor(rgba(0xEDF5FF, 0.95f));
        const auto& title = m->displayTitle();
        dc->DrawText(title.c_str(), static_cast<UINT32>(title.size()), m_fontSmall.Get(),
                     D2D1::RectF(r.left + 34.0f, ry, r.right - 60.0f, ry + 26.0f), m_brush.Get());
        const std::wstring ds = figure(formatDist(it.dist));
        m_brush->SetColor(rgba(0x38D9A9, 0.95f));
        dc->DrawText(ds.c_str(), static_cast<UINT32>(ds.size()), m_fontSmallCenter.Get(),
                     D2D1::RectF(r.right - 58.0f, ry, r.right - 6.0f, ry + 26.0f), m_brush.Get());
    }
}

// A short list on the left, mid-height, read with the D-pad: the line chosen is lit
void UiRenderer::renderPadMenu(ID2D1DeviceContext* dc, OverlayAppState& st, IconAtlasManager& icons,
                               const PlayerTelemetry& tel) {
    constexpr float kW = 380.0f, kLineH = 32.0f, kGap = 5.0f, kPad = 14.0f;
    const bool routing = st.routeOn(tel);
    const Marker* target = routing ? st.data.getMarker(st.routeMarker) : nullptr;
    const Category* cat = st.padCategory();
    const uint32_t hidden = st.padHiddenRows(routing);
    int shown = 0;
    for (int i = 0; i < kPadRows; ++i) shown += (hidden & (1u << i)) ? 0 : 1;

    // What is left: of the chosen category, or of all the categories shown
    int found = 0, total = 0;
    if (cat) {
        st.data.categoryCounts(st.padCatSource, st.padCat, found, total);
    } else {
        std::vector<MapDataStore::TrackerEntry> entries;
        st.data.trackerEntries(st.cfg.source, entries, found, total);
    }
    // The line under it: the route's marker, or the nearest one left of the choice
    wchar_t info[256] = L"";
    if (target) {
        const double d = tel.valid ? std::hypot(st.routeWx - tel.wx, st.routeWy - tel.wy) : 0.0;
        if (st.tourActive()) {
            std::swprintf(info, 256, tr(st, "pad.tour_target"), static_cast<int>(st.tourIndex + 1),
                          static_cast<int>(st.tourStops.size()), target->displayTitle().c_str(), d);
        } else {
            std::swprintf(info, 256, tr(st, "pad.target"), target->displayTitle().c_str(), d);
        }
    } else if (tel.valid) {
        const MarkerRef nearRef = st.data.nearestUncollectedRef(st.cfg.source, tel.wx - st.cfg.offsetWx, tel.wy - st.cfg.offsetWy,
                                                             cat ? st.padCatSource : st.cfg.source, cat ? st.padCat : -1);
        if (const Marker* m = st.data.getMarker(nearRef)) {
            double wx = 0.0, wy = 0.0;
            st.markerWorldPos(*m, wx, wy);
            std::swprintf(info, 256, tr(st, "pad.nearest"), m->displayTitle().c_str(), std::hypot(wx - tel.wx, wy - tel.wy));
        }
    }
    const bool hasInfo = info[0] != L'\0';
    // How many are left close by, of the choice
    wchar_t nearby[160] = L"";
    if (tel.valid) {
        st.data.nearestUncollected(st.cfg.source, tel.wx - st.cfg.offsetWx, tel.wy - st.cfg.offsetWy, kPadNearbyM, 999,
                                   m_padNearby);
        int n = 0;
        for (const auto& it : m_padNearby) n += !cat || it.category == cat;
        std::swprintf(nearby, 160, tr(st, "pad.nearby"), n, kPadNearbyM);
    }
    const bool hasNearby = nearby[0] != L'\0';
    constexpr float kSectionH = 24.0f;

    const float h = kPad + 26.0f + 30.0f + (hasInfo ? 20.0f : 0.0f) + (hasNearby ? 20.0f : 0.0f) + kSectionH +
                    shown * (kLineH + kGap) + 42.0f + kPad;
    // Higher up when it would go past the bottom (720 lines, or a large interface)
    const float top = std::max(8.0f, std::min(std::max(16.0f, st.viewH * 0.5f - 300.0f), st.viewH - h - 8.0f));
    const D2D1_RECT_F r = D2D1::RectF(28.0f, top, 28.0f + kW, top + h);
    drawPanel(dc, r, 12.0f, 0.94f, 0xFF4DA6);

    float y = r.top + kPad;
    const std::wstring title = tr(st, "pad.title");
    m_brush->SetColor(rgba(0xFFFFFF, 1.0f));
    dc->DrawText(title.c_str(), static_cast<UINT32>(title.size()), m_fontBody.Get(),
                 D2D1::RectF(r.left + kPad, y, r.right - kPad, y + 22.0f), m_brush.Get());
    y += 26.0f;
    {
        wchar_t prog[160];
        std::swprintf(prog, 160, tr(st, "pad.progress"), found, total, std::max(0, total - found));
        m_brush->SetColor(rgba(0xDCE8F8, 0.96f));
        dc->DrawText(prog, static_cast<UINT32>(std::wcslen(prog)), m_fontSmall.Get(),
                     D2D1::RectF(r.left + kPad, y, r.right - kPad, y + 16.0f), m_brush.Get());
        const D2D1_RECT_F bar = D2D1::RectF(r.left + kPad, y + 19.0f, r.right - kPad, y + 24.0f);
        m_brush->SetColor(rgba(0x24314A, 1.0f));
        dc->FillRoundedRectangle(D2D1::RoundedRect(bar, 2.5f, 2.5f), m_brush.Get());
        if (total > 0 && found > 0) {
            const float f = std::clamp(static_cast<float>(found) / static_cast<float>(total), 0.0f, 1.0f);
            m_brush->SetColor(raw(cat ? cat->rgb : 0x38D9A9, 0.95f));
            dc->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(bar.left, bar.top, bar.left + (bar.right - bar.left) * f, bar.bottom),
                                                       2.5f, 2.5f), m_brush.Get());
        }
        y += 30.0f;
    }
    if (hasInfo) {
        m_brush->SetColor(rgba(0x9BB0CE, 0.95f));
        dc->DrawText(info, static_cast<UINT32>(std::wcslen(info)), m_fontSmall.Get(),
                     D2D1::RectF(r.left + kPad, y, r.right - kPad, y + 18.0f), m_brush.Get());
        y += 20.0f;
    }
    if (hasNearby) {
        m_brush->SetColor(rgba(0x9BB0CE, 0.95f));
        dc->DrawText(nearby, static_cast<UINT32>(std::wcslen(nearby)), m_fontSmall.Get(),
                     D2D1::RectF(r.left + kPad, y, r.right - kPad, y + 18.0f), m_brush.Get());
        y += 20.0f;
    }
    y += 2.0f;

    for (int i = 0; i < kPadRows; ++i) {
        if (hidden & (1u << i)) continue;
        if (i == static_cast<int>(PadRow::MapIcons)) {  // the display section: what the mod shows
            const std::wstring head = tr(st, "pad.display");
            m_brush->SetColor(rgba(0x7C8CA8, 0.95f));
            dc->DrawText(head.c_str(), static_cast<UINT32>(head.size()), m_fontSmall.Get(),
                         D2D1::RectF(r.left + kPad + 2.0f, y + 4.0f, r.right - kPad, y + 20.0f), m_brush.Get());
            m_brush->SetColor(rgba(0x24314A, 1.0f));
            dc->DrawLine(D2D1::Point2F(r.left + kPad, y + kSectionH - 2.0f), D2D1::Point2F(r.right - kPad, y + kSectionH - 2.0f),
                         m_brush.Get(), 1.0f);
            y += kSectionH;
        }
        const D2D1_RECT_F row = D2D1::RectF(r.left + kPad, y, r.right - kPad, y + kLineH);
        const bool chosen = i == st.padMenuRow;
        std::wstring label;
        uint32_t accent = 0xFF4DA6;
        wchar_t buf[160];
        const wchar_t* sep = colonSep(st);
        // The arrows around a choice, pointing outwards: the first one is at the right when read from there
        const std::wstring before = m_rtl ? L"▶   " : L"◀   ", after = m_rtl ? L"   ◀" : L"   ▶";
        switch (static_cast<PadRow>(i)) {
            case PadRow::Route: label = routing ? tr(st, "ui.route_clear") : tr(st, "pad.route"); break;
            case PadRow::Tour: label = tr(st, "pad.tour"); break;
            case PadRow::Teleport:
                label = tr(st, routing ? "pad.teleport_target" : "pad.teleport");
                accent = 0xFF4DA6;
                break;
            case PadRow::District: {
                std::wstring v = tr(st, "pad.all_districts");
                if (const int d = st.data.districtFilter; d >= 0) {
                    v = st.data.districts[d].displayName() + L"  " + percentText(st, static_cast<float>(st.districtCounts()[d].percent()), 0);
                }
                label = before + std::wstring(tr(st, "pad.district")) + sep + v + after;
                accent = 0xFFAA3B;
                break;
            }
            case PadRow::Category: {
                std::wstring name = cat ? cat->displayName() : std::wstring(tr(st, "pad.all_filters"));
                if (cat) {
                    int catFound = 0, catTotal = 0;
                    st.data.categoryCounts(st.padCatSource, st.padCat, catFound, catTotal);
                    name += L"  " + std::to_wstring(catFound) + L"/" + std::to_wstring(catTotal);
                }
                label = before + name + after;
                accent = cat ? cat->rgb : 0x38E8FF;
                break;
            }
            case PadRow::TourLength:
                std::swprintf(buf, 160, tr(st, "pad.tour_length"), std::clamp(st.cfg.tourLength, 5, 20));
                label = before + std::wstring(buf) + after;
                accent = 0x9B7BFF;
                break;
            case PadRow::SearchCircle: {
                std::wstring v = st.cfg.searchCircleM > 0 ? formatMetersValue(st, st.cfg.searchCircleM)
                                                          : std::wstring(tr(st, "ui.search_circle.exact"));
                label = before + std::wstring(tr(st, "ui.search_circle")) + sep + v + after;
                accent = 0xFFD43B;
                break;
            }
            case PadRow::Reveal: label = tr(st, "pad.reveal"); accent = 0xFFD43B; break;
            case PadRow::Collect: label = tr(st, "pad.collect"); accent = 0x38D9A9; break;
            case PadRow::MapIcons:
                label = before + std::wstring(tr(st, "pad.map_icons")) + sep +
                        tr(st, st.cfg.overlayEnabled ? "pad.icons_shown" : "pad.icons_hidden") + after;
                accent = 0x38E8FF;
                break;
            case PadRow::Minimap: {
                const char* keys[] = {st.viseFound ? "ui.minimap_mode.game_vise" : "ui.minimap_mode.game",
                                      "ui.minimap_mode.mod", "ui.minimap_mode.off"};
                label = before + std::wstring(tr(st, "ui.minimap_mode")) + sep +
                        tr(st, keys[std::clamp(static_cast<int>(st.cfg.minimapMode), 0, 2)]) + after;
                accent = 0x38E8FF;
                break;
            }
            case PadRow::Collected:
                label = before + std::wstring(tr(st, "pad.collected")) + sep +
                        tr(st, st.cfg.hideCollected ? "pad.found_hidden" : "pad.found_shown") + after;
                accent = 0x38E8FF;
                break;
            case PadRow::Close: label = tr(st, "pad.close"); accent = 0xFF5E7E; break;
        }
        drawPillButton(dc, st, BTN_NONE, row, label, chosen, chosen, accent);
        if (i == static_cast<int>(PadRow::Category) && cat) {
            renderMarkerIcon(dc, icons, st.padCatSource, cat, row.left + 18.0f, (row.top + row.bottom) * 0.5f, 9.0f,
                             false, false, 1.0f);
        }
        y += kLineH + kGap;
    }
    const std::wstring hint = tr(st, "pad.hint");
    m_brush->SetColor(rgba(0x7C8CA8, 0.95f));
    dc->DrawText(hint.c_str(), static_cast<UINT32>(hint.size()), m_fontSmallCenter.Get(),
                 D2D1::RectF(r.left + 6.0f, y, r.right - 6.0f, y + 20.0f), m_brush.Get());
    // The whole mod: its menu, at the keyboard
    wchar_t kb[160];
    std::swprintf(kb, 160, tr(st, "pad.keyboard"), st.actionLabel(KeyAction::Menu).c_str());
    dc->DrawText(kb, static_cast<UINT32>(std::wcslen(kb)), m_fontSmallCenter.Get(),
                 D2D1::RectF(r.left + 6.0f, y + 19.0f, r.right - 6.0f, y + 38.0f), m_brush.Get());
}

void UiRenderer::renderToast(ID2D1DeviceContext* dc, const OverlayAppState& st) {
    float tw = std::clamp(static_cast<float>(st.toastText.size()) * 14.0f + 44.0f, 200.0f, 540.0f);
    float tx = (st.viewW - tw) * 0.5f;
    float ty = 54.0f;
    D2D1_RECT_F tr = D2D1::RectF(tx, ty, tx + tw, ty + 34.0f);
    float a = static_cast<float>(std::min(1.0, st.toastTimer * 2.0));
    drawPanel(dc, tr, 17.0f, 0.94f, 0x38E8FF, a);
    m_brush->SetColor(rgba(0xFFFFFF, a));
    dc->DrawText(st.toastText.c_str(), static_cast<UINT32>(st.toastText.size()), m_fontBodyCenter.Get(), tr, m_brush.Get());
}

}  // namespace lmap
