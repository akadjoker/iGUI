#include "MenuWidgets.hpp"
#include "FitClip.hpp"
#include "BasicWidgets.hpp"
#include "pch.hpp"

namespace
{

// The width a text takes for a sizeHint: never less than the estimate (characters * 0.6 em) every hint
// works from, and the real width when that is more (wide capitals, a larger font), so that a rectangle
// of the hinted size holds all of the text.
float hintedTextWidth(const String& text, const ig::retained::Font* font, float estimate)
{
    if (text.empty()) return estimate;
    const float real = WidgetApp::instance().textWidth(text.c_str(), font);
    return real > estimate ? real : estimate;
}

} // namespace

// ═════════════════════════════════════════════════════════════════════════════
//  Label
// ═════════════════════════════════════════════════════════════════════════════

Label::Label(const String& text)
        : text_(text)
{
}

void Label::setText(const String& t)
{
    if (text_ == t) return;
    text_ = t;
    width_ = TextWidthMemo();
    markDirty();
    invalidateLayoutIfHintChanged(hint_); // "00:00:01" after "00:00:00" asks for the same width: no layout pass
}
void Label::setColor(const Color& c)
{
    color_ = c;
}
void Label::setAlign(TextAlign a)
{
    align_ = a;
    markDirty();
}

void Label::setTextSize(float height)
{
    if (textSize_ == height) return;
    textSize_ = height;
    markDirty();
    invalidateLayoutIfHintChanged(hint_);
}
void Label::setLines(int lines)
{
    if (lines < 1) lines = 1;
    if (lines_ == lines) return;
    lines_ = lines;
    markDirty();
    invalidateLayoutIfHintChanged(hint_);
}
float Label::textHeight() const
{
    return textSize_ > 0.0f ? textSize_ : Theme::instance().fontSize;
}

float Label::dotsWidth() const
{
    const auto& t = Theme::instance();
    const ig::retained::Font* font = overrideFont_ ? overrideFont_ : WidgetApp::instance().font();
    if (dots_ < 0.0f || dotsFont_ != font || dotsHeight_ != t.fontSize)
    {
        dots_ = WidgetApp::instance().textWidth("...", overrideFont_);
        dotsFont_ = font;
        dotsHeight_ = t.fontSize;
    }
    return dots_;
}

Widget::Vec2f Label::sizeHint() const
{
    const auto& t = Theme::instance();
    // The width of the text as the font measures it (the estimate of 0.6 em a letter only where there is no font to measure
    // with). An eliding label asks for no more than a few dots: paint cuts it to whatever room the layout gives it, and a
    // long text must not widen what it sits in (a scroll area's content, a row of a panel); give it room with a stretch.
    const float size = textHeight();
    if (lines_ > 1) return hint_.note(Vec2f{ dotsWidth() + t.padding * 2, size * 1.3f * lines_ + t.padding * 2 });
    float w = 0.0f;
    if (!text_.empty())
    {
        const float estimate = text_.size() * size * 0.6f;
        const float room = elide_ ? dotsWidth() : 0.0f;
        if (elide_ && room > 0.0f && estimate > room)
        {
            w = room; // measuring a long text to ask for less than that would be the cost for nothing
        }
        else
        {
            w = WidgetApp::instance().textWidth(text_.c_str(), overrideFont_, size / t.fontSize, width_);
            if (!(w > 0.0f)) w = estimate;
            if (elide_ && room > 0.0f && w > room) w = room;
        }
    }
    return hint_.note(Vec2f{ w + t.padding * 2, size + t.padding * 2 });
}

void Label::paintLines(PaintContext& ctx, const Rect& area)
{
    const float step = textHeight() * 1.3f;
    float y = area.y + ctx.font.GetAscender();
    size_t at = 0;
    for (int line = 0; line < lines_ && at < text_.size(); ++line, y += step)
    {
        const size_t rest = text_.size() - at;
        size_t length = rest;
        if (line + 1 < lines_)
        {
            // as many whole words as there is room for, never less than one
            size_t end = 0;
            while (end < rest)
            {
                size_t next = text_.find(' ', at + end + (end > 0 ? 1 : 0));
                next = next == String::npos ? rest : next - at;
                if (end > 0 && ctx.font.GetTextWidth(text_.substr(at, next).c_str()) > area.w) break;
                end = next > end ? next : end + 1;
            }
            length = end;
        }
        ctx.printElided({ area.x, area.y, area.w, area.h }, text_.substr(at, length), y,
                ctx.font.GetAscender(), elideMode_);
        at += length;
        while (at < text_.size() && text_[at] == ' ') ++at;
    }
}

void Label::paint(PaintContext& ctx)
{
    if (!visible_) return;

    Rect abs = absoluteRect();
    if (ctx.isClipped(abs)) return;

    const auto& t = Theme::instance();
    const Color& c = isEnabledInTree() ? (color_.a > 0 ? color_ : (ctx.rowText.a > 0 ? ctx.rowText : t.textColor)) : t.textDisabled;

    if (overrideFont_) ctx.pushFont(overrideFont_);
    ctx.font.SetFontSize(textHeight());
    ctx.font.SetColor(c);
    ctx.font.SetBatch(&ctx.text);
    if (lines_ > 1)
    {
        paintLines(ctx, { abs.x + t.padding, abs.y + t.padding, abs.w - t.padding * 2, abs.h - t.padding * 2 });
        if (overrideFont_) ctx.popFont();
        Widget::paint(ctx);
        return;
    }

    float textW = ctx.font.GetTextWidth(text_.c_str());
    // an eliding label wider than its rectangle is cut with "..." instead of spilling over its
    // neighbours (a status bar message next to other labels)
    String cutText;
    const float room = abs.w - t.padding * 2;
    const bool cut = elide_ && abs.w > 0 && !text_.empty() && textW > room;
    if (cut)
    {
        cutText = ctx.fitText(text_, room, textW, elideMode_);
        textW = ctx.font.GetTextWidth(cutText.c_str());
    }
    const String& shown = cut ? cutText : text_;
    float tx;
    switch (cut ? TextAlign::LEFT : align_)
    {
        case TextAlign::CENTER:
            tx = abs.x + (abs.w - textW) * 0.5f;
            break;
        case TextAlign::RIGHT:
            tx = abs.x + abs.w - textW - t.padding;
            break;
        default:
            tx = abs.x + t.padding;
            break;
    }
    float asc = ctx.font.GetAscender();
    float ty = abs.y + (abs.h + asc) * 0.5f;

    Rect textRect = { tx, ty - asc, textW, asc };
    // Text wider than the rectangle (no elide, or a rectangle too narrow even for "...") is cut at it.
    if (!ctx.isClipped(textRect)) ctx.printWithin(abs, shown, tx, textW, ty, asc);
    if (overrideFont_) ctx.popFont();
    Widget::paint(ctx);
}

