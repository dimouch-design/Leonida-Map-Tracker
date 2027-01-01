// Read-only CObject fwPool + CModelInfo 64-bit modelHash scanner on build 1794606036.
// PengVIn build: leonida-map-tracker/include/lmap_seh.h comes in first (-include) for files with __try.
// Keep standard headers limited to those pre-included in lmap_seh.h.
#include "object_pool_scan.h"
#include "game_build.h"
#include <windows.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <limits>

namespace lmap {

namespace {

constexpr uintptr_t kRvaObjectPoolPtr      = 0x0ABBE2E8ull;
constexpr uintptr_t kRvaModelInfoArrayPtr  = 0x076D5C98ull;  // const uint8_t*
constexpr uintptr_t kRvaModelInfoStride    = 0x076D5CA0ull;  // uint32_t
constexpr uintptr_t kRvaModelInfoBitmapPtr = 0x076D5CC0ull;  // const uint8_t*

constexpr uintptr_t kMinValidPtr           = 0x10000ull;
constexpr uint32_t  kMinObjectStride       = 0x80u;
constexpr uint32_t  kMaxObjectStride       = 0x4000u;
constexpr uint32_t  kMaxObjectCapacity     = 65536u;
constexpr uint8_t   kEntityTypeObject      = 4u;
constexpr uint32_t  kInvalidModelIndex     = 0x3FFFFFu;
constexpr float     kSectorSizeMeters      = 32.0f;
constexpr size_t    kSlotChunkWords        = 1024u;  // 4 KiB page chunk

struct RawFwPoolHeader {
    uintptr_t storage = 0u;   // +0x00
    uint32_t  stride = 0u;    // +0x08 (0x110 for CObject)
    uint32_t  capacity = 0u;  // +0x0C
    uint32_t  used = 0u;      // +0x10
    uint32_t  reserved = 0u;  // +0x14
    uintptr_t pages = 0u;     // +0x18
    uint64_t  freeHead = 0u;  // +0x20
    uintptr_t slots = 0u;     // +0x28 (uint32_t[capacity])
    uint32_t  mask = 0u;      // +0x30 (0x0001FFFF)
    uint32_t  padding = 0u;   // +0x34
};
static_assert(sizeof(RawFwPoolHeader) == 0x38u, "RawFwPoolHeader must be 0x38 bytes");

struct ModelTableGlobals {
    uintptr_t arrayPtr = 0u;
    uint32_t  stride = 0u;
    uintptr_t bitmapPtr = 0u;
};

inline bool ptrOk(uintptr_t p) {
    return p >= kMinValidPtr && (static_cast<uint64_t>(p) >> 47) == 0u;
}

bool readPoolAndModelGlobalsSeh(uintptr_t base, RawFwPoolHeader* outPool, ModelTableGlobals* outModels) {
    __try {
        const uintptr_t poolPtr = *reinterpret_cast<const uintptr_t*>(base + kRvaObjectPoolPtr);
        if (!ptrOk(poolPtr)) return false;
        std::memcpy(outPool, reinterpret_cast<const void*>(poolPtr), sizeof(*outPool));
        outModels->arrayPtr  = *reinterpret_cast<const uintptr_t*>(base + kRvaModelInfoArrayPtr);
        outModels->stride    = *reinterpret_cast<const uint32_t*>(base + kRvaModelInfoStride);
        outModels->bitmapPtr = *reinterpret_cast<const uintptr_t*>(base + kRvaModelInfoBitmapPtr);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool readSlotWordsSeh(uintptr_t addr, uint32_t* dst, size_t count) {
    __try {
        std::memcpy(dst, reinterpret_cast<const void*>(addr), count * sizeof(uint32_t));
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool readObjectProbeSeh(uintptr_t entAddr, uintptr_t* outArchetype, uint8_t* outType,
                        float* outWx, float* outWy, float* outWz) {
    __try {
        uint8_t hdr[0x80];
        std::memcpy(hdr, reinterpret_cast<const void*>(entAddr), sizeof(hdr));
        uintptr_t vtable = 0u;
        uintptr_t archetype = 0u;
        std::memcpy(&vtable, hdr + 0x00u, sizeof(vtable));
        std::memcpy(&archetype, hdr + 0x20u, sizeof(archetype));
        if (!ptrOk(vtable) || !ptrOk(archetype)) return false;
        const uint8_t entType = hdr[0x30u];
        float lx = 0.0f, ly = 0.0f, lz = 0.0f;
        uint32_t sector = 0u;
        std::memcpy(&lx, hdr + 0x70u, 4u);
        std::memcpy(&ly, hdr + 0x74u, 4u);
        std::memcpy(&lz, hdr + 0x78u, 4u);
        std::memcpy(&sector, hdr + 0x7Cu, 4u);
        const auto sx = static_cast<int16_t>(sector & 0xFFFFu);
        const auto sy = static_cast<int16_t>((sector >> 16u) & 0xFFFFu);
        *outArchetype = archetype;
        *outType = entType;
        *outWx = lx + kSectorSizeMeters * static_cast<float>(sx);
        *outWy = ly + kSectorSizeMeters * static_cast<float>(sy);
        *outWz = lz;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool readModelHash64Seh(uintptr_t archetype, const ModelTableGlobals& models, uint64_t* outModel64) {
    __try {
        const uint32_t rawIdx = *reinterpret_cast<const uint32_t*>(archetype + 0x5Cu);
        const uint32_t modelIdx = rawIdx & kInvalidModelIndex;
        if (modelIdx == kInvalidModelIndex) return false;
        const uint8_t* bitmap = reinterpret_cast<const uint8_t*>(models.bitmapPtr);
        if ((bitmap[modelIdx >> 3u] & static_cast<uint8_t>(1u << (modelIdx & 7u))) == 0u) return false;
        const uintptr_t entryAddr = models.arrayPtr + static_cast<size_t>(modelIdx) * models.stride;
        const uintptr_t modelInfo = *reinterpret_cast<const uintptr_t*>(entryAddr);
        if (!ptrOk(modelInfo)) return false;
        *outModel64 = *reinterpret_cast<const uint64_t*>(modelInfo + 0x60u);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool isFiniteSearchSphere(float cx, float cy, float cz, float maxRadius) {
    const bool coordsOk = std::isfinite(cx) && std::isfinite(cy) && std::isfinite(cz);
    return coordsOk && std::isfinite(maxRadius) && maxRadius > 0.0f;
}

bool isValidPoolHeader(const RawFwPoolHeader& pool) {
    if (!ptrOk(pool.storage) || !ptrOk(pool.slots) || pool.mask == 0u) return false;
    if (pool.stride < kMinObjectStride || pool.stride > kMaxObjectStride) return false;
    if (pool.capacity == 0u || pool.capacity > kMaxObjectCapacity) return false;
    const uint64_t storageBytes = static_cast<uint64_t>(pool.capacity) * static_cast<uint64_t>(pool.stride);
    const uint64_t slotsBytes = static_cast<uint64_t>(pool.capacity) * sizeof(uint32_t);
    const uintptr_t maxAddr = std::numeric_limits<uintptr_t>::max();
    return storageBytes <= maxAddr - pool.storage && slotsBytes <= maxAddr - pool.slots;
}

bool isValidModelTable(const ModelTableGlobals& models) {
    if (!ptrOk(models.arrayPtr) || !ptrOk(models.bitmapPtr)) return false;
    return models.stride >= sizeof(uintptr_t) && models.stride <= 0x1000u;
}

struct PoolScanContext {
    RawFwPoolHeader pool{};
    ModelTableGlobals models{};
    double cx = 0.0;
    double cy = 0.0;
    double cz = 0.0;
    uint64_t targetModel64 = 0ull;
    double bestDistSq = 0.0;
    bool found = false;
};

bool isBetterDistance(double distSq, double bestDistSq, bool alreadyFound) {
    if (!std::isfinite(distSq)) return false;
    return alreadyFound ? (distSq < bestDistSq) : (distSq <= bestDistSq);
}

void inspectObjectSlot(PoolScanContext& ctx, uint32_t slotIdx, uint32_t slotState, ObjectPoolMatch& out) {
    // RAGE9 fwPool occupancy predicate: all bits in pool.mask set
    if (((~slotState) & ctx.pool.mask) != 0u) return;
    const uintptr_t entAddr = ctx.pool.storage + static_cast<uintptr_t>(slotIdx) * ctx.pool.stride;
    uintptr_t archetype = 0u;
    uint8_t entType = 0u;
    float wx = 0.0f, wy = 0.0f, wz = 0.0f;
    if (!readObjectProbeSeh(entAddr, &archetype, &entType, &wx, &wy, &wz) || entType != kEntityTypeObject) return;
    if (!std::isfinite(wx) || !std::isfinite(wy) || !std::isfinite(wz)) return;

    const double dx = static_cast<double>(wx) - ctx.cx;
    const double dy = static_cast<double>(wy) - ctx.cy;
    const double dz = static_cast<double>(wz) - ctx.cz;
    const double distSq = dx * dx + dy * dy + dz * dz;
    if (!isBetterDistance(distSq, ctx.bestDistSq, ctx.found)) return;

    uint64_t objModel64 = 0ull;
    if (!readModelHash64Seh(archetype, ctx.models, &objModel64) || objModel64 != ctx.targetModel64) return;

    ctx.bestDistSq = distSq;
    ctx.found = true;
    out.wx = wx;
    out.wy = wy;
    out.wz = wz;
    out.dist3d = static_cast<float>(std::sqrt(distSq));
}

}  // namespace

bool copyGameMemory(uintptr_t from, void* to, size_t bytes) {
    if (!ptrOk(from)) return false;
    __try {
        std::memcpy(to, reinterpret_cast<const void*>(from), bytes);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool findNearestObjectInPoolByModel64(const void* gameBase, uint32_t gameVersion,
                                      float centerX, float centerY, float centerZ, float maxRadius,
                                      uint64_t targetModel64, ObjectPoolMatch& out) {
    out = {};
    if (!gameBase || gameVersion != kKnownGameBuild || targetModel64 == 0ull) return false;
    if (!isFiniteSearchSphere(centerX, centerY, centerZ, maxRadius)) return false;

    PoolScanContext ctx{};
    ctx.cx = static_cast<double>(centerX);
    ctx.cy = static_cast<double>(centerY);
    ctx.cz = static_cast<double>(centerZ);
    ctx.targetModel64 = targetModel64;
    ctx.bestDistSq = static_cast<double>(maxRadius) * static_cast<double>(maxRadius);

    const uintptr_t base = reinterpret_cast<uintptr_t>(gameBase);
    if (!readPoolAndModelGlobalsSeh(base, &ctx.pool, &ctx.models)) return false;
    if (!isValidPoolHeader(ctx.pool) || !isValidModelTable(ctx.models)) return false;

    std::array<uint32_t, kSlotChunkWords> slotChunk{};
    uint32_t idx = 0u;
    while (idx < ctx.pool.capacity) {
        const uintptr_t chunkAddr = ctx.pool.slots + static_cast<uintptr_t>(idx) * sizeof(uint32_t);
        const size_t pageWords = std::max<size_t>(1u, (0x1000u - (chunkAddr & 0xFFFu)) / sizeof(uint32_t));
        const size_t count = std::min<size_t>({static_cast<size_t>(ctx.pool.capacity - idx), pageWords, slotChunk.size()});
        if (readSlotWordsSeh(chunkAddr, slotChunk.data(), count)) {
            for (size_t j = 0u; j < count; ++j) {
                inspectObjectSlot(ctx, idx + static_cast<uint32_t>(j), slotChunk[j], out);
            }
        }
        idx += static_cast<uint32_t>(count);
    }
    return ctx.found;
}

}  // namespace lmap
