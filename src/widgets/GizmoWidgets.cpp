#include "GizmoWidgets.hpp"
#include "pch.hpp"
#include <cmath>
#include <cstring>

using ig::retained::clamp;
// Screen-space 2D alias — avoids Widget::Vec2f ambiguity inside member methods
using Pt2 = ig::retained::Vec2f;

static constexpr float kPi = 3.14159265f;

// ─────────────────────────────────────────────────────────────────────────────
//  Shared 2D drawing helpers (static file-scope)
// ─────────────────────────────────────────────────────────────────────────────

static Mat4f inv4x4(const Mat4f& m)
{
    const float* d = m.data;
    float t[16];
    t[0] = d[5] * d[10] * d[15] - d[5] * d[11] * d[14] - d[9] * d[6] * d[15] + d[9] * d[7] * d[14] +
           d[13] * d[6] * d[11] - d[13] * d[7] * d[10];
    t[4] = -d[4] * d[10] * d[15] + d[4] * d[11] * d[14] + d[8] * d[6] * d[15] -
           d[8] * d[7] * d[14] - d[12] * d[6] * d[11] + d[12] * d[7] * d[10];
    t[8] = d[4] * d[9] * d[15] - d[4] * d[11] * d[13] - d[8] * d[5] * d[15] + d[8] * d[7] * d[13] +
           d[12] * d[5] * d[11] - d[12] * d[7] * d[9];
    t[12] = -d[4] * d[9] * d[14] + d[4] * d[10] * d[13] + d[8] * d[5] * d[14] -
            d[8] * d[6] * d[13] - d[12] * d[5] * d[10] + d[12] * d[6] * d[9];
    t[1] = -d[1] * d[10] * d[15] + d[1] * d[11] * d[14] + d[9] * d[2] * d[15] -
           d[9] * d[3] * d[14] - d[13] * d[2] * d[11] + d[13] * d[3] * d[10];
    t[5] = d[0] * d[10] * d[15] - d[0] * d[11] * d[14] - d[8] * d[2] * d[15] + d[8] * d[3] * d[14] +
           d[12] * d[2] * d[11] - d[12] * d[3] * d[10];
    t[9] = -d[0] * d[9] * d[15] + d[0] * d[11] * d[13] + d[8] * d[1] * d[15] - d[8] * d[3] * d[13] -
           d[12] * d[1] * d[11] + d[12] * d[3] * d[9];
    t[13] = d[0] * d[9] * d[14] - d[0] * d[10] * d[13] - d[8] * d[1] * d[14] + d[8] * d[2] * d[13] +
            d[12] * d[1] * d[10] - d[12] * d[2] * d[9];
    t[2] = d[1] * d[6] * d[15] - d[1] * d[7] * d[14] - d[5] * d[2] * d[15] + d[5] * d[3] * d[14] +
           d[13] * d[2] * d[7] - d[13] * d[3] * d[6];
    t[6] = -d[0] * d[6] * d[15] + d[0] * d[7] * d[14] + d[4] * d[2] * d[15] - d[4] * d[3] * d[14] -
           d[12] * d[2] * d[7] + d[12] * d[3] * d[6];
    t[10] = d[0] * d[5] * d[15] - d[0] * d[7] * d[13] - d[4] * d[1] * d[15] + d[4] * d[3] * d[13] +
            d[12] * d[1] * d[7] - d[12] * d[3] * d[5];
    t[14] = -d[0] * d[5] * d[14] + d[0] * d[6] * d[13] + d[4] * d[1] * d[14] - d[4] * d[2] * d[13] -
            d[12] * d[1] * d[6] + d[12] * d[2] * d[5];
    t[3] = -d[1] * d[6] * d[11] + d[1] * d[7] * d[10] + d[5] * d[2] * d[11] - d[5] * d[3] * d[10] -
           d[9] * d[2] * d[7] + d[9] * d[3] * d[6];
    t[7] = d[0] * d[6] * d[11] - d[0] * d[7] * d[10] - d[4] * d[2] * d[11] + d[4] * d[3] * d[10] +
           d[8] * d[2] * d[7] - d[8] * d[3] * d[6];
    t[11] = -d[0] * d[5] * d[11] + d[0] * d[7] * d[9] + d[4] * d[1] * d[11] - d[4] * d[3] * d[9] -
            d[8] * d[1] * d[7] + d[8] * d[3] * d[5];
    t[15] = d[0] * d[5] * d[10] - d[0] * d[6] * d[9] - d[4] * d[1] * d[10] + d[4] * d[2] * d[9] +
            d[8] * d[1] * d[6] - d[8] * d[2] * d[5];
    float det = d[0] * t[0] + d[1] * t[4] + d[2] * t[8] + d[3] * t[12];
    if (std::fabs(det) < 1e-12f) return Mat4f{};
    float inv = 1.0f / det;
    Mat4f out;
    for (int i = 0; i < 16; ++i) out.data[i] = t[i] * inv;
    return out;
}

// An angle told in (-180, 180] as the one of its turns nearest to `previous`: a drag that goes through the half turn
// goes on instead of jumping back a whole turn.
static float continueTurn(float degrees, float previous)
{
    return degrees + 360.0f * roundf((previous - degrees) / 360.0f);
}

static void thickLine(PaintContext& ctx, float x0, float y0, float x1, float y1, float thickness,
        const Color& c)
{
    float dx = x1 - x0, dy = y1 - y0;
    float len = std::sqrt(dx * dx + dy * dy);
    if (len < 0.5f) return;
    float nx = -dy / len * thickness * 0.5f;
    float ny = dx / len * thickness * 0.5f;

    ctx.fill.SetColor(c.r, c.g, c.b, c.a);
    ctx.fillTriangle(x0 + nx, y0 + ny, x0 - nx, y0 - ny, x1 - nx, y1 - ny);
    ctx.fillTriangle(x0 + nx, y0 + ny, x1 - nx, y1 - ny, x1 + nx, y1 + ny);
}

// ═════════════════════════════════════════════════════════════════════════════
//  Gizmo2D
// ═════════════════════════════════════════════════════════════════════════════

Gizmo2D::Gizmo2D()
{
    setSize(0, 0);
}

void Gizmo2D::layout()
{
    if (parent_)
    {
        rect_.x = 0;
        rect_.y = 0;
        rect_.w = parent_->rect().w;
        rect_.h = parent_->rect().h;
    }
}

void Gizmo2D::toGizmoSpace(float mx, float my, float& gx, float& gy) const
{
    Rect pAbs = parent_ ? parent_->absoluteRect() : Rect{ 0, 0, 0, 0 };
    float lx = mx - pAbs.x - posX_;
    float ly = my - pAbs.y - posY_;

    if (rotation_ != 0.0f)
    {
        float rad = -rotation_ * kPi / 180.0f;
        float cs = std::cos(rad), sn = std::sin(rad);
        gx = lx * cs - ly * sn;
        gy = lx * sn + ly * cs;
    }
    else
    {
        gx = lx;
        gy = ly;
    }
}

GizmoAxis Gizmo2D::hitTest(float mx, float my) const
{
    float gx, gy;
    toGizmoSpace(mx, my, gx, gy);

    float hs = handleSize_;
    float al = axisLen_;

    if (mode_ == GizmoMode::Translate || mode_ == GizmoMode::Scale)
    {
        float cs = hs * 1.5f;
        if (gx >= -cs && gx <= cs && gy >= -cs && gy <= cs) return GizmoAxis::XY;
        if (gx > cs && gx <= al + hs && std::fabs(gy) <= hs) return GizmoAxis::X;
        if (gy < -cs && gy >= -(al + hs) && std::fabs(gx) <= hs) return GizmoAxis::Y;
    }
    else if (mode_ == GizmoMode::Rotate)
    {
        float dist = std::sqrt(gx * gx + gy * gy);
        float ringR = axisLen_ * 0.8f;
        if (std::fabs(dist - ringR) <= hs) return GizmoAxis::XY;
    }

    return GizmoAxis::None;
}

float Gizmo2D::snap(float val, float grid) const
{
    if (grid <= 0) return val;
    return std::round(val / grid) * grid;
}

void Gizmo2D::onMousePress(MouseEvent& e)
{
    if (e.button != 0) return;
    GizmoAxis hit = hitTest(e.x, e.y);
    if (hit == GizmoAxis::None) return;

    dragging_ = true;
    activeAxis_ = hit;
    dragStartX_ = e.x;
    dragStartY_ = e.y;
    dragStartAngle_ = rotation_;
    dragMovedX_ = dragMovedY_ = dragTurn_ = 0.0f;
    dragStartScaleX_ = scaleX_;
    dragStartScaleY_ = scaleY_;
    e.consumed = true;
    onDragStart.emit();
}

void Gizmo2D::onMouseRelease(MouseEvent& e)
{
    if (!dragging_) return;
    dragging_ = false;
    activeAxis_ = GizmoAxis::None;
    e.consumed = true;
    onDragEnd.emit();
}

