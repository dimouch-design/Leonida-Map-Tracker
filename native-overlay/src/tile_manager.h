#pragma once
#include <windows.h>
#include <d2d1_1.h>
#include <wincodec.h>
#include <wrl/client.h>
#include <algorithm>
#include <filesystem>
#include <vector>

#include "config.h"
#include "icon_pixels.h"

namespace lmap {

struct Category;
class MapDataStore;
IconCatalog loadCategoryIcons(const std::filesystem::path& baseDir, const MapDataStore& data,
                              int initial, float opacity, size_t& mapGenieDesigns);

// A picture file as tight straight-alpha RGBA pixels, for the game's blips with the mod's icons (vise_icons.h).
// COM must be on in the calling thread.
bool loadPictureRgba(const std::filesystem::path& path, std::vector<uint8_t>& rgba, int& width, int& height);

// The picture a category is drawn with: the mod's own icon (own), or its source's atlas.
struct IconArt {
    ID2D1Bitmap* atlas = nullptr;
    bool own = false;
};

// Lightweight WIC icon atlas loader for Gamersky (ZH) & MapGenie (EN) markers
class IconAtlasManager {
public:
    IconAtlasManager() = default;
    ~IconAtlasManager() { shutdown(); }

    bool init(const std::filesystem::path& baseDir, ID2D1DeviceContext* dc);
    void shutdown();

    ID2D1Bitmap* gamerskyAtlas() const { return m_gsAtlas.Get(); }
    ID2D1Bitmap* mapgenieAtlas() const { return m_mgAtlas.Get(); }
    void setAtlas(int atlas) { m_atlas = std::clamp(atlas, 0, Config::kIconAtlases - 1); }
    // The chosen atlas; they all have the same layout (data/arcade_icons.txt).
    ID2D1Bitmap* ownAtlas() const { return m_ownAtlas[m_atlas].Get(); }
    // The mod's own icon when the category has one that fits in its atlas, its source's otherwise.
    IconArt art(MapSource src, const Category* cat) const;

private:
    Microsoft::WRL::ComPtr<ID2D1Bitmap> loadBitmapFromFile(ID2D1DeviceContext* dc, const std::filesystem::path& path);

    Microsoft::WRL::ComPtr<IWICImagingFactory> m_wic;
    Microsoft::WRL::ComPtr<ID2D1Bitmap> m_gsAtlas;
    Microsoft::WRL::ComPtr<ID2D1Bitmap> m_mgAtlas;
    Microsoft::WRL::ComPtr<ID2D1Bitmap> m_ownAtlas[Config::kIconAtlases];
    int m_atlas = 0;
};

}  // namespace lmap