// ═════════════════════════════════════════════════════════════════════════════
//  Spacer
// ═════════════════════════════════════════════════════════════════════════════

Spacer::Spacer(float size)
        : size_(size)
{
}

Widget::Vec2f Spacer::sizeHint() const
{
    return { size_, size_ };
}

// ═════════════════════════════════════════════════════════════════════════════
//  Line (separator)
// ═════════════════════════════════════════════════════════════════════════════

Line::Line(float thickness)
        : thickness_(thickness)
{
}

Widget::Vec2f Line::sizeHint() const
{
    auto* p = widget_cast<BoxLayout>(parent());
    if (p && p->dir() == LayoutDir::Horizontal) return { thickness_, 0.0f };
    return { 0.0f, thickness_ };
}

void Line::paint(PaintContext& ctx)
{
    if (!visible_) return;

    Rect abs = absoluteRect();
    if (ctx.isClipped(abs)) return;

    auto* p = widget_cast<BoxLayout>(parent());
    bool vertical = p && p->dir() == LayoutDir::Horizontal;

    const Color lineColor = color();
    ctx.line.SetColor(lineColor.r, lineColor.g, lineColor.b, lineColor.a);
    int t = std::max(1, (int) std::round(thickness_));

    if (vertical)
    {
        float cx = abs.x + abs.w * 0.5f;
        float x0 = cx - (t - 1) * 0.5f;
        for (int i = 0; i < t; ++i) ctx.drawLine(x0 + i, abs.y, x0 + i, abs.y + abs.h);
    }
    else
    {
        float cy = abs.y + abs.h * 0.5f;
        float y0 = cy - (t - 1) * 0.5f;
        for (int i = 0; i < t; ++i) ctx.drawLine(abs.x, y0 + i, abs.x + abs.w, y0 + i);
    }
}

// ═════════════════════════════════════════════════════════════════════════════
//  LinkLabel
// ═════════════════════════════════════════════════════════════════════════════

LinkLabel::LinkLabel(const String& text, const String& url)
        : text_(text)
        , url_(url)
{
    acceptsFocus_ = true;
    cursor_ = CursorType::Hand;
    clicked.connect([this] { activate(); });
}

void LinkLabel::setText(const String& t)
{
    if (text_ == t) return;
    text_ = t;
    markDirty();
    invalidateLayoutIfHintChanged(hint_);
}

void LinkLabel::activate()
{
    if (!isEnabledInTree()) return;
    const String url = url_;
    const uint32_t deletions = WidgetApp::instance().deletions();
    linkClicked.emit(url);
    if (WidgetApp::instance().deletions() != deletions) return;
    WidgetApp::instance().openUrl(url);
}

Widget::Vec2f LinkLabel::sizeHint() const
{
    const auto& t = Theme::instance();
    const float w = hintedTextWidth(text_, overrideFont_, text_.size() * t.fontSize * 0.6f);
    return hint_.note(Vec2f{ w + t.padding * 2, t.fontSize + t.padding * 2 });
}

void LinkLabel::onKeyPress(KeyEvent& e)
{
    const bool accept = e.key == Key::Return || e.key == Key::KPEnter || e.key == Key::Space;
    if (accept && !e.shift && !e.ctrl && !e.alt)
    {
        e.consumed = true;
        activate();
        return;
    }
    Widget::onKeyPress(e);
}

void LinkLabel::paint(PaintContext& ctx)
{
    if (!visible_) return;

    Rect abs = absoluteRect();
    if (ctx.isClipped(abs)) return;

    const auto& t = Theme::instance();
    const bool lit = hovered_ || focused_;
    const Color& c = isEnabledInTree() ? (lit ? t.app.linkHover : t.app.link) : t.textDisabled;

    if (overrideFont_) ctx.pushFont(overrideFont_);
    ctx.font.SetFontSize(t.fontSize);
    ctx.font.SetColor(c);
    ctx.font.SetBatch(&ctx.text);

    const float textW = ctx.font.GetTextWidth(text_.c_str());
    const float tx = abs.x + t.padding;
    const float asc = ctx.font.GetAscender();
    const float ty = abs.y + (abs.h + asc) * 0.5f;

    Rect textRect = { tx, ty - asc, textW, asc };
    if (!ctx.isClipped(textRect)) ctx.printWithin(abs, text_, tx, textW, ty, asc);
    if (overrideFont_) ctx.popFont();

    if (lit && isEnabledInTree())
    {
        const float right = std::min(tx + textW, abs.x + abs.w);
        ctx.line.SetColor(c.r, c.g, c.b, c.a);
        ctx.line.Line2D(tx, ty + 2, right, ty + 2);
    }
    Widget::paint(ctx);
}

// ═════════════════════════════════════════════════════════════════════════════
//  Button
// ═════════════════════════════════════════════════════════════════════════════

Button::Button(const String& text)
        : text_(text)
{
    acceptsFocus_ = true;
    cursor_ = CursorType::Hand;
}

Button::~Button()
{
    setAction(nullptr);
}