void Gizmo2D::onMouseMove(MouseEvent& e)
{
    if (!dragging_)
    {
        hoverAxis_ = hitTest(e.x, e.y);
        return;
    }

    e.consumed = true;
    float dx = e.x - dragStartX_;
    float dy = e.y - dragStartY_;

    if (mode_ == GizmoMode::Translate)
    {
        float tx = 0, ty = 0;
        if (activeAxis_ == GizmoAxis::X || activeAxis_ == GizmoAxis::XY) tx = dx;
        if (activeAxis_ == GizmoAxis::Y || activeAxis_ == GizmoAxis::XY) ty = dy;
        if (snapTranslate_ > 0)
        {
            tx = snap(tx, snapTranslate_);
            ty = snap(ty, snapTranslate_);
        }
        // The snap is of the whole drag, not of the step since the last event (a slow drag would never leave its place);
        // what is told is the part that is new.
        const float movedX = tx, movedY = ty;
        tx -= dragMovedX_;
        ty -= dragMovedY_;
        dragMovedX_ = movedX;
        dragMovedY_ = movedY;
        posX_ += tx;
        posY_ += ty;
        onTranslate.emit(tx, ty);
    }
    else if (mode_ == GizmoMode::Rotate)
    {
        Rect pAbs = parent_ ? parent_->absoluteRect() : Rect{ 0, 0, 0, 0 };
        float cx = pAbs.x + posX_;
        float cy = pAbs.y + posY_;
        float a1 = std::atan2(dragStartY_ - cy, dragStartX_ - cx);
        float a2 = std::atan2(e.y - cy, e.x - cx);
        float da = dragTurn_ = continueTurn((a2 - a1) * 180.0f / kPi, dragTurn_);
        if (snapRotate_ > 0) da = snap(da, snapRotate_);
        rotation_ = dragStartAngle_ + da;
        onRotate.emit(rotation_);
    }
    else if (mode_ == GizmoMode::Scale)
    {
        float fx = 1.0f, fy = 1.0f;
        if (activeAxis_ == GizmoAxis::XY)
        {
            float uniform = 1.0f + (dx - dy) * 0.01f;
            fx = fy = uniform;
        }
        else
        {
            if (activeAxis_ == GizmoAxis::X) fx = 1.0f + dx * 0.01f;
            if (activeAxis_ == GizmoAxis::Y) fy = 1.0f + (-dy) * 0.01f;
        }
        if (snapScale_ > 0)
        {
            fx = snap(fx, snapScale_);
            fy = snap(fy, snapScale_);
        }
        scaleX_ = dragStartScaleX_ * fx;
        scaleY_ = dragStartScaleY_ * fy;
        onScale.emit(scaleX_, scaleY_);
    }
}

void Gizmo2D::paint(PaintContext& ctx)
{
    if (!visible_) return;

    Rect pAbs = parent_ ? parent_->absoluteRect() : Rect{ 0, 0, 0, 0 };
    float cx = pAbs.x + posX_;
    float cy = pAbs.y + posY_;

    switch (mode_)
    {
        case GizmoMode::Translate:
            paintTranslate(ctx, cx, cy);
            break;
        case GizmoMode::Rotate:
            paintRotate(ctx, cx, cy);
            break;
        case GizmoMode::Scale:
            paintScale(ctx, cx, cy);
            break;
    }

    // Info text with shadow
    char buf[64];
    if (mode_ == GizmoMode::Translate) numtext::cformat(buf, sizeof(buf), "%.0f, %.0f", posX_, posY_);
    else if (mode_ == GizmoMode::Rotate)
        numtext::cformat(buf, sizeof(buf), "%.1f\xC2\xB0", rotation_);
    else
        numtext::cformat(buf, sizeof(buf), "%.2f, %.2f", scaleX_, scaleY_);

    ctx.font.SetFontSize(11.0f);
    ctx.font.SetBatch(&ctx.text);
    float ty = cy + 16.0f + ctx.font.GetAscender();
    ctx.font.SetColor(Color(0, 0, 0, 180));
    ctx.font.Print(buf, cx + 17.0f, ty);
    ctx.font.SetColor(Color(220, 220, 225, 230));
    ctx.font.Print(buf, cx + 16.0f, ty);
}

void Gizmo2D::paintTranslate(PaintContext& ctx, float cx, float cy)
{
    float al = axisLen_;
    float rad = rotation_ * kPi / 180.0f;
    float cs = std::cos(rad), sn = std::sin(rad);

    // Axis directions
    float xxD = cs, xyD = sn;  // +X in rotated space
    float yxD = -sn, yyD = cs; // +Y in rotated space (screen up = -)

    float gap = al * 0.1f;
    float xsX = cx + xxD * gap, xsY = cy + xyD * gap;
    float xeX = cx + xxD * al, xeY = cy + xyD * al;
    float ysX = cx - yxD * gap, ysY = cy - yyD * gap;
    float yeX = cx - yxD * al, yeY = cy - yyD * al;

    bool hX = (hoverAxis_ == GizmoAxis::X || activeAxis_ == GizmoAxis::X);
    bool hY = (hoverAxis_ == GizmoAxis::Y || activeAxis_ == GizmoAxis::Y);
    bool hXY = (hoverAxis_ == GizmoAxis::XY || activeAxis_ == GizmoAxis::XY);

    float ahLen = 14.0f, ahW = 6.0f;

    // X axis
    Color cX = hX ? kHover : kAxisX;
    thickLine(ctx, xsX, xsY, xeX, xeY, 3.0f, cX);
    ctx.fill.SetColor(cX.r, cX.g, cX.b, cX.a);
    ctx.fillTriangle(xeX + xxD * ahLen, xeY + xyD * ahLen, xeX + xyD * ahW, xeY - xxD * ahW,
            xeX - xyD * ahW, xeY + xxD * ahW);

    // Y axis (points screen-up, i.e. negative yyD direction)
    Color cY = hY ? kHover : kAxisY;
    thickLine(ctx, ysX, ysY, yeX, yeY, 3.0f, cY);
    ctx.fill.SetColor(cY.r, cY.g, cY.b, cY.a);
    ctx.fillTriangle(yeX - yxD * ahLen, yeY - yyD * ahLen, yeX + yyD * ahW, yeY - yxD * ahW,
            yeX - yyD * ahW, yeY + yxD * ahW);

    // Center circle
    Color cC = hXY ? kHover : kCenter;
    ctx.fill.SetColor(cC.r, cC.g, cC.b, 180);
    ctx.fillCircle(cx, cy, 6.0f);
    ctx.line.SetColor(cC.r, cC.g, cC.b, cC.a);
    ctx.lineCircle(cx, cy, 6.0f);
}

void Gizmo2D::paintRotate(PaintContext& ctx, float cx, float cy)
{
    float ringR = axisLen_ * 0.8f;
    int segments = 64;
    bool hover = (hoverAxis_ == GizmoAxis::XY || activeAxis_ == GizmoAxis::XY);
    Color cR = hover ? kHover : Color(100, 160, 240, 255);

    for (int i = 0; i < segments; ++i)
    {
        float a0 = (float(i) / segments) * 2.0f * kPi;
        float a1 = (float(i + 1) / segments) * 2.0f * kPi;
        thickLine(ctx, cx + std::cos(a0) * ringR, cy + std::sin(a0) * ringR,
                cx + std::cos(a1) * ringR, cy + std::sin(a1) * ringR, 2.5f, cR);
    }

    // Pie wedge feedback during drag
    if (dragging_)
    {
        float startRad = dragStartAngle_ * kPi / 180.0f;
        float curRad = rotation_ * kPi / 180.0f;
        Color wedge(255, 128, 16, 80);
        int wedgeSegs = 32;
        float dAngle = curRad - startRad;
        for (int i = 0; i < wedgeSegs; ++i)
        {
            float a0 = startRad + dAngle * (float(i) / wedgeSegs);
            float a1 = startRad + dAngle * (float(i + 1) / wedgeSegs);
            ctx.fill.SetColor(wedge.r, wedge.g, wedge.b, wedge.a);
            ctx.fillTriangle(cx, cy, cx + std::cos(a0) * ringR, cy + std::sin(a0) * ringR,
                    cx + std::cos(a1) * ringR, cy + std::sin(a1) * ringR);
        }
        Color wol(255, 128, 16, 200);
        thickLine(ctx, cx, cy, cx + std::cos(startRad) * ringR, cy + std::sin(startRad) * ringR,
                1.5f, wol);
        thickLine(ctx, cx, cy, cx + std::cos(curRad) * ringR, cy + std::sin(curRad) * ringR, 1.5f,
                wol);
    }

    // Angle indicator
    float indRad = rotation_ * kPi / 180.0f;
    Color indic(255, 200, 60, 255);
    thickLine(ctx, cx, cy, cx + std::cos(indRad) * ringR, cy + std::sin(indRad) * ringR, 2.0f,
            indic);

    ctx.fill.SetColor(255, 200, 60, 220);
    ctx.fillCircle(cx, cy, 5.0f);
}

void Gizmo2D::paintScale(PaintContext& ctx, float cx, float cy)
{
    float al = axisLen_;
    float rad = rotation_ * kPi / 180.0f;
    float cs = std::cos(rad), sn = std::sin(rad);

    float xxD = cs, xyD = sn;
    float yxD = -sn, yyD = cs;

    float gap = al * 0.1f;
    float xsX = cx + xxD * gap, xsY = cy + xyD * gap;
    float xeX = cx + xxD * al, xeY = cy + xyD * al;
    float ysX = cx - yxD * gap, ysY = cy - yyD * gap;
    float yeX = cx - yxD * al, yeY = cy - yyD * al;

    bool hX = (hoverAxis_ == GizmoAxis::X || activeAxis_ == GizmoAxis::X);
    bool hY = (hoverAxis_ == GizmoAxis::Y || activeAxis_ == GizmoAxis::Y);
    bool hXY = (hoverAxis_ == GizmoAxis::XY || activeAxis_ == GizmoAxis::XY);

    Color cX = hX ? kHover : kAxisX;
    thickLine(ctx, xsX, xsY, xeX, xeY, 3.0f, cX);
    ctx.fill.SetColor(cX.r, cX.g, cX.b, cX.a);
    ctx.fillCircle(xeX, xeY, 5.0f);

    Color cY = hY ? kHover : kAxisY;
    thickLine(ctx, ysX, ysY, yeX, yeY, 3.0f, cY);
    ctx.fill.SetColor(cY.r, cY.g, cY.b, cY.a);
    ctx.fillCircle(yeX, yeY, 5.0f);

    Color cC = hXY ? kHover : kCenter;
    ctx.fill.SetColor(cC.r, cC.g, cC.b, 180);
    ctx.fillCircle(cx, cy, 6.0f);
    ctx.line.SetColor(cC.r, cC.g, cC.b, cC.a);
    ctx.lineCircle(cx, cy, 6.0f);
}

