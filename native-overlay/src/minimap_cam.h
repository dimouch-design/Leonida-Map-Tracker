#pragma once
// Camera of the game's minimap (the "radar"), read-only. The way to find and read it comes from
// Logard0's fork Leonida-Map-Tracker-3D (MIT): https://github.com/Logard0/Leonida-Map-Tracker-3D
#include <cmath>
#include <cstdint>
#include <algorithm>
#include <deque>
#include "native_map_cam.h"

namespace lmap {

struct MinimapSnapshot {
    bool active = false;
    float vpW = 0.0f, vpH = 0.0f;  // the radar's render target, 994 x 624 on build 1794606036
    bool hasCrop = false;           // the part of the target shown in the HUD frame, when the game crops it
    float cropX = 0.0f, cropY = 0.0f, cropW = 0.0f, cropH = 0.0f;
    float zPlane = 0.0f;  // camera centre Z, already scaled
    float zScale = -1.0f; // what the game multiplies a blip's Z by before projecting it
    Mat4Col fullComposite{};
    // How far the player moved since the minimap the game shows: icons are drawn shifted by it, so the
    // map's turn and its move can each have their own delay (MinimapDelayBuffer)
    double shiftWx = 0.0, shiftWy = 0.0;
    // The player when this camera was read: the game draws its arrow there, at a fixed place of the frame
    bool hasPlayer = false;
    double playerWx = 0.0, playerWy = 0.0;
    float hudX = 0.0f, hudY = 0.0f;  // how far the game's HUD moved the minimap, in screen heights (MinimapHudSway)

    // The Z the game itself would use for a blip at height wz
    double projZ(double wz) const {
        if (std::isfinite(zScale) && zScale >= 0.0f && zScale <= 4.0f) return wz * static_cast<double>(zScale);
        return static_cast<double>(zPlane);
    }

    // World point -> 0..1 across the minimap frame (outside it below 0 or above 1)
    bool projectWorldToNorm(double wx, double wy, double wz, float& nx, float& ny) const {
        if (!active || vpW <= 1.0f || vpH <= 1.0f) return false;
        const float x = static_cast<float>(wx), y = static_cast<float>(wy), z = static_cast<float>(wz);
        const auto& c = fullComposite.c;
        const float cx = c[0][0] * x + c[1][0] * y + c[2][0] * z + c[3][0];
        const float cy = c[0][1] * x + c[1][1] * y + c[2][1] * z + c[3][1];
        const float cw = c[0][3] * x + c[1][3] * y + c[2][3] * z + c[3][3];
        if (!std::isfinite(cw) || cw <= 1e-4f) return false;
        const float left = hasCrop ? cropX : 0.0f, top = hasCrop ? cropY : 0.0f;
        const float w = hasCrop && cropW > 1.0f ? cropW : vpW, h = hasCrop && cropH > 1.0f ? cropH : vpH;
        nx = (cx / cw - left) / w;
        ny = (cy / cw - top) / h;
        return std::isfinite(nx) && std::isfinite(ny);
    }

    // World point -> 0..1 of the HUD frame, around the player's arrow (anchorX, anchorY of the frame), with
    // spanX x spanY of the radar's target filling the frame. Without the player: the part of the target
    // from x0, y0 (a fixed crop changes with the game's and VODKA's versions; the arrow does not move)
    bool projectToFrame(double wx, double wy, double wz, float anchorX, float anchorY, float spanX, float spanY,
                        float x0, float y0, float& fx, float& fy) const {
        float nx = 0.0f, ny = 0.0f;
        if (!projectWorldToNorm(wx, wy, wz, nx, ny)) return false;
        float px = 0.0f, py = 0.0f;
        if (hasPlayer && projectWorldToNorm(playerWx, playerWy, wz, px, py)) {
            fx = anchorX + (nx - px) / spanX;
            fy = anchorY + (ny - py) / spanY;
        } else {
            fx = (nx - x0) / spanX;
            fy = (ny - y0) / spanY;
        }
        return std::isfinite(fx) && std::isfinite(fy);
    }

