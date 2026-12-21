// The overlay window's last frame, drawn on every PengVIn overlay frame while the window is shown: triangles
// with draw_mesh, pictures through canvases made when first drawn, text laid out with the mod's fonts (text.h),
// or with PengVIn's font if they are missing.
#include <windows.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstring>
#include <mutex>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#include "frame.h"
#include "pengvin.h"
#include "text.h"

using lmap_d2d::Frame;
using lmap_d2d::Level;
using lmap_d2d::Op;
using lmap_d2d::TextBox;

namespace {

std::mutex g_frameMtx;
std::shared_ptr<const Frame> g_latest;
std::shared_ptr<Frame> g_spare;  // the last frame replaced, once nobody holds it: its buffers are filled again
std::atomic<bool> g_dropCanvases{false};

// ---------------------------------------------------------------- canvases (HUD thread only)

constexpr size_t kMostCanvasBytes = 48u << 20;  // of PengVIn's 64 MiB, for everyone
constexpr size_t kMostCanvases = 48;            // of its 64
constexpr uint64_t kRetryRefusedFrames = 300;   // about five seconds

struct Canvas {
    std::weak_ptr<const Level> level;
    uint32_t id = 0;
    size_t bytes = 0;
    uint64_t usedAt = 0;
};
std::unordered_map<const Level*, Canvas> g_canvases;
size_t g_canvasBytes = 0;
uint64_t g_frameNo = 0;
bool g_canvasRefused = false;

void destroyCanvas(const pengvin_overlay_t* s, Canvas& c) {
    if (c.id && s->canvas_destroy) s->canvas_destroy(s->ctx, c.id);
    g_canvasBytes -= c.bytes;
}

void dropAllCanvases(const pengvin_overlay_t* s) {
    for (auto& [key, c] : g_canvases) destroyCanvas(s, c);
    g_canvases.clear();
}

// Pictures no frame holds any more go, then the least recently drawn until there is room
void makeRoom(const pengvin_overlay_t* s, size_t bytes) {
    for (auto it = g_canvases.begin(); it != g_canvases.end();) {
        if (it->second.level.expired()) {
            destroyCanvas(s, it->second);
            it = g_canvases.erase(it);
        } else {
            ++it;
        }
    }
    while (!g_canvases.empty() && (g_canvasBytes + bytes > kMostCanvasBytes || g_canvases.size() >= kMostCanvases)) {
        auto oldest = std::min_element(g_canvases.begin(), g_canvases.end(),
                                       [](const auto& a, const auto& b) { return a.second.usedAt < b.second.usedAt; });
        if (oldest->second.usedAt == g_frameNo) break;  // all needed by this frame
        destroyCanvas(s, oldest->second);
        g_canvases.erase(oldest);
    }
}

uint32_t canvasFor(const pengvin_overlay_t* s, const std::shared_ptr<const Level>& level) {
    auto it = g_canvases.find(level.get());
    if (it != g_canvases.end() && !it->second.level.expired()) {
        // A picture PengVIn refused (id 0) is asked for again only every few seconds, not at every frame
        if (it->second.id == 0 && g_frameNo - it->second.usedAt < kRetryRefusedFrames) return 0;
        if (it->second.id != 0) {
            it->second.usedAt = g_frameNo;
            return it->second.id;
        }
    }
    if (it != g_canvases.end()) {
        destroyCanvas(s, it->second);
        g_canvases.erase(it);
    }
    if (!s->canvas_create || !s->canvas_update) return 0;
    const size_t bytes = level->rgba.size();
    makeRoom(s, bytes);
    const uint32_t id = s->canvas_create(s->ctx, level->width, level->height);
    if (id == 0 || s->canvas_update(s->ctx, id, level->rgba.data(), bytes, level->width * 4) == 0) {  // nonzero when done
        if (id && s->canvas_destroy) s->canvas_destroy(s->ctx, id);
        if (!std::exchange(g_canvasRefused, true)) {
            lmap_pv::log(PENGVIN_LOG_WARN, "[LeonidaMap] PengVIn refused a picture of " + std::to_string(level->width) + "x" +
                                               std::to_string(level->height) + ": icons may be missing");
        }
        g_canvases[level.get()] = Canvas{level, 0, 0, g_frameNo};
        return 0;
    }
    g_canvases[level.get()] = Canvas{level, id, bytes, g_frameNo};
    g_canvasBytes += bytes;
    return id;
}

// ---------------------------------------------------------------- text (HUD thread only)

struct Line {
    std::string text;
    float width = 0;
};

struct Layout {
    std::vector<Line> lines;
    float size = 1;  // the em in output pixels with the mod's fonts, else PengVIn's scale
    float lineHeight = 0;
};

std::unordered_map<std::string, float> g_widths;  // text + size + bold -> width
std::unordered_map<std::string, Layout> g_layouts;
float g_unitLine = 0;  // line height at scale 1, with PengVIn's font
float g_measuredFor = 0;
std::vector<pengvin_mesh_vertex_t> g_glyphVertices;
std::vector<uint32_t> g_glyphIndices;

float measure(const pengvin_overlay_t* s, const std::string& text, float size, bool bold) {
    if (text.empty()) return 0;
    std::string key = text;
    key.push_back('\0');
    key.append(reinterpret_cast<const char*>(&size), sizeof(size));
    key.push_back(bold ? 'b' : 'r');
    auto it = g_widths.find(key);
    if (it != g_widths.end()) return it->second;
    float w = 0, h = 0;
    if (lmap_pv::text::loaded()) w = lmap_pv::text::width(text, size, bold);
    else s->measure(s->ctx, lmap_pv::utf8(text), size, &w, &h);
    if (g_widths.size() > 20000) g_widths.clear();
    g_widths.emplace(std::move(key), w);
    return w;
}

// Byte offsets of each code point
std::vector<size_t> codePoints(const std::string& s) {
    std::vector<size_t> at;
    for (size_t i = 0; i < s.size(); ++i) {
        if ((static_cast<unsigned char>(s[i]) & 0xC0) != 0x80) at.push_back(i);
    }
    return at;
}

// The longest start of `text` that fits in `width` with "…" after it
std::string ellipsize(const pengvin_overlay_t* s, const std::string& text, float size, bool bold, float width) {
    const std::vector<size_t> at = codePoints(text);
    size_t lo = 0, hi = at.size();
    while (lo < hi) {
        const size_t mid = (lo + hi + 1) / 2;
        const size_t end = mid < at.size() ? at[mid] : text.size();  // the first `mid` code points
        if (measure(s, text.substr(0, end) + "\u2026", size, bold) <= width) lo = mid;
        else hi = mid - 1;
    }
    const size_t end = lo < at.size() ? at[lo] : text.size();
    std::string out = text.substr(0, end);
    while (!out.empty() && out.back() == ' ') out.pop_back();
    return out + "\u2026";
}

// Words to lines no wider than `width`; a word wider than that is cut between characters
void wrapParagraph(const pengvin_overlay_t* s, const std::string& para, float size, bool bold, float width, std::vector<Line>& out) {
    std::string line;
    size_t i = 0;
    const size_t linesBefore = out.size();  // `out` holds the lines of the paragraphs before too
    auto flush = [&] {
        out.push_back({line, measure(s, line, size, bold)});
        line.clear();
    };
    while (i <= para.size()) {
        size_t end = para.find(' ', i);
        if (end == std::string::npos) end = para.size();
        const std::string word = para.substr(i, end - i);
        const std::string candidate = line.empty() ? word : line + " " + word;
        if (measure(s, candidate, size, bold) <= width || (line.empty() && word.empty())) {
            line = candidate;
        } else if (!line.empty() && measure(s, word, size, bold) <= width) {
            flush();
            line = word;
        } else {
            // Character by character (also how text without spaces, as Chinese, is broken)
            if (!line.empty()) line.push_back(' ');
            const std::vector<size_t> at = codePoints(word);
            for (size_t k = 0; k < at.size(); ++k) {
                const std::string ch = word.substr(at[k], (k + 1 < at.size() ? at[k + 1] : word.size()) - at[k]);
                if (!line.empty() && measure(s, line + ch, size, bold) > width) flush();
                line += ch;
            }
        }
        i = end + 1;
    }
    if (!line.empty() || out.size() == linesBefore) flush();
}

// With the mod's fonts, in output pixels; with PengVIn's, in the frame's
const Layout& layoutOf(const pengvin_overlay_t* s, const TextBox& t, float sx, float sy) {
    const bool own = lmap_pv::text::loaded();
    const float width = (t.box.right - t.box.left) * (own ? sx : 1.0f);
    // PengVIn's font: about the height of Segoe UI's line, which the mod's boxes are made for
    const float size = own ? t.sizePx * sy : std::clamp(t.sizePx * 1.3f / std::max(g_unitLine, 1.0f), 0.25f, 16.0f);
    std::string key = t.utf8;
    key.push_back('\0');
    const float parts[3] = {size, t.wrap ? std::round(width) : (t.ellipsis ? std::round(width) : -1.0f), t.bold ? 1.0f : 0.0f};
    key.append(reinterpret_cast<const char*>(parts), sizeof(parts));
    auto it = g_layouts.find(key);
    if (it != g_layouts.end()) return it->second;

    Layout layout;
    layout.size = size;
    if (own) {
        layout.lineHeight = lmap_pv::text::lineHeight(size);
    } else {
        float w = 0, h = 0;
        s->measure(s->ctx, PENGVIN_UTF8_LIT("Ag"), size, &w, &h);
        layout.lineHeight = h;
    }
    size_t start = 0;
    while (start <= t.utf8.size()) {
        size_t end = t.utf8.find('\n', start);
        if (end == std::string::npos) end = t.utf8.size();
        std::string para = t.utf8.substr(start, end - start);
        if (!para.empty() && para.back() == '\r') para.pop_back();
        if (t.wrap && width > 0) {
            wrapParagraph(s, para, size, t.bold, width, layout.lines);
        } else {
            float lw = measure(s, para, size, t.bold);
            if (t.ellipsis && width > 0 && lw > width) {
                para = ellipsize(s, para, size, t.bold, width);
                lw = measure(s, para, size, t.bold);
            }
            layout.lines.push_back({para, lw});
        }
        start = end + 1;
    }
    if (g_layouts.size() > 4000) g_layouts.clear();
    return g_layouts.emplace(std::move(key), std::move(layout)).first->second;
}

// With the mod's fonts: the box's glyphs as one mesh on the atlas
void drawGlyphs(const pengvin_overlay_t* s, const TextBox& t, float sx, float sy) {
    if (!s->draw_mesh) return;
    const Layout& layout = layoutOf(s, t, sx, sy);
    const float left = t.box.left * sx, right = t.box.right * sx, top = t.box.top * sy, bottom = t.box.bottom * sy;
    const float total = layout.lineHeight * static_cast<float>(layout.lines.size());
    float first = top;
    if (t.paragraph == 1) first += (bottom - top - total) * 0.5f;
    else if (t.paragraph == 2) first = bottom - total;
    // Twice if the atlas filled up on the way: its first glyphs are gone then
    for (int attempt = 0; attempt < 2; ++attempt) {
        g_glyphVertices.clear();
        g_glyphIndices.clear();
        bool cleared = false;
        float y = first;
        for (const Line& line : layout.lines) {
            if (!line.text.empty()) {
                const float x = t.align == 1 ? (left + right - line.width) * 0.5f : t.align == 2 ? right - line.width : left;
                cleared |= lmap_pv::text::appendLine(g_glyphVertices, g_glyphIndices, line.text, x, y, layout.size, t.bold, t.color);
            }
            y += layout.lineHeight;
        }
        if (!cleared) break;
    }
    if (g_glyphIndices.empty()) return;
    const uint32_t atlas = lmap_pv::text::atlasCanvas(s);
    if (atlas == 0) return;
    if (t.clip && s->push_clip) s->push_clip(s->ctx, left, top, right - left, bottom - top);
    s->draw_mesh(s->ctx, atlas, g_glyphVertices.data(), g_glyphVertices.size(), g_glyphIndices.data(), g_glyphIndices.size());
    if (t.clip && s->pop_clip) s->pop_clip(s->ctx);
}

void drawText(const pengvin_overlay_t* s, const TextBox& t, float sx, float sy) {
    if (lmap_pv::text::loaded()) {
        drawGlyphs(s, t, sx, sy);
        return;
    }
    if (!s->text || !s->measure) return;
    const Layout& layout = layoutOf(s, t, sx, sy);
    const float total = layout.lineHeight * static_cast<float>(layout.lines.size());
    const float boxH = t.box.bottom - t.box.top;
    float y = t.box.top;
    if (t.paragraph == 1) y += (boxH - total) * 0.5f;
    else if (t.paragraph == 2) y = t.box.bottom - total;
    const float x = t.align == 1 ? (t.box.left + t.box.right) * 0.5f : t.align == 2 ? t.box.right : t.box.left;
    if (t.clip && s->push_clip) s->push_clip(s->ctx, t.box.left * sx, t.box.top * sy, (t.box.right - t.box.left) * sx, boxH * sy);
    for (const Line& line : layout.lines) {
        if (!line.text.empty()) {
            s->text(s->ctx, x * sx, y * sy, lmap_pv::utf8(line.text), layout.size, t.color[0], t.color[1], t.color[2], t.color[3], t.align);
        }
        y += layout.lineHeight;
    }
    if (t.clip && s->pop_clip) s->pop_clip(s->ctx);
}

}  // namespace

