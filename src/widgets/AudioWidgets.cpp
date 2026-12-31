#include "AudioWidgets.hpp"
#include "GridSteps.hpp"
#include "Theme.hpp"
#include "WidgetApp.hpp"
#include "SelectionPaint.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>

static constexpr float kPi = 3.14159265f;

// ─────────────────────────────────────────────────────────────────────────────
//  Font helpers
// ─────────────────────────────────────────────────────────────────────────────
namespace
{
inline float setupFont(PaintContext& ctx, const Color& color, float size)
{
    ctx.font.SetFontSize(size);
    ctx.font.SetBatch(&ctx.text);
    ctx.font.SetColor(color);
    return ctx.font.GetAscender();
}
inline float setupFont(PaintContext& ctx, const Color& color)
{
    auto& t = Theme::instance();
    ctx.font.SetFontSize(t.fontSize);
    ctx.font.SetBatch(&ctx.text);
    ctx.font.SetColor(color);
    return ctx.font.GetAscender();
}

inline Color lerpColor(const Color& a, const Color& b, float t)
{
    return Color(static_cast<uint8_t>(a.r + (b.r - a.r) * t),
            static_cast<uint8_t>(a.g + (b.g - a.g) * t),
            static_cast<uint8_t>(a.b + (b.b - a.b) * t), 255);
}

inline Color levelColor(float t)
{
    if (t > 0.90f) return Color(230, 50, 50, 255);
    if (t > 0.70f) return Color(240, 190, 60, 255);
    return Color(70, 200, 100, 255);
}

inline float todB(float v)
{
    return (v < 1e-7f) ? -96.0f : 20.0f * std::log10(v);
}
inline float fromDB(float db)
{
    return std::pow(10.0f, db / 20.0f);
}

// One continuous band of a knob's value arc. Stroking it as a fan of short
// lines leaves the soft edge of every joint overlapping its neighbour, and
// the alpha adds up there, which reads as notches around the ring.
inline void strokeArcBand(ig::retained::DrawList& list, float cx, float cy, float radius,
        float startAngle, float sweepAngle, float fromTurn, float toTurn, const Color& color,
        float thickness)
{
    if (!(toTurn > fromTurn) || !std::isfinite(toTurn) || !std::isfinite(fromTurn)) return;
    const float span = std::min(toTurn - fromTurn, 64.0f);
    const int steps = std::max(2, static_cast<int>(std::ceil(span * 48.0f)));
    for (int i = 0; i <= steps; ++i)
    {
        const float t = fromTurn + span * static_cast<float>(i) / static_cast<float>(steps);
        const float a = startAngle + sweepAngle * t;
        list.pathLineTo({ cx + std::cos(a) * radius, cy + std::sin(a) * radius });
    }
    list.pathStroke(color, thickness, false);
}

static const char* kNoteNames[] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#",
    "B" };
} // namespace

// ═════════════════════════════════════════════════════════════════════════════
//  Knob
// ═════════════════════════════════════════════════════════════════════════════

Knob::Knob()
{
}

void Knob::setValue(float v)
{
    value_ = std::clamp(v, min_, max_);
    markDirty();
    onChanged.emit(value_); // (last: a handler may take the knob out of the tree, see WidgetApp::hasGone)
}

void Knob::paint(PaintContext& ctx)
{
    if (!visible_) return;

    const Rect b = absoluteRect();
    ctx.pushClip(b);

    const float labelH = label_.empty() ? 0.f : 16.f;
    const float valH = showValue_ ? 14.f : 0.f;
    const float knobH = b.h - labelH - valH;
    const float outerRadius = std::min(b.w, knobH) * 0.5f - 1.f;
    const float cx = b.x + b.w * 0.5f;
    const float cy = b.y + knobH * 0.5f;
    const float norm = normalised();

    const float arcThickness = 4.f;
    const float arcRadius = outerRadius - arcThickness * 0.5f;
    const float bodyRadius = outerRadius - arcThickness - 3.f;

    // The value arc's colour is the application's choice: with none set the knob
    // takes the theme accent rather than fixing one of its own.
    const Color accent = hasArcColor_ ? arcColor_ : Theme::instance().focusColor;

    // Value arc outside the body, one band per part so the ring stays clean.
    strokeArcBand(ctx.drawList, cx, cy, arcRadius, kStartAngle, kSweep, 0.f, 1.f, trackColor_,
            arcThickness);
    strokeArcBand(ctx.drawList, cx, cy, arcRadius, kStartAngle, kSweep, 0.f, norm, accent,
            arcThickness);

    // Body: a stack of shrinking circles from the bottom colour up to the lit
    // top one, gathered upward, which reads as a domed cap without a gradient
    // primitive for circles.
    const int shadeSteps = 7;
    for (int i = 0; i < shadeSteps; ++i)
    {
        const float t = static_cast<float>(i) / static_cast<float>(shadeSteps - 1);
        const Color shade = lerpColor(bgColor_, bodyTopColor_, t);
        ctx.fill.SetColor(shade.r, shade.g, shade.b, 255);
        ctx.fillCircle(cx, cy - t * bodyRadius * 0.30f, bodyRadius * (1.f - t * 0.55f));
    }

    // Thin ring around the cap.
    const int rimSegments = 40;
    ctx.line.SetColor(rimColor_.r, rimColor_.g, rimColor_.b, 255);
    for (int i = 0; i < rimSegments; ++i)
    {
        const float a0 = 2.f * kPi * static_cast<float>(i) / rimSegments;
        const float a1 = 2.f * kPi * static_cast<float>(i + 1) / rimSegments;
        ctx.drawLine(cx + bodyRadius * std::cos(a0), cy + bodyRadius * std::sin(a0),
                cx + bodyRadius * std::cos(a1), cy + bodyRadius * std::sin(a1));
    }

    // The needle turns with the value: a line cut from near the centre out to
    // the edge of the cap, with a moulded dot near its tip. That is what makes
    // the knob read as something you grab and turn rather than as a gauge.
    const float angle = kStartAngle + kSweep * norm;
    const float ca = std::cos(angle);
    const float sa = std::sin(angle);
    ctx.drawList.addLine({ cx + ca * bodyRadius * 0.20f, cy + sa * bodyRadius * 0.20f },
            { cx + ca * bodyRadius * 0.92f, cy + sa * bodyRadius * 0.92f }, indicatorColor_, 2.5f);
    ctx.fill.SetColor(indicatorColor_.r, indicatorColor_.g, indicatorColor_.b, 255);
    ctx.fillCircle(cx + ca * bodyRadius * 0.78f, cy + sa * bodyRadius * 0.78f, 1.6f);

    // Value text (centred, under the dial)
    if (showValue_)
    {
        char buf[32];
        if (!valueText_.empty()) snprintf(buf, sizeof(buf), "%s", valueText_.c_str());
        else
            numtext::cformat(buf, sizeof(buf), "%.2f", value_);
        float asc = setupFont(ctx, Color(228, 234, 244, 255), 10.f);
        float tw = ctx.font.GetTextWidth(buf);
        ctx.font.Print(buf, cx - tw * 0.5f, b.y + knobH + (valH - 10.f) * 0.5f + asc);
    }

    // Label (centred)
    if (!label_.empty())
    {
        float asc = setupFont(ctx, Color(138, 148, 166, 255), 10.f);
        float tw = ctx.font.GetTextWidth(label_.c_str());
        ctx.font.Print(label_.c_str(), cx - tw * 0.5f,
                b.y + knobH + valH + (labelH - 10.f) * 0.5f + asc);
    }

    ctx.popClip();
}

void Knob::onMousePress(MouseEvent& e)
{
    if (e.button != 0) return;
    dragging_ = true;
    dragStartY_ = e.y;
    dragStartV_ = value_;
    e.consumed = true;
}

void Knob::onMouseMove(MouseEvent& e)
{
    if (!dragging_) return;
    float delta = (dragStartY_ - e.y) / sensitivity_;
    setValue(std::clamp(dragStartV_ + delta * (max_ - min_), min_, max_));
    e.consumed = true;
}

void Knob::onMouseRelease(MouseEvent& e)
{
    if (e.button != 0) return;
    dragging_ = false;
}

void Knob::onMouseScroll(MouseEvent& e)
{
    float step = (max_ - min_) * 0.02f;
    setValue(std::clamp(value_ + e.scrollY * step, min_, max_));
    e.consumed = true;
}

// ═════════════════════════════════════════════════════════════════════════════
//  Fader
// ═════════════════════════════════════════════════════════════════════════════

Fader::Fader()
{
    acceptsFocus_ = true;
    cursor_ = CursorType::SizeV;
}

void Fader::setValue(float v)
{
    const float clamped = std::clamp(v, min_, max_);
    if (clamped == value_) return;
    value_ = clamped;
    markDirty();
    onChanged.emit(value_); // (last: a handler may take the fader out of the tree)
}

Widget::Vec2f Fader::sizeHint() const
{
    if (orientation_ == LayoutDir::Vertical) return { 40, 132 };
    return { 132, 40 };
}

Rect Fader::bodyRect(const Rect& origin) const
{
    const float labelH = label_.empty() ? 0.f : 16.f;
    const float valH = showValue_ ? 14.f : 0.f;
    const float height = origin.h - labelH - valH;
    return { origin.x, origin.y, origin.w, height > 0.f ? height : origin.h };
}

// The body in the widget's own coordinates, which is the space a MouseEvent
// arrives in: WidgetApp subtracts the widget's absolute origin before calling
// onMousePress/onMouseMove. Painting uses the absolute one instead, and mixing
// the two used to send a drag straight to the end of the range.
Rect Fader::localBody() const
{
    return bodyRect({ 0.f, 0.f, rect_.w, rect_.h });
}

float Fader::trackThickness(const Rect& body) const
{
    const bool vertical = orientation_ == LayoutDir::Vertical;
    return clamp((vertical ? body.w : body.h) * 0.24f, 6.f, 12.f);
}

float Fader::travel(const Rect& body) const
{
    const bool vertical = orientation_ == LayoutDir::Vertical;
    // The cap is 14 thick along the travel and never hangs off either end.
    const float span = (vertical ? body.h : body.w) - 14.f;
    return span > 1.f ? span : 1.f;
}

float Fader::capCentre(const Rect& body, float norm) const
{
    const bool vertical = orientation_ == LayoutDir::Vertical;
    return vertical ? body.y + body.h - 7.f - travel(body) * norm
                    : body.x + 7.f + travel(body) * norm;
}

void Fader::updateFromPointer(float localX, float localY)
{
    const Rect body = localBody();
    const bool vertical = orientation_ == LayoutDir::Vertical;
    const float along = (vertical ? localY : localX) + grabOffset_;
    const float from = vertical ? (body.y + body.h - 7.f - along) / travel(body)
                                : (along - body.x - 7.f) / travel(body);
    setValue(min_ + clamp(from, 0.f, 1.f) * (max_ - min_));
}

void Fader::paint(PaintContext& ctx)
{
    if (!visible_) return;

    const Rect b = bodyRect(absoluteRect());
    ctx.pushClip(b);

    const auto& t = Theme::instance();
    const bool vertical = orientation_ == LayoutDir::Vertical;
    const float norm = normalised();
    const float thick = trackThickness(b);
    const float capCentreNow = capCentre(b, norm);
    const float capAcross = clamp(vertical ? b.w : b.h, 20.f, 30.f);

    // The accent is the application's choice: with none set the fader takes the
    // theme accent rather than fixing one of its own, like the knob beside it.
    const Color accent = hasFillColor_ ? fillColor_ : t.focusColor;
    const Color groove = hovered_ ? t.sliderTrackHover : trackColor_;
    const Color cap = hovered_ ? t.buttonHover : capColor_;

    const Rect track = vertical ? Rect{ b.x + (b.w - thick) * 0.5f, b.y, thick, b.h }
                                : Rect{ b.x, b.y + (b.h - thick) * 0.5f, b.w, thick };
    const float radius = thick * 0.5f;

    // Marks down the side, wherever the control is wide enough to hold them.
    const float margin = ((vertical ? b.w : b.h) - thick) * 0.5f;
    if (showTicks_ && margin >= 8.f && travel(b) >= 48.f)
    {
        const float length = std::min(margin - 4.f, 8.f);
        ctx.line.SetColor(t.borderColor.r, t.borderColor.g, t.borderColor.b, 255);
        for (int i = 0; i <= 10; ++i)
        {
            const float mark = capCentre(b, static_cast<float>(i) / 10.f);
            const float len = (i % 5 == 0) ? length : length * 0.6f;
            if (vertical)
            {
                const float x = track.x + track.w + 3.f;
                ctx.drawLine(x, mark, x + len, mark);
            }
            else
            {
                const float y = track.y + track.h + 3.f;
                ctx.drawLine(mark, y, mark, y + len);
            }
        }
    }

    // The recessed groove, then the value as the filled part of it.
    ctx.fill.SetColor(groove.r, groove.g, groove.b, 255);
    ctx.fill.RoundedRectangle(track.x, track.y, track.w, track.h, radius, 6, true);

    const Rect filled = vertical ? Rect{ track.x, capCentreNow, track.w, b.y + b.h - capCentreNow }
                                 : Rect{ track.x, track.y, capCentreNow - track.x, track.h };
    ctx.fill.SetColor(accent.r, accent.g, accent.b, 255);
    ctx.fill.RoundedRectangle(filled.x, filled.y, filled.w, filled.h, radius, 6, true);

    // The cap: the piece a finger pushes, lit on top and shaded underneath so it
    // reads as something with a thickness.
    const Rect capRect =
            vertical ? Rect{ b.x + (b.w - capAcross) * 0.5f, capCentreNow - 7.f, capAcross, 14.f }
                     : Rect{ capCentreNow - 7.f, b.y + (b.h - capAcross) * 0.5f, 14.f, capAcross };
    ctx.fill.SetColor(cap.r, cap.g, cap.b, 255);
    ctx.fill.RoundedRectangle(capRect.x, capRect.y, capRect.w, capRect.h, 3.f, 6, true);
    const Color lit = lerpColor(cap, Color(255, 255, 255, 255), 0.35f);
    const Color shade = lerpColor(cap, Color(0, 0, 0, 255), 0.45f);
    ctx.fill.SetColor(lit.r, lit.g, lit.b, 255);
    if (vertical) ctx.fill.Rectangle(capRect.x + 2.f, capRect.y, capRect.w - 4.f, 1.f, true);
    else
        ctx.fill.Rectangle(capRect.x, capRect.y + 2.f, 1.f, capRect.h - 4.f, true);
    ctx.fill.SetColor(shade.r, shade.g, shade.b, 255);
    if (vertical)
        ctx.fill.Rectangle(capRect.x + 2.f, capRect.y + capRect.h - 1.f, capRect.w - 4.f, 1.f,
                true);
    else
        ctx.fill.Rectangle(capRect.x + capRect.w - 1.f, capRect.y + 2.f, 1.f, capRect.h - 4.f,
                true);

    // The line across the cap, in the accent, is what the eye lines up with the
    // marks - and what a finger aims at.
    ctx.fill.SetColor(accent.r, accent.g, accent.b, 255);
    if (vertical)
        ctx.fill.Rectangle(capRect.x + 3.f, capCentreNow - 1.f, capRect.w - 6.f, 2.f, true);
    else
        ctx.fill.Rectangle(capCentreNow - 1.f, capRect.y + 3.f, 2.f, capRect.h - 6.f, true);

    ctx.popClip();

    // Value then label, centred under the control, the way the knob reads.
    const Rect full = absoluteRect();
    const float labelH = label_.empty() ? 0.f : 16.f;
    const float valH = showValue_ ? 14.f : 0.f;
    const float cx = full.x + full.w * 0.5f;
    if (showValue_)
    {
        char buf[32];
        if (!valueText_.empty()) snprintf(buf, sizeof(buf), "%s", valueText_.c_str());
        else
            numtext::cformat(buf, sizeof(buf), "%.2f", value_);
        const float asc = setupFont(ctx, Color(228, 234, 244, 255), 10.f);
        const float tw = ctx.font.GetTextWidth(buf);
        ctx.font.Print(buf, cx - tw * 0.5f, b.y + b.h + (valH - 10.f) * 0.5f + asc);
    }
    if (!label_.empty())
    {
        const float asc = setupFont(ctx, Color(138, 148, 166, 255), 10.f);
        const float tw = ctx.font.GetTextWidth(label_.c_str());
        ctx.font.Print(label_.c_str(), cx - tw * 0.5f,
                b.y + b.h + valH + (labelH - 10.f) * 0.5f + asc);
    }
}

