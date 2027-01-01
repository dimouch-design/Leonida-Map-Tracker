// Direct2D and friends (../include/lmap_d2d.h): the device context records shapes as triangles in output
// pixels, with a one-pixel fringe that fades out to stand in for Direct2D's antialiasing (PengVIn's overlay
// rasterizer has none), pictures as textured quads and text as boxes laid out when drawn (frame.cpp).
#include <d2d1_1.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>

#include "frame.h"
#include "pengvin.h"

#define STB_IMAGE_IMPLEMENTATION
#define STB_IMAGE_STATIC
#define STBI_ONLY_PNG
#define STBI_ONLY_JPEG
#define STBI_NO_STDIO_WIDE
#include "stb_image.h"

using lmap_d2d::Batch;
using lmap_d2d::Frame;
using lmap_d2d::Image;
using lmap_d2d::Level;
using lmap_d2d::Op;

// ---------------------------------------------------------------- pictures

namespace {

// Half the size, by averaging 2x2 pixels with their alpha (an odd last row or column is counted twice).
// On the picture's rows only (`height` is then imageHeight).
std::shared_ptr<Level> halve(const Level& src) {
    auto dst = std::make_shared<Level>();
    dst->width = std::max(1u, src.width / 2);
    dst->height = std::max(1u, src.imageHeight / 2);
    dst->rgba.resize(static_cast<size_t>(dst->width) * dst->height * 4);
    for (uint32_t y = 0; y < dst->height; ++y) {
        for (uint32_t x = 0; x < dst->width; ++x) {
            uint32_t sum[4] = {0, 0, 0, 0};
            for (uint32_t dy = 0; dy < 2; ++dy) {
                for (uint32_t dx = 0; dx < 2; ++dx) {
                    const uint32_t sx = std::min(x * 2 + dx, src.width - 1), sy = std::min(y * 2 + dy, src.imageHeight - 1);
                    const uint8_t* p = &src.rgba[(static_cast<size_t>(sy) * src.width + sx) * 4];
                    sum[0] += p[0] * p[3];
                    sum[1] += p[1] * p[3];
                    sum[2] += p[2] * p[3];
                    sum[3] += p[3];
                }
            }
            uint8_t* q = &dst->rgba[(static_cast<size_t>(y) * dst->width + x) * 4];
            for (int c = 0; c < 3; ++c) q[c] = sum[3] ? static_cast<uint8_t>(sum[c] / sum[3]) : 0;
            q[3] = static_cast<uint8_t>((sum[3] + 2) / 4);
        }
    }
    dst->imageHeight = dst->height;
    return dst;
}

// To any size (used only to bring a picture down to 2048 pixels), sampling with its alpha between pixels
std::shared_ptr<Level> resample(const Level& src, uint32_t w, uint32_t h) {
    auto dst = std::make_shared<Level>();
    dst->width = w;
    dst->height = h;
    dst->rgba.resize(static_cast<size_t>(w) * h * 4);
    const float fx = static_cast<float>(src.width) / w, fy = static_cast<float>(src.height) / h;
    for (uint32_t y = 0; y < h; ++y) {
        const float sy = std::clamp((y + 0.5f) * fy - 0.5f, 0.0f, static_cast<float>(src.height - 1));
        const uint32_t y0 = static_cast<uint32_t>(sy), y1 = std::min(y0 + 1, src.height - 1);
        const float ty = sy - y0;
        for (uint32_t x = 0; x < w; ++x) {
            const float sx = std::clamp((x + 0.5f) * fx - 0.5f, 0.0f, static_cast<float>(src.width - 1));
            const uint32_t x0 = static_cast<uint32_t>(sx), x1 = std::min(x0 + 1, src.width - 1);
            const float tx = sx - x0;
            const uint8_t* p[4] = {&src.rgba[(static_cast<size_t>(y0) * src.width + x0) * 4],
                                   &src.rgba[(static_cast<size_t>(y0) * src.width + x1) * 4],
                                   &src.rgba[(static_cast<size_t>(y1) * src.width + x0) * 4],
                                   &src.rgba[(static_cast<size_t>(y1) * src.width + x1) * 4]};
            const float wgt[4] = {(1 - tx) * (1 - ty), tx * (1 - ty), (1 - tx) * ty, tx * ty};
            float sum[4] = {0, 0, 0, 0};
            for (int i = 0; i < 4; ++i) {
                const float a = p[i][3] * wgt[i];
                sum[0] += p[i][0] * a;
                sum[1] += p[i][1] * a;
                sum[2] += p[i][2] * a;
                sum[3] += a;
            }
            uint8_t* q = &dst->rgba[(static_cast<size_t>(y) * w + x) * 4];
            for (int c = 0; c < 3; ++c) q[c] = sum[3] > 0 ? static_cast<uint8_t>(std::lround(sum[c] / sum[3])) : 0;
            q[3] = static_cast<uint8_t>(std::lround(sum[3]));
        }
    }
    dst->imageHeight = dst->height;
    return dst;
}

// The transparent row (the colour of the last one) and the two white rows under the picture
void pad(Level& level) {
    const size_t row = static_cast<size_t>(level.width) * 4;
    level.rgba.resize(row * (level.imageHeight + Level::kExtraRows));
    uint8_t* sep = &level.rgba[row * level.imageHeight];
    std::memcpy(sep, sep - row, row);
    for (size_t i = 3; i < row; i += 4) sep[i] = 0;
    std::memset(sep + row, 255, row * 2);
    level.height = level.imageHeight + Level::kExtraRows;
}

// Transparent pixels take the colour of their visible neighbours, twice over: enough for bilinear sampling
void bleed(Level& level) {
    const uint32_t w = level.width, h = level.height;
    std::vector<uint8_t> known(static_cast<size_t>(w) * h);
    for (size_t i = 0; i < known.size(); ++i) known[i] = level.rgba[i * 4 + 3] != 0;
    for (int pass = 0; pass < 2; ++pass) {
        std::vector<uint8_t> next = known;
        for (uint32_t y = 0; y < h; ++y) {
            for (uint32_t x = 0; x < w; ++x) {
                const size_t i = static_cast<size_t>(y) * w + x;
                if (known[i]) continue;
                uint32_t sum[3] = {0, 0, 0}, n = 0;
                for (int dy = -1; dy <= 1; ++dy) {
                    for (int dx = -1; dx <= 1; ++dx) {
                        const int nx = static_cast<int>(x) + dx, ny = static_cast<int>(y) + dy;
                        if (nx < 0 || ny < 0 || nx >= static_cast<int>(w) || ny >= static_cast<int>(h)) continue;
                        const size_t j = static_cast<size_t>(ny) * w + static_cast<size_t>(nx);
                        if (!known[j]) continue;
                        for (int c = 0; c < 3; ++c) sum[c] += level.rgba[j * 4 + c];
                        ++n;
                    }
                }
                if (n == 0) continue;
                for (int c = 0; c < 3; ++c) level.rgba[i * 4 + c] = static_cast<uint8_t>(sum[c] / n);
                next[i] = 1;
            }
        }
        known.swap(next);
    }
}

}  // namespace

