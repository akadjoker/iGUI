#include "igui/DrawData.hpp"

#include <math.h>
#include <string.h>
#include <new>

namespace ig
{

namespace
{

float cross(const Vec2& a, const Vec2& b, const Vec2& c)
{
    return (b.x - a.x) * (c.y - a.y) - (b.y - a.y) * (c.x - a.x);
}

// Off-clip culling. Backends scissor every command to its clip, so geometry
// that lies entirely outside it costs vertices, indices, a command and GPU
// work for zero visible pixels - a scrolled child with a few hundred rows, or
// a multi-line text with thousands of lines, was >95% such geometry. Every
// add* call tests its bounding box (including the antialiasing fringe, at
// most 1px) here first and emits nothing when it cannot touch the clip.
//
// The test must never drop a visible pixel: backends round the scissor
// outward to whole pixels (floor/ceil) and raylib snaps glyphs by up to half
// a pixel, so anything within CullMargin of the clip is kept. A clip with no
// area draws nothing on any backend (checked with SDL2's renderer), so it
// culls everything.
const float CullMargin = 2.0f;

bool outsideClip(float minX, float minY, float maxX, float maxY, const Rect& clip)
{
    if (!(clip.width > 0.0f) || !(clip.height > 0.0f)) return true;
    return maxX < clip.x - CullMargin || maxY < clip.y - CullMargin ||
           minX > clip.x + clip.width + CullMargin || minY > clip.y + clip.height + CullMargin;
}

bool rectOutsideClip(const Rect& rect, float grow, const Rect& clip)
{
    return outsideClip(rect.x - grow, rect.y - grow, rect.x + rect.width + grow,
            rect.y + rect.height + grow, clip);
}

bool pointInTriangle(const Vec2& point, const Vec2& a, const Vec2& b, const Vec2& c)
{
    const float ab = cross(a, b, point);
    const float bc = cross(b, c, point);
    const float ca = cross(c, a, point);
    const bool hasNegative = ab < 0.0f || bc < 0.0f || ca < 0.0f;
    const bool hasPositive = ab > 0.0f || bc > 0.0f || ca > 0.0f;
    return !hasNegative || !hasPositive;
}

bool sameRect(const Rect& a, const Rect& b)
{
    return a.x == b.x && a.y == b.y && a.width == b.width && a.height == b.height;
}

// The unit circle sampled once. Circles, rounded corners and the arcs they are
// made of read their points from here instead of calling sinf/cosf per vertex
// per frame, which was most of what a rounded button cost.
struct UnitCircle
{
    static const uint32_t Samples = 64u;
    static const uint32_t Quarter = Samples / 4u;
    Vec2 points[Samples + 1u]; // points[Samples] repeats points[0]