void Fader::onMousePress(MouseEvent& e)
{
    if (e.button != 0) return;
    const Rect body = localBody();
    const bool vertical = orientation_ == LayoutDir::Vertical;
    const float capAcross = clamp(vertical ? body.w : body.h, 20.f, 30.f);
    const float centre = capCentre(body, normalised());
    const Rect cap =
            vertical ? Rect{ body.x + (body.w - capAcross) * 0.5f, centre - 7.f, capAcross, 14.f }
                     : Rect{ centre - 7.f, body.y + (body.h - capAcross) * 0.5f, 14.f, capAcross };
    // A press on the cap keeps the gap it landed with, so the cap stays where
    // the hand found it; anywhere else jumps the cap under the pointer.
    grabOffset_ =
            cap.contains(e.localX, e.localY) ? centre - (vertical ? e.localY : e.localX) : 0.f;
    dragging_ = true;
    updateFromPointer(e.localX, e.localY);
    e.consumed = true;
}

void Fader::onMouseMove(MouseEvent& e)
{
    if (!dragging_) return;
    updateFromPointer(e.localX, e.localY);
    e.consumed = true;
}

void Fader::onMouseRelease(MouseEvent& e)
{
    if (e.button != 0) return;
    dragging_ = false;
}

void Fader::onMouseScroll(MouseEvent& e)
{
    const float step = (max_ - min_) * 0.02f;
    setValue(std::clamp(value_ + e.scrollY * step, min_, max_));
    e.consumed = true;
}

// ═════════════════════════════════════════════════════════════════════════════
//  LinearKnob
// ═════════════════════════════════════════════════════════════════════════════

LinearKnob::LinearKnob()
{
}

void LinearKnob::setValue(float v)
{
    value_ = std::clamp(v, min_, max_);
    markDirty();
    onChanged.emit(value_); // (last: a handler may take the knob out of the tree)
}

Widget::Vec2f LinearKnob::sizeHint() const
{
    return vertical_ ? Vec2f{ 28, 100 } : Vec2f{ 120, 28 };
}

Rect LinearKnob::trackRect() const
{
    const Rect b = absoluteRect();
    const float labelH = label_.empty() ? 0.f : 14.f;
    const float valH = showValue_ ? 12.f : 0.f;
    const float footH = labelH + valH;
    if (vertical_)
    {
        float tw = 8.f;
        return { b.x + (b.w - tw) * 0.5f, b.y + 8.f, tw, b.h - footH - 16.f };
    }
    float th = 8.f;
    return { b.x + 8.f, b.y + (b.h - footH - th) * 0.5f, b.w - 16.f, th };
}

void LinearKnob::paint(PaintContext& ctx)
{
    if (!visible_) return;
    const Rect b = absoluteRect();
    const float labelH = label_.empty() ? 0.f : 14.f;
    const float valH = showValue_ ? 12.f : 0.f;
    const float norm = normalised();
    const Rect tr = trackRect();

    ctx.pushClip(b);

    // Track background with rounded ends
    ctx.fill.SetColor(trackColor_.r, trackColor_.g, trackColor_.b, 255);
    ctx.fillRect(tr.x, tr.y, tr.w, tr.h);

    // Filled portion
    ctx.fill.SetColor(fillColor_.r, fillColor_.g, fillColor_.b, 200);
    if (vertical_)
    {
        float fillH = tr.h * norm;
        ctx.fillRect(tr.x, tr.y + tr.h - fillH, tr.w, fillH);
    }
    else
    {
        ctx.fillRect(tr.x, tr.y, tr.w * norm, tr.h);
    }

    // Thumb
    float thumbW = vertical_ ? tr.w + 8.f : 8.f;
    float thumbH = vertical_ ? 8.f : tr.h + 8.f;
    float tx, ty;
    if (vertical_)
    {
        tx = tr.x - 4.f;
        ty = tr.y + tr.h * (1.f - norm) - thumbH * 0.5f;
    }
    else
    {
        tx = tr.x + tr.w * norm - thumbW * 0.5f;
        ty = tr.y - 4.f;
    }
    ctx.fill.SetColor(thumbColor_.r, thumbColor_.g, thumbColor_.b, 255);
    ctx.fillRect(tx, ty, thumbW, thumbH);

    // Thumb inner line
    ctx.fill.SetColor(30, 34, 40, 180);
    if (vertical_) ctx.fillRect(tx + 3.f, ty + 1.f, thumbW - 6.f, 1);
    else
        ctx.fillRect(tx + 1.f, ty + 3.f, 1, thumbH - 6.f);

    // Track border
    ctx.line.SetColor(30, 34, 40, 180);
    ctx.lineRect(tr.x, tr.y, tr.w, tr.h);

    // Value text
    if (showValue_)
    {
        char buf[16];
        numtext::cformat(buf, sizeof(buf), "%.2f", value_);
        float asc = setupFont(ctx, Color(160, 165, 175, 255), 10.f);
        ctx.font.Print(buf, b.x + 2.f, b.y + b.h - labelH - valH + (valH - 10.f) * 0.5f + asc);
    }

    // Label
    if (!label_.empty())
    {
        float asc = setupFont(ctx, Color(200, 205, 215, 255), 10.f);
        ctx.font.Print(label_.c_str(), b.x + 2.f,
                b.y + b.h - labelH + (labelH - 10.f) * 0.5f + asc);
    }

    ctx.popClip();
}

void LinearKnob::onMousePress(MouseEvent& e)
{
    if (e.button != 0) return;
    dragging_ = true;
    Rect tr = trackRect();
    float norm = vertical_ ? 1.f - std::clamp((e.y - tr.y) / tr.h, 0.f, 1.f)
                           : std::clamp((e.x - tr.x) / tr.w, 0.f, 1.f);
    const float picked = clamp(min_ + norm * (max_ - min_), min_, max_);
    dragStart_ = vertical_ ? e.y : e.x;
    dragStartV_ = picked;
    e.consumed = true;
    setValue(picked); // (last: a handler may take the knob out of the tree)
}

void LinearKnob::onMouseMove(MouseEvent& e)
{
    if (!dragging_) return;
    Rect tr = trackRect();
    float range = vertical_ ? tr.h : tr.w;
    float delta = (vertical_ ? (dragStart_ - e.y) : (e.x - dragStart_)) / range;
    setValue(std::clamp(dragStartV_ + delta * (max_ - min_), min_, max_));
    e.consumed = true;
}

void LinearKnob::onMouseRelease(MouseEvent& e)
{
    if (e.button != 0) return;
    dragging_ = false;
}

void LinearKnob::onMouseScroll(MouseEvent& e)
{
    float step = (max_ - min_) * 0.02f;
    setValue(std::clamp(value_ + e.scrollY * step, min_, max_));
    e.consumed = true;
}

// ═════════════════════════════════════════════════════════════════════════════
//  ADSRWidget
// ═════════════════════════════════════════════════════════════════════════════

ADSRWidget::ADSRWidget()
{
}

void ADSRWidget::setADSR(float a, float d, float s, float r)
{
    a_ = std::max(0.001f, a);
    d_ = std::max(0.001f, d);
    s_ = std::clamp(s, 0.0f, 1.0f);
    r_ = std::max(0.001f, r);
    markDirty();
}

ADSRWidget::Points ADSRWidget::computePoints(const Rect& area) const
{
    const float pad = 8.f;
    float ax = area.x + pad, aw = area.w - pad * 2;
    float ay = area.y + pad, ah = area.h - pad * 2;
    float bottom = ay + ah, top = ay;

    float sustainW = aw * 0.30f;
    float adsr_sum = a_ + d_ + r_;
    float timeW = aw * 0.70f;
    float scale = (adsr_sum > 0) ? timeW / adsr_sum : 1.f;

    float x0 = ax;
    float x1 = ax + a_ * scale;
    float x2 = x1 + d_ * scale;
    float x3 = x2 + sustainW;
    float x4 = x3 + r_ * scale;

    return { x0, bottom, x1, top, x2, top + (1.f - s_) * ah, x3, top + (1.f - s_) * ah, x4,
        bottom };
}

int ADSRWidget::hitHandle(float mx, float my) const
{
    auto p = computePoints(absoluteRect());
    struct H
    {
        float x, y;
    };
    H handles[] = { { p.x1, p.y1 }, { p.x2, p.y2 }, { p.x3, p.y3 } };
    float r2 = (kHandleR + 2) * (kHandleR + 2);
    for (int i = 0; i < 3; ++i)
    {
        float dx = mx - handles[i].x, dy = my - handles[i].y;
        if (dx * dx + dy * dy <= r2) return i;
    }
    return -1;
}

void ADSRWidget::paint(PaintContext& ctx)
{
    if (!visible_) return;
    const Rect b = absoluteRect();
    ctx.pushClip(b);

    ctx.fill.SetColor(bgColor_.r, bgColor_.g, bgColor_.b, 255);
    ctx.fillRect(b.x, b.y, b.w, b.h);

    auto p = computePoints(b);
    float bot = b.y + b.h - 8.f;

    // Fill under envelope (trapezoids)
    ctx.fill.SetColor(fillColor_.r, fillColor_.g, fillColor_.b, fillColor_.a);
    auto fillSeg = [&](float ax, float ay, float bx, float by)
    {
        ctx.fillTriangle(ax, ay, bx, by, ax, bot);
        ctx.fillTriangle(bx, by, bx, bot, ax, bot);
    };
    fillSeg(p.x0, p.y0, p.x1, p.y1);
    fillSeg(p.x1, p.y1, p.x2, p.y2);
    fillSeg(p.x2, p.y2, p.x3, p.y3);
    fillSeg(p.x3, p.y3, p.x4, p.y4);

    // Envelope lines
    ctx.line.SetColor(lineColor_.r, lineColor_.g, lineColor_.b, lineColor_.a);
    ctx.drawLine(p.x0, p.y0, p.x1, p.y1);
    ctx.drawLine(p.x1, p.y1, p.x2, p.y2);
    ctx.drawLine(p.x2, p.y2, p.x3, p.y3);
    ctx.drawLine(p.x3, p.y3, p.x4, p.y4);

    // Sustain divider (dashed vertical)
    ctx.line.SetColor(lineColor_.r, lineColor_.g, lineColor_.b, 60);
    for (float yy = p.y2; yy < bot; yy += 8.f)
    {
        float y2 = std::min(yy + 4.f, bot);
        ctx.drawLine(p.x2, yy, p.x2, y2);
    }

    // Handles with ring style
    struct HPos
    {
        float x, y;
    };
    HPos handles[] = { { p.x1, p.y1 }, { p.x2, p.y2 }, { p.x3, p.y3 } };
    for (int i = 0; i < 3; ++i)
    {
        bool active = (dragging_ == i);
        Color outer = active ? Color(255, 220, 80, 255) : Color(200, 200, 200, 255);
        ctx.fill.SetColor(outer.r, outer.g, outer.b, outer.a);
        ctx.fillCircle(handles[i].x, handles[i].y, kHandleR);
        ctx.fill.SetColor(bgColor_.r, bgColor_.g, bgColor_.b, 255);
        ctx.fillCircle(handles[i].x, handles[i].y, kHandleR - 2.f);
    }

    // Labels
    if (showLabels_)
    {
        float asc = setupFont(ctx, Color(160, 165, 170, 255), 9.f);
        char buf[32];
        numtext::cformat(buf, sizeof(buf), "A:%.0fms", a_ * 1000.f);
        ctx.font.Print(buf, p.x0 + 2, b.y + 4 + asc);

        numtext::cformat(buf, sizeof(buf), "D:%.0fms", d_ * 1000.f);
        ctx.font.Print(buf, p.x2 + 4, b.y + 4 + asc);

        numtext::cformat(buf, sizeof(buf), "S:%.0f%%", s_ * 100.f);
        ctx.font.Print(buf, p.x2 + 4, p.y2 - 14 + asc);

        numtext::cformat(buf, sizeof(buf), "R:%.0fms", r_ * 1000.f);
        ctx.font.Print(buf, p.x3 + 4, b.y + 4 + asc);
    }

    // Border
    ctx.line.SetColor(55, 60, 66, 255);
    ctx.lineRect(b.x, b.y, b.w, b.h);

    ctx.popClip();
}

void ADSRWidget::onMousePress(MouseEvent& e)
{
    if (e.button != 0) return;
    int h = hitHandle(e.x, e.y);
    if (h >= 0)
    {
        dragging_ = h;
        markDirty();
        e.consumed = true;
    }
}

void ADSRWidget::onMouseMove(MouseEvent& e)
{
    if (dragging_ < 0) return;
    // (short stages leave no room between two handles: the lower bound wins then, clamp may not be asked)
    const auto between = [](float v, float lo, float hi) { return Math::max2(lo, Math::min2(hi, v)); };
    const Rect b = absoluteRect();
    const float pad = 8.f;
    float aw = b.w - pad * 2, ah = b.h - pad * 2, ay = b.y + pad;
    float sustainW = aw * 0.30f, timeW = aw * 0.70f;
    float adsr_sum = a_ + d_ + r_;
    float scale = (adsr_sum > 0) ? timeW / adsr_sum : 1.f;
    float ax0 = b.x + pad;
    float x1 = ax0 + a_ * scale;
    float x2 = x1 + d_ * scale;
    float x3 = x2 + sustainW;
    if (!(scale > 0.0f) || !(ah > 0.0f)) return; // no room to drag in

    if (dragging_ == 0)
    {
        float nx = between(e.x, ax0 + 2, x2 - 2);
        a_ = std::max(0.001f, (nx - ax0) / scale);
    }
    else if (dragging_ == 1)
    {
        float nx = between(e.x, x1 + 2, x3 - 2);
        d_ = std::max(0.001f, (nx - x1) / scale);
        float ny = between(e.y, ay, ay + ah);
        s_ = std::clamp(1.f - (ny - ay) / ah, 0.f, 1.f);
    }
    else if (dragging_ == 2)
    {
        float nx = between(e.x, x3 + 2, ax0 + aw - 2);
        r_ = std::max(0.001f, (nx - x3) / scale);
    }
    markDirty();
    e.consumed = true;
    onChanged.emit(a_, d_, s_, r_); // (last: a handler may take the widget out of the tree)
}

