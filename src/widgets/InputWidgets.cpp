#include "InputWidgets.hpp"
#include "FitClip.hpp"
#include "pch.hpp"

// ═════════════════════════════════════════════════════════════════════════════
//  Slider
// ═════════════════════════════════════════════════════════════════════════════

Slider::Slider(float minVal, float maxVal, float value)
        : min_(minVal),
          max_(maxVal),
          value_(value)
{
    acceptsFocus_ = true;
    cursor_ = CursorType::Hand;
}

void Slider::setRange(float minVal, float maxVal)
{
    if (minVal != minVal || maxVal != maxVal) return; // NaN: the range stays
    min_ = minVal;
    max_ = maxVal < minVal ? minVal : maxVal; // never below the minimum
    // The value is brought into the new range (without the signal: the application is setting
    // the range itself); left outside it, the thumb was drawn off the track.
    value_ = value_ < min_ ? min_ : (value_ > max_ ? max_ : value_);
    markDirty();
    if (showValue_) invalidateLayoutIfHintChanged(hint_); // the texts of the ends are the room of the readout
}

void Slider::setValue(float v)
{
    if (v != v) return; // NaN is not a value (clamp would pass it, and it would stay)
    v = v < min_ ? min_ : (v > max_ ? max_ : v);
    if (v != value_)
    {
        value_ = v;
        WidgetApp& app = WidgetApp::instance();
        const uint32_t seen = app.deletions();
        onValueChanged.emit(value_);
        if (app.hasGone(this, seen)) return; // (the handler deleted the slider: see WidgetApp::hasGone)
        app.fireEvent("change", this);
        markDirty();
    }
}

float Slider::thumbRadius() const
{
    const bool vert = orientation_ == LayoutDir::Vertical;
    // Half of the thickness, less the half pixel of anti-aliasing fringe the circle is drawn with.
    const float room = (vert ? rect_.w : rect_.h) * 0.5f - 0.5f;
    const float radius = Theme::instance().sliderThumbRadius;
    const float fitting = radius < room ? radius : room;
    return fitting > 0.0f ? fitting : 0.0f;
}

float Slider::thumbInset(float extent) const
{
    const bool vert = orientation_ == LayoutDir::Vertical;
    // The XP box is 11 px long along the slider, whatever the radius.
    const float half = Theme::instance().sliderThumbBox ? 5.5f : thumbRadius();
    const float length = (vert ? rect_.h : rect_.w) - extent;
    const float inset = half + 2.0f;
    if (length > inset * 2.0f) return inset;
    // Too short for the gap: the thumb still stays inside while it fits; too short for the thumb
    // itself, it travels the whole length.
    return length > half * 2.0f ? half : 0.0f;
}

// The readout: the value as text. Its room is that of the widest text the slider can show (the minimum's or the
// maximum's), so that the track does not change length as the value does.
static constexpr float kReadoutGap = 6.0f;
static constexpr float kReadoutMinTrack = 24.0f;

String Slider::valueText(float v) const
{
    const float range = max_ - min_;
    int decimals = valueDecimals_ >= 0 ? valueDecimals_ : (range >= 100.0f ? 0 : (range >= 10.0f ? 1 : 2));
    float unit = 1.0f;
    for (int i = 0; i < decimals; ++i) unit *= 10.0f;
    if (v < 0.0f && v > -0.5f / unit) v = 0.0f; // "-0.00" is "0.00"
    char buf[64];
    numtext::fixedInto(buf, sizeof(buf), static_cast<double>(v), decimals);
    return String(buf) + valueSuffix_;
}

float Slider::readoutExtent() const
{
    if (!showValue_) return 0.0f;
    const bool vert = orientation_ == LayoutDir::Vertical;
    const auto& t = Theme::instance();
    float extent;
    if (vert)
        extent = t.fontSize + 4.0f;
    else
    {
        const float a = WidgetApp::instance().textWidth(valueText(min_).c_str());
        const float b = WidgetApp::instance().textWidth(valueText(max_).c_str());
        extent = kReadoutGap + (a > b ? a : b);
    }
    const float length = vert ? rect_.h : rect_.w;
    return length - extent >= kReadoutMinTrack ? extent : 0.0f;
}

Widget::Vec2f Slider::sizeHint() const
{
    const auto& t = Theme::instance();
    if (!showValue_)
    {
        if (orientation_ == LayoutDir::Vertical) return hint_.note(Vec2f{ t.sliderHeight, 120.0f });
        return hint_.note(Vec2f{ 120.0f, t.sliderHeight });
    }
    if (orientation_ == LayoutDir::Vertical)
    {
        const float a = WidgetApp::instance().textWidth(valueText(min_).c_str());
        const float b = WidgetApp::instance().textWidth(valueText(max_).c_str());
        const float w = (a > b ? a : b) + 4.0f;
        return hint_.note(Vec2f{ w > t.sliderHeight ? w : t.sliderHeight, 120.0f + t.fontSize + 4.0f });
    }
    const float a = WidgetApp::instance().textWidth(valueText(min_).c_str());
    const float b = WidgetApp::instance().textWidth(valueText(max_).c_str());
    return hint_.note(Vec2f{ 120.0f + kReadoutGap + (a > b ? a : b), t.sliderHeight });
}

void Slider::paintReadout(PaintContext& ctx, const Rect& full, float extent)
{
    const auto& t = Theme::instance();
    const String text = valueText();
    ctx.font.SetFontSize(t.fontSize);
    ctx.font.SetBatch(&ctx.text);
    ctx.font.SetColor(isEnabledInTree() ? t.textColor : t.textDisabled);
    const float asc = ctx.font.GetAscender();
    ctx.pushClip(full);
    if (orientation_ == LayoutDir::Vertical)
    {
        const float w = ctx.font.GetTextWidth(text.c_str());
        ctx.font.Print(text.c_str(), full.x + (full.w - w) * 0.5f, full.y + full.h - extent + (extent + asc) * 0.5f);
    }
    else
        ctx.font.Print(text.c_str(), full.x + full.w - extent + kReadoutGap, full.y + (full.h + asc) * 0.5f);
    ctx.popClip();
}

// The Windows XP style thumb: a small box with the button's shading and border.
static void paintThumbBox(PaintContext& ctx, const Theme& t, const Color& face, float x, float y, float w, float h)
{
    if (t.controlGradient > 0.0f)
        ctx.fillRoundedRectGradient(x, y, w, h, 2.0f, Theme::shade(face, 255, t.controlGradient), Theme::shade(face, 0, t.controlGradient * 0.12f));
    else
    {
        ctx.fill.SetColor(face);
        ctx.fillRoundedRect(x, y, w, h, 2.0f, 4);
    }
    ctx.line.SetColor(t.buttonBorder);
    ctx.lineRoundedRect(x, y, w, h, 2.0f, 4);
}