// ═════════════════════════════════════════════════════════════════════════════
//  Gizmo3D
// ═════════════════════════════════════════════════════════════════════════════

Gizmo3D::Gizmo3D()
{
    setSize(0, 0);
}

void Gizmo3D::layout()
{
    if (parent_)
    {
        rect_.x = 0;
        rect_.y = 0;
        rect_.w = parent_->rect().w;
        rect_.h = parent_->rect().h;
    }
}


void Gizmo3D::setViewProjection(const float* view4x4, const float* proj4x4, int vpWidth,
        int vpHeight)
{
    std::memcpy(view_.data, view4x4, 64);
    std::memcpy(proj_.data, proj4x4, 64);
    vpW_ = vpWidth;
    vpH_ = vpHeight;
}

void Gizmo3D::setTarget(const float* pos3, const float* rotDeg3, const float* scale3)
{
    targetPos_ = Vec3f(pos3[0], pos3[1], pos3[2]);
    targetRot_ = Vec3f(rotDeg3[0], rotDeg3[1], rotDeg3[2]);
    targetScale_ = Vec3f(scale3[0], scale3[1], scale3[2]);
}

// ── Projection helpers ────────────────────────────────────────────────────────

// The area the camera's viewport is laid over: the widget itself, so a gizmo
// that shares its parent with other children still projects onto its own area,
// and the viewport the application declared when it has no size yet.
Rect Gizmo3D::viewportRect() const
{
    const Rect own = absoluteRect();
    if (own.w > 0.0f && own.h > 0.0f) return own;
    return Rect{ 0, 0, static_cast<float>(vpW_), static_cast<float>(vpH_) };
}

ig::retained::Vec2f Gizmo3D::project(const Vec3f& world) const
{
    const Rect pAbs = viewportRect();

    // clip = proj * view * vec4(world, 1)
    Vec4f v4 = view_ * Vec4f(world, 1.0f);
    Vec4f clip = proj_ * v4;

    if (std::fabs(clip.w) < 1e-6f) return { -9999.0f, -9999.0f };

    float invW = 1.0f / clip.w;
    float ndcX = clip.x * invW;
    float ndcY = clip.y * invW;

    float sx = pAbs.x + (ndcX * 0.5f + 0.5f) * pAbs.w;
    float sy = pAbs.y + (1.0f - (ndcY * 0.5f + 0.5f)) * pAbs.h;
    return { sx, sy };
}

void Gizmo3D::unproject(float sx, float sy, Vec3f& rayOrig, Vec3f& rayDir) const
{
    const Rect pAbs = viewportRect();

    float ndcX = ((sx - pAbs.x) / pAbs.w) * 2.0f - 1.0f;
    float ndcY = 1.0f - ((sy - pAbs.y) / pAbs.h) * 2.0f;

    Mat4f vp = proj_ * view_;
    Mat4f invVP = inv4x4(vp);

    Vec4f near4 = invVP * Vec4f(ndcX, ndcY, -1.0f, 1.0f);
    Vec4f far4 = invVP * Vec4f(ndcX, ndcY, 1.0f, 1.0f);

    if (std::fabs(near4.w) > 1e-8f)
    {
        float iw = 1.0f / near4.w;
        near4.x *= iw;
        near4.y *= iw;
        near4.z *= iw;
    }
    if (std::fabs(far4.w) > 1e-8f)
    {
        float iw = 1.0f / far4.w;
        far4.x *= iw;
        far4.y *= iw;
        far4.z *= iw;
    }

    rayOrig = Vec3f(near4.x, near4.y, near4.z);
    Vec3f dir(far4.x - near4.x, far4.y - near4.y, far4.z - near4.z);
    rayDir = dir.normalized();
}

// Where the pointer's ray crosses the plane the ring lives in. A rotation is
// measured here rather than on the screen: the drawn ring is an ellipse, so the
// angle it sweeps across the screen is not the angle the model turns.
bool Gizmo3D::ringPointOn(float sx, float sy, const Vec3f& normal, Vec3f& local) const
{
    Vec3f rayOrigin, rayDirection;
    unproject(sx, sy, rayOrigin, rayDirection);
    const float denominator = rayDirection.dot(normal);
    if (std::fabs(denominator) < 1e-6f) return false;
    const float distance = (targetPos_ - rayOrigin).dot(normal) / denominator;
    local = rayOrigin + rayDirection * distance - targetPos_;
    return true;
}

// The signed turn from one vector to the other around `normal`: ImGuizmo's
// ComputeAngleOnPlan, with atan2 of the cross product and the dot product so two
// identical vectors give exactly no turn.
float Gizmo3D::sweptAngle(const Vec3f& normal, const Vec3f& from, const Vec3f& to)
{
    const float fromLength = from.length();
    const float toLength = to.length();
    if (fromLength < 1e-6f || toLength < 1e-6f) return 0.0f;
    const Vec3f a = from * (1.0f / fromLength);
    const Vec3f b = to * (1.0f / toLength);
    const Vec3f cross = a.cross(b);
    const float side = cross.dot(normal);
    const float angle = std::atan2(cross.length(), a.dot(b));
    return side < 0.0f ? -angle : angle;
}

float Gizmo3D::computeScale() const
{
    // Project target through view matrix to get camera-space Z
    Vec4f viewPos = view_ * Vec4f(targetPos_, 1.0f);
    float distToCam = std::fabs(viewPos.z);
    float s = distToCam * screenScale_ / static_cast<float>(vpH_);
    return std::max(s, 0.01f);
}

float Gizmo3D::snap(float val, float grid) const
{
    if (grid <= 0) return val;
    return std::round(val / grid) * grid;
}

// ── Hit testing ───────────────────────────────────────────────────────────────

GizmoAxis3D Gizmo3D::hitTest(float mx, float my) const
{
    Pt2 center = project(targetPos_);
    float scale = computeScale();
    float hitR = 12.0f;

    const Vec3f axes[3] = { { 1, 0, 0 }, { 0, 1, 0 }, { 0, 0, 1 } };
    const GizmoAxis3D axisIds[3] = { GizmoAxis3D::X, GizmoAxis3D::Y, GizmoAxis3D::Z };

    // Center — always tested first (exclusive zone)
    float cdx = mx - center.x, cdy = my - center.y;
    if (std::sqrt(cdx * cdx + cdy * cdy) < 12.0f) return GizmoAxis3D::XYZ;

    // Individual axes (point-to-segment distance)
    float bestDist = 9999.0f;
    GizmoAxis3D bestAxis = GizmoAxis3D::None;

    for (int i = 0; i < 3; ++i)
    {
        Pt2 s2 = project(targetPos_ + axes[i] * (scale * 0.1f));
        Pt2 e2 = project(targetPos_ + axes[i] * scale);

        float segX = e2.x - s2.x, segY = e2.y - s2.y;
        float segLen2 = segX * segX + segY * segY;
        if (segLen2 < 1.0f) continue;

        float dx = mx - s2.x, dy = my - s2.y;
        float t = (dx * segX + dy * segY) / segLen2;
        t = clamp(t, 0.0f, 1.0f);
        float cx = s2.x + segX * t - mx;
        float cy = s2.y + segY * t - my;
        float lineDist = std::sqrt(cx * cx + cy * cy);

        if (lineDist < hitR && lineDist < bestDist)
        {
            bestDist = lineDist;
            bestAxis = axisIds[i];
        }
    }
    if (bestAxis != GizmoAxis3D::None) return bestAxis;

    // Plane quadrants (Translate / Scale)
    if (mode_ != GizmoMode3D::Rotate)
    {
        const GizmoAxis3D planeIds[3] = { GizmoAxis3D::XY, GizmoAxis3D::XZ, GizmoAxis3D::YZ };
        const int planeAxes[3][2] = { { 0, 1 }, { 0, 2 }, { 1, 2 } };

        auto inTri = [](float px, float py, float ax, float ay, float bx, float by, float cx2,
                             float cy2) -> bool
        {
            auto sign = [](float x0, float y0, float x1, float y1, float x2, float y2)
            { return (x0 - x2) * (y1 - y2) - (x1 - x2) * (y0 - y2); };
            float d1 = sign(px, py, ax, ay, bx, by);
            float d2 = sign(px, py, bx, by, cx2, cy2);
            float d3 = sign(px, py, cx2, cy2, ax, ay);
            bool neg = (d1 < 0) || (d2 < 0) || (d3 < 0);
            bool pos = (d1 > 0) || (d2 > 0) || (d3 > 0);
            return !(neg && pos);
        };

        for (int p = 0; p < 3; ++p)
        {
            int a = planeAxes[p][0], b = planeAxes[p][1];
            Pt2 s00 = project(targetPos_ + axes[a] * (scale * 0.3f) + axes[b] * (scale * 0.3f));
            Pt2 s10 = project(targetPos_ + axes[a] * (scale * 0.6f) + axes[b] * (scale * 0.3f));
            Pt2 s11 = project(targetPos_ + axes[a] * (scale * 0.6f) + axes[b] * (scale * 0.6f));
            Pt2 s01 = project(targetPos_ + axes[a] * (scale * 0.3f) + axes[b] * (scale * 0.6f));

            if (inTri(mx, my, s00.x, s00.y, s10.x, s10.y, s11.x, s11.y) ||
                    inTri(mx, my, s00.x, s00.y, s11.x, s11.y, s01.x, s01.y))
                return planeIds[p];
        }
    }

    // Rotation rings. A ring is grabbed where the pointer's ray crosses its
    // plane rather than where the drawn ellipse happens to be: on an edge-on
    // ring the drawing is a line, and measuring against it makes the whole line
    // grabbable.
    if (mode_ == GizmoMode3D::Rotate)
    {
        float bestRingDistance = hitR;
        GizmoAxis3D bestRing = GizmoAxis3D::None;
        Vec3f rayOrigin, rayDirection;
        unproject(mx, my, rayOrigin, rayDirection);
        for (int i = 0; i < 3; ++i)
        {
            Vec3f normal = axes[i];
            const float denominator = rayDirection.dot(normal);
            if (std::fabs(denominator) < 1e-6f) continue;
            const float distance = (targetPos_ - rayOrigin).dot(normal) / denominator;
            const Vec3f local = rayOrigin + rayDirection * distance - targetPos_;
            if (local.dot(rayDirection) > 0.0f) continue; // the far half
            const float localLength = local.length();
            if (localLength < 1e-6f) continue;
            const Pt2 onRing = project(targetPos_ + local * (scale / localLength));
            const float offsetX = onRing.x - mx, offsetY = onRing.y - my;
            const float ringDistance = std::sqrt(offsetX * offsetX + offsetY * offsetY);
            if (ringDistance < bestRingDistance)
            {
                bestRingDistance = ringDistance;
                bestRing = axisIds[i];
            }
        }

        // The ring around every handle turns the target the way the screen is
        // turned: the handle a model that is not axis aligned needs, and the one
        // the eye reaches for first.
        float outerRadius = 0.0f;
        for (int i = 0; i < 3; ++i)
        {
            const Pt2 rp = project(targetPos_ + axes[i] * scale);
            const float dx = rp.x - center.x, dy = rp.y - center.y;
            const float radius = std::sqrt(dx * dx + dy * dy);
            if (radius > outerRadius) outerRadius = radius;
        }
        outerRadius *= 1.15f;
        if (outerRadius > 0.0f)
        {
            const float fromCentre = std::sqrt(
                    (mx - center.x) * (mx - center.x) + (my - center.y) * (my - center.y));
            if (std::fabs(fromCentre - outerRadius) < bestRingDistance) bestRing = GizmoAxis3D::XYZ;
        }
        return bestRing;
    }

    return GizmoAxis3D::None;
}