void ADSRWidget::onMouseRelease(MouseEvent&)
{
    dragging_ = -1;
}

// ═════════════════════════════════════════════════════════════════════════════
//  VUMeter
// ═════════════════════════════════════════════════════════════════════════════

VUMeter::VUMeter()
{
    setChannelCount(2);
}

void VUMeter::setChannelCount(int n)
{
    levels_.resize(std::max(1, n));
    markDirty();
}

void VUMeter::setLevel(int ch, float level)
{
    if (ch < 0 || ch >= static_cast<int>(levels_.size())) return;
    auto& c = levels_[ch];
    c.level = std::clamp(level, 0.f, 1.f);
    if (c.level >= c.peak)
    {
        c.peak = c.level;
        c.peakTimer = 1.5f;
    }
    markDirty();
}

float VUMeter::level(int ch) const
{
    if (ch < 0 || ch >= static_cast<int>(levels_.size())) return 0.f;
    return levels_[ch].level;
}

void VUMeter::update(float dt)
{
    bool dirty = false;
    for (auto& c: levels_)
    {
        if (c.peakTimer > 0.f)
        {
            c.peakTimer -= dt;
            dirty = true;
        }
        if (c.peakTimer <= 0.f && c.peak > 0.f)
        {
            c.peak -= peakDecay_ * dt;
            if (c.peak < 0.f) c.peak = 0.f;
            dirty = true;
        }
    }
    if (dirty) markDirty();
}

Widget::Vec2f VUMeter::sizeHint() const
{
    int n = std::max(1, static_cast<int>(levels_.size()));
    int scaleW = showScale_ ? 28 : 0;
    if (orient_ == Orientation::Vertical)
    {
        int barW = 18;
        return { float(scaleW + n * barW + (n - 1) * barSpacing_ + 8), 120.f };
    }
    int barH = 18;
    return { 180.f, float(n * barH + (n - 1) * barSpacing_ + (showScale_ ? 16 : 0) + 8) };
}

void VUMeter::paintChannel(PaintContext& ctx, const Rect& bar, const Channel& ch) const
{
    const bool vert = (orient_ == Orientation::Vertical);

    ctx.fill.SetColor(30, 32, 36, 255);
    ctx.fillRect(bar.x, bar.y, bar.w, bar.h);

    const int segs = vert ? static_cast<int>(bar.h) / 3 : static_cast<int>(bar.w) / 3;
    if (segs < 1) return;

    for (int i = 0; i < segs; ++i)
    {
        float t = vert ? float(segs - 1 - i) / (segs - 1) : float(i) / (segs - 1);

        Color c = levelColor(t);
        if (t > ch.level) ctx.fill.SetColor(c.r / 4, c.g / 4, c.b / 4, 255);
        else
            ctx.fill.SetColor(c.r, c.g, c.b, 255);

        if (vert)
        {
            float segH = bar.h / segs;
            ctx.fillRect(bar.x, bar.y + i * segH + 0.5f, bar.w, segH - 1.f);
        }
        else
        {
            float segW = bar.w / segs;
            ctx.fillRect(bar.x + i * segW + 0.5f, bar.y, segW - 1.f, bar.h);
        }
    }

    // Peak hold
    if (peakHold_ && ch.peak > 0.f)
    {
        Color c = levelColor(ch.peak);
        ctx.fill.SetColor(c.r, c.g, c.b, 255);
        if (vert) ctx.fillRect(bar.x, bar.y + bar.h * (1.f - ch.peak), bar.w, 2);
        else
            ctx.fillRect(bar.x + bar.w * ch.peak, bar.y, 2, bar.h);
    }

    // Border
    ctx.line.SetColor(60, 60, 65, 255);
    ctx.lineRect(bar.x, bar.y, bar.w, bar.h);
}

void VUMeter::paint(PaintContext& ctx)
{
    if (!visible_) return;
    const Rect b = absoluteRect();
    ctx.pushClip(b);

    ctx.fill.SetColor(24, 26, 30, 255);
    ctx.fillRect(b.x, b.y, b.w, b.h);

    const bool vert = (orient_ == Orientation::Vertical);
    const int n = static_cast<int>(levels_.size());
    if (n == 0)
    {
        ctx.popClip();
        return;
    }

    const int scaleW = (showScale_ && vert) ? 28 : 0;
    const int scaleH = (showScale_ && !vert) ? 16 : 0;
    const float areaX = b.x + scaleW + 4;
    const float areaY = b.y + 4;
    const float areaW = b.w - scaleW - 8;
    const float areaH = b.h - scaleH - 8;

    // dB scale labels
    if (showScale_)
    {
        float asc = setupFont(ctx, Color(140, 140, 140, 255), 9.f);
        float marks[] = { 0.f, -6.f, -12.f, -18.f, -24.f, -36.f, -48.f };
        float lastPos = -9999.f;
        char tmp[8];
        for (float db: marks)
        {
            float lin = fromDB(db);
            if (vert)
            {
                float y = areaY + (1.f - lin) * areaH;
                if (y - lastPos < 12.f) continue;
                lastPos = y;
                snprintf(tmp, sizeof(tmp), "%d", static_cast<int>(db));
                ctx.font.Print(tmp, b.x + 2, y - 6 + asc);
            }
            else
            {
                float x = areaX + lin * areaW;
                if (x - lastPos < 24.f) continue;
                lastPos = x;
                snprintf(tmp, sizeof(tmp), "%d", static_cast<int>(db));
                ctx.font.Print(tmp, x - 4, b.y + areaH + 4 + asc);
            }
        }
    }

    // Bar layout
    float totalSpace = vert ? areaW : areaH;
    float barSize = (totalSpace - (n - 1) * barSpacing_) / n;
    barSize = std::max(4.f, barSize);

    for (int i = 0; i < n; ++i)
    {
        Rect bar;
        if (vert)
        {
            bar = { areaX + i * (barSize + barSpacing_), areaY, barSize, areaH };
        }
        else
        {
            bar = { areaX, areaY + i * (barSize + barSpacing_), areaW, barSize };
        }
        paintChannel(ctx, bar, levels_[i]);
    }

    ctx.popClip();
}

// ═════════════════════════════════════════════════════════════════════════════
//  SpectrumAnalyzer
// ═════════════════════════════════════════════════════════════════════════════

SpectrumAnalyzer::SpectrumAnalyzer()
{
    setBinCount(32);
}

void SpectrumAnalyzer::setBinCount(int n)
{
    bins_.resize(std::max(1, n));
    markDirty();
}

void SpectrumAnalyzer::setMagnitudes(const float* magnitudes, int count)
{
    int n = std::min(count, static_cast<int>(bins_.size()));
    for (int i = 0; i < n; ++i)
    {
        float v = std::clamp(magnitudes[i], 0.f, 1.f);
        auto& bin = bins_[i];
        bin.value = bin.value * smoothing_ + v * (1.f - smoothing_);
        if (bin.value >= bin.peak)
        {
            bin.peak = bin.value;
            bin.peakTimer = 1.2f;
        }
    }
    markDirty();
}

void SpectrumAnalyzer::setFreqLabels(const float* freqs, int count)
{
    freqLabels_.assign(freqs, freqs + count);
    markDirty();
}

void SpectrumAnalyzer::update(float dt)
{
    bool dirty = false;
    for (auto& bin: bins_)
    {
        if (bin.peakTimer > 0.f)
        {
            bin.peakTimer -= dt;
            dirty = true;
        }
        if (bin.peakTimer <= 0.f && bin.peak > 0.f)
        {
            bin.peak -= peakDecay_ * dt;
            if (bin.peak < 0.f) bin.peak = 0.f;
            dirty = true;
        }
    }
    if (dirty) markDirty();
}

void SpectrumAnalyzer::paint(PaintContext& ctx)
{
    if (!visible_) return;
    const Rect b = absoluteRect();
    ctx.pushClip(b);

    ctx.fill.SetColor(bgColor_.r, bgColor_.g, bgColor_.b, 255);
    ctx.fillRect(b.x, b.y, b.w, b.h);

    const int n = static_cast<int>(bins_.size());
    const float labelH = (showLabels_ && !freqLabels_.empty()) ? 14.f : 0.f;
    const float areaH = b.h - labelH - 4.f;
    const float areaY = b.y + 2.f;
    const float areaX = b.x + 2.f;
    const float areaW = b.w - 4.f;

    if (n == 0 || areaH <= 0 || areaW <= 0)
    {
        ctx.popClip();
        return;
    }

    // Grid lines at 25%, 50%, 75%
    ctx.line.SetColor(40, 44, 50, 255);
    for (float frac: { 0.25f, 0.5f, 0.75f })
    {
        float gy = areaY + areaH * (1.f - frac);
        ctx.drawLine(areaX, gy, areaX + areaW, gy);
    }

    float totalSpacing = barSpacing_ * (n - 1);
    float barW = std::max(1.f, (areaW - totalSpacing) / n);

    for (int i = 0; i < n; ++i)
    {
        float xi = areaX + i * (barW + barSpacing_);
        float v = bins_[i].value;
        float barH = v * areaH;

        // Dim background
        Color dim = lerpColor(colorLow_, colorHigh_, 0.5f);
        ctx.fill.SetColor(dim.r / 5, dim.g / 5, dim.b / 5, 255);
        ctx.fillRect(xi, areaY, barW, areaH - barH);

        // Lit bar
        if (barH > 0.5f)
        {
            Color c = lerpColor(colorLow_, colorHigh_, v);
            ctx.fill.SetColor(c.r, c.g, c.b, 255);
            ctx.fillRect(xi, areaY + areaH - barH, barW, barH);
        }

        // Peak hold
        if (peakHold_ && bins_[i].peak > 0.f)
        {
            Color pc = lerpColor(colorLow_, colorHigh_, bins_[i].peak);
            ctx.fill.SetColor(pc.r, pc.g, pc.b, 255);
            ctx.fillRect(xi, areaY + areaH - bins_[i].peak * areaH, barW, 2);
        }
    }

    // Frequency labels
    if (showLabels_ && !freqLabels_.empty())
    {
        float asc = setupFont(ctx, Color(130, 130, 130, 255), 9.f);
        int step = std::max(1, n / 8);
        char tmp[12];
        for (int i = 0; i < n; i += step)
        {
            float xi = areaX + i * (barW + barSpacing_);
            float hz = (i < static_cast<int>(freqLabels_.size())) ? freqLabels_[i]
                                                                  : (sampleRate_ * 0.5f * i / n);
            if (hz >= 1000.f) numtext::cformat(tmp, sizeof(tmp), "%.0fk", hz / 1000.f);
            else
                numtext::cformat(tmp, sizeof(tmp), "%.0f", hz);
            ctx.font.Print(tmp, xi, b.y + b.h - labelH + asc);
        }
    }

    // Border
    ctx.line.SetColor(55, 58, 65, 255);
    ctx.lineRect(b.x, b.y, b.w, b.h);

    ctx.popClip();
}

// ═════════════════════════════════════════════════════════════════════════════
//  WaveformView
// ═════════════════════════════════════════════════════════════════════════════

WaveformView::WaveformView()
{
}

void WaveformView::setSamples(const float* data, int count, int channels, float sampleRate)
{
    if (!data || count <= 0)
    {
        clearSamples();
        return;
    }
    channels_ = std::max(1, channels);
    sampleCount_ = count / channels_;
    sampleRate_ = sampleRate;
    samples_.assign(data, data + count);
    int below = sampleCount_;
    for (int level = 0; level < 3; ++level)
    {
        const int blocks = below / kPeakBlock; // (whole ones: the rest is read from the level below)
        ct::Vector<EnvPair>& to = peaks_[level];
        to.resize(static_cast<size_t>(blocks) * static_cast<size_t>(channels_));
        for (int b = 0; b < blocks; ++b)
            for (int ch = 0; ch < channels_; ++ch)
            {
                EnvPair p = { 1.0e30f, -1.0e30f };
                for (int k = b * kPeakBlock; k < (b + 1) * kPeakBlock; ++k)
                {
                    const size_t at = static_cast<size_t>(k) * static_cast<size_t>(channels_) + static_cast<size_t>(ch);
                    const float low = level ? peaks_[level - 1][at].mn : samples_[at], high = level ? peaks_[level - 1][at].mx : samples_[at];
                    if (low < p.mn) p.mn = low;
                    if (high > p.mx) p.mx = high;
                }
                to[static_cast<size_t>(b) * static_cast<size_t>(channels_) + static_cast<size_t>(ch)] = p;
            }
        below = blocks;
    }
    markDirty();
}

void WaveformView::clearSamples()
{
    samples_.clear();
    for (ct::Vector<EnvPair>& level: peaks_) level.clear();
    sampleCount_ = 0;
    channels_ = 1;
    markDirty();
}

void WaveformView::setLoopRegion(float start, float end)
{
    loopStart_ = std::clamp(start, 0.f, 1.f);
    loopEnd_ = std::clamp(end, 0.f, 1.f);
    hasLoop_ = true;
    markDirty();
}

void WaveformView::setViewRange(float start, float end)
{
    viewStart_ = Math::sane(start, viewStart_, 0.f, 0.999f); // (room for the least span)
    viewEnd_ = Math::max2(viewStart_ + 0.001f, Math::sane(end, viewEnd_, 0.f, 1.f));
    markDirty();
}

// The lowest and the highest of the samples s0 to s1 (both included) of a channel: whole blocks from the coarsest level that has
// them, the ends from the ones below. Samples that are not numbers are left out.
WaveformView::EnvPair WaveformView::peakBetween(int ch, int s0, int s1) const
{
    EnvPair p = { 1.0e30f, -1.0e30f };
    int from = s0, to = s1 + 1; // of the level being read: samples, then blocks of 64, 4096, 262144
    for (int level = 0; from < to; ++level)
    {
        const auto take = [&](int a, int b)
        {
            for (int k = a; k < b; ++k)
            {
                const size_t at = static_cast<size_t>(k) * static_cast<size_t>(channels_) + static_cast<size_t>(ch);
                const float low = level ? peaks_[level - 1][at].mn : samples_[at], high = level ? peaks_[level - 1][at].mx : samples_[at];
                if (low < p.mn) p.mn = low;
                if (high > p.mx) p.mx = high;
            }
        };
        const int blockFrom = (from + kPeakBlock - 1) / kPeakBlock, blockTo = to / kPeakBlock;
        if (level == 3 || blockFrom >= blockTo)
        {
            take(from, to);
            break;
        }
        take(from, blockFrom * kPeakBlock);
        take(blockTo * kPeakBlock, to);
        from = blockFrom;
        to = blockTo;
    }
    return p.mn <= p.mx ? p : EnvPair{ 0.0f, 0.0f };
}

