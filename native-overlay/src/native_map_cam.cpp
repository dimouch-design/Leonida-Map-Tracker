// PengVIn build: leonida-map-tracker/include/lmap_seh.h comes in first and takes over the name __try (from libstdc++
// too). A standard header added here must be added to the list at its top as well, or the Linux build breaks.
#include "native_map_cam.h"
#include "game_build.h"
#include "vicehook_dyn.h"
#include <windows.h>
#include <algorithm>
#include <cmath>
#include <cstring>

namespace lmap {

namespace {

constexpr uintptr_t kRvaMapMgr               = 0x074FC260ull;
constexpr uintptr_t kRvaEventHub             = 0x07F00518ull;
constexpr uintptr_t kRvaMapFilterStack       = 0x098F8050ull;  // map_ctx_stack_room and count in VISE
constexpr uintptr_t kMapPanelVtable          = 0x063112E0ull;
constexpr uintptr_t kMapControlsVtable       = 0x061A16D0ull;
constexpr uintptr_t kBackdropVtable          = 0x061A0F90ull;
constexpr uintptr_t kMapContainerVtable      = 0x06312440ull;
constexpr uintptr_t kRowVtable               = 0x06310470ull;
constexpr uintptr_t kGridVtable              = 0x063100A0ull;
constexpr uintptr_t kActionRowVtable         = 0x0631AD00ull;
constexpr uintptr_t kButtonVtable            = 0x0619D8F0ull;
constexpr uintptr_t kTextVtable              = 0x061A2C90ull;
constexpr uintptr_t kWidgetParent            = 0x70;
constexpr uintptr_t kWidgetScale             = 0x108;
constexpr uintptr_t kWidgetBounds            = 0x118;
constexpr uintptr_t kWidgetVisible           = 0x155;
constexpr uintptr_t kWidgetChildCount        = 0x16C;
constexpr uintptr_t kWidgetChildren          = 0x170;
constexpr uintptr_t kRvaNormToWorldFn        = 0x022DA8C0ull;
constexpr uintptr_t kMapCamVtable            = 0x0619E740ull;
constexpr uint32_t  kMapCamChannelId         = 0x23u;
constexpr uintptr_t kMapCamListenerOffset    = 0x2B0ull;
constexpr uintptr_t kMapCamVpCtxOffset       = 0x1C0ull;
constexpr uintptr_t kMapCamHeadingOffset     = 0x238ull;
constexpr uintptr_t kMapCamHeightGridOffset  = 0x280ull;
constexpr uintptr_t kMapCamFlatZValueOffset  = 0x2A8ull;
constexpr uintptr_t kMapCamCenterOffset      = 0x300ull;
constexpr uintptr_t kMapCamZoomOffset        = 0x314ull;
constexpr uintptr_t kMapCamInteriorOffset    = 0x3CCull;
constexpr uintptr_t kMapCamOpeningOffset     = 0x450ull;
constexpr uintptr_t kMapCamLockedBlipOffset  = 0x474ull;  // hovered/zoom-locked blip handle
constexpr uintptr_t kMapCamFlatZFlagOffset   = 0x48Aull;
constexpr uintptr_t kMapCamPanUnlockOffset   = 0x48Bull;  // pan countdown; non-zero unlocks blip hover & zoom snap
constexpr uint16_t  kMaxHeightGridDim        = 4096u;
constexpr size_t    kMaxHeightSampleBytes    = 16u * 1024u * 1024u;
constexpr uintptr_t kMapMgrOpenFlagOffset    = 0x40Dull;
constexpr uintptr_t kMapMgrTargetOffset      = 0x430ull;  // pan target, under the controller's selector (checked in game)
constexpr uintptr_t kVpCtxSizeOffset         = 0x19A44ull;
constexpr uintptr_t kVpCtxCursorOffset       = 0x19A58ull;  // map cursor in pixels, set by the map's update at each frame
constexpr uintptr_t kVpCtxGrcViewportOffset  = 0x1A4E0ull;
constexpr uintptr_t kVpCtxValidFlagOffset    = 0x1ABF4ull;

inline bool ptrOk(uint64_t p) {
    return p >= 0x10000ull && (p >> 47) == 0 && (p & 3ull) == 0;
}

struct RawMapCapture {
    bool mapMgrOpen;
    bool foundCam;
    bool inInterior;
    bool openingAnim;
    bool hasFlatZ;
    float flatZ;
    float vpW;
    float vpH;
    float zPlane;
    float camCenterX;
    float camCenterY;
    float camZoom;
    float camHeadingDeg;
    float targetX;
    float targetY;
    float cursorX;
    float cursorY;
    uint64_t mapMgrPtr;
    uint64_t mapCamPtr;
    uint64_t vpCtxPtr;
    float m00[16];
    float m40[16];
    float m80[16];
    float m200[16];
};

bool probeBuildPrologueSeh(uintptr_t base, size_t* outImageSize) {
    __try {
        auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
        if (dos->e_magic != IMAGE_DOS_SIGNATURE) return false;
        auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS64*>(base + dos->e_lfanew);
        if (nt->Signature != IMAGE_NT_SIGNATURE) return false;
        size_t imgSz = nt->OptionalHeader.SizeOfImage;
        if (outImageSize) *outImageSize = imgSz;
        if (kRvaEventHub + 8 > imgSz || kRvaMapMgr + 8 > imgSz || kRvaNormToWorldFn + 8 > imgSz) {
            return false;
        }
        const uint8_t expected[8] = {0x56, 0x48, 0x83, 0xEC, 0x30, 0x48, 0x89, 0xCE};
        const auto* p = reinterpret_cast<const uint8_t*>(base + kRvaNormToWorldFn);
        return std::memcmp(p, expected, 8) == 0;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

struct RawHeightGridMeta {
    uint64_t hdrPtr;
    uint64_t rowsPtr;
    uint64_t samplesPtr;
    uint16_t gridW;
    uint16_t gridH;
    float minX;
    float minY;
    float minZ;
    float cellW;
    float cellH;
    float invCellW;
    float invCellH;
    float zRange;
    float defaultZ;
    uint8_t defaultByte;
    uint8_t ready;
};

bool copyBlockSeh(uint64_t src, void* dst, size_t bytes) {
    __try {
        std::memcpy(dst, reinterpret_cast<const void*>(src), bytes);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool probeHeightGridMetaSeh(uint64_t mapCamPtr, RawHeightGridMeta* out) {
    std::memset(out, 0, sizeof(*out));
    __try {
        const uintptr_t sampler = static_cast<uintptr_t>(mapCamPtr + kMapCamHeightGridOffset);
        out->ready = *reinterpret_cast<const uint8_t*>(sampler + 0x2Cu);
        if (out->ready != 1u) return true;
        const uint64_t hdr = *reinterpret_cast<const uint64_t*>(sampler + 0x00u);
        if (!ptrOk(hdr)) return false;
        out->hdrPtr = hdr;
        out->cellW = *reinterpret_cast<const float*>(sampler + 0x08u);
        out->cellH = *reinterpret_cast<const float*>(sampler + 0x0Cu);
        out->invCellW = *reinterpret_cast<const float*>(sampler + 0x10u);
        out->invCellH = *reinterpret_cast<const float*>(sampler + 0x14u);
        out->zRange = *reinterpret_cast<const float*>(sampler + 0x20u);
        out->defaultByte = *reinterpret_cast<const uint8_t*>(sampler + 0x24u);
        out->defaultZ = *reinterpret_cast<const float*>(sampler + 0x28u);

        const uintptr_t h = static_cast<uintptr_t>(hdr);
        out->gridW = *reinterpret_cast<const uint16_t*>(h + 0x00u);
        out->gridH = *reinterpret_cast<const uint16_t*>(h + 0x02u);
        out->minX = *reinterpret_cast<const float*>(h + 0x04u);
        out->minY = *reinterpret_cast<const float*>(h + 0x08u);
        out->minZ = *reinterpret_cast<const float*>(h + 0x0Cu);
        out->rowsPtr = *reinterpret_cast<const uint64_t*>(h + 0x20u);
        out->samplesPtr = *reinterpret_cast<const uint64_t*>(h + 0x30u);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool isPositiveFinitePair(float a, float b) {
    return std::isfinite(a) && a > 0.0f && std::isfinite(b) && b > 0.0f;
}

bool isValidHeightGridScalars(const RawHeightGridMeta& meta) {
    if (!isPositiveFinitePair(meta.cellW, meta.cellH) ||
        !isPositiveFinitePair(meta.invCellW, meta.invCellH)) {
        return false;
    }
    const bool minsOk = std::isfinite(meta.minX) && std::isfinite(meta.minY) && std::isfinite(meta.minZ);
    return minsOk && std::isfinite(meta.zRange) && std::isfinite(meta.defaultZ);
}

bool isValidHeightGridMeta(const RawHeightGridMeta& meta) {
    if (meta.gridW < 2u || meta.gridW > kMaxHeightGridDim) return false;
    if (meta.gridH < 2u || meta.gridH > kMaxHeightGridDim) return false;
    if (!ptrOk(meta.rowsPtr) || !ptrOk(meta.samplesPtr)) return false;
    return isValidHeightGridScalars(meta);
}

bool measureHeightGridSampleBytes(const std::vector<MapHeightGrid::RowSpan>& rows,
                                  uint16_t gridW, size_t& outMaxBytes) {
    outMaxBytes = 0;
    for (const auto& span : rows) {
        if (span.xCount == 0u) continue;
        if (static_cast<uint32_t>(span.xStart) + static_cast<uint32_t>(span.xCount) > static_cast<uint32_t>(gridW)) {
            return false;
        }
        const uint32_t firstIdx = static_cast<uint32_t>(span.xStart) + static_cast<uint32_t>(span.dataOffset);
        const uint32_t lastIdx = static_cast<uint32_t>(span.xStart + span.xCount - 1u) + static_cast<uint32_t>(span.dataOffset);
        if (firstIdx > lastIdx || static_cast<size_t>(lastIdx) >= kMaxHeightSampleBytes) return false;
        outMaxBytes = std::max(outMaxBytes, static_cast<size_t>(lastIdx) + 1u);
    }
    return true;
}

std::shared_ptr<MapHeightGrid> makeHeightGridFromMeta(const RawHeightGridMeta& meta) {
    auto grid = std::make_shared<MapHeightGrid>();
    grid->gridW = meta.gridW;
    grid->gridH = meta.gridH;
    grid->minX = meta.minX;
    grid->minY = meta.minY;
    grid->minZ = meta.minZ;
    grid->cellW = meta.cellW;
    grid->cellH = meta.cellH;
    grid->invCellW = meta.invCellW;
    grid->invCellH = meta.invCellH;
    grid->zRange = meta.zRange;
    grid->defaultByte = meta.defaultByte;
    grid->defaultZ = meta.defaultZ;
    grid->rows.resize(meta.gridH);
    return grid;
}

bool populateHeightGridData(const RawHeightGridMeta& meta, MapHeightGrid& grid) {
    static_assert(sizeof(MapHeightGrid::RowSpan) == 8, "RowSpan matches RAGE 8-byte layout");
    const size_t rowBytes = static_cast<size_t>(meta.gridH) * sizeof(MapHeightGrid::RowSpan);
    size_t maxSampleBytes = 0;
    if (!copyBlockSeh(meta.rowsPtr, grid.rows.data(), rowBytes) ||
        !measureHeightGridSampleBytes(grid.rows, meta.gridW, maxSampleBytes)) {
        return false;
    }
    grid.samples.resize(maxSampleBytes);
    if (maxSampleBytes > 0 && !copyBlockSeh(meta.samplesPtr, grid.samples.data(), maxSampleBytes)) {
        return false;
    }
    return true;
}

std::shared_ptr<const MapHeightGrid> captureHeightGrid(uint64_t mapCamPtr, uint64_t& ioCachedHdr,
                                                       const std::shared_ptr<const MapHeightGrid>& current) {
    if (!ptrOk(mapCamPtr)) return nullptr;
    RawHeightGridMeta meta{};
    if (!probeHeightGridMetaSeh(mapCamPtr, &meta) || meta.ready != 1u || !ptrOk(meta.hdrPtr)) return nullptr;
    if (current && current->valid && meta.hdrPtr == ioCachedHdr) return current;
    if (!isValidHeightGridMeta(meta)) return nullptr;

    auto grid = makeHeightGridFromMeta(meta);
    if (!populateHeightGridData(meta, *grid)) return nullptr;
    grid->valid = true;
    ioCachedHdr = meta.hdrPtr;
    return grid;
}

// Only called inside the guarded read below. Check both ends of each
// parent/child link because the game can rebuild the menu between frames.
uint64_t mapPanelChild(uint64_t parent, uint32_t index, uintptr_t expectedVtable) {
    if (!parent) return 0;
    const auto count = *reinterpret_cast<const uint32_t*>(parent + kWidgetChildCount);
    if (count <= index || count > 512) return 0;
    const auto children = *reinterpret_cast<const uint64_t*>(parent + kWidgetChildren);
    if (!ptrOk(children)) return 0;
    const auto child = reinterpret_cast<const uint64_t*>(children)[index];
    if (!ptrOk(child) || *reinterpret_cast<const uintptr_t*>(child) != expectedVtable ||
        *reinterpret_cast<const uint64_t*>(child + kWidgetParent) != parent) return 0;
    return child;
}

uint64_t mapControls(uintptr_t base, uint64_t cam) {
    const auto panel = *reinterpret_cast<const uint64_t*>(cam + kWidgetParent);
    if (!ptrOk(panel) || *reinterpret_cast<const uintptr_t*>(panel) != base + kMapPanelVtable) return 0;
    return mapPanelChild(panel, 1, base + kMapControlsVtable);
}

uint64_t visibleChild(uint64_t parent, uint32_t index, uintptr_t expectedVtable) {
    const auto child = mapPanelChild(parent, index, expectedVtable);
    return child && *reinterpret_cast<const uint8_t*>(child + kWidgetVisible) == 1 ? child : 0;
}

bool filterBackdropVisibleSeh(uintptr_t base, uint64_t cam) {
    __try {
        return visibleChild(mapControls(base, cam), 0, base + kBackdropVtable) != 0;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

// Short labels and detail cards keep different backgrounds. The inactive
// one retains its last size, and the outer layout includes extra padding.
uint64_t floatingBackdrop(uintptr_t base, uint64_t content) {
    if (!content) return 0;
    const auto label = visibleChild(content, 3, base + kGridVtable);
    if (const auto bg = visibleChild(label, 0, base + kBackdropVtable)) return bg;
    const auto card = visibleChild(content, 0, base + kRowVtable);
    const auto body = visibleChild(card, 0, base + kGridVtable);
    return visibleChild(body, 0, base + kBackdropVtable);
}

struct WidgetBounds {
    float width, height, left, top;
};

MapPanelRect normalizedBounds(const WidgetBounds& canvas, const WidgetBounds& box) {
    // The UI canvas can differ from the viewport used for map projection.
    if (!(canvas.width > 0 && canvas.height > 0 && std::isfinite(canvas.width) && std::isfinite(canvas.height) &&
          box.width > 0 && box.width <= canvas.width && box.height > 0 && box.height <= canvas.height)) return {};
    const float x = box.left - canvas.left, y = box.top - canvas.top;
    if (!(x < canvas.width && y < canvas.height && x + box.width > 0 && y + box.height > 0)) return {};
    return {std::max(0.f, x / canvas.width), std::max(0.f, y / canvas.height),
            std::min(1.f, (x + box.width) / canvas.width), std::min(1.f, (y + box.height) / canvas.height)};
}

MapPanelRect widgetRect(const WidgetBounds& canvas, uint64_t widget, float sx, float sy) {
    WidgetBounds box;
    std::memcpy(&box, reinterpret_cast<const void*>(widget + kWidgetBounds), sizeof(box));
    // Positions already include the parent transform. Only sizes are local.
    box.width *= sx;
    box.height *= sy;
    return normalizedBounds(canvas, box);
}

// The action under a detail card (e.g. Invite Lucia) has a zero-height
// layout row. Its visible button and label supply the actual edges.
// PengVIn wraps __try in a lambda, so its returns need a deducible type.
MapPanelRect readActionSeh(uintptr_t base, uint64_t content, const WidgetBounds& canvas, float sx, float sy) {
    __try {
        const auto row = visibleChild(content, 1, base + kActionRowVtable);
        if (!row) return MapPanelRect{};
        const auto button = visibleChild(row, 0, base + kButtonVtable);
        const auto label = visibleChild(row, 1, base + kTextVtable);
        if (!button || !label) return MapPanelRect{};
        float scale[2];
        std::memcpy(scale, reinterpret_cast<const void*>(row + kWidgetScale), sizeof(scale));
        const auto key = widgetRect(canvas, button, sx * scale[0], sy * scale[1]);
        const auto text = widgetRect(canvas, label, sx * scale[0], sy * scale[1]);
        if (key == MapPanelRect{} || text == MapPanelRect{}) return MapPanelRect{};
        return MapPanelRect{std::min(key.left, text.left), std::min(key.top, text.top),
                            std::max(key.right, text.right), std::max(key.bottom, text.bottom)};
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return {};
    }
}

// The compact column has its own background sized to the visible categories.
// The adjacent list shares the grid but has a different height.
MapPanelRect categoryColumnRect(uintptr_t base, uint64_t grid, const WidgetBounds& canvas, float sx, float sy) {
    const auto columns = visibleChild(grid, 1, base + kGridVtable);
    const auto column = visibleChild(columns, 0, base + kRowVtable);
    const auto background = visibleChild(column, 0, base + kBackdropVtable);
    if (!background) return {};
    float scale[2];
    std::memcpy(scale, reinterpret_cast<const void*>(column + kWidgetScale), sizeof(scale));
    return widgetRect(canvas, background, sx * scale[0], sy * scale[1]);
}

enum class PanelSlot : uint32_t { Mission = 1, Categories = 2, Floating = 3 };

// Guard each branch independently so rebuilding one panel cannot drop the other.
MapPanelRect readPanelSeh(uintptr_t base, uint64_t cam, PanelSlot slot, MapPanelRect* action = nullptr) {
    __try {
        const auto controls = mapControls(base, cam);
        if (!controls || *reinterpret_cast<const uint8_t*>(controls + kWidgetVisible) != 1)
            return MapPanelRect{};
        const auto container = visibleChild(controls, static_cast<uint32_t>(slot), base + kMapContainerVtable);
        const auto row = visibleChild(container, 0, base + kRowVtable);
        const auto grid = visibleChild(row, 0, base + kGridVtable);
        if (!grid) return MapPanelRect{};
        WidgetBounds canvas;
        float scale[2];
        std::memcpy(&canvas, reinterpret_cast<const void*>(controls + kWidgetBounds), sizeof(canvas));
        std::memcpy(scale, reinterpret_cast<const void*>(row + kWidgetScale), sizeof(scale));
        if (slot == PanelSlot::Categories)
            return categoryColumnRect(base, grid, canvas, scale[0], scale[1]);
        const auto content = slot == PanelSlot::Floating ? visibleChild(grid, 0, base + kGridVtable) : 0;
        const auto backdrop = slot == PanelSlot::Mission
            ? visibleChild(grid, 0, base + kBackdropVtable) : floatingBackdrop(base, content);
        if (!backdrop) return MapPanelRect{};
        const auto bounds = widgetRect(canvas, backdrop, scale[0], scale[1]);
        if (action && bounds != MapPanelRect{})
            *action = readActionSeh(base, content, canvas, scale[0], scale[1]);
        return bounds;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return {};
    }
}

bool readLiveMapCamSeh(uintptr_t base, RawMapCapture* out) {
    std::memset(out, 0, sizeof(*out));
    __try {
        uint64_t mapMgr = *reinterpret_cast<const uint64_t*>(base + kRvaMapMgr);
        out->mapMgrPtr = mapMgr;
        if (!ptrOk(mapMgr)) return false;

        uint8_t openByte = *reinterpret_cast<const uint8_t*>(mapMgr + kMapMgrOpenFlagOffset);
        out->mapMgrOpen = (openByte == 1);
        if (!out->mapMgrOpen) return true;
        out->targetX = *reinterpret_cast<const float*>(mapMgr + kMapMgrTargetOffset);
        out->targetY = *reinterpret_cast<const float*>(mapMgr + kMapMgrTargetOffset + 4);

        uint64_t hub = *reinterpret_cast<const uint64_t*>(base + kRvaEventHub);
        if (!ptrOk(hub)) return true;

        uint32_t bucketCount = *reinterpret_cast<const uint32_t*>(hub + 0x28);
        uint64_t buckets = *reinterpret_cast<const uint64_t*>(hub + 0x20);
        if (bucketCount == 0 || bucketCount > 65536 || !ptrOk(buckets)) return true;

        uint32_t bIdx = kMapCamChannelId % bucketCount;
        uint64_t entry = *reinterpret_cast<const uint64_t*>(buckets + static_cast<uintptr_t>(bIdx) * 8ull);
        uint64_t listHead = 0;
        for (int hops = 0; hops < 32 && ptrOk(entry); ++hops) {
            if (*reinterpret_cast<const uint32_t*>(entry) == kMapCamChannelId) {
                listHead = *reinterpret_cast<const uint64_t*>(entry + 0x08);
                break;
            }
            entry = *reinterpret_cast<const uint64_t*>(entry + 0x28);
        }
        if (!ptrOk(listHead)) return true;

        uint64_t cur = listHead;
        for (int nodes = 0; nodes < 16 && ptrOk(cur); ++nodes) {
            uint64_t candCam = cur - kMapCamListenerOffset;
            if (ptrOk(candCam) && (candCam & 0x0Full) == 0) {
                uint64_t vtbl = *reinterpret_cast<const uint64_t*>(candCam);
                uint32_t wflags = *reinterpret_cast<const uint32_t*>(candCam + 0x148);
                uint8_t vis1 = *reinterpret_cast<const uint8_t*>(candCam + 0x153);
                uint8_t vis2 = *reinterpret_cast<const uint8_t*>(candCam + 0x155);
                uint64_t vpCtx = *reinterpret_cast<const uint64_t*>(candCam + kMapCamVpCtxOffset);

                if (ptrOk(vtbl) && (wflags & 0x400u) == 0 && vis1 == 1 && vis2 == 1 && ptrOk(vpCtx)) {
                    uint8_t vpValid = *reinterpret_cast<const uint8_t*>(vpCtx + kVpCtxValidFlagOffset);
                    float vpW = *reinterpret_cast<const float*>(vpCtx + kVpCtxSizeOffset);
                    float vpH = *reinterpret_cast<const float*>(vpCtx + kVpCtxSizeOffset + 4);
                    if (vpValid == 1 && vpW >= 100.0f && vpW <= 16384.0f && vpH >= 100.0f && vpH <= 16384.0f) {
                        const uintptr_t vp = static_cast<uintptr_t>(vpCtx + kVpCtxGrcViewportOffset);

                        // Lock-free double-read consistency check (prevents half-updated matrices/zPlane mid-pan)
                        float a00[16], a40[16], a80[16], a200[16], aCenter[3];
                        float b00[16], b40[16], b80[16], b200[16], bCenter[3];
                        bool consistent = false;
                        for (int attempt = 0; attempt < 8; ++attempt) {
                            std::memcpy(a00,  reinterpret_cast<const void*>(vp + 0x000), 64);
                            std::memcpy(a40,  reinterpret_cast<const void*>(vp + 0x040), 64);
                            std::memcpy(a80,  reinterpret_cast<const void*>(vp + 0x080), 64);
                            std::memcpy(a200, reinterpret_cast<const void*>(vp + 0x200), 64);
                            std::memcpy(aCenter, reinterpret_cast<const void*>(candCam + kMapCamCenterOffset), 12);
                            MemoryBarrier();
                            std::memcpy(b00,  reinterpret_cast<const void*>(vp + 0x000), 64);
                            std::memcpy(b40,  reinterpret_cast<const void*>(vp + 0x040), 64);
                            std::memcpy(b80,  reinterpret_cast<const void*>(vp + 0x080), 64);
                            std::memcpy(b200, reinterpret_cast<const void*>(vp + 0x200), 64);
                            std::memcpy(bCenter, reinterpret_cast<const void*>(candCam + kMapCamCenterOffset), 12);
                            if (std::memcmp(a00, b00, 64) == 0 && std::memcmp(a40, b40, 64) == 0 &&
                                std::memcmp(a80, b80, 64) == 0 && std::memcmp(a200, b200, 64) == 0 &&
                                std::memcmp(aCenter, bCenter, 12) == 0) {
                                consistent = true;
                                break;
                            }
                            YieldProcessor();
                        }
                        if (!consistent) return true;

                        out->foundCam = true;
                        out->mapCamPtr = candCam;
                        out->vpCtxPtr = vpCtx;
                        out->vpW = vpW;
                        out->vpH = vpH;
                        out->camCenterX = bCenter[0];
                        out->camCenterY = bCenter[1];
                        out->zPlane = bCenter[2];
                        out->cursorX = *reinterpret_cast<const float*>(vpCtx + kVpCtxCursorOffset);
                        out->cursorY = *reinterpret_cast<const float*>(vpCtx + kVpCtxCursorOffset + 4);
                        out->camZoom = *reinterpret_cast<const float*>(candCam + kMapCamZoomOffset);
                        out->camHeadingDeg = *reinterpret_cast<const float*>(candCam + kMapCamHeadingOffset);
                        out->inInterior = (*reinterpret_cast<const uint8_t*>(candCam + kMapCamInteriorOffset) != 0);
                        out->openingAnim = (*reinterpret_cast<const uint32_t*>(candCam + kMapCamOpeningOffset) != 0);
                        out->hasFlatZ = (*reinterpret_cast<const uint8_t*>(candCam + kMapCamFlatZFlagOffset) == 1);
                        out->flatZ = *reinterpret_cast<const float*>(candCam + kMapCamFlatZValueOffset);

                        std::memcpy(out->m00, b00, 64);
                        std::memcpy(out->m40, b40, 64);
                        std::memcpy(out->m80, b80, 64);
                        std::memcpy(out->m200, b200, 64);
                        return true;
                    }
                }
            }
            cur = *reinterpret_cast<const uint64_t*>(cur + 0x10);
        }
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

NativeMapSnapshot lerpSnapshot(const NativeMapSnapshot& a, const NativeMapSnapshot& b, float t) {
    NativeMapSnapshot r = b;
    r.zPlane = a.zPlane + (b.zPlane - a.zPlane) * t;
    r.camCenterX = a.camCenterX + (b.camCenterX - a.camCenterX) * t;
    r.camCenterY = a.camCenterY + (b.camCenterY - a.camCenterY) * t;
    r.camZoom = a.camZoom + (b.camZoom - a.camZoom) * t;
    r.fullComposite = Mat4Col::lerp(a.fullComposite, b.fullComposite, t);
    return r;
}

}  // namespace

bool NativeMapSnapshot::resolveProjectionExtent(float clientW, float clientH) {
    float nx = 0.0f, ny = 0.0f;
    if (!projectWorldToNorm(camCenterX, camCenterY, zPlane, nx, ny)) return false;
    const float projectedW = 2.0f * nx * vpW;
    const float projectedH = 2.0f * ny * vpH;

    // MapCam's center maps to half the dimensions used by its screen transform.
    // VODKA's ultrawide UI can report a different extent, while this transform
    // uses either the output dimensions or the title's original display mode.
    auto matchesCenter = [&](float w, float h) {
        return std::abs(projectedW - w) <= 8.0f && std::abs(projectedH - h) <= 8.0f;
    };
    if (matchesCenter(vpW, vpH)) return false;

    const float candidates[][2] = {
        {clientW, clientH},
        {3840.0f, 2160.0f}, {2560.0f, 1440.0f}, {1920.0f, 1080.0f},
        {1664.0f, 936.0f}, {1280.0f, 720.0f},
    };
    for (const auto& extent : candidates) {
        if (extent[0] > 1.0f && extent[1] > 1.0f && matchesCenter(extent[0], extent[1])) {
            vpW = extent[0];
            vpH = extent[1];
            return true;
        }
    }
    return false;
}

void MapProjectionExtent::apply(NativeMapSnapshot& snap, int clientW, int clientH) {
    if (!snap.active || m_clientW != clientW || m_clientH != clientH ||
        m_viewportW != snap.vpW || m_viewportH != snap.vpH) {
        m_clientW = clientW;
        m_clientH = clientH;
        m_viewportW = snap.vpW;
        m_viewportH = snap.vpH;
        m_projectionW = m_projectionH = 0.0f;
    }
    if (!snap.active) return;

    if (m_projectionW > 0.0f) {
        snap.vpW = m_projectionW;
        snap.vpH = m_projectionH;
    } else if (snap.resolveProjectionExtent(static_cast<float>(clientW), static_cast<float>(clientH))) {
        m_projectionW = snap.vpW;
        m_projectionH = snap.vpH;
    }
}

bool CameraSyncBuffer::holdLast(double nowSec, int delayMs, NativeMapSnapshot& out) const {
    // A missed capture can occur while the native camera is being updated.
    // Keep following the delayed timeline: returning the newest sample here would
    // make every pin jump ahead by the sync delay for one frame during a pan.
    if (m_samples.empty() || nowSec - m_lastSeenSameSec > 0.10) return false;
    return sample(nowSec, delayMs, out);
}

void CameraSyncBuffer::push(double timeSec, const NativeMapSnapshot& snap) {
    if (!snap.active) {
        clear();
        return;
    }
    if (!m_samples.empty() && (m_samples.back().snap.vpW != snap.vpW ||
                              m_samples.back().snap.vpH != snap.vpH)) {
        clear();
    }
    if (m_samples.empty()) {
        m_samples.push_back({timeSec, snap});
        m_lastSeenSameSec = timeSec;
        return;
    }

    const auto& last = m_samples.back();
    if (last.snap.fullComposite.equals(snap.fullComposite) &&
        last.snap.zPlane == snap.zPlane) {
        // Matrix unchanged (same game frame): never push duplicates during panning,
        // which would cause flat-then-jump staircase velocity artifacts.
        m_lastSeenSameSec = timeSec;
        return;
    }

    // Matrix changed to a new game frame!
    double gap = timeSec - last.timeSec;
    if (gap > 0.065) {
        // Camera was stationary before this motion started: insert an anchor right before motion
        // began so interpolation moves smoothly without crawling across the idle gap.
        // The last poll that saw the old matrix is only one poll interval (4 ms)
        // before this one, so anchoring there would squeeze a whole game frame
        // of motion into 4 ms once the delayed sample crosses it: the pins hold
        // still for the sync delay, then jump. Anchor one estimated game frame
        // back instead, like a steady-state interval.
        // Not after one long game frame in the middle of a pan: the map itself jumps then, and the
        // pins would leave well before it (97 px apart instead of 36 in a simulation at 27 fps).
        const double anchorT = gap < kRestSec ? std::max(last.timeSec, m_lastSeenSameSec)
                                              : timeSec - std::clamp(m_estGameFrameSec, 0.010, 0.035);
        if (anchorT > last.timeSec + 1e-4 && anchorT < timeSec - 1e-4) {
            m_samples.push_back({anchorT, last.snap});
        }
    } else if (gap >= 0.004 && gap <= 0.065) {
        m_estGameFrameSec = m_estGameFrameSec * 0.8 + gap * 0.2;
        ++m_frameSamples;
    }

    m_samples.push_back({timeSec, snap});
    m_lastSeenSameSec = timeSec;
    while (m_samples.size() > kMaxSamples) {
        m_samples.pop_front();
    }
}

bool CameraSyncBuffer::sample(double nowSec, int delayMs, NativeMapSnapshot& out) const {
    if (m_samples.empty()) return false;
    if (delayMs == 0 || m_samples.size() == 1) {
        out = m_samples.back().snap;
        return true;
    }

    double targetT = nowSec - (static_cast<double>(delayMs) * 0.001);

    // Delay compensation (positive delayMs -> sample past matrix matching game D3D12 swapchain latency)
    if (delayMs > 0) {
        if (targetT <= m_samples.front().timeSec) {
            out = m_samples.front().snap;
            return true;
        }
        if (targetT >= m_samples.back().timeSec) {
            out = m_samples.back().snap;
            return true;
        }
        for (size_t i = m_samples.size() - 1; i > 0; --i) {
            const auto& prev = m_samples[i - 1];
            const auto& next = m_samples[i];
            if (targetT >= prev.timeSec && targetT <= next.timeSec) {
                double span = next.timeSec - prev.timeSec;
                float alpha = (span > 1e-6) ? static_cast<float>((targetT - prev.timeSec) / span) : 1.0f;
                out = lerpSnapshot(prev.snap, next.snap, std::clamp(alpha, 0.0f, 1.0f));
                return true;
            }
        }
        out = m_samples.back().snap;
        return true;
    }

    // Negative delayMs -> forward extrapolation (with smooth stop-decay to prevent overshoot)
    const auto& last = m_samples.back();
    const auto& prev = m_samples[m_samples.size() - 2];
    if (prev.snap.fullComposite.equals(last.snap.fullComposite)) {
        out = last.snap;
        return true;
    }
    double dt = last.timeSec - prev.timeSec;
    double age = std::max(0.0, nowSec - last.timeSec);
    if (dt < 0.003 || dt > 0.12 || age > dt * 2.6) {
        out = last.snap;
        return true;
    }
    // Smoothly decay extrapolation toward 0 once age exceeds 1.2 game frames (camera stopping)
    double decay = 1.0;
    if (age > dt * 1.2) {
        decay = std::clamp(1.0 - (age - dt * 1.2) / (dt * 1.4), 0.0, 1.0);
    }
    double leadSec = std::clamp(targetT - last.timeSec, 0.0, 0.060) * decay;
    float t = 1.0f + static_cast<float>(leadSec / dt);
    out = lerpSnapshot(prev.snap, last.snap, std::clamp(t, 1.0f, 3.0f));
    return true;
}

Mat4Col NativeMapCamReader::computeFullComposite(const Mat4Col& m00, const Mat4Col& m40,
                                                 const Mat4Col& m80, const Mat4Col& m200) {
    Mat4Col a = Mat4Col::mul(m80, m40);
    Mat4Col b = Mat4Col::mul(a, m00);
    return Mat4Col::mul(m200, b);
}

void NativeMapCamReader::init(void* gameBase, uint32_t gameVersion) {
    m_base = reinterpret_cast<uintptr_t>(gameBase);
    m_verified = false;
    m_loggedFirstOpen = false;
    m_loggedHeightGrid = false;
    m_cachedHeightHdr = 0;
    m_cachedHeightGrid.reset();
    m_syncBuf.clear();
    if (!m_base) {
        vh::log("NativeMapCam: getGameBase() returned null");
        return;
    }
    if (unsupportedGameBuild(gameVersion)) {
        vh::log("NativeMapCam: game build %u is not supported (only %u): nothing is drawn on the map", gameVersion, kKnownGameBuild);
        return;
    }
    m_verified = probeBuildPrologueSeh(m_base, &m_imageSize);
    vh::log("NativeMapCam: base=0x%llX size=0x%zX verified=%d (read-only, tear-free, latency-synced)",
            static_cast<unsigned long long>(m_base), m_imageSize, m_verified ? 1 : 0);
}

bool NativeMapCamReader::poll(NativeMapSnapshot& out) {
    out = NativeMapSnapshot{};
    out.supportedBuild = m_verified;
    if (!m_verified || !m_base) return false;

    RawMapCapture raw{};
    const bool captured = readLiveMapCamSeh(m_base, &raw);
    out.mapMgrOpen = raw.mapMgrOpen;
    m_lastMgr = raw.mapMgrOpen ? raw.mapMgrPtr : 0;
    m_lastCam = raw.foundCam ? raw.mapCamPtr : 0;
    if (!captured) return false;
    if (!raw.foundCam) return true;

    Mat4Col m00{}, m40{}, m80{}, m200{};
    std::memcpy(m00.c, raw.m00, 64);
    std::memcpy(m40.c, raw.m40, 64);
    std::memcpy(m80.c, raw.m80, 64);
    std::memcpy(m200.c, raw.m200, 64);

    out.vpW = raw.vpW;
    out.vpH = raw.vpH;
    out.zPlane = std::isfinite(raw.zPlane) ? raw.zPlane : 0.0f;
    out.camCenterX = std::isfinite(raw.camCenterX) ? raw.camCenterX : 0.0f;
    out.camCenterY = std::isfinite(raw.camCenterY) ? raw.camCenterY : 0.0f;
    out.targetX = std::isfinite(raw.targetX) ? raw.targetX : out.camCenterX;
    out.targetY = std::isfinite(raw.targetY) ? raw.targetY : out.camCenterY;
    out.cursorX = m_cursorX = std::isfinite(raw.cursorX) ? raw.cursorX : 0.0f;
    out.cursorY = m_cursorY = std::isfinite(raw.cursorY) ? raw.cursorY : 0.0f;
    out.camZoom = (std::isfinite(raw.camZoom) && raw.camZoom > 0.0f) ? raw.camZoom : 1.0f;
    out.camHeadingDeg = std::isfinite(raw.camHeadingDeg) ? raw.camHeadingDeg : 0.0f;
    out.inInterior = raw.inInterior;
    out.openingAnim = raw.openingAnim;
    out.hasFlatZ = raw.hasFlatZ && std::isfinite(raw.flatZ);
    out.flatZ = out.hasFlatZ ? raw.flatZ : out.zPlane;
    if (!out.inInterior && !out.hasFlatZ) {
        auto grid = captureHeightGrid(raw.mapCamPtr, m_cachedHeightHdr, m_cachedHeightGrid);
        if (grid) m_cachedHeightGrid = grid;
        out.heightGrid = m_cachedHeightGrid;
    }
    out.fullComposite = computeFullComposite(m00, m40, m80, m200);
    out.active = true;

    if (!m_loggedFirstOpen) {
        m_loggedFirstOpen = true;
        float cnx = 0.0f, cny = 0.0f;
        bool projOk = out.projectWorldToNorm(out.camCenterX, out.camCenterY, out.zPlane, cnx, cny);
        vh::log("NativeMapCam OPEN: mapMgr=0x%llX mapCam=0x%llX vpCtx=0x%llX vp=%.0fx%.0f center=(%.1f,%.1f,z=%.1f) zoom=%.3f projCenter=(%.3f,%.3f) ok=%d",
                static_cast<unsigned long long>(raw.mapMgrPtr),
                static_cast<unsigned long long>(raw.mapCamPtr),
                static_cast<unsigned long long>(raw.vpCtxPtr),
                out.vpW, out.vpH, out.camCenterX, out.camCenterY, out.zPlane, out.camZoom,
                cnx, cny, projOk ? 1 : 0);
    }
    if (!m_loggedHeightGrid && out.heightGrid && out.heightGrid->valid) {
        m_loggedHeightGrid = true;
        float centerSample = out.zPlane;
        const bool sampleOk = out.heightGrid->sample(out.camCenterX, out.camCenterY, centerSample);
        vh::log("NativeMapCam HeightGrid: %ux%u cell=%.1fx%.1f min=(%.1f,%.1f,z=%.1f) zRange=%.1f samples=%zu centerSample=%.2f vs zPlane=%.2f (dz=%+.2f, ok=%d)",
                static_cast<unsigned>(out.heightGrid->gridW), static_cast<unsigned>(out.heightGrid->gridH),
                out.heightGrid->cellW, out.heightGrid->cellH,
                out.heightGrid->minX, out.heightGrid->minY, out.heightGrid->minZ,
                out.heightGrid->zRange, out.heightGrid->samples.size(),
                centerSample, out.zPlane, centerSample - out.zPlane, sampleOk ? 1 : 0);
    }
    return true;
}

bool isLiveMapCamObject(uintptr_t base, uint64_t mapCamPtr) {
    if (!ptrOk(mapCamPtr) || (mapCamPtr & 0x0Full) != 0) return false;
    if (*reinterpret_cast<const uint64_t*>(mapCamPtr) != static_cast<uint64_t>(base + kMapCamVtable)) return false;
    const uint32_t wflags = *reinterpret_cast<const uint32_t*>(mapCamPtr + 0x148);
    const uint8_t vis1 = *reinterpret_cast<const uint8_t*>(mapCamPtr + 0x153);
    const uint8_t vis2 = *reinterpret_cast<const uint8_t*>(mapCamPtr + 0x155);
    const uint64_t vpCtx = *reinterpret_cast<const uint64_t*>(mapCamPtr + kMapCamVpCtxOffset);
    if ((wflags & 0x400u) != 0 || vis1 != 1 || vis2 != 1 || !ptrOk(vpCtx)) return false;
    return *reinterpret_cast<const uint8_t*>(vpCtx + kVpCtxValidFlagOffset) == 1;
}

uint32_t readLockedBlipSeh(uintptr_t base, uint64_t mapCamPtr) {
    __try {
        if (!isLiveMapCamObject(base, mapCamPtr)) return 0u;
        return *reinterpret_cast<const volatile uint32_t*>(mapCamPtr + kMapCamLockedBlipOffset);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return 0u;
    }
}

bool unlockLockedBlipSeh(uintptr_t base, uint64_t mapCamPtr, uint32_t expectedHandle) {
    __try {
        if (!expectedHandle || !isLiveMapCamObject(base, mapCamPtr)) return false;
        if (*reinterpret_cast<const volatile uint32_t*>(mapCamPtr + kMapCamLockedBlipOffset) != expectedHandle)
            return false;
        *reinterpret_cast<volatile uint8_t*>(mapCamPtr + kMapCamPanUnlockOffset) = 2u;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool NativeMapCamReader::filterMenuExpanded() const {
    // At level one the player can still be choosing a category with the
    // entire list open. Only the next Back closes the list and restores the tabs.
    struct { uint32_t capacity, depth; } stack{};
    if (!m_verified || kRvaMapFilterStack + sizeof(stack) > m_imageSize ||
        !copyBlockSeh(m_base + kRvaMapFilterStack, &stack, sizeof(stack))) return false;
    if (stack.capacity != 10 || !stack.depth || stack.depth > stack.capacity) return false;
    return stack.depth > 1 || (ptrOk(m_lastCam) && filterBackdropVisibleSeh(m_base, m_lastCam));
}

MapPanels NativeMapCamReader::panelBounds() const {
    if (!m_verified || !ptrOk(m_lastCam)) return {};
    MapPanels result{};
    result.floating = readPanelSeh(m_base, m_lastCam, PanelSlot::Floating, &result.action);
    result.mission = readPanelSeh(m_base, m_lastCam, PanelSlot::Mission);
    result.categoryColumn = readPanelSeh(m_base, m_lastCam, PanelSlot::Categories);
    return result;
}

uint32_t NativeMapCamReader::lockedBlipHandle() const {
    if (!m_verified || !ptrOk(m_lastCam)) return 0u;
    return readLockedBlipSeh(m_base, m_lastCam);
}

bool NativeMapCamReader::unlockLockedBlip(uint32_t handle) const {
    if (!m_verified || !handle || !ptrOk(m_lastCam)) return false;
    return unlockLockedBlipSeh(m_base, m_lastCam, handle);
}

bool NativeMapCamReader::readObjects(void* camOut, void* mgrOut, size_t bytes) const {
    if (!ptrOk(m_lastCam) || !ptrOk(m_lastMgr)) return false;
    return copyBlockSeh(m_lastCam, camOut, bytes) && copyBlockSeh(m_lastMgr, mgrOut, bytes);
}

int AutoSyncDelay::target(double frameSec, bool frameGen) {
    const double frameMs = std::clamp(frameSec * 1000.0, 5.0, 66.7);
    return std::clamp(static_cast<int>(std::lround(frameMs * (frameGen ? 1.85 : 1.15) - 6.0)), 0, 150);
}

bool AutoSyncDelay::update(double nowSec, double frameSec, int frameSamples, bool frameGen) {
    if (frameSamples < 12) return false;
    if (!m_measured) m_avgFrameSec = frameSec;
    else if (frameSamples != m_lastSamples) m_avgFrameSec += (frameSec - m_avgFrameSec) * 0.04;
    m_lastSamples = frameSamples;
    if (m_measured && nowSec - m_lastSec < 1.0) return false;
    const int wanted = target(m_avgFrameSec, frameGen);
    if (m_measured && std::abs(wanted - m_valueMs) < 4) return false;
    const bool changed = wanted != m_valueMs || !m_measured;
    m_valueMs = wanted;
    m_lastSec = nowSec;
    m_measured = true;
    return changed;
}

bool frameGenLoaded() {
    for (const wchar_t* name : {L"sl.dlss_g.dll", L"nvngx_dlssg.dll", L"libxess_fg.dll",
                                L"amd_fidelityfx_framegeneration_dx12.dll",
                                L"MFGUnlocker.dll", L"RTX40MFG.asi", L"RTXMFG.asi"}) {
        if (GetModuleHandleW(name) != nullptr) return true;
    }
    return false;
}

bool NativeMapCamReader::pollSynced(double nowSec, int syncDelayMs, NativeMapSnapshot& out) {
    NativeMapSnapshot fresh{};
    const bool captured = poll(fresh);
    if (!fresh.active) {
        if (fresh.mapMgrOpen && m_syncBuf.holdLast(nowSec, syncDelayMs, out)) {
            out.cursorX = m_cursorX;
            out.cursorY = m_cursorY;
            return true;
        }
        m_syncBuf.clear();
        out = fresh;
        return captured;
    }
    m_syncBuf.push(nowSec, fresh);
    if (!m_syncBuf.sample(nowSec, syncDelayMs, out)) {
        out = fresh;
    }
    out.cursorX = fresh.cursorX;  // the buffer keeps nothing new while the map is still
    out.cursorY = fresh.cursorY;
    return true;
}

}  // namespace lmap