void Button::setAction(Action* action)
{
    if (action_ == action) return;
    if (action_)
    {
        action_->changed.disconnect(actionChanged_);
        action_->destroyed.disconnect(actionDestroyed_);
        clicked.disconnect(actionClicked_);
    }
    action_ = action;
    if (action_)
    {
        actionChanged_ = action_->changed.connect([this] { syncAction(); });
        actionDestroyed_ = action_->destroyed.connect([this] { setAction(nullptr); });
        actionClicked_ = clicked.connect([this] { action_->trigger(); });
        syncAction();
    }
    markDirty();
}

void Button::syncAction()
{
    const bool iconChanged = iconId_ != action_->icon();
    iconId_ = action_->icon();
    setText(action_->text());
    if (iconChanged) invalidateLayoutIfHintChanged(hint_);
    setEnabled(action_->isEnabled());
    markDirty();
}

bool Button::isChecked() const
{
    return action_ ? action_->isCheckable() && action_->isChecked() : checkable_ && checked_;
}

bool Button::isCheckable() const
{
    return action_ ? action_->isCheckable() : checkable_;
}

void Button::setCheckable(bool checkable)
{
    if (checkable_ == checkable) return;
    checkable_ = checkable;
    checked_ = false;
    markDirty();
}

void Button::setChecked(bool checked)
{
    if (action_ || !checkable_ || checked_ == checked) return;
    checked_ = checked;
    markDirty();
}

bool Button::turnOver()
{
    if (action_ || !checkable_) return true;
    checked_ = !checked_;
    markDirty();
    WidgetApp& app = WidgetApp::instance();
    const uint32_t seen = app.deletions();
    toggled.emit(checked_);
    return !app.hasGone(this, seen);
}

void Button::onMouseRelease(MouseEvent& e)
{
    const bool click = pressed_ && e.button == 0 && isEnabledInTree() && absoluteRect().contains(e.x, e.y);
    if (click && !turnOver()) return;
    Widget::onMouseRelease(e);
}

void Button::onKeyPress(KeyEvent& e)
{
    if ((!action_ && !checkable_) || !focused_ || !isEnabledInTree() || e.ctrl || e.alt || e.super) return;
    if (e.key != Key::Return && e.key != Key::KPEnter && e.key != Key::Space) return;
    e.consumed = true;
    if (turnOver()) clicked.emit();
}

void Button::setText(const String& t)
{
    if (text_ == t) return;
    text_ = t;
    markDirty();
    invalidateLayoutIfHintChanged(hint_);
}
void Button::setAlign(TextAlign a)
{
    align_ = a;
    markDirty();
}

void Button::setIconSize(float size)
{
    if (iconSize_ == size) return;
    iconSize_ = size;
    markDirty();
    invalidateLayoutIfHintChanged(hint_);
}
Widget::Vec2f Button::sizeHint() const
{
    const auto& t = Theme::instance();
    // paint cuts a label wider than the width less its four paddings and the icon, so the hint holds all of it
    const float textW = hintedTextWidth(text_, overrideFont_, text_.size() * t.fontSize * 0.6f);
    float iconW = (iconId_ != IconId::None) ? ((iconSize_ > 0.f ? iconSize_ : t.fontSize) + iconGap()) : 0.f;
    return hint_.note(Vec2f{ textW + iconW + t.padding * 4, t.buttonHeight });
}