void Slider::paint(PaintContext& ctx)
{
    if (!visible_) return;

    Rect abs = absoluteRect();
    if (ctx.isClipped(abs)) return;

    const auto& t = Theme::instance();
    float ratio = (max_ > min_) ? (value_ - min_) / (max_ - min_) : 0.0f;
    bool vert = (orientation_ == LayoutDir::Vertical);
    // with the value as text the track is what is left of the slider
    const Rect full = abs;
    const float readout = readoutExtent();
    if (readout > 0.0f)
    {
        if (vert) abs.h -= readout;
        else
            abs.w -= readout;
    }
    const float inset = thumbInset(readout);

    if (vert)
    {
        // ── Vertical slider ──────────────────────────────────────────────
        float trackW = 4.0f;
        float trackX = abs.x + (abs.w - trackW) * 0.5f;

        Rect trackRect = { trackX, abs.y, trackW, abs.h };
        Rect clippedTrack;
        if (ctx.clipRectIntersect(trackRect, clippedTrack))
        {
            Color trackC = focused_ ? t.sliderTrackFocused
                                    : (hovered_ ? t.sliderTrackHover : t.sliderTrack);
            ctx.fill.SetColor(trackC);
            ctx.fill.RoundedRectangle(clippedTrack.x, clippedTrack.y, clippedTrack.w,
                    clippedTrack.h, 2.0f, 4, true);
        }

        float fillY = abs.y + abs.h - inset - (abs.h - inset * 2.0f) * ratio;
        float fillH = abs.y + abs.h - fillY;
        Rect fillRect = { trackX, fillY, trackW, fillH };
        Rect clippedFill;
        if (ctx.clipRectIntersect(fillRect, clippedFill))
        {
            Color fillC = hovered_ ? t.sliderFillHover : t.sliderFill;
            ctx.fill.SetColor(fillC);
            ctx.fill.RoundedRectangle(clippedFill.x, clippedFill.y, clippedFill.w, clippedFill.h,
                    2.0f, 4, true);
        }

        const float thumbR = thumbRadius();
        float thumbX = abs.x + abs.w * 0.5f;
        float thumbY = fillY;
        const float boxW = abs.w < 22.0f ? abs.w : 22.0f;
        Rect thumbBounds = t.sliderThumbBox ? Rect{ thumbX - boxW * 0.5f, thumbY - 5.5f, boxW, 11.0f }
                                            : Rect{ thumbX - thumbR, thumbY - thumbR, thumbR * 2, thumbR * 2 };
        if (!ctx.isClipped(thumbBounds))
        {
            Color thumbC = pressed_ ? t.sliderThumbPressed
                                    : (hovered_ ? t.sliderThumbHover : t.sliderThumb);
            if (t.sliderThumbBox)
                paintThumbBox(ctx, t, thumbC, thumbBounds.x, thumbBounds.y, thumbBounds.w, thumbBounds.h);
            else
            {
                ctx.fill.SetColor(thumbC);
                ctx.fillCircle(thumbX, thumbY, thumbR);
            }
        }
    }
    else
    {
        // ── Horizontal slider ────────────────────────────────────────────
        float trackH = 4.0f;
        float trackY = abs.y + (abs.h - trackH) * 0.5f;

        Rect trackRect = { abs.x, trackY, abs.w, trackH };
        Rect clippedTrack;
        if (ctx.clipRectIntersect(trackRect, clippedTrack))
        {
            Color trackC = focused_ ? t.sliderTrackFocused
                                    : (hovered_ ? t.sliderTrackHover : t.sliderTrack);
            ctx.fill.SetColor(trackC);
            ctx.fill.RoundedRectangle(clippedTrack.x, clippedTrack.y, clippedTrack.w,
                    clippedTrack.h, 2.0f, 4, true);
        }

        float fillW = inset + (abs.w - inset * 2.0f) * ratio;
        Rect fillRect = { abs.x, trackY, fillW, trackH };
        Rect clippedFill;
        if (ctx.clipRectIntersect(fillRect, clippedFill))
        {
            Color fillC = hovered_ ? t.sliderFillHover : t.sliderFill;
            ctx.fill.SetColor(fillC);
            ctx.fill.RoundedRectangle(clippedFill.x, clippedFill.y, clippedFill.w, clippedFill.h,
                    2.0f, 4, true);
        }

        const float thumbR = thumbRadius();
        float thumbX = abs.x + fillW;
        float thumbY = abs.y + abs.h * 0.5f;
        const float boxH = abs.h < 22.0f ? abs.h : 22.0f;
        Rect thumbBounds = t.sliderThumbBox ? Rect{ thumbX - 5.5f, thumbY - boxH * 0.5f, 11.0f, boxH }
                                            : Rect{ thumbX - thumbR, thumbY - thumbR, thumbR * 2, thumbR * 2 };
        if (!ctx.isClipped(thumbBounds))
        {
            Color thumbC = pressed_ ? t.sliderThumbPressed
                                    : (hovered_ ? t.sliderThumbHover : t.sliderThumb);
            if (t.sliderThumbBox)
                paintThumbBox(ctx, t, thumbC, thumbBounds.x, thumbBounds.y, thumbBounds.w, thumbBounds.h);
            else
            {
                ctx.fill.SetColor(thumbC);
                ctx.fillCircle(thumbX, thumbY, thumbR);
            }
        }
    }

    // Focus ring
    if (focused_)
    {
        Rect ringRect = { abs.x - 1, abs.y - 1, abs.w + 2, abs.h + 2 };
        Rect clippedRing;
        if (ctx.clipRectIntersect(ringRect, clippedRing))
        {
            ctx.line.SetColor(t.focusColor.r, t.focusColor.g, t.focusColor.b, 80);
            ctx.line.RoundedRectangle(clippedRing.x, clippedRing.y, clippedRing.w, clippedRing.h,
                    3.0f, 6, false);
        }
    }

    if (readout > 0.0f) paintReadout(ctx, full, readout);

    Widget::paint(ctx);
}

void Slider::onMousePress(MouseEvent& e)
{
    if (!isEnabledInTree()) return;
    dragging_ = true;
    WidgetApp& app = WidgetApp::instance();
    const uint32_t seen = app.deletions();
    updateFromMouse(e.localX, e.localY);
    e.consumed = true;
    if (app.hasGone(this, seen)) return; // (the value's handler deleted the slider)
    Widget::onMousePress(e);
}

void Slider::onMouseRelease(MouseEvent& e)
{
    dragging_ = false;
    e.consumed = true;
    Widget::onMouseRelease(e);
}

void Slider::onMouseMove(MouseEvent& e)
{
    if (dragging_)
    {
        updateFromMouse(e.localX, e.localY);
        e.consumed = true;
    }
}

void Slider::updateFromMouse(float localX, float localY)
{
    const bool vert = orientation_ == LayoutDir::Vertical;
    const float readout = readoutExtent();
    const float length = (vert ? rect_.h : rect_.w) - readout; // the track, without the text
    if (length <= 0.0f) return;
    // The thumb's travel, as paint draws it.
    const float inset = thumbInset(readout);
    const float along = ((vert ? length - localY : localX) - inset) / (length - inset * 2.0f);
    const float ratio = std::clamp(along, 0.0f, 1.0f);
    setValue(min_ + ratio * (max_ - min_));
}

// ═════════════════════════════════════════════════════════════════════════════
//  ProgressBar
// ═════════════════════════════════════════════════════════════════════════════

ProgressBar::ProgressBar(float minVal, float maxVal, float value)
        : min_(minVal),
          max_(maxVal),
          value_(value)
{
}

void ProgressBar::setValue(float v)
{
    if (v != v) return; // NaN is not a value
    v = v < min_ ? min_ : (v > max_ ? max_ : v);
    if (v != value_)
    {
        value_ = v;
        markDirty();
        WidgetApp& app = WidgetApp::instance();
        if (app.emitGone(this, onValueChanged, value_)) return; // (a handler took the bar out of the tree: see WidgetApp::hasGone)
        app.fireEvent("change", this);
    }
}

void ProgressBar::setRange(float minVal, float maxVal)
{
    if (minVal != minVal || maxVal != maxVal) return;
    min_ = minVal;
    max_ = maxVal < minVal ? minVal : maxVal;
    value_ = value_ < min_ ? min_ : (value_ > max_ ? max_ : value_);
    markDirty();
}

Widget::Vec2f ProgressBar::sizeHint() const
{
    if (orientation_ == LayoutDir::Vertical) return { 24.0f, 120.0f };
    return { 120.0f, 20.0f };
}

