#include "ui_renderer.h"
#include "setup_guide.h"
#include <algorithm>
#include <cmath>
#include <cstdio>

namespace lmap {

namespace {
constexpr float kRowH = 31.0f;

bool ptIn(const D2D1_RECT_F& r, float x, float y) {
    return x >= r.left && x <= r.right && y >= r.top && y <= r.bottom;
}

std::wstring formatDist(double meters) {
    wchar_t buf[64];
    if (meters >= 1000.0) {
        std::swprintf(buf, 64, L"%.2f km", meters / 1000.0);
    } else {
        std::swprintf(buf, 64, L"%.0f m", meters);
    }
    return buf;
}

const wchar_t* tr(const OverlayAppState& st, const char* key) {
    return st.texts.text(key);
}

const wchar_t* kQuickTagsZh[5] = {L"收藏卡", L"火烈鸟", L"改款武器", L"藏身处", L"出众载具"};
const wchar_t* kQuickTagsEn[5] = {L"Card", L"Mural", L"Stunt", L"Safehouse", L"ATM"};
// Labels of the quick tags, translated; the term searched stays the one of the data (above)
const char* kQuickTagLabelsEn[5] = {"search.tag.en.0", "search.tag.en.1", "search.tag.en.2", "search.tag.en.3", "search.tag.en.4"};
const char* kQuickTagLabelsZh[5] = {"search.tag.zh.0", "search.tag.zh.1", "search.tag.zh.2", "search.tag.zh.3", "search.tag.zh.4"};
}  // namespace

D2D1_COLOR_F UiRenderer::rgba(uint32_t rgb, float a) {
    return D2D1::ColorF(
        static_cast<float>((rgb >> 16) & 0xFF) / 255.0f,
        static_cast<float>((rgb >> 8) & 0xFF) / 255.0f,
        static_cast<float>(rgb & 0xFF) / 255.0f,
        a
    );
}

bool UiRenderer::init(ID2D1Factory1* d2dFactory, ID2D1DeviceContext* dc) {
    shutdown();
    m_d2dFactory = d2dFactory;
    if (!d2dFactory || !dc) return false;

    HRESULT hr = DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory),
                                     reinterpret_cast<IUnknown**>(m_dwrite.GetAddressOf()));
    if (FAILED(hr)) return false;

    auto mkFont = [&](float size, DWRITE_FONT_WEIGHT weight, DWRITE_TEXT_ALIGNMENT align,
                      DWRITE_PARAGRAPH_ALIGNMENT valign, bool wrap,
                      Microsoft::WRL::ComPtr<IDWriteTextFormat>& out) {
        m_dwrite->CreateTextFormat(L"Segoe UI", nullptr, weight,
                                   DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL,
                                   size, L"", &out);
        if (out) {
            out->SetTextAlignment(align);
            out->SetParagraphAlignment(valign);
            out->SetWordWrapping(wrap ? DWRITE_WORD_WRAPPING_WRAP : DWRITE_WORD_WRAPPING_NO_WRAP);
            DWRITE_TRIMMING trim{DWRITE_TRIMMING_GRANULARITY_CHARACTER, 0, 0};
            if (!wrap) out->SetTrimming(&trim, nullptr);
        }
    };

    mkFont(15.5f, DWRITE_FONT_WEIGHT_BOLD, DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER, false, m_fontTitle);
    mkFont(13.0f, DWRITE_FONT_WEIGHT_MEDIUM, DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER, false, m_fontBody);
    mkFont(12.5f, DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_TEXT_ALIGNMENT_CENTER, DWRITE_PARAGRAPH_ALIGNMENT_CENTER, false, m_fontBodyCenter);
    mkFont(11.0f, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER, false, m_fontSmall);
    mkFont(11.0f, DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_TEXT_ALIGNMENT_CENTER, DWRITE_PARAGRAPH_ALIGNMENT_CENTER, false, m_fontSmallCenter);
    mkFont(12.5f, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_NEAR, true, m_fontDesc);
    mkFont(22.0f, DWRITE_FONT_WEIGHT_BOLD, DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER, false, m_fontSetupTitle);
    mkFont(14.5f, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_NEAR, true, m_fontSetupText);
    mkFont(14.5f, DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER, false, m_fontSetupChoice);
    mkFont(14.5f, DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_TEXT_ALIGNMENT_CENTER, DWRITE_PARAGRAPH_ALIGNMENT_CENTER, false, m_fontSetupButton);

    dc->CreateSolidColorBrush(D2D1::ColorF(1, 1, 1, 1), &m_brush);
    m_pinSprites.init(dc);  // optional: without it, pins keep the direct drawing
    return (m_brush != nullptr);
}

void UiRenderer::shutdown() {
    m_pinSprites.shutdown();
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
    m_fontDesc.Reset();
    m_dwrite.Reset();
    m_d2dFactory.Reset();
}