    bool sameView(const MinimapSnapshot& o) const {
        return active == o.active && vpW == o.vpW && vpH == o.vpH && hasCrop == o.hasCrop && cropX == o.cropX &&
               cropY == o.cropY && cropW == o.cropW && cropH == o.cropH && zPlane == o.zPlane &&
               zScale == o.zScale && fullComposite.equals(o.fullComposite) && shiftWx == o.shiftWx &&
               shiftWy == o.shiftWy && hasPlayer == o.hasPlayer && playerWx == o.playerWx && playerWy == o.playerWy &&
               hudX == o.hudX && hudY == o.hudY;
    }
};

// The game shows a minimap camera a little after it can be read: the icons would slide ahead of the
// map while it moves, then settle. The camera of delayMs ago, between two reads, and apart from it
// the player's move over another delay. A negative delay carries the last change on: the game turns
// its minimap with a camera newer than the one read.
class MinimapDelayBuffer {
public:
    void clear() { m_samples.clear(); }
    size_t size() const { return m_samples.size(); }
    void push(double timeSec, const MinimapSnapshot& snap, double playerWx, double playerWy) {
        m_samples.push_back({timeSec, snap, playerWx, playerWy});
        while (!m_samples.empty() && m_samples.front().timeSec < timeSec - kKeepSec) m_samples.pop_front();
    }

    bool sample(double nowSec, int delayMs, MinimapSnapshot& out) const {
        if (m_samples.empty()) return false;
        const double t = nowSec - delayMs * 0.001;
        out = m_samples.back().snap;
        if (delayMs < 0) {
            size_t a = 0, b = 0;
            double f = 0.0;
            if (lastChange(nowSec, t, [](const Entry& x, const Entry& y) { return x.snap.fullComposite.equals(y.snap.fullComposite); }, a, b, f)) {
                blend(m_samples[a].snap, m_samples[b].snap, static_cast<float>(f), out);
            }
            return true;
        }
        if (delayMs == 0 || t >= m_samples.back().timeSec) return true;
        if (t <= m_samples.front().timeSec) { out = m_samples.front().snap; return true; }
        for (size_t i = m_samples.size() - 1; i > 0; --i) {
            const Entry& a = m_samples[i - 1];
            const Entry& b = m_samples[i];
            if (t < a.timeSec) continue;
            const double span = b.timeSec - a.timeSec;
            out = b.snap;
            blend(a.snap, b.snap, span > 1e-6 ? static_cast<float>((t - a.timeSec) / span) : 1.0f, out);
            return true;
        }
        return true;
    }

    // Where the player was delayMs before now (ahead of the last read for a negative delay)
    bool playerAt(double nowSec, int delayMs, double& wx, double& wy) const {
        if (m_samples.empty()) return false;
        const double t = nowSec - delayMs * 0.001;
        const Entry& last = m_samples.back();
        wx = last.wx;
        wy = last.wy;
        if (delayMs < 0) {
            size_t a = 0, b = 0;
            double f = 0.0;
            if (lastChange(nowSec, t, [](const Entry& x, const Entry& y) { return x.wx == y.wx && x.wy == y.wy; }, a, b, f)) {
                wx = m_samples[a].wx + (m_samples[b].wx - m_samples[a].wx) * f;
                wy = m_samples[a].wy + (m_samples[b].wy - m_samples[a].wy) * f;
            }
            return true;
        }
        if (t >= last.timeSec) return true;
        wx = m_samples.front().wx;
        wy = m_samples.front().wy;
        for (size_t i = m_samples.size() - 1; i > 0; --i) {
            const Entry& a = m_samples[i - 1];
            const Entry& b = m_samples[i];
            if (t < a.timeSec) continue;
            const double span = b.timeSec - a.timeSec;
            const double f = span > 1e-6 ? (t - a.timeSec) / span : 1.0;
            wx = a.wx + (b.wx - a.wx) * f;
            wy = a.wy + (b.wy - a.wy) * f;
            return true;
        }
        return true;
    }

    // How far the player moved from fromDelayMs to delayMs before now (the camera's turn is drawn
    // fromDelayMs late, the player's move delayMs late)
    bool playerShift(double nowSec, int delayMs, double& dx, double& dy, int fromDelayMs = 0) const {
        dx = dy = 0.0;
        double fx = 0.0, fy = 0.0, tx = 0.0, ty = 0.0;
        if (!playerAt(nowSec, fromDelayMs, fx, fy) || !playerAt(nowSec, std::max(0, delayMs), tx, ty)) return false;
        dx = fx - tx;
        dy = fy - ty;
        return true;
    }

private:
    static constexpr double kKeepSec = 0.5;
    static constexpr double kFreshSec = 0.25;   // the last change older than that: the camera is at rest
    static constexpr double kAheadMaxSec = 0.15;
    struct Entry {
        double timeSec = 0.0;
        MinimapSnapshot snap;
        double wx = 0.0, wy = 0.0;  // the player, read with the camera
    };

