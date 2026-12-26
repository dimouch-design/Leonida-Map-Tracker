#pragma once
#include <windows.h>
#include <d2d1_1.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

namespace lmap {

// Game UI geometry in 1080-high reference units. The game positions its
// controls against the client edges, independently of Leonida's UI scale.
struct PauseRail {
    int right = 80, bottom = 621;
    bool operator==(const PauseRail&) const = default;

    // Sample the filter panel only. A 4x4 reference cell becomes one BGRX
    // pixel. Never infer a larger panel from a single dark icon or map tile.
    static constexpr int step = 4, top = 108, width = 156, height = 213;
    static bool ink(uint32_t p) {
        const int r = (p >> 16) & 255, g = (p >> 8) & 255, b = p & 255;
        return r >= 26 && r <= 82 && std::abs(r - g) <= 19 &&
               b - r >= 3 && b - r <= 27 && b >= g && b <= 97;
    }

    // Anchor at the category rail. Its coloured stripe, white icons and
    // selected row interrupt the dark fill, so tolerate short gaps.
    static int lastRailRow(const uint32_t* pixels) {
        int last = -1, rows = 0;
        for (int y = 0; y < height && y - last <= 15; ++y) {
            int votes = 0;
            for (int x = 2; x < 19; ++x) votes += ink(pixels[y * width + x]);
            if (votes >= 8) {
                last = y;
                ++rows;
            }
        }
        return rows < 68 ? -1 : last;
    }

    static PauseRail detect(const uint32_t* pixels) {
        PauseRail rail;
        if (!pixels) return rail;
        const int last = lastRailRow(pixels);
        if (last < 0) return rail;
        const auto column = [&](int x) {
            int votes = 0;
            for (int y = 0; y <= last; ++y) votes += ink(pixels[y * width + x]);
            return votes * 5 >= (last + 1) * 3;
        };
        int edge = 0, filled = 0;
        for (int x = 2; x < width && x - edge <= 6; ++x) {
            if (column(x)) {
                edge = x;
                ++filled;
            }
        }
        // Require an outside edge within the sample. Uniform dim backgrounds
        // and unavailable game surfaces must leave the compact mask intact.
        if (edge < 14 || edge >= width - 6 || filled * 4 < edge * 3) return rail;
        if (edge >= 22) rail.right = (edge + 2) * step;
        if (last >= 129 && last < height - 2) rail.bottom = top + (last + 2) * step;
        return rail;
    }
};

struct PauseMapMask {
    std::array<D2D1_RECT_F, 7> panels{};

    static PauseMapMask layout(float w, float h, PauseRail rail = {}) {
        PauseMapMask result;
        if (!(w > 0 && h > 0)) return result;
        const float u = h / 1080.0f;
        // Header: 88 + 1 on a 1041-high client (VISE ui_kit_look). On
        // ultrawide the tabs stay centred, but the time stays at the left.
        const float bar = std::min(w, 1932.0f * u);
        result.panels[0] = {(w - bar) / 2, 0, (w + bar) / 2, 93 * u};
        result.panels[1] = {0, 0, 140 * u, 93 * u};
        result.panels[2] = {4 * u, 107 * u, rail.right * u, rail.bottom * u};
        // Cash totals and the right-aligned rows of action hints. Keep the
        // short rows narrow so map pins to their left remain reachable.
        result.panels[3] = {w - 220 * u, 115 * u, w - 24 * u, 208 * u};
        result.panels[4] = {w - 207 * u, 803 * u, w - 32 * u, 906 * u};
        result.panels[5] = {w - 350 * u, 906 * u, w - 32 * u, 1012 * u};
        result.panels[6] = {w - 160 * u, 1012 * u, w - 32 * u, 1058 * u};
        return result;
    }

    bool contains(float x, float y) const {
        for (const auto& r : panels) {
            if (x >= r.left && x < r.right && y >= r.top && y < r.bottom) return true;
        }
        return false;
    }

    // Clear only the transparent overlay's marker layer, before Leonida's
    // own controls are drawn. A pin crossing an edge is clipped pixel by pixel.
    void clearPanels(ID2D1DeviceContext* dc, float backdrop) const {
        for (const auto& r : panels) {
            if (r.right <= r.left || r.bottom <= r.top) continue;
            dc->PushAxisAlignedClip(r, D2D1_ANTIALIAS_MODE_ALIASED);
            dc->Clear(D2D1::ColorF(0, 0, 0, backdrop));
            dc->PopAxisAlignedClip();
        }
    }
};

}  // namespace lmap