void ProgressBar::paint(PaintContext& ctx)
{
    if (!visible_) return;

    Rect abs = absoluteRect();
    if (ctx.isClipped(abs)) return;

    const auto& t = Theme::instance();
    float ratio = (max_ > min_) ? (value_ - min_) / (max_ - min_) : 0.0f;
    bool vert = (orientation_ == LayoutDir::Vertical);

    // Track background
    Rect clipped;
    if (ctx.clipRectIntersect(abs, clipped))
    {
        ctx.fill.SetColor(t.progressTrack.a > 0 ? t.progressTrack : t.sliderTrack);
        ctx.fill.RoundedRectangle(clipped.x, clipped.y, clipped.w, clipped.h, 3.0f, 6, true);
    }

    // Fill bar: a row of small blocks in the Windows XP look, else one bar
    if (t.progressBlocks && !vert)
    {
        const Color fill = barColor();
        const float inset = 3.0f, blockW = 8.0f, gap = 2.0f;
        const float room = abs.w - inset * 2.0f;
        const float filled = room * ratio;
        const Color shine(std::min(255, fill.r + 70), std::min(255, fill.g + 40), std::min(255, fill.b + 70), fill.a);
        for (float bx = 0.0f; bx + blockW * 0.5f <= filled; bx += blockW + gap)
        {
            const float w = std::min(blockW, filled - bx);
            Rect block = { abs.x + inset + bx, abs.y + inset, w, abs.h - inset * 2.0f };
            Rect clippedBlock;
            if (!ctx.clipRectIntersect(block, clippedBlock)) continue;
            ctx.fillRoundedRectGradient(clippedBlock.x, clippedBlock.y, clippedBlock.w, clippedBlock.h, 1.5f, shine, fill);
        }
    }
    else if (vert)
    {
        float fillH = abs.h * ratio;
        float fillY = abs.y + abs.h - fillH;
        Rect fillRect = { abs.x, fillY, abs.w, fillH };
        Rect clippedFill;
        if (ctx.clipRectIntersect(fillRect, clippedFill))
        {
            ctx.fill.SetColor(barColor());
            ctx.fill.RoundedRectangle(clippedFill.x, clippedFill.y, clippedFill.w, clippedFill.h,
                    3.0f, 6, true);
        }
    }
    else
    {
        float fillW = abs.w * ratio;
        Rect fillRect = { abs.x, abs.y, fillW, abs.h };
        Rect clippedFill;
        if (ctx.clipRectIntersect(fillRect, clippedFill))
        {
            ctx.fill.SetColor(barColor());
            ctx.fill.RoundedRectangle(clippedFill.x, clippedFill.y, clippedFill.w, clippedFill.h,
                    3.0f, 6, true);
        }
    }

    // Border
    if (ctx.clipRectIntersect(abs, clipped))
    {
        ctx.line.SetColor(t.borderColor);
        ctx.line.RoundedRectangle(clipped.x, clipped.y, clipped.w, clipped.h, 3.0f, 6, false);
    }

    // Status text (horizontal only)
    if (!text_.empty() && !vert)
    {
        if (overrideFont_) ctx.pushFont(overrideFont_);
        float textH = ctx.font.GetFontSize();
        float textW = ctx.font.GetTextWidth(text_.c_str());
        const float asc = ctx.font.GetAscender();
        float tx, ty = abs.y + (abs.h + asc) * 0.5f;

        ctx.font.SetColor(textColor());
        if (textW > abs.w - 8.0f)
        {
            // a text wider than the bar is cut with "..." inside it, from the left whatever the alignment
            ctx.printElided({ abs.x + 4.0f, abs.y, abs.w - 8.0f, abs.h }, text_, ty, asc, textMemo_);
        }
        else
        {
            switch (textAlign_)
            {
                case TextAlign::LEFT:
                    tx = abs.x + 4.0f;
                    break;
                case TextAlign::RIGHT:
                    tx = abs.x + abs.w - textW - 4.0f;
                    break;
                case TextAlign::CENTER:
                default:
                    tx = abs.x + (abs.w - textW) * 0.5f;
                    break;
            }

            Rect textRect = { tx, ty - textH, textW, textH };
            if (!ctx.isClipped(textRect)) ctx.font.Print(text_.c_str(), tx, ty);
        }
        if (overrideFont_) ctx.popFont();
    }

    Widget::paint(ctx);
}

// ═════════════════════════════════════════════════════════════════════════════
//  SpinBox
// ═════════════════════════════════════════════════════════════════════════════

SpinBox::SpinBox(float minVal, float maxVal, float value, float step)
        : min_(minVal),
          max_(maxVal),
          value_(value),
          step_(step)
{
    acceptsFocus_ = true;
    setSize(120, 28);
}

void SpinBox::setValue(float v)
{
    v = std::max(min_, std::min(max_, v));
    if (v == value_) return;
    value_ = v;
    markDirty();
    onValueChanged.emit(value_);
}

void SpinBox::setRange(float minVal, float maxVal)
{
    min_ = minVal;
    max_ = maxVal;
    setValue(value_);
}

float SpinBox::buttonWidth() const
{
    return rect_.h;
}

const String& SpinBox::formatValue() const
{
    char buf[64];
    numtext::fixedInto(buf, sizeof(buf), static_cast<double>(value_), decimals_);
    valueText_.clear(); // keeps its room: a value that does not fit the small string is not allocated again in each frame
    if (!prefix_.empty()) valueText_ += prefix_;
    valueText_ += buf;
    if (!suffix_.empty()) valueText_ += suffix_;
    return valueText_;
}

SpinBox::HitZone SpinBox::hitZone(float localX) const
{
    float bw = buttonWidth();
    if (localX < bw) return Minus;
    if (localX > rect_.w - bw) return Plus;
    return Value;
}

Widget::Vec2f SpinBox::sizeHint() const
{
    return { 120.0f, 28.0f };
}