    static void blend(const MinimapSnapshot& a, const MinimapSnapshot& b, float f, MinimapSnapshot& out) {
        if (!a.active || !b.active || a.vpW != b.vpW || a.vpH != b.vpH) return;
        for (int col = 0; col < 4; ++col)
            for (int row = 0; row < 4; ++row)
                out.fullComposite.c[col][row] = a.fullComposite.c[col][row] + (b.fullComposite.c[col][row] - a.fullComposite.c[col][row]) * f;
        out.zPlane = a.zPlane + (b.zPlane - a.zPlane) * f;
    }

    // The two last different reads (by when each was first seen), and how far past the second t is,
    // as a fraction of the step between them. False when the last change is too old to carry on.
    template <class Same>
    bool lastChange(double nowSec, double t, Same same, size_t& a, size_t& b, double& f) const {
        size_t i = m_samples.size() - 1;
        while (i > 0 && same(m_samples[i - 1], m_samples.back())) --i;
        if (i == 0) return false;
        b = i;
        size_t j = i - 1;
        while (j > 0 && same(m_samples[j - 1], m_samples[i - 1])) --j;
        a = j;
        const double step = m_samples[b].timeSec - m_samples[a].timeSec;
        if (nowSec - m_samples[b].timeSec > kFreshSec || step < 0.003 || step > kFreshSec) return false;
        f = 1.0 + std::min(t - m_samples[b].timeSec, kAheadMaxSec) / step;
        return true;
    }

    std::deque<Entry> m_samples;
};

// While the player turns the camera, the game's HUD moves its minimap aside, and back once they stop. It
// follows the "look left/right" control (mouse or stick), in proportion, gliding there in about 0.1 s: at full
// turn 27 px across and 10 px down on a 1440 px high screen (measured in game on VODKA 0.8). The mod's icons follow the same
// move. Amounts in screen heights for a full turn; zero turns it off.
class MinimapHudSway {
public:
    void reset() { m_has = false; m_look = 0.0f; }

    void update(double nowSec, float lookLR, float ampX, float ampY, float& outX, float& outY) {
        if (ampX == 0.0f && ampY == 0.0f) {
            reset();
            outX = outY = 0.0f;
            return;
        }
        const float look = std::isfinite(lookLR) ? std::clamp(lookLR, -1.0f, 1.0f) : 0.0f;
        if (!m_has) {
            m_has = true;
            m_look = look;
        } else {
            const double dt = std::clamp(nowSec - m_lastSec, 0.0, 0.1);
            m_look += (look - m_look) * static_cast<float>(dt / (kSmoothSec + dt));
            // Arrived: left to itself the glide never ends, and every step of it, far too small to be seen,
            // had the whole overlay drawn again for some ten seconds after each move of the camera
            if (std::fabs(look - m_look) < kArrived) m_look = look;
        }
        m_lastSec = nowSec;
        outX = ampX * m_look;
        outY = ampY * m_look;
    }

private:
    static constexpr double kSmoothSec = 0.10;  // the HUD glides there (measured: 0.1 s fits best)
    static constexpr float kArrived = 0.001f;   // of a full turn: 0.03 px at most on a 1440 px high screen
    bool m_has = false;
    double m_lastSec = 0.0;
    float m_look = 0.0f;
};

class MinimapCamReader {
public:
    // gameBase from ViceHook; verified: the build was checked by the map camera's reader
    void init(uintptr_t gameBase, bool verified);
    // False (out inactive) when the minimap is not drawn: pause map open, no radar viewport, player off it
    bool poll(double playerWx, double playerWy, double playerWz, MinimapSnapshot& out);

    // Research (cursor_probe=3): the radar's viewport context last chosen, bytes [0, size), fault-safe
    bool dumpViewport(void* out, size_t size) const;

private:
    void scanMinimap();  // continues the search for m_minimap, a slice per poll
    uint64_t m_lastVpCtx = 0;
    uint64_t m_minimap = 0;     // the CMinimap widget (vtable base+0x619EBA0), 0 until found
    uintptr_t m_base = 0;
    uintptr_t m_scanAt = 0;     // where the search for m_minimap goes on, 0 = start
    uintptr_t m_scanMax = 0;
    uint64_t m_nextScanMs = 0;  // a full search found nothing: try again after this
    bool m_scanExhausted = false;
    bool m_foundLogged = false;
    bool m_verified = false;
    bool m_logged = false;
};

}  // namespace lmap