namespace lmap_d2d {

int Image::levelCount() const {
    uint32_t side = std::min(std::max(width, height), kMaxSide - Level::kExtraRows);
    int count = 1;
    while (side > 16 && count < 8) {
        side /= 2;
        ++count;
    }
    return count;
}

std::shared_ptr<const Level> Image::level(int index) const {
    index = std::clamp(index, 0, levelCount() - 1);
    std::lock_guard<std::mutex> lk(m_mtx);
    if (m_levels.empty()) {
        Level full;
        full.width = width;
        full.height = full.imageHeight = height;
        full.rgba = std::move(rgba);
        // Room for the extra rows within PengVIn's largest canvas
        const uint32_t most = kMaxSide - Level::kExtraRows;
        std::shared_ptr<Level> base;
        if (width <= kMaxSide && height <= most) {
            base = std::make_shared<Level>(std::move(full));
        } else {
            auto big = std::make_shared<Level>(std::move(full));
            while (big->width > kMaxSide * 2 || big->imageHeight > most * 2) big = halve(*big);
            const float s = std::min(static_cast<float>(kMaxSide) / big->width, static_cast<float>(most) / big->imageHeight);
            base = resample(*big, std::max(1u, static_cast<uint32_t>(big->width * s)), std::max(1u, static_cast<uint32_t>(big->imageHeight * s)));
        }
        bleed(*base);
        pad(*base);
        m_levels.push_back(base);
    }
    while (static_cast<int>(m_levels.size()) <= index) {
        auto next = halve(*m_levels.back());
        bleed(*next);
        pad(*next);
        m_levels.push_back(next);
    }
    return m_levels[static_cast<size_t>(index)];
}

// ---------------------------------------------------------------- the recorder

namespace {
struct Pt {
    float x, y;
};
constexpr size_t kMostVertices = 60000;  // PengVIn takes 65536 a mesh
}  // namespace

class Recorder {
public:
    void begin(int width, int height) {
        // A frame nobody holds any more comes back with its vectors' buffers: redrawing the whole menu at
        // every refresh, growing them from zero again cost about a thousand allocations per frame
        m_frame = lmap_pv::takeSpareFrame();
        if (!m_frame) m_frame = std::make_shared<Frame>();
        m_frame->width = width;
        m_frame->height = height;
        resetContent();
    }

    std::shared_ptr<Frame> finish() {
        while (m_clipDepth > 0) popClip();
        return std::move(m_frame);
    }

    bool recording() const { return m_frame != nullptr; }

    void clear(const D2D1_COLOR_F& c) {
        if (!m_frame) return;
        const int w = m_frame->width, h = m_frame->height;
        // Only discard the whole frame on an unclipped clear; clipped clears (such as
        // PauseMapMask::clearPanels) must not wipe previously drawn overlay icons.
        if (m_clipDepth == 0) {
            resetContent();
        }
        if (c.a > 0.0f) {
            const Pt quad[4] = {{0, 0}, {static_cast<float>(w), 0}, {static_cast<float>(w), static_cast<float>(h)}, {0, static_cast<float>(h)}};
            solid(quad, 4, c, false);
        }
    }

    // DIPs to output pixels
    Pt toPx(float x, float y) const {
        const float s = dpi / 96.0f;
        return {(x * transform._11 + y * transform._21 + transform._31) * s, (x * transform._12 + y * transform._22 + transform._32) * s};
    }
    float scalePx() const {
        return dpi / 96.0f * std::sqrt(std::fabs(transform._11 * transform._22 - transform._12 * transform._21));
    }
    std::array<Pt, 4> corners(const D2D1_RECT_F& r) const {
        return {toPx(r.left, r.top), toPx(r.right, r.top), toPx(r.right, r.bottom), toPx(r.left, r.bottom)};
    }
    // In output pixels, left above right
    lmap_d2d::Rect pxRect(const D2D1_RECT_F& r) const {
        const Pt a = toPx(r.left, r.top), b = toPx(r.right, r.bottom);
        return {std::min(a.x, b.x), std::min(a.y, b.y), std::max(a.x, b.x), std::max(a.y, b.y)};
    }

