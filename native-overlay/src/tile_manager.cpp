#include "tile_manager.h"
#include "map_data.h"
#include "vicehook_dyn.h"
#include <cmath>
#include <unordered_set>

namespace lmap {

IconCatalog loadCategoryIcons(const std::filesystem::path& baseDir, const MapDataStore& data,
                              int initial, float opacity, size_t& mapGenieDesigns) {
    static_assert(Config::kIconAtlases == IconFamily::sheets);
    // Load each design once from the category tables, even with no markers enabled.
    std::unordered_set<std::string> seen;
    std::vector<const Category*> categories;
    std::vector<std::shared_ptr<IconFamily>> families;
    mapGenieDesigns = 0;
    for (const auto* ds : {&data.mapgenie, &data.gamersky}) {
        if (!ds->loaded) continue;
        for (const auto& cat : ds->categories) {
            if (cat.nativeIcon.empty() || !seen.insert(cat.nativeIcon).second) continue;
            categories.push_back(&cat);
            families.push_back(std::make_shared<IconFamily>());
            families.back()->initial = initial;
        }
        if (ds == &data.mapgenie) mapGenieDesigns = categories.size();
    }
    std::vector<uint8_t> pixels;
    int w = 0, h = 0;
    for (int a = 0; a < IconFamily::sheets; ++a) {
        const auto path = baseDir / "icons" / (std::string(Config::iconAtlasName(a)) + "_atlas.png");
        if (!loadPictureRgba(path, pixels, w, h)) continue;
        for (size_t i = 0; i < categories.size(); ++i) {
            const auto& r = categories[i]->ownRect;
            auto cut = std::make_shared<IconPixels>();
            if (!cutIconPixels(pixels, w, h, r.x, r.y, r.w, r.h, *cut)) continue;
            for (size_t j = 3; j < cut->rgba.size(); j += 4)
                cut->rgba[j] = uint8_t(std::round(cut->rgba[j] * opacity));
            families[i]->cells[a] = std::move(cut);
        }
    }
    IconCatalog result;
    result.reserve(categories.size());
    for (size_t i = 0; i < categories.size(); ++i)
        result.emplace_back(categories[i]->nativeIcon, std::move(families[i]));
    return result;
}

bool IconAtlasManager::init(const std::filesystem::path& baseDir, ID2D1DeviceContext* dc) {
    shutdown();
    if (!dc) return false;

    HRESULT hr = CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                                  IID_PPV_ARGS(&m_wic));
    if (FAILED(hr)) {
        vh::log("WIC factory creation failed: 0x%08X", static_cast<unsigned>(hr));
        return false;
    }

    m_gsAtlas = loadBitmapFromFile(dc, baseDir / "icons" / "gamersky_atlas.png");
    m_mgAtlas = loadBitmapFromFile(dc, baseDir / "icons" / "mapgenie_atlas.png");
    int own = 0;
    for (int i = 0; i < Config::kIconAtlases; ++i) {
        m_ownAtlas[i] = loadBitmapFromFile(dc, baseDir / "icons" / (std::string(Config::iconAtlasName(i)) + "_atlas.png"));
        if (m_ownAtlas[i]) ++own;
    }
    vh::log("IconAtlasManager: gsAtlas=%d mgAtlas=%d own atlases=%d", m_gsAtlas ? 1 : 0, m_mgAtlas ? 1 : 0, own);
    return (m_gsAtlas || m_mgAtlas || own > 0);
}

IconArt IconAtlasManager::art(MapSource src, const Category* cat) const {
    ID2D1Bitmap* own = ownAtlas();
    if (own && cat && cat->ownRect.valid()) {
        const D2D1_SIZE_U size = own->GetPixelSize();
        const IconRect& r = cat->ownRect;
        if (static_cast<int64_t>(r.x) + r.w <= size.width && static_cast<int64_t>(r.y) + r.h <= size.height) {
            return {own, true};
        }
    }
    return {src == MapSource::MapGenie ? m_mgAtlas.Get() : m_gsAtlas.Get(), false};
}

void IconAtlasManager::shutdown() {
    m_gsAtlas.Reset();
    m_mgAtlas.Reset();
    for (auto& atlas : m_ownAtlas) atlas.Reset();
    m_wic.Reset();
}

Microsoft::WRL::ComPtr<ID2D1Bitmap> IconAtlasManager::loadBitmapFromFile(
    ID2D1DeviceContext* dc, const std::filesystem::path& path) {
    std::error_code ec;  // a folder that cannot be looked at is a missing file, not an exception
    if (!m_wic || !dc || !std::filesystem::exists(path, ec)) return nullptr;
    Microsoft::WRL::ComPtr<IWICBitmapDecoder> decoder;
    if (FAILED(m_wic->CreateDecoderFromFilename(path.c_str(), nullptr, GENERIC_READ,
                                                WICDecodeMetadataCacheOnLoad, &decoder))) {
        return nullptr;
    }
    Microsoft::WRL::ComPtr<IWICBitmapFrameDecode> frame;
    if (FAILED(decoder->GetFrame(0, &frame))) return nullptr;
    Microsoft::WRL::ComPtr<IWICFormatConverter> conv;
    if (FAILED(m_wic->CreateFormatConverter(&conv))) return nullptr;
    if (FAILED(conv->Initialize(frame.Get(), GUID_WICPixelFormat32bppPBGRA,
                                WICBitmapDitherTypeNone, nullptr, 0.0, WICBitmapPaletteTypeCustom))) {
        return nullptr;
    }
    Microsoft::WRL::ComPtr<ID2D1Bitmap> bmp;
    if (FAILED(dc->CreateBitmapFromWicBitmap(conv.Get(), nullptr, &bmp))) return nullptr;
    return bmp;
}

bool loadPictureRgba(const std::filesystem::path& path, std::vector<uint8_t>& rgba, int& width, int& height) {
    std::error_code ec;
    if (!std::filesystem::exists(path, ec)) return false;
    Microsoft::WRL::ComPtr<IWICImagingFactory> wic;
    if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&wic)))) return false;
    Microsoft::WRL::ComPtr<IWICBitmapDecoder> decoder;
    if (FAILED(wic->CreateDecoderFromFilename(path.c_str(), nullptr, GENERIC_READ, WICDecodeMetadataCacheOnLoad, &decoder))) {
        return false;
    }
    Microsoft::WRL::ComPtr<IWICBitmapFrameDecode> frame;
    if (FAILED(decoder->GetFrame(0, &frame))) return false;
    Microsoft::WRL::ComPtr<IWICFormatConverter> conv;
    if (FAILED(wic->CreateFormatConverter(&conv))) return false;
    // Straight alpha, as VISE takes it: 32bppRGBA, the bytes in R, G, B, A order
    if (FAILED(conv->Initialize(frame.Get(), GUID_WICPixelFormat32bppRGBA, WICBitmapDitherTypeNone, nullptr, 0.0,
                                WICBitmapPaletteTypeCustom))) {
        return false;
    }
    UINT w = 0, h = 0;
    if (FAILED(conv->GetSize(&w, &h)) || w == 0 || h == 0 || w > 8192 || h > 8192) return false;
    std::vector<uint8_t> pixels(static_cast<size_t>(w) * h * 4);
    if (FAILED(conv->CopyPixels(nullptr, w * 4, static_cast<UINT>(pixels.size()), pixels.data()))) return false;
    rgba = std::move(pixels);
    width = static_cast<int>(w);
    height = static_cast<int>(h);
    return true;
}

}  // namespace lmap