void WaveformView::buildEnvelope(ct::Vector<EnvPair>& env, int ch, float vs, float ve, int pw) const
{
    env.clear();
    if (pw <= 0 || pw > 65536) return;
    env.resize(static_cast<size_t>(pw), EnvPair{ 0.f, 0.f });
    if (sampleCount_ <= 0) return;
    for (int px = 0; px < pw; ++px)
    {
        float t0 = vs + (ve - vs) * (float(px) / pw);
        float t1 = vs + (ve - vs) * (float(px + 1) / pw);
        int s0 = std::clamp(int(t0 * sampleCount_), 0, sampleCount_ - 1);
        int s1 = std::clamp(int(t1 * sampleCount_), s0, sampleCount_ - 1);
        env[px] = peakBetween(ch, s0, s1);
    }
}

void WaveformView::paint(PaintContext& ctx)
{
    if (!visible_) return;
    const Rect b = absoluteRect();
    ctx.pushClip(b);

    ctx.fill.SetColor(bgColor_.r, bgColor_.g, bgColor_.b, 255);
    ctx.fillRect(b.x, b.y, b.w, b.h);

    const int nch = std::max(1, channels_);
    float chH = b.h / nch;

    for (int ch = 0; ch < nch; ++ch)
    {
        float chY0 = b.y + ch * chH;
        float mid = chY0 + chH * 0.5f;

        if (showCentre_)
        {
            ctx.line.SetColor(50, 55, 60, 255);
            ctx.drawLine(b.x, mid, b.x + b.w, mid);
        }

        if (sampleCount_ > 0)
        {
            // Loop region highlight
            if (hasLoop_)
            {
                float lx0 = b.x + (loopStart_ - viewStart_) / (viewEnd_ - viewStart_) * b.w;
                float lx1 = b.x + (loopEnd_ - viewStart_) / (viewEnd_ - viewStart_) * b.w;
                ctx.fill.SetColor(waveColor_.r, waveColor_.g, waveColor_.b, 40);
                ctx.fillRect(lx0, chY0, lx1 - lx0, chH);
            }

            // Waveform envelope via vertical lines
            const int maxCols = 8192; // (one for each pixel: fewer left gaps in a wide view)
            const int pw = (b.w >= 1.f) ? static_cast<int>(std::min(static_cast<float>(maxCols), b.w)) : 0;
            const float colW = pw > 0 ? b.w / pw : 0.f;
            buildEnvelope(env_, ch, viewStart_, viewEnd_, pw);
            ctx.line.SetColor(waveColor_.r, waveColor_.g, waveColor_.b, 220);
            for (int px = 0; px < pw; ++px)
            {
                float top = mid - env_[px].mx * chH * 0.5f;
                float bottom = mid - env_[px].mn * chH * 0.5f;
                if (bottom <= top) bottom = top + 1.f;
                ctx.drawLine(b.x + (px + 0.5f) * colW, top, b.x + (px + 0.5f) * colW, bottom);
            }
        }
        else
        {
            ctx.fill.SetColor(50, 55, 60, 255);
            ctx.fillRect(b.x, mid, b.w, 1);
        }

        if (ch > 0)
        {
            ctx.line.SetColor(40, 44, 50, 255);
            ctx.drawLine(b.x, chY0, b.x + b.w, chY0);
        }
    }

    // Playhead
    float t = (playhead_ - viewStart_) / (viewEnd_ - viewStart_);
    if (t >= 0.f && t <= 1.f)
    {
        ctx.fill.SetColor(playheadColor_.r, playheadColor_.g, playheadColor_.b, 255);
        ctx.fillRect(b.x + t * b.w, b.y, 2, b.h);
    }

    // Border
    ctx.line.SetColor(60, 65, 70, 255);
    ctx.lineRect(b.x, b.y, b.w, b.h);

    ctx.popClip();
}

void WaveformView::onMousePress(MouseEvent& e)
{
    const Rect b = absoluteRect();
    if (e.button == 0) // left: scrubs the playhead
    {
        float t = std::clamp(viewStart_ + (e.x - b.x) / b.w * (viewEnd_ - viewStart_), 0.f, 1.f);
        playhead_ = t;
        dragging_ = true;
        markDirty();
        e.consumed = true;
        onScrub.emit(t); // (last: a handler may take the widget out of the tree)
    }
    else if (e.button == 1 || e.button == 2) // right or middle: pans the view
    {
        panning_ = true;
        panStartX_ = e.x - b.x;
        panVS_ = viewStart_;
        panVE_ = viewEnd_;
        e.consumed = true;
    }
}

void WaveformView::onMouseMove(MouseEvent& e)
{
    const Rect b = absoluteRect();
    if (dragging_)
    {
        float t = std::clamp(viewStart_ + (e.x - b.x) / b.w * (viewEnd_ - viewStart_), 0.f, 1.f);
        playhead_ = t;
        markDirty();
        onScrub.emit(t);
    }
    else if (panning_)
    {
        float dx = (e.x - b.x) - panStartX_;
        float dtpp = (panVE_ - panVS_) / b.w;
        float shift = -dx * dtpp;
        float span = panVE_ - panVS_;
        float ns = panVS_ + shift, ne = panVE_ + shift;
        if (ns < 0.f)
        {
            ns = 0.f;
            ne = span;
        }
        if (ne > 1.f)
        {
            ne = 1.f;
            ns = 1.f - span;
        }
        viewStart_ = ns;
        viewEnd_ = ne;
        markDirty();
    }
}

void WaveformView::onMouseRelease(MouseEvent&)
{
    dragging_ = false;
    panning_ = false;
}

void WaveformView::onMouseScroll(MouseEvent& e)
{
    const Rect b = absoluteRect();
    float t = viewStart_ + (e.x - b.x) / b.w * (viewEnd_ - viewStart_);
    float span = std::clamp((viewEnd_ - viewStart_) * (e.scrollY > 0 ? 0.85f : 1.f / 0.85f), 0.001f,
            1.f);
    float ns = t - (e.x - b.x) / b.w * span, ne = ns + span;
    if (ns < 0.f)
    {
        ns = 0.f;
        ne = span;
    }
    if (ne > 1.f)
    {
        ne = 1.f;
        ns = 1.f - span;
    }
    viewStart_ = ns;
    viewEnd_ = ne;
    markDirty();
    e.consumed = true;
}

// ═════════════════════════════════════════════════════════════════════════════
//  PianoRoll
// ═════════════════════════════════════════════════════════════════════════════

PianoRoll::PianoRoll()
{
    setPitchRange(48, 72);
}

// The beats a roll can hold: past this a float cannot tell one beat from the next, and a note or a view that far
// out only makes coordinates that overflow.
static constexpr float kMaxBeat = 1.0e9f;

// The grid the notes snap to, in beats: a note is put and moved on quarters of a beat, and its length is never under one.
static constexpr float kSnapStep = 0.25f;
// The pixels at the right end of a note that resize it instead of moving it (a very short note keeps two thirds
// of its width for moving).
static constexpr float kResizeEdge = 6.0f;

// The nearest line of the grid (the end of a note being resized goes to it).
static float snapNearest(float beat)
{
    return floorf(beat * 4.0f + 0.5f) * kSnapStep;
}

static bool inResizeEdge(const Rect& noteRect, float x)
{
    const float zone = Math::min2(kResizeEdge, noteRect.w * (1.0f / 3.0f));
    return x >= noteRect.x + noteRect.w - zone;
}

void PianoRoll::addNote(int pitch, float start, float length)
{
    // a note with a start or a length that is not a number would be a rectangle that is not a number
    if (Math::isNaN(start) || Math::isNaN(length)) return;
    pitch = std::clamp(pitch, -65536, 65536); // (far beyond any keyboard, and the row arithmetic below stays in the int)
    notes_.push_back({ pitch, Math::sane(start, 0.0f, -kMaxBeat, kMaxBeat), Math::sane(length, 0.01f, 0.01f, kMaxBeat) });
    notesChanged(notes_.size() - 1, notes_.size());
    markDirty();
}

void PianoRoll::addNote(int pitch, float start, float length, float velocity)
{
    const size_t before = notes_.size();
    addNote(pitch, start, length);
    if (notes_.size() == before) return; // (a note that is not a number is not added)
    notes_.back().velocity = Math::sane(velocity, 0.8f, 0.0f, 1.0f);
}

void PianoRoll::setNoteVelocity(int idx, float velocity)
{
    if (idx < 0 || idx >= static_cast<int>(notes_.size()) || Math::isNaN(velocity)) return;
    notes_[idx].velocity = Math::sane(velocity, notes_[idx].velocity, 0.0f, 1.0f);
    ++notesVersion_;
    markDirty();
}

void PianoRoll::removeNote(int idx)
{
    if (idx < 0 || idx >= static_cast<int>(notes_.size())) return;
    notes_.erase(notes_.begin() + idx);
    notesChanged(static_cast<size_t>(idx), notes_.size());
    if (draggingNote_ == idx) draggingNote_ = -1;
    else if (draggingNote_ > idx)
        --draggingNote_; // (the note being dragged is still the same one, one place down)
    if (idx < static_cast<int>(laneOrig_.size())) laneOrig_.erase(laneOrig_.begin() + idx); // (and so are the notes the lane has touched)
    const size_t at = static_cast<size_t>(idx);
    if (at < sel_.size())
    {
        selCount_ -= sel_[at];
        sel_.erase(sel_.begin() + idx);
        ++selVersion_;
    }
    if (at < selBefore_.size()) selBefore_.erase(selBefore_.begin() + idx);
    for (size_t k = 0; k < drag_.size();)
    {
        if (drag_[k].index == idx)
        {
            drag_.erase(drag_.begin() + k);
            continue;
        }
        if (drag_[k].index > idx) --drag_[k].index;
        ++k;
    }
    markDirty();
}

void PianoRoll::clearNotes()
{
    notes_.clear();
    notesChanged(0, 0);
    draggingNote_ = -1;
    laneOrig_.clear();
    sel_.clear();
    selBefore_.clear();
    selCount_ = 0;
    ++selVersion_;
    drag_.clear();
    markDirty();
}

void PianoRoll::notesChanged(size_t from, size_t to)
{
    ++notesVersion_;
    chunks_.resize((notes_.size() + kChunk - 1) / kChunk);
    for (size_t c = from / kChunk; c < chunks_.size() && c * kChunk < to; ++c) chunks_[c].known = false;
}

bool PianoRoll::skipChunk(size_t chunk, const Rect& ga, float x0, float x1, int low, int high) const
{
    NoteChunk& c = chunks_[chunk];
    if (!c.known)
    {
        const size_t first = chunk * kChunk;
        const size_t last = first + kChunk < notes_.size() ? first + kChunk : notes_.size();
        const PianoNote& n0 = notes_[first];
        c = { n0.start, n0.start + n0.length, n0.pitch, n0.pitch, true };
        for (size_t i = first + 1; i < last; ++i)
        {
            const PianoNote& n = notes_[i];
            c.start = Math::min2(c.start, n.start);
            c.end = Math::max2(c.end, n.start + n.length);
            c.low = Math::min2(c.low, n.pitch);
            c.high = Math::max2(c.high, n.pitch);
        }
    }
    // (a note is drawn at least 4 pixels wide; a pixel more for the rounding)
    return c.high < low || c.low > high || beatToX(c.start, ga) > x1 + 1.0f || beatToX(c.end, ga) + 5.0f < x0;
}

// Whether the picture is that of these numbers; if not it is empty and takes them.
bool PianoRoll::NotePicture::match(const float (&now)[15], unsigned notesVersion, unsigned selectionVersion)
{
    bool same = version == notesVersion && (oneByOne || selection == selectionVersion);
    for (int k = 0; k < 15; ++k)
    {
        same = same && key[k] == now[k];
        key[k] = now[k];
    }
    if (same) return true;
    version = notesVersion;
    selection = selectionVersion;
    oneByOne = false;
    notes.clear();
    runs.clear();
    lane.clear();
    return false;
}

void PianoRoll::setPitchRange(int lo, int hi)
{
    pitchLo_ = Math::clamp(lo, 0, 126);
    pitchHi_ = std::clamp(hi, pitchLo_ + 1, 127);
    markDirty();
}

// A view of the roll made of two numbers that may be anything: NaN keeps what the view has, the infinities and
// the enormous are clamped, and the end is always past the start (by 0.01 beats, or by what a float can tell apart
// at that distance), so that the beats of a pixel are never zero.
static void fixBeatRange(float& start, float& end, float keepStart, float keepEnd)
{
    start = Math::sane(start, keepStart, -kMaxBeat, kMaxBeat);
    end = Math::sane(end, keepEnd, -kMaxBeat, kMaxBeat);
    end = end > start + 0.01f ? end : start + 0.01f;
    if (!(end > start)) end = nextafterf(start, 1.0e30f);
}

void PianoRoll::setTimeRange(float s, float e)
{
    fixBeatRange(s, e, viewStart_, viewEnd_);
    viewStart_ = s;
    viewEnd_ = e;
    markDirty();
}

void PianoRoll::setPlayhead(float beat)
{
    playhead_ = Math::sane(beat, playhead_, -kMaxBeat, kMaxBeat);
    markDirty();
}

void PianoRoll::layout()
{
    Widget::layout();
}

Rect PianoRoll::keyArea() const
{
    const Rect b = absoluteRect();
    return { b.x, b.y, keyW_, b.h };
}

Rect PianoRoll::gridArea() const
{
    const Rect b = absoluteRect();
    return { b.x + keyW_, b.y, b.w - keyW_, b.h };
}

float PianoRoll::pitchToY(int pitch) const
{
    return pitchToY(pitch, gridArea());
}

// With the grid area given: the paint functions have it already, and gridArea() walks the parents of the widget
// (absoluteRect) every time it is asked, which is once for each row, line and note if each of them calls the one-argument form.
float PianoRoll::pitchToY(int pitch, const Rect& ga) const
{
    return ga.y + static_cast<float>(pitchHi_ - 1 - std::clamp(pitch, -65536, 65536)) * rowH_;
}

int PianoRoll::yToPitch(float y) const
{
    const Rect ga = gridArea();
    // (a pointer far out, or a rect that is not a number, must not make a float that does not fit an int)
    const int row = static_cast<int>(Math::sane((y - ga.y) / rowH_, 0.0f, -1.0e6f, 1.0e6f));
    return std::clamp(pitchHi_ - 1 - row, pitchLo_, pitchHi_ - 1);
}

float PianoRoll::beatToX(float beat) const
{
    return beatToX(beat, gridArea());
}