void SpinBox::paint(PaintContext& ctx)
{
    if (!visible_) return;
    const auto& t = Theme::instance();
    Rect abs = absoluteRect();
    if (ctx.isClipped(abs)) return;
    Rect clipped;
    float bw = buttonWidth();

    // Background
    if (ctx.clipRectIntersect(abs, clipped))
    {
        ctx.fill.SetColor(t.inputBg.r, t.inputBg.g, t.inputBg.b, t.inputBg.a);
        ctx.fill.RoundedRectangle(static_cast<int>(clipped.x), static_cast<int>(clipped.y),
                static_cast<int>(clipped.w), static_cast<int>(clipped.h), t.borderRadius, 6, true);
    }

    // Minus button
    Rect minusR = { abs.x, abs.y, bw, abs.h };
    if (ctx.clipRectIntersect(minusR, clipped))
    {
        ctx.fill.SetColor(t.buttonNormal.r, t.buttonNormal.g, t.buttonNormal.b, t.buttonNormal.a);
        ctx.fill.RoundedRectangle(static_cast<int>(clipped.x), static_cast<int>(clipped.y),
                static_cast<int>(clipped.w), static_cast<int>(clipped.h), t.borderRadius, 6, true);
    }
    // Minus glyph
    float mcy = abs.y + abs.h * 0.5f;
    float mcx = abs.x + bw * 0.5f;
    ctx.line.SetColor(t.textColor.r, t.textColor.g, t.textColor.b, t.textColor.a);
    ctx.line.Line2D(mcx - 4, mcy, mcx + 4, mcy);

    // Plus button
    Rect plusR = { abs.x + abs.w - bw, abs.y, bw, abs.h };
    if (ctx.clipRectIntersect(plusR, clipped))
    {
        ctx.fill.SetColor(t.buttonNormal.r, t.buttonNormal.g, t.buttonNormal.b, t.buttonNormal.a);
        ctx.fill.RoundedRectangle(static_cast<int>(clipped.x), static_cast<int>(clipped.y),
                static_cast<int>(clipped.w), static_cast<int>(clipped.h), t.borderRadius, 6, true);
    }
    // Plus glyph
    float pcx = abs.x + abs.w - bw * 0.5f;
    float pcy = abs.y + abs.h * 0.5f;
    ctx.line.SetColor(t.textColor.r, t.textColor.g, t.textColor.b, t.textColor.a);
    ctx.line.Line2D(pcx - 4, pcy, pcx + 4, pcy);
    ctx.line.Line2D(pcx, pcy - 4, pcx, pcy + 4);

    // Value text
    if (overrideFont_) ctx.pushFont(overrideFont_);
    ctx.font.SetFontSize(t.fontSize);
    ctx.font.SetBatch(&ctx.text);
    const String& txt = formatValue();
    float tw = ctx.font.GetTextWidth(txt.c_str());
    float asc = ctx.font.GetAscender();
    float tx = abs.x + bw + (abs.w - 2 * bw - tw) * 0.5f;
    float ty = abs.y + (abs.h + asc) * 0.5f;
    ctx.font.SetColor(isEnabledInTree() ? t.textColor : t.textDisabled);
    // a text wider than the room between the two buttons is cut with "..." there, not drawn over them
    const float room = abs.w - 2 * bw - 8.0f;
    if (tw <= room) ctx.font.Print(txt.c_str(), tx, ty);
    else
        ctx.printElided({ abs.x + bw + 4.0f, abs.y, room, abs.h }, txt, ty, asc, valueMemo_);
    if (overrideFont_) ctx.popFont();

    // Border
    Color bc = isFocused() ? t.focusColor : (isHovered() ? t.inputBorderHover : t.inputBorder);
    if (ctx.clipRectIntersect(abs, clipped))
    {
        ctx.line.SetColor(bc.r, bc.g, bc.b, bc.a);
        ctx.line.RoundedRectangle(static_cast<int>(clipped.x), static_cast<int>(clipped.y),
                static_cast<int>(clipped.w), static_cast<int>(clipped.h), t.borderRadius, 6, false);
    }
}

void SpinBox::onMousePress(MouseEvent& e)
{
    if (!isEnabledInTree()) return;
    auto zone = hitZone(e.localX);
    if (zone == Minus)
    {
        setValue(value_ - step_);
    }
    else if (zone == Plus)
    {
        setValue(value_ + step_);
    }
    else
    {
        // Start drag on value area
        dragging_ = true;
        dragStartY_ = e.y;
        dragStartV_ = value_;
    }
    e.consumed = true;
}

void SpinBox::onMouseRelease(MouseEvent& e)
{
    dragging_ = false;
    e.consumed = true;
}

void SpinBox::onMouseMove(MouseEvent& e)
{
    if (!isEnabledInTree()) return;
    if (dragging_)
    {
        float dy = dragStartY_ - e.y; // up = increase
        float delta = dy * step_ * dragSens_;
        setValue(dragStartV_ + delta);
        e.consumed = true;
    }
}

void SpinBox::onMouseScroll(MouseEvent& e)
{
    if (!isEnabledInTree()) return;
    if (isHovered() || isFocused())
    {
        setValue(value_ + e.scrollY * step_);
        e.consumed = true;
    }
}

void SpinBox::onKeyPress(KeyEvent& e)
{
    if (!isEnabledInTree()) return;
    if (e.key == ig::retained::Key::Up)
    {
        setValue(value_ + step_);
        e.consumed = true;
    }
    else if (e.key == ig::retained::Key::Down)
    {
        setValue(value_ - step_);
        e.consumed = true;
    }
}

// ═════════════════════════════════════════════════════════════════════════════
//  CalendarPopup_ — internal popup for DatePicker
// ═════════════════════════════════════════════════════════════════════════════

static int daysInMonth(int year, int month)
{
    static const int d[] = { 0, 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 };
    if (month == 2 && (year % 4 == 0 && (year % 100 != 0 || year % 400 == 0))) return 29;
    return d[month];
}

static int dayOfWeek(int year, int month, int day)
{
    // Tomohiko Sakamoto's algorithm (0=Sun, 1=Mon, ..., 6=Sat)
    static const int t[] = { 0, 3, 2, 5, 0, 3, 5, 1, 4, 6, 2, 4 };
    if (month < 3) year--;
    return (year + year / 4 - year / 100 + year / 400 + t[month - 1] + day) % 7;
}

// The selected day or year of the calendar: the accent over the popup, and the text on it. In the dark presets as it always was (the
// focus colour at alpha 200 with white on it); in the light ones the accent is darkened and opaque, so that white on it has 4.5:1 (white on
// the bare accent was 3.1 to 4.0: the light presets' accents are bright).
// The colour of text that is a link or an active part (the month and the year of the calendar, the segment being edited of a time): the
// focus colour in the dark presets, as it always was; in the light ones the focus colour is a bright accent that is 3.7 to 4.3 on the
// panel, so the darker link colour of the theme (app.richLink, 6:1) takes its place.
static Color accentText(const Theme& t)
{
    return t.isLight() ? t.app.richLink : t.focusColor;
}

static void selectedCell(const Theme& t, Color& fill, Color& text)
{
    if (t.isLight())
    {
        fill = Theme::shade(t.focusColor, 0, 0.3f);
        fill.a = 255;
    }
    else
    {
        fill = t.focusColor;
        fill.a = 200;
    }
    text = Color(255, 255, 255, 255);
}

class CalendarPopup_ : public Widget
{
public:
    CalendarPopup_(DatePicker* owner, const Date& d)
            : owner_(owner),
              viewYear_(d.year),
              viewMonth_(d.month),
              selected_(d)
    {
        acceptsFocus_ = true;
        yearPageStart_ = (d.year / 12) * 12; // page of 12 years
    }

    bool popupContains(float x, float y) const override
    {
        Rect abs = absoluteRect();
        return abs.contains(x, y);
    }

    void paint(PaintContext& ctx) override
    {
        const auto& t = Theme::instance();
        Rect abs = absoluteRect();
        Rect clipped;

        // Background + border
        if (ctx.clipRectIntersect(abs, clipped))
        {
            ctx.fill.SetColor(t.panelColor.r, t.panelColor.g, t.panelColor.b, 250);
            ctx.fill.RoundedRectangle(static_cast<int>(clipped.x), static_cast<int>(clipped.y),
                    static_cast<int>(clipped.w), static_cast<int>(clipped.h), t.borderRadius, 6,
                    true);
            ctx.line.SetColor(t.inputBorderHover.r, t.inputBorderHover.g, t.inputBorderHover.b,
                    255);
            ctx.line.RoundedRectangle(static_cast<int>(clipped.x), static_cast<int>(clipped.y),
                    static_cast<int>(clipped.w), static_cast<int>(clipped.h), t.borderRadius, 6,
                    false);
        }

        ctx.pushClip(abs);

        if (mode_ == YearPick) paintYearPicker(ctx, abs);
        else
            paintCalendar(ctx, abs);

        ctx.popClip();
    }