    // Emptied for the points of the next shape: one shape at a time, without allocating each time
    std::vector<Pt>& points() {
        m_points.clear();
        return m_points;
    }

    void fillPolygon(std::vector<Pt>& pts, const D2D1_COLOR_F& c) {
        dedupe(pts, true);
        if (pts.size() >= 3) solid(pts.data(), pts.size(), c, true);
    }

    void strokePolygon(std::vector<Pt>& pts, bool closed, float widthPx, const D2D1_COLOR_F& c) {
        dedupe(pts, closed);
        if (pts.size() < 2 || widthPx <= 0.0f || c.a <= 0.0f) return;
        const size_t n = pts.size();
        const std::vector<Pt>& normals = vertexNormals(pts.data(), n, closed);
        const float half = widthPx * 0.5f;
        const float core = std::max(half - 0.5f, 0.0f), fringe = half + 0.5f;
        const float alpha = c.a * std::min(widthPx, 1.0f);
        const float offsets[4] = {fringe, core, -core, -fringe};
        const float alphas[4] = {0.0f, alpha, alpha, 0.0f};
        Batch& b = batch(nullptr, n * 4);
        const uint32_t base = static_cast<uint32_t>(b.vertices.size());
        for (size_t i = 0; i < n; ++i) {
            for (int r = 0; r < 4; ++r) {
                b.vertices.push_back(plain(b, pts[i].x + normals[i].x * offsets[r], pts[i].y + normals[i].y * offsets[r], c, alphas[r]));
            }
        }
        const size_t segments = closed ? n : n - 1;
        for (size_t i = 0; i < segments; ++i) {
            const uint32_t a = base + static_cast<uint32_t>(i * 4), d = base + static_cast<uint32_t>(((i + 1) % n) * 4);
            for (uint32_t r = 0; r < 3; ++r) quad(b, a + r, a + r + 1, d + r + 1, d + r);
        }
    }

    void picture(const std::shared_ptr<const Image>& image, const D2D1_RECT_F& dst, const D2D1_RECT_F& srcPx, float opacity) {
        if (!image || image->width == 0 || image->height == 0 || opacity <= 0.0f) return;
        const std::array<Pt, 4> corners = this->corners(dst);
        const float dstW = std::hypot(corners[1].x - corners[0].x, corners[1].y - corners[0].y);
        const float dstH = std::hypot(corners[3].x - corners[0].x, corners[3].y - corners[0].y);
        if (dstW < 0.25f || dstH < 0.25f) return;
        // The size of the picture whose pixels come closest to the screen's, never smaller
        const float base = static_cast<float>(std::min(std::max(image->width, image->height), Image::kMaxSide)) /
                           static_cast<float>(std::max(image->width, image->height));
        const float shrink = std::max((srcPx.right - srcPx.left) * base / dstW, (srcPx.bottom - srcPx.top) * base / dstH);
        const int index = shrink > 1.0f ? static_cast<int>(std::floor(std::log2(shrink))) : 0;
        auto level = image->level(index);
        const float u0 = srcPx.left / image->width, u1 = srcPx.right / image->width;
        const float v0 = level->imageV(srcPx.top / image->height), v1 = level->imageV(srcPx.bottom / image->height);
        const D2D1_COLOR_F white{1, 1, 1, opacity};
        Batch& b = batch(std::move(level), 4);
        const uint32_t i = static_cast<uint32_t>(b.vertices.size());
        const float uv[4][2] = {{u0, v0}, {u1, v0}, {u1, v1}, {u0, v1}};
        for (int k = 0; k < 4; ++k) {
            pengvin_mesh_vertex_t v = vertex(corners[k].x, corners[k].y, white, opacity);
            v.u = uv[k][0];
            v.v = uv[k][1];
            b.vertices.push_back(v);
        }
        quad(b, i, i + 1, i + 2, i + 3);
    }

    void text(lmap_d2d::TextBox box) {
        if (!m_frame || box.utf8.empty() || box.color[3] <= 0.0f) return;
        m_frame->texts.push_back(std::move(box));
        m_frame->ops.push_back({Op::Kind::Text, static_cast<uint32_t>(m_frame->texts.size() - 1)});
    }

    void pushClip(const D2D1_RECT_F& r) {
        if (!m_frame) return;
        m_frame->clips.push_back(pxRect(r));
        m_frame->ops.push_back({Op::Kind::PushClip, static_cast<uint32_t>(m_frame->clips.size() - 1)});
        ++m_clipDepth;
    }

    void popClip() {
        if (!m_frame || m_clipDepth == 0) return;
        m_frame->ops.push_back({Op::Kind::PopClip, 0});
        --m_clipDepth;
    }

    D2D1_MATRIX_3X2_F transform{1, 0, 0, 1, 0, 0};
    float dpi = 96.0f;

private:
    static pengvin_mesh_vertex_t vertex(float x, float y, const D2D1_COLOR_F& c, float a) {
        return {x, y, 0.0f, 0.0f, c.r, c.g, c.b, a};
    }