// ── Mouse interaction ─────────────────────────────────────────────────────────

void Gizmo3D::onMousePress(MouseEvent& e)
{
    if (e.button != 0) return;
    GizmoAxis3D hit = hitTest(e.x, e.y);
    if (hit == GizmoAxis3D::None) return;

    dragging_ = true;
    activeAxis_ = hit;
    dragStartX_ = e.x;
    dragStartY_ = e.y;
    dragStartPos_ = targetPos_;
    dragStartRot_ = targetRot_;
    dragStartScale_ = targetScale_;
    dragRingStart_ = Vec3f();
    dragTurn_ = 0.0f;
    if (mode_ == GizmoMode3D::Rotate && hit >= GizmoAxis3D::X && hit <= GizmoAxis3D::Z)
    {
        const Vec3f axes3[3] = { { 1, 0, 0 }, { 0, 1, 0 }, { 0, 0, 1 } };
        ringPointOn(e.x, e.y, axes3[static_cast<int>(hit) - static_cast<int>(GizmoAxis3D::X)],
                dragRingStart_);
    }
    e.consumed = true;
    onDragStart.emit();
}

void Gizmo3D::onMouseRelease(MouseEvent& e)
{
    if (!dragging_) return;
    dragging_ = false;
    activeAxis_ = GizmoAxis3D::None;
    e.consumed = true;
    onDragEnd.emit();
}

void Gizmo3D::onMouseMove(MouseEvent& e)
{
    if (!dragging_)
    {
        hoverAxis_ = hitTest(e.x, e.y);
        return;
    }
    e.consumed = true;

    float dx = e.x - dragStartX_;
    float dy = e.y - dragStartY_;

    Vec4f viewPos = view_ * Vec4f(targetPos_, 1.0f);
    float distToCam = std::fabs(viewPos.z);
    float pixelToWorld = distToCam / static_cast<float>(vpH_);

    if (mode_ == GizmoMode3D::Translate)
    {
        const Vec3f axes[3] = { { 1, 0, 0 }, { 0, 1, 0 }, { 0, 0, 1 } };
        Vec3f delta = {};
        Pt2 center = project(targetPos_);

        // An axis one world unit long can be shorter than a pixel in a large scene (centimetres):
        // the direction is measured on a segment about a hundred pixels long instead.
        const float probe = std::max(1e-6f, pixelToWorld * 100.0f);
        auto axisMove = [&](const Vec3f& axis)
        {
            Pt2 axEnd = project(targetPos_ + axis * probe);
            float axX = axEnd.x - center.x, axY = axEnd.y - center.y;
            float axLen = std::sqrt(axX * axX + axY * axY);
            if (axLen < 1.0f) return 0.0f;
            axX /= axLen;
            axY /= axLen;
            return (dx * axX + dy * axY) * pixelToWorld;
        };

        bool hasX = (activeAxis_ == GizmoAxis3D::X || activeAxis_ == GizmoAxis3D::XY ||
                     activeAxis_ == GizmoAxis3D::XZ || activeAxis_ == GizmoAxis3D::XYZ);
        bool hasY = (activeAxis_ == GizmoAxis3D::Y || activeAxis_ == GizmoAxis3D::XY ||
                     activeAxis_ == GizmoAxis3D::YZ || activeAxis_ == GizmoAxis3D::XYZ);
        bool hasZ = (activeAxis_ == GizmoAxis3D::Z || activeAxis_ == GizmoAxis3D::XZ ||
                     activeAxis_ == GizmoAxis3D::YZ || activeAxis_ == GizmoAxis3D::XYZ);

        if (hasX) delta.x = axisMove(axes[0]);
        if (hasY) delta.y = axisMove(axes[1]);
        if (hasZ) delta.z = axisMove(axes[2]);

        if (snapT_ > 0)
        {
            delta.x = snap(delta.x, snapT_);
            delta.y = snap(delta.y, snapT_);
            delta.z = snap(delta.z, snapT_);
        }
        targetPos_ = dragStartPos_ + delta;
        onTranslate3D.emit(delta);
    }
    else if (mode_ == GizmoMode3D::Rotate)
    {
        Pt2 center = project(targetPos_);
        float a1 = std::atan2(dragStartY_ - center.y, dragStartX_ - center.x);
        float a2 = std::atan2(e.y - center.y, e.x - center.x);
        float da = (a2 - a1) * 180.0f / kPi;
        if (activeAxis_ >= GizmoAxis3D::X && activeAxis_ <= GizmoAxis3D::Z)
        {
            // The ring's own plane decides how far it turned, so the handle
            // stays under the pointer however the ring is foreshortened.
            const Vec3f axes3[3] = { { 1, 0, 0 }, { 0, 1, 0 }, { 0, 0, 1 } };
            const Vec3f normal =
                    axes3[static_cast<int>(activeAxis_) - static_cast<int>(GizmoAxis3D::X)];
            Vec3f local;
            if (ringPointOn(e.x, e.y, normal, local))
                da = sweptAngle(normal, dragRingStart_, local) * 180.0f / kPi;
        }
        da = dragTurn_ = continueTurn(da, dragTurn_);
        if (snapR_ > 0) da = snap(da, snapR_);

        Vec3f rot = dragStartRot_;
        if (activeAxis_ == GizmoAxis3D::X) rot.x += da;
        else if (activeAxis_ == GizmoAxis3D::Y)
            rot.y += da;
        else if (activeAxis_ == GizmoAxis3D::Z)
            rot.z += da;
        else
            rot.y += da;

        targetRot_ = rot;
        onRotate3D.emit(rot);
    }
    else if (mode_ == GizmoMode3D::Scale)
    {
        Vec3f s = dragStartScale_;
        if (activeAxis_ == GizmoAxis3D::XYZ)
        {
            float uniform = 1.0f + (dx - dy) * 0.005f;
            s = s * uniform;
        }
        else
        {
            float factor = 1.0f + dx * 0.005f;
            bool hasX = (activeAxis_ == GizmoAxis3D::X || activeAxis_ == GizmoAxis3D::XY ||
                         activeAxis_ == GizmoAxis3D::XZ);
            bool hasY = (activeAxis_ == GizmoAxis3D::Y || activeAxis_ == GizmoAxis3D::XY ||
                         activeAxis_ == GizmoAxis3D::YZ);
            bool hasZ = (activeAxis_ == GizmoAxis3D::Z || activeAxis_ == GizmoAxis3D::XZ ||
                         activeAxis_ == GizmoAxis3D::YZ);
            if (hasX) s.x *= factor;
            if (hasY) s.y *= (1.0f + (-dy) * 0.005f);
            if (hasZ) s.z *= factor;
        }
        if (snapS_ > 0)
        {
            s.x = snap(s.x, snapS_);
            s.y = snap(s.y, snapS_);
            s.z = snap(s.z, snapS_);
        }
        targetScale_ = s;
        onScale3D.emit(s);
    }
}