void Button::paint(PaintContext& ctx)
{
    if (!visible_) return;

    Rect abs = absoluteRect();
    if (ctx.isClipped(abs)) return;

    const auto& t = Theme::instance();

    Rect clipped;
    if (ctx.clipRectIntersect(abs, clipped))
    {
        Color bg;
        if (bgColor_.a > 0)
        {
            bg = bgColor_;
            if (pressed_ || isChecked())
            {
                bg.r = bg.r * 3 / 4;
                bg.g = bg.g * 3 / 4;
                bg.b = bg.b * 3 / 4;
            }
            else if (hovered_)
            {
                bg.r = std::min(255, bg.r + 20);
                bg.g = std::min(255, bg.g + 20);
                bg.b = std::min(255, bg.b + 20);
            }
        }
        else
        {
            bg = (pressed_ || isChecked()) ? t.buttonPressed : (hovered_ ? t.buttonHover : t.buttonNormal);
            if (look_ == Look::Primary)
                bg = pressed_ ? Theme::shade(t.dialogBtnPrimary, 0, 0.25f)
                              : (hovered_ ? t.dialogBtnPrimaryHover : t.dialogBtnPrimary);
            else if (look_ == Look::Flat && isChecked())
                bg = quiet_ && !hovered_ ? t.panelColor : t.toolbarChecked;
        }
        if (!isEnabledInTree()) bg = t.panelColor;
        const bool bare = look_ == Look::Flat && bgColor_.a == 0 &&
                          (!isEnabledInTree() || (!pressed_ && !hovered_ && (!isChecked() || quiet_)));
        if (bare) bg.a = 0;

        const bool shaded = !bare && t.controlGradient > 0.0f && isEnabledInTree();
        if (shaded)
        {
            // Lighter above, darker below; a pressed button is the other way round.
            const float g = t.controlGradient;
            Color lit = Theme::shade(bg, 255, g), dim = Theme::shade(bg, 0, g * 0.12f);
            if (pressed_) std::swap(lit, dim);
            ctx.fillRoundedRectGradient(clipped.x, clipped.y, clipped.w, clipped.h, t.borderRadius, lit, dim);
        }
        else if (!bare)
        {
            ctx.fill.SetColor(bg.r, bg.g, bg.b, bg.a);
            ctx.fill.RoundedRectangle(clipped.x, clipped.y, clipped.w, clipped.h, t.borderRadius, 6,
                    true);
        }

        Color bc = focused_ ? t.focusColor : t.buttonBorder;
        if (look_ == Look::Primary && !focused_ && isEnabledInTree()) bc = Theme::shade(bg, 255, 0.18f);
        if (look_ == Look::Normal || focused_ || (look_ == Look::Primary) || (pressed_ && !bare))
        {
            ctx.line.SetColor(bc.r, bc.g, bc.b, bc.a);
            ctx.line.RoundedRectangle(clipped.x, clipped.y, clipped.w, clipped.h, t.borderRadius, 6,
                    false);
        }

        if (isChecked() && isEnabledInTree() && clipped.w > 12.0f && clipped.h > 8.0f)
        {
            // It stays down: told by a bar too, since the background of some themes hardly changes.
            ctx.fill.SetColor(t.focusColor);
            ctx.fillRect(clipped.x + 6.0f, clipped.bottom() - 4.0f, clipped.w - 12.0f, 2.0f);
        }

        if (t.buttonHoverRing.a > 0 && hovered_ && !pressed_ && isEnabledInTree())
        {
            const Color& ring = t.buttonHoverRing;
            ctx.line.SetColor(ring.r, ring.g, ring.b, ring.a);
            ctx.line.RoundedRectangle(clipped.x + 1.0f, clipped.y + 1.0f, clipped.w - 2.0f, clipped.h - 2.0f,
                    std::max(0.0f, t.borderRadius - 1.0f), 6, false);
            ctx.line.SetColor(ring.r, ring.g, ring.b, static_cast<unsigned char>(ring.a * 0.5f));
            ctx.line.RoundedRectangle(clipped.x + 2.0f, clipped.y + 2.0f, clipped.w - 4.0f, clipped.h - 4.0f,
                    std::max(0.0f, t.borderRadius - 2.0f), 6, false);
        }
    }

    if (overrideFont_) ctx.pushFont(overrideFont_);
    ctx.font.SetFontSize(t.fontSize);
    const bool faint = !isEnabledInTree() || (quiet_ && !hovered_);
    Color face = faint ? t.textDisabled : t.textColor;
    if (look_ == Look::Primary && isEnabledInTree()) face = Color(255, 255, 255, 255);
    else if (look_ == Look::Flat && !faint && isChecked())
        face = t.isLight() ? t.textColor : Color(255, 255, 255, 255);
    ctx.font.SetColor(face);
    ctx.font.SetBatch(&ctx.text);
    float textW = ctx.font.GetTextWidth(text_.c_str());

    // an icon-only button gives the icon the button's height
    float iconSz = iconSize_ > 0.f ? iconSize_
                   : text_.empty() ? Math::max2(t.fontSize, Math::min2(abs.w, abs.h) - 6.f)
                                   : t.fontSize;
    float iconW = (iconId_ != IconId::None) ? (iconSz + (text_.empty() ? 0.f : iconGap())) : 0.f;

    // a label wider than the button is cut with "..." instead of spilling over its neighbours
    String cutText;
    float room = abs.w - iconW - t.padding * 4;
    bool cut = !text_.empty() && textW > room + 0.01f && abs.w > 0; // a hair of room: the hint is this sum
    if (cut)
    {
        cutText = ctx.fitText(text_, room);
        textW = ctx.font.GetTextWidth(cutText.c_str());
    }
    const String& shown = cut ? cutText : text_;
    float totalW = iconW + textW;

    float tx;
    switch (cut ? TextAlign::LEFT : align_)
    {
        case TextAlign::LEFT:
            tx = abs.x + t.padding * 2;
            break;
        case TextAlign::RIGHT:
            tx = abs.x + abs.w - totalW - t.padding * 2;
            break;
        default:
            tx = abs.x + (abs.w - totalW) * 0.5f;
            break;
    }

    // Draw icon
    if (iconId_ != IconId::None)
    {
        float iy = abs.y + (abs.h - iconSz) * 0.5f;
        Color tint = t.iconColor;
        if (faint) tint.a = static_cast<unsigned char>(tint.a * 0.35f);
        ctx.drawIcon(iconId_, tx, iy, iconSz, tint);
        tx += iconW;
    }

    float asc = ctx.font.GetAscender();
    float ty = abs.y + (abs.h + asc) * 0.5f;

    Rect textRect = { tx, ty - asc, textW, asc };
    if (!ctx.isClipped(textRect)) ctx.font.Print(shown.c_str(), tx, ty);

    if (overrideFont_) ctx.popFont();
    // paint children (no clip needed — button children are rare)
    for (auto& c: children_) c->paint(ctx);
}

// ═════════════════════════════════════════════════════════════════════════════
//  ImageButton
// ═════════════════════════════════════════════════════════════════════════════

Widget::Vec2f ImageButton::sizeHint() const
{
    float w = rect_.w > 0 ? rect_.w : (srcRect_.width + iconPad_ * 2);
    float h = rect_.h > 0 ? rect_.h : (srcRect_.height + iconPad_ * 2);
    return hint_.note(Vec2f{ w, h });
}

void ImageButton::paint(PaintContext& ctx)
{
    if (!visible_) return;

    Rect abs = absoluteRect();
    if (ctx.isClipped(abs)) return;

    const auto& t = Theme::instance();

    Rect clipped;
    if (ctx.clipRectIntersect(abs, clipped))
    {
        Color bg;
        if (bgColor_.a > 0)
        {
            bg = bgColor_;
            if (pressed_)
            {
                bg.r = bg.r * 3 / 4;
                bg.g = bg.g * 3 / 4;
                bg.b = bg.b * 3 / 4;
            }
            else if (hovered_)
            {
                bg.r = std::min(255, bg.r + 20);
                bg.g = std::min(255, bg.g + 20);
                bg.b = std::min(255, bg.b + 20);
            }
        }
        else
        {
            bg = pressed_ ? t.buttonPressed : (hovered_ ? t.buttonHover : t.buttonNormal);
        }
        if (!isEnabledInTree()) bg = t.panelColor;

        ctx.fill.SetColor(bg.r, bg.g, bg.b, bg.a);
        ctx.fill.RoundedRectangle(clipped.x, clipped.y, clipped.w, clipped.h, t.borderRadius, 6,
                true);

        Color bc = focused_ ? t.focusColor : t.buttonBorder;
        ctx.line.SetColor(bc.r, bc.g, bc.b, bc.a);
        ctx.line.RoundedRectangle(clipped.x, clipped.y, clipped.w, clipped.h, t.borderRadius, 6,
                false);
    }

    if (tex_ && texW_ > 0 && texH_ > 0 && srcRect_.width > 0 && srcRect_.height > 0)
    {
        float dstW = abs.w - iconPad_ * 2;
        float dstH = abs.h - iconPad_ * 2;
        float scale = std::min(dstW / srcRect_.width, dstH / srcRect_.height);
        float iw = srcRect_.width * scale;
        float ih = srcRect_.height * scale;
        float ix = abs.x + (abs.w - iw) * 0.5f;
        float iy = abs.y + (abs.h - ih) * 0.5f;

        float tw = static_cast<float>(texW_);
        float th = static_cast<float>(texH_);
        ig::retained::Rect uv = { srcRect_.x / tw, srcRect_.y / th, srcRect_.width / tw,
            srcRect_.height / th };
        Rect dst = { ix, iy, iw, ih };
        // a disabled button shows its image faded, as the text of a disabled Button is
        Color tint = tint_;
        if (!isEnabledInTree()) tint.a = static_cast<unsigned char>(tint.a * 0.4f);
        ctx.drawImage(tex_, dst, uv, tint);
    }

    Widget::paint(ctx);
}