void UiRenderer::render(ID2D1DeviceContext* dc, OverlayAppState& st, IconAtlasManager& icons,
                        const PlayerTelemetry& tel, float viewW, float viewH) {
    st.viewW = viewW;
    st.viewH = viewH;
    st.buttons.clear();
    st.visiblePins.clear();
    st.trackerRect = D2D1::RectF(0.0f, 0.0f, 0.0f, 0.0f);

    dc->BeginDraw();
    dc->SetTransform(D2D1::Matrix3x2F::Identity());
    dc->Clear(D2D1::ColorF(0, 0, 0, 0));

    if (!tel.screenFadedOut) {
        // 1. Direct projection overlay onto the game's NATIVE world map!
        if (st.nativeMap.active) {
            if (st.cfg.overlayEnabled) {
                renderNativeMapPins(dc, st, icons, tel);
            }
            if (st.cfg.showMapBanner) {
                renderNativeMapBanner(dc, st);
            }
            if (st.cfg.showTracker && st.cfg.overlayEnabled) {
                renderCollectTracker(dc, st, icons);
            }
            if (st.cfg.cursorProbe > 0) {
                // Research: cyan = map centre, magenta = map manager +0x430 (pan target)
                auto mark = [&](double wx, double wy, uint32_t rgb, float r) {
                    float sx = 0.0f, sy = 0.0f;
                    if (!st.nativeMap.projectWorldToDip(wx, wy, st.viewW, st.viewH, sx, sy)) return;
                    m_brush->SetColor(rgba(rgb, 0.95f));
                    dc->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(sx, sy), r, r), m_brush.Get(), 2.0f);
                    dc->DrawLine(D2D1::Point2F(sx - r - 6.0f, sy), D2D1::Point2F(sx + r + 6.0f, sy), m_brush.Get(), 1.5f);
                    dc->DrawLine(D2D1::Point2F(sx, sy - r - 6.0f), D2D1::Point2F(sx, sy + r + 6.0f), m_brush.Get(), 1.5f);
                };
                mark(st.nativeMap.camCenterX, st.nativeMap.camCenterY, 0x38E8FF, 10.0f);
                mark(st.nativeMap.targetX, st.nativeMap.targetY, 0xFF2BD6, 6.0f);
            }
        } else if (!st.menuOpen && st.cfg.showNearbyHud && tel.valid) {
            renderNearbyHud(dc, st, icons, tel);
        }

        // 2. Floating Walkthrough Detail Card (shown when hovering a pin on native map OR pinning from menu)
        if (!(st.menuOpen && st.setupOpen) && st.activeDetailMarker().valid() &&
            ((st.nativeMap.active && st.cfg.overlayEnabled) || st.menuOpen)) {
            renderDetailCard(dc, st, icons, tel);
        }

        // 3. Compact Left-Side Control Menu (leaving the game's live native map visible beside it!)
        if (st.menuOpen && st.setupOpen) {
            renderSetup(dc, st);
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

void UiRenderer::renderMarkerIcon(ID2D1DeviceContext* dc, IconAtlasManager& icons, MapSource src,
                                  const Category* cat, float x, float y, float radius,
                                  bool collected, bool highlighted, float alpha) {
    float effAlpha = (collected ? 0.40f : 1.0f) * alpha;

    if (highlighted) {
        m_brush->SetColor(rgba(0xFF4DA6, 0.34f * alpha));
        dc->FillEllipse(D2D1::Ellipse(D2D1::Point2F(x, y), radius + 7.5f, radius + 7.5f), m_brush.Get());
        m_brush->SetColor(rgba(0x38E8FF, 0.96f * alpha));
        dc->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(x, y), radius + 4.2f, radius + 4.2f), m_brush.Get(), 2.2f);
    }

    ID2D1Bitmap* atlas = (src == MapSource::MapGenie) ? icons.mapgenieAtlas() : icons.gamerskyAtlas();
    const bool atlasCase = atlas && cat && cat->iconRect.valid();
    PinSprites::drawBody(dc, m_brush.Get(), atlas, cat, x, y, radius,
                         atlasCase ? 0.84f * effAlpha : 0.88f * effAlpha,
                         atlasCase ? 0.90f * effAlpha : effAlpha,
                         effAlpha);

    if (collected) {
        PinSprites::drawBadge(dc, m_brush.Get(), x, y, radius, 0.96f * alpha);
    }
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
    float alpha = st.cfg.overlayOpacity * (st.nativeMap.inInterior ? 0.35f : 1.0f);

    // Safe margin so icons don't overlap the game's very top/bottom edge HUD bars unnecessarily
    const float margin = 24.0f;
    if (st.visiblePins.capacity() < 512) st.visiblePins.reserve(512);

    // Candidate markers come from the dataset's world grid: only markers
    // inside the visible world rect (viewport + margin) are projected.
    // The rect is in display world coords; markers are stored without the
    // user's calibration offsets, so shift it back before querying. If the
    // rect cannot be computed, fall back to scanning every marker.
    double rectMinWx = 0.0, rectMinWy = 0.0, rectMaxWx = 0.0, rectMaxWy = 0.0;
    const bool haveRect = st.nativeMap.visibleWorldRect(st.viewW, st.viewH, margin,
                                                        rectMinWx, rectMinWy, rectMaxWx, rectMaxWy);
    if (haveRect) {
        rectMinWx -= st.cfg.offsetWx;
        rectMaxWx -= st.cfg.offsetWx;
        rectMinWy -= st.cfg.offsetWy;
        rectMaxWy -= st.cfg.offsetWy;
    }

    // Reused across frames and datasets (queryWorldRect and the fallback clear it).
    std::vector<int>& candidates = m_candidatesScratch;
    auto projectDataset = [&](const Dataset& ds) {
        if (!ds.loaded) return;
        if (haveRect) {
            ds.queryWorldRect(rectMinWx, rectMinWy, rectMaxWx, rectMaxWy, candidates);
        } else {
            candidates.clear();
            candidates.reserve(ds.markers.size());
            for (int i = 0; i < static_cast<int>(ds.markers.size()); ++i) candidates.push_back(i);
        }
        for (int i : candidates) {
            const auto& m = ds.markers[i];
            if (m.catIndex >= 0 && !ds.categories[m.catIndex].enabled) continue;
            bool coll = m.collectedCached;
            if (st.cfg.hideCollected && coll) continue;

            double wx = 0, wy = 0;
            st.markerWorldPos(m, wx, wy);
            float sx = 0, sy = 0;
            if (!st.nativeMap.projectWorldToDip(wx, wy, st.viewW, st.viewH, sx, sy)) continue;
            if (sx < -margin || sx > st.viewW + margin || sy < -margin || sy > st.viewH + margin) continue;

            MarkerRef ref{ds.source, i};
            st.visiblePins.push_back({ref, sx, sy, coll});

            if (ref == st.hoveredMarker || ref == st.pinnedMarker) continue;  // draw highlighted on top later
            const Category* cat = (m.catIndex >= 0) ? &ds.categories[m.catIndex] : nullptr;
            // One DrawBitmap per pin once its sprite exists (point 2 of #3);
            // the frame that first needs a sprite draws the pin directly.
            ID2D1Bitmap* atlas = (ds.source == MapSource::MapGenie) ? icons.mapgenieAtlas() : icons.gamerskyAtlas();
            if (!m_pinSprites.draw(dc, atlas, cat, sx, sy, baseR, coll, alpha)) {
                renderMarkerIcon(dc, icons, ds.source, cat, sx, sy, baseR, coll, false, alpha);
            }
        }
    };

    if (st.cfg.source == MapSource::Gamersky || st.cfg.source == MapSource::Both) projectDataset(st.data.gamersky);
    if (st.cfg.source == MapSource::MapGenie || st.cfg.source == MapSource::Both) projectDataset(st.data.mapgenie);

    // Draw Hovered marker & tooltip on top
    if (st.hoveredMarker.valid() && st.hoveredMarker != st.pinnedMarker) {
        if (const Marker* m = st.data.getMarker(st.hoveredMarker)) {
            double wx = 0, wy = 0;
            st.markerWorldPos(*m, wx, wy);
            float sx = 0, sy = 0;
            if (st.nativeMap.projectWorldToDip(wx, wy, st.viewW, st.viewH, sx, sy)) {
                const Category* cat = st.data.getCategory(st.hoveredMarker);
                renderMarkerIcon(dc, icons, st.hoveredMarker.source, cat, sx, sy, baseR,
                                 m->collectedCached, true, alpha);

                std::wstring tip = m->displayTitle();
                if (cat && !cat->displayName().empty()) {
                    tip = L"[" + cat->displayName() + L"] " + tip;
                }
                float w = std::clamp(static_cast<float>(tip.size()) * 11.5f + 22.0f, 110.0f, 360.0f);
                D2D1_RECT_F tr = D2D1::RectF(sx - w * 0.5f, sy - baseR - 34.0f, sx + w * 0.5f, sy - baseR - 10.0f);
                m_brush->SetColor(rgba(0x0B101C, 0.94f));
                dc->FillRoundedRectangle(D2D1::RoundedRect(tr, 5.0f, 5.0f), m_brush.Get());
                m_brush->SetColor(rgba(0x38E8FF, 0.90f));
                dc->DrawRoundedRectangle(D2D1::RoundedRect(tr, 5.0f, 5.0f), m_brush.Get(), 1.1f);
                m_brush->SetColor(rgba(0xFFFFFF, 1.0f));
                dc->DrawText(tip.c_str(), static_cast<UINT32>(tip.size()), m_fontSmallCenter.Get(), tr, m_brush.Get());
            }
        }
    }

    // Draw Pinned / Searched marker with pulsing neon beacon (or edge pointer if currently off-screen!)
    if (st.pinnedMarker.valid()) {
        if (const Marker* m = st.data.getMarker(st.pinnedMarker)) {
            double wx = 0, wy = 0;
            st.markerWorldPos(*m, wx, wy);
            float sx = 0, sy = 0;
            if (st.nativeMap.projectWorldToDip(wx, wy, st.viewW, st.viewH, sx, sy)) {
                bool onScreen = (sx >= 16.0f && sx <= st.viewW - 16.0f && sy >= 16.0f && sy <= st.viewH - 16.0f);
                float pulse = 0.5f + 0.5f * static_cast<float>(std::sin(st.animTime * 5.0));
                if (onScreen) {
                    m_brush->SetColor(rgba(0xFF4DA6, 0.25f + 0.35f * pulse));
                    dc->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(sx, sy), baseR + 10.0f + pulse * 8.0f, baseR + 10.0f + pulse * 8.0f),
                                    m_brush.Get(), 2.2f);
                    const Category* cat = st.data.getCategory(st.pinnedMarker);
                    renderMarkerIcon(dc, icons, st.pinnedMarker.source, cat, sx, sy, baseR + 3.0f,
                                     m->collectedCached, true, 1.0f);
                } else {
                    // Clamped directional edge indicator pointing toward off-screen pinned target
                    float ex = std::clamp(sx, 36.0f, st.viewW - 36.0f);
                    float ey = std::clamp(sy, 56.0f, st.viewH - 36.0f);
                    m_brush->SetColor(rgba(0xFF4DA6, 0.92f));
                    dc->FillEllipse(D2D1::Ellipse(D2D1::Point2F(ex, ey), 10.0f, 10.0f), m_brush.Get());
                    m_brush->SetColor(rgba(0xFFFFFF, 1.0f));
                    dc->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(ex, ey), 10.0f + pulse * 4.0f, 10.0f + pulse * 4.0f), m_brush.Get(), 1.6f);
                }
            }
        }
    }
}