    UnitCircle()
    {
        for (uint32_t i = 0u; i <= Samples; ++i)
        {
            const float angle = 6.28318530717958647692f * static_cast<float>(i % Samples) /
                                static_cast<float>(Samples);
            points[i] = Vec2(cosf(angle), sinf(angle));
        }
    }
};

const UnitCircle& unitCircle()
{
    static const UnitCircle table;
    return table;
}

inline void writeVertex(DrawVertex& out, float x, float y, const Vec2& uv, const Color& color)
{
    out.position.x = x;
    out.position.y = y;
    out.uv = uv;
    out.color = color;
}

// Fan from `first` over the ring after it, plus the soft edge out to a second ring.
void writeFringedFan(DrawIndex* out, uint32_t first, uint32_t count)
{
    const uint32_t last = first + count;
    for (uint32_t inner = first + 1u; inner <= last; ++inner, out += 9)
    {
        const uint32_t innerNext = inner == last ? first + 1u : inner + 1u;
        const uint32_t outer = inner + count;
        const uint32_t outerNext = innerNext + count;
        out[0] = first;
        out[1] = inner;
        out[2] = innerNext;
        out[3] = inner;
        out[4] = outer;
        out[5] = outerNext;
        out[6] = inner;
        out[7] = outerNext;
        out[8] = innerNext;
    }
}

bool rectContains(const Rect& outer, const Rect& inner)
{
    return inner.x >= outer.x && inner.y >= outer.y &&
           inner.x + inner.width <= outer.x + outer.width &&
           inner.y + inner.height <= outer.y + outer.height;
}

} // namespace

void DrawList::emitGeometry(uint32_t firstIndex, uint32_t indexCount, const Rect& clip,
        TextureId texture, const Rect* bounds)
{
    if (!commands_.empty() && commands_.back().type == DrawCommandType::Geometry)
    {
        GeometryCommand& previous = commands_.back().payload.geometry;
        if (previous.texture == texture && previous.vertexOffset == 0 &&
                previous.firstIndex + previous.indexCount == firstIndex)
        {
            // Same scissor: the run goes on. A tighter scissor that the new
            // geometry never reaches is no scissor at all, so the run goes on
            // under the previous one too - this is what keeps a text field's
            // clipped label, or a whole window that fits its content area, from
            // starting a draw call of its own.
            if (sameRect(previous.clip, clip) ||
                    (rectContains(previous.clip, clip) &&
                            (bounds ? rectContains(clip, *bounds)
                                    : indexedVerticesInside(firstIndex, indexCount, clip))))
            {
                previous.indexCount += indexCount;
                return;
            }
        }
    }
    GeometryCommand geometry;
    geometry.clip = clip;
    geometry.texture = texture;
    geometry.firstIndex = firstIndex;
    geometry.indexCount = indexCount;
    geometry.vertexOffset = 0;
    commands_.push_back(DrawCommand(geometry));
}

bool DrawList::indexedVerticesInside(uint32_t firstIndex, uint32_t indexCount,
        const Rect& clip) const
{
    const float right = clip.x + clip.width;
    const float bottom = clip.y + clip.height;
    const DrawIndex* index = geometry_->indices.data() + firstIndex;
    const DrawIndex* const end = index + indexCount;
    for (; index != end; ++index)
    {
        const Vec2& p = geometry_->vertices[*index].position;
        if (p.x < clip.x || p.y < clip.y || p.x > right || p.y > bottom) return false;
    }
    return true;
}

DrawIndex* DrawList::allocIndices(uint32_t count)
{
    return geometry_->indices.append_uninitialized(count);
}

void DrawList::writeQuadIndices(uint32_t firstVertex)
{
    DrawIndex* out = allocIndices(6u);
    out[0] = firstVertex;
    out[1] = firstVertex + 1u;
    out[2] = firstVertex + 2u;
    out[3] = firstVertex;
    out[4] = firstVertex + 2u;
    out[5] = firstVertex + 3u;
}

DrawList::DrawList()
        : own_(),
          geometry_(&own_),
          commands_(),
          solidTexture_(),
          solidUv_(0.0f, 0.0f),
          fadeBackground_(),
          disabledKeep_(1.0f)
{
}

DrawList::DrawList(const DrawList& other)
        : own_(other.own_),
          geometry_(other.geometry_ == &other.own_ ? &own_ : other.geometry_),
          commands_(other.commands_),
          solidTexture_(other.solidTexture_),
          solidUv_(other.solidUv_),
          fadeBackground_(other.fadeBackground_),
          disabledKeep_(other.disabledKeep_)
{
}

DrawList& DrawList::operator=(const DrawList& other)
{
    if (this == &other) return *this;
    own_ = other.own_;
    geometry_ = other.geometry_ == &other.own_ ? &own_ : other.geometry_;
    commands_ = other.commands_;
    solidTexture_ = other.solidTexture_;
    solidUv_ = other.solidUv_;
    fadeBackground_ = other.fadeBackground_;
    disabledKeep_ = other.disabledKeep_;
    return *this;
}

void DrawList::shareGeometry(DrawList& store)
{
    geometry_ = store.geometry_;
}

void DrawList::clearCommands()
{
    commands_.clear();
}

void DrawList::clear()
{
    if (geometry_ == &own_)
    {
        own_.vertices.clear();
        own_.indices.clear();
        own_.textBytes.clear();
    }
    commands_.clear();
    // The solid style belongs to whatever set it for this frame's content, so a
    // reused list must not keep it (see setSolidStyle). The disabled fade is the
    // same: a block turns it on, not a list.
    solidTexture_ = TextureId();
    solidUv_ = Vec2(0.0f, 0.0f);
    disabledKeep_ = 1.0f;
}

void DrawList::setSolidStyle(TextureId texture, const Vec2& whiteUv)
{
    solidTexture_ = texture;
    solidUv_ = whiteUv;
}

void DrawList::setDisabledFade(bool enabled, const Color& background, float keep)
{
    fadeBackground_ = background;
    if (!enabled || keep >= 1.0f || keep < 0.0f)
    {
        disabledKeep_ = 1.0f;
        return;
    }
    disabledKeep_ = keep;
}

DrawVertex* DrawList::QuadBatch::open(uint32_t quadCount)
{
    ct::Vector<DrawVertex>& vertices = drawList_.geometry_->vertices;
    firstVertex_ = static_cast<uint32_t>(vertices.size());
    return vertices.append_uninitialized(quadCount * 4u);
}

void DrawList::QuadBatch::close(const DrawVertex* end)
{
    ct::Vector<DrawVertex>& vertices = drawList_.geometry_->vertices;
    const uint32_t vertexCount =
            static_cast<uint32_t>(end - (vertices.data() + firstVertex_));
    vertices.resize_for_overwrite(firstVertex_ + vertexCount);
    if (vertexCount == 0u) return;
    ct::Vector<DrawIndex>& indices = drawList_.geometry_->indices;
    const uint32_t firstIndex = static_cast<uint32_t>(indices.size());
    const uint32_t indexCount = vertexCount / 4u * 6u;
    DrawIndex* out = indices.append_uninitialized(indexCount);
    const DrawIndex last = firstVertex_ + vertexCount;
    for (DrawIndex base = firstVertex_; base < last; base += 4u, out += 6)
    {
        out[0] = base;
        out[1] = base + 1u;
        out[2] = base + 2u;
        out[3] = base;
        out[4] = base + 2u;
        out[5] = base + 3u;
    }
    // One command for the whole run: the quads were written contiguously, share
    // the texture and lie inside the clip.
    drawList_.emitGeometry(firstIndex, indexCount, clip_, texture_, &clip_);
}

bool DrawList::trimQuad(Quad& quad, const Rect& clip)
{
    // Cut here instead of leaving the overhang to the scissor: the run then never
    // needs a scissor of its own and merges into the surrounding draw call.
    const float clipRight = clip.x + clip.width;
    const float clipBottom = clip.y + clip.height;
    if (quad.x1 <= clip.x || quad.y1 <= clip.y || quad.x0 >= clipRight || quad.y0 >= clipBottom)
        return false;
    const float uPerPixel = (quad.u1 - quad.u0) / (quad.x1 - quad.x0);
    const float vPerPixel = (quad.v1 - quad.v0) / (quad.y1 - quad.y0);
    if (quad.x0 < clip.x)
    {
        quad.u0 += (clip.x - quad.x0) * uPerPixel;
        quad.x0 = clip.x;
    }
    if (quad.y0 < clip.y)
    {
        quad.v0 += (clip.y - quad.y0) * vPerPixel;
        quad.y0 = clip.y;
    }
    if (quad.x1 > clipRight)
    {
        quad.u1 -= (quad.x1 - clipRight) * uPerPixel;
        quad.x1 = clipRight;
    }
    if (quad.y1 > clipBottom)
    {
        quad.v1 -= (quad.y1 - clipBottom) * vPerPixel;
        quad.y1 = clipBottom;
    }
    return quad.x1 > quad.x0 && quad.y1 > quad.y0;
}

void DrawList::append(const DrawList& other)
{
    if (other.geometry_ == geometry_)
    {
        // Same arrays: the commands already point at the right geometry, so
        // only they move - through the usual merge, so a run that continues
        // across the seam stays one draw call.
        for (ct::Vector<DrawCommand>::size_type i = 0; i < other.commands_.size(); ++i)
        {
            const DrawCommand& command = other.commands_[i];
            if (command.type == DrawCommandType::Geometry)
            {
                const GeometryCommand& geometry = command.payload.geometry;
                emitGeometry(geometry.firstIndex, geometry.indexCount, geometry.clip,
                        geometry.texture, nullptr);
            }
            else
                commands_.push_back(command);
        }
        return;
    }

    const uint32_t vertexOffset = static_cast<uint32_t>(geometry_->vertices.size());
    const uint32_t indexOffset = static_cast<uint32_t>(geometry_->indices.size());
    const uint32_t textOffset = static_cast<uint32_t>(geometry_->textBytes.size());

    // Whole-array copies: a frame's worth of glyph quads goes through here once
    // per window, and one element at a time it was a measurable share of the
    // frame.
    geometry_->vertices.resize_for_overwrite(vertexOffset + other.geometry_->vertices.size()); // (copied whole below)
    if (!other.geometry_->vertices.empty())
        memcpy(geometry_->vertices.data() + vertexOffset, other.geometry_->vertices.data(),
                other.geometry_->vertices.size() * sizeof(DrawVertex));
    geometry_->indices.resize_for_overwrite(indexOffset + other.geometry_->indices.size());
    {
        DrawIndex* out = geometry_->indices.data() + indexOffset;
        const DrawIndex* in = other.geometry_->indices.data();
        const ct::Vector<DrawIndex>::size_type count = other.geometry_->indices.size();
        for (ct::Vector<DrawIndex>::size_type i = 0; i < count; ++i) out[i] = in[i] + vertexOffset;
    }
    geometry_->textBytes.resize_for_overwrite(textOffset + other.geometry_->textBytes.size());
    if (!other.geometry_->textBytes.empty())
        memcpy(geometry_->textBytes.data() + textOffset, other.geometry_->textBytes.data(),
                other.geometry_->textBytes.size());

    for (ct::Vector<DrawCommand>::size_type i = 0; i < other.commands_.size(); ++i)
    {
        const DrawCommand& command = other.commands_[i];
        if (command.type == DrawCommandType::Geometry)
        {
            // Through the same merge as a fresh command, so two windows whose
            // chrome shares the viewport clip become one draw call at the seam.
            const GeometryCommand& geometry = command.payload.geometry;
            emitGeometry(geometry.firstIndex + indexOffset, geometry.indexCount, geometry.clip,
                    geometry.texture, nullptr);
            continue;
        }
        DrawCommand text(command);
        text.payload.text.textOffset += textOffset;
        commands_.push_back(text);
    }
}

void DrawList::addLine(const Vec2& from, const Vec2& to, const Color& color, const Rect& clip,
        float thickness)
{
    if (thickness <= 0.0f || color.a == 0u) return;
    // Half the (at least 1px) core plus the 1px fringe on each side.
    const float reach = (thickness > 1.0f ? thickness : 1.0f) * 0.5f + 1.0f;
    const Rect bounds((from.x < to.x ? from.x : to.x) - reach,
            (from.y < to.y ? from.y : to.y) - reach, fabsf(to.x - from.x) + reach * 2.0f,
            fabsf(to.y - from.y) + reach * 2.0f);
    if (rectOutsideClip(bounds, 0.0f, clip)) return;

    const float dx = to.x - from.x;
    const float dy = to.y - from.y;
    const float lengthSquared = dx * dx + dy * dy;
    const float halfThickness = thickness * 0.5f;
    if (lengthSquared <= 0.0f)
    {
        addRectFilled(Rect(from.x - halfThickness, from.y - halfThickness, thickness, thickness),
                color, clip);
        return;
    }
    const Color shade = faded(color);

    const uint32_t firstVertex = static_cast<uint32_t>(geometry_->vertices.size());
    const uint32_t firstIndex = static_cast<uint32_t>(geometry_->indices.size());
    const Vec2 uv = solidUv_;

    // Soft edge, same idea as addCircleFilled: the quad is grown by a one-pixel
    // fringe on each side whose outer vertices are fully transparent, so the
    // rasterizer interpolates alpha across it instead of ending on a hard step.
    // Without it every diagonal and every arc (an arc is a fan of short lines)
    // comes out visibly stair-stepped - the single biggest difference from a
    // canvas, which antialiases everything by default.
    //
    // A hairline is special-cased: below one pixel the core would be thinner
    // than the fringe, so the core is pinned at one pixel and the colour is
    // scaled by the requested coverage instead, which keeps a 0.5px line half
    // as opaque rather than dropping it to a hard 1px line.
    // An axis-aligned line at an integer thickness lands on whole pixels, so a
    // fringe there would only blur a separator or a grid rule that is currently
    // crisp - and these are by far the most common lines in a UI. Emit the
    // plain quad for them and keep the soft edge for what actually needs it:
    // diagonals and the short segments that arcs and curves are built from.
    const bool axisAligned = (from.x == to.x) || (from.y == to.y);
    if (axisAligned && thickness >= 1.0f &&
            thickness == static_cast<float>(static_cast<int>(thickness)))
    {
        const float px = dy == 0.0f ? 0.0f : (dy > 0.0f ? -halfThickness : halfThickness);
        const float py = dx == 0.0f ? 0.0f : (dx > 0.0f ? halfThickness : -halfThickness);
        DrawVertex* v = geometry_->vertices.append_uninitialized(4u);
        writeVertex(v[0], from.x + px, from.y + py, uv, shade);
        writeVertex(v[1], to.x + px, to.y + py, uv, shade);
        writeVertex(v[2], to.x - px, to.y - py, uv, shade);
        writeVertex(v[3], from.x - px, from.y - py, uv, shade);
        writeQuadIndices(firstVertex);
        emitGeometry(firstIndex, 6u, clip, solidTexture_, &bounds);
        return;
    }

    const float inverseLength = 1.0f / sqrtf(lengthSquared);
    const Vec2 unitPerpendicular(-dy * inverseLength, dx * inverseLength);
    const float fringe = 1.0f;
    float coreHalf = halfThickness;
    Color coreColor = shade;
    if (thickness < 1.0f)
    {
        coreHalf = 0.5f;
        coreColor.a = static_cast<uint8_t>(static_cast<float>(shade.a) * thickness + 0.5f);
    }
    const Vec2 core(unitPerpendicular.x * coreHalf, unitPerpendicular.y * coreHalf);
    const Vec2 outer(unitPerpendicular.x * (coreHalf + fringe),
            unitPerpendicular.y * (coreHalf + fringe));
    const Color transparentEdge(coreColor.r, coreColor.g, coreColor.b, 0u);

    // Six vertices per end: transparent outer, opaque core, opaque core,
    // transparent outer - two fringe strips around one solid core strip.
    DrawVertex* v = geometry_->vertices.append_uninitialized(8u);
    writeVertex(v[0], from.x + outer.x, from.y + outer.y, uv, transparentEdge);
    writeVertex(v[1], to.x + outer.x, to.y + outer.y, uv, transparentEdge);
    writeVertex(v[2], from.x + core.x, from.y + core.y, uv, coreColor);
    writeVertex(v[3], to.x + core.x, to.y + core.y, uv, coreColor);
    writeVertex(v[4], from.x - core.x, from.y - core.y, uv, coreColor);
    writeVertex(v[5], to.x - core.x, to.y - core.y, uv, coreColor);
    writeVertex(v[6], from.x - outer.x, from.y - outer.y, uv, transparentEdge);
    writeVertex(v[7], to.x - outer.x, to.y - outer.y, uv, transparentEdge);

    // Three strips: fringe, core, fringe.
    static const uint32_t stripOffsets[3] = { 0u, 2u, 4u };
    DrawIndex* out = allocIndices(18u);
    for (uint32_t strip = 0; strip < 3u; ++strip, out += 6)
    {
        const uint32_t base = firstVertex + stripOffsets[strip];
        out[0] = base;
        out[1] = base + 1u;
        out[2] = base + 3u;
        out[3] = base;
        out[4] = base + 3u;
        out[5] = base + 2u;
    }
    emitGeometry(firstIndex, 18u, clip, solidTexture_, &bounds);
}

void DrawList::addRect(const Rect& rect, const Color& color, const Rect& clip, float thickness)
{
    if (rectOutsideClip(rect, (thickness > 1.0f ? thickness : 1.0f) * 0.5f + 1.0f, clip)) return;
    if (rect.width <= 0.0f || rect.height <= 0.0f) return;

    const Vec2 topLeft(rect.x, rect.y);
    const Vec2 topRight(rect.x + rect.width, rect.y);
    const Vec2 bottomRight(rect.x + rect.width, rect.y + rect.height);
    const Vec2 bottomLeft(rect.x, rect.y + rect.height);
    if (thickness > 0.0f && thickness < 16384.0f && thickness != floorf(thickness))
    {
        // A soft edge would double where two sides cross: one mitred ring instead.
        Color core = faded(color);
        if (core.a == 0u) return;
        const float coreHalf = thickness < 1.0f ? 0.5f : thickness * 0.5f;
        if (thickness < 1.0f)
            core.a = static_cast<uint8_t>(static_cast<float>(core.a) * thickness + 0.5f);
        const Color edge(core.r, core.g, core.b, 0u);
        const float limit = (rect.width < rect.height ? rect.width : rect.height) * 0.5f;
        const float grow[4] = { coreHalf + 1.0f, coreHalf,
            coreHalf < limit ? -coreHalf : -limit,
            coreHalf + 1.0f < limit ? -coreHalf - 1.0f : -limit };
        const uint32_t firstVertex = static_cast<uint32_t>(geometry_->vertices.size());
        const uint32_t firstIndex = static_cast<uint32_t>(geometry_->indices.size());
        DrawVertex* v = geometry_->vertices.append_uninitialized(16u);
        for (uint32_t ring = 0u; ring < 4u; ++ring, v += 4)
        {
            const float g = grow[ring];
            const Color& shade = ring == 1u || ring == 2u ? core : edge;
            writeVertex(v[0], topLeft.x - g, topLeft.y - g, solidUv_, shade);
            writeVertex(v[1], topRight.x + g, topRight.y - g, solidUv_, shade);
            writeVertex(v[2], bottomRight.x + g, bottomRight.y + g, solidUv_, shade);
            writeVertex(v[3], bottomLeft.x - g, bottomLeft.y + g, solidUv_, shade);
        }
        DrawIndex* out = allocIndices(72u);
        for (uint32_t ring = 0u; ring < 3u; ++ring)
            for (uint32_t side = 0u; side < 4u; ++side, out += 6)
            {
                const uint32_t a = firstVertex + ring * 4u + side;
                const uint32_t b = firstVertex + ring * 4u + (side + 1u) % 4u;
                out[0] = static_cast<DrawIndex>(a);
                out[1] = static_cast<DrawIndex>(b);
                out[2] = static_cast<DrawIndex>(b + 4u);
                out[3] = static_cast<DrawIndex>(a);
                out[4] = static_cast<DrawIndex>(b + 4u);
                out[5] = static_cast<DrawIndex>(a + 4u);
            }
        const Rect bounds(rect.x - grow[0], rect.y - grow[0], rect.width + grow[0] * 2.0f,
                rect.height + grow[0] * 2.0f);
        emitGeometry(firstIndex, 72u, clip, solidTexture_, &bounds);
        return;
    }
    // The horizontal sides own the corners, so they close and never overlap.
    const float half = (thickness > 1.0f ? thickness : 1.0f) * 0.5f;
    addLine(Vec2(topLeft.x - half, topLeft.y), Vec2(topRight.x + half, topRight.y), color, clip,
            thickness);
    if (rect.height > half * 2.0f)
        addLine(Vec2(topRight.x, topRight.y + half), Vec2(bottomRight.x, bottomRight.y - half),
                color, clip, thickness);
    addLine(Vec2(bottomRight.x + half, bottomRight.y), Vec2(bottomLeft.x - half, bottomLeft.y),
            color, clip, thickness);
    if (rect.height > half * 2.0f)
        addLine(Vec2(bottomLeft.x, bottomLeft.y - half), Vec2(topLeft.x, topLeft.y + half), color,
                clip, thickness);
}

void DrawList::addRectFilled(const Rect& rect, const Color& color, const Rect& clip)
{
    const Color shade = faded(color);
    if (rect.width <= 0.0f || rect.height <= 0.0f || shade.a == 0u) return;
    if (rectOutsideClip(rect, 0.0f, clip)) return;

    const uint32_t firstVertex = static_cast<uint32_t>(geometry_->vertices.size());
    const uint32_t firstIndex = static_cast<uint32_t>(geometry_->indices.size());

    const Vec2 uv = solidUv_;
    const float right = rect.x + rect.width;
    const float bottom = rect.y + rect.height;
    DrawVertex* v = geometry_->vertices.append_uninitialized(4u);
    writeVertex(v[0], rect.x, rect.y, uv, shade);
    writeVertex(v[1], right, rect.y, uv, shade);
    writeVertex(v[2], right, bottom, uv, shade);
    writeVertex(v[3], rect.x, bottom, uv, shade);

    writeQuadIndices(firstVertex);

    emitGeometry(firstIndex, 6u, clip, solidTexture_, &rect);
}

void DrawList::addRectGradient(const Rect& rect, const Color& topLeft, const Color& topRight,
        const Color& bottomRight, const Color& bottomLeft, const Rect& clip)
{
    const Color shadeTopLeft = faded(topLeft);
    const Color shadeTopRight = faded(topRight);
    const Color shadeBottomRight = faded(bottomRight);
    const Color shadeBottomLeft = faded(bottomLeft);
    if (rect.width <= 0.0f || rect.height <= 0.0f) return;
    if (rectOutsideClip(rect, 0.0f, clip)) return;

    const uint32_t firstVertex = static_cast<uint32_t>(geometry_->vertices.size());
    const uint32_t firstIndex = static_cast<uint32_t>(geometry_->indices.size());
    const Vec2 uv = solidUv_;
    geometry_->vertices.emplace_back(Vec2(rect.x, rect.y), uv, shadeTopLeft);
    geometry_->vertices.emplace_back(Vec2(rect.x + rect.width, rect.y), uv, shadeTopRight);
    geometry_->vertices.emplace_back(Vec2(rect.x + rect.width, rect.y + rect.height), uv,
            shadeBottomRight);
    geometry_->vertices.emplace_back(Vec2(rect.x, rect.y + rect.height), uv, shadeBottomLeft);
    writeQuadIndices(firstVertex);
    emitGeometry(firstIndex, 6u, clip, solidTexture_, &rect);
}

void DrawList::addTriangleGradient(const Vec2& a, const Vec2& b, const Vec2& c, const Color& colorA,
        const Color& colorB, const Color& colorC, const Rect& clip)
{
    const float minX = fminf(a.x, fminf(b.x, c.x)), minY = fminf(a.y, fminf(b.y, c.y));
    const Rect bounds(minX, minY, fmaxf(a.x, fmaxf(b.x, c.x)) - minX,
            fmaxf(a.y, fmaxf(b.y, c.y)) - minY);
    if (rectOutsideClip(bounds, 0.0f, clip)) return;

    const uint32_t vertex = static_cast<uint32_t>(geometry_->vertices.size());
    const uint32_t index = static_cast<uint32_t>(geometry_->indices.size());
    DrawVertex* v = geometry_->vertices.append_uninitialized(3u);
    DrawIndex* out = allocIndices(3u);
    writeVertex(v[0], a.x, a.y, solidUv_, faded(colorA));
    writeVertex(v[1], b.x, b.y, solidUv_, faded(colorB));
    writeVertex(v[2], c.x, c.y, solidUv_, faded(colorC));
    for (uint32_t i = 0u; i < 3u; ++i) out[i] = vertex + i;
    emitGeometry(index, 3u, clip, solidTexture_, &bounds);
}

void DrawList::addImage(TextureId texture, const Rect& rect, const Vec2& uvMin, const Vec2& uvMax,
        const Color& color, const Rect& clip)
{
    const Color shade = faded(color);
    if (rect.width <= 0.0f || rect.height <= 0.0f || shade.a == 0u) return;
    if (rectOutsideClip(rect, 0.0f, clip)) return;

    const uint32_t firstVertex = static_cast<uint32_t>(geometry_->vertices.size());
    const uint32_t firstIndex = static_cast<uint32_t>(geometry_->indices.size());
    geometry_->vertices.emplace_back(Vec2(rect.x, rect.y), uvMin, shade);
    geometry_->vertices.emplace_back(Vec2(rect.x + rect.width, rect.y), Vec2(uvMax.x, uvMin.y),
            shade);
    geometry_->vertices.emplace_back(Vec2(rect.x + rect.width, rect.y + rect.height), uvMax, shade);
    geometry_->vertices.emplace_back(Vec2(rect.x, rect.y + rect.height), Vec2(uvMin.x, uvMax.y),
            shade);
    writeQuadIndices(firstVertex);

    emitGeometry(firstIndex, 6u, clip, texture, &rect);
}

void DrawList::addImageQuad(TextureId texture, const Vec2 (&corners)[4], const Vec2 (&uvs)[4],
        const Color& color, const Rect& clip)
{
    const Color shade = faded(color);
    if (shade.a == 0u) return;
    float left = corners[0].x;
    float top = corners[0].y;
    float right = corners[0].x;
    float bottom = corners[0].y;
    for (int i = 1; i < 4; ++i)
    {
        left = corners[i].x < left ? corners[i].x : left;
        top = corners[i].y < top ? corners[i].y : top;
        right = corners[i].x > right ? corners[i].x : right;
        bottom = corners[i].y > bottom ? corners[i].y : bottom;
    }
    const Rect bounds(left, top, right - left, bottom - top);
    if (bounds.width <= 0.0f || bounds.height <= 0.0f) return;
    if (rectOutsideClip(bounds, 0.0f, clip)) return;

    const uint32_t firstVertex = static_cast<uint32_t>(geometry_->vertices.size());
    const uint32_t firstIndex = static_cast<uint32_t>(geometry_->indices.size());
    for (int i = 0; i < 4; ++i) geometry_->vertices.emplace_back(corners[i], uvs[i], shade);
    writeQuadIndices(firstVertex);

    emitGeometry(firstIndex, 6u, clip, texture, &bounds);
}

void DrawList::addCircleFilled(const Vec2& center, float radius, const Color& color,
        const Rect& clip, uint32_t segments)
{
    const Color shade = faded(color);
    if (radius <= 0.0f || shade.a == 0u) return;
    const Rect bounds(center.x - radius - 1.0f, center.y - radius - 1.0f, (radius + 1.0f) * 2.0f,
            (radius + 1.0f) * 2.0f);
    if (rectOutsideClip(bounds, 0.0f, clip)) return;

    // A count that divides the unit-circle table is read from it; the
    // automatic count is rounded to one that does. Another explicit count is
    // honoured with sinf/cosf.
    uint32_t stride = 0u;
    if (segments < 3u)
    {
        // O mesmo critério do ImGui para o número de segmentos de um círculo: o
        // que mantém a flecha da corda abaixo de 0.3 px. Um botão de slider tem
        // ~7 px de raio, e isso dá 10 segmentos - a fórmula antiga (`radius * 0.8
        // + 12`) dava 17, que depois de encaixados na tabela eram 21 segmentos e
        // 43 vértices por círculo, num sítio onde o ImGui gasta ~26.
        // Largest radius each table stride keeps under that error.
        static const float Largest[5] = { 4.4426167f, 5.5368167f, 6.7526206f, 9.5490193f,
            16.600906f };
        stride = 8u;
        for (uint32_t i = 0u; i < 5u && radius >= Largest[i]; ++i) --stride;
        if (stride == 3u && radius >= 28.151484f) stride = 2u;
        if (stride == 2u && radius >= 64.262324f) stride = 1u;
        segments = UnitCircle::Samples / stride;
    }
    else if (segments <= UnitCircle::Samples && UnitCircle::Samples % segments == 0u)
        stride = UnitCircle::Samples / segments;
    segments = segments > 256u ? 256u : segments;

    const uint32_t firstVertex = static_cast<uint32_t>(geometry_->vertices.size());
    const uint32_t firstIndex = static_cast<uint32_t>(geometry_->indices.size());
    const Vec2 uv = solidUv_;
    const float step = 6.28318530717958647692f / static_cast<float>(segments);
    const Color transparentEdge(shade.r, shade.g, shade.b, 0u);
    const float fringe = radius < 2.0f ? 0.5f : 1.0f;

    DrawVertex* v = geometry_->vertices.append_uninitialized(1u + segments * 2u);
    writeVertex(v[0], center.x, center.y, uv, shade);
    const float outerRadius = radius + fringe;
    const Vec2* unit = stride != 0u ? unitCircle().points : nullptr;
    for (uint32_t i = 0; i < segments; ++i)
    {
        const float angle = step * static_cast<float>(i);
        const float x = unit ? unit[i * stride].x : cosf(angle);
        const float y = unit ? unit[i * stride].y : sinf(angle);
        writeVertex(v[1u + i], center.x + x * radius, center.y + y * radius, uv, shade);
        writeVertex(v[1u + segments + i], center.x + x * outerRadius, center.y + y * outerRadius,
                uv, transparentEdge);
    }
    writeFringedFan(allocIndices(segments * 9u), firstVertex, segments);
    emitGeometry(firstIndex, segments * 9u, clip, solidTexture_, &bounds);
}

namespace
{

// The unit arc of a corner with `segments` segments: corner c, step i is
// points[c * quarter + i * stride].
struct UnitArc
{
    const Vec2* points;
    uint32_t quarter;
    uint32_t stride;
    // Written only for a count the table does not have.
    union
    {
        Vec2 computed[4u * 16u + 1u];
    };