// ═════════════════════════════════════════════════════════════════════════════
//  IconButton
// ═════════════════════════════════════════════════════════════════════════════

IconButton::IconButton(Icon icon)
        : icon_(icon),
          targetIcon_(icon)
{
    acceptsFocus_ = true;
    cursor_ = CursorType::Hand;
}

void IconButton::setIcon(Icon icon)
{
    if (icon == targetIcon_) return;
    if (animated_)
    {
        icon_ = targetIcon_;
        targetIcon_ = icon;
        animProgress_ = 0.0f;
    }
    else
    {
        icon_ = icon;
        targetIcon_ = icon;
        animProgress_ = 1.0f;
    }
    markDirty();
}

Widget::Vec2f IconButton::sizeHint() const
{
    return { 32.0f, Theme::instance().buttonHeight };
}

void IconButton::paint(PaintContext& ctx)
{
    if (!visible_) return;

    Rect abs = absoluteRect();
    if (ctx.isClipped(abs)) return;

    const auto& t = Theme::instance();

    if (animated_ && animProgress_ < 1.0f)
    {
        float dt = WidgetApp::instance().deltaTime();
        WidgetApp::instance().requestFrame(); // (animating: the next frame too)
        animProgress_ += dt * 4.0f;
        if (animProgress_ >= 1.0f)
        {
            animProgress_ = 1.0f;
            icon_ = targetIcon_;
        }
        markDirty();
    }

    Rect clipped;
    if (ctx.clipRectIntersect(abs, clipped))
    {
        Color bg = pressed_ ? t.buttonPressed : (hovered_ ? t.buttonHover : t.buttonNormal);
        if (!isEnabledInTree()) bg = t.panelColor;
        ctx.fill.SetColor(bg.r, bg.g, bg.b, bg.a);
        ctx.fill.RoundedRectangle(clipped.x, clipped.y, clipped.w, clipped.h, t.borderRadius, 6,
                true);

        Color bc = focused_ ? t.focusColor : t.buttonBorder;
        ctx.line.SetColor(bc.r, bc.g, bc.b, bc.a);
        ctx.line.RoundedRectangle(clipped.x, clipped.y, clipped.w, clipped.h, t.borderRadius, 6,
                false);
    }

    float progress = animProgress_;
    if (animated_ && progress < 1.0f)
    {
        Color oldColor = iconColor();
        oldColor.a = static_cast<unsigned char>(iconColor().a * (1.0f - progress));
        Color newColor = iconColor();
        newColor.a = static_cast<unsigned char>(iconColor().a * progress);

        ctx.line.SetColor(oldColor.r, oldColor.g, oldColor.b, oldColor.a);
        drawIcon(ctx, abs, icon_, 1.0f - progress);
        ctx.line.SetColor(newColor.r, newColor.g, newColor.b, newColor.a);
        drawIcon(ctx, abs, targetIcon_, progress);
    }
    else
    {
        ctx.line.SetColor(iconColor().r, iconColor().g, iconColor().b, iconColor().a);
        drawIcon(ctx, abs, targetIcon_, 1.0f);
    }

    Widget::paint(ctx);
}