void UiRenderer::renderNativeMapBanner(ID2D1DeviceContext* dc, OverlayAppState& st) {
    int coll = 0, total = 0;
    st.data.totalsFor(st.cfg.source, coll, total);

    const wchar_t* srcLbl = (st.cfg.source == MapSource::MapGenie)
        ? L"MapGenie EN"
        : (st.cfg.source == MapSource::Both
            ? tr(st, "ui.gamersky_mapgenie")
            : tr(st, "ui.gamersky_zh"));

    wchar_t buf[256];
    const wchar_t* visibility = st.cfg.overlayEnabled
        ? tr(st, "ui.on")
        : tr(st, "ui.hidden");
    std::swprintf(buf, 256, tr(st, "ui.leonida_overlay_ls_ls_zu_d"),
                  srcLbl, visibility, st.visiblePins.size(), coll, total,
                  MapDataStore::utf8ToWide(st.cfg.menuKeyName).c_str(),
                  MapDataStore::utf8ToWide(st.cfg.overlayToggleKeyName).c_str(), st.syncDelayMs());

    float w = std::min(st.viewW - 60.0f, 820.0f);
    float x = (st.viewW - w) * 0.5f;
    float y = 14.0f;
    D2D1_RECT_F r = D2D1::RectF(x, y, x + w, y + 30.0f);
    D2D1_ROUNDED_RECT rr = D2D1::RoundedRect(r, 15.0f, 15.0f);

    m_brush->SetColor(rgba(0x0A0F1A, 0.84f));
    dc->FillRoundedRectangle(rr, m_brush.Get());
    m_brush->SetColor(rgba(st.cfg.overlayEnabled ? 0x38E8FF : 0xFF6B6B, 0.72f));
    dc->DrawRoundedRectangle(rr, m_brush.Get(), 1.2f);
    m_brush->SetColor(rgba(0xE8F3FF, 0.96f));
    dc->DrawText(buf, static_cast<UINT32>(std::wcslen(buf)), m_fontSmallCenter.Get(), r, m_brush.Get());
}