    // ── Calendar (day) view ──────────────────────────────────────────────
    void paintCalendar(PaintContext& ctx, const Rect& abs)
    {
        const auto& t = Theme::instance();
        float pad = 8.0f;
        float cellW = (abs.w - pad * 2) / 7.0f;
        float cellH = 22.0f;
        float headerH = 28.0f;

        ctx.font.SetFontSize(t.fontSize);
        ctx.font.SetBatch(&ctx.text);
        float asc = ctx.font.GetAscender();

        float hx = abs.x + pad;
        float hy = abs.y + pad;

        // Left arrow  — prev month
        arrowLeftRect_ = { hx, hy, cellW, headerH };
        ctx.font.SetColor(accentText(t));
        float tw = ctx.font.GetTextWidth("<");
        ctx.font.Print("<", hx + (cellW - tw) * 0.5f, hy + (headerH + asc) * 0.5f);

        // Right arrow — next month
        float rx = abs.x + abs.w - pad - cellW;
        arrowRightRect_ = { rx, hy, cellW, headerH };
        tw = ctx.font.GetTextWidth(">");
        ctx.font.Print(">", rx + (cellW - tw) * 0.5f, hy + (headerH + asc) * 0.5f);

        // Month + year label (clickable — switches to year picker)
        static const char* months[] = { "", "Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug",
            "Sep", "Oct", "Nov", "Dec" };
        char label[32];
        std::snprintf(label, sizeof(label), "%s %d", months[viewMonth_], viewYear_);
        ctx.font.SetColor(accentText(t)); // hint it's clickable
        tw = ctx.font.GetTextWidth(label);
        float lx = abs.x + (abs.w - tw) * 0.5f;
        float ly = hy + (headerH + asc) * 0.5f;
        ctx.font.Print(label, lx, ly);
        headerLabelRect_ = { lx - 4, hy, tw + 8, headerH };

        // Day-of-week headers
        float dy = hy + headerH + 4;
        static const char* dow[] = { "Su", "Mo", "Tu", "We", "Th", "Fr", "Sa" };
        ctx.font.SetColor(t.app.dateHeader);
        for (int i = 0; i < 7; ++i)
        {
            float dx = abs.x + pad + i * cellW;
            tw = ctx.font.GetTextWidth(dow[i]);
            ctx.font.Print(dow[i], dx + (cellW - tw) * 0.5f, dy + (cellH + asc) * 0.5f);
        }

        // Day grid
        int numDays = daysInMonth(viewYear_, viewMonth_);
        int startDow = dayOfWeek(viewYear_, viewMonth_, 1);
        float gy = dy + cellH + 2;

        int row = 0, col = startDow;
        for (int d = 1; d <= numDays; ++d)
        {
            float gx = abs.x + pad + col * cellW;
            float cy2 = gy + row * cellH;
            bool isSel = (d == selected_.day && viewMonth_ == selected_.month && viewYear_ == selected_.year);
            if (!isSel && d == (hoverDay_ ? hoverDay_ : keyboardDay_)) {
                // The day under the pointer: the accent colour, filled and outlined.
                Rect hoverR = {gx, cy2, cellW, cellH};
                Rect hr;
                if (ctx.clipRectIntersect(hoverR, hr)) {
                    ctx.fill.SetColor(60, 140, 255, 110);
                    ctx.fill.RoundedRectangle(static_cast<int>(hr.x + 2), static_cast<int>(hr.y + 1),
                                               static_cast<int>(hr.w - 4), static_cast<int>(hr.h - 2), 3, 4, true);
                    ctx.line.SetColor(60, 140, 255, 255);
                    ctx.line.RoundedRectangle(static_cast<int>(hr.x + 2), static_cast<int>(hr.y + 1),
                                               static_cast<int>(hr.w - 4), static_cast<int>(hr.h - 2), 3, 4, false);
                }
            }

            if (isSel)
            {
                Rect cellR = { gx, cy2, cellW, cellH };
                Rect rc;
                if (ctx.clipRectIntersect(cellR, rc))
                {
                    Color selFill, selText;
                    selectedCell(t, selFill, selText);
                    ctx.fill.SetColor(selFill.r, selFill.g, selFill.b, selFill.a);
                    ctx.fill.RoundedRectangle(static_cast<int>(rc.x + 2),
                            static_cast<int>(rc.y + 1), static_cast<int>(rc.w - 4),
                            static_cast<int>(rc.h - 2), 3, 4, true);
                }
            }

            char buf[16];
            std::snprintf(buf, sizeof(buf), "%d", d);
            tw = ctx.font.GetTextWidth(buf);
            {
                Color selFill, selText;
                selectedCell(t, selFill, selText);
                ctx.font.SetColor(isSel ? selText : t.textColor);
            }
            ctx.font.Print(buf, gx + (cellW - tw) * 0.5f, cy2 + (cellH + asc) * 0.5f);

            col++;
            if (col >= 7)
            {
                col = 0;
                row++;
            }
        }

        gridY_ = gy;
        gridStartX_ = abs.x + pad;
        gridCellW_ = cellW;
        gridCellH_ = cellH;
        gridStartDow_ = startDow;
    }

    // ── Year picker view (4×3 grid of 12 years) ─────────────────────────
    void paintYearPicker(PaintContext& ctx, const Rect& abs)
    {
        const auto& t = Theme::instance();
        float pad = 8.0f;
        float headerH = 28.0f;
        float cellW = (abs.w - pad * 2) / 4.0f;
        float cellH = 28.0f;

        ctx.font.SetFontSize(t.fontSize);
        ctx.font.SetBatch(&ctx.text);
        float asc = ctx.font.GetAscender();

        float hx = abs.x + pad;
        float hy = abs.y + pad;

        // Left arrow — prev 12 years
        arrowLeftRect_ = { hx, hy, cellW, headerH };
        ctx.font.SetColor(accentText(t));
        float tw = ctx.font.GetTextWidth("<");
        ctx.font.Print("<", hx + (cellW - tw) * 0.5f, hy + (headerH + asc) * 0.5f);

        // Right arrow — next 12 years
        float rx = abs.x + abs.w - pad - cellW;
        arrowRightRect_ = { rx, hy, cellW, headerH };
        tw = ctx.font.GetTextWidth(">");
        ctx.font.Print(">", rx + (cellW - tw) * 0.5f, hy + (headerH + asc) * 0.5f);

        // Range label
        char rangeLabel[32];
        std::snprintf(rangeLabel, sizeof(rangeLabel), "%d - %d", yearPageStart_,
                yearPageStart_ + 11);
        ctx.font.SetColor(t.textColor);
        tw = ctx.font.GetTextWidth(rangeLabel);
        ctx.font.Print(rangeLabel, abs.x + (abs.w - tw) * 0.5f, hy + (headerH + asc) * 0.5f);

        // 4×3 year grid
        float gy = hy + headerH + 8;
        yrGridY_ = gy;
        yrGridX_ = abs.x + pad;
        yrGridCellW_ = cellW;
        yrGridCellH_ = cellH;

        for (int i = 0; i < 12; ++i)
        {
            int yr = yearPageStart_ + i;
            int col = i % 4;
            int row = i / 4;
            float gx = abs.x + pad + col * cellW;
            float cy2 = gy + row * cellH;

            bool isSel = (yr == viewYear_);
            if (isSel)
            {
                Rect cellR = { gx, cy2, cellW, cellH };
                Rect rc;
                if (ctx.clipRectIntersect(cellR, rc))
                {
                    Color selFill, selText;
                    selectedCell(t, selFill, selText);
                    ctx.fill.SetColor(selFill.r, selFill.g, selFill.b, selFill.a);
                    ctx.fill.RoundedRectangle(static_cast<int>(rc.x + 2),
                            static_cast<int>(rc.y + 1), static_cast<int>(rc.w - 4),
                            static_cast<int>(rc.h - 2), 3, 4, true);
                }
            }

            char buf[8];
            std::snprintf(buf, sizeof(buf), "%d", yr);
            tw = ctx.font.GetTextWidth(buf);
            {
                Color selFill, selText;
                selectedCell(t, selFill, selText);
                ctx.font.SetColor(isSel ? selText : t.textColor);
            }
            ctx.font.Print(buf, gx + (cellW - tw) * 0.5f, cy2 + (cellH + asc) * 0.5f);
        }
    }