void IconButton::drawIcon(PaintContext& ctx, const Rect& abs, Icon icon, float t)
{
    float iconSize = 14.0f;
    float cx = abs.x + abs.w * 0.5f;
    float cy = abs.y + abs.h * 0.5f;
    float hs = iconSize * 0.5f;
    float lw = lineWidth_;

    switch (icon)
    {
        case Hamburger:
        {
            float left = cx - hs;
            float y0 = cy - hs + 1;
            float y1 = cy;
            float y2 = cy + hs - 1;
            ctx.fill.SetColor(iconColor().r, iconColor().g, iconColor().b,
                    static_cast<unsigned char>(iconColor().a * t));
            ctx.fill.Rectangle(static_cast<int>(left), static_cast<int>(y0 - lw * 0.5f),
                    static_cast<int>(iconSize), static_cast<int>(lw), true);
            ctx.fill.Rectangle(static_cast<int>(left), static_cast<int>(y1 - lw * 0.5f),
                    static_cast<int>(iconSize), static_cast<int>(lw), true);
            ctx.fill.Rectangle(static_cast<int>(left), static_cast<int>(y2 - lw * 0.5f),
                    static_cast<int>(iconSize), static_cast<int>(lw), true);
            break;
        }
        case Close:
        {
            float left = cx - hs, right = cx + hs;
            float top = cy - hs, bot = cy + hs;
            ctx.line.Line2D(left, top, right, bot);
            ctx.line.Line2D(right, top, left, bot);
            break;
        }
        case ArrowLeft:
        {
            float left = cx - hs * 0.6f, right = cx + hs * 0.6f;
            ctx.line.Line2D(right, cy - hs, left, cy);
            ctx.line.Line2D(left, cy, right, cy + hs);
            break;
        }
        case ArrowRight:
        {
            float left = cx - hs * 0.6f, right = cx + hs * 0.6f;
            ctx.line.Line2D(left, cy - hs, right, cy);
            ctx.line.Line2D(right, cy, left, cy + hs);
            break;
        }
        case ArrowUp:
        {
            float top = cy - hs * 0.6f, bot = cy + hs * 0.6f;
            ctx.line.Line2D(cx - hs, bot, cx, top);
            ctx.line.Line2D(cx, top, cx + hs, bot);
            break;
        }
        case ArrowDown:
        {
            float top = cy - hs * 0.6f, bot = cy + hs * 0.6f;
            ctx.line.Line2D(cx - hs, top, cx, bot);
            ctx.line.Line2D(cx, bot, cx + hs, top);
            break;
        }
        case Plus:
        {
            ctx.line.Line2D(cx - hs, cy, cx + hs, cy);
            ctx.line.Line2D(cx, cy - hs, cx, cy + hs);
            break;
        }
        case Minus:
        {
            ctx.line.Line2D(cx - hs, cy, cx + hs, cy);
            break;
        }
        case Check:
        {
            float x0 = cx - hs, x1 = cx - hs * 0.3f, x2 = cx + hs;
            float y0 = cy, y1 = cy + hs * 0.6f, y2 = cy - hs * 0.5f;
            ctx.line.Line2D(x0, y0, x1, y1);
            ctx.line.Line2D(x1, y1, x2, y2);
            break;
        }
        case Chevron:
        {
            float left = cx - hs * 0.4f, right = cx + hs * 0.4f;
            ctx.line.Line2D(left, cy - hs, right, cy);
            ctx.line.Line2D(right, cy, left, cy + hs);
            break;
        }
    }
}

// ═════════════════════════════════════════════════════════════════════════════
//  Panel
// ═════════════════════════════════════════════════════════════════════════════

void Panel::setBgColor(const Color& c)
{
    bgColor_ = c;
}

void Panel::setBorderColor(const Color& c)
{
    borderColor_ = c;
    markDirty();
}

void Panel::layout()
{
    for (auto* c: children_)
    {
        c->setRect({ 0, 0, rect_.w, rect_.h });
        c->layout();
    }
}

void Panel::paint(PaintContext& ctx)
{
    if (!visible_) return;

    Rect abs = absoluteRect();
    if (ctx.isClipped(abs)) return;

    const auto& t = Theme::instance();

    Rect clipped;
    if (ctx.clipRectIntersect(abs, clipped))
    {
        const Color panelBg = bgColor();
        ctx.fill.SetColor(panelBg.r, panelBg.g, panelBg.b, panelBg.a);
        ctx.fill.RoundedRectangle(clipped.x, clipped.y, clipped.w, clipped.h, t.borderRadius, 6,
                true);

        const Color border = borderColor();
        ctx.line.SetColor(border.r, border.g, border.b, border.a);
        ctx.line.RoundedRectangle(clipped.x, clipped.y, clipped.w, clipped.h, t.borderRadius, 6,
                false);
    }

    ctx.pushClip(abs);
    for (auto& c: children_) c->paint(ctx);
    ctx.popClip();
}

// ═════════════════════════════════════════════════════════════════════════════
//  CheckBox
// ═════════════════════════════════════════════════════════════════════════════

CheckBox::CheckBox(const String& text)
        : text_(text)
{
    acceptsFocus_ = true;
    cursor_ = CursorType::Hand;
    clicked.connect(
            [this]()
            {
                checked_ = !checked_;
                markDirty();
                WidgetApp& app = WidgetApp::instance();
                if (app.emitGone(this, toggled, checked_)) return; // (a handler took the box out of the tree: see WidgetApp::hasGone)
                app.fireEvent("toggle", this);
            });
}

void CheckBox::setText(const String& t)
{
    if (text_ == t) return;
    text_ = t;
    markDirty();
    invalidateLayoutIfHintChanged(hint_);
}
void CheckBox::setChecked(bool c)
{
    checked_ = c;
    markDirty();
}

Widget::Vec2f CheckBox::sizeHint() const
{
    const auto& t = Theme::instance();
    float boxSize = t.fontSize;
    const float textW = hintedTextWidth(text_, overrideFont_, text_.size() * t.fontSize * 0.6f);
    return hint_.note(Vec2f{ boxSize + t.padding * 2 + textW, t.fontSize + t.padding * 2 });
}

void CheckBox::paint(PaintContext& ctx)
{
    if (!visible_) return;

    Rect abs = absoluteRect();
    if (ctx.isClipped(abs)) return;

    const auto& t = Theme::instance();
    float boxSize = t.fontSize;
    float bx = abs.x + t.padding;
    float by = abs.y + (abs.h - boxSize) * 0.5f;

    Rect boxRect = { bx, by, boxSize, boxSize };
    Rect clippedBox;
    if (ctx.clipRectIntersect(boxRect, clippedBox))
    {
        Color bg = hovered_ ? t.inputBgHover : t.inputBg;
        ctx.fill.SetColor(bg.r, bg.g, bg.b, bg.a);
        ctx.fill.Rectangle(clippedBox.x, clippedBox.y, clippedBox.w, clippedBox.h, true);

        Color border = focused_ ? t.focusColor : (hovered_ ? t.inputBorderHover : t.inputBorder);
        ctx.line.SetColor(border.r, border.g, border.b, border.a);
        ctx.line.Rectangle(clippedBox.x, clippedBox.y, clippedBox.w, clippedBox.h, false);

        if (checked_) ctx.drawCheckMark(boxRect, t.checkMark);
    }

    if (overrideFont_) ctx.pushFont(overrideFont_);
    ctx.font.SetFontSize(t.fontSize);
    ctx.font.SetColor(isEnabledInTree() ? t.textColor : t.textDisabled);
    ctx.font.SetBatch(&ctx.text);
    float tx = bx + boxSize + t.padding;
    float asc = ctx.font.GetAscender();
    float ty = abs.y + (abs.h + asc) * 0.5f;

    Rect textRect = { tx, ty - asc, abs.w, asc };
    // A text longer than the room beside the box is cut at the check box's rectangle.
    if (!ctx.isClipped(textRect)) ctx.printWithin(abs, text_, tx, ctx.font.GetTextWidth(text_.c_str()), ty, asc);
    if (overrideFont_) ctx.popFont();
    Widget::paint(ctx);
}

