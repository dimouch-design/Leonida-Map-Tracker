#pragma once
// One icon of an atlas as plain pixels, for the game's blips drawn with the mod's icons (vise_icons.h).
#include <algorithm>
#include <array>
#include <memory>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <string>
#include <utility>
#include <vector>

namespace lmap {

// Tight RGBA pixels of one icon, cut from an atlas on the overlay's thread.
struct IconPixels {
    std::vector<uint8_t> rgba;
    int width = 0;
    int height = 0;
};

// Each artwork sheet has the same layout. A world pin identifies a cell,
// not the sheet that happened to be selected when it was first registered.
struct IconFamily {
    static constexpr int sheets = 6;
    int initial = 0;
    std::array<std::shared_ptr<const IconPixels>, sheets> cells{};
};

using IconCatalog = std::vector<std::pair<std::string, std::shared_ptr<const IconFamily>>>;

// Cuts the rectangle (x, y, w, h) of a tight RGBA picture of atlasW x atlasH. False when it does not fit.
inline bool cutIconPixels(const std::vector<uint8_t>& atlas, int atlasW, int atlasH, int x, int y, int w, int h,
                          IconPixels& out) {
    if (w <= 0 || h <= 0 || x < 0 || y < 0 || static_cast<int64_t>(x) + w > atlasW ||
        static_cast<int64_t>(y) + h > atlasH || atlas.size() < static_cast<size_t>(atlasW) * atlasH * 4) {
        return false;
    }
    out.width = w;
    out.height = h;
    out.rgba.resize(static_cast<size_t>(w) * h * 4);
    for (int row = 0; row < h; ++row) {
        const uint8_t* from = atlas.data() + (static_cast<size_t>(y + row) * atlasW + x) * 4;
        std::copy(from, from + static_cast<size_t>(w) * 4, out.rgba.data() + static_cast<size_t>(row) * w * 4);
    }
    return true;
}

// The key of a category's icon for ViseMapIcons: the same category and theme always get the same name, so the
// sprite and the style are made once per session. Short, plain ASCII, and marked as the mod's own.
inline std::string viseIconName(const std::string& atlasName, const std::string& category) {
    uint32_t h = 2166136261u;  // FNV-1a
    for (unsigned char c : category) {
        h ^= c;
        h *= 16777619u;
    }
    char buf[96];
    std::snprintf(buf, sizeof(buf), "leonida_%s_%08x", atlasName.c_str(), h);
    return buf;
}

}  // namespace lmap
