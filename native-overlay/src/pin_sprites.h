#pragma once
#include <d2d1_1.h>
#include <wrl/client.h>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <unordered_map>
#include <vector>
#include "map_data.h"

namespace lmap {

// Pre-rendered pin sprites (point 2 of issue #3).
//
// Drawing one pin costs 3 Direct2D calls (background ellipse, category ring,
// atlas icon), 6 when the pin is collected (badge). Measured in game that is
// ~6.1 us per icon, and it dominates the pins pass as soon as a few hundred
// icons are on screen. A pin only depends on its category, its collected
// state and its radius, so each combination is rendered once into a small
// bitmap and the per-frame work becomes one DrawBitmap per pin.
//
// The radius varies continuously with the zoom, so sprites are keyed by a
// 0.5 px radius tier and drawn scaled to the exact radius: the size stays
// continuous, only the ring width is off by a few percent at most. Sprites
// are rendered at twice the size and drawn down, which keeps the edges as
// clean as the direct vector drawing.
//
// Alpha: the direct drawing uses effAlpha = (collected ? 0.40 : 1) * alpha
// for the body but 0.96 * alpha for the collected badge. A sprite is drawn
// with opacity = alpha, so the 0.40 factor is baked into the collected
// variant's body while its badge stays at 0.96. In premultiplied space,
// drawing the shapes into the sprite and then the sprite with an opacity
// gives the same result as drawing the shapes directly with scaled alphas.
//
// Sprites are built after the frame that first needed them (buildPending,
// called outside the main BeginDraw), a few per frame: a zoom step asks for
// dozens at once. Meanwhile the pin's last sprite stands in, drawn at the
// right size; without any, the pin is drawn directly. The cache keeps the
// current tier and its neighbours only, so zooming does not grow it without
// bound. Budget per frame by Mathieux83 (issue #5).

inline int pinSpriteTier(float radius) {
    return static_cast<int>(std::lround(radius * 2.0f));
}

inline float pinSpriteTierRadius(int tier) {
    return static_cast<float>(tier) * 0.5f;
}

// Half size of the square a pin of this radius fits in: the ring reaches
// radius + 1.6 (+ half its 1.3 stroke), the collected badge reaches
// 0.72 * radius + 4.4. One extra pixel keeps the antialiasing inside.
inline float pinSpriteHalf(float radius) {
    const float ring = radius + 1.6f + 0.65f;
    const float badge = radius * 0.72f + 4.4f;
    return (ring > badge ? ring : badge) + 1.0f;
}

struct PinSpriteAlphas {
    float bg = 0.0f;
    float ring = 0.0f;  // category ring, or the inner disc without an atlas
    float icon = 0.0f;
    float badge = 0.0f;
};

// Alphas baked into a sprite, which is then drawn with opacity = alpha.
inline PinSpriteAlphas pinSpriteBakedAlphas(bool collected, bool atlasCase) {
    const float f = collected ? 0.40f : 1.0f;
    PinSpriteAlphas a;
    a.bg = (atlasCase ? 0.84f : 0.88f) * f;
    a.ring = (atlasCase ? 0.90f : 1.0f) * f;
    a.icon = f;
    a.badge = 0.96f;
    return a;
}

class PinSprites {
public:
    static constexpr float kSupersample = 2.0f;

    // Creates the sprite device context from the main context's device.
    // Returns false when sprites are unavailable; drawing then falls back
    // to the direct path everywhere.
    bool init(ID2D1DeviceContext* dc) {
        shutdown();
        if (!dc) return false;
        Microsoft::WRL::ComPtr<ID2D1Device> device;
        dc->GetDevice(&device);
        if (!device) return false;
        if (FAILED(device->CreateDeviceContext(D2D1_DEVICE_CONTEXT_OPTIONS_NONE, &m_dc))) return false;
        // Same DPI as the main context, so the supersampling is a true 2x
        // in device pixels whatever the display scaling is.
        float dpiX = 96.0f, dpiY = 96.0f;
        dc->GetDpi(&dpiX, &dpiY);
        m_dpiScale = dpiX / 96.0f;
        m_dc->SetDpi(dpiX, dpiY);
        if (FAILED(m_dc->CreateSolidColorBrush(D2D1::ColorF(1, 1, 1, 1), &m_brush))) {
            m_dc.Reset();
            return false;
        }
        return true;
    }

