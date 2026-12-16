#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <deque>

namespace lmap {

struct Mat4Col {
    // 4 columns of 4 floats (column-major, matching RAGE grcViewport SIMD layout)
    float c[4][4] = {};

    static Mat4Col mul(const Mat4Col& a, const Mat4Col& b) {
        Mat4Col r{};
        for (int col = 0; col < 4; ++col) {
            for (int row = 0; row < 4; ++row) {
                r.c[col][row] = a.c[0][row] * b.c[col][0] +
                                a.c[1][row] * b.c[col][1] +
                                a.c[2][row] * b.c[col][2] +
                                a.c[3][row] * b.c[col][3];
            }
        }
        return r;
    }

    static Mat4Col lerp(const Mat4Col& a, const Mat4Col& b, float t) {
        Mat4Col r{};
        for (int col = 0; col < 4; ++col) {
            for (int row = 0; row < 4; ++row) {
                r.c[col][row] = a.c[col][row] + (b.c[col][row] - a.c[col][row]) * t;
            }
        }
        return r;
    }

    bool equals(const Mat4Col& o) const {
        for (int col = 0; col < 4; ++col) {
            for (int row = 0; row < 4; ++row) {
                if (c[col][row] != o.c[col][row]) return false;
            }
        }
        return true;
    }
};

struct NativeMapSnapshot {
    bool supportedBuild = false;
    bool mapMgrOpen = false;
    bool active = false;
    bool inInterior = false;
    bool openingAnim = false;

    float vpW = 1920.0f;
    float vpH = 1080.0f;
    float zPlane = 0.0f;
    float camCenterX = 0.0f;
    float camCenterY = 0.0f;
    float camZoom = 1.0f;
    float camHeadingDeg = 0.0f;
    float targetX = 0.0f;  // map manager +0x430: the point the map pans toward, under the controller's selector
    float targetY = 0.0f;

    Mat4Col fullComposite{};

    bool projectWorldToNorm(double wx, double wy, double wz, float& outNx, float& outNy) const {
        if (!active || vpW <= 1.0f || vpH <= 1.0f) return false;
        const float x = static_cast<float>(wx);
        const float y = static_cast<float>(wy);
        const float z = static_cast<float>(wz);

        const float cx = fullComposite.c[0][0] * x + fullComposite.c[1][0] * y +
                         fullComposite.c[2][0] * z + fullComposite.c[3][0];
        const float cy = fullComposite.c[0][1] * x + fullComposite.c[1][1] * y +
                         fullComposite.c[2][1] * z + fullComposite.c[3][1];
        const float cw = fullComposite.c[0][3] * x + fullComposite.c[1][3] * y +
                         fullComposite.c[2][3] * z + fullComposite.c[3][3];

        if (!std::isfinite(cw) || cw <= 1e-4f) return false;
        const float invW = 1.0f / cw;
        outNx = (cx * invW) / vpW;
        outNy = (cy * invW) / vpH;
        return std::isfinite(outNx) && std::isfinite(outNy);
    }

    void normToDip(float nx, float ny, float viewW, float viewH, float& sx, float& sy) const {
        sx = nx * viewW;
        sy = ny * viewH;
    }

    bool resolveProjectionExtent(float clientW, float clientH);

    bool projectWorldToDip(double wx, double wy, float viewW, float viewH, float& sx, float& sy) const {
        float nx = 0.0f, ny = 0.0f;
        if (!projectWorldToNorm(wx, wy, static_cast<double>(zPlane), nx, ny)) return false;
        normToDip(nx, ny, viewW, viewH, sx, sy);
        return true;
    }

    // Inverse of projectWorldToNorm on the z = zPlane plane: given normalized
    // viewport coords, recover the world (x, y) that projects there. With z
    // fixed, cx/cy/cw are affine in (x, y), so nx = cx/(cw*vpW) and
    // ny = cy/(cw*vpH) give two linear equations in (x, y).
    bool unprojectNormToWorld(float nx, float ny, double& wx, double& wy) const {
        if (!active || vpW <= 1.0f || vpH <= 1.0f) return false;
        const double z = static_cast<double>(zPlane);
        const double u = static_cast<double>(nx) * vpW;
        const double v = static_cast<double>(ny) * vpH;
        // Row coefficients with the z contribution folded into the constant.
        const double a00 = fullComposite.c[0][0], a10 = fullComposite.c[1][0];
        const double a01 = fullComposite.c[0][1], a11 = fullComposite.c[1][1];
        const double a03 = fullComposite.c[0][3], a13 = fullComposite.c[1][3];
        const double b0 = fullComposite.c[2][0] * z + fullComposite.c[3][0];
        const double b1 = fullComposite.c[2][1] * z + fullComposite.c[3][1];
        const double b3 = fullComposite.c[2][3] * z + fullComposite.c[3][3];
        // (a00 - u*a03) x + (a10 - u*a13) y = u*b3 - b0
        // (a01 - v*a03) x + (a11 - v*a13) y = v*b3 - b1
        const double m00 = a00 - u * a03, m01 = a10 - u * a13, r0 = u * b3 - b0;
        const double m10 = a01 - v * a03, m11 = a11 - v * a13, r1 = v * b3 - b1;
        const double det = m00 * m11 - m01 * m10;
        if (!std::isfinite(det) || std::fabs(det) < 1e-12) return false;
        wx = (r0 * m11 - m01 * r1) / det;
        wy = (m00 * r1 - r0 * m10) / det;
        return std::isfinite(wx) && std::isfinite(wy);
    }