    static void quad(Batch& b, uint32_t a, uint32_t c, uint32_t d, uint32_t e) {
        b.indices.insert(b.indices.end(), {a, c, d, a, d, e});
    }

    // The batch the next triangles go to: the last one when it has room left and can take them. Plain shapes
    // (no level) go in any, on its white; a picture goes in one of its own, or a plain one, which then takes it.
    Batch& batch(std::shared_ptr<const Level> level, size_t vertices) {
        auto& ops = m_frame->ops;
        if (!ops.empty() && ops.back().kind == Op::Kind::Batch) {
            Batch& last = m_frame->batches[ops.back().index];
            if (last.vertices.size() + vertices <= kMostVertices) {
                if (!level || last.level == level) return last;
                if (!last.level) {
                    for (auto& v : last.vertices) {
                        v.u = level->whiteU();
                        v.v = level->whiteV();
                    }
                    last.level = std::move(level);
                    return last;
                }
            }
        }
        if (m_batchCount < m_frame->batches.size()) {  // a slot of a frame taken back: its buffers are kept
            Batch& b = m_frame->batches[m_batchCount];
            b.level = std::move(level);
        } else {
            m_frame->batches.push_back(Batch{std::move(level), {}, {}});
        }
        ops.push_back({Op::Kind::Batch, static_cast<uint32_t>(m_batchCount++)});
        return m_frame->batches[m_batchCount - 1];
    }

    // A plain vertex, on the white of the batch's picture if it has one
    static pengvin_mesh_vertex_t plain(const Batch& b, float x, float y, const D2D1_COLOR_F& c, float a) {
        pengvin_mesh_vertex_t v = vertex(x, y, c, a);
        if (b.level) {
            v.u = b.level->whiteU();
            v.v = b.level->whiteV();
        }
        return v;
    }

    static void dedupe(std::vector<Pt>& pts, bool closed) {
        const auto same = [](const Pt& a, const Pt& b) { return std::fabs(a.x - b.x) + std::fabs(a.y - b.y) <= 1e-3f; };
        pts.erase(std::unique(pts.begin(), pts.end(), same), pts.end());
        if (closed && pts.size() > 1 && same(pts.front(), pts.back())) pts.pop_back();
    }

    // Outward for a closed shape (left of the path for an open one), as long as the corner needs it
    const std::vector<Pt>& vertexNormals(const Pt* pts, size_t n, bool closed) {
        float area = 0.0f;
        for (size_t i = 0; i < n; ++i) {
            const Pt& a = pts[i];
            const Pt& b = pts[(i + 1) % n];
            area += a.x * b.y - b.x * a.y;
        }
        const float side = closed && area < 0.0f ? -1.0f : 1.0f;
        auto edgeNormal = [&](size_t i) -> Pt {
            const Pt& a = pts[i];
            const Pt& b = pts[(i + 1) % n];
            const float dx = b.x - a.x, dy = b.y - a.y;
            const float len = std::max(std::hypot(dx, dy), 1e-6f);
            return {dy / len * side, -dx / len * side};
        };
        std::vector<Pt>& normals = m_normals;
        normals.resize(n);
        for (size_t i = 0; i < n; ++i) {
            Pt e1, e0;
            if (!closed && i == 0) {
                e0 = e1 = edgeNormal(0);
            } else if (!closed && i == n - 1) {
                e0 = e1 = edgeNormal(n - 2);
            } else {
                e0 = edgeNormal((i + n - 1) % n);
                e1 = edgeNormal(i);
            }
            Pt m{e0.x + e1.x, e0.y + e1.y};
            const float len = std::hypot(m.x, m.y);
            if (len < 1e-4f) {
                m = e1;
            } else {
                m.x /= len;
                m.y /= len;
            }
            const float cosHalf = std::max(m.x * e1.x + m.y * e1.y, 0.35f);  // sharp corners: a short miter
            normals[i] = {m.x / cosHalf, m.y / cosHalf};
        }
        return normals;
    }

    // A convex shape, with its fading fringe when `smooth`
    void solid(const Pt* pts, size_t n, const D2D1_COLOR_F& c, bool smooth) {
        if (!m_frame || c.a <= 0.0f) return;
        Batch& b = batch(nullptr, n * 2);
        const uint32_t base = static_cast<uint32_t>(b.vertices.size());
        if (!smooth) {
            for (size_t i = 0; i < n; ++i) b.vertices.push_back(plain(b, pts[i].x, pts[i].y, c, c.a));
            for (uint32_t i = 1; i + 1 < n; ++i) b.indices.insert(b.indices.end(), {base, base + i, base + i + 1});
            return;
        }
        const std::vector<Pt>& normals = vertexNormals(pts, n, true);
        for (size_t i = 0; i < n; ++i) {
            b.vertices.push_back(plain(b, pts[i].x - normals[i].x * 0.5f, pts[i].y - normals[i].y * 0.5f, c, c.a));
            b.vertices.push_back(plain(b, pts[i].x + normals[i].x * 0.5f, pts[i].y + normals[i].y * 0.5f, c, 0.0f));
        }
        for (uint32_t i = 1; i + 1 < n; ++i) b.indices.insert(b.indices.end(), {base, base + i * 2, base + (i + 1) * 2});
        for (uint32_t i = 0; i < n; ++i) {
            const uint32_t a = base + i * 2, d = base + static_cast<uint32_t>(((i + 1) % n) * 2);
            quad(b, a, a + 1, d + 1, d);
        }
    }