// ── Painting ──────────────────────────────────────────────────────────────────

// The target's turn applied to a vector: euler degrees in X, then Y, then Z
// order, the order the handles write.
Vec3f Gizmo3D::rotateEuler(const Vec3f& v) const
{
    const float rx = targetRot_.x * kPi / 180.0f;
    const float ry = targetRot_.y * kPi / 180.0f;
    const float rz = targetRot_.z * kPi / 180.0f;
    float x = v.x;
    float y = v.y;
    float z = v.z;
    float turned = y * std::cos(rx) - z * std::sin(rx);
    z = y * std::sin(rx) + z * std::cos(rx);
    y = turned;
    turned = x * std::cos(ry) + z * std::sin(ry);
    z = -x * std::sin(ry) + z * std::cos(ry);
    x = turned;
    turned = x * std::cos(rz) - y * std::sin(rz);
    y = x * std::sin(rz) + y * std::cos(rz);
    x = turned;
    return Vec3f(x, y, z);
}

// The object the handles move: the corner of a unit box at (corner * halfSize),
// with the target's scale, turn and position.
Vec3f Gizmo3D::modelPoint(const Vec3f& corner, float halfSize) const
{
    return targetPos_ +
           rotateEuler(Vec3f(corner.x * halfSize * targetScale_.x,
                   corner.y * halfSize * targetScale_.y, corner.z * halfSize * targetScale_.z));
}

// The box the handles move, shaded with the faces sorted back to front: six
// opaque quads need no depth buffer. The outline follows the faces that face
// the camera only, the way a wireframe overlay hides the far edges behind the
// solid.
void Gizmo3D::paintModel(PaintContext& ctx)
{
    float scale = computeScale();

    static const float signs[8][3] = { { -1, -1, -1 }, { 1, -1, -1 }, { -1, 1, -1 }, { 1, 1, -1 },
        { -1, -1, 1 }, { 1, -1, 1 }, { -1, 1, 1 }, { 1, 1, 1 } };
    Pt2 screen[8];
    float depth[8];
    for (int corner = 0; corner < 8; ++corner)
    {
        const Vec3f world =
                modelPoint(Vec3f(signs[corner][0], signs[corner][1], signs[corner][2]), scale);
        screen[corner] = project(world);
        depth[corner] = (view_ * Vec4f(world, 1.0f)).z;
    }

    static const int faces[6][4] = { { 0, 2, 6, 4 }, { 1, 5, 7, 3 }, { 0, 4, 5, 1 }, { 2, 3, 7, 6 },
        { 0, 1, 3, 2 }, { 4, 6, 7, 5 } };
    static const float normals[6][3] = { { -1, 0, 0 }, { 1, 0, 0 }, { 0, -1, 0 }, { 0, 1, 0 },
        { 0, 0, -1 }, { 0, 0, 1 } };
    // A lamp just above the eye, so the top of the box reads brighter than its
    // sides and the faces do not all come out the same grey.
    Vec3f viewFwd(-view_.data[8], -view_.data[9], -view_.data[10]);
    Vec3f light = (-viewFwd + Vec3f(0.0f, 0.75f, 0.0f)).normalized();

    const Color base(206, 209, 216, 255);
    const Color outline(238, 150, 62, 255);
    int order[6] = { 0, 1, 2, 3, 4, 5 };
    float faceDepth[6];
    float faceLight[6];
    bool visible[6];
    for (int face = 0; face < 6; ++face)
    {
        const Vec3f normal =
                rotateEuler(Vec3f(normals[face][0], normals[face][1], normals[face][2]));
        faceDepth[face] = (depth[faces[face][0]] + depth[faces[face][1]] + depth[faces[face][2]] +
                                  depth[faces[face][3]]) *
                          0.25f;
        visible[face] = normal.dot(viewFwd) < 0.0f;
        const float lambert = normal.dot(light);
        faceLight[face] = 0.42f + 0.58f * (lambert > 0.0f ? lambert : 0.0f);
    }
    for (int index = 1; index < 6; ++index)
    {
        const int value = order[index];
        int position = index - 1;
        while (position >= 0 && faceDepth[order[position]] > faceDepth[value])
        {
            order[position + 1] = order[position];
            --position;
        }
        order[position + 1] = value;
    }
    for (int index = 0; index < 6; ++index)
    {
        const int face = order[index];
        float shade = faceLight[face] > 1.0f ? 1.0f : faceLight[face];
        ctx.fill.SetColor(static_cast<uint8_t>(static_cast<float>(base.r) * shade),
                static_cast<uint8_t>(static_cast<float>(base.g) * shade),
                static_cast<uint8_t>(static_cast<float>(base.b) * shade), 255);
        const Pt2 a = screen[faces[face][0]], b = screen[faces[face][1]];
        const Pt2 c = screen[faces[face][2]], d = screen[faces[face][3]];
        ctx.fillTriangle(a.x, a.y, b.x, b.y, c.x, c.y);
        ctx.fillTriangle(a.x, a.y, c.x, c.y, d.x, d.y);
    }
    for (int face = 0; face < 6; ++face)
    {
        if (!visible[face]) continue;
        for (int corner = 0; corner < 4; ++corner)
        {
            const Pt2 a = screen[faces[face][corner]];
            const Pt2 b = screen[faces[face][(corner + 1) % 4]];
            thickLine(ctx, a.x, a.y, b.x, b.y, 1.5f, outline);
        }
    }
}

void Gizmo3D::paint(PaintContext& ctx)
{
    if (!visible_) return;

    // The object first, then the handles on top of it: a ring has to stay
    // grabbable where the box covers it.
    if (modelVisible_) paintModel(ctx);

    switch (mode_)
    {
        case GizmoMode3D::Translate:
            paintTranslate3D(ctx);
            break;
        case GizmoMode3D::Rotate:
            paintRotate3D(ctx);
            break;
        case GizmoMode3D::Scale:
            paintScale3D(ctx);
            break;
    }

    // Info text with shadow
    Pt2 c = project(targetPos_);
    char buf[80];
    if (mode_ == GizmoMode3D::Translate)
        numtext::cformat(buf, sizeof(buf), "%.1f, %.1f, %.1f", targetPos_.x, targetPos_.y,
                targetPos_.z);
    else if (mode_ == GizmoMode3D::Rotate)
        numtext::cformat(buf, sizeof(buf), "%.1f\xC2\xB0, %.1f\xC2\xB0, %.1f\xC2\xB0", targetRot_.x,
                targetRot_.y, targetRot_.z);
    else
        numtext::cformat(buf, sizeof(buf), "%.2f, %.2f, %.2f", targetScale_.x, targetScale_.y,
                targetScale_.z);

    ctx.font.SetFontSize(11.0f);
    ctx.font.SetBatch(&ctx.text);
    float ty = c.y + 16.0f + ctx.font.GetAscender();
    ctx.font.SetColor(Color(0, 0, 0, 180));
    ctx.font.Print(buf, c.x + 17.0f, ty);
    ctx.font.SetColor(Color(220, 220, 225, 230));
    ctx.font.Print(buf, c.x + 16.0f, ty);
}

void Gizmo3D::paintTranslate3D(PaintContext& ctx)
{
    float scale = computeScale();
    Pt2 center = project(targetPos_);

    const Vec3f axes[3] = { { 1, 0, 0 }, { 0, 1, 0 }, { 0, 0, 1 } };
    const Color colors[3] = { kRed, kGreen, kBlue };
    const GizmoAxis3D axisIds[3] = { GizmoAxis3D::X, GizmoAxis3D::Y, GizmoAxis3D::Z };

    // Plane quadrants (behind axes)
    const GizmoAxis3D planeIds[3] = { GizmoAxis3D::XY, GizmoAxis3D::XZ, GizmoAxis3D::YZ };
    const int planeAxes[3][2] = { { 0, 1 }, { 0, 2 }, { 1, 2 } };
    const Color planeColors[3] = { kBlue, kGreen, kRed };

    for (int p = 0; p < 3; ++p)
    {
        int a = planeAxes[p][0], b = planeAxes[p][1];
        bool hPlane = (hoverAxis_ == planeIds[p] || activeAxis_ == planeIds[p]);

        Pt2 s00 = project(targetPos_ + axes[a] * (scale * 0.3f) + axes[b] * (scale * 0.3f));
        Pt2 s10 = project(targetPos_ + axes[a] * (scale * 0.6f) + axes[b] * (scale * 0.3f));
        Pt2 s11 = project(targetPos_ + axes[a] * (scale * 0.6f) + axes[b] * (scale * 0.6f));
        Pt2 s01 = project(targetPos_ + axes[a] * (scale * 0.3f) + axes[b] * (scale * 0.6f));

        Color fc = hPlane ? kHover : planeColors[p];
        uint8_t alpha = hPlane ? 100 : 50;
        ctx.fill.SetColor(fc.r, fc.g, fc.b, alpha);
        ctx.fillTriangle(s00.x, s00.y, s10.x, s10.y, s11.x, s11.y);
        ctx.fillTriangle(s00.x, s00.y, s11.x, s11.y, s01.x, s01.y);

        ctx.line.SetColor(fc.r, fc.g, fc.b, 180);
        ctx.drawLine(s00.x, s00.y, s10.x, s10.y);
        ctx.drawLine(s10.x, s10.y, s11.x, s11.y);
        ctx.drawLine(s11.x, s11.y, s01.x, s01.y);
        ctx.drawLine(s01.x, s01.y, s00.x, s00.y);
    }

    // Axis lines + arrow heads
    for (int i = 0; i < 3; ++i)
    {
        bool h = (hoverAxis_ == axisIds[i] || activeAxis_ == axisIds[i]);
        Color c = h ? kHover : colors[i];

        Pt2 s0 = project(targetPos_ + axes[i] * (scale * 0.1f));
        Pt2 s1 = project(targetPos_ + axes[i] * scale);

        thickLine(ctx, s0.x, s0.y, s1.x, s1.y, 3.0f, c);

        float dX = s1.x - s0.x, dY = s1.y - s0.y;
        float dLen = std::sqrt(dX * dX + dY * dY);
        if (dLen < 2.0f) continue;
        dX /= dLen;
        dY /= dLen;

        // Arrow head
        ctx.fill.SetColor(c.r, c.g, c.b, c.a);
        ctx.fillTriangle(s1.x + dX * 14.0f, s1.y + dY * 14.0f, s1.x + dY * 6.0f, s1.y - dX * 6.0f,
                s1.x - dY * 6.0f, s1.y + dX * 6.0f);
    }

    // Center circle
    bool hXYZ = (hoverAxis_ == GizmoAxis3D::XYZ || activeAxis_ == GizmoAxis3D::XYZ);
    Color cc = hXYZ ? kHover : kYellow;
    ctx.fill.SetColor(cc.r, cc.g, cc.b, 200);
    ctx.fillCircle(center.x, center.y, 6.0f);
}