    // World-space axis-aligned rect covering the viewport expanded by
    // marginDip on every side: unproject the four corners and bound them.
    // The projection maps straight lines to straight lines, so the corner
    // AABB contains the whole visible quad even when the map is rotated.
    bool visibleWorldRect(float viewW, float viewH, float marginDip,
                          double& minWx, double& minWy, double& maxWx, double& maxWy) const {
        if (viewW <= 1.0f || viewH <= 1.0f) return false;
        const float nx0 = -marginDip / viewW, nx1 = 1.0f + marginDip / viewW;
        const float ny0 = -marginDip / viewH, ny1 = 1.0f + marginDip / viewH;
        const float corners[4][2] = {{nx0, ny0}, {nx1, ny0}, {nx0, ny1}, {nx1, ny1}};
        bool first = true;
        for (const auto& c : corners) {
            double wx = 0.0, wy = 0.0;
            if (!unprojectNormToWorld(c[0], c[1], wx, wy)) return false;
            if (first) {
                minWx = maxWx = wx;
                minWy = maxWy = wy;
                first = false;
            } else {
                minWx = std::min(minWx, wx);
                maxWx = std::max(maxWx, wx);
                minWy = std::min(minWy, wy);
                maxWy = std::max(maxWy, wy);
            }
        }
        return true;
    }
};

class MapProjectionExtent {
public:
    // Retain the detected projection while the map pans or zooms.
    void apply(NativeMapSnapshot& snap, int clientW, int clientH);

private:
    int m_clientW = 0, m_clientH = 0;
    float m_viewportW = 0.0f, m_viewportH = 0.0f;
    float m_projectionW = 0.0f, m_projectionH = 0.0f;
};

// Timestamped keyframe ring buffer that aligns overlay matrix presentation with the game's D3D12/DXGI render latency
class CameraSyncBuffer {
public:
    void clear() {
        m_samples.clear();
        m_lastSeenSameSec = 0.0;
        m_estGameFrameSec = 0.020;
    }

    void push(double timeSec, const NativeMapSnapshot& snap);

    // Sample interpolated (or smoothly extrapolated if delayMs < 0) snapshot at (nowSec - delayMs/1000.0)
    bool sample(double nowSec, int delayMs, NativeMapSnapshot& out) const;
    bool holdLast(double nowSec, int delayMs, NativeMapSnapshot& out) const;

    size_t size() const { return m_samples.size(); }

private:
    struct Entry {
        double timeSec = 0.0;
        NativeMapSnapshot snap;
    };
    static constexpr size_t kMaxSamples = 96;
    std::deque<Entry> m_samples;
    double m_lastSeenSameSec = 0.0;
    double m_estGameFrameSec = 0.020;
};

class NativeMapCamReader {
public:
    void init(void* gameBase, uint32_t gameVersion);
    bool poll(NativeMapSnapshot& out);

    // Poll with tear-free read + latency-compensated interpolation
    bool pollSynced(double nowSec, int syncDelayMs, NativeMapSnapshot& out);

    // Research: copies the first `bytes` bytes of the map camera and map manager objects seen by the
    // last poll (read-only, fault-safe). False when the map is not open.
    bool readObjects(void* camOut, void* mgrOut, size_t bytes) const;

    static Mat4Col computeFullComposite(const Mat4Col& m00, const Mat4Col& m40,
                                        const Mat4Col& m80, const Mat4Col& m200);

private:
    uintptr_t m_base = 0;
    size_t m_imageSize = 0;
    bool m_verified = false;
    bool m_loggedFirstOpen = false;
    uint64_t m_lastCam = 0;
    uint64_t m_lastMgr = 0;
    CameraSyncBuffer m_syncBuf;
};

}  // namespace lmap