    // Which day a point of the grid is on, 0 for none.
    int dayAt(float x, float y) const
    {
        if (mode_ == YearPick || y < gridY_ || gridCellW_ <= 0.f || gridCellH_ <= 0.f) return 0;
        int col = static_cast<int>((x - gridStartX_) / gridCellW_);
        int row = static_cast<int>((y - gridY_) / gridCellH_);
        if (col < 0 || col >= 7 || x < gridStartX_) return 0;
        int day = row * 7 + col - gridStartDow_ + 1;
        return (day >= 1 && day <= daysInMonth(viewYear_, viewMonth_)) ? day : 0;
    }
    void onMouseMove(MouseEvent& e) override
    {
        int day = dayAt(e.x, e.y);
        if (day != hoverDay_) { hoverDay_ = day; markDirty(); }
    }
    void onMouseLeave() override
    {
        if (hoverDay_) { hoverDay_ = 0; markDirty(); }
    }
    void onMousePress(MouseEvent& e) override
    {
        if (mode_ == YearPick) onMousePressYear(e);
        else
            onMousePressCalendar(e);
    }

    void onMousePressCalendar(MouseEvent& e)
    {
        // Header label click → switch to year picker
        if (headerLabelRect_.contains(e.x, e.y))
        {
            mode_ = YearPick;
            yearPageStart_ = (viewYear_ / 12) * 12;
            markDirty();
            e.consumed = true;
            return;
        }

        // Left arrow
        if (arrowLeftRect_.contains(e.x, e.y))
        {
            stepMonth(-1);
            e.consumed = true;
            return;
        }
        // Right arrow
        if (arrowRightRect_.contains(e.x, e.y))
        {
            stepMonth(1);
            e.consumed = true;
            return;
        }

        // Day grid
        if (e.y >= gridY_)
        {
            int col = static_cast<int>((e.x - gridStartX_) / gridCellW_);
            int row = static_cast<int>((e.y - gridY_) / gridCellH_);
            if (col >= 0 && col < 7)
            {
                int day = row * 7 + col - gridStartDow_ + 1;
                int numDays = daysInMonth(viewYear_, viewMonth_);
                if (day >= 1 && day <= numDays)
                {
                    Date nd{ viewYear_, viewMonth_, day };
                    owner_->setDate(nd);
                    owner_->closeCalendar();
                    e.consumed = true;
                    return;
                }
            }
        }
        e.consumed = true;
    }

    void onMousePressYear(MouseEvent& e)
    {
        // Left arrow — prev 12
        if (arrowLeftRect_.contains(e.x, e.y))
        {
            yearPageStart_ -= 12;
            markDirty();
            e.consumed = true;
            return;
        }
        // Right arrow — next 12
        if (arrowRightRect_.contains(e.x, e.y))
        {
            yearPageStart_ += 12;
            markDirty();
            e.consumed = true;
            return;
        }

        // Year grid hit
        if (e.y >= yrGridY_)
        {
            int col = static_cast<int>((e.x - yrGridX_) / yrGridCellW_);
            int row = static_cast<int>((e.y - yrGridY_) / yrGridCellH_);
            if (col >= 0 && col < 4 && row >= 0 && row < 3)
            {
                int idx = row * 4 + col;
                viewYear_ = yearPageStart_ + idx;
                mode_ = Calendar;
                markDirty();
                e.consumed = true;
                return;
            }
        }
        e.consumed = true;
    }

    void onMouseScroll(MouseEvent& e) override
    {
        if (e.scrollY == 0.0f) return;
        const int direction = e.scrollY > 0.0f ? -1 : 1;
        if (mode_ == YearPick)
        {
            yearPageStart_ += direction * 12;
            markDirty();
        }
        else stepMonth(direction);
        e.consumed = true;
    }

    void onKeyPress(KeyEvent& e) override
    {
        if (e.key == ig::retained::Key::Escape)
        {
            if (mode_ == YearPick)
            {
                mode_ = Calendar;
                markDirty();
            }
            else
            {
                owner_->closeCalendar();
            }
            e.consumed = true;
            return;
        }
        if (mode_ != Calendar) return;
        if (e.key == Key::Return || e.key == Key::KPEnter)
        {
            const int day = keyboardDay_ ? keyboardDay_ : min2(selected_.day, daysInMonth(viewYear_, viewMonth_));
            owner_->setDate({viewYear_, viewMonth_, day});
            owner_->closeCalendar();
            e.consumed = true;
            return;
        }
        int delta = 0;
        switch (e.key)
        {
            case Key::Left: delta = -1; break;
            case Key::Right: delta = 1; break;
            case Key::Up: delta = -7; break;
            case Key::Down: delta = 7; break;
            default: return;
        }
        int day = (keyboardDay_ ? keyboardDay_ : min2(selected_.day, daysInMonth(viewYear_, viewMonth_))) + delta;
        if (day < 1)
        {
            stepMonth(-1);
            day += daysInMonth(viewYear_, viewMonth_);
        }
        else if (day > daysInMonth(viewYear_, viewMonth_))
        {
            day -= daysInMonth(viewYear_, viewMonth_);
            stepMonth(1);
        }
        keyboardDay_ = day;
        hoverDay_ = 0;
        markDirty();
        e.consumed = true;
    }

private:
    void stepMonth(int direction)
    {
        viewMonth_ += direction;
        if (viewMonth_ < 1)
        {
            viewMonth_ = 12;
            --viewYear_;
        }
        else if (viewMonth_ > 12)
        {
            viewMonth_ = 1;
            ++viewYear_;
        }
        hoverDay_ = 0;
        keyboardDay_ = 0;
        markDirty();
    }

    DatePicker* owner_;
    int hoverDay_ = 0;
    int keyboardDay_ = 0;
    int  viewYear_, viewMonth_;
    Date selected_;

    enum Mode
    {
        Calendar,
        YearPick
    };
    Mode mode_ = Calendar;

    // Calendar hit-test
    Rect arrowLeftRect_{}, arrowRightRect_{}, headerLabelRect_{};
    float gridY_ = 0;
    float gridStartX_ = 0;
    float gridCellW_ = 0;
    float gridCellH_ = 0;
    int gridStartDow_ = 0;

    // Year picker hit-test
    int yearPageStart_ = 2020;
    float yrGridY_ = 0;
    float yrGridX_ = 0;
    float yrGridCellW_ = 0;
    float yrGridCellH_ = 0;
};

// ═════════════════════════════════════════════════════════════════════════════
//  DatePicker
// ═════════════════════════════════════════════════════════════════════════════

DatePicker::DatePicker()
{
    acceptsFocus_ = true;
    setSize(150, 28);
}

void DatePicker::setDate(const Date& d)
{
    Date valid = d;
    valid.month = std::max(1, std::min(12, valid.month));
    valid.day = std::max(1, std::min(daysInMonth(valid.year, valid.month), valid.day));
    if (valid == date_) return;
    date_ = valid;
    markDirty();
    onDateChanged.emit(valid.year, valid.month, valid.day);
}

void DatePicker::setDate(int year, int month, int day)
{
    setDate(Date{ year, month, day });
}

String DatePicker::formatDate() const
{
    char buf[32];
    std::snprintf(buf, sizeof(buf), "%04d-%02d-%02d", date_.year, date_.month, date_.day);
    return buf;
}

Widget::Vec2f DatePicker::sizeHint() const
{
    return { 150.0f, 28.0f };
}

