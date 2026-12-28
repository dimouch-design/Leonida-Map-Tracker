#pragma once
#include <windows.h>
#include <d2d1_1.h>
#include <algorithm>
#include <array>
#include "native_map_cam.h"

namespace lmap {

struct PauseMapMask {
    std::array<D2D1_RECT_F, 10> panels{};

    static PauseMapMask layout(float w, float h, bool expanded = false, const MapPanels& ui = {}) {
        PauseMapMask result;
        if (!(w > 0 && h > 0)) return result;
        const float u = h / 1080.0f;
        const auto rect = [w, h](MapPanelRect box) -> D2D1_RECT_F {
            return {box.left * w, box.top * h, box.right * w, box.bottom * h};
        };
        // Game UI uses a 1080-high reference layout, independent of Leonida's scale.
        if (expanded) {
            // The full-height submenu replaces the tabs and clock.
            result.panels[2] = {0, 0, 544 * u, h};
        } else {
            const float bar = std::min(w, 1932.0f * u);
            result.panels[0] = {(w - bar) / 2, 0, (w + bar) / 2, 93 * u};
            result.panels[1] = {0, 0, 140 * u, 93 * u};
            if (ui.categoryColumn != MapPanelRect{}) {
                auto column = rect(ui.categoryColumn);
                // Include the outside border (one pixel at 4K).
                column.right += 0.5f * u;
                column.bottom += 0.5f * u;
                result.panels[2] = column;
            }
        }
        // Cash totals and the right-aligned rows of action hints. Keep the
        // short rows narrow so map pins to their left remain reachable.
        result.panels[3] = {w - 220 * u, 115 * u, w - 24 * u, 208 * u};
        result.panels[4] = {w - 207 * u, 803 * u, w - 32 * u, 906 * u};
        result.panels[5] = {w - 350 * u, 906 * u, w - 32 * u, 1012 * u};
        result.panels[6] = {w - 160 * u, 1012 * u, w - 32 * u, 1058 * u};
        result.panels[7] = rect(ui.floating);
        result.panels[8] = rect(ui.mission);
        result.panels[9] = rect(ui.action);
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
