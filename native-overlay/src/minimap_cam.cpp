// Camera of the game's minimap. Addresses and offsets for build 1794606036 found by Logard0
// (Leonida-Map-Tracker-3D, MIT), read the same way: every read is fault-safe and read-only.
// PengVIn build: leonida-map-tracker/include/lmap_seh.h comes in first and takes over the name __try (from libstdc++
// too). A standard header added here must be added to the list at its top as well, or the Linux build breaks.
#include "minimap_cam.h"
#include "vicehook_dyn.h"
#include <windows.h>
#include <cstring>

namespace lmap {

namespace {

constexpr uintptr_t kRvaMapMgr               = 0x074FC260ull;
constexpr uintptr_t kRvaMapViewportMgr       = 0x07BC7E60ull;  // owns the active and rendered map viewports
constexpr uintptr_t kRvaVpCtxVtable          = 0x0630EBF8ull;  // vtable of a map viewport context
constexpr uintptr_t kRvaMinimapVtable        = 0x0619EBA0ull;  // CMinimap widget: 0x300 bytes, own visible at +0x154
constexpr uintptr_t kMinimapOwnVisibleOffset = 0x154ull;
constexpr uintptr_t kMinimapVisibleOffset    = 0x155ull;       // effective visible: own AND every parent widget
constexpr size_t    kMinimapScanBytesPerPoll = 8ull << 20;
constexpr uintptr_t kMapMgrOpenFlagOffset    = 0x40Dull;
constexpr uintptr_t kVpMgrActivePtrsOffset   = 0x148ull;   // up to 2
constexpr uintptr_t kVpMgrActiveCountOffset  = 0x158ull;
constexpr uintptr_t kVpMgrRenderPtrsOffset   = 0x228ull;   // up to 2
constexpr uintptr_t kVpCtxIdOffset           = 0x19A30ull; // joaat of the viewport's name
constexpr uintptr_t kVpCtxSizeOffset         = 0x19A44ull;
constexpr uintptr_t kVpCtxZScaleOffset       = 0x19A90ull;
constexpr uintptr_t kVpCtxScissorActiveOffset = 0x19AADull;
constexpr uintptr_t kVpCtxGrcViewportOffset  = 0x1A4E0ull;
constexpr uintptr_t kVpCtxValidFlagOffset    = 0x1ABF4ull;
constexpr uintptr_t kGrcVpSizeOffset         = 0x404ull;
constexpr uintptr_t kGrcVpCamZOffset         = 0x738ull;
constexpr uintptr_t kGrcVpCropRectOffset     = 0x940ull;   // {left, bottom, right, top} in target pixels
constexpr uint32_t  kPauseMapId              = 0x0D90A8D1u; // joaat("pausemap")

inline bool ptrOk(uint64_t p) { return p >= 0x10000ull && (p >> 47) == 0 && (p & 3ull) == 0; }

inline bool validSize(float w, float h) {
    return std::isfinite(w) && std::isfinite(h) && w > 1.0f && w <= 16384.0f && h > 1.0f && h <= 16384.0f;
}

struct RawRadar {
    uint32_t id;
    float vpW, vpH, zPlane, zScale;
    uint8_t scissor;
    float crop[4];
    float m00[16], m40[16], m80[16], m200[16];
};

// The viewport contexts the game uses now; none while the pause map is open (no minimap then)
bool collectViewportsSeh(uintptr_t base, uint64_t out[4], int* count) {
    *count = 0;
    __try {
        const uint64_t mapMgr = *reinterpret_cast<const uint64_t*>(base + kRvaMapMgr);
        if (ptrOk(mapMgr) && *reinterpret_cast<const uint8_t*>(mapMgr + kMapMgrOpenFlagOffset) == 1) return false;
        const uint64_t vpMgr = *reinterpret_cast<const uint64_t*>(base + kRvaMapViewportMgr);
        if (!ptrOk(vpMgr)) return false;
        auto add = [&](uint64_t p) {
            if (!ptrOk(p) || *count >= 4) return;
            for (int i = 0; i < *count; ++i) if (out[i] == p) return;
            out[(*count)++] = p;
        };
        int active = *reinterpret_cast<const int32_t*>(vpMgr + kVpMgrActiveCountOffset);
        active = active < 0 ? 0 : (active > 2 ? 2 : active);
        for (int i = 0; i < active; ++i) add(*reinterpret_cast<const uint64_t*>(vpMgr + kVpMgrActivePtrsOffset + i * 8ull));
        for (int i = 0; i < 2; ++i) add(*reinterpret_cast<const uint64_t*>(vpMgr + kVpMgrRenderPtrsOffset + i * 8ull));
        return *count > 0;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        *count = 0;
        return false;
    }
}

// The game's minimap HUD: the CMinimap widget is drawn only while its effective visibility byte is 1.
// On foot in Dynamic mode the widget stays alive with 0; in a vehicle or with "On" it is 1.
bool minimapVisibleSeh(uintptr_t base, uint64_t cm, bool* visible) {
    __try {
        if (!ptrOk(cm) || *reinterpret_cast<const uint64_t*>(cm) != static_cast<uint64_t>(base + kRvaMinimapVtable)) return false;
        const uint8_t own = *reinterpret_cast<const uint8_t*>(cm + kMinimapOwnVisibleOffset);
        const uint8_t eff = *reinterpret_cast<const uint8_t*>(cm + kMinimapVisibleOffset);
        if (own > 1 || eff > 1) return false;
        *visible = eff == 1;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

// Finds the CMinimap widget by its vtable in private writable memory; a candidate must also carry
// 0/1 in the two widget visibility bytes, so a vtable pointer left in freed memory does not match.
bool scanMinimapRangeSeh(uintptr_t from, uintptr_t to, uint64_t want, uint64_t* found) {
    __try {
        for (uintptr_t p = from; p < to; p += 8) {
            if (*reinterpret_cast<const uint64_t*>(p) != want) continue;
            const uint8_t own = *reinterpret_cast<const uint8_t*>(p + kMinimapOwnVisibleOffset);
            const uint8_t eff = *reinterpret_cast<const uint8_t*>(p + kMinimapVisibleOffset);
            if (own <= 1 && eff <= 1) {
                *found = p;
                return true;
            }
        }
        return false;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool readViewportSeh(uintptr_t base, uint64_t vpCtx, RawRadar* out) {
    std::memset(out, 0, sizeof(*out));
    __try {
        if (*reinterpret_cast<const uint64_t*>(vpCtx) != static_cast<uint64_t>(base + kRvaVpCtxVtable)) return false;
        if (*reinterpret_cast<const uint8_t*>(vpCtx + kVpCtxValidFlagOffset) == 0) return false;
        const uintptr_t vp = static_cast<uintptr_t>(vpCtx + kVpCtxGrcViewportOffset);
        float w = *reinterpret_cast<const float*>(vpCtx + kVpCtxSizeOffset);
        float h = *reinterpret_cast<const float*>(vpCtx + kVpCtxSizeOffset + 4);
        if (!validSize(w, h)) {
            w = *reinterpret_cast<const float*>(vp + kGrcVpSizeOffset);
            h = *reinterpret_cast<const float*>(vp + kGrcVpSizeOffset + 4);
            if (!validSize(w, h)) return false;
        }
        // The four matrices read twice: the game thread may be writing them
        float b[4][16];
        bool same = false;
        for (int attempt = 0; attempt < 8 && !same; ++attempt) {
            std::memcpy(out->m00, reinterpret_cast<const void*>(vp + 0x000), 64);
            std::memcpy(out->m40, reinterpret_cast<const void*>(vp + 0x040), 64);
            std::memcpy(out->m80, reinterpret_cast<const void*>(vp + 0x080), 64);
            std::memcpy(out->m200, reinterpret_cast<const void*>(vp + 0x200), 64);
            MemoryBarrier();
            std::memcpy(b[0], reinterpret_cast<const void*>(vp + 0x000), 64);
            std::memcpy(b[1], reinterpret_cast<const void*>(vp + 0x040), 64);
            std::memcpy(b[2], reinterpret_cast<const void*>(vp + 0x080), 64);
            std::memcpy(b[3], reinterpret_cast<const void*>(vp + 0x200), 64);
            same = std::memcmp(out->m00, b[0], 64) == 0 && std::memcmp(out->m40, b[1], 64) == 0 &&
                   std::memcmp(out->m80, b[2], 64) == 0 && std::memcmp(out->m200, b[3], 64) == 0;
            if (!same) YieldProcessor();
        }
        if (!same) return false;
        out->id = *reinterpret_cast<const uint32_t*>(vpCtx + kVpCtxIdOffset);
        out->vpW = w;
        out->vpH = h;
        out->zPlane = *reinterpret_cast<const float*>(vp + kGrcVpCamZOffset);
        out->zScale = *reinterpret_cast<const float*>(vpCtx + kVpCtxZScaleOffset);
        out->scissor = *reinterpret_cast<const uint8_t*>(vpCtx + kVpCtxScissorActiveOffset);
        std::memcpy(out->crop, reinterpret_cast<const void*>(vp + kGrcVpCropRectOffset), 16);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

}  // namespace

namespace {
bool copySeh(uint64_t from, void* to, size_t size) {
    __try {
        std::memcpy(to, reinterpret_cast<const void*>(from), size);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}
}  // namespace

bool MinimapCamReader::dumpViewport(void* out, size_t size) const {
    return ptrOk(m_lastVpCtx) && copySeh(m_lastVpCtx, out, size);
}

void MinimapCamReader::init(uintptr_t gameBase, bool verified) {
    m_base = gameBase;
    m_verified = verified && gameBase != 0;
    m_lastVpCtx = 0;
    m_minimap = 0;
    m_scanAt = 0;
    m_scanMax = 0;
    m_nextScanMs = 0;
    m_scanExhausted = false;
    m_foundLogged = false;
    m_logged = false;
}

// The widget lives in a private heap allocation we have no static pointer to; its vtable makes it
// findable once. Reading goes on in slices so first use does not hold up a frame for long.
void MinimapCamReader::scanMinimap() {
    const uint64_t now = GetTickCount64();
    if (m_scanAt == 0) {
        if (m_scanExhausted) {
            if (now < m_nextScanMs) return;
            m_scanExhausted = false;
        }
        SYSTEM_INFO si{};
        GetSystemInfo(&si);
        m_scanAt = (reinterpret_cast<uintptr_t>(si.lpMinimumApplicationAddress) + 7ull) & ~static_cast<uintptr_t>(7ull);
        m_scanMax = reinterpret_cast<uintptr_t>(si.lpMaximumApplicationAddress);
    }
    const uint64_t want = static_cast<uint64_t>(m_base + kRvaMinimapVtable);
    size_t budget = kMinimapScanBytesPerPoll;
    int regions = 0;
    while (budget > 0 && m_scanAt < m_scanMax && ++regions <= 100000) {
        MEMORY_BASIC_INFORMATION mbi{};
        if (VirtualQuery(reinterpret_cast<const void*>(m_scanAt), &mbi, sizeof(mbi)) != sizeof(mbi) ||
            mbi.RegionSize == 0) {
            m_scanAt += 0x1000;
            continue;
        }
        const uintptr_t regionEnd = reinterpret_cast<uintptr_t>(mbi.BaseAddress) + mbi.RegionSize;
        if (regionEnd <= m_scanAt) {
            m_scanAt += 0x1000;
            continue;
        }
        const DWORD rw = PAGE_READWRITE | PAGE_WRITECOPY | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY;
        const bool readable = mbi.State == MEM_COMMIT && mbi.Type == MEM_PRIVATE &&
                              !(mbi.Protect & (PAGE_GUARD | PAGE_NOACCESS)) && (mbi.Protect & rw) != 0;
        if (!readable) {
            m_scanAt = regionEnd;
            continue;
        }
        const uintptr_t chunkEnd = std::min(regionEnd, m_scanAt + static_cast<uintptr_t>(budget));
        uint64_t found = 0;
        if (scanMinimapRangeSeh(m_scanAt, chunkEnd, want, &found)) {
            m_minimap = found;
            m_scanAt = 0;
            m_scanExhausted = false;
            if (!m_foundLogged) {
                m_foundLogged = true;
                vh::log("Minimap visibility: widget at +0x%llX", static_cast<unsigned long long>(found - m_base));
            }
            return;
        }
        budget -= static_cast<size_t>(chunkEnd - m_scanAt);
        m_scanAt = chunkEnd;
    }
    if (m_scanAt >= m_scanMax) {
        m_scanAt = 0;
        m_scanExhausted = true;
        m_nextScanMs = GetTickCount64() + 5000;
    }
}

bool MinimapCamReader::poll(double playerWx, double playerWy, double playerWz, MinimapSnapshot& out) {
    out = MinimapSnapshot{};
    if (!m_verified) return false;

    // Icons only while the game's minimap HUD is actually shown. If the widget cannot be found, the
    // reader keeps working as before rather than hiding the icons forever.
    if (m_minimap == 0) {
        scanMinimap();
        if (m_minimap == 0 && !m_scanExhausted) return false;
    }
    if (m_minimap != 0) {
        bool visible = false;
        if (!minimapVisibleSeh(m_base, m_minimap, &visible)) {  // widget gone (loading screen): look again
            m_minimap = 0;
            m_scanAt = 0;
            m_scanExhausted = false;
            return false;
        }
        if (!visible) return false;
    }

    uint64_t candidates[4] = {};
    int count = 0;
    if (!collectViewportsSeh(m_base, candidates, &count)) return false;

    MinimapSnapshot best;
    uint64_t bestCtx = 0;
    int bestScore = -1;
    for (int i = 0; i < count; ++i) {
        RawRadar raw;
        if (!readViewportSeh(m_base, candidates[i], &raw) || raw.id == kPauseMapId) continue;
        MinimapSnapshot cand;
        cand.active = true;
        cand.vpW = raw.vpW;
        cand.vpH = raw.vpH;
        cand.zPlane = std::isfinite(raw.zPlane) ? raw.zPlane : 0.0f;
        cand.zScale = std::isfinite(raw.zScale) ? raw.zScale : -1.0f;
        Mat4Col m00, m40, m80, m200;
        std::memcpy(m00.c, raw.m00, 64);
        std::memcpy(m40.c, raw.m40, 64);
        std::memcpy(m80.c, raw.m80, 64);
        std::memcpy(m200.c, raw.m200, 64);
        cand.fullComposite = NativeMapCamReader::computeFullComposite(m00, m40, m80, m200);
        // The crop only counts while the game's scissor is on
        const float l = raw.crop[0], bottom = raw.crop[1], r = raw.crop[2], t = raw.crop[3];
        if (raw.scissor != 0 && std::isfinite(l) && std::isfinite(bottom) && std::isfinite(r) && std::isfinite(t) &&
            r > l + 1.0f && bottom > t + 1.0f && l >= -1.0f && t >= -1.0f && r <= cand.vpW + 1.0f && bottom <= cand.vpH + 1.0f) {
            cand.hasCrop = true;
            cand.cropX = l;
            cand.cropY = t;
            cand.cropW = r - l;
            cand.cropH = bottom - t;
        }
        float nx = 0.0f, ny = 0.0f;
        if (!cand.projectWorldToNorm(playerWx, playerWy, cand.projZ(playerWz), nx, ny)) continue;
        if (nx < -0.15f || nx > 1.15f || ny < -0.15f || ny > 1.15f) continue;
        int score = 0;
        if (nx >= 0.0f && nx <= 1.0f && ny >= 0.0f && ny <= 1.0f) score += 2;
        if (std::fabs(cand.vpW - 994.0f) < 2.0f && std::fabs(cand.vpH - 624.0f) < 2.0f) score += 4;  // the radar's target
        if (score > bestScore) {
            best = cand;
            bestCtx = candidates[i];
            bestScore = score;
        }
    }
    if (!best.active) return false;
    m_lastVpCtx = bestCtx;
    out = best;
    if (!m_logged) {
        m_logged = true;
        vh::log("MinimapCam: radar %.0fx%.0f, crop %d (%.0f,%.0f %.0fx%.0f), zScale %.3f",
                out.vpW, out.vpH, out.hasCrop ? 1 : 0, out.cropX, out.cropY, out.cropW, out.cropH, out.zScale);
    }
    return true;
}

}  // namespace lmap