void DatePicker::paint(PaintContext& ctx)
{
    if (!visible_) return;
    const auto& t = Theme::instance();
    Rect abs = absoluteRect();
    if (ctx.isClipped(abs)) return;
    const Vec2f room = sizeHint();
    FitClip fit(ctx, abs, room.x, ctx.font.GetAscender());
    Rect clipped;

    // Background
    if (ctx.clipRectIntersect(abs, clipped))
    {
        ctx.fill.SetColor(t.inputBg.r, t.inputBg.g, t.inputBg.b, t.inputBg.a);
        ctx.fill.RoundedRectangle(static_cast<int>(clipped.x), static_cast<int>(clipped.y),
                static_cast<int>(clipped.w), static_cast<int>(clipped.h), t.borderRadius, 6, true);
    }

    // The whole field lights its border under the pointer or with the focus.
    if (ctx.clipRectIntersect(abs, clipped)) {
        Color bc = focused_ ? t.focusColor : (hovered_ ? t.inputBorderHover : t.inputBorder);
        ctx.line.SetColor(bc.r, bc.g, bc.b, 255);
        ctx.line.RoundedRectangle(static_cast<int>(clipped.x), static_cast<int>(clipped.y),
                                   static_cast<int>(clipped.w), static_cast<int>(clipped.h),
                                   t.borderRadius, 6, false);
    }
    // Text, as three segments: the hovered one and the active one get a box.
    ctx.font.SetFontSize(t.fontSize);
    ctx.font.SetBatch(&ctx.text);
    float asc = ctx.font.GetAscender();
    char part[3][8];
    std::snprintf(part[0], sizeof part[0], "%04d", date_.year);
    std::snprintf(part[1], sizeof part[1], "%02d", date_.month);
    std::snprintf(part[2], sizeof part[2], "%02d", date_.day);
    const float dashW = ctx.font.GetTextWidth("-");
    const float segH = asc + 6.0f;
    const float segY = abs.y + (abs.h - segH) * 0.5f;
    float x = abs.x + t.padding;
    for (int i = 0; i < 3; ++i) {
        const float w = ctx.font.GetTextWidth(part[i]);
        segRect_[i] = {x - 2.0f, segY, w + 4.0f, segH};
        const bool active = focused_ && activeSeg_ == i + 1;
        if (hoverSeg_ == i + 1 || active) {
            ctx.fill.SetColor(60, 140, 255, active ? 150 : 90);
            ctx.fill.RoundedRectangle(static_cast<int>(segRect_[i].x), static_cast<int>(segRect_[i].y),
                                       static_cast<int>(segRect_[i].w), static_cast<int>(segRect_[i].h), 3, 4, true);
        }
        ctx.font.SetColor(t.textColor);
        ctx.font.Print(part[i], x, abs.y + (abs.h + asc) * 0.5f);
        x += w;
        if (i < 2) {
            ctx.font.Print("-", x, abs.y + (abs.h + asc) * 0.5f);
            x += dashW;
        }
    }

    // Calendar icon (small grid hint)
    float ix = abs.x + abs.w - 20;
    float iy = abs.y + abs.h * 0.5f;
    ctx.line.SetColor(t.textColor.r, t.textColor.g, t.textColor.b, 160);
    ctx.line.Rectangle(static_cast<int>(ix), static_cast<int>(iy - 5), 12, 10, false);
    ctx.line.Line2D(ix, iy - 2, ix + 12, iy - 2);

    // Border
    Color bc = isFocused() ? t.focusColor : (isHovered() ? t.inputBorderHover : t.inputBorder);
    if (ctx.clipRectIntersect(abs, clipped))
    {
        ctx.line.SetColor(bc.r, bc.g, bc.b, bc.a);
        ctx.line.RoundedRectangle(static_cast<int>(clipped.x), static_cast<int>(clipped.y),
                static_cast<int>(clipped.w), static_cast<int>(clipped.h), t.borderRadius, 6, false);
    }
}

int DatePicker::segmentAt(float x, float y) const
{
    for (int i = 0; i < 3; ++i)
        if (segRect_[i].contains(x, y)) return i + 1;
    return 0;
}

void DatePicker::adjust(int seg, int delta)
{
    Date d = date_;
    if (seg == 1) d.year += delta;
    else if (seg == 2) { d.month += delta; while (d.month < 1) { d.month += 12; d.year--; } while (d.month > 12) { d.month -= 12; d.year++; } }
    else if (seg == 3) {
        int n = daysInMonth(d.year, d.month);
        d.day += delta;
        while (d.day < 1) d.day += n;
        while (d.day > n) d.day -= n;
    }
    else return;
    int n = daysInMonth(d.year, d.month);
    if (d.day > n) d.day = n;
    setDate(d);
}

void DatePicker::onMousePress(MouseEvent& e)
{
    if (!isEnabledInTree()) return;
    e.consumed = true;
    const int seg = segmentAt(e.x, e.y);
    if (seg) {
        activeSeg_ = seg;
        if (isOpen()) closeCalendar();
        markDirty();
        return;
    }
    if (isOpen()) closeCalendar(); else openCalendar();
}

void DatePicker::onMouseMove(MouseEvent& e)
{
    const int seg = segmentAt(e.x, e.y);
    if (seg != hoverSeg_) { hoverSeg_ = seg; markDirty(); }
}

void DatePicker::onMouseLeave()
{
    Widget::onMouseLeave();
    if (hoverSeg_) { hoverSeg_ = 0; markDirty(); }
}

void DatePicker::onMouseScroll(MouseEvent& e)
{
    const int seg = segmentAt(e.x, e.y) ? segmentAt(e.x, e.y) : activeSeg_;
    if (!seg || e.scrollY == 0.f) return;
    adjust(seg, e.scrollY > 0.f ? 1 : -1);
    e.consumed = true;
}

void DatePicker::onKeyPress(KeyEvent& e)
{
    if (!activeSeg_) return;
    if (e.key == ig::retained::Key::Up)        { adjust(activeSeg_, 1); e.consumed = true; }
    else if (e.key == ig::retained::Key::Down) { adjust(activeSeg_, -1); e.consumed = true; }
    else if (e.key == ig::retained::Key::Left && activeSeg_ > 1)  { activeSeg_--; markDirty(); e.consumed = true; }
    else if (e.key == ig::retained::Key::Right && activeSeg_ < 3) { activeSeg_++; markDirty(); e.consumed = true; }
}

void DatePicker::openCalendar()
{
    if (isOpen()) return;

    Rect abs = absoluteRect();
    float popW = 7 * 32.0f + 16; // 7 cols * ~32px + padding
    float popH = 8 * 22.0f + 40; // header + dow + 6 rows + padding

    auto* popup = new CalendarPopup_(this, date_);
    const auto& io = ig::retained::GetIO();
    float popX = abs.x;
    float popY = abs.y + abs.h + 2;
    if (popX + popW > io.displayWidth) popX = io.displayWidth - popW;
    if (popX < 0.f) popX = 0.f;
    if (popY + popH > io.displayHeight)
        popY = (abs.y - popH >= 0.f) ? abs.y - popH : io.displayHeight - popH;
    if (popY < 0.f) popY = 0.f;
    popup->setRect({ popX, popY, popW, popH });
    auto& app = WidgetApp::instance();
    app.showPopup(popup, this);
    app.lendFocus(popup, popup);
    markDirty();
}

void DatePicker::closeCalendar()
{
    if (!isOpen()) return;
    WidgetApp::instance().closePopup();
    markDirty();
}

bool DatePicker::isOpen() const
{
    return WidgetApp::instance().popupOwner() == this;
}