    void shutdown() {
        m_cache.clear();
        m_latest.clear();
        m_pending.clear();
        m_bare = 0;
        m_waiting = false;
        m_brush.Reset();
        m_dc.Reset();
        m_lastTier = -1;
    }

    bool ready() const { return m_dc && m_brush; }
    std::size_t cachedCount() const {
        return static_cast<std::size_t>(std::count_if(m_cache.begin(), m_cache.end(),
                                                      [](const auto& e) { return e.second.state == State::Ready; }));
    }

    void beginFrame() { m_waiting = false; }
    // The last frame was drawn without all its sprites: another one is due, even if nothing moves.
    bool waiting() const { return m_waiting; }

    // Draws the pin as one bitmap. Returns false when no sprite is ready
    // yet (it is queued for buildPending): the caller draws directly.
    bool draw(ID2D1DeviceContext* dc, ID2D1Bitmap* atlas, const Category* cat,
              float x, float y, float radius, bool collected, float alpha, bool own = false) {
        if (!ready() || !dc) return false;
        const int tier = pinSpriteTier(radius);
        if (tier != m_lastTier) {
            m_lastTier = tier;
            evictFarTiers();
        }
        const auto [it, fresh] = m_cache.try_emplace(Key{cat, atlas, tier, collected, own});
        if (it->second.state == State::Failed) return false;  // stays direct
        ID2D1Bitmap* sprite = it->second.bitmap.Get();
        if (!sprite) {
            m_waiting = true;
            const auto last = m_latest.find(Key{cat, atlas, 0, collected, own});
            if (last != m_latest.end()) sprite = last->second.Get();
            if (fresh) {
                m_pending.push_back(it->first);
                // First those drawn directly meanwhile, by far the slowest
                if (!sprite) std::swap(m_pending.back(), m_pending[m_bare++]);
            }
            if (!sprite) return false;
        }
        const float half = pinSpriteHalf(radius);
        dc->DrawBitmap(sprite, D2D1::RectF(x - half, y - half, x + half, y + half),
                       alpha, D2D1_BITMAP_INTERPOLATION_MODE_LINEAR);
        return true;
    }

    // Builds some of the queued sprites. Call outside the main context's BeginDraw.
    void buildPending() {
        if (!ready()) {
            m_pending.clear();
            m_bare = 0;
            return;
        }
        const auto start = std::chrono::steady_clock::now();
        std::size_t done = 0;
        while (done < m_pending.size()) {
            const double spentMs = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
            if (done >= kMinPerFrame && spentMs > (done < m_bare ? kBareBudgetMs : kBudgetMs)) break;
            const Key& key = m_pending[done++];
            const auto it = m_cache.find(key);
            if (it == m_cache.end() || it->second.state != State::Queued) continue;
            it->second.bitmap = makeSprite(key);
            it->second.state = it->second.bitmap ? State::Ready : State::Failed;  // no retry loop
            if (it->second.bitmap) m_latest[Key{key.cat, key.atlas, 0, key.collected, key.own}] = it->second.bitmap;
        }
        m_pending.erase(m_pending.begin(), m_pending.begin() + static_cast<std::ptrdiff_t>(done));
        m_bare -= std::min(m_bare, done);
    }