void UiRenderer::drawPillButton(ID2D1DeviceContext* dc, OverlayAppState& st, int btnId,
                                const D2D1_RECT_F& r, const std::wstring& label,
                                bool active, bool hovered, uint32_t accentRgb) {
    if (st.menuOpen) st.buttons.push_back({btnId, r});
    D2D1_ROUNDED_RECT rr = D2D1::RoundedRect(r, 6.0f, 6.0f);
    if (active) {
        m_brush->SetColor(rgba(accentRgb, hovered ? 0.36f : 0.24f));
    } else {
        m_brush->SetColor(rgba(hovered ? 0x25324A : 0x161D2D, 0.92f));
    }
    dc->FillRoundedRectangle(rr, m_brush.Get());

    m_brush->SetColor(active ? rgba(accentRgb, 0.95f) : rgba(hovered ? 0x6E86B0 : 0x2B3850, 0.90f));
    dc->DrawRoundedRectangle(rr, m_brush.Get(), active ? 1.4f : 1.0f);

    m_brush->SetColor(active ? rgba(0xFFFFFF, 1.0f) : rgba(0xC8D6EA, 0.95f));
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
        dc->FillRoundedRectangle(D2D1::RoundedRect(field, 6.0f, 6.0f), m_brush.Get());
        m_brush->SetColor(rgba(0x38E8FF, 1.0f));
        dc->DrawRoundedRectangle(D2D1::RoundedRect(field, 6.0f, 6.0f), m_brush.Get(), 1.5f);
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
        m_brush->SetColor(rgba(0xE8F1FF, 1.0f));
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
void UiRenderer::renderSetup(ID2D1DeviceContext* dc, OverlayAppState& st) {
    const auto choices = setupChoices(st);
    const auto step = static_cast<SetupStep>(st.setupStep);
    const bool keys = step == SetupStep::Keys;
    const bool filter = step == SetupStep::Filter;  // many families, several ticked, and a name
    const int columns = choices.size() > 18 ? 3 : choices.size() > 4 ? 2 : 1;
    const int rows = keys ? 4 : static_cast<int>((choices.size() + columns - 1) / columns);
    constexpr float kW = 620.0f, kPad = 34.0f, kTop = 112.0f, kFoot = 92.0f;
    const float kRow = filter ? 34.0f : 42.0f, kGap = filter ? 6.0f : 9.0f;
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
    const D2D1_ROUNDED_RECT card = D2D1::RoundedRect(st.menuRect, 16.0f, 16.0f);
    m_brush->SetColor(rgba(0x0B101C, 0.98f));
    dc->FillRoundedRectangle(card, m_brush.Get());
    m_brush->SetColor(rgba(0x38E8FF, 0.78f));
    dc->DrawRoundedRectangle(card, m_brush.Get(), 1.5f);

    const float x0 = left + kPad, x1 = left + kW - kPad;
    if (!st.setupUpdatesOnly) {
        const int count = setupPageCount(st), shown = setupPageIndex(st);
        const float segment = (x1 - x0 - 44.0f - 6.0f * (count - 1)) / count;
        for (int i = 0; i < count; ++i) {
            const float sx = x0 + i * (segment + 6.0f);
            m_brush->SetColor(i <= shown ? rgba(0x38E8FF, 0.95f) : rgba(0x2B3850, 1.0f));
            dc->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(sx, top + 34.0f, sx + segment, top + 39.0f), 2.5f, 2.5f), m_brush.Get());
        }
    }
    const D2D1_RECT_F closeR = D2D1::RectF(x1 - 28.0f, top + 22.0f, x1, top + 50.0f);
    drawPillButton(dc, st, BTN_SETUP_CLOSE, closeR, L"✕", false, ptIn(closeR, st.mouseX, st.mouseY), 0xFF5E7E);

    const SetupPage page = setupPage(step);
    text(tr(st, page.title), m_fontSetupTitle.Get(), D2D1::RectF(x0, top + 64.0f, x1, top + 100.0f), 0xFFFFFF);
    float y = top + kTop;
    text(tr(st, page.text), m_fontSetupText.Get(), D2D1::RectF(x0, y, x1, y + kTextH), 0xB9C8E0);
    if (filter) {
        text(tr(st, "setup.filter.label"), m_fontSetupChoice.Get(), D2D1::RectF(x0, y + 50.0f, x0 + 130.0f, y + 84.0f), 0xE8F2FF);
        const D2D1_RECT_F field = D2D1::RectF(x0 + 138.0f, y + 50.0f, x1, y + 84.0f);
        st.buttons.push_back({BTN_SETUP_NAME, field});
        m_brush->SetColor(rgba(0x161E2F, 1.0f));
        dc->FillRoundedRectangle(D2D1::RoundedRect(field, 6.0f, 6.0f), m_brush.Get());
        m_brush->SetColor(rgba(st.setupNaming || ptIn(field, st.mouseX, st.mouseY) ? 0x38E8FF : 0x4A5F86, 1.0f));
        dc->DrawRoundedRectangle(D2D1::RoundedRect(field, 6.0f, 6.0f), m_brush.Get(), st.setupNaming ? 1.8f : 1.2f);
        text(st.setupFilterName + (st.setupNaming ? L"|" : L""), m_fontSetupChoice.Get(),
             D2D1::RectF(field.left + 12.0f, field.top, field.right - 10.0f, field.bottom), 0xFFFFFF);
    }
    y += kTextH;

    if (keys) {
        const std::pair<std::string, const char*> lines[] = {
            {st.cfg.menuKeyName, "setup.keys.menu"}, {st.cfg.quickCollectKeyName, "setup.keys.collect"},
            {st.cfg.quickTeleportKeyName, "setup.keys.teleport"}, {st.cfg.overlayToggleKeyName, "setup.keys.overlay"}};
        for (const auto& [key, what] : lines) {
            const D2D1_RECT_F k = D2D1::RectF(x0, y + 3.0f, x0 + 62.0f, y + kRow - 3.0f);
            m_brush->SetColor(rgba(0x1B2336, 1.0f));
            dc->FillRoundedRectangle(D2D1::RoundedRect(k, 7.0f, 7.0f), m_brush.Get());
            m_brush->SetColor(rgba(0x4A5F86, 1.0f));
            dc->DrawRoundedRectangle(D2D1::RoundedRect(k, 7.0f, 7.0f), m_brush.Get(), 1.2f);
            text(MapDataStore::utf8ToWide(key), m_fontSetupButton.Get(), k, 0x38E8FF);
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
        m_brush->SetColor(choices[i].active ? rgba(0x38E8FF, 1.0f) : rgba(0x5A6C8C, 1.0f));
        const D2D1_POINT_2F at = D2D1::Point2F(cx + (filter ? 18.0f : 23.0f), cy + kRow * 0.5f);
        if (filter) {  // a box: several can be ticked
            const D2D1_ROUNDED_RECT box = D2D1::RoundedRect(D2D1::RectF(at.x - 7.5f, at.y - 7.5f, at.x + 7.5f, at.y + 7.5f), 3.0f, 3.0f);
            dc->DrawRoundedRectangle(box, m_brush.Get(), 1.6f);
            if (choices[i].active) {
                dc->FillRoundedRectangle(box, m_brush.Get());
                m_brush->SetColor(rgba(0x0B101C, 1.0f));
                dc->DrawLine(D2D1::Point2F(at.x - 4.0f, at.y), D2D1::Point2F(at.x - 1.0f, at.y + 3.2f), m_brush.Get(), 2.2f);
                dc->DrawLine(D2D1::Point2F(at.x - 1.0f, at.y + 3.2f), D2D1::Point2F(at.x + 4.4f, at.y - 3.6f), m_brush.Get(), 2.2f);
            }
        } else {
            dc->DrawEllipse(D2D1::Ellipse(at, 8.0f, 8.0f), m_brush.Get(), 1.8f);
            if (choices[i].active) dc->FillEllipse(D2D1::Ellipse(at, 4.2f, 4.2f), m_brush.Get());
        }
        text(choices[i].label, (filter ? m_fontBody : m_fontSetupChoice).Get(),
             D2D1::RectF(cx + (filter ? 34.0f : 44.0f), cy, r.right - (filter ? 6.0f : 12.0f), r.bottom),
             choices[i].active ? 0xFFFFFF : 0xC8D6EA);
    }

    const float by = st.menuRect.bottom - 64.0f;
    const auto button = [&](int id, const D2D1_RECT_F& r, const std::wstring& label, bool main) {
        drawPillButton(dc, st, id, r, L"", main, ptIn(r, st.mouseX, st.mouseY), 0xFF4DA6);
        text(label, m_fontSetupButton.Get(), r, 0xFFFFFF);
    };
    if (!st.setupUpdatesOnly && st.setupStep > 0) {
        button(BTN_SETUP_BACK, D2D1::RectF(x0, by, x0 + 140.0f, by + 38.0f), tr(st, "setup.back"), false);
    }
    button(BTN_SETUP_NEXT, D2D1::RectF(x1 - 180.0f, by, x1, by + 38.0f),
           tr(st, st.setupUpdatesOnly ? "setup.ok" : setupAtEnd(st) ? "setup.start" : "setup.next"), true);
}