void Gizmo3D::paintRotate3D(PaintContext& ctx)
{
    float scale = computeScale();
    Pt2 center = project(targetPos_);

    // Camera position from inverse view (col-major: view[3] = {data[12],data[13],data[14]})
    // The camera world position is -R^T * t for a standard view matrix.
    // Simpler: invView col3 = camera world pos.
    // For the view-dependent half-ring, approximate: use the view Z axis.
    // view[8],view[9],view[10] = Z column of view = view forward
    Vec3f viewFwd(-view_.data[8], -view_.data[9], -view_.data[10]);

    const Vec3f axes[3] = { { 1, 0, 0 }, { 0, 1, 0 }, { 0, 0, 1 } };
    const Color colors[3] = { kRed, kGreen, kBlue };
    const GizmoAxis3D axisIds[3] = { GizmoAxis3D::X, GizmoAxis3D::Y, GizmoAxis3D::Z };

    int segments = 64;

    for (int ri = 0; ri < 3; ++ri)
    {
        bool h = (hoverAxis_ == axisIds[ri] || activeAxis_ == axisIds[ri]);
        Color c = h ? kHover : colors[ri];

        Vec3f normal = axes[ri];
        Vec3f u, v;
        if (std::fabs(normal.x) < 0.9f) u = normal.cross(Vec3f(1, 0, 0)).normalized();
        else
            u = normal.cross(Vec3f(0, 1, 0)).normalized();
        v = normal.cross(u);

        for (int si = 0; si < segments; ++si)
        {
            float a0 = (float(si) / segments) * 2.0f * kPi;
            float a1 = (float(si + 1) / segments) * 2.0f * kPi;

            Vec3f p0 = targetPos_ + (u * std::cos(a0) + v * std::sin(a0)) * scale;
            Vec3f p1 = targetPos_ + (u * std::cos(a1) + v * std::sin(a1)) * scale;

            Vec3f midDir = ((p0 + p1) * 0.5f - targetPos_).normalized();
            float faceDot = midDir.dot(viewFwd);

            Pt2 sp0 = project(p0), sp1 = project(p1);
            // The whole ring is drawn, the way a modelling tool draws it: the
            // far half faint, so the ring reads as one circle instead of an arc
            // that stops halfway round.
            if (faceDot < 0) thickLine(ctx, sp0.x, sp0.y, sp1.x, sp1.y, 3.0f, c);
            else
                thickLine(ctx, sp0.x, sp0.y, sp1.x, sp1.y, 2.0f,
                        Color(c.r, c.g, c.b, static_cast<uint8_t>(c.a / 3)));
        }
    }

    // Drag pie wedge
    if (dragging_ && activeAxis_ != GizmoAxis3D::None)
    {
        float deltaAngle = 0.0f;
        if (activeAxis_ == GizmoAxis3D::X)
            deltaAngle = (targetRot_.x - dragStartRot_.x) * kPi / 180.0f;
        else if (activeAxis_ == GizmoAxis3D::Y)
            deltaAngle = (targetRot_.y - dragStartRot_.y) * kPi / 180.0f;
        else if (activeAxis_ == GizmoAxis3D::Z)
            deltaAngle = (targetRot_.z - dragStartRot_.z) * kPi / 180.0f;

        const bool onRing = (activeAxis_ >= GizmoAxis3D::X && activeAxis_ <= GizmoAxis3D::Z) &&
                            dragRingStart_.length() > 1e-6f;
        if (std::fabs(deltaAngle) > 0.001f && onRing)
        {
            // The wedge follows the ring: the vector the press grabbed, turned
            // around the ring's own axis by the angle the transform is being
            // given, so the wedge and the model stay in step.
            const Vec3f normal =
                    axes[static_cast<int>(activeAxis_) - static_cast<int>(GizmoAxis3D::X)];
            const Vec3f source = dragRingStart_.normalized();
            const int wedgeSegs = 24;
            Pt2 arc[wedgeSegs + 1];
            bool valid = true;
            for (int i = 0; i <= wedgeSegs; ++i)
            {
                const float angle =
                        deltaAngle * static_cast<float>(i) / static_cast<float>(wedgeSegs);
                const float cosine = std::cos(angle);
                const float sine = std::sin(angle);
                const Vec3f turned = source * cosine + normal.cross(source) * sine +
                                     normal * (normal.dot(source) * (1.0f - cosine));
                arc[i] = project(targetPos_ + turned * scale);
                if (std::fabs(arc[i].x) > 9000.0f) valid = false;
            }
            if (valid)
            {
                Color wedge(255, 128, 16, 60);
                for (int i = 0; i < wedgeSegs; ++i)
                {
                    if (std::fabs(arc[i].x) > 9000.0f || std::fabs(arc[i + 1].x) > 9000.0f)
                        continue;
                    ctx.fill.SetColor(wedge.r, wedge.g, wedge.b, wedge.a);
                    ctx.fillTriangle(center.x, center.y, arc[i].x, arc[i].y, arc[i + 1].x,
                            arc[i + 1].y);
                }
                Color wol(255, 128, 16, 180);
                thickLine(ctx, center.x, center.y, arc[0].x, arc[0].y, 1.5f, wol);
                thickLine(ctx, center.x, center.y, arc[wedgeSegs].x, arc[wedgeSegs].y, 1.5f, wol);
            }
        }
        else if (std::fabs(deltaAngle) > 0.001f)
        {
            float startAngle = std::atan2(dragStartY_ - center.y, dragStartX_ - center.x);
            float ringR = 0;
            for (int i = 0; i < 3; ++i)
            {
                Pt2 rp = project(targetPos_ + axes[i] * scale);
                float dx = rp.x - center.x, dy = rp.y - center.y;
                float d = std::sqrt(dx * dx + dy * dy);
                if (d > ringR) ringR = d;
            }
            int wedgeSegs = 32;
            Color wedge(255, 128, 16, 60);
            for (int i = 0; i < wedgeSegs; ++i)
            {
                float a0 = startAngle + deltaAngle * (float(i) / wedgeSegs);
                float a1 = startAngle + deltaAngle * (float(i + 1) / wedgeSegs);
                ctx.fill.SetColor(wedge.r, wedge.g, wedge.b, wedge.a);
                ctx.fillTriangle(center.x, center.y, center.x + std::cos(a0) * ringR,
                        center.y + std::sin(a0) * ringR, center.x + std::cos(a1) * ringR,
                        center.y + std::sin(a1) * ringR);
            }
            Color wol(255, 128, 16, 180);
            thickLine(ctx, center.x, center.y, center.x + std::cos(startAngle) * ringR,
                    center.y + std::sin(startAngle) * ringR, 1.5f, wol);
            thickLine(ctx, center.x, center.y, center.x + std::cos(startAngle + deltaAngle) * ringR,
                    center.y + std::sin(startAngle + deltaAngle) * ringR, 1.5f, wol);
        }
    }

    // Outer screen-space ring
    float outerR = 0;
    for (int i = 0; i < 3; ++i)
    {
        Pt2 rp = project(targetPos_ + axes[i] * scale);
        float dx = rp.x - center.x, dy = rp.y - center.y;
        float d = std::sqrt(dx * dx + dy * dy);
        if (d > outerR) outerR = d;
    }
    outerR *= 1.15f;
    bool hXYZ = (hoverAxis_ == GizmoAxis3D::XYZ || activeAxis_ == GizmoAxis3D::XYZ);
    Color outerC = hXYZ ? kHover : Color(180, 180, 180, 120);
    for (int i = 0; i < segments; ++i)
    {
        float a0 = (float(i) / segments) * 2.0f * kPi;
        float a1 = (float(i + 1) / segments) * 2.0f * kPi;
        thickLine(ctx, center.x + std::cos(a0) * outerR, center.y + std::sin(a0) * outerR,
                center.x + std::cos(a1) * outerR, center.y + std::sin(a1) * outerR, 1.5f, outerC);
    }

    // Center dot
    Color cc = hXYZ ? kHover : kYellow;
    ctx.fill.SetColor(cc.r, cc.g, cc.b, 200);
    ctx.fillCircle(center.x, center.y, 5.0f);
}