float PianoRoll::beatToX(float beat, const Rect& ga) const
{
    return ga.x + (beat - viewStart_) / (viewEnd_ - viewStart_) * ga.w;
}

float PianoRoll::xToBeat(float x) const
{
    return xToBeat(x, gridArea());
}

float PianoRoll::xToBeat(float x, const Rect& ga) const
{
    return viewStart_ + (x - ga.x) / ga.w * (viewEnd_ - viewStart_);
}

// The velocity lane: the strip along the bottom of the grid, as tall as asked but never more than half the roll, and
// not at all when what is left would be too small to draw bars in.
float PianoRoll::laneHeight(const Rect& ga) const
{
    if (!showLane_ || !(ga.h > 0.0f)) return 0.0f;
    const float h = Math::min2(laneH_, ga.h * 0.5f);
    return h >= 10.0f ? h : 0.0f;
}

// Where the bars of the lane stand: their feet 2 pixels over the bottom of the lane, the top of the tallest one 4 under
// its top edge (the lane is at least 10 pixels, so there are at least 4 pixels of velocity).
static constexpr float kLaneFoot = 2.0f;
static constexpr float kLaneHead = 4.0f;
// How many pixels from the pointer a bar is still under it.
static constexpr float kLaneReach = 2.0f;

Rect PianoRoll::noteRect(const PianoNote& n) const
{
    return noteRect(n, gridArea());
}

Rect PianoRoll::noteRect(const PianoNote& n, const Rect& ga) const
{
    float x = beatToX(n.start, ga);
    float x2 = beatToX(n.start + n.length, ga);
    float y = pitchToY(n.pitch, ga);
    return { x, y + 1, std::max(4.f, x2 - x - 1), rowH_ - 2 };
}

bool PianoRoll::isBlackKey(int pitch) const
{
    int pc = pitch % 12;
    return pc == 1 || pc == 3 || pc == 6 || pc == 8 || pc == 10;
}

void PianoRoll::paintKeys(PaintContext& ctx, const Rect& ka) const
{
    float asc = setupFont(ctx, Color(40, 40, 45, 255), 9.f);
    for (int p = pitchLo_; p < pitchHi_; ++p)
    {
        float y = pitchToY(p);
        bool black = isBlackKey(p);
        ctx.fill.SetColor(black ? 30 : 210, black ? 32 : 210, black ? 36 : 215, 255);
        ctx.fillRect(ka.x, y, ka.w, rowH_);
        ctx.fill.SetColor(90, 90, 95, 255);
        ctx.fillRect(ka.x, y + rowH_ - 1, ka.w, 1);

        if (p % 12 == 0 && showOctave_)
        {
            char buf[16];
            snprintf(buf, sizeof(buf), "C%d", p / 12 - 1);
            ctx.font.SetColor(black ? Color(180, 180, 185, 255) : Color(40, 40, 45, 255));
            ctx.font.Print(buf, ka.x + 2, y + (rowH_ - 9.f) * 0.5f + asc);
        }
    }
    ctx.fill.SetColor(60, 62, 66, 255);
    ctx.fillRect(ka.x + ka.w - 1, ka.y, 1, ka.h);
}

void PianoRoll::paintGrid(PaintContext& ctx, const Rect& ga) const
{
    for (int p = pitchLo_; p < pitchHi_; ++p)
    {
        float y = pitchToY(p, ga);
        ctx.fill.SetColor(isBlackKey(p) ? 22 : 30, isBlackKey(p) ? 24 : 32, isBlackKey(p) ? 28 : 36,
                255);
        ctx.fillRect(ga.x, y, ga.w, rowH_);
        ctx.fill.SetColor(40, 42, 46, 255);
        ctx.fillRect(ga.x, y + rowH_ - 1, ga.w, 1);
    }

    // The lines are counted before they are drawn (GridSteps.hpp): whole beats from the first one in view, never
    // more than there are pixels (a view of a million beats draws every few thousandth), so no time range and no
    // number of beats to a bar can make a loop that does not end or one that draws a line for every beat.
    const float bpb = bpb_ > 0 ? static_cast<float>(bpb_) : 1.0f;
    const float firstBeat = floorf(viewStart_);
    const GridMarks beats = gridMarks(firstBeat, viewEnd_, 1.0f, ga.w);
    for (int i = 0; i < beats.count; ++i)
    {
        const float beat = beats.first + static_cast<float>(i) * beats.step;
        if (beat > viewEnd_) break;
        float x = beatToX(beat, ga);
        if (x < ga.x || x > ga.x + ga.w) continue;
        bool isBar = (fmodf(beat, bpb) < 0.001f);
        ctx.fill.SetColor(isBar ? 70 : 45, isBar ? 74 : 48, isBar ? 80 : 54, 255);
        ctx.fillRect(x, ga.y, 1, ga.h);
    }

    // Bar numbers
    float asc = setupFont(ctx, Color(100, 104, 110, 255), 9.f);
    const GridMarks bars = gridMarks(firstBeat, viewEnd_, bpb, ga.w);
    for (int i = 0; i < bars.count; ++i)
    {
        const float beat = bars.first + static_cast<float>(i) * bars.step;
        if (beat > viewEnd_) break;
        float x = beatToX(beat, ga);
        if (x < ga.x || x > ga.x + ga.w) continue;
        const float bar = beat / bpb;
        if (!(bar > -1.0e9f && bar < 1.0e9f)) continue; // the number would not fit an int
        char buf[16];
        snprintf(buf, sizeof(buf), "%d", static_cast<int>(bar) + 1);
        ctx.font.Print(buf, x + 2, ga.y + 1 + asc);
    }
}

// ---- notes bounded by the pixels on screen ----
//
// A roll draws its notes one by one, six rectangles each, while it has no more notes than half the cells of what it shows (a
// cell is a pixel column of a pitch row): that is the picture of every ordinary roll, and the most it can ask of the draw list
// is 12 vertices for each cell of the view. With more notes than that the notes cannot be told apart anyway, and the roll draws
// what they cover: the notes that start in the same cell become one (from the first start to the last end, the loudest
// velocity), the cells that touch in a row become one run, and a run is drawn as a note. That is at most one note for every five
// pixels of a row, whatever the number of notes in the roll, and only the notes that reach the visible part are looked at.
// The velocity lane does the same with its bars (one for each pixel column, the tallest) above two notes for each column.

namespace
{

// The most pixel columns a frame of many notes counts (a wider roll counts wider cells).
constexpr int kMaxNoteCols = 4096;
// The notes a roll draws one by one, for each cell of the view.
constexpr float kNotesPerCell = 0.5f;
// The notes the lane draws a bar for, for each pixel column of the lane.
constexpr float kLaneNotesPerCol = 2.0f;

// Where the notes show: the part of the grid inside the clip, its pitch rows (counted from the top) and its columns.
struct NoteView
{
    float x0 = 0.0f, x1 = 0.0f, y0 = 0.0f, y1 = 0.0f;
    int row0 = 0, row1 = 0;
    int cols = 1;
    float colW = 1.0f;
};

// False when nothing of the grid is inside the clip (or the numbers say nothing).
bool noteView(const PaintContext& ctx, const Rect& ga, int rows, float rowH, NoteView& v)
{
    const Rect& c = ctx.clipRect();
    v.x0 = Math::max2(ga.x, c.x);
    v.x1 = Math::min2(ga.x + ga.w, c.x + c.w);
    v.y0 = Math::max2(ga.y, c.y);
    v.y1 = Math::min2(ga.y + ga.h, c.y + c.h);
    if (!(v.x1 > v.x0 && v.y1 > v.y0)) return false;
    v.row0 = static_cast<int>(Math::sane(floorf((v.y0 - ga.y) / rowH), 0.0f, 0.0f, static_cast<float>(rows)));
    v.row1 = static_cast<int>(Math::sane(ceilf((v.y1 - ga.y) / rowH), static_cast<float>(rows), 0.0f, static_cast<float>(rows)));
    if (v.row1 <= v.row0) return false;
    const float w = v.x1 - v.x0;
    v.cols = static_cast<int>(Math::sane(ceilf(w), 1.0f, 1.0f, static_cast<float>(kMaxNoteCols)));
    v.colW = w / static_cast<float>(v.cols);
    return true;
}

// The column of an x (the first or the last when it is outside).
int columnOf(const NoteView& v, float x)
{
    return static_cast<int>(Math::sane((x - v.x0) / v.colW, 0.0f, 0.0f, static_cast<float>(v.cols - 1)));
}

// What the notes that start in one cell cover.
struct NoteCell
{
    float x0 = 1.0e30f;  // the leftmost start
    float x1 = -1.0e30f; // the rightmost end (less than x0: nothing starts here)
    unsigned char vel = 0;
    bool selected = false;
};

// One note's rectangles: the body, the highlight along the top, the border.
void drawNoteBox(PaintContext& ctx, const Rect& nr, const Color& c, bool showVelocity, float velocity)
{
    const float opacity = showVelocity ? 0.35f + 0.65f * velocity : 1.0f;
    ctx.fill.SetColor(c.r, c.g, c.b, showVelocity ? static_cast<uint8_t>(c.a * opacity) : c.a);
    ctx.fillRect(nr.x, nr.y, nr.w, nr.h);

    // Top highlight
    ctx.fill.SetColor(static_cast<uint8_t>(Math::min2(255, c.r + 60)),
            static_cast<uint8_t>(Math::min2(255, c.g + 60)),
            static_cast<uint8_t>(Math::min2(255, c.b + 60)), 200);
    ctx.fillRect(nr.x, nr.y, nr.w, 2);

    // Border
    ctx.fill.SetColor(c.r / 2, c.g / 2, c.b / 2, 255);
    ctx.fillRect(nr.x, nr.y, nr.w, 1);
    ctx.fillRect(nr.x, nr.y + nr.h - 1, nr.w, 1);
    ctx.fillRect(nr.x, nr.y, 1, nr.h);
    ctx.fillRect(nr.x + nr.w - 1, nr.y, 1, nr.h);
}

} // namespace

// More notes than the roll has cells for: see the note above. First the notes that reach the visible part are picked out (a roll
// of a hundred thousand notes with a few in view is drawn as a roll of a few: one by one), and only when those are too many are
// they drawn as what they cover.
void PianoRoll::paintDenseNotes(PaintContext& ctx, const Rect& ga) const
{
    NoteView view;
    if (!noteView(ctx, ga, pitchHi_ - pitchLo_, rowH_, view)) return;
    const int rowsShown = view.row1 - view.row0;
    const float key[15] = { ga.x, ga.y, ga.w, ga.h, view.x0, view.x1, view.y0, view.y1, viewStart_, viewEnd_, rowH_, static_cast<float>(pitchLo_),
        static_cast<float>(pitchHi_), static_cast<float>(draggingNote_ >> 16), static_cast<float>(draggingNote_ & 0xFFFF) };
    if (!picture_.match(key, notesVersion_, selVersion_))
    {
        const float few = static_cast<float>(rowsShown) * static_cast<float>(view.cols) * kNotesPerCell;
        const int low = pitchHi_ - view.row1, high = pitchHi_ - view.row0 - 1;
        ct::Vector<NoteCell> cells;
        cells.resize(static_cast<size_t>(rowsShown) * static_cast<size_t>(view.cols));
        ct::Vector<int>& seen = picture_.notes;
        picture_.oneByOne = true;
        for (size_t i = 0; i < notes_.size(); ++i)
        {
            if (i % kChunk == 0 && skipChunk(i / kChunk, ga, view.x0, view.x1, low, high))
            {
                i += kChunk - 1;
                continue;
            }
            const PianoNote& n = notes_[i];
            if (n.pitch < low || n.pitch > high) continue;
            const float x = beatToX(n.start, ga);
            const float x2 = beatToX(n.start + n.length, ga);
            const float right = x + Math::max2(4.0f, x2 - x - 1.0f);
            if (!(right >= view.x0 && x <= view.x1)) continue; // (a position that is not a number is out)
            if (picture_.oneByOne)
            {
                seen.push_back(static_cast<int>(i));
                picture_.oneByOne = static_cast<float>(seen.size()) <= few;
            }
            if (static_cast<int>(i) == draggingNote_) continue; // (drawn on top of the rest, below)
            NoteCell& cell = cells[static_cast<size_t>(pitchHi_ - 1 - n.pitch - view.row0) * static_cast<size_t>(view.cols) + static_cast<size_t>(columnOf(view, x))];
            if (x < cell.x0) cell.x0 = x;
            if (right > cell.x1) cell.x1 = right;
            const unsigned char vel = static_cast<unsigned char>(Math::clamp(n.velocity, 0.0f, 1.0f) * 255.0f);
            if (vel > cell.vel) cell.vel = vel;
            if (isNoteSelected(static_cast<int>(i))) cell.selected = true;
        }
        if (!picture_.oneByOne)
        {
            seen.clear();
            for (int rr = 0; rr < rowsShown; ++rr)
            {
                const NoteCell* line = &cells[static_cast<size_t>(rr) * static_cast<size_t>(view.cols)];
                bool open = false;
                for (int c = 0; c < view.cols; ++c)
                {
                    if (!(line[c].x1 >= line[c].x0)) continue;
                    if (open && !(line[c].x0 > picture_.runs.back().x1))
                    {
                        NoteRun& run = picture_.runs.back();
                        run.x1 = Math::max2(run.x1, line[c].x1);
                        if (line[c].vel > run.vel) run.vel = line[c].vel;
                        run.selected = run.selected || line[c].selected;
                        continue;
                    }
                    open = true;
                    picture_.runs.push_back({ line[c].x0, line[c].x1, view.row0 + rr, line[c].vel, line[c].selected });
                }
            }
        }
    }
    if (picture_.oneByOne)
    {
        // in the order of the notes
        for (int i: picture_.notes)
        {
            const PianoNote& n = notes_[static_cast<size_t>(i)];
            drawNoteBox(ctx, noteRect(n, ga), i == draggingNote_ || isNoteSelected(i) ? noteSelColor_ : noteColor_, showVelocity_, n.velocity);
        }
        return;
    }
    for (const NoteRun& run: picture_.runs)
    {
        // (the edges are kept near the view: the rest is clipped anyway)
        const float left = Math::max2(run.x0, view.x0 - 2.0f);
        const float right = Math::min2(run.x1, view.x1 + 2.0f);
        const float y = ga.y + static_cast<float>(run.row) * rowH_ + 1.0f;
        drawNoteBox(ctx, Rect(left, y, right - left, rowH_ - 2.0f), run.selected ? noteSelColor_ : noteColor_, showVelocity_, static_cast<float>(run.vel) * (1.0f / 255.0f));
    }
    // the note being dragged, as it always is, on top
    if (draggingNote_ >= 0 && draggingNote_ < static_cast<int>(notes_.size()))
    {
        const PianoNote& n = notes_[static_cast<size_t>(draggingNote_)];
        if (n.pitch >= pitchLo_ && n.pitch < pitchHi_)
        {
            const Rect nr = noteRect(n, ga);
            if (!(nr.x + nr.w < ga.x || nr.x > ga.x + ga.w)) drawNoteBox(ctx, nr, noteSelColor_, showVelocity_, n.velocity);
        }
    }
}

