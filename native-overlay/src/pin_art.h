#pragma once
#include <array>
#include <cmath>
#include "icon_pixels.h"

namespace lmap {

// Each category reuses the same small set of immutable VISE pictures. State
// 0 is its existing full-strength icon. The low bit adds the green badge.
struct PinArt {
    static constexpr int count = 8;
    static constexpr float rest = .12f;
    struct Picture {
        uintptr_t record = 0;
        uint32_t revision = 0;
        uint32_t key = 0; // returned together with record by vise_world_map_variant_v1
    };
    std::array<Picture, count> pictures{};
    int initial = -1;
    std::array<Picture, IconFamily::sheets> alternatives{};
    std::array<std::array<Picture, count-1>, IconFamily::sheets> variants{};
    Picture& pictureFor(int sheet, int index) {
        if (sheet == initial) return pictures[index];
        return index == 0 ? alternatives[sheet] : variants[sheet][index-1];
    }
    const Picture& pictureFor(int sheet, int index) const {
        if (sheet == initial) return pictures[index];
        return index == 0 ? alternatives[sheet] : variants[sheet][index-1];
    }
    uint32_t baseKey = 0; // the original named sprite returned by VISE
    uint32_t parentRevision = 0;  // shared style's revision, separate from category pictures
    static int fadeStep(float alpha) {
        if (!std::isfinite(alpha)) return 0;
        return int(std::round((1.f - std::clamp(alpha, rest, 1.f)) * (3.f / (1.f - rest))));
    }
    static float opacity(int step) { return 1.f - float(step) * ((1.f - rest) / 3.f); }

    // Work on a copy of the atlas cell, in straight (unpremultiplied) RGBA.
    // The check is part of the picture, so the game's menu covers it too.
    static IconPixels make(const IconPixels& src, int index) {
        if (index < 0 || index >= count || src.width <= 0 || src.height <= 0 ||
            src.rgba.size() != size_t(src.width) * src.height * 4) return {};
        IconPixels out = src;
        const bool done = (index & 1) != 0;
        const float alpha = opacity(index / 2);
        const auto dist = [](float x, float y, float ax, float ay, float bx, float by) {
            const float dx = bx - ax, dy = by - ay;
            const float t = std::clamp(((x-ax)*dx + (y-ay)*dy) / (dx*dx + dy*dy), 0.f, 1.f);
            return std::hypot(x - ax - t*dx, y - ay - t*dy);
        };
        for (int y = 0; y < src.height; ++y) {
            for (int x = 0; x < src.width; ++x) {
                auto* p = &out.rgba[(size_t(y)*src.width + x)*4];
                float a = p[3];
                if (done) {
                    a *= .40f;
                    const float u = (x + .5f) / src.width - .816f, v = (y + .5f) / src.height - .184f;
                    if (std::abs(u) < .184f && std::abs(v) < .184f) {
                        const float r = std::hypot(u, v);
                        const auto over = [&](int red, int green, int blue, float coverage) {
                            const float w = std::clamp(coverage, 0.f, 1.f);
                            if (w == 0) return;
                            const float under = a * (1.f - w), top = 255.f * w;
                            a = under + top;
                            p[0] = uint8_t(std::round((p[0] * under + red * top) / a));
                            p[1] = uint8_t(std::round((p[1] * under + green * top) / a));
                            p[2] = uint8_t(std::round((p[2] * under + blue * top) / a));
                        };
                        over(12, 45, 37, .5f + (.177f - r)*src.width);
                        over(40, 209, 124, .5f + (.155f - r)*src.width);
                        const float d = std::min(dist(u,v,-.081f,0,-.021f,.06f), dist(u,v,-.021f,.06f,.091f,-.069f));
                        over(255,255,255, .5f + (.028f-d)*src.width);
                    }
                }
                p[3] = uint8_t(std::round(a * alpha));
            }
        }
        return out;
    }
};

} // namespace lmap