void Gizmo3D::paintScale3D(PaintContext& ctx)
{
    float scale = computeScale();
    Pt2 center = project(targetPos_);

    const Vec3f axes[3] = { { 1, 0, 0 }, { 0, 1, 0 }, { 0, 0, 1 } };
    const Color colors[3] = { kRed, kGreen, kBlue };
    const GizmoAxis3D axisIds[3] = { GizmoAxis3D::X, GizmoAxis3D::Y, GizmoAxis3D::Z };
    const GizmoAxis3D planeIds[3] = { GizmoAxis3D::XY, GizmoAxis3D::XZ, GizmoAxis3D::YZ };
    const int planeAxes[3][2] = { { 0, 1 }, { 0, 2 }, { 1, 2 } };
    const Color planeColors[3] = { kBlue, kGreen, kRed };

    for (int p = 0; p < 3; ++p)
    {
        int a = planeAxes[p][0], b = planeAxes[p][1];
        bool hPlane = (hoverAxis_ == planeIds[p] || activeAxis_ == planeIds[p]);

        Pt2 s00 = project(targetPos_ + axes[a] * (scale * 0.3f) + axes[b] * (scale * 0.3f));
        Pt2 s10 = project(targetPos_ + axes[a] * (scale * 0.6f) + axes[b] * (scale * 0.3f));
        Pt2 s11 = project(targetPos_ + axes[a] * (scale * 0.6f) + axes[b] * (scale * 0.6f));
        Pt2 s01 = project(targetPos_ + axes[a] * (scale * 0.3f) + axes[b] * (scale * 0.6f));

        Color fc = hPlane ? kHover : planeColors[p];
        uint8_t alpha = hPlane ? 100 : 50;
        ctx.fill.SetColor(fc.r, fc.g, fc.b, alpha);
        ctx.fillTriangle(s00.x, s00.y, s10.x, s10.y, s11.x, s11.y);
        ctx.fillTriangle(s00.x, s00.y, s11.x, s11.y, s01.x, s01.y);
    }

    for (int i = 0; i < 3; ++i)
    {
        bool h = (hoverAxis_ == axisIds[i] || activeAxis_ == axisIds[i]);
        Color c = h ? kHover : colors[i];

        Pt2 s0 = project(targetPos_ + axes[i] * (scale * 0.1f));
        Pt2 s1 = project(targetPos_ + axes[i] * scale);

        thickLine(ctx, s0.x, s0.y, s1.x, s1.y, 3.0f, c);
        ctx.fill.SetColor(c.r, c.g, c.b, c.a);
        ctx.fillCircle(s1.x, s1.y, 5.0f);
    }

    bool hXYZ = (hoverAxis_ == GizmoAxis3D::XYZ || activeAxis_ == GizmoAxis3D::XYZ);
    Color cc = hXYZ ? kHover : kYellow;
    ctx.fill.SetColor(cc.r, cc.g, cc.b, 200);
    ctx.fillCircle(center.x, center.y, 6.0f);
}

// ═════════════════════════════════════════════════════════════════════════════
//  ViewCube
// ═════════════════════════════════════════════════════════════════════════════