// ═════════════════════════════════════════════════════════════════════════════
//  TimePicker
// ═════════════════════════════════════════════════════════════════════════════

TimePicker::TimePicker()
{
    acceptsFocus_ = true;
    setSize(130, 28);
}

void TimePicker::setTime(const Time& t)
{
    if (t == time_) return;
    time_ = t;
    markDirty();
    onTimeChanged.emit(t.hour, t.minute, t.second);
}

void TimePicker::setTime(int h, int m, int s)
{
    setTime(Time{ std::max(0, std::min(23, h)), std::max(0, std::min(59, m)),
        std::max(0, std::min(59, s)) });
}

float TimePicker::fieldWidth() const
{
    return 30.0f;
}

float TimePicker::separatorWidth() const
{
    return 12.0f;
}

TimePicker::Field TimePicker::hitField(float localX) const
{
    float fw = fieldWidth();
    float sw = separatorWidth();
    float pad = 6.0f;
    if (localX < pad + fw) return Hour;
    if (localX < pad + fw + sw + fw) return Minute;
    return Second;
}

void TimePicker::adjustField(Field f, int delta)
{
    Time t = time_;
    switch (f)
    {
        case Hour:
            t.hour = (t.hour + delta + 24) % 24;
            break;
        case Minute:
            t.minute = (t.minute + delta + 60) % 60;
            break;
        case Second:
            t.second = (t.second + delta + 60) % 60;
            break;
    }
    setTime(t);
}

String TimePicker::formatTime() const
{
    char buf[16];
    if (showSeconds_)
        std::snprintf(buf, sizeof(buf), "%02d:%02d:%02d", time_.hour, time_.minute, time_.second);
    else
        std::snprintf(buf, sizeof(buf), "%02d:%02d", time_.hour, time_.minute);
    return buf;
}

Widget::Vec2f TimePicker::sizeHint() const
{
    float fw = fieldWidth();
    float sw = separatorWidth();
    float pad = 6.0f;
    int fields = showSeconds_ ? 3 : 2;
    float w = pad * 2 + fields * fw + (fields - 1) * sw;
    return { w, 28.0f };
}

void TimePicker::paint(PaintContext& ctx)
{
    if (!visible_) return;
    const auto& t = Theme::instance();
    Rect abs = absoluteRect();
    if (ctx.isClipped(abs)) return;
    const Vec2f room = sizeHint();
    FitClip fit(ctx, abs, room.x, ctx.font.GetAscender());
    Rect clipped;

    // Background
    if (ctx.clipRectIntersect(abs, clipped))
    {
        ctx.fill.SetColor(t.inputBg.r, t.inputBg.g, t.inputBg.b, t.inputBg.a);
        ctx.fill.RoundedRectangle(static_cast<int>(clipped.x), static_cast<int>(clipped.y),
                static_cast<int>(clipped.w), static_cast<int>(clipped.h), t.borderRadius, 6, true);
    }

    ctx.font.SetFontSize(t.fontSize);
    ctx.font.SetBatch(&ctx.text);
    float asc = ctx.font.GetAscender();
    float fw = fieldWidth();
    float sw = separatorWidth();
    float pad = 6.0f;
    float x = abs.x + pad;
    float cy = abs.y + (abs.h + asc) * 0.5f;

    auto drawField = [&](const char* text, Field field, float fx)
    {
        bool active = isFocused() && activeField_ == field;
        // Highlight active field
        if (active)
        {
            float tw2 = ctx.font.GetTextWidth(text);
            Rect hlR = { fx - 2, abs.y + 3, tw2 + 4, abs.h - 6 };
            Rect hlC;
            if (ctx.clipRectIntersect(hlR, hlC))
            {
                ctx.fill.SetColor(t.focusColor.r, t.focusColor.g, t.focusColor.b, 60);
                ctx.fill.RoundedRectangle(static_cast<int>(hlC.x), static_cast<int>(hlC.y),
                        static_cast<int>(hlC.w), static_cast<int>(hlC.h), 2, 4, true);
            }
        }
        ctx.font.SetColor(active ? accentText(t) : t.textColor);
        ctx.font.Print(text, fx, cy);
    };

    char hh[4], mm[4], ss[4];
    std::snprintf(hh, sizeof(hh), "%02d", time_.hour);
    std::snprintf(mm, sizeof(mm), "%02d", time_.minute);
    std::snprintf(ss, sizeof(ss), "%02d", time_.second);

    drawField(hh, Hour, x);
    x += fw;

    // Separator ":"
    ctx.font.SetColor(t.app.timeSeparator);
    float stw = ctx.font.GetTextWidth(":");
    ctx.font.Print(":", x + (sw - stw) * 0.5f, cy);
    x += sw;

    drawField(mm, Minute, x);
    x += fw;

    if (showSeconds_)
    {
        ctx.font.SetColor(t.app.timeSeparator);
        ctx.font.Print(":", x + (sw - stw) * 0.5f, cy);
        x += sw;
        drawField(ss, Second, x);
    }

    // Up/down arrows on right side
    float arrowX = abs.x + abs.w - 14;
    float midY = abs.y + abs.h * 0.5f;
    ctx.line.SetColor(t.textColor.r, t.textColor.g, t.textColor.b, 160);
    // Up triangle
    ctx.line.Line2D(arrowX, midY - 3, arrowX + 4, midY - 7);
    ctx.line.Line2D(arrowX + 4, midY - 7, arrowX + 8, midY - 3);
    // Down triangle
    ctx.line.Line2D(arrowX, midY + 3, arrowX + 4, midY + 7);
    ctx.line.Line2D(arrowX + 4, midY + 7, arrowX + 8, midY + 3);

    // Border
    Color bc = isFocused() ? t.focusColor : (isHovered() ? t.inputBorderHover : t.inputBorder);
    if (ctx.clipRectIntersect(abs, clipped))
    {
        ctx.line.SetColor(bc.r, bc.g, bc.b, bc.a);
        ctx.line.RoundedRectangle(static_cast<int>(clipped.x), static_cast<int>(clipped.y),
                static_cast<int>(clipped.w), static_cast<int>(clipped.h), t.borderRadius, 6, false);
    }
}

void TimePicker::onMousePress(MouseEvent& e)
{
    if (!isEnabledInTree()) return;

    // Check up/down arrow area
    if (e.localX > rect_.w - 18)
    {
        float midY = rect_.h * 0.5f;
        if (e.localY < midY) adjustField(activeField_, 1); // up
        else
            adjustField(activeField_, -1); // down
        e.consumed = true;
        return;
    }

    // Determine which field was clicked
    activeField_ = hitField(e.localX);
    markDirty();
    e.consumed = true;
}

void TimePicker::onMouseScroll(MouseEvent& e)
{
    if (isHovered() || isFocused())
    {
        int delta = (e.scrollY > 0) ? 1 : -1;
        adjustField(activeField_, delta);
        e.consumed = true;
    }
}

void TimePicker::onKeyPress(KeyEvent& e)
{
    if (e.key == ig::retained::Key::Up)
    {
        adjustField(activeField_, 1);
        e.consumed = true;
    }
    else if (e.key == ig::retained::Key::Down)
    {
        adjustField(activeField_, -1);
        e.consumed = true;
    }
    else if (e.key == ig::retained::Key::Left)
    {
        if (activeField_ > Hour)
        {
            activeField_ = static_cast<Field>(activeField_ - 1);
            markDirty();
        }
        e.consumed = true;
    }
    else if (e.key == ig::retained::Key::Right)
    {
        int maxField = showSeconds_ ? Second : Minute;
        if (activeField_ < maxField)
        {
            activeField_ = static_cast<Field>(activeField_ + 1);
            markDirty();
        }
        e.consumed = true;
    }
}