// How the notes are drawn: false when there is nothing to draw (no notes, nothing of the grid in view) or when the roll has
// more notes than cells and has drawn them as what they cover; true when they are drawn one by one, the pitches in
// [from, to) being the ones whose rows reach into the visible part (a short roll, or a tall pitch range, has rows past its
// edge, and the notes in them are drawn nowhere). Kept out of line: inlined into paintNotes it cost the loop of an
// ordinary roll registers (some five instructions a note).
#if defined(_MSC_VER)
__declspec(noinline)
#elif defined(__GNUC__) || defined(__clang__)
__attribute__((noinline))
#endif
bool PianoRoll::notePitchesToDraw(PaintContext& ctx, const Rect& ga, int& from, int& to) const
{
    if (notes_.empty()) return false;
    NoteView view;
    if (!noteView(ctx, ga, pitchHi_ - pitchLo_, rowH_, view)) return false;
    const float cellCount = static_cast<float>(view.row1 - view.row0) * static_cast<float>(view.cols);
    if (static_cast<float>(notes_.size()) > cellCount * kNotesPerCell)
    {
        paintDenseNotes(ctx, ga);
        return false;
    }
    from = pitchHi_ - view.row1;
    to = pitchHi_ - view.row0;
    return true;
}

void PianoRoll::paintNotes(PaintContext& ctx, const Rect& ga) const
{
    int pitchFrom = 0, pitchTo = 0;
    if (!notePitchesToDraw(ctx, ga, pitchFrom, pitchTo)) return;
    for (int i = 0; i < static_cast<int>(notes_.size()); ++i)
    {
        if (i % static_cast<int>(kChunk) == 0 && skipChunk(static_cast<size_t>(i) / kChunk, ga, ga.x, ga.x + ga.w, pitchFrom, pitchTo - 1))
        {
            i += static_cast<int>(kChunk) - 1;
            continue;
        }
        const auto& n = notes_[i];
        if (n.pitch < pitchFrom || n.pitch >= pitchTo) continue;
        Rect nr = noteRect(n, ga);
        if (nr.x + nr.w < ga.x || nr.x > ga.x + ga.w) continue;

        bool active = i == draggingNote_ || isNoteSelected(i);
        Color c = active ? noteSelColor_ : noteColor_;
        const float opacity = showVelocity_ ? 0.35f + 0.65f * n.velocity : 1.0f;
        ctx.fill.SetColor(c.r, c.g, c.b, showVelocity_ ? static_cast<uint8_t>(c.a * opacity) : c.a);
        ctx.fillRect(nr.x, nr.y, nr.w, nr.h);

        // Top highlight
        ctx.fill.SetColor(static_cast<uint8_t>(std::min(255, c.r + 60)),
                static_cast<uint8_t>(std::min(255, c.g + 60)),
                static_cast<uint8_t>(std::min(255, c.b + 60)), 200);
        ctx.fillRect(nr.x, nr.y, nr.w, 2);

        // Border
        ctx.fill.SetColor(c.r / 2, c.g / 2, c.b / 2, 255);
        ctx.fillRect(nr.x, nr.y, nr.w, 1);
        ctx.fillRect(nr.x, nr.y + nr.h - 1, nr.w, 1);
        ctx.fillRect(nr.x, nr.y, 1, nr.h);
        ctx.fillRect(nr.x + nr.w - 1, nr.y, 1, nr.h);
    }
}

void PianoRoll::paintPlayhead(PaintContext& ctx, const Rect& ga) const
{
    float x = beatToX(playhead_, ga);
    if (x < ga.x || x > ga.x + ga.w) return;
    ctx.fill.SetColor(255, 200, 80, 220);
    ctx.fillRect(x, ga.y, 2, ga.h);
}

// The lane: its background, a line along its top and one half way up, and a bar at the start of each note that is in
// view in time. The notes the gesture in progress has touched are drawn in the colour of a note being dragged.
void PianoRoll::paintVelocityLane(PaintContext& ctx, const Rect& ga, float laneH) const
{
    const Rect lr(ga.x, ga.y + ga.h - laneH, ga.w, laneH);
    ctx.pushClip(lr);
    ctx.fill.SetColor(20, 22, 26, 255);
    ctx.fillRect(lr.x, lr.y, lr.w, lr.h);
    const float foot = lr.y + lr.h - kLaneFoot;
    const float usable = lr.h - kLaneFoot - kLaneHead;
    ctx.fill.SetColor(34, 36, 40, 255);
    ctx.fillRect(lr.x, foot - usable * 0.5f, lr.w, 1);
    ctx.fill.SetColor(55, 58, 65, 255);
    ctx.fillRect(lr.x, lr.y, lr.w, 1);

    const size_t touched = laneDrag_ ? laneOrig_.size() : 0;
    // With more notes than two for each pixel column the bars that start in a column are one (the tallest): the bars are 3 pixels
    // wide, so a column has no room for more than that, and the picture is the one the bars made over each other.
    const int laneCols = static_cast<int>(Math::sane(ceilf(lr.w), 1.0f, 1.0f, static_cast<float>(kMaxNoteCols)));
    if (static_cast<float>(notes_.size()) > static_cast<float>(laneCols) * kLaneNotesPerCol)
    {
        const float colW = lr.w / static_cast<float>(laneCols);
        const float key[15] = { ga.x, ga.w, lr.x, lr.w, viewStart_, viewEnd_, laneDrag_ ? 1.0f : 0.0f };
        ct::Vector<LaneCol>& columns = lanePicture_.lane;
        if (!lanePicture_.match(key, notesVersion_, selVersion_))
        {
            columns.resize(static_cast<size_t>(laneCols));
            for (size_t i = 0; i < notes_.size(); ++i)
            {
                if (i % kChunk == 0 && skipChunk(i / kChunk, ga, ga.x - 2.0f, ga.x + ga.w + 2.0f, INT_MIN, INT_MAX))
                {
                    i += kChunk - 1;
                    continue;
                }
                const PianoNote& n = notes_[i];
                const float x = beatToX(n.start, ga);
                if (!(x >= ga.x - 2.0f && x <= ga.x + ga.w + 2.0f)) continue;
                LaneCol& col = columns[static_cast<size_t>(Math::sane((x - lr.x) / colW, 0.0f, 0.0f, static_cast<float>(laneCols - 1)))];
                const float vel = Math::clamp(n.velocity, 0.0f, 1.0f);
                if (vel > col.vel)
                {
                    col.vel = vel;
                    col.x = x;
                }
                if ((i < touched && laneOrig_[i] >= 0.0f) || isNoteSelected(static_cast<int>(i))) col.touched = true;
            }
        }
        for (int k = 0; k < laneCols; ++k)
        {
            const LaneCol& col = columns[static_cast<size_t>(k)];
            if (col.vel < 0.0f) continue;
            const float h = Math::max2(2.0f, col.vel * usable);
            const Color c = col.touched ? noteSelColor_ : noteColor_;
            ctx.fill.SetColor(c.r, c.g, c.b, 255);
            ctx.fillRect(col.x - 1.0f, foot - h, 3.0f, h);
            ctx.fill.SetColor(static_cast<uint8_t>(c.r + (255 - c.r) / 2), static_cast<uint8_t>(c.g + (255 - c.g) / 2),
                    static_cast<uint8_t>(c.b + (255 - c.b) / 2), 255);
            ctx.fillRect(col.x - 1.0f, foot - h, 3.0f, 2.0f);
        }
        ctx.popClip();
        return;
    }
    // the selected bars go last, so that the other notes of a chord do not hide them
    const int passes = selCount_ > 0 ? 2 : 1;
    for (int pass = 0; pass < passes; ++pass)
        for (size_t i = 0; i < notes_.size(); ++i)
        {
            const bool picked = isNoteSelected(static_cast<int>(i));
            if (passes == 2 && picked != (pass == 1)) continue;
            const PianoNote& n = notes_[i];
            const float x = beatToX(n.start, ga);
            if (!(x >= ga.x - 2.0f && x <= ga.x + ga.w + 2.0f)) continue;
            const float h = Math::max2(2.0f, Math::clamp(n.velocity, 0.0f, 1.0f) * usable);
            const Color c = picked || (i < touched && laneOrig_[i] >= 0.0f) ? noteSelColor_ : noteColor_;
            ctx.fill.SetColor(c.r, c.g, c.b, 255);
            ctx.fillRect(x - 1.0f, foot - h, 3.0f, h);
            ctx.fill.SetColor(static_cast<uint8_t>(c.r + (255 - c.r) / 2), static_cast<uint8_t>(c.g + (255 - c.g) / 2),
                    static_cast<uint8_t>(c.b + (255 - c.b) / 2), 255);
            ctx.fillRect(x - 1.0f, foot - h, 3.0f, 2.0f);
        }
    ctx.popClip();
}

// The part of the key column beside the lane: no keys there, the name of the lane.
void PianoRoll::paintLaneKeys(PaintContext& ctx, const Rect& ka, float laneH) const
{
    const Rect lr(ka.x, ka.y + ka.h - laneH, ka.w, laneH);
    ctx.pushClip(lr);
    ctx.fill.SetColor(30, 32, 36, 255);
    ctx.fillRect(lr.x, lr.y, lr.w, lr.h);
    ctx.fill.SetColor(55, 58, 65, 255);
    ctx.fillRect(lr.x, lr.y, lr.w, 1);
    ctx.fillRect(lr.x + lr.w - 1, lr.y, 1, lr.h);
    const float asc = setupFont(ctx, Color(150, 154, 160, 255), 9.f);
    ctx.font.Print("Vel", lr.x + 4, lr.y + 4 + asc);
    ctx.popClip();
}

void PianoRoll::paint(PaintContext& ctx)
{
    if (!visible_) return;
    const Rect b = absoluteRect();
    const Rect ka = keyArea();
    const Rect ga = gridArea();

    ctx.pushClip(b);
    ctx.fill.SetColor(24, 26, 30, 255);
    ctx.fillRect(b.x, b.y, b.w, b.h);

    const float laneH = laneHeight(ga);
    ctx.pushClip(ga);
    paintGrid(ctx, ga);
    if (laneH > 0.0f)
    {
        // the notes stop where the lane begins
        ctx.pushClip(Rect(ga.x, ga.y, ga.w, ga.h - laneH));
        paintNotes(ctx, ga);
        ctx.popClip();
        paintVelocityLane(ctx, ga, laneH);
    }
    else
        paintNotes(ctx, ga);
    if (boxing_) paintSelectionBox(ctx, ga);
    paintPlayhead(ctx, ga);
    ctx.popClip();

    ctx.pushClip(ka);
    paintKeys(ctx, ka);
    if (laneH > 0.0f) paintLaneKeys(ctx, ka, laneH);
    ctx.popClip();

    // Border
    ctx.fill.SetColor(55, 58, 65, 255);
    ctx.fillRect(b.x, b.y, b.w, 1);
    ctx.fillRect(b.x, b.y + b.h - 1, b.w, 1);
    ctx.fillRect(b.x, b.y, 1, b.h);
    ctx.fillRect(b.x + b.w - 1, b.y, 1, b.h);

    ctx.popClip();
}

// The topmost note at (x, y) of those before `below`, -1: none.
int PianoRoll::noteUnder(const Rect& ga, float x, float y, int below) const
{
    const int pitch = pitchHi_ - 1 - static_cast<int>(Math::sane(floorf((y - ga.y) / rowH_), 0.0f, -1.0e6f, 1.0e6f));
    for (int i = below - 1; i >= 0; --i)
    {
        const size_t chunk = static_cast<size_t>(i) / kChunk;
        if ((i == below - 1 || static_cast<size_t>(i) % kChunk == kChunk - 1) && skipChunk(chunk, ga, x, x, pitch - 1, pitch + 1))
        {
            i = static_cast<int>(chunk * kChunk);
            continue;
        }
        const PianoNote& n = notes_[static_cast<size_t>(i)];
        if (n.pitch < pitch - 1 || n.pitch > pitch + 1) continue; // (the rows beside it: for the rounding)
        const Rect nr = noteRect(n, ga);
        if (x >= nr.x && x <= nr.x + nr.w && y >= nr.y && y <= nr.y + nr.h) return i;
    }
    return -1;
}