    explicit UnitArc(uint32_t segments)
            : points(unitCircle().points),
              quarter(UnitCircle::Quarter),
              stride(UnitCircle::Quarter / segments)
    {
        // A count that divides the table's quarter is read from the table.
        if (UnitCircle::Quarter % segments == 0u) return;
        const uint32_t count = segments * 4u;
        for (uint32_t i = 0u; i <= count; ++i)
        {
            const float angle = 6.28318530717958647692f * static_cast<float>(i) /
                                static_cast<float>(count);
            new (&computed[i]) Vec2(cosf(angle), sinf(angle));
        }
        points = computed;
        quarter = segments;
        stride = 1u;
    }
};

// Centres of the corner arcs. Y grows downward, so an angle sweeping from 0
// upward visits bottom-right, bottom-left, top-left, top-right in that order.
struct CornerCentres
{
    float x[4];
    float y[4];

    CornerCentres(const Rect& rect, float radius)
    {
        x[1] = x[2] = rect.x + radius;
        x[0] = x[3] = rect.x + rect.width - radius;
        y[2] = y[3] = rect.y + radius;
        y[0] = y[1] = rect.y + rect.height - radius;
    }
};

// Quantos segmentos um canto de raio `radius` leva: o critério é o mesmo do
// ImGui (o CircleTessellationMaxError, 0.3 px por omissão): o número de
// segmentos do círculo inteiro para o qual a flecha da corda - a distância entre
// o arco e a corda - fica abaixo desse erro, e um canto é um quarto disso. O
// que estava aqui antes (`radius * 0.5 + 3`, arredondado para 4/8/16) dava 8
// segmentos a um canto de 4 px, o que custava 73 vértices por moldura redonda -
// mais do que os ~30 do ImGui para a mesma moldura, e é isso que se nota num
// slider (duas faixas em forma de pílula) ou num botão.
uint32_t roundedCornerSegments(float radius, uint32_t requested)
{
    if (requested > 0u) return requested > 16u ? 16u : requested;
    if (radius <= 0.0f) return 1u;
    // Arredondado para um divisor do quarto da tabela do círculo unitário, para
    // o arco ser lido dela em vez de calculado com sinf/cosf (ver
    // UnitArc); para cima, para o arredondamento nunca piorar o erro.
    return radius < 6.1295187f ? 2u : (radius < 19.746914f ? 4u : (radius < 70.326394f ? 8u : 16u));
}

} // namespace

void DrawList::addRectFilledRounded(const Rect& rect, float radius, const Color& color,
        const Rect& clip, uint32_t cornerSegments)
{
    if (rect.width <= 0.0f || rect.height <= 0.0f || color.a == 0u) return;
    const Rect bounds(rect.x - 1.0f, rect.y - 1.0f, rect.width + 2.0f, rect.height + 2.0f);
    if (rectOutsideClip(bounds, 0.0f, clip)) return;

    const float maxRadius = (rect.width < rect.height ? rect.width : rect.height) * 0.5f;
    if (radius > maxRadius) radius = maxRadius;
    if (radius <= 0.0f)
    {
        addRectFilled(rect, color, clip);
        return;
    }
    const Color shade = faded(color);

    const uint32_t segments = roundedCornerSegments(radius, cornerSegments);
    // Four corners, each contributing segments+1 points.
    const uint32_t pointCount = 4u * (segments + 1u);
    const UnitArc arc(segments);
    const CornerCentres centres(rect, radius);

    const uint32_t firstVertex = static_cast<uint32_t>(geometry_->vertices.size());
    const uint32_t firstIndex = static_cast<uint32_t>(geometry_->indices.size());
    const Vec2 uv = solidUv_;
    const Color transparentEdge(shade.r, shade.g, shade.b, 0u);

    DrawVertex* v = geometry_->vertices.append_uninitialized(1u + pointCount * 2u);
    writeVertex(v[0], rect.x + rect.width * 0.5f, rect.y + rect.height * 0.5f, uv, shade);
    DrawVertex* ring = v + 1;
    const float outerRadius = radius + 1.0f;
    for (uint32_t corner = 0; corner < 4u; ++corner)
    {
        const float cx = centres.x[corner];
        const float cy = centres.y[corner];
        const Vec2* unit = arc.points + corner * arc.quarter;
        for (uint32_t i = 0; i <= segments; ++i, unit += arc.stride, ++ring)
        {
            const float x = unit->x;
            const float y = unit->y;
            writeVertex(ring[0], cx + x * radius, cy + y * radius, uv, shade);
            writeVertex(ring[pointCount], cx + x * outerRadius, cy + y * outerRadius, uv,
                    transparentEdge);
        }
    }

    // Same construction as addCircleFilled: a fan over the solid interior plus
    // a one-pixel transparent ring that gives the silhouette its soft edge.
    // A rectangle cut by its clip keeps only the triangles that can touch it.
    auto emit = [this, &clip](uint32_t a, uint32_t b, uint32_t c) -> uint32_t
    {
        const Vec2& pa = geometry_->vertices[a].position;
        const Vec2& pb = geometry_->vertices[b].position;
        const Vec2& pc = geometry_->vertices[c].position;
        const float minX = pa.x < pb.x ? (pa.x < pc.x ? pa.x : pc.x) : (pb.x < pc.x ? pb.x : pc.x);
        const float maxX = pa.x > pb.x ? (pa.x > pc.x ? pa.x : pc.x) : (pb.x > pc.x ? pb.x : pc.x);
        const float minY = pa.y < pb.y ? (pa.y < pc.y ? pa.y : pc.y) : (pb.y < pc.y ? pb.y : pc.y);
        const float maxY = pa.y > pb.y ? (pa.y > pc.y ? pa.y : pc.y) : (pb.y > pc.y ? pb.y : pc.y);
        if (outsideClip(minX, minY, maxX, maxY, clip) || minX >= clip.x + clip.width + CullMargin ||
                minY >= clip.y + clip.height + CullMargin || maxX <= clip.x - CullMargin ||
                maxY <= clip.y - CullMargin)
            return 0u;
        geometry_->indices.push_back(static_cast<DrawIndex>(a));
        geometry_->indices.push_back(static_cast<DrawIndex>(b));
        geometry_->indices.push_back(static_cast<DrawIndex>(c));
        return 3u;
    };
    uint32_t emitted = 0u;
    if (rectContains(clip, bounds))
    {
        // Nothing to cull: every triangle, written in one go.
        writeFringedFan(allocIndices(pointCount * 9u), firstVertex, pointCount);
        emitted = pointCount * 9u;
    }
    else
        for (uint32_t i = 0; i < pointCount; ++i)
        {
            const uint32_t next = i + 1u == pointCount ? 0u : i + 1u;
            const uint32_t innerIndex = firstVertex + 1u + i;
            const uint32_t innerNext = firstVertex + 1u + next;
            const uint32_t outerIndex = firstVertex + 1u + pointCount + i;
            const uint32_t outerNext = firstVertex + 1u + pointCount + next;

            emitted += emit(firstVertex, innerIndex, innerNext);
            emitted += emit(innerIndex, outerIndex, outerNext);
            emitted += emit(innerIndex, outerNext, innerNext);
        }
    if (emitted == 0u)
    {
        geometry_->vertices.resize(firstVertex);
        return;
    }
    emitGeometry(firstIndex, emitted, clip, solidTexture_, &bounds);
}

void DrawList::addArc(const Vec2& center, float radius, float from, float to, const Color& color,
        const Rect& clip, float thickness, uint32_t segments)
{
    const Color shade = faded(color);
    if (radius <= 0.0f || thickness <= 0.0f || shade.a == 0u) return;
    // The whole circle's box: cheap, and never smaller than the arc's.
    const float reach = radius + thickness * 0.5f + 1.0f;
    const Rect bounds(center.x - reach, center.y - reach, reach * 2.0f, reach * 2.0f);
    if (rectOutsideClip(bounds, 0.0f, clip)) return;
    if (to < from)
    {
        const float swap = from;
        from = to;
        to = swap;
    }
    const float sweep = to - from;
    if (sweep <= 0.0f) return;

    if (segments == 0u)
    {
        // Enough that the chord error stays well under a pixel: the sagitta of
        // one segment is r*(1-cos(step/2)), so tie the count to both the arc
        // length and its angle.
        const float lengthSegments = radius * sweep * 0.5f;
        segments = static_cast<uint32_t>(lengthSegments) + 6u;
    }
    if (segments < 3u) segments = 3u;
    if (segments > 256u) segments = 256u;

    const float half = thickness * 0.5f;
    const float fringe = 1.0f;
    // A band thinner than a pixel keeps a one-pixel core and loses opacity
    // instead, the same rule addLine uses for hairlines.
    float coreHalf = half;
    Color coreColor = shade;
    if (thickness < 1.0f)
    {
        coreHalf = 0.5f;
        coreColor.a = static_cast<uint8_t>(static_cast<float>(shade.a) * thickness + 0.5f);
    }
    const Color transparentEdge(coreColor.r, coreColor.g, coreColor.b, 0u);

    const uint32_t firstVertex = static_cast<uint32_t>(geometry_->vertices.size());
    const uint32_t firstIndex = static_cast<uint32_t>(geometry_->indices.size());
    const Vec2 uv = solidUv_;
    const uint32_t ringPoints = segments + 1u;

    // Four concentric rings: outer fringe, outer core, inner core, inner
    // fringe. Every ring shares the same angles, so the strips between them
    // have no joints at all.
    for (uint32_t ring = 0; ring < 4u; ++ring)
    {
        float offset = 0.0f;
        Color ringColor = coreColor;
        switch (ring)
        {
            case 0:
                offset = coreHalf + fringe;
                ringColor = transparentEdge;
                break;
            case 1:
                offset = coreHalf;
                break;
            case 2:
                offset = -coreHalf;
                break;
            default:
                offset = -(coreHalf + fringe);
                ringColor = transparentEdge;
                break;
        }
        float ringRadius = radius + offset;
        if (ringRadius < 0.0f) ringRadius = 0.0f;
        for (uint32_t i = 0; i < ringPoints; ++i)
        {
            const float angle = from + sweep * static_cast<float>(i) / static_cast<float>(segments);
            geometry_->vertices.emplace_back(
                    Vec2(center.x + cosf(angle) * ringRadius, center.y + sinf(angle) * ringRadius),
                    uv, ringColor);
        }
    }

    for (uint32_t strip = 0; strip < 3u; ++strip)
    {
        const uint32_t outerBase = firstVertex + strip * ringPoints;
        const uint32_t innerBase = outerBase + ringPoints;
        for (uint32_t i = 0; i + 1u < ringPoints; ++i)
        {
            geometry_->indices.push_back(outerBase + i);
            geometry_->indices.push_back(outerBase + i + 1u);
            geometry_->indices.push_back(innerBase + i + 1u);
            geometry_->indices.push_back(outerBase + i);
            geometry_->indices.push_back(innerBase + i + 1u);
            geometry_->indices.push_back(innerBase + i);
        }
    }
    emitGeometry(firstIndex, segments * 18u, clip, solidTexture_, &bounds);
}

void DrawList::addPolyline(Span<const Vec2> points, const Color& color, const Rect& clip,
        float thickness)
{
    const Color shade = faded(color);
    if (points.size() < 2u || thickness <= 0.0f || shade.a == 0u) return;

    float minX = points[0].x, minY = points[0].y, maxX = points[0].x, maxY = points[0].y;
    for (Span<const Vec2>::size_type i = 1u; i < points.size(); ++i)
    {
        minX = points[i].x < minX ? points[i].x : minX;
        minY = points[i].y < minY ? points[i].y : minY;
        maxX = points[i].x > maxX ? points[i].x : maxX;
        maxY = points[i].y > maxY ? points[i].y : maxY;
    }
    const float half = thickness * 0.5f;
    const float fringe = 1.0f;
    const float reach = half + fringe;
    const Rect bounds(minX - reach, minY - reach, (maxX - minX) + reach * 2.0f,
            (maxY - minY) + reach * 2.0f);
    if (rectOutsideClip(bounds, 0.0f, clip)) return;

    // A band thinner than a pixel keeps a one-pixel core and loses opacity
    // instead, the same rule addLine uses for hairlines.
    float coreHalf = half;
    Color coreColor = shade;
    if (thickness < 1.0f)
    {
        coreHalf = 0.5f;
        coreColor.a = static_cast<uint8_t>(static_cast<float>(shade.a) * thickness + 0.5f);
    }
    const Color transparentEdge(coreColor.r, coreColor.g, coreColor.b, 0u);

    const uint32_t pointCount = static_cast<uint32_t>(points.size());
    const uint32_t firstVertex = static_cast<uint32_t>(geometry_->vertices.size());
    const uint32_t firstIndex = static_cast<uint32_t>(geometry_->indices.size());
    const Vec2 uv = solidUv_;

    // Per point: the outer fringe, the two edges of the core and the inner
    // fringe, in that order (point i owns vertices i*4 .. i*4+3). The normal of a
    // point is the sum of the normals of the segments it joins - a mitre - which
    // is what fills the corner without a joint for the alpha to double up in. A
    // zero-length segment keeps the previous direction; a point with no direction
    // at all (a series of identical samples) collapses into four coincident
    // vertices, which draw nothing and cost nothing on the GPU.
    DrawVertex* v = geometry_->vertices.append_uninitialized(pointCount * 4u);
    Vec2 previousNormal(0.0f, 0.0f);
    for (uint32_t i = 0u; i < pointCount; ++i)
    {
        const Vec2 current = points[i];
        Vec2 normal = previousNormal;
        if (i + 1u < pointCount)
        {
            const Vec2 next = points[i + 1u];
            const float dx = next.x - current.x;
            const float dy = next.y - current.y;
            const float lengthSquared = dx * dx + dy * dy;
            if (lengthSquared > 0.0f)
            {
                const float inverse = 1.0f / sqrtf(lengthSquared);
                const Vec2 forward(-dy * inverse, dx * inverse);
                if (i == 0u) normal = forward;
                else
                {
                    // A média das duas normais tem de ser normalizada: sem isso a
                    // fita ficava com o dobro da espessura em cada nó (o
                    // comprimento da soma é 2cos(θ/2)), e num canto fechado
                    // esticava até virar um pico. Abaixo de |soma| = 0.5 (mais de
                    // ~151 graus) fica-se com a direcção do segmento atual, que é
                    // o bisel do canto.
                    const Vec2 sum(previousNormal.x + forward.x, previousNormal.y + forward.y);
                    const float sumLengthSquared = sum.x * sum.x + sum.y * sum.y;
                    if (sumLengthSquared > 0.25f)
                    {
                        const float inverse = 1.0f / sqrtf(sumLengthSquared);
                        normal = Vec2(sum.x * inverse, sum.y * inverse);
                    }
                    else
                        normal = forward;
                }
            }
        }
        previousNormal = normal;

        const float outerX = normal.x * reach;
        const float outerY = normal.y * reach;
        const float innerX = normal.x * coreHalf;
        const float innerY = normal.y * coreHalf;
        writeVertex(v[0], current.x + outerX, current.y + outerY, uv, transparentEdge);
        writeVertex(v[1], current.x + innerX, current.y + innerY, uv, coreColor);
        writeVertex(v[2], current.x - innerX, current.y - innerY, uv, coreColor);
        writeVertex(v[3], current.x - outerX, current.y - outerY, uv, transparentEdge);
        v += 4;
    }

    const uint32_t indexCount = (pointCount - 1u) * 18u;
    DrawIndex* out = allocIndices(indexCount);
    for (uint32_t i = 0u; i + 1u < pointCount; ++i)
    {
        const uint32_t outer = firstVertex + i * 4u;
        const uint32_t inner = outer + 4u;
        for (uint32_t strip = 0u; strip < 3u; ++strip)
        {
            out[0] = static_cast<DrawIndex>(outer + strip);
            out[1] = static_cast<DrawIndex>(inner + strip);
            out[2] = static_cast<DrawIndex>(inner + strip + 1u);
            out[3] = static_cast<DrawIndex>(outer + strip);
            out[4] = static_cast<DrawIndex>(inner + strip + 1u);
            out[5] = static_cast<DrawIndex>(outer + strip + 1u);
            out += 6;
        }
    }
    emitGeometry(firstIndex, indexCount, clip, solidTexture_, &bounds);
}

void DrawList::addRectFilledBatch(Span<const Rect> rects, const Color& color, const Rect& clip)
{
    const Color shade = faded(color);
    if (rects.size() == 0u || shade.a == 0u) return;
    if (!(clip.width > 0.0f) || !(clip.height > 0.0f)) return;

    // Two passes: the first finds what is visible and the box of what will be
    // written, the second writes. One index reservation and one bounding box for
    // the whole run instead of one per rectangle.
    uint32_t visible = 0u;
    float minX = 0.0f, minY = 0.0f, maxX = 0.0f, maxY = 0.0f;
    for (Span<const Rect>::size_type i = 0u; i < rects.size(); ++i)
    {
        const Rect& rect = rects[i];
        if (rect.width <= 0.0f || rect.height <= 0.0f || rectOutsideClip(rect, 0.0f, clip))
            continue;
        const float right = rect.x + rect.width;
        const float bottom = rect.y + rect.height;
        minX = visible == 0u || rect.x < minX ? rect.x : minX;
        minY = visible == 0u || rect.y < minY ? rect.y : minY;
        maxX = visible == 0u || right > maxX ? right : maxX;
        maxY = visible == 0u || bottom > maxY ? bottom : maxY;
        ++visible;
    }
    if (visible == 0u) return;
    const Rect bounds(minX, minY, maxX - minX, maxY - minY);

    const uint32_t firstVertex = static_cast<uint32_t>(geometry_->vertices.size());
    const uint32_t firstIndex = static_cast<uint32_t>(geometry_->indices.size());
    const Vec2 uv = solidUv_;
    DrawIndex* out = allocIndices(visible * 6u);
    DrawVertex* v = geometry_->vertices.append_uninitialized(visible * 4u);

    uint32_t written = 0u;
    for (Span<const Rect>::size_type i = 0u; i < rects.size(); ++i)
    {
        const Rect& rect = rects[i];
        if (rect.width <= 0.0f || rect.height <= 0.0f || rectOutsideClip(rect, 0.0f, clip))
            continue;
        const uint32_t vertex = firstVertex + written * 4u;
        const float right = rect.x + rect.width;
        const float bottom = rect.y + rect.height;
        writeVertex(v[0], rect.x, rect.y, uv, shade);
        writeVertex(v[1], right, rect.y, uv, shade);
        writeVertex(v[2], right, bottom, uv, shade);
        writeVertex(v[3], rect.x, bottom, uv, shade);
        v += 4;
        out[0] = static_cast<DrawIndex>(vertex);
        out[1] = static_cast<DrawIndex>(vertex + 1u);
        out[2] = static_cast<DrawIndex>(vertex + 2u);
        out[3] = static_cast<DrawIndex>(vertex);
        out[4] = static_cast<DrawIndex>(vertex + 2u);
        out[5] = static_cast<DrawIndex>(vertex + 3u);
        out += 6;
        ++written;
    }
    emitGeometry(firstIndex, written * 6u, clip, solidTexture_, &bounds);
}

void DrawList::addRectRounded(const Rect& rect, float radius, const Color& color, const Rect& clip,
        float thickness, uint32_t cornerSegments)
{
    if (rect.width <= 0.0f || rect.height <= 0.0f || color.a == 0u || thickness <= 0.0f) return;
    if (rectOutsideClip(rect, (thickness > 1.0f ? thickness : 1.0f) * 0.5f + 1.0f, clip)) return;

    const float maxRadius = (rect.width < rect.height ? rect.width : rect.height) * 0.5f;
    if (radius > maxRadius) radius = maxRadius;
    if (radius <= 0.0f)
    {
        addRect(rect, color, clip, thickness);
        return;
    }

    const Color shade = faded(color);
    if (shade.a == 0u) return;
    const uint32_t segments = roundedCornerSegments(radius, cornerSegments);
    const UnitArc arc(segments);
    const CornerCentres centres(rect, radius);

    const float left = rect.x, top = rect.y;
    const float right = rect.x + rect.width, bottom = rect.y + rect.height;
    const float half = thickness * 0.5f;
    // Same profile as addLine: whole thicknesses give crisp sides, others a fringe.
    const bool crisp = thickness >= 1.0f && thickness < 16384.0f &&
                       thickness == floorf(thickness);
    float inner = crisp ? half - 0.5f : half;
    const float outer = crisp ? half + 0.5f : (half > 0.5f ? half : 0.5f) + 1.0f;
    Color core = shade;
    if (thickness < 1.0f)
    {
        inner = 0.5f;
        core.a = static_cast<uint8_t>(static_cast<float>(shade.a) * thickness + 0.5f);
    }
    const Color edge(core.r, core.g, core.b, 0u);

    // A crisp line lands on whole pixels, never on a tie a GPU breaks its own way.
    float shiftX[2] = { 0.0f, 0.0f }, shiftY[2] = { 0.0f, 0.0f };
    if (crisp)
    {
        shiftX[0] = ceilf(left - half - 0.5f) - (left - half);
        shiftX[1] = ceilf(right - half - 0.5f) - (right - half);
        shiftY[0] = ceilf(top - half - 0.5f) - (top - half);
        shiftY[1] = ceilf(bottom - half - 0.5f) - (bottom - half);
    }

    const uint32_t perCorner = segments + 1u;
    const uint32_t firstVertex = static_cast<uint32_t>(geometry_->vertices.size());
    const uint32_t firstIndex = static_cast<uint32_t>(geometry_->indices.size());
    // The inner edges stop at the centre of the arc when the line is wider than it.
    const float nearCore = radius > inner ? radius - inner : 0.0f;
    const float nearEdge = radius > outer ? radius - outer : 0.0f;
    const float reach[4] = { radius + outer, radius + inner, nearCore, nearEdge };
    DrawVertex* v = geometry_->vertices.append_uninitialized(4u * perCorner * 4u);
    for (uint32_t corner = 0u; corner < 4u; ++corner)
    {
        const float x = centres.x[corner] + shiftX[corner == 0u || corner == 3u ? 1 : 0];
        const float y = centres.y[corner] + shiftY[corner < 2u ? 1 : 0];
        const Vec2* unit = arc.points + corner * arc.quarter;
        for (uint32_t i = 0u; i < perCorner; ++i, unit += arc.stride, v += 4)
            for (uint32_t ring = 0u; ring < 4u; ++ring)
                writeVertex(v[ring], x + unit->x * reach[ring], y + unit->y * reach[ring],
                        solidUv_, ring == 1u || ring == 2u ? core : edge);
    }

    const uint32_t indexCount = 4u * segments * 18u;
    DrawIndex* out = allocIndices(indexCount);
    for (uint32_t corner = 0u; corner < 4u; ++corner)
        for (uint32_t i = 0u; i < segments; ++i)
        {
            const uint32_t from = firstVertex + (corner * perCorner + i) * 4u;
            for (uint32_t strip = 0u; strip < 3u; ++strip, out += 6)
            {
                out[0] = static_cast<DrawIndex>(from + strip);
                out[1] = static_cast<DrawIndex>(from + strip + 4u);
                out[2] = static_cast<DrawIndex>(from + strip + 5u);
                out[3] = static_cast<DrawIndex>(from + strip);
                out[4] = static_cast<DrawIndex>(from + strip + 5u);
                out[5] = static_cast<DrawIndex>(from + strip + 1u);
            }
        }
    const Rect bounds(left - outer - 0.5f, top - outer - 0.5f, rect.width + outer * 2.0f + 1.0f,
            rect.height + outer * 2.0f + 1.0f);
    emitGeometry(firstIndex, indexCount, clip, solidTexture_, &bounds);

    // The sides start where the corners end.
    const float x0 = left + radius + shiftX[0], x1 = right - radius + shiftX[1];
    const float y0 = top + radius + shiftY[0], y1 = bottom - radius + shiftY[1];
    if (x1 > x0)
    {
        const float y = top + shiftY[0], low = bottom + shiftY[1];
        addLine(Vec2(x0, y), Vec2(x1, y), color, clip, thickness);
        addLine(Vec2(x1, low), Vec2(x0, low), color, clip, thickness);
    }
    if (y1 > y0)
    {
        const float x = left + shiftX[0], far = right + shiftX[1];
        addLine(Vec2(far, y0), Vec2(far, y1), color, clip, thickness);
        addLine(Vec2(x, y1), Vec2(x, y0), color, clip, thickness);
    }
}

void DrawList::addPolygonFilled(Span<const Vec2> points, const Color& color, const Rect& clip)
{
    const Color shade = faded(color);
    if (points.size() < 3u || shade.a == 0u) return;
    float minX = points[0].x, minY = points[0].y, maxX = points[0].x, maxY = points[0].y;
    for (Span<const Vec2>::size_type i = 1; i < points.size(); ++i)
    {
        minX = points[i].x < minX ? points[i].x : minX;
        minY = points[i].y < minY ? points[i].y : minY;
        maxX = points[i].x > maxX ? points[i].x : maxX;
        maxY = points[i].y > maxY ? points[i].y : maxY;
    }
    const Rect bounds(minX - 1.0f, minY - 1.0f, maxX - minX + 2.0f, maxY - minY + 2.0f);
    if (rectOutsideClip(bounds, 0.0f, clip)) return;

    float signedArea = 0.0f;
    for (Span<const Vec2>::size_type i = 0; i < points.size(); ++i)
    {
        const Vec2& current = points[i];
        const Vec2& next = points[(i + 1u) % points.size()];
        signedArea += current.x * next.y - current.y * next.x;
    }
    if (signedArea == 0.0f) return;

    if (points.size() == 3u)
    {
        const uint32_t vertex = static_cast<uint32_t>(geometry_->vertices.size());
        const uint32_t index = static_cast<uint32_t>(geometry_->indices.size());
        DrawVertex* v = geometry_->vertices.append_uninitialized(3u);
        DrawIndex* out = allocIndices(3u);
        for (uint32_t i = 0u; i < 3u; ++i)
        {
            writeVertex(v[i], points[i].x, points[i].y, solidUv_, shade);
            out[i] = vertex + i;
        }
        emitGeometry(index, 3u, clip, solidTexture_, &bounds);
        return;
    }

    ct::Vector<uint32_t> remaining;
    ct::Vector<DrawIndex> triangleIndices;
    remaining.reserve(points.size());
    triangleIndices.reserve((points.size() - 2u) * 3u);
    for (Span<const Vec2>::size_type i = 0; i < points.size(); ++i)
        remaining.push_back(static_cast<uint32_t>(i));

    const bool clockwise = signedArea < 0.0f;
    while (remaining.size() > 3u)
    {
        bool removedEar = false;
        for (ct::Vector<uint32_t>::size_type i = 0; i < remaining.size(); ++i)
        {
            const uint32_t previous = remaining[(i + remaining.size() - 1u) % remaining.size()];
            const uint32_t current = remaining[i];
            const uint32_t next = remaining[(i + 1u) % remaining.size()];
            const float turn = cross(points[previous], points[current], points[next]);
            if ((clockwise && turn >= 0.0f) || (!clockwise && turn <= 0.0f)) continue;

            bool containsPoint = false;
            for (ct::Vector<uint32_t>::size_type other = 0; other < remaining.size(); ++other)
            {
                const uint32_t candidate = remaining[other];
                if (candidate != previous && candidate != current && candidate != next &&
                        pointInTriangle(points[candidate], points[previous], points[current],
                                points[next]))
                {
                    containsPoint = true;
                    break;
                }
            }
            if (containsPoint) continue;

            triangleIndices.push_back(previous);
            triangleIndices.push_back(current);
            triangleIndices.push_back(next);
            remaining.erase(remaining.begin() + i);
            removedEar = true;
            break;
        }
        if (!removedEar) return;
    }

    triangleIndices.push_back(remaining[0]);
    triangleIndices.push_back(remaining[1]);
    triangleIndices.push_back(remaining[2]);

    const uint32_t firstVertex = static_cast<uint32_t>(geometry_->vertices.size());
    const uint32_t firstIndex = static_cast<uint32_t>(geometry_->indices.size());
    const Vec2 uv = solidUv_;
    for (Span<const Vec2>::size_type i = 0; i < points.size(); ++i)
        geometry_->vertices.emplace_back(points[i], uv, shade);
    for (ct::Vector<DrawIndex>::size_type i = 0; i < triangleIndices.size(); ++i)
        geometry_->indices.push_back(firstVertex + triangleIndices[i]);
    emitGeometry(firstIndex, static_cast<uint32_t>(triangleIndices.size()), clip, solidTexture_,
            &bounds);
}

void DrawList::addText(StringView text, const Vec2& position, FontId font, float logicalSize,
        const Color& color, const Rect& clip)
{
    // The backend shapes this text, so its width and line count are unknown
    // here: only cull what certainly starts past the clip's right or bottom
    // edge (text runs right and down from position).
    if (!(clip.width > 0.0f) || !(clip.height > 0.0f) ||
            position.x > clip.x + clip.width + CullMargin ||
            position.y > clip.y + clip.height + CullMargin)
        return;
    const uint32_t offset = static_cast<uint32_t>(geometry_->textBytes.size());
    for (StringView::size_type i = 0; i < text.size(); ++i) geometry_->textBytes.push_back(text[i]);

    TextCommand command;
    command.clip = clip;
    command.position = position;
    command.font = font;
    command.logicalSize = logicalSize;
    command.color = faded(color);
    command.textOffset = offset;
    command.textSize = static_cast<uint32_t>(text.size());
    commands_.push_back(DrawCommand(command));
}

DrawData DrawList::data(const Vec2& displaySize, float dpiScale) const
{
    DrawData result;
    result.displaySize = displaySize;
    result.dpiScale = dpiScale;
    result.vertices = Span<const DrawVertex>(geometry_->vertices);
    result.indices = Span<const DrawIndex>(geometry_->indices);
    result.textBytes = Span<const char>(geometry_->textBytes);
    result.commands = Span<const DrawCommand>(commands_);
    return result;
}

} // namespace ig