namespace ig
{
namespace retained
{

namespace
{

const float kCubeHalf = 0.5f;
const float kBallDistance = 1.0f;
const float kBallRadius = 0.17f;
const float kNegBallRadius = 0.12f;
const float kExtent = kBallDistance + kBallRadius + 0.03f;
const float kDegToRad = 3.14159265358979f / 180.0f;
const float kRadToDeg = 180.0f / 3.14159265358979f;

const Color kAxisColors[3] = { Color(230, 75, 85, 255), Color(125, 195, 60, 255), Color(70, 135, 240, 255) };
const char* const kAxisNames[3] = { "X", "Y", "Z" };

float dot3(const Vec3f& a, const Vec3f& b)
{
    return a.x * b.x + a.y * b.y + a.z * b.z;
}

float component(const Vec3f& v, int axis)
{
    return axis == 0 ? v.x : axis == 1 ? v.y : v.z;
}

Vec3f unit(int axis, float sign)
{
    return Vec3f(axis == 0 ? sign : 0.0f, axis == 1 ? sign : 0.0f, axis == 2 ? sign : 0.0f);
}

float wrapDegrees(float a)
{
    while (a > 180.0f) a -= 360.0f;
    while (a <= -180.0f) a += 360.0f;
    return a;
}

int band(float t)
{
    return t < 0.25f ? -1 : t > 0.75f ? 1 : 0;
}

void bandRange(int b, float& lo, float& hi)
{
    lo = b < 0 ? 0.0f : b == 0 ? 0.25f : 0.75f;
    hi = b < 0 ? 0.25f : b == 0 ? 0.75f : 1.0f;
}

Color shade(const Color& c, float k)
{
    auto ch = [k](uint8_t v) { return static_cast<uint8_t>(clamp(static_cast<float>(v) * k, 0.0f, 255.0f)); };
    return Color(ch(c.r), ch(c.g), ch(c.b), c.a);
}

} // namespace

ViewCube::ViewCube()
{
    setSize(96, 96);
    const char* names[6] = { "Right", "Left", "Back", "Front", "Top", "Bottom" };
    for (int i = 0; i < 6; ++i) labels_[i] = names[i];
}

void ViewCube::setFaceLabel(Face face, const char* text)
{
    labels_[static_cast<int>(face)] = text ? text : "";
    markDirty();
}

ViewCube::Basis ViewCube::basis() const
{
    const float y = yaw_ * kDegToRad;
    const float p = pitch_ * kDegToRad;
    Basis b;
    b.eye = Vec3f(cosf(p) * cosf(y), cosf(p) * sinf(y), sinf(p));
    b.right = Vec3f(-sinf(y), cosf(y), 0.0f);
    b.up = Vec3f(b.right.y * -b.eye.z - b.right.z * -b.eye.y, b.right.z * -b.eye.x - b.right.x * -b.eye.z,
            b.right.x * -b.eye.y - b.right.y * -b.eye.x);
    return b;
}

void ViewCube::project(const Basis& b, const Vec3f& p, float cx, float cy, float s, float& x, float& y) const
{
    x = cx + dot3(p, b.right) * s;
    y = cy - dot3(p, b.up) * s;
}

void ViewCube::setView(float yawDeg, float pitchDeg)
{
    animating_ = false;
    yaw_ = wrapDegrees(yawDeg);
    pitch_ = clamp(pitchDeg, -90.0f, 90.0f);
    markDirty();
}

void ViewCube::emitView()
{
    viewChanged.emit(yaw_, pitch_);
}

void ViewCube::animateTo(float yawDeg, float pitchDeg)
{
    toPitch_ = clamp(pitchDeg, -90.0f, 90.0f);
    toYaw_ = yaw_ + wrapDegrees(yawDeg - yaw_);
    fromYaw_ = yaw_;
    fromPitch_ = pitch_;
    if (animMs_ <= 0.0f)
    {
        animating_ = false;
        yaw_ = wrapDegrees(toYaw_);
        pitch_ = toPitch_;
        markDirty();
        emitView();
        return;
    }
    animStart_ = WidgetApp::instance().elapsedMs();
    animating_ = true;
    markDirty();
    WidgetApp::instance().requestFrameIn(1.0f / 60.0f);
}

void ViewCube::lookFrom(float x, float y, float z)
{
    const float len = sqrtf(x * x + y * y + z * z);
    if (len < 1e-6f) return;
    x /= len;
    y /= len;
    z /= len;
    const float pitch = asinf(clamp(z, -1.0f, 1.0f)) * kRadToDeg;
    const float horizontal = sqrtf(x * x + y * y);
    const float yaw = horizontal < 1e-4f ? yaw_ : atan2f(y, x) * kRadToDeg;
    animateTo(yaw, pitch);
}

void ViewCube::step()
{
    if (!animating_) return;
    const float t = (WidgetApp::instance().elapsedMs() - animStart_) / animMs_;
    if (t >= 1.0f)
    {
        animating_ = false;
        yaw_ = wrapDegrees(toYaw_);
        pitch_ = toPitch_;
    }
    else
    {
        const float k = t <= 0.0f ? 0.0f : t * t * (3.0f - 2.0f * t);
        yaw_ = wrapDegrees(fromYaw_ + (toYaw_ - fromYaw_) * k);
        pitch_ = fromPitch_ + (toPitch_ - fromPitch_) * k;
        WidgetApp::instance().requestFrameIn(1.0f / 60.0f);
    }
    markDirty();
    emitView();
}

bool ViewCube::directionAt(float px, float py, int& dx, int& dy, int& dz) const
{
    const Rect r = absoluteRect();
    const float cx = r.x + r.w * 0.5f;
    const float cy = r.y + r.h * 0.5f;
    const float side = r.w < r.h ? r.w : r.h;
    if (side <= 1.0f) return false;
    const float s = side * 0.5f / kExtent;
    const Basis b = basis();
    int d[3] = { 0, 0, 0 };
    auto ballHit = [&](bool front) -> bool
    {
        if (!axesVisible_) return false;
        for (int axis = 0; axis < 3; ++axis)
            for (int k = 0; k < 2; ++k)
            {
                const float sign = k == 0 ? 1.0f : -1.0f;
                const Vec3f n = unit(axis, sign);
                if ((dot3(n, b.eye) >= 0.0f) != front) continue;
                float x, y;
                project(b, n * kBallDistance, cx, cy, s, x, y);
                const float rad = (k == 0 ? kBallRadius : kNegBallRadius) * s + 1.0f;
                if ((px - x) * (px - x) + (py - y) * (py - y) <= rad * rad)
                {
                    d[axis] = static_cast<int>(sign);
                    return true;
                }
            }
        return false;
    };
    bool hit = ballHit(true);
    for (int f = 0; f < 6 && !hit; ++f)
    {
        const int axis = f / 2;
        const float sign = f % 2 == 0 ? 1.0f : -1.0f;
        const Vec3f n = unit(axis, sign);
        if (dot3(n, b.eye) <= 1e-3f) continue;
        const int a = (axis + 1) % 3;
        const int c = (axis + 2) % 3;
        const Vec3f base = n * kCubeHalf - unit(a, kCubeHalf) - unit(c, kCubeHalf);
        float x0, y0, xu, yu, xv, yv;
        project(b, base, cx, cy, s, x0, y0);
        project(b, base + unit(a, 2.0f * kCubeHalf), cx, cy, s, xu, yu);
        project(b, base + unit(c, 2.0f * kCubeHalf), cx, cy, s, xv, yv);
        const float ux = xu - x0, uy = yu - y0, vx = xv - x0, vy = yv - y0;
        const float det = ux * vy - uy * vx;
        if (fabsf(det) < 1e-4f) continue;
        const float qx = px - x0, qy = py - y0;
        const float u = (qx * vy - qy * vx) / det;
        const float v = (ux * qy - uy * qx) / det;
        if (u < 0.0f || u > 1.0f || v < 0.0f || v > 1.0f) continue;
        d[axis] = static_cast<int>(sign);
        d[a] = band(u);
        d[c] = band(v);
        hit = true;
    }
    if (!hit) hit = ballHit(false);
    if (!hit) return false;
    dx = d[0];
    dy = d[1];
    dz = d[2];
    return true;
}

void ViewCube::paint(PaintContext& ctx)
{
    if (!visible_) return;
    step();
    const Rect r = absoluteRect();
    const float side = r.w < r.h ? r.w : r.h;
    if (side <= 1.0f) return;
    const Theme& theme = Theme::instance();
    const bool light = theme.isLight();
    const float cx = r.x + r.w * 0.5f;
    const float cy = r.y + r.h * 0.5f;
    const float s = side * 0.5f / kExtent;
    const Basis b = basis();

    if (hovering_ || pressed_)
    {
        ctx.fill.SetColor(light ? Color(0, 0, 0, 16) : Color(255, 255, 255, 20));
        ctx.fillCircle(cx, cy, side * 0.5f);
    }

    auto paintBalls = [&](bool front)
    {
        if (!axesVisible_) return;
        for (int axis = 0; axis < 3; ++axis)
            for (int k = 0; k < 2; ++k)
            {
                const float sign = k == 0 ? 1.0f : -1.0f;
                const Vec3f n = unit(axis, sign);
                if ((dot3(n, b.eye) >= 0.0f) != front) continue;
                float x, y;
                project(b, n * kBallDistance, cx, cy, s, x, y);
                const bool hot = hovering_ && hover_[axis] == static_cast<int>(sign) &&
                    hover_[(axis + 1) % 3] == 0 && hover_[(axis + 2) % 3] == 0;
                const Color c = hot ? shade(kAxisColors[axis], 1.25f) : kAxisColors[axis];
                if (k == 0)
                {
                    ctx.fill.SetColor(c);
                    ctx.fillCircle(x, y, kBallRadius * s);
                    ctx.font.SetFontSize(clamp(kBallRadius * s * 1.3f, 7.0f, 13.0f));
                    ctx.font.SetBatch(&ctx.text);
                    ctx.font.SetColor(Color(20, 20, 24, 255));
                    const float tw = ctx.font.GetTextWidth(kAxisNames[axis]);
                    ctx.font.Print(kAxisNames[axis], x - tw * 0.5f,
                            y + ctx.font.GetAscender() * 0.38f);
                }
                else
                {
                    ctx.fill.SetColor(c.r, c.g, c.b, hot ? 200 : 90);
                    ctx.fillCircle(x, y, kNegBallRadius * s);
                    ctx.line.SetColor(c);
                    ctx.lineCircle(x, y, kNegBallRadius * s);
                }
            }
    };

    paintBalls(false);

    const Color faceBase = light ? Color(232, 234, 240, 240) : theme.buttonNormal;
    const Color hotColor = theme.dialogBtnPrimary;
    for (int f = 0; f < 6; ++f)
    {
        const int axis = f / 2;
        const float sign = f % 2 == 0 ? 1.0f : -1.0f;
        const Vec3f n = unit(axis, sign);
        const float facing = dot3(n, b.eye);
        if (facing <= 1e-3f) continue;
        const int a = (axis + 1) % 3;
        const int c = (axis + 2) % 3;
        const Vec3f base = n * kCubeHalf - unit(a, kCubeHalf) - unit(c, kCubeHalf);
        auto at = [&](float u, float v, float& x, float& y)
        {
            project(b, base + unit(a, 2.0f * kCubeHalf * u) + unit(c, 2.0f * kCubeHalf * v), cx, cy, s, x, y);
        };
        float x00, y00, x10, y10, x11, y11, x01, y01;
        at(0, 0, x00, y00);
        at(1, 0, x10, y10);
        at(1, 1, x11, y11);
        at(0, 1, x01, y01);
        ctx.fill.SetColor(shade(faceBase, 0.8f + 0.2f * facing));
        ctx.fillPolygon({ Vec2(x00, y00), Vec2(x10, y10), Vec2(x11, y11), Vec2(x01, y01) });
        if (hovering_ && hover_[axis] == static_cast<int>(sign))
        {
            float u0, u1, v0, v1;
            bandRange(hover_[a], u0, u1);
            bandRange(hover_[c], v0, v1);
            float ax, ay, bx, by, qx, qy, dx, dy;
            at(u0, v0, ax, ay);
            at(u1, v0, bx, by);
            at(u1, v1, qx, qy);
            at(u0, v1, dx, dy);
            ctx.fill.SetColor(hotColor.r, hotColor.g, hotColor.b, 170);
            ctx.fillPolygon({ Vec2(ax, ay), Vec2(bx, by), Vec2(qx, qy), Vec2(dx, dy) });
        }
        ctx.line.SetColor(theme.buttonBorder);
        ctx.drawLine(x00, y00, x10, y10);
        ctx.drawLine(x10, y10, x11, y11);
        ctx.drawLine(x11, y11, x01, y01);
        ctx.drawLine(x01, y01, x00, y00);
        const ct::String& label = labels_[f];
        if (facing > 0.35f && !label.empty())
        {
            float lx, ly;
            at(0.5f, 0.5f, lx, ly);
            ctx.font.SetFontSize(clamp(s * 0.22f, 7.0f, 12.0f));
            ctx.font.SetBatch(&ctx.text);
            const Color tc = theme.textColor;
            ctx.font.SetColor(Color(tc.r, tc.g, tc.b, static_cast<uint8_t>(clamp((facing - 0.35f) * 2.5f, 0.0f, 1.0f) * 255.0f)));
            const float tw = ctx.font.GetTextWidth(label.c_str());
            ctx.font.Print(label.c_str(), lx - tw * 0.5f,
                    ly + ctx.font.GetAscender() * 0.38f);
        }
    }

    paintBalls(true);
}

void ViewCube::onMousePress(MouseEvent& e)
{
    if (e.button != 0) return;
    int dx, dy, dz;
    const Rect r = absoluteRect();
    const float side = r.w < r.h ? r.w : r.h;
    const float ddx = e.x - (r.x + r.w * 0.5f), ddy = e.y - (r.y + r.h * 0.5f);
    if (ddx * ddx + ddy * ddy > side * side * 0.25f && !directionAt(e.x, e.y, dx, dy, dz)) return;
    pressed_ = true;
    dragged_ = false;
    pressX_ = lastX_ = e.x;
    pressY_ = lastY_ = e.y;
    e.consumed = true;
}

void ViewCube::onMouseMove(MouseEvent& e)
{
    if (!pressed_)
    {
        int d[3] = { 0, 0, 0 };
        const bool on = directionAt(e.x, e.y, d[0], d[1], d[2]);
        if (on != hovering_ || d[0] != hover_[0] || d[1] != hover_[1] || d[2] != hover_[2])
        {
            hovering_ = on;
            hover_[0] = d[0];
            hover_[1] = d[1];
            hover_[2] = d[2];
            markDirty();
        }
        return;
    }
    e.consumed = true;
    if (!dragged_ && (e.x - pressX_) * (e.x - pressX_) + (e.y - pressY_) * (e.y - pressY_) < 9.0f) return;
    if (!dragged_)
    {
        dragged_ = true;
        hovering_ = false;
    }
    animating_ = false;
    yaw_ = wrapDegrees(yaw_ - (e.x - lastX_) * orbitSpeed_);
    pitch_ = clamp(pitch_ + (e.y - lastY_) * orbitSpeed_, -90.0f, 90.0f);
    lastX_ = e.x;
    lastY_ = e.y;
    markDirty();
    emitView();
}

void ViewCube::onMouseRelease(MouseEvent& e)
{
    if (!pressed_ || e.button != 0) return;
    pressed_ = false;
    e.consumed = true;
    if (dragged_) return;
    int d[3];
    if (!directionAt(pressX_, pressY_, d[0], d[1], d[2])) return;
    Vec3f dir(static_cast<float>(d[0]), static_cast<float>(d[1]), static_cast<float>(d[2]));
    const float len = sqrtf(dot3(dir, dir));
    const Basis b = basis();
    if (dot3(dir, b.eye) / len > 0.9998f) dir = -dir;
    lookFrom(dir.x, dir.y, dir.z);
}

void ViewCube::onMouseLeave()
{
    if (hovering_)
    {
        hovering_ = false;
        markDirty();
    }
}

} // namespace retained
} // namespace ig