    // Back to an empty frame, keeping each vector's buffer (batches and texts are reused by their slot)
    void resetContent() {
        m_frame->clips.clear();
        m_frame->ops.clear();
        m_frame->texts.clear();
        for (Batch& b : m_frame->batches) {
            b.level.reset();
            b.vertices.clear();
            b.indices.clear();
        }
        m_clipDepth = 0;
        m_batchCount = 0;
    }

    std::shared_ptr<Frame> m_frame;
    size_t m_batchCount = 0;
    int m_clipDepth = 0;
    std::vector<Pt> m_points, m_normals;
};

}  // namespace lmap_d2d

using lmap_d2d::Pt;
using lmap_d2d::Recorder;

// ---------------------------------------------------------------- shapes in DIPs

namespace {

D2D1_COLOR_F colorOf(ID2D1Brush* brush) {
    auto* solid = dynamic_cast<ID2D1SolidColorBrush*>(brush);
    if (!solid) return {0, 0, 0, 0};
    return solid->color;
}

// Enough corners that no edge is longer than about 3 pixels
int segmentsFor(float radiusPx, float turn) {
    return std::clamp(static_cast<int>(std::ceil(radiusPx * turn / 3.0f)), 2, 64);
}

std::vector<Pt>& ellipsePoints(Recorder& rec, const D2D1_ELLIPSE& e) {
    const float scale = rec.scalePx();
    const int n = std::max(12, segmentsFor(std::max(e.radiusX, e.radiusY) * scale, 6.2831853f));
    std::vector<Pt>& pts = rec.points();
    for (int i = 0; i < n; ++i) {
        const float t = 6.2831853f * static_cast<float>(i) / static_cast<float>(n);
        pts.push_back(rec.toPx(e.point.x + std::cos(t) * e.radiusX, e.point.y + std::sin(t) * e.radiusY));
    }
    return pts;
}

std::vector<Pt>& rectPoints(Recorder& rec, const D2D1_RECT_F& r) {
    const std::array<Pt, 4> c = rec.corners(r);
    std::vector<Pt>& pts = rec.points();
    pts.assign(c.begin(), c.end());
    return pts;
}

std::vector<Pt>& roundedRectPoints(Recorder& rec, const D2D1_ROUNDED_RECT& rr) {
    const D2D1_RECT_F& r = rr.rect;
    const float w = std::fabs(r.right - r.left), h = std::fabs(r.bottom - r.top);
    const float rx = std::clamp(rr.radiusX, 0.0f, w * 0.5f), ry = std::clamp(rr.radiusY, 0.0f, h * 0.5f);
    if (rx <= 0.01f || ry <= 0.01f) return rectPoints(rec, r);
    std::vector<Pt>& pts = rec.points();
    const int n = segmentsFor(std::max(rx, ry) * rec.scalePx(), 1.5707963f);
    const float cx[4] = {r.right - rx, r.right - rx, r.left + rx, r.left + rx};
    const float cy[4] = {r.top + ry, r.bottom - ry, r.bottom - ry, r.top + ry};
    const float start[4] = {-1.5707963f, 0.0f, 1.5707963f, 3.1415927f};
    for (int c = 0; c < 4; ++c) {
        for (int i = 0; i <= n; ++i) {
            const float t = start[c] + 1.5707963f * static_cast<float>(i) / static_cast<float>(n);
            pts.push_back(rec.toPx(cx[c] + std::cos(t) * rx, cy[c] + std::sin(t) * ry));
        }
    }
    return pts;
}

}  // namespace

// ---------------------------------------------------------------- COM objects

HRESULT IUnknown::QueryInterface(REFIID iid, void** out) {
    if (!out) return E_INVALIDARG;
    *out = iid.cast ? iid.cast(this) : nullptr;
    if (!*out) return E_NOINTERFACE;
    AddRef();
    return S_OK;
}

namespace {
// A new object handed out as the interface asked for: the caller holds the only reference
HRESULT handOut(IUnknown* fresh, REFIID iid, void** out) {
    const HRESULT hr = fresh->QueryInterface(iid, out);
    fresh->Release();
    return hr;
}
}  // namespace

const CLSID CLSID_WICImagingFactory{nullptr};
const GUID GUID_WICPixelFormat32bppPBGRA{nullptr};
const GUID GUID_WICPixelFormat32bppRGBA{nullptr};

HRESULT CoCreateInstance(REFCLSID clsid, IUnknown*, DWORD, REFIID iid, void** out) {
    if (!out) return E_INVALIDARG;
    *out = nullptr;
    if (&clsid != &CLSID_WICImagingFactory) return E_NOINTERFACE;
    return handOut(new IWICImagingFactory, iid, out);
}

HRESULT DWriteCreateFactory(DWRITE_FACTORY_TYPE, REFIID iid, IUnknown** out) {
    if (!out) return E_INVALIDARG;
    return handOut(new IDWriteFactory, iid, reinterpret_cast<void**>(out));
}

HRESULT IDWriteFactory::CreateTextFormat(const wchar_t*, IDWriteFontCollection*, DWRITE_FONT_WEIGHT weight,
                                         DWRITE_FONT_STYLE, DWRITE_FONT_STRETCH, float size, const wchar_t*,
                                         IDWriteTextFormat** out) {
    if (!out) return E_INVALIDARG;
    auto* format = new IDWriteTextFormat;
    format->size = size;
    format->weight = weight;
    *out = format;
    return S_OK;
}