// ═════════════════════════════════════════════════════════════════════════════
//  RadioGroup
// ═════════════════════════════════════════════════════════════════════════════

RadioGroup::~RadioGroup()
{
    for (auto* rb: buttons_) rb->group_ = nullptr;
}

void RadioGroup::add(RadioButton* rb)
{
    buttons_.push_back(rb);
}

void RadioGroup::remove(RadioButton* rb)
{
    buttons_.erase(std::remove(buttons_.begin(), buttons_.end(), rb), buttons_.end());
    if (selected_ == rb) selected_ = nullptr;
}

int RadioGroup::selectedIndex() const
{
    for (int i = 0; i < static_cast<int>(buttons_.size()); ++i)
        if (buttons_[i] == selected_) return i;
    return -1;
}

void RadioGroup::select(RadioButton* rb)
{
    if (selected_ == rb) return;

    if (selected_)
    {
        selected_->selected_ = false;
        selected_->markDirty();
    }

    selected_ = rb;
    if (rb)
    {
        rb->selected_ = true;
        rb->markDirty();
        rb->toggled.emit(true);
    }

    selectionChanged.emit(selectedIndex());
}

// ═════════════════════════════════════════════════════════════════════════════
//  RadioButton
// ═════════════════════════════════════════════════════════════════════════════

RadioButton::RadioButton(const String& text, RadioGroup* group)
        : text_(text),
          group_(group)
{
    acceptsFocus_ = true;
    cursor_ = CursorType::Hand;

    if (group_) group_->add(this);

    clicked.connect([this]() { setSelected(true); });
}

RadioButton::~RadioButton()
{
    if (group_) group_->remove(this);
}

void RadioButton::setSelected(bool s)
{
    if (s && group_) group_->select(this);
    else if (s && !selected_)
    {
        // no group: one of those with the same parent, like the buttons of a group
        if (parent_)
            for (Widget* w: parent_->children())
            {
                RadioButton* other = widget_cast<RadioButton>(w);
                if (!other || other->group_ || !other->selected_) continue;
                other->selected_ = false;
                other->markDirty();
            }
        selected_ = true;
        markDirty();
        toggled.emit(true); // (last: a handler may take the button out of the tree)
    }
    else if (!s && selected_)
    {
        selected_ = false;
        markDirty();
        toggled.emit(false);
    }
}

void RadioButton::setGroup(RadioGroup* g)
{
    if (group_) group_->remove(this);
    group_ = g;
    if (group_) group_->add(this);
}

Widget::Vec2f RadioButton::sizeHint() const
{
    const auto& t = Theme::instance();
    float circSize = t.fontSize;
    const float textW = hintedTextWidth(text_, overrideFont_, text_.size() * t.fontSize * 0.6f);
    return hint_.note(Vec2f{ circSize + t.padding * 2 + textW, t.fontSize + t.padding * 2 });
}

void RadioButton::paint(PaintContext& ctx)
{
    if (!visible_) return;

    Rect abs = absoluteRect();
    if (ctx.isClipped(abs)) return;

    const auto& t = Theme::instance();
    float r = t.fontSize * 0.5f;
    float cx = abs.x + t.padding + r;
    float cy = abs.y + abs.h * 0.5f;

    Color border = focused_ ? t.focusColor : (hovered_ ? t.inputBorderHover : t.inputBorder);
    ctx.line.SetColor(border.r, border.g, border.b, border.a);
    ctx.lineCircle(cx, cy, r);

    Color bg = hovered_ ? t.inputBgHover : t.inputBg;
    ctx.fill.SetColor(bg.r, bg.g, bg.b, bg.a);
    ctx.fillCircle(cx, cy, r - 1.0f);

    if (selected_)
    {
        ctx.fill.SetColor(t.checkMark.r, t.checkMark.g, t.checkMark.b, t.checkMark.a);
        ctx.fillCircle(cx, cy, r * 0.45f);
    }

    if (overrideFont_) ctx.pushFont(overrideFont_);
    ctx.font.SetFontSize(t.fontSize);
    ctx.font.SetColor(isEnabledInTree() ? t.textColor : t.textDisabled);
    ctx.font.SetBatch(&ctx.text);
    float rtx = abs.x + t.padding + t.fontSize + t.padding;
    float asc2 = ctx.font.GetAscender();
    float rty = abs.y + (abs.h + asc2) * 0.5f;

    Rect trRect = { rtx, rty - asc2, abs.w, asc2 };
    if (!ctx.isClipped(trRect)) ctx.printWithin(abs, text_, rtx, ctx.font.GetTextWidth(text_.c_str()), rty, asc2);
    if (overrideFont_) ctx.popFont();
    Widget::paint(ctx);
}

// ═════════════════════════════════════════════════════════════════════════════
//  Switch
// ═════════════════════════════════════════════════════════════════════════════

Switch::Switch(const String& text)
        : text_(text)
{
    acceptsFocus_ = true;
    cursor_ = CursorType::Hand;

    clicked.connect(
            [this]()
            {
                on_ = !on_;
                markDirty();
                toggled.emit(on_);
            });
}

void Switch::setOn(bool v)
{
    if (on_ != v)
    {
        on_ = v;
        markDirty();
        toggled.emit(on_);
    }
}