namespace lmap_pv {

void present(std::shared_ptr<const lmap_d2d::Frame> frame) {
    std::lock_guard<std::mutex> lk(g_frameMtx);
    // The frame being replaced is kept to be recorded in again when the HUD thread has let it go: it copies
    // g_latest under this mutex, so a use count of one means it is done with it. One still in use is not kept.
    if (g_latest && g_latest.use_count() == 1 && !g_spare) g_spare = std::const_pointer_cast<Frame>(g_latest);
    g_latest = std::move(frame);
}

std::shared_ptr<lmap_d2d::Frame> takeSpareFrame() {
    std::lock_guard<std::mutex> lk(g_frameMtx);
    return std::exchange(g_spare, nullptr);
}

void dropFrames() {
    {
        std::lock_guard<std::mutex> lk(g_frameMtx);
        g_latest.reset();
        g_spare.reset();
    }
    g_dropCanvases.store(true);
}

void drawOverlay(const pengvin_overlay_t* s) {
    if (!s || s->size < sizeof(pengvin_overlay_t)) return;
    setOutputSize(static_cast<int>(s->width), static_cast<int>(s->height));
    signalFrame();
    ++g_frameNo;
    if (g_dropCanvases.exchange(false)) {
        dropAllCanvases(s);
        lmap_pv::text::dropAtlas(s);
    }
    if (!overlayShown()) return;
    std::shared_ptr<const Frame> frame;
    {
        std::lock_guard<std::mutex> lk(g_frameMtx);
        frame = g_latest;
    }
    if (!frame || frame->width <= 0 || frame->height <= 0) return;

    if (!lmap_pv::text::loaded() && s->measure && g_measuredFor != s->height) {  // PengVIn's font follows the picture's height
        g_measuredFor = s->height;
        float w = 0;
        s->measure(s->ctx, PENGVIN_UTF8_LIT("Ag"), 1.0f, &w, &g_unitLine);
        g_widths.clear();
        g_layouts.clear();
    }
    const float sx = s->width / static_cast<float>(frame->width), sy = s->height / static_cast<float>(frame->height);
    const bool scaled = std::fabs(sx - 1.0f) > 1e-3f || std::fabs(sy - 1.0f) > 1e-3f;
    std::vector<pengvin_mesh_vertex_t> moved;
    int clips = 0;
    for (const Op& op : frame->ops) {
        switch (op.kind) {
            case Op::Kind::Batch: {
                const lmap_d2d::Batch& b = frame->batches[op.index];
                if (!s->draw_mesh || b.indices.empty()) break;
                uint32_t canvas = 0;
                if (b.level && (canvas = canvasFor(s, b.level)) == 0) break;
                const pengvin_mesh_vertex_t* v = b.vertices.data();
                if (scaled) {
                    moved = b.vertices;
                    for (auto& m : moved) {
                        m.x *= sx;
                        m.y *= sy;
                    }
                    v = moved.data();
                }
                s->draw_mesh(s->ctx, canvas, v, b.vertices.size(), b.indices.data(), b.indices.size());
                break;
            }
            case Op::Kind::Text:
                drawText(s, frame->texts[op.index], sx, sy);
                break;
            case Op::Kind::PushClip: {
                const lmap_d2d::Rect& r = frame->clips[op.index];
                if (s->push_clip) {
                    s->push_clip(s->ctx, r.left * sx, r.top * sy, (r.right - r.left) * sx, (r.bottom - r.top) * sy);
                    ++clips;
                }
                break;
            }
            case Op::Kind::PopClip:
                if (clips > 0 && s->pop_clip) {
                    s->pop_clip(s->ctx);
                    --clips;
                }
                break;
        }
    }
    while (clips-- > 0) s->pop_clip(s->ctx);
}

}  // namespace lmap_pv