void PianoRoll::onMousePress(MouseEvent& e)
{
    if (!Math::isFinite(e.x) || !Math::isFinite(e.y)) return; // (a position that is not a number is no place in the grid)
    const Rect ga = gridArea();
    if (!(ga.w > 0.0f)) return; // no grid to point at (the keys take the whole width): a beat is a division by it
    if (e.x < ga.x || e.x > ga.x + ga.w || e.y < ga.y || e.y > ga.y + ga.h) return;

    // the velocity lane: the left button sets velocities, the middle one still pans, the notes' buttons do nothing there
    const float laneH = laneHeight(ga);
    if (laneH > 0.0f && e.y >= ga.y + ga.h - laneH && e.button != 2)
    {
        if (e.button == 0)
        {
            laneDrag_ = true;
            laneOrig_.clear();
            ++notesVersion_; // (none is touched)
            startLaneGroup(ga, e.x);
            sweepLane(e.x, e.y, e.x, e.y);
            laneLastX_ = e.x;
            laneLastY_ = e.y;
            e.consumed = true;
        }
        return;
    }

    if (e.button == 1) // right: removes the note under the pointer
    {
        for (int i = noteUnder(ga, e.x, e.y, static_cast<int>(notes_.size())); i >= 0; i = noteUnder(ga, e.x, e.y, i))
        {
            Rect nr = noteRect(notes_[i], ga);
            if (e.x >= nr.x && e.x <= nr.x + nr.w && e.y >= nr.y && e.y <= nr.y + nr.h)
            {
                const PianoNote gone = notes_[i];
                WidgetApp& app = WidgetApp::instance();
                const uint32_t seen = app.deletions();
                onNoteRemoved.emit(i);
                e.consumed = true;
                if (app.hasGone(this, seen)) return; // (a handler deleted the roll, or took it out of the tree: nothing of it is touched)
                const bool wasSelected = !selGesture_ && isNoteSelected(i);
                removeNote(i);
                if (app.emitGone(this, onNoteDeleted, i, gone)) return;
                if (wasSelected) noteSelectionChanged.emit();
                return;
            }
        }
        return;
    }

    if (e.button == 0) // left: picks a note to drag (or its right end to resize), or adds one
    {
        if (multi_)
        {
            // (a gesture whose release never came leaves nothing behind)
            drag_.clear();
            selBefore_ = sel_;
            reduce_ = boxPress_ = boxing_ = false;
            selGesture_ = true;
            pressX_ = boxX_ = e.x;
            pressY_ = boxY_ = e.y;
        }
        for (int i = noteUnder(ga, e.x, e.y, static_cast<int>(notes_.size())); i >= 0; i = noteUnder(ga, e.x, e.y, i))
        {
            Rect nr = noteRect(notes_[i], ga);
            if (e.x >= nr.x && e.x <= nr.x + nr.w && e.y >= nr.y && e.y <= nr.y + nr.h)
            {
                if (multi_)
                {
                    const bool was = isNoteSelected(i);
                    if (e.ctrl) markSelected(static_cast<size_t>(i), !was);
                    else if (e.shift)
                        markSelected(static_cast<size_t>(i), true);
                    else if (!was)
                    {
                        clearNoteSelection();
                        markSelected(static_cast<size_t>(i), true);
                    }
                    else
                        reduce_ = selCount_ > 1;
                    markDirty();
                    if (!isNoteSelected(i)) // (toggled off: nothing to drag)
                    {
                        draggingNote_ = -1;
                        newNotePitch_ = -1;
                        resizing_ = false;
                        e.consumed = true;
                        onNoteClicked.emit(i);
                        return;
                    }
                }
                draggingNote_ = i;
                dragStartPitch_ = notes_[i].pitch;
                dragStartBeat_ = notes_[i].start;
                dragStartLen_ = notes_[i].length;
                if (inResizeEdge(nr, e.x))
                {
                    // the end follows the pointer from where it was grabbed, not from where the pointer is
                    resizing_ = true;
                    dragOffBeat_ = xToBeat(e.x) - (notes_[i].start + notes_[i].length);
                    dragOffPitch_ = 0;
                    cursor_ = CursorType::SizeH;
                }
                else
                {
                    resizing_ = false;
                    dragOffBeat_ = xToBeat(e.x) - notes_[i].start;
                    dragOffPitch_ = yToPitch(e.y) - notes_[i].pitch;
                }
                if (multi_) startGroupDrag();
                onNoteClicked.emit(i);
                e.consumed = true;
                return;
            }
        }
        if (multi_ && (e.ctrl || e.shift))
        {
            boxPress_ = true;
            draggingNote_ = -1;
            e.consumed = true;
            return;
        }
        int pitch = yToPitch(e.y);
        float beat = std::floor(xToBeat(e.x) * 4.f) / 4.f;
        const size_t before = notes_.size();
        addNote(pitch, beat, kSnapStep);
        if (notes_.size() == before) // (a place that is not a beat: nothing was put)
        {
            e.consumed = true;
            return;
        }
        newNotePitch_ = pitch;
        newNoteStart_ = beat;
        draggingNote_ = static_cast<int>(notes_.size()) - 1;
        if (multi_)
        {
            clearNoteSelection();
            markSelected(static_cast<size_t>(draggingNote_), true);
        }
        // the rest of the gesture gives the new note its length: its end follows the pointer
        dragStartLen_ = kSnapStep;
        dragOffBeat_ = 0.f;
        dragOffPitch_ = 0;
        resizing_ = true;
        cursor_ = CursorType::SizeH;
        e.consumed = true;
    }

    if (e.button == 2) // middle: pans the view
    {
        panning_ = true;
        panStartX_ = e.x;
        panVS_ = viewStart_;
        panVE_ = viewEnd_;
        e.consumed = true;
    }
}

// The cursor for a pointer at (x, y) with no button down: the horizontal resize cursor over the right end of a
// note (the topmost one under the pointer, as a press would take it), the arrow elsewhere.
void PianoRoll::updateEdgeCursor(float x, float y)
{
    CursorType want = CursorType::Arrow;
    const Rect ga = gridArea();
    if (ga.w > 0.0f && x >= ga.x && x <= ga.x + ga.w && y >= ga.y && y <= ga.y + ga.h - laneHeight(ga))
    {
        const int i = noteUnder(ga, x, y, static_cast<int>(notes_.size()));
        if (i >= 0 && inResizeEdge(noteRect(notes_[static_cast<size_t>(i)], ga), x)) want = CursorType::SizeH;
    }
    cursor_ = want;
}

void PianoRoll::onMouseLeave()
{
    cursor_ = CursorType::Arrow;
    Widget::onMouseLeave();
}

void PianoRoll::onMouseMove(MouseEvent& e)
{
    if (!Math::isFinite(e.x) || !Math::isFinite(e.y)) return;
    if (laneDrag_)
    {
        sweepLane(laneLastX_, laneLastY_, e.x, e.y);
        laneLastX_ = e.x;
        laneLastY_ = e.y;
        e.consumed = true;
        return;
    }
    if (panning_)
    {
        const Rect ga = gridArea();
        if (!(ga.w > 0.0f)) return;
        float dx = e.x - panStartX_;
        float dtpp = (panVE_ - panVS_) / ga.w;
        float vs = panVS_ - dx * dtpp, ve = panVE_ - dx * dtpp;
        fixBeatRange(vs, ve, viewStart_, viewEnd_);
        viewStart_ = vs;
        viewEnd_ = ve;
        markDirty();
        return;
    }
    if (selGesture_ && (e.x - pressX_) * (e.x - pressX_) + (e.y - pressY_) * (e.y - pressY_) >= 9.0f) reduce_ = false;
    if (boxPress_)
    {
        boxX_ = e.x;
        boxY_ = e.y;
        boxing_ = boxing_ || (e.x - pressX_) * (e.x - pressX_) + (e.y - pressY_) * (e.y - pressY_) >= 9.0f;
        if (boxing_) markDirty();
        e.consumed = true;
        return;
    }
    if (draggingNote_ >= 0 && draggingNote_ < static_cast<int>(notes_.size()) && !drag_.empty())
    {
        dragGroup(e);
        return;
    }
    if (draggingNote_ >= 0 && draggingNote_ < static_cast<int>(notes_.size()))
    {
        if (resizing_)
        {
            const Rect ga = gridArea();
            if (!(ga.w > 0.0f)) return;
            PianoNote& n = notes_[draggingNote_];
            // the end goes to the nearest line of the grid, the length is never under one step
            const float end = snapNearest(xToBeat(e.x) - dragOffBeat_);
            const float len = Math::sane(end - n.start, n.length, kSnapStep, kMaxBeat);
            if (len != n.length)
            {
                n.length = len;
                notesChanged(static_cast<size_t>(draggingNote_), static_cast<size_t>(draggingNote_) + 1);
                markDirty();
            }
            e.consumed = true;
            return;
        }
        float beat = std::max(0.f, std::floor((xToBeat(e.x) - dragOffBeat_) * 4.f) / 4.f);
        beat = Math::sane(beat, notes_[draggingNote_].start, 0.0f, kMaxBeat); // (a pointer far out is not a start of 1e30)
        int pitch = std::clamp(yToPitch(e.y) - dragOffPitch_, pitchLo_, pitchHi_ - 1);
        notes_[draggingNote_].start = beat;
        notes_[draggingNote_].pitch = pitch;
        notesChanged(static_cast<size_t>(draggingNote_), static_cast<size_t>(draggingNote_) + 1);
        markDirty();
        e.consumed = true;
        return;
    }
    updateEdgeCursor(e.x, e.y);
}

// A press on the bar of a selected note, with others selected too, moves the velocities of all of them together.
void PianoRoll::startLaneGroup(const Rect& ga, float x)
{
    laneGroup_ = false;
    if (selCount_ < 2) return;
    float nearest = kLaneReach;
    for (size_t i = 0; i < sel_.size() && i < notes_.size(); ++i)
    {
        if (!sel_[i]) continue;
        const float d = fabsf(beatToX(notes_[i].start, ga) - x);
        if (!(d <= nearest)) continue; // (of two as near, the later one, which is on top)
        nearest = d;
        laneBase_ = notes_[i].velocity;
        laneGroup_ = true;
    }
}

// The pointer went from (x0, y0) to (x1, y1) with the button down in the lane: every note whose bar is within reach of
// that path gets the velocity of the pointer's height at the bar's place on it.
void PianoRoll::sweepLane(float x0, float y0, float x1, float y1)
{
    const Rect ga = gridArea();
    if (!(ga.w > 0.0f)) return;
    const float laneH = laneHeight(ga);
    if (!(laneH > 0.0f)) return; // (the lane was hidden under the gesture)
    const float foot = ga.y + ga.h - kLaneFoot;
    const float usable = laneH - kLaneFoot - kLaneHead;
    if (laneGroup_)
    {
        // by what the pointer is above or below the bar that was taken, each from where it was and up to its limits
        const float delta = Math::clamp((foot - y1) / usable, 0.0f, 1.0f) - laneBase_;
        bool moved = false;
        for (size_t i = 0; i < sel_.size() && i < notes_.size(); ++i)
        {
            if (!sel_[i]) continue;
            const float was = i < laneOrig_.size() && laneOrig_[i] >= 0.0f ? laneOrig_[i] : notes_[i].velocity;
            const float v = Math::clamp(was + delta, 0.0f, 1.0f);
            if (notes_[i].velocity == v) continue;
            if (laneOrig_.size() < notes_.size()) laneOrig_.resize(notes_.size(), -1.0f);
            laneOrig_[i] = was;
            notes_[i].velocity = v;
            moved = true;
        }
        if (moved)
        {
            ++notesVersion_;
            markDirty();
        }
        return;
    }
    // only the bars in view can be reached, whatever the pointer does outside the lane
    const float xa = Math::clamp(Math::min2(x0, x1), ga.x, ga.x + ga.w) - kLaneReach;
    const float xb = Math::clamp(Math::max2(x0, x1), ga.x, ga.x + ga.w) + kLaneReach;
    const float beatA = xToBeat(xa, ga), beatB = xToBeat(xb, ga);
    bool changed = false;
    for (size_t i = 0; i < notes_.size(); ++i)
    {
        if (i % kChunk == 0 && skipChunk(i / kChunk, ga, xa, xb, INT_MIN, INT_MAX))
        {
            i += kChunk - 1;
            continue;
        }
        const float start = notes_[i].start;
        if (!(start >= beatA && start <= beatB)) continue;
        // the pointer's height where the path is at the bar (the end of the path for a path that goes nowhere across)
        const float bx = beatToX(start, ga);
        const float t = x1 != x0 ? Math::clamp((bx - x0) / (x1 - x0), 0.0f, 1.0f) : 1.0f;
        const float v = Math::clamp((foot - (y0 + (y1 - y0) * t)) / usable, 0.0f, 1.0f);
        if (notes_[i].velocity == v) continue;
        if (laneOrig_.size() < notes_.size()) laneOrig_.resize(notes_.size(), -1.0f);
        if (laneOrig_[i] < 0.0f) laneOrig_[i] = notes_[i].velocity;
        notes_[i].velocity = v;
        ++notesVersion_;
        changed = true;
    }
    if (changed) markDirty();
}

// The button went up after a gesture in the lane: one signal for each note that ended with another velocity than it had.
bool PianoRoll::endLaneGesture()
{
    laneDrag_ = false;
    ++notesVersion_;
    ct::Vector<float> orig;
    orig.swap(laneOrig_); // (the memory goes at the end of this function)
    ct::Vector<int> changed;
    const size_t n = orig.size() < notes_.size() ? orig.size() : notes_.size();
    for (size_t i = 0; i < n; ++i)
        if (orig[i] >= 0.0f && notes_[i].velocity != orig[i]) changed.push_back(static_cast<int>(i));
    // from the highest index down, and each checked against the notes as the handlers before it left them; a handler that
    // deleted the roll (or took it out of the tree) ends it: true
    WidgetApp& app = WidgetApp::instance();
    for (size_t k = changed.size(); k > 0; --k)
        if (changed[k - 1] < static_cast<int>(notes_.size()))
        {
            const uint32_t seen = app.deletions();
            onNoteVelocityChanged.emit(changed[k - 1]);
            if (app.hasGone(this, seen)) return true;
        }
    return false;
}

void PianoRoll::onMouseRelease(MouseEvent& e)
{
    if (laneDrag_ && endLaneGesture()) return;
    if (selGesture_)
    {
        endSelectGesture(e);
        return;
    }
    // what the gesture was, before the handlers of the signals get to change the notes
    const int index = draggingNote_;
    const bool created = newNotePitch_ >= 0;
    const bool resizing = resizing_;
    bool moved = false, resized = false;
    const bool valid = index >= 0 && index < static_cast<int>(notes_.size());
    PianoNote told = {};
    if (valid)
    {
        told = notes_[index];
        if (resizing) resized = !created && told.length != dragStartLen_;
        else
            moved = !created && (told.pitch != dragStartPitch_ || told.start != dragStartBeat_);
    }
    // the roll is idle again before any handler runs: one that deletes the roll leaves nothing half done
    draggingNote_ = -1;
    newNotePitch_ = -1;
    resizing_ = false;
    panning_ = false;
    WidgetApp& app = WidgetApp::instance();
    const uint32_t seen = app.deletions();
    if (valid)
    {
        onNoteAdded.emit(told.pitch, told.start, told.length);
        if (app.hasGone(this, seen)) return;
    }
    updateEdgeCursor(e.x, e.y);
    // after the roll is idle again; the notes may have changed under the first handler
    if (index >= 0 && index < static_cast<int>(notes_.size()))
    {
        if (created) onNoteCreated.emit(index);
        else if (resized)
            onNoteResized.emit(index);
        else if (moved)
            onNoteMoved.emit(index);
    }
}

// ---- selection (multiSelect) ----

void PianoRoll::setMultiSelect(bool on)
{
    acceptsFocus_ = on;
    if (multi_ == on) return;
    multi_ = on;
    if (!on)
    {
        clearNoteSelection();
        drag_.clear();
        selBefore_.clear();
        selGesture_ = reduce_ = boxPress_ = boxing_ = false;
    }
    markDirty();
}

void PianoRoll::markSelected(size_t idx, bool on)
{
    if (idx >= notes_.size() || isNoteSelected(static_cast<int>(idx)) == on) return;
    if (idx >= sel_.size()) sel_.resize(notes_.size(), 0);
    sel_[idx] = on ? 1 : 0;
    selCount_ += on ? 1 : -1;
    ++selVersion_;
}

bool PianoRoll::selectionDiffers() const
{
    const size_t n = sel_.size() > selBefore_.size() ? sel_.size() : selBefore_.size();
    for (size_t i = 0; i < n; ++i)
        if ((i < sel_.size() && sel_[i]) != (i < selBefore_.size() && selBefore_[i])) return true;
    return false;
}

void PianoRoll::selectedNotes(ct::Vector<int>& out) const
{
    out.clear();
    for (size_t i = 0; i < sel_.size(); ++i)
        if (sel_[i]) out.push_back(static_cast<int>(i));
}

void PianoRoll::setSelectedNotes(const ct::Vector<int>& indices)
{
    if (!multi_) return;
    ct::Vector<unsigned char> next;
    next.resize(notes_.size(), 0);
    int count = 0;
    for (int i: indices)
        if (i >= 0 && static_cast<size_t>(i) < notes_.size() && !next[static_cast<size_t>(i)])
        {
            next[static_cast<size_t>(i)] = 1;
            ++count;
        }
    bool same = count == selCount_;
    for (size_t i = 0; same && i < next.size(); ++i) same = (next[i] != 0) == isNoteSelected(static_cast<int>(i));
    if (!same)
    {
        sel_.swap(next);
        selCount_ = count;
        ++selVersion_;
        markDirty();
    }
    if (selGesture_) selBefore_ = sel_; // (not the gesture's doing)
}