Widget::Vec2f Switch::sizeHint() const
{
    const auto& t = Theme::instance();
    float trackW = 36.0f;
    float trackH = 18.0f;
    const float textW = hintedTextWidth(text_, overrideFont_, text_.size() * t.fontSize * 0.6f);
    float w = trackW + (text_.empty() ? 0 : t.padding + textW);
    return hint_.note(Vec2f{ w + t.padding * 2, max2(trackH, t.fontSize) + t.padding * 2 });
}

void Switch::paint(PaintContext& ctx)
{
    if (!visible_) return;

    Rect abs = absoluteRect();
    if (ctx.isClipped(abs)) return;

    const auto& t = Theme::instance();
    float trackW = 36.0f;
    float trackH = 18.0f;
    float swx = abs.x + t.padding;
    float swy = abs.y + (abs.h - trackH) * 0.5f;
    float thumbR = trackH * 0.5f - 2.0f;

    Color trackCol = on_ ? (onColor_.a ? onColor_ : t.switchOn) : (offColor_.a ? offColor_ : t.switchOff);
    if (hovered_)
    {
        trackCol.r = static_cast<u8>(std::min(255, trackCol.r + 15));
        trackCol.g = static_cast<u8>(std::min(255, trackCol.g + 15));
        trackCol.b = static_cast<u8>(std::min(255, trackCol.b + 15));
    }
    ctx.fill.SetColor(trackCol.r, trackCol.g, trackCol.b, trackCol.a);
    ctx.fillRoundedRect(swx, swy, trackW, trackH, trackH * 0.5f, 8);

    Color brd = focused_ ? t.focusColor : (hovered_ ? t.inputBorderHover : t.inputBorder);
    ctx.line.SetColor(brd.r, brd.g, brd.b, brd.a);
    ctx.lineRoundedRect(swx, swy, trackW, trackH, trackH * 0.5f, 8);

    float thumbX = on_ ? (swx + trackW - trackH * 0.5f) : (swx + trackH * 0.5f);
    float thumbY = swy + trackH * 0.5f;
    ctx.fill.SetColor(t.switchThumb.r, t.switchThumb.g, t.switchThumb.b, t.switchThumb.a);
    ctx.fillCircle(thumbX, thumbY, thumbR);

    if (overrideFont_) ctx.pushFont(overrideFont_);
    if (!text_.empty())
    {
        ctx.font.SetFontSize(t.fontSize);
        ctx.font.SetColor(isEnabledInTree() ? t.textColor : t.textDisabled);
        ctx.font.SetBatch(&ctx.text);
        float lx = swx + trackW + t.padding;
        float asc3 = ctx.font.GetAscender();
        float ly = abs.y + (abs.h + asc3) * 0.5f;

        Rect textRect = { lx, ly - asc3, abs.w, asc3 };
        if (!ctx.isClipped(textRect)) ctx.printWithin(abs, text_, lx, ctx.font.GetTextWidth(text_.c_str()), ly, asc3);
    }
    if (overrideFont_) ctx.popFont();
    Widget::paint(ctx);
}

// ═════════════════════════════════════════════════════════════════════════════
//  Toolbar
// ═════════════════════════════════════════════════════════════════════════════

Toolbar::Toolbar(float height)
        : height_(height)
{
}

IconButton* Toolbar::addButton(const String& tooltip, IconButton::Icon icon,
        ct::Function<void()> onClick)
{
    auto* btn = createChild<IconButton>(icon);
    btn->setSize(height_ - 4, height_ - 4);
    if (!tooltip.empty()) btn->setTooltip(tooltip);
    if (onClick) btn->clicked.connect([cb = std::move(onClick)]() { cb(); });
    markDirty();
    return btn;
}

Widget* Toolbar::addWidget(Widget* w)
{
    addChild(w);
    markDirty();
    return w;
}

void Toolbar::addSeparator()
{
    auto* sep = createChild<Line>(1.0f);
    sep->setSize(1, height_ - 8);
    markDirty();
}

void Toolbar::layout()
{
    float x = spacing_;
    for (auto* c: children_)
    {
        if (!c->isVisible()) continue;
        auto hint = c->sizeHint();
        float cw = hint.x > 0 ? hint.x : c->rect().w;
        float ch = hint.y > 0 ? hint.y : c->rect().h;
        ch = std::min(ch, height_ - 4.0f);
        float yoff = (height_ - ch) * 0.5f;
        c->setPosition(x, yoff);
        c->setSize(cw, ch);
        x += cw + spacing_;
    }
}

Widget::Vec2f Toolbar::sizeHint() const
{
    float w = spacing_;
    for (auto* c: children_)
    {
        if (!c->isVisible()) continue;
        auto hint = c->sizeHint();
        w += (hint.x > 0 ? hint.x : c->rect().w) + spacing_;
    }
    return { w, height_ };
}

void Toolbar::paint(PaintContext& ctx)
{
    if (!visible_) return;
    Rect abs = absoluteRect();
    if (ctx.isClipped(abs)) return;
    float needW = 0.0f, needH = 0.0f;
    for (const Widget* c: children_)
        if (c->isVisible())
        {
            needW = Math::max2(needW, c->rect().x + c->rect().w);
            needH = Math::max2(needH, c->rect().y + c->rect().h);
        }
    FitClip fit(ctx, abs, needW, needH);

    Color bg = bgColor_.a > 0 ? bgColor_ : Theme::instance().panelColor;
    Rect clipped;
    if (ctx.clipRectIntersect(abs, clipped))
    {
        ctx.fill.SetColor(bg.r, bg.g, bg.b, bg.a);
        ctx.fill.Rectangle(static_cast<int>(clipped.x), static_cast<int>(clipped.y),
                static_cast<int>(clipped.w), static_cast<int>(clipped.h), true);
    }

    // Bottom border
    const auto& t = Theme::instance();
    ctx.line.SetColor(t.borderColor.r, t.borderColor.g, t.borderColor.b, t.borderColor.a);
    ctx.line.Line2D(abs.x, abs.y + abs.h - 1, abs.x + abs.w, abs.y + abs.h - 1);

    Widget::paint(ctx);
}