HRESULT IDWriteFactory::CreateEllipsisTrimmingSign(IDWriteTextFormat*, IDWriteInlineObject** out) {
    if (!out) return E_INVALIDARG;
    *out = new IDWriteInlineObject;
    return S_OK;
}

HRESULT IWICBitmapSource::GetSize(UINT* width, UINT* height) {
    if (!width || !height || !image) return E_INVALIDARG;
    *width = image->width;
    *height = image->height;
    return S_OK;
}

HRESULT IWICBitmapSource::CopyPixels(const WICRect* rect, UINT stride, UINT size, BYTE* pixels) {
    if (rect || !pixels || !image) return E_INVALIDARG;
    // Empty once the picture is drawn: its pixels went to level 0 (frame.h)
    const size_t bytes = static_cast<size_t>(image->width) * image->height * 4;
    if (stride != image->width * 4 || size < bytes || image->rgba.size() != bytes) return E_INVALIDARG;
    std::memcpy(pixels, image->rgba.data(), bytes);
    return S_OK;
}

HRESULT IWICBitmapDecoder::GetFrame(UINT index, IWICBitmapFrameDecode** out) {
    if (!out || index != 0 || !image) return E_INVALIDARG;
    auto* frame = new IWICBitmapFrameDecode;
    frame->image = image;
    *out = frame;
    return S_OK;
}

HRESULT IWICFormatConverter::Initialize(IWICBitmapSource* source, REFWICPixelFormatGUID, WICBitmapDitherType,
                                        IWICPalette*, double, WICBitmapPaletteType) {
    if (!source || !source->image) return E_INVALIDARG;
    image = source->image;
    return S_OK;
}

HRESULT IWICImagingFactory::CreateDecoderFromFilename(const char* path, const GUID*, DWORD, WICDecodeOptions,
                                                      IWICBitmapDecoder** out) {
    if (!out || !path) return E_INVALIDARG;
    *out = nullptr;
    int w = 0, h = 0, channels = 0;
    stbi_uc* pixels = stbi_load(path, &w, &h, &channels, 4);
    if (!pixels) return E_FAIL;
    auto image = std::make_shared<Image>();
    image->width = static_cast<uint32_t>(w);
    image->height = static_cast<uint32_t>(h);
    image->rgba.assign(pixels, pixels + static_cast<size_t>(w) * static_cast<size_t>(h) * 4);
    stbi_image_free(pixels);
    auto* decoder = new IWICBitmapDecoder;
    decoder->image = std::move(image);
    *out = decoder;
    return S_OK;
}

HRESULT IWICImagingFactory::CreateFormatConverter(IWICFormatConverter** out) {
    if (!out) return E_INVALIDARG;
    *out = new IWICFormatConverter;
    return S_OK;
}

HRESULT IDXGIAdapter::GetParent(REFIID iid, void** out) { return handOut(new IDXGIFactory2, iid, out); }

HRESULT IDXGIDevice::GetAdapter(IDXGIAdapter** out) {
    if (!out) return E_INVALIDARG;
    *out = new IDXGIAdapter;
    return S_OK;
}

HRESULT IDXGISwapChain1::ResizeBuffers(UINT, UINT w, UINT h, DXGI_FORMAT, UINT) {
    width = w;
    height = h;
    pending.reset();
    return S_OK;
}

HRESULT IDXGISwapChain1::GetBuffer(UINT, REFIID iid, void** out) {
    auto* surface = new IDXGISurface;
    surface->chain = this;
    return handOut(surface, iid, out);
}

HRESULT IDXGISwapChain1::Present(UINT, UINT) {
    if (pending) lmap_pv::present(std::move(pending));
    return S_OK;
}

HRESULT IDXGISwapChain2::SetMaximumFrameLatency(UINT) { return S_OK; }
HANDLE IDXGISwapChain2::GetFrameLatencyWaitableObject() { return lmap_pv::frameLatencyEvent(); }

HRESULT IDXGIFactory2::CreateSwapChainForComposition(IUnknown*, const DXGI_SWAP_CHAIN_DESC1* desc, void*, IDXGISwapChain1** out) {
    if (!out || !desc) return E_INVALIDARG;
    auto* chain = new IDXGISwapChain2;
    chain->width = desc->Width;
    chain->height = desc->Height;
    *out = chain;
    return S_OK;
}

HRESULT ID3D11Device::QueryInterface(REFIID iid, void** out) {
    if (&iid == &__uuidof(IDXGIDevice)) return handOut(new IDXGIDevice, iid, out);  // another object on Windows too
    return IUnknown::QueryInterface(iid, out);
}

HRESULT D3D11CreateDevice(IDXGIAdapter*, D3D_DRIVER_TYPE, HMODULE, UINT, const D3D_FEATURE_LEVEL*, UINT, UINT,
                          ID3D11Device** device, D3D_FEATURE_LEVEL* level, ID3D11DeviceContext** context) {
    if (device) *device = new ID3D11Device;
    if (context) *context = new ID3D11DeviceContext;
    if (level) *level = D3D_FEATURE_LEVEL_11_1;
    return S_OK;
}

HRESULT IDCompositionDevice::CreateTargetForHwnd(HWND, BOOL, IDCompositionTarget** out) {
    if (!out) return E_INVALIDARG;
    *out = new IDCompositionTarget;
    return S_OK;
}

HRESULT IDCompositionDevice::CreateVisual(IDCompositionVisual** out) {
    if (!out) return E_INVALIDARG;
    *out = new IDCompositionVisual;
    return S_OK;
}