void UiRenderer::renderControlMenu(ID2D1DeviceContext* dc, OverlayAppState& st, IconAtlasManager& icons,
                                   const PlayerTelemetry& tel) {
    float op = st.cfg.menuOpacity;
    float panelW = std::clamp(st.viewW * 0.21f, 330.0f, 395.0f);
    float marginX = 20.0f;
    float marginY = 54.0f;
    st.menuRect = D2D1::RectF(marginX, marginY, marginX + panelW, st.viewH - 26.0f);

    D2D1_ROUNDED_RECT panelRR = D2D1::RoundedRect(st.menuRect, 12.0f, 12.0f);
    m_brush->SetColor(rgba(0x0B101C, 0.95f * op));
    dc->FillRoundedRectangle(panelRR, m_brush.Get());
    m_brush->SetColor(rgba(0x38E8FF, 0.78f));
    dc->DrawRoundedRectangle(panelRR, m_brush.Get(), 1.5f);

    float x0 = st.menuRect.left + 12.0f;
    float x1 = st.menuRect.right - 12.0f;
    float y = st.menuRect.top + 12.0f;

    if (!st.newerVersion.empty()) {  // above the panel, until the player has it
        const D2D1_RECT_F up = D2D1::RectF(st.menuRect.left, 18.0f, st.menuRect.right, 46.0f);
        m_brush->SetColor(rgba(0x0B101C, 0.97f));  // the pill alone lets the pins through
        dc->FillRoundedRectangle(D2D1::RoundedRect(up, 6.0f, 6.0f), m_brush.Get());
        drawPillButton(dc, st, BTN_OPEN_RELEASE_PAGE, up,
                       tr(st, "update.available") + st.newerVersion + L"  ·  " + tr(st, "update.open"),
                       true, ptIn(up, st.mouseX, st.mouseY), 0x38D9A9);
    }

    // Header: Title, language selector and close button
    std::wstring titleStr = tr(st, "ui.leonida_overlay");
    m_brush->SetColor(rgba(0x38E8FF, 1.0f));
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
        : tr(st, "ui.open_world_map_hint");
    m_brush->SetColor(st.nativeMap.active ? rgba(0x38D9A9, 0.96f) : rgba(0x9BB0CE, 0.90f));
    dc->DrawText(syncText.c_str(), static_cast<UINT32>(syncText.size()), m_fontSmall.Get(),
                 D2D1::RectF(x0, y, x1, y + 18.0f), m_brush.Get());
    y += 24.0f;

    // 3 Menu Tabs: Filters | Search | Settings
    float tabW = (x1 - x0 - 10.0f) / 3.0f;
    auto tabBtn = [&](int idx, int id, const std::wstring& lbl, MenuTab tab) {
        D2D1_RECT_F r = D2D1::RectF(x0 + idx * (tabW + 5.0f), y, x0 + idx * (tabW + 5.0f) + tabW, y + 28.0f);
        drawPillButton(dc, st, id, r, lbl, st.activeTab == tab, ptIn(r, st.mouseX, st.mouseY), 0xFF4DA6);
    };
    tabBtn(0, BTN_TAB_FILTERS,  tr(st, "ui.filters"), MenuTab::Filters);
    tabBtn(1, BTN_TAB_SEARCH,   tr(st, "ui.search"), MenuTab::Search);
    tabBtn(2, BTN_TAB_SETTINGS, tr(st, "ui.settings"), MenuTab::Settings);
    y += 36.0f;

    // Tab-specific top controls
    if (st.activeTab == MenuTab::Filters) {
        // Source selector row
        float sw = (x1 - x0 - 10.0f) / 3.0f;
        auto sbtn = [&](int idx, int id, const std::wstring& lbl, MapSource s, uint32_t acc) {
            D2D1_RECT_F r = D2D1::RectF(x0 + idx * (sw + 5.0f), y, x0 + idx * (sw + 5.0f) + sw, y + 26.0f);
            drawPillButton(dc, st, id, r, lbl, st.cfg.source == s, ptIn(r, st.mouseX, st.mouseY), acc);
        };
        sbtn(0, BTN_SRC_GAMERSKY, tr(st, "ui.gamersky"), MapSource::Gamersky, 0xFF4DA6);
        sbtn(1, BTN_SRC_MAPGENIE, L"MapGenie",                        MapSource::MapGenie, 0x38E8FF);
        sbtn(2, BTN_SRC_BOTH,     tr(st, "ui.merged"),  MapSource::Both,     0xC070FF);
        y += 32.0f;

        // Preset buttons row
        float pw = (x1 - x0 - 12.0f) / 4.0f;
        auto pbtn = [&](int idx, int id, const std::wstring& lbl, bool act, uint32_t acc) {
            D2D1_RECT_F r = D2D1::RectF(x0 + idx * (pw + 4.0f), y, x0 + idx * (pw + 4.0f) + pw, y + 25.0f);
            drawPillButton(dc, st, id, r, lbl, act, ptIn(r, st.mouseX, st.mouseY), acc);
        };
        pbtn(0, BTN_PRESET_CORE,    tr(st, "ui.core"), false, 0xFF4DA6);
        pbtn(1, BTN_PRESET_ALL,     tr(st, "ui.all"),     false, 0x38D9A9);
        pbtn(2, BTN_PRESET_NONE,    tr(st, "ui.none"),     false, 0xFF6B6B);
        pbtn(3, BTN_HIDE_COLLECTED, tr(st, "ui.unseen"), st.cfg.hideCollected, 0xFFAA3B);
        y += 29.0f;
        y = renderUserPresets(dc, st, x0, x1, y) + 3.0f;
    } else if (st.activeTab == MenuTab::Search) {
        // Search box
        D2D1_RECT_F sr = D2D1::RectF(x0, y, x1 - (st.searchW.empty() ? 0.0f : 28.0f), y + 30.0f);
        st.buttons.push_back({BTN_SEARCH_BOX, sr});
        m_brush->SetColor(rgba(0x161E2F, 0.96f));
        dc->FillRoundedRectangle(D2D1::RoundedRect(sr, 6.0f, 6.0f), m_brush.Get());
        m_brush->SetColor(st.searchFocused ? rgba(0x38E8FF, 1.0f) : rgba(0x2F3F5E, 1.0f));
        dc->DrawRoundedRectangle(D2D1::RoundedRect(sr, 6.0f, 6.0f), m_brush.Get(), st.searchFocused ? 1.5f : 1.0f);

        std::wstring disp = st.searchW.empty()
            ? (st.searchFocused ? L"|" : tr(st, "ui.search_markers_categories_or_click"))
            : (st.searchFocused ? (st.searchW + L"|") : st.searchW);
        m_brush->SetColor(st.searchW.empty() ? rgba(0x7084A6, 0.95f) : rgba(0xFFFFFF, 1.0f));
        dc->DrawText(disp.c_str(), static_cast<UINT32>(disp.size()), m_fontBody.Get(),
                     D2D1::RectF(sr.left + 9.0f, sr.top, sr.right - 8.0f, sr.bottom), m_brush.Get());
        if (!st.searchW.empty()) {
            D2D1_RECT_F clr = D2D1::RectF(x1 - 24.0f, y + 2.0f, x1, y + 28.0f);
            drawPillButton(dc, st, BTN_SEARCH_CLEAR, clr, L"✕", false, ptIn(clr, st.mouseX, st.mouseY), 0xFF5E7E);
        }
        y += 36.0f;

        // Quick tags row
        float tw = (x1 - x0 - 16.0f) / 5.0f;
        bool useEnTags = (st.cfg.source == MapSource::MapGenie) || (st.cfg.source == MapSource::Both && !st.cfg.isChinese());
        const wchar_t* const* tags = useEnTags ? kQuickTagsEn : kQuickTagsZh;
        const char* const* labelKeys = useEnTags ? kQuickTagLabelsEn : kQuickTagLabelsZh;
        for (int i = 0; i < 5; ++i) {
            D2D1_RECT_F r = D2D1::RectF(x0 + i * (tw + 4.0f), y, x0 + i * (tw + 4.0f) + tw, y + 24.0f);
            drawPillButton(dc, st, BTN_QUICK_TAG_0 + i, r, tr(st, labelKeys[i]), st.searchW == tags[i],
                           ptIn(r, st.mouseX, st.mouseY), 0x38E8FF);
        }
        y += 30.0f;
    }

    // Bottom footer hints inside menu panel
    float footerH = 44.0f;
    D2D1_RECT_F footR = D2D1::RectF(st.menuRect.left + 10.0f, st.menuRect.bottom - footerH,
                                    st.menuRect.right - 10.0f, st.menuRect.bottom - 6.0f);

    // Scrollable main list region
    st.rebuildMenuRows(tel);
    st.listRect = D2D1::RectF(st.menuRect.left + 6.0f, y, st.menuRect.right - 6.0f, footR.top - 6.0f);
    float listH = std::max(1.0f, st.listRect.bottom - st.listRect.top);
    float totalH = static_cast<float>(st.menuRows.size()) * kRowH;
    st.listMaxScroll = std::max(0.0f, totalH - listH);
    st.listScroll = std::clamp(st.listScroll, 0.0f, st.listMaxScroll);

    dc->PushAxisAlignedClip(st.listRect, D2D1_ANTIALIAS_MODE_ALIASED);

    int firstRow = std::max(0, static_cast<int>(st.listScroll / kRowH));
    int lastRow  = std::min(static_cast<int>(st.menuRows.size()) - 1,
                            static_cast<int>((st.listScroll + listH) / kRowH) + 1);

    for (int i = firstRow; i <= lastRow; ++i) {
        const auto& row = st.menuRows[i];
        float ry0 = st.listRect.top + i * kRowH - st.listScroll;
        D2D1_RECT_F rr = D2D1::RectF(st.listRect.left + 4.0f, ry0 + 1.0f,
                                     st.listRect.right - 8.0f, ry0 + kRowH - 2.0f);

        bool hovered = ptIn(rr, st.mouseX, st.mouseY) && ptIn(st.listRect, st.mouseX, st.mouseY);

        if (hovered) {
            m_brush->SetColor(rgba(0x1C2840, 0.94f));
            dc->FillRoundedRectangle(D2D1::RoundedRect(rr, 5.0f, 5.0f), m_brush.Get());
        } else if (row.kind == MenuListRow::Kind::Group || row.kind == MenuListRow::Kind::SettingItem) {
            m_brush->SetColor(rgba(0x131B2C, 0.85f));
            dc->FillRoundedRectangle(D2D1::RoundedRect(rr, 5.0f, 5.0f), m_brush.Get());
        }

        if (row.kind == MenuListRow::Kind::Group) {
            const auto& ds = st.data.datasetFor(row.source);
            const auto& g = ds.groups[row.groupIdx];
            int enabledCats = 0;
            for (int ci : g.categoryIndices) if (ds.categories[ci].enabled) ++enabledCats;

            m_brush->SetColor(rgba(g.rgb, 0.95f));
            dc->FillRectangle(D2D1::RectF(rr.left + 3.0f, rr.top + 5.0f, rr.left + 6.0f, rr.bottom - 5.0f), m_brush.Get());

            std::wstring label = (g.expanded ? L"▾ " : L"▸ ") + g.displayName();
            if (st.cfg.source == MapSource::Both) {
                label += (row.source == MapSource::Gamersky) ? tr(st, "ui.gs") : L" [MG]";
            }
            m_brush->SetColor(rgba(0xEDF5FF, 1.0f));
            dc->DrawText(label.c_str(), static_cast<UINT32>(label.size()), m_fontBody.Get(),
                         D2D1::RectF(rr.left + 12.0f, rr.top, rr.right - 68.0f, rr.bottom), m_brush.Get());

            wchar_t cnt[32];
            std::swprintf(cnt, 32, L"%d/%zu", enabledCats, g.categoryIndices.size());
            D2D1_RECT_F br = D2D1::RectF(rr.right - 58.0f, rr.top + 4.0f, rr.right - 6.0f, rr.bottom - 4.0f);
            m_brush->SetColor(enabledCats > 0 ? rgba(0x38E8FF, 0.26f) : rgba(0x192132, 0.90f));
            dc->FillRoundedRectangle(D2D1::RoundedRect(br, 4.0f, 4.0f), m_brush.Get());
            m_brush->SetColor(enabledCats > 0 ? rgba(0x38E8FF, 1.0f) : rgba(0x6E80A0, 1.0f));
            dc->DrawText(cnt, static_cast<UINT32>(std::wcslen(cnt)), m_fontSmallCenter.Get(), br, m_brush.Get());
        } else if (row.kind == MenuListRow::Kind::Category) {
            const auto& ds = st.data.datasetFor(row.source);
            const auto& c = ds.categories[row.catIdx];
            D2D1_RECT_F cb = D2D1::RectF(rr.left + 16.0f, rr.top + 7.5f, rr.left + 29.0f, rr.top + 20.5f);
            if (c.enabled) {
                m_brush->SetColor(rgba(c.rgb, 0.95f));
                dc->FillRoundedRectangle(D2D1::RoundedRect(cb, 3.0f, 3.0f), m_brush.Get());
                m_brush->SetColor(rgba(0x090D16, 1.0f));
                dc->DrawLine(D2D1::Point2F(cb.left + 2.5f, cb.top + 6.5f), D2D1::Point2F(cb.left + 5.2f, cb.top + 9.5f), m_brush.Get(), 1.8f);
                dc->DrawLine(D2D1::Point2F(cb.left + 5.2f, cb.top + 9.5f), D2D1::Point2F(cb.left + 10.2f, cb.top + 3.2f), m_brush.Get(), 1.8f);
            } else {
                m_brush->SetColor(rgba(0x475A7B, 0.90f));
                dc->DrawRoundedRectangle(D2D1::RoundedRect(cb, 3.0f, 3.0f), m_brush.Get(), 1.2f);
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
                    std::wstring dstr = formatDist(distanceMeters(tel.wx, tel.wy, wx, wy));
                    m_brush->SetColor(rgba(0x38E8FF, 0.92f));
                    dc->DrawText(dstr.c_str(), static_cast<UINT32>(dstr.size()), m_fontSmallCenter.Get(),
                                 D2D1::RectF(rr.right - 58.0f, rr.top, rr.right - 4.0f, rr.bottom), m_brush.Get());
                }
            }
        } else if (row.kind == MenuListRow::Kind::SettingItem) {
            std::wstring name, val;
            bool on = false;
            int minusBtnId = BTN_NONE;
            int plusBtnId = BTN_NONE;
            wchar_t vbuf[64];
            switch (row.settingId) {
                case SET_UI_LANGUAGE:
                    name = tr(st, "ui.language"); on = true;
                    val = st.texts.displayName().c_str(); break;
                case SET_OVERLAY_ENABLED:
                    name = tr(st, "ui.native_map_marker_overlay");
                    on = st.cfg.overlayEnabled; val = on ? tr(st, "ui.on_2") : tr(st, "ui.off"); break;
                case SET_DETAIL_ON_HOVER:
                    name = tr(st, "ui.show_detail_card_on_hover");
                    on = st.cfg.showDetailOnHover; val = on ? tr(st, "ui.on_2") : tr(st, "ui.off"); break;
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
                case SET_SETUP_GUIDE:
                    name = tr(st, "ui.setup_guide");
                    on = false; val = tr(st, "ui.open"); break;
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
                    name = tr(st, "ui.motion_sync_delay");
                    on = (st.syncDelayMs() != 0);
                    minusBtnId = SET_SYNC_DELAY_MINUS; plusBtnId = SET_SYNC_DELAY_PLUS;
                    std::swprintf(vbuf, 64, L"%dms", st.syncDelayMs()); val = vbuf; break;
                case SET_ICON_SCALE:
                    name = tr(st, "ui.marker_icon_scale"); on = true;
                    std::swprintf(vbuf, 64, L"%.2fx", st.cfg.iconScale); val = vbuf; break;
                case SET_OVERLAY_OPACITY:
                    name = tr(st, "ui.marker_opacity"); on = true;
                    std::swprintf(vbuf, 64, L"%.0f%%", st.cfg.overlayOpacity * 100.0f); val = vbuf; break;
                case SET_OFFSET_X_PLUS:
                    name = tr(st, "ui.world_x_offset_10m"); on = (st.cfg.offsetWx != 0.0);
                    minusBtnId = SET_OFFSET_X_MINUS; plusBtnId = SET_OFFSET_X_PLUS;
                    std::swprintf(vbuf, 64, L"%+.0fm", st.cfg.offsetWx); val = vbuf; break;
                case SET_OFFSET_Y_PLUS:
                    name = tr(st, "ui.world_y_offset_10m"); on = (st.cfg.offsetWy != 0.0);
                    minusBtnId = SET_OFFSET_Y_MINUS; plusBtnId = SET_OFFSET_Y_PLUS;
                    std::swprintf(vbuf, 64, L"%+.0fm", st.cfg.offsetWy); val = vbuf; break;
                case SET_OFFSET_RESET:
                    name = tr(st, "ui.reset_offset_sync_delay");
                    on = false; val = tr(st, "ui.reset"); break;
                default: break;
            }

            if (minusBtnId != BTN_NONE && plusBtnId != BTN_NONE) {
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
                m_brush->SetColor(on ? rgba(0x38D9A9, 0.24f) : rgba(0x1B2336, 0.92f));
                dc->FillRoundedRectangle(D2D1::RoundedRect(vr, 4.0f, 4.0f), m_brush.Get());
                m_brush->SetColor(on ? rgba(0x38D9A9, 1.0f) : rgba(0x95A9C8, 1.0f));
                dc->DrawText(val.c_str(), static_cast<UINT32>(val.size()), m_fontSmallCenter.Get(), vr, m_brush.Get());
            } else {
                m_brush->SetColor(rgba(0xE8F2FF, 1.0f));
                dc->DrawText(name.c_str(), static_cast<UINT32>(name.size()), m_fontSmall.Get(),
                             D2D1::RectF(rr.left + 12.0f, rr.top, rr.right - 78.0f, rr.bottom), m_brush.Get());

                D2D1_RECT_F vr = D2D1::RectF(rr.right - 72.0f, rr.top + 4.0f, rr.right - 6.0f, rr.bottom - 4.0f);
                m_brush->SetColor(on ? rgba(0x38D9A9, 0.25f) : rgba(0x1B2336, 0.92f));
                dc->FillRoundedRectangle(D2D1::RoundedRect(vr, 4.0f, 4.0f), m_brush.Get());
                m_brush->SetColor(on ? rgba(0x38D9A9, 1.0f) : rgba(0x95A9C8, 1.0f));
                dc->DrawText(val.c_str(), static_cast<UINT32>(val.size()), m_fontSmallCenter.Get(), vr, m_brush.Get());
            }
        }
    }

    // Scrollbar thumb
    if (st.listMaxScroll > 1.0f) {
        float thumbH = std::max(26.0f, listH * (listH / totalH));
        float thumbY = st.listRect.top + (st.listScroll / st.listMaxScroll) * (listH - thumbH);
        m_brush->SetColor(rgba(0x38E8FF, 0.45f));
        dc->FillRoundedRectangle(D2D1::RoundedRect(
            D2D1::RectF(st.listRect.right - 5.0f, thumbY, st.listRect.right - 1.0f, thumbY + thumbH),
            2.0f, 2.0f), m_brush.Get());
    }
    dc->PopAxisAlignedClip();

    // Menu Footer: Keyboard & Mouse prompt summary
    m_brush->SetColor(rgba(0x24314A, 1.0f));
    dc->DrawLine(D2D1::Point2F(st.menuRect.left + 10.0f, footR.top),
                 D2D1::Point2F(st.menuRect.right - 10.0f, footR.top), m_brush.Get(), 1.0f);
    std::wstring footTxt = tr(st, "ui.click_map_to_return_tab_source");
    m_brush->SetColor(rgba(0x8FA5C8, 0.95f));
    dc->DrawText(footTxt.c_str(), static_cast<UINT32>(footTxt.size()), m_fontSmallCenter.Get(), footR, m_brush.Get());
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
    float cardH = st.menuOpen ? 410.0f : 310.0f;
    st.detailRect = D2D1::RectF(st.viewW - cardW - 22.0f, 58.0f, st.viewW - 22.0f, 58.0f + cardH);
    // Keep the card beside the collection tracker instead of on top of it.
    const auto& tk = st.trackerRect;
    if (tk.right > tk.left && tk.left < st.detailRect.right && tk.right > st.detailRect.left &&
        tk.top < st.detailRect.bottom && tk.bottom > st.detailRect.top) {
        const float right = tk.left - 10.0f;
        st.detailRect.left = right - cardW;
        st.detailRect.right = right;
    }

    D2D1_ROUNDED_RECT rr = D2D1::RoundedRect(st.detailRect, 10.0f, 10.0f);
    m_brush->SetColor(rgba(0x0C1220, 0.94f));
    dc->FillRoundedRectangle(rr, m_brush.Get());
    m_brush->SetColor(rgba(cat ? cat->rgb : 0x38E8FF, 0.85f));
    dc->DrawRoundedRectangle(rr, m_brush.Get(), 1.4f);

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
    m_brush->SetColor(rgba(cat ? cat->rgb : 0x38E8FF, 1.0f));
    dc->DrawText(catLine.c_str(), static_cast<UINT32>(catLine.size()), m_fontSmall.Get(),
                 D2D1::RectF(x0 + 34.0f, y, x1 - 28.0f, y + 16.0f), m_brush.Get());

    if (st.menuOpen && isPinned) {
        D2D1_RECT_F cr = D2D1::RectF(x1 - 24.0f, y - 2.0f, x1, y + 20.0f);
        drawPillButton(dc, st, BTN_DETAIL_UNPIN, cr, L"✕", false, ptIn(cr, st.mouseX, st.mouseY), 0xFF5E7E);
    }

    m_brush->SetColor(rgba(0xFFFFFF, 1.0f));
    const auto& title = m->displayTitle();
    dc->DrawText(title.c_str(), static_cast<UINT32>(title.size()), m_fontTitle.Get(),
                 D2D1::RectF(x0 + 34.0f, y + 16.0f, x1 - 24.0f, y + 38.0f), m_brush.Get());
    y += 44.0f;

    double wx = 0, wy = 0;
    st.markerWorldPos(*m, wx, wy);
    wchar_t meta[128];
    const wchar_t* status = coll ? tr(st, "ui.collected")
                                 : tr(st, "ui.uncollected");
    if (tel.valid) {
        std::swprintf(meta, 128, tr(st, "ui.coords_0f_0f_dist_ls_ls"),
                      wx, wy, formatDist(distanceMeters(tel.wx, tel.wy, wx, wy)).c_str(), status);
    } else {
        std::swprintf(meta, 128, tr(st, "ui.coords_0f_0f_ls"), wx, wy, status);
    }
    m_brush->SetColor(coll ? rgba(0x38D9A9, 0.96f) : rgba(0x95B2D6, 0.95f));
    dc->DrawText(meta, static_cast<UINT32>(std::wcslen(meta)), m_fontSmall.Get(),
                 D2D1::RectF(x0, y, x1, y + 18.0f), m_brush.Get());
    y += 22.0f;

    m_brush->SetColor(rgba(0x24314A, 1.0f));
    dc->DrawLine(D2D1::Point2F(x0, y), D2D1::Point2F(x1, y), m_brush.Get(), 1.0f);
    y += 8.0f;

    float bottomReserved = st.menuOpen ? 76.0f : 34.0f;
    D2D1_RECT_F descClip = D2D1::RectF(x0, y, x1, st.detailRect.bottom - bottomReserved - 8.0f);
    dc->PushAxisAlignedClip(descClip, D2D1_ANTIALIAS_MODE_ALIASED);
    const auto& description = m->displayDescription();
    std::wstring body = description.empty()
        ? tr(st, "ui.no_extra_guide_text_for_this")
        : description;
    m_brush->SetColor(description.empty() ? rgba(0x7083A3, 0.90f) : rgba(0xDCE8F8, 0.96f));
    dc->DrawText(body.c_str(), static_cast<UINT32>(body.size()), m_fontDesc.Get(),
                 D2D1::RectF(descClip.left, descClip.top - st.detailScroll, descClip.right, descClip.top - st.detailScroll + 1200.0f),
                 m_brush.Get());
    dc->PopAxisAlignedClip();

    if (st.menuOpen) {
        float by1 = st.detailRect.bottom - bottomReserved;
        float halfW = (x1 - x0 - 8.0f) * 0.5f;
        D2D1_RECT_F collR = D2D1::RectF(x0, by1, x0 + halfW, by1 + 32.0f);
        D2D1_RECT_F tpR   = D2D1::RectF(x0 + halfW + 8.0f, by1, x1, by1 + 32.0f);
        drawPillButton(dc, st, BTN_DETAIL_COLLECT, collR,
                       coll ? tr(st, "ui.collected_c")
                            : tr(st, "ui.mark_collected_c"),
                       coll, ptIn(collR, st.mouseX, st.mouseY), 0x38D9A9);
        drawPillButton(dc, st, BTN_DETAIL_TELEPORT, tpR,
                       tr(st, "ui.teleport_here_g"),
                       true, ptIn(tpR, st.mouseX, st.mouseY), 0xFF4DA6);

        float by2 = by1 + 38.0f;
        D2D1_RECT_F calR = D2D1::RectF(x0, by2, x1, by2 + 26.0f);
        drawPillButton(dc, st, BTN_DETAIL_ALIGN_PLAYER, calR,
                       tr(st, "ui.calibrate_align_this_pin_to_player"),
                       false, ptIn(calR, st.mouseX, st.mouseY), 0xFFAA3B);
    } else {
        // Non-intrusive quick shortcut hint bar while hovering over native game map
        D2D1_RECT_F hr = D2D1::RectF(x0, st.detailRect.bottom - 30.0f, x1, st.detailRect.bottom - 6.0f);
        m_brush->SetColor(rgba(0x162033, 0.90f));
        dc->FillRoundedRectangle(D2D1::RoundedRect(hr, 5.0f, 5.0f), m_brush.Get());
        wchar_t qh[128];
        std::swprintf(qh, 128, tr(st, "ui.ls_toggle_collected_ls_teleport"),
                      MapDataStore::utf8ToWide(st.cfg.quickCollectKeyName).c_str(),
                      MapDataStore::utf8ToWide(st.cfg.quickTeleportKeyName).c_str());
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
    D2D1_ROUNDED_RECT prr = D2D1::RoundedRect(panel, 10.0f, 10.0f);
    m_brush->SetColor(rgba(0x0C1220, 0.90f));
    dc->FillRoundedRectangle(prr, m_brush.Get());
    m_brush->SetColor(grabbable ? rgba(0xFF4DA6, 0.95f) : rgba(0x38E8FF, 0.70f));
    dc->DrawRoundedRectangle(prr, m_brush.Get(), grabbable ? 2.0f : 1.2f);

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
            m_brush->SetColor(rgba(done ? 0x38D9A9 : g.rgb, 0.95f));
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
            if (m.catIndex >= 0 && !ds.categories[m.catIndex].enabled) continue;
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
    if (nearItems.empty()) return;

    std::sort(nearItems.begin(), nearItems.end(), [](const NearItem& a, const NearItem& b) { return a.dist < b.dist; });
    int showN = std::min(3, static_cast<int>(nearItems.size()));

    float w = 270.0f;
    float h = 28.0f + showN * 28.0f + 8.0f;
    D2D1_RECT_F r = D2D1::RectF(st.viewW - w - 20.0f, 20.0f, st.viewW - 20.0f, 20.0f + h);
    m_brush->SetColor(rgba(0x0B101C, 0.80f));
    dc->FillRoundedRectangle(D2D1::RoundedRect(r, 9.0f, 9.0f), m_brush.Get());
    m_brush->SetColor(rgba(0x38E8FF, 0.60f));
    dc->DrawRoundedRectangle(D2D1::RoundedRect(r, 9.0f, 9.0f), m_brush.Get(), 1.1f);

    std::wstring nearTitle = tr(st, "ui.nearby_collectibles");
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
        std::wstring ds = formatDist(it.dist);
        m_brush->SetColor(rgba(0x38D9A9, 0.95f));
        dc->DrawText(ds.c_str(), static_cast<UINT32>(ds.size()), m_fontSmallCenter.Get(),
                     D2D1::RectF(r.right - 58.0f, ry, r.right - 6.0f, ry + 26.0f), m_brush.Get());
    }
}

void UiRenderer::renderToast(ID2D1DeviceContext* dc, const OverlayAppState& st) {
    float tw = std::clamp(static_cast<float>(st.toastText.size()) * 14.0f + 44.0f, 200.0f, 540.0f);
    float tx = (st.viewW - tw) * 0.5f;
    float ty = 54.0f;
    D2D1_RECT_F tr = D2D1::RectF(tx, ty, tx + tw, ty + 34.0f);
    D2D1_ROUNDED_RECT trr = D2D1::RoundedRect(tr, 17.0f, 17.0f);
    float a = static_cast<float>(std::min(1.0, st.toastTimer * 2.0));
    m_brush->SetColor(rgba(0x0E1626, 0.94f * a));
    dc->FillRoundedRectangle(trr, m_brush.Get());
    m_brush->SetColor(rgba(0x38E8FF, 0.90f * a));
    dc->DrawRoundedRectangle(trr, m_brush.Get(), 1.3f);
    m_brush->SetColor(rgba(0xFFFFFF, a));
    dc->DrawText(st.toastText.c_str(), static_cast<UINT32>(st.toastText.size()), m_fontBodyCenter.Get(), tr, m_brush.Get());
}

}  // namespace lmap