    // The pin body, shared by the direct drawing and the sprites so the two
    // can never drift apart. Alphas are final (already scaled).
    static void drawBody(ID2D1DeviceContext* dc, ID2D1SolidColorBrush* brush, ID2D1Bitmap* atlas,
                         const Category* cat, float x, float y, float radius,
                         float bgAlpha, float ringAlpha, float iconAlpha, bool own = false) {
        if (own) {
            // The mod's own icon: no disc, its family's colour is in the picture. Same room on the map
            // as the disc and its ring. The atlas is far larger than the pin: shrunk with the good
            // filter, or its square pixels would come out uneven.
            const float half = radius + 1.6f + 0.65f;
            const D2D1_RECT_F dst = D2D1::RectF(x - half, y - half, x + half, y + half);
            const D2D1_RECT_F src = D2D1::RectF(
                static_cast<float>(cat->ownRect.x),
                static_cast<float>(cat->ownRect.y),
                static_cast<float>(cat->ownRect.x + cat->ownRect.w),
                static_cast<float>(cat->ownRect.y + cat->ownRect.h));
            dc->DrawBitmap(atlas, &dst, iconAlpha, D2D1_INTERPOLATION_MODE_HIGH_QUALITY_CUBIC, &src);
            return;
        }
        const uint32_t col = cat ? cat->rgb : 0x38E8FF;
        if (atlas && cat && cat->iconRect.valid()) {
            brush->SetColor(rgba(0x0A0E17, bgAlpha));
            dc->FillEllipse(D2D1::Ellipse(D2D1::Point2F(x, y), radius + 1.6f, radius + 1.6f), brush);
            brush->SetColor(rgba(col, ringAlpha));
            dc->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(x, y), radius + 1.6f, radius + 1.6f), brush, 1.3f);

            const D2D1_RECT_F srcR = D2D1::RectF(
                static_cast<float>(cat->iconRect.x),
                static_cast<float>(cat->iconRect.y),
                static_cast<float>(cat->iconRect.x + cat->iconRect.w),
                static_cast<float>(cat->iconRect.y + cat->iconRect.h));
            const float iconR = radius * 0.90f;
            const D2D1_RECT_F dstR = D2D1::RectF(x - iconR, y - iconR, x + iconR, y + iconR);
            dc->DrawBitmap(atlas, dstR, iconAlpha, D2D1_BITMAP_INTERPOLATION_MODE_LINEAR, srcR);
        } else {
            brush->SetColor(rgba(0x0A0E17, bgAlpha));
            dc->FillEllipse(D2D1::Ellipse(D2D1::Point2F(x, y), radius + 1.6f, radius + 1.6f), brush);
            brush->SetColor(rgba(col, ringAlpha));
            dc->FillEllipse(D2D1::Ellipse(D2D1::Point2F(x, y), radius * 0.78f, radius * 0.78f), brush);
        }
    }

    static void drawBadge(ID2D1DeviceContext* dc, ID2D1SolidColorBrush* brush,
                          float x, float y, float radius, float alpha) {
        const float bx = x + radius * 0.72f;
        const float by = y - radius * 0.72f;
        brush->SetColor(rgba(0x28D17C, alpha));
        dc->FillEllipse(D2D1::Ellipse(D2D1::Point2F(bx, by), 4.4f, 4.4f), brush);
        brush->SetColor(rgba(0xFFFFFF, alpha));
        dc->DrawLine(D2D1::Point2F(bx - 2.0f, by), D2D1::Point2F(bx - 0.3f, by + 1.7f), brush, 1.4f);
        dc->DrawLine(D2D1::Point2F(bx - 0.3f, by + 1.7f), D2D1::Point2F(bx + 2.3f, by - 1.7f), brush, 1.4f);
    }

    // Closed now: a "no entry" sign, across from the tick
    static void drawClosedBadge(ID2D1DeviceContext* dc, ID2D1SolidColorBrush* brush,
                                float x, float y, float radius, float alpha) {
        const float bx = x + radius * 0.72f;
        const float by = y + radius * 0.72f;
        brush->SetColor(rgba(0xE5383B, alpha));
        dc->FillEllipse(D2D1::Ellipse(D2D1::Point2F(bx, by), 4.8f, 4.8f), brush);
        brush->SetColor(rgba(0xFFFFFF, alpha));
        dc->DrawLine(D2D1::Point2F(bx - 2.8f, by), D2D1::Point2F(bx + 2.8f, by), brush, 1.7f);
    }