void PianoRoll::selectAllNotes()
{
    if (!multi_) return;
    if (static_cast<size_t>(selCount_) != notes_.size())
    {
        sel_.resize(notes_.size(), 0);
        for (size_t i = 0; i < sel_.size(); ++i) sel_[i] = 1;
        selCount_ = static_cast<int>(sel_.size());
        ++selVersion_;
        markDirty();
    }
    if (selGesture_) selBefore_ = sel_;
}

void PianoRoll::clearNoteSelection()
{
    if (selCount_ == 0) return;
    sel_.clear();
    selCount_ = 0;
    ++selVersion_;
    markDirty();
}

// The selected notes as they are now, and how far the group reaches.
void PianoRoll::startGroupDrag()
{
    drag_.clear();
    drag_.reserve(static_cast<size_t>(selCount_));
    for (size_t i = 0; i < sel_.size() && i < notes_.size(); ++i)
    {
        if (!sel_[i]) continue;
        const PianoNote& n = notes_[i];
        if (drag_.empty())
        {
            dragMinStart_ = dragMaxStart_ = n.start;
            dragMinPitch_ = dragMaxPitch_ = n.pitch;
        }
        dragMinStart_ = Math::min2(dragMinStart_, n.start);
        dragMaxStart_ = Math::max2(dragMaxStart_, n.start);
        dragMinPitch_ = Math::min2(dragMinPitch_, n.pitch);
        dragMaxPitch_ = Math::max2(dragMaxPitch_, n.pitch);
        drag_.push_back({ static_cast<int>(i), n });
    }
}

// The group goes where the pressed note would go alone, as far as all of it can.
void PianoRoll::dragGroup(MouseEvent& e)
{
    const Rect ga = gridArea();
    if (!(ga.w > 0.0f)) return;
    e.consumed = true;
    float dBeat = 0.0f, dLen = 0.0f;
    int dPitch = 0;
    if (resizing_)
    {
        const float end = snapNearest(xToBeat(e.x) - dragOffBeat_);
        const float len = Math::sane(end - dragStartBeat_, notes_[static_cast<size_t>(draggingNote_)].length, kSnapStep, kMaxBeat);
        dLen = len - dragStartLen_;
    }
    else
    {
        float beat = Math::max2(0.0f, floorf((xToBeat(e.x) - dragOffBeat_) * 4.0f) * kSnapStep);
        beat = Math::sane(beat, dragStartBeat_, 0.0f, kMaxBeat);
        const int pitch = Math::clamp(yToPitch(e.y) - dragOffPitch_, pitchLo_, pitchHi_ - 1);
        // (a note that is already outside the limits is not pushed, it just goes no further out)
        dBeat = Math::clamp(beat - dragStartBeat_, Math::min2(0.0f, -dragMinStart_), Math::max2(0.0f, kMaxBeat - dragMaxStart_));
        dPitch = Math::clamp(pitch - dragStartPitch_, Math::min2(0, -dragMinPitch_), Math::max2(0, 127 - dragMaxPitch_));
    }
    bool changed = false;
    for (const NoteDrag& d: drag_)
    {
        PianoNote& n = notes_[static_cast<size_t>(d.index)];
        const float start = resizing_ ? n.start : d.was.start + dBeat;
        const int pitch = resizing_ ? n.pitch : d.was.pitch + dPitch;
        float len = n.length;
        if (resizing_) len = dLen != 0.0f ? Math::clamp(d.was.length + dLen, kSnapStep, kMaxBeat) : d.was.length;
        if (start == n.start && pitch == n.pitch && len == n.length) continue;
        n.start = start;
        n.pitch = pitch;
        n.length = len;
        chunks_[static_cast<size_t>(d.index) / kChunk].known = false;
        changed = true;
    }
    if (!changed) return;
    reduce_ = false;
    ++notesVersion_;
    markDirty();
}

void PianoRoll::endSelectGesture(MouseEvent& e)
{
    if (boxPress_ && e.button != 0) // (the box is the left button's)
    {
        e.consumed = true;
        return;
    }
    if (boxing_)
    {
        const Rect ga = gridArea();
        const float x0 = Math::max2(Math::min2(pressX_, boxX_), ga.x), x1 = Math::min2(Math::max2(pressX_, boxX_), ga.x + ga.w);
        const float y0 = Math::max2(Math::min2(pressY_, boxY_), ga.y),
                    y1 = Math::min2(Math::max2(pressY_, boxY_), ga.y + ga.h - laneHeight(ga));
        const int high = pitchHi_ - 1 - static_cast<int>(Math::sane(floorf((y0 - ga.y) / rowH_), 0.0f, -1.0e6f, 1.0e6f));
        const int low = pitchHi_ - 1 - static_cast<int>(Math::sane(floorf((y1 - ga.y) / rowH_), 0.0f, -1.0e6f, 1.0e6f));
        for (size_t i = 0; x1 >= x0 && y1 >= y0 && i < notes_.size(); ++i)
        {
            if (i % kChunk == 0 && skipChunk(i / kChunk, ga, x0, x1, low, high))
            {
                i += kChunk - 1;
                continue;
            }
            if (notes_[i].pitch < low || notes_[i].pitch > high) continue;
            const Rect nr = noteRect(notes_[i], ga);
            if (nr.x <= x1 && nr.x + nr.w >= x0 && nr.y <= y1 && nr.y + nr.h >= y0) markSelected(i, true);
        }
        markDirty();
    }
    const int index = draggingNote_;
    const bool created = newNotePitch_ >= 0;
    const bool resizing = resizing_;
    const bool valid = index >= 0 && index < static_cast<int>(notes_.size());
    const PianoNote told = valid ? notes_[static_cast<size_t>(index)] : PianoNote{};
    if (reduce_ && valid)
    {
        clearNoteSelection();
        markSelected(static_cast<size_t>(index), true);
    }
    ct::Vector<int> changed; // highest first
    for (size_t k = drag_.size(); k > 0; --k)
    {
        const NoteDrag& d = drag_[k - 1];
        const PianoNote& n = notes_[static_cast<size_t>(d.index)];
        if (resizing ? n.length != d.was.length : (n.pitch != d.was.pitch || n.start != d.was.start)) changed.push_back(d.index);
    }
    const bool selection = selectionDiffers();
    draggingNote_ = -1;
    newNotePitch_ = -1;
    resizing_ = false;
    panning_ = false;
    drag_.clear();
    selBefore_.clear();
    selGesture_ = reduce_ = boxPress_ = boxing_ = false;
    markDirty();

    WidgetApp& app = WidgetApp::instance();
    if (valid && app.emitGone(this, onNoteAdded, told.pitch, told.start, told.length)) return;
    updateEdgeCursor(e.x, e.y);
    if (created)
    {
        if (valid && index < static_cast<int>(notes_.size()) && app.emitGone(this, onNoteCreated, index)) return;
    }
    else
        for (int i: changed)
            if (i < static_cast<int>(notes_.size()) && app.emitGone(this, resizing ? onNoteResized : onNoteMoved, i)) return;
    if (selection) noteSelectionChanged.emit();
}

// Escape during a drag: the notes, the velocities and the selection as they were when the button went down.
void PianoRoll::cancelGesture()
{
    if (laneDrag_)
    {
        for (size_t i = 0; i < laneOrig_.size() && i < notes_.size(); ++i)
            if (laneOrig_[i] >= 0.0f) notes_[i].velocity = laneOrig_[i];
        laneOrig_.clear();
        laneDrag_ = false;
        ++notesVersion_;
    }
    for (const NoteDrag& d: drag_)
    {
        notes_[static_cast<size_t>(d.index)] = d.was;
        chunks_[static_cast<size_t>(d.index) / kChunk].known = false;
    }
    if (!drag_.empty()) ++notesVersion_;
    drag_.clear();
    const bool created = newNotePitch_ >= 0;
    const int index = draggingNote_;
    draggingNote_ = -1;
    newNotePitch_ = -1;
    resizing_ = false;
    if (created && index >= 0) removeNote(index); // (nobody has been told of it)
    if (selGesture_)
    {
        sel_ = selBefore_;
        selCount_ = 0;
        for (unsigned char s: sel_) selCount_ += s;
        ++selVersion_;
    }
    selBefore_.clear();
    selGesture_ = reduce_ = boxPress_ = boxing_ = false;
    cursor_ = CursorType::Arrow;
    markDirty();
}

void PianoRoll::deleteSelected()
{
    WidgetApp& app = WidgetApp::instance();
    ct::Vector<int> picked;
    selectedNotes(picked);
    if (onNoteRemoved.empty() && onNoteDeleted.empty())
    {
        // nobody to tell note by note: one pass, however many go
        size_t to = 0;
        for (size_t i = 0; i < notes_.size(); ++i)
            if (!isNoteSelected(static_cast<int>(i))) notes_[to++] = notes_[i];
        while (notes_.size() > to) notes_.pop_back();
        clearNoteSelection();
        notesChanged(0, notes_.size());
        markDirty();
    }
    else
    {
        for (size_t k = picked.size(); k > 0; --k)
        {
            const int i = picked[k - 1];
            if (i >= static_cast<int>(notes_.size()) || !isNoteSelected(i)) continue; // (a handler changed them)
            const PianoNote gone = notes_[static_cast<size_t>(i)];
            if (app.emitGone(this, onNoteRemoved, i)) return;
            removeNote(i);
            if (app.emitGone(this, onNoteDeleted, i, gone)) return;
        }
    }
    noteSelectionChanged.emit();
}

void PianoRoll::duplicateSelected()
{
    ct::Vector<int> picked;
    selectedNotes(picked);
    float first = kMaxBeat, last = -kMaxBeat;
    for (int i: picked)
    {
        const PianoNote& n = notes_[static_cast<size_t>(i)];
        first = Math::min2(first, n.start);
        last = Math::max2(last, n.start + n.length);
    }
    const float shift = Math::max2(1.0f, ceilf(last - first - 0.001f));
    const size_t base = notes_.size();
    for (int i: picked)
    {
        PianoNote n = notes_[static_cast<size_t>(i)];
        n.start = Math::min2(n.start + shift, kMaxBeat);
        notes_.push_back(n);
    }
    notesChanged(base, notes_.size());
    clearNoteSelection();
    for (size_t i = base; i < notes_.size(); ++i) markSelected(i, true);
    markDirty();
    WidgetApp& app = WidgetApp::instance();
    for (size_t i = notes_.size(); i > base; --i)
        if (i <= notes_.size() && app.emitGone(this, onNoteCreated, static_cast<int>(i - 1))) return;
    noteSelectionChanged.emit();
}

void PianoRoll::nudgeSelected(float beats, int pitches)
{
    startGroupDrag();
    beats = Math::clamp(beats, Math::min2(0.0f, -dragMinStart_), Math::max2(0.0f, kMaxBeat - dragMaxStart_));
    pitches = Math::clamp(pitches, Math::min2(0, -dragMinPitch_), Math::max2(0, 127 - dragMaxPitch_));
    ct::Vector<int> changed;
    for (size_t k = drag_.size(); k > 0 && (beats != 0.0f || pitches != 0); --k)
    {
        const int i = drag_[k - 1].index;
        notes_[static_cast<size_t>(i)].start += beats;
        notes_[static_cast<size_t>(i)].pitch += pitches;
        chunks_[static_cast<size_t>(i) / kChunk].known = false;
        changed.push_back(i);
    }
    drag_.clear();
    if (changed.empty()) return;
    ++notesVersion_;
    markDirty();
    WidgetApp& app = WidgetApp::instance();
    for (int i: changed)
        if (i < static_cast<int>(notes_.size()) && app.emitGone(this, onNoteMoved, i)) return;
}

void PianoRoll::onKeyPress(KeyEvent& e)
{
    if (!multi_ || !focused_ || !isEnabledInTree() || e.alt) return;
    const bool gesture = selGesture_ || laneDrag_ || draggingNote_ >= 0;
    if (e.key == ig::retained::Key::Escape)
    {
        if (gesture)
        {
            e.consumed = true;
            cancelGesture();
        }
        else if (selCount_ > 0)
        {
            e.consumed = true;
            clearNoteSelection();
            noteSelectionChanged.emit();
        }
        return;
    }
    const bool all = e.ctrl && e.key == ig::retained::Key::A;
    const bool duplicate = e.ctrl && e.key == ig::retained::Key::D;
    const bool remove = !e.ctrl && (e.key == ig::retained::Key::Delete || e.key == ig::retained::Key::Backspace);
    float beats = 0.0f;
    int pitches = 0;
    if (!e.ctrl)
    {
        if (e.key == ig::retained::Key::Left) beats = -kSnapStep;
        else if (e.key == ig::retained::Key::Right)
            beats = kSnapStep;
        else if (e.key == ig::retained::Key::Up)
            pitches = e.shift ? 12 : 1;
        else if (e.key == ig::retained::Key::Down)
            pitches = e.shift ? -12 : -1;
    }
    const bool arrow = beats != 0.0f || pitches != 0;
    if (!all && !duplicate && !remove && !arrow) return;
    if (!all && selCount_ == 0) return;
    e.consumed = true;
    if (gesture) return; // (not under the pointer's feet)
    if (all)
    {
        if (static_cast<size_t>(selCount_) == notes_.size()) return;
        selectAllNotes();
        noteSelectionChanged.emit();
    }
    else if (duplicate)
        duplicateSelected();
    else if (remove)
        deleteSelected();
    else
        nudgeSelected(beats, pitches);
}

void PianoRoll::paintSelectionBox(PaintContext& ctx, const Rect& ga) const
{
    const float x0 = Math::max2(Math::min2(pressX_, boxX_), ga.x), x1 = Math::min2(Math::max2(pressX_, boxX_), ga.x + ga.w);
    const float y0 = Math::max2(Math::min2(pressY_, boxY_), ga.y),
                y1 = Math::min2(Math::max2(pressY_, boxY_), ga.y + ga.h - laneHeight(ga));
    if (!(x1 > x0 && y1 > y0)) return;
    paintSelectionRect(ctx, x0, y0, x1, y1);
}

void PianoRoll::onMouseScroll(MouseEvent& e)
{
    const Rect ga = gridArea();
    if (!(ga.w > 0.0f)) return;
    float t = viewStart_ + (e.x - ga.x) / ga.w * (viewEnd_ - viewStart_);
    float span =
            std::clamp((viewEnd_ - viewStart_) * (e.scrollY > 0 ? 0.8f : 1.f / 0.8f), 0.25f, 64.f);
    float ns = t - (e.x - ga.x) / ga.w * span;
    float ne = ns + span;
    fixBeatRange(ns, ne, viewStart_, viewEnd_);
    viewStart_ = ns;
    viewEnd_ = ne;
    markDirty();
    e.consumed = true;
}