HRESULT DCompositionCreateDevice(IDXGIDevice*, REFIID iid, void** out) { return handOut(new IDCompositionDevice, iid, out); }

HRESULT D2D1CreateFactory(D2D1_FACTORY_TYPE, REFIID iid, const D2D1_FACTORY_OPTIONS*, void** out) {
    return handOut(new ID2D1Factory1, iid, out);
}

HRESULT ID2D1Factory1::CreateDevice(IDXGIDevice*, ID2D1Device** out) {
    if (!out) return E_INVALIDARG;
    *out = new ID2D1Device;
    return S_OK;
}

HRESULT ID2D1Device::CreateDeviceContext(D2D1_DEVICE_CONTEXT_OPTIONS, ID2D1DeviceContext** out) {
    if (!out) return E_INVALIDARG;
    *out = new ID2D1DeviceContext;
    return S_OK;
}

// ---------------------------------------------------------------- the render target

ID2D1RenderTarget::ID2D1RenderTarget() : m_rec(std::make_unique<Recorder>()) {}
ID2D1RenderTarget::~ID2D1RenderTarget() = default;

void ID2D1RenderTarget::SetTransform(const D2D1_MATRIX_3X2_F& m) { m_rec->transform = m; }
void ID2D1RenderTarget::SetDpi(float x, float) { m_rec->dpi = x > 0.0f ? x : 96.0f; }
void ID2D1RenderTarget::GetDpi(float* x, float* y) const {
    if (x) *x = m_rec->dpi;
    if (y) *y = m_rec->dpi;
}

HRESULT ID2D1RenderTarget::CreateSolidColorBrush(const D2D1_COLOR_F& color, ID2D1SolidColorBrush** out) {
    if (!out) return E_INVALIDARG;
    auto* brush = new ID2D1SolidColorBrush;
    brush->color = color;
    *out = brush;
    return S_OK;
}

void ID2D1RenderTarget::Clear(const D2D1_COLOR_F& color) { m_rec->clear(color); }

void ID2D1RenderTarget::FillRectangle(const D2D1_RECT_F& r, ID2D1Brush* brush) {
    if (!m_rec->recording()) return;
    m_rec->fillPolygon(rectPoints(*m_rec, r), colorOf(brush));
}

void ID2D1RenderTarget::DrawRectangle(const D2D1_RECT_F& r, ID2D1Brush* brush, float width, ID2D1StrokeStyle*) {
    if (!m_rec->recording()) return;
    m_rec->strokePolygon(rectPoints(*m_rec, r), true, width * m_rec->scalePx(), colorOf(brush));
}

void ID2D1RenderTarget::FillRoundedRectangle(const D2D1_ROUNDED_RECT& r, ID2D1Brush* brush) {
    if (!m_rec->recording()) return;
    m_rec->fillPolygon(roundedRectPoints(*m_rec, r), colorOf(brush));
}

void ID2D1RenderTarget::DrawRoundedRectangle(const D2D1_ROUNDED_RECT& r, ID2D1Brush* brush, float width, ID2D1StrokeStyle*) {
    if (!m_rec->recording()) return;
    m_rec->strokePolygon(roundedRectPoints(*m_rec, r), true, width * m_rec->scalePx(), colorOf(brush));
}

void ID2D1RenderTarget::FillEllipse(const D2D1_ELLIPSE& e, ID2D1Brush* brush) {
    if (!m_rec->recording()) return;
    m_rec->fillPolygon(ellipsePoints(*m_rec, e), colorOf(brush));
}

void ID2D1RenderTarget::DrawEllipse(const D2D1_ELLIPSE& e, ID2D1Brush* brush, float width, ID2D1StrokeStyle*) {
    if (!m_rec->recording()) return;
    m_rec->strokePolygon(ellipsePoints(*m_rec, e), true, width * m_rec->scalePx(), colorOf(brush));
}

void ID2D1RenderTarget::DrawLine(D2D1_POINT_2F a, D2D1_POINT_2F b, ID2D1Brush* brush, float width, ID2D1StrokeStyle*) {
    if (!m_rec->recording()) return;
    std::vector<Pt>& pts = m_rec->points();
    pts.push_back(m_rec->toPx(a.x, a.y));
    pts.push_back(m_rec->toPx(b.x, b.y));
    m_rec->strokePolygon(pts, false, width * m_rec->scalePx(), colorOf(brush));
}

void ID2D1RenderTarget::DrawText(const wchar_t* text, UINT32 length, IDWriteTextFormat* format, const D2D1_RECT_F& rect,
                                 ID2D1Brush* brush, D2D1_DRAW_TEXT_OPTIONS options, DWRITE_MEASURING_MODE) {
    if (!m_rec->recording() || !text || !format || length == 0) return;
    lmap_d2d::TextBox box;
    box.utf8 = lmap_pv::narrow(text, length);
    box.box = m_rec->pxRect(rect);
    box.sizePx = format->size * m_rec->scalePx();
    box.align = format->align == DWRITE_TEXT_ALIGNMENT_CENTER ? 1 : format->align == DWRITE_TEXT_ALIGNMENT_TRAILING ? 2 : 0;
    box.paragraph = format->paragraph == DWRITE_PARAGRAPH_ALIGNMENT_CENTER ? 1 : format->paragraph == DWRITE_PARAGRAPH_ALIGNMENT_FAR ? 2 : 0;
    box.wrap = format->wrap;
    box.ellipsis = format->ellipsis;
    box.clip = (options & D2D1_DRAW_TEXT_OPTIONS_CLIP) != 0;
    box.bold = format->weight >= DWRITE_FONT_WEIGHT_SEMI_BOLD;
    const D2D1_COLOR_F c = colorOf(brush);
    box.color[0] = c.r;
    box.color[1] = c.g;
    box.color[2] = c.b;
    box.color[3] = c.a;
    m_rec->text(std::move(box));
}