private:
    struct Key {
        const Category* cat = nullptr;
        ID2D1Bitmap* atlas = nullptr;
        int tier = 0;
        bool collected = false;
        bool own = false;  // atlas is the mod's own

        bool operator==(const Key& o) const {
            return cat == o.cat && atlas == o.atlas && tier == o.tier && collected == o.collected && own == o.own;
        }
    };

    struct KeyHash {
        std::size_t operator()(const Key& k) const {
            std::size_t h = std::hash<const void*>{}(k.cat);
            h ^= std::hash<const void*>{}(k.atlas) + 0x9e3779b9u + (h << 6) + (h >> 2);
            h ^= std::hash<int>{}(k.tier * 2 + (k.collected ? 1 : 0)) + 0x9e3779b9u + (h << 6) + (h >> 2);
            return h;
        }
    };

    static D2D1_COLOR_F rgba(uint32_t rgb, float a) {
        return D2D1::ColorF(
            static_cast<float>((rgb >> 16) & 0xFF) / 255.0f,
            static_cast<float>((rgb >> 8) & 0xFF) / 255.0f,
            static_cast<float>(rgb & 0xFF) / 255.0f,
            a);
    }

    // The size changed: what was queued for the old one is not wanted any more.
    void evictFarTiers() {
        m_pending.clear();
        m_bare = 0;
        if (m_cache.size() > 512) {
            m_cache.clear();
            return;
        }
        for (auto it = m_cache.begin(); it != m_cache.end();) {
            const int d = it->first.tier - m_lastTier;
            if (d > 1 || d < -1 || it->second.state == State::Queued) {
                it = m_cache.erase(it);
            } else {
                ++it;
            }
        }
    }

    Microsoft::WRL::ComPtr<ID2D1Bitmap1> makeSprite(const Key& key) {
        const float radius = pinSpriteTierRadius(key.tier);
        const float half = pinSpriteHalf(radius);
        const UINT px = static_cast<UINT>(std::ceil(half * 2.0f * kSupersample * m_dpiScale));
        const auto props = D2D1::BitmapProperties1(
            D2D1_BITMAP_OPTIONS_TARGET,
            D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED),
            96.0f * m_dpiScale, 96.0f * m_dpiScale);
        Microsoft::WRL::ComPtr<ID2D1Bitmap1> bmp;
        if (FAILED(m_dc->CreateBitmap(D2D1::SizeU(px, px), nullptr, 0, props, &bmp))) return nullptr;

        m_dc->SetTarget(bmp.Get());
        m_dc->BeginDraw();
        m_dc->SetTransform(D2D1::Matrix3x2F::Translation(half, half) *
                           D2D1::Matrix3x2F::Scale(kSupersample, kSupersample));
        m_dc->Clear(D2D1::ColorF(0, 0, 0, 0));
        const bool atlasCase = key.atlas && key.cat && key.cat->iconRect.valid();
        const PinSpriteAlphas a = pinSpriteBakedAlphas(key.collected, atlasCase);
        drawBody(m_dc.Get(), m_brush.Get(), key.atlas, key.cat, 0.0f, 0.0f, radius, a.bg, a.ring, a.icon, key.own);
        if (key.collected) drawBadge(m_dc.Get(), m_brush.Get(), 0.0f, 0.0f, radius, a.badge);
        const HRESULT hr = m_dc->EndDraw();
        m_dc->SetTarget(nullptr);
        m_dc->SetTransform(D2D1::Matrix3x2F::Identity());
        if (FAILED(hr)) return nullptr;
        return bmp;
    }

    Microsoft::WRL::ComPtr<ID2D1DeviceContext> m_dc;
    Microsoft::WRL::ComPtr<ID2D1SolidColorBrush> m_brush;
    enum class State { Queued, Ready, Failed };
    struct Entry {
        Microsoft::WRL::ComPtr<ID2D1Bitmap1> bitmap;
        State state = State::Queued;
    };
    static constexpr std::size_t kMinPerFrame = 6;
    static constexpr double kBudgetMs = 1.5;
    static constexpr double kBareBudgetMs = 6.0;

    std::unordered_map<Key, Entry, KeyHash> m_cache;
    // Last sprite made of each pin, whatever its tier (tier 0 in the key)
    std::unordered_map<Key, Microsoft::WRL::ComPtr<ID2D1Bitmap1>, KeyHash> m_latest;
    std::vector<Key> m_pending;  // the first m_bare have no stand-in
    std::size_t m_bare = 0;
    bool m_waiting = false;
    int m_lastTier = -1;
    float m_dpiScale = 1.0f;
};

}  // namespace lmap