void ID2D1RenderTarget::DrawBitmap(ID2D1Bitmap* bitmap, const D2D1_RECT_F* dst, float opacity,
                                   D2D1_BITMAP_INTERPOLATION_MODE, const D2D1_RECT_F* src) {
    if (!m_rec->recording() || !bitmap || !bitmap->image) return;
    const float toPx = bitmap->dpi / 96.0f;  // the bitmap's DIPs to its pixels
    const D2D1_SIZE_F size = bitmap->GetSize();
    const D2D1_RECT_F whole{0, 0, size.width, size.height};
    const D2D1_RECT_F s = src ? *src : whole;
    const D2D1_RECT_F srcPx{s.left * toPx, s.top * toPx, s.right * toPx, s.bottom * toPx};
    m_rec->picture(bitmap->image, dst ? *dst : whole, srcPx, opacity);
}

void ID2D1RenderTarget::PushAxisAlignedClip(const D2D1_RECT_F& r, D2D1_ANTIALIAS_MODE) { m_rec->pushClip(r); }
void ID2D1RenderTarget::PopAxisAlignedClip() { m_rec->popClip(); }

void ID2D1RenderTarget::BeginDraw() {
    const D2D1_SIZE_F size = GetSize();
    m_rec->begin(static_cast<int>(std::lround(size.width * m_rec->dpi / 96.0f)), static_cast<int>(std::lround(size.height * m_rec->dpi / 96.0f)));
}

// The context's target, in DIPs at the context's DPI
D2D1_SIZE_F ID2D1RenderTarget::GetSize() const {
    if (!m_target) return {0, 0};
    return {m_target->width * 96.0f / m_rec->dpi, m_target->height * 96.0f / m_rec->dpi};
}

HRESULT ID2D1RenderTarget::EndDraw(D2D1_TAG*, D2D1_TAG*) {
    std::shared_ptr<Frame> frame = m_rec->finish();
    if (m_target && m_target->chain && frame) m_target->chain->pending = std::move(frame);
    return S_OK;
}

void ID2D1DeviceContext::SetTarget(ID2D1Image* target) { m_target = dynamic_cast<ID2D1Bitmap*>(target); }

HRESULT ID2D1DeviceContext::CreateBitmap(D2D1_SIZE_U size, const void* data, UINT32 pitch,
                                         const D2D1_BITMAP_PROPERTIES1& props, ID2D1Bitmap1** out) {
    if (!out || size.width == 0 || size.height == 0) return E_INVALIDARG;
    auto* bitmap = new ID2D1Bitmap1;
    bitmap->width = size.width;
    bitmap->height = size.height;
    bitmap->dpi = props.dpiX > 0.0f ? props.dpiX : 96.0f;
    if (data) {  // premultiplied BGRA
        auto image = std::make_shared<Image>();
        image->width = size.width;
        image->height = size.height;
        image->rgba.resize(static_cast<size_t>(size.width) * size.height * 4);
        for (UINT32 y = 0; y < size.height; ++y) {
            const auto* row = static_cast<const uint8_t*>(data) + static_cast<size_t>(y) * pitch;
            for (UINT32 x = 0; x < size.width; ++x) {
                const uint8_t* p = row + x * 4;
                uint8_t* q = &image->rgba[(static_cast<size_t>(y) * size.width + x) * 4];
                const uint8_t a = p[3];
                q[0] = a ? static_cast<uint8_t>(std::min(255, p[2] * 255 / a)) : 0;
                q[1] = a ? static_cast<uint8_t>(std::min(255, p[1] * 255 / a)) : 0;
                q[2] = a ? static_cast<uint8_t>(std::min(255, p[0] * 255 / a)) : 0;
                q[3] = a;
            }
        }
        bitmap->image = std::move(image);
    }
    *out = bitmap;
    return S_OK;
}

HRESULT ID2D1DeviceContext::CreateBitmapFromDxgiSurface(IDXGISurface* surface, const D2D1_BITMAP_PROPERTIES1* props,
                                                        ID2D1Bitmap1** out) {
    if (!out || !surface || !surface->chain) return E_INVALIDARG;
    auto* bitmap = new ID2D1Bitmap1;
    bitmap->width = surface->chain->width;
    bitmap->height = surface->chain->height;
    bitmap->dpi = props && props->dpiX > 0.0f ? props->dpiX : 96.0f;
    bitmap->chain = surface->chain;
    *out = bitmap;
    return S_OK;
}

HRESULT ID2D1DeviceContext::CreateBitmapFromWicBitmap(IWICBitmapSource* source, const D2D1_BITMAP_PROPERTIES* props,
                                                      ID2D1Bitmap** out) {
    if (!out || !source || !source->image) return E_INVALIDARG;
    auto* bitmap = new ID2D1Bitmap;
    bitmap->width = source->image->width;
    bitmap->height = source->image->height;
    bitmap->dpi = props && props->dpiX > 0.0f ? props->dpiX : 96.0f;
    bitmap->image = source->image;
    *out = bitmap;
    return S_OK;
}
