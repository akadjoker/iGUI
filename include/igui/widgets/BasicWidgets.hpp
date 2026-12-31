#pragma once

#include "Theme.hpp"
#include "Widget.hpp"
#include <ct/function.hpp>
#include <igui/widgets/String.hpp>

namespace ig
{
namespace retained
{
class RadioButton;

// ═════════════════════════════════════════════════════════════════════════════

class Label : public Widget
{
public:
    IG_WIDGET_CLASS(Label, Widget);

    explicit Label(const String& text = "");

    /// @brief Set the display text.
    void setText(const String& t);
    /// @brief Get the current display text.
    const String& text() const
    {
        return text_;
    }

    /// @brief Set the text color.
    void setColor(const Color& c);
    /// @brief Set horizontal text alignment.
    void setAlign(TextAlign a);
    /// @brief Get horizontal text alignment.
    TextAlign align() const
    {
        return align_;
    }
    /// @brief Cut the text with "..." when it is wider than the widget (off by default: a label
    /// normally takes the size of its text). An eliding label asks for no more than a few dots as
    /// its size hint, so a long text does not widen what it sits in: give it room with setStretch()
    /// (in a horizontal row) or the width of its parent (in a vertical one).
    void setElide(bool on)
    {
        if (elide_ == on) return;
        elide_ = on;
        invalidateLayoutIfHintChanged(hint_); // a label with no text, or a short one, asks for the same either way
    }
    /// @brief The same, cut in the middle: of a path the start and the end say most.
    void setElideMiddle(bool on)
    {
        setElideMode(on ? ElideMode::Middle : ElideMode::End);
        setElide(on);
    }
    bool elide() const
    {
        return elide_;
    }
    /// @brief Where an eliding label is cut (ElideMode::End, the default).
    void setElideMode(ElideMode mode)
    {
        if (elideMode_ == mode) return;
        elideMode_ = mode;
        markDirty();
    }
    ElideMode elideMode() const
    {
        return elideMode_;
    }
    /// @brief The height of the text (0, the default: the theme's fontSize). A title, a caption.
    void setTextSize(float height);
    float textSize() const
    {
        return textSize_;
    }
    /// @brief Break the text at its words, in up to @p lines lines of the width the layout gives;
    ///        the last one ends with "..." when there is more. The label asks for the height of
    ///        all of them. 1 (the default): one line, as ever.
    void setLines(int lines);
    int lines() const
    {
        return lines_;
    }

    Vec2f sizeHint() const override;
    void paint(PaintContext& ctx) override;

private:
    float textHeight() const;
    void paintLines(PaintContext& ctx, const Rect& area);
    // the width of "..." in the font and the text height it was measured at: an eliding label asks for that much
    float dotsWidth() const;

    String text_;
    Color color_ = Color(0, 0, 0, 0); // alpha 0: follow the theme's text colour
    TextAlign align_ = TextAlign::LEFT;
    bool elide_ = false;
    ElideMode elideMode_ = ElideMode::End;
    float textSize_ = 0.0f;
    int lines_ = 1;
    mutable HintMemo hint_;               // what sizeHint() was last time: setText asks for a layout only when it changes
    mutable TextWidthMemo width_;
    mutable float dots_ = -1.0f;
    mutable const ig::retained::Font* dotsFont_ = nullptr;
    mutable float dotsHeight_ = 0.0f;
};

// ═════════════════════════════════════════════════════════════════════════════
//  LinkLabel — text that opens an address: link colour, underline under the pointer, hand cursor,
//  keyboard focus, Enter or Space activate. Activating emits linkClicked(url) and calls the
//  application's WidgetApp::openUrl hook when there is one (iGUI opens nothing itself).
// ═════════════════════════════════════════════════════════════════════════════

class LinkLabel : public Widget
{
public:
    IG_WIDGET_CLASS(LinkLabel, Widget);

    explicit LinkLabel(const String& text = "", const String& url = "");

    void setText(const String& t);
    const String& text() const
    {
        return text_;
    }
    void setUrl(const String& u)
    {
        url_ = u;
    }
    const String& url() const
    {
        return url_;
    }

    /// @brief Same as a click: emits linkClicked and calls the openUrl hook.
    void activate();

    Signal<const String&> linkClicked;

    Vec2f sizeHint() const override;
    void paint(PaintContext& ctx) override;
    void onKeyPress(KeyEvent& e) override;

private:
    String text_;
    String url_;
    mutable HintMemo hint_;
};

// ═════════════════════════════════════════════════════════════════════════════
//  Spacer — invisible widget that takes up space in layouts
// ═════════════════════════════════════════════════════════════════════════════

class Spacer : public Widget
{
public:
    IG_WIDGET_CLASS(Spacer, Widget);

    explicit Spacer(float size = 0.0f);

    Vec2f sizeHint() const override;
    void paint(PaintContext&) override
    {
    } // invisible

private:
    float size_;
};

// ═════════════════════════════════════════════════════════════════════════════
//  Line — visual separator (horizontal or vertical, adapts to parent layout)
// ═════════════════════════════════════════════════════════════════════════════

class Line : public Widget
{
public:
    IG_WIDGET_CLASS(Line, Widget);

    explicit Line(float thickness = 1.0f);

    /// @brief Set the line thickness in pixels.
    void setThickness(float t)
    {
        if (thickness_ == t) return;
        thickness_ = t;
        markDirty();
        invalidateLayout();
    }
    /// @brief Get the line thickness.
    float thickness() const
    {
        return thickness_;
    }

    /// @brief Set the line color.
    void setColor(const Color& c)
    {
        color_ = c;
        markDirty();
    }
    /// @brief Get the line color.
    Color color() const
    {
        return color_.a > 0 ? color_ : Theme::instance().borderColor;
    }

    Vec2f sizeHint() const override;
    void paint(PaintContext& ctx) override;

private:
    float thickness_;
    Color color_ = Color(0, 0, 0, 0); // alpha 0: follow the theme's border colour
};

// ═════════════════════════════════════════════════════════════════════════════
//  Button
// ═════════════════════════════════════════════════════════════════════════════

class Button : public Widget
{
public:
    IG_WIDGET_CLASS(Button, Widget);

    explicit Button(const String& text = "");
    ~Button() override;
    void setAction(Action* action);
    Action* action() const { return action_; }
    /// @brief Whether it is drawn held down: its action is checked, or setChecked without one.
    bool isChecked() const;
    /// @brief A button that stays down: each click turns it over and emits toggled, before clicked. With an action, the
    ///        action says it.
    void setCheckable(bool checkable);
    bool isCheckable() const;
    /// @brief Turn a checkable button on or off; no signal. With an action nothing is done.
    void setChecked(bool checked);
    /// @brief The person turned it over.
    Signal<bool> toggled;
    void onMouseRelease(MouseEvent& e) override;
    void onKeyPress(KeyEvent& e) override;

    /// @brief Set the button label text.
    void setText(const String& t);
    /// @brief Get the button label text.
    const String& text() const
    {
        return text_;
    }

    /// @brief Set the text alignment within the button.
    void setAlign(TextAlign a);
    /// @brief Get the text alignment.
    TextAlign align() const
    {
        return align_;
    }

    /// @brief Atlas icon drawn before the label (IconId::None = no icon).
    void setIconId(IconId id)
    {
        iconId_ = id;
        markDirty();
        invalidateLayoutIfHintChanged(hint_);
    }
    /// @brief Get the icon identifier.
    IconId iconId() const
    {
        return iconId_;
    }

    /// @brief Normal: a raised face. Primary: the one main action of a page or dialog, in the
    ///        theme's dialogBtnPrimary. Flat: no face until the pointer is over it (the tools of a
    ///        header, the entries of a side bar); one that is checked has the face of a checked
    ///        tool (toolbarChecked).
    enum class Look
    {
        Normal,
        Primary,
        Flat
    };
    void setLook(Look look)
    {
        look_ = look;
        markDirty();
    }
    Look look() const
    {
        return look_;
    }

    /// @brief Draw the icon and the text faint, as of something that has nothing to say now: it still works.
    void setQuiet(bool quiet)
    {
        if (quiet_ == quiet) return;
        quiet_ = quiet;
        markDirty();
    }
    bool isQuiet() const
    {
        return quiet_;
    }

    /// @brief The size of the icon (0, the default: the text's height beside a label, the height of
    ///        the button without one).
    void setIconSize(float size);
    float iconSize() const
    {
        return iconSize_;
    }

    /// @brief Set a custom background color (alpha=0 uses theme).
    void setBgColor(const Color& c)
    {
        bgColor_ = c;
    }
    /// @brief Get the custom background color.
    const Color& bgColor() const
    {
        return bgColor_;
    }

    Vec2f sizeHint() const override;
    void paint(PaintContext& ctx) override;

private:
    void syncAction();
    bool checkable_ = false;
    bool checked_ = false;
    bool turnOver(); // (emits; false when the button is gone)
    Action* action_ = nullptr;
    Signal<>::SlotId actionChanged_ = 0;
    Signal<>::SlotId actionDestroyed_ = 0;
    Signal<>::SlotId actionClicked_ = 0;
    mutable HintMemo hint_; // what sizeHint() was last time (see Label)
    String text_;
    TextAlign align_ = TextAlign::CENTER;
    Color bgColor_ = Color(0, 0, 0, 0);
    IconId iconId_ = IconId::None;
    Look look_ = Look::Normal;
    bool quiet_ = false;
    float iconSize_ = 0.0f;
    float iconGap() const
    {
        return iconSize_ > 0.0f ? 8.0f : 2.0f;
    }
};

// ═════════════════════════════════════════════════════════════════════════════
//  ImageButton — button that draws a textured region from any atlas/texture
//    auto* btn = parent->createChild<ImageButton>();
//    btn->setTexture(atlas->texture(), atlas->textureWidth(), atlas->textureHeight());
//    btn->setSrcRect(atlas->srcRect(IconId::MyIcon));
//    btn->setTint(Color(255,255,255,255)); // optional tint
// ═════════════════════════════════════════════════════════════════════════════

class ImageButton : public Widget
{
public:
    IG_WIDGET_CLASS(ImageButton, Widget);

    ImageButton() = default;

    /// @brief Set the texture, dimensions for UV calculation.
    void setTexture(ig::retained::TextureHandle tex, int texW, int texH)
    {
        tex_ = tex;
        texW_ = texW;
        texH_ = texH;
        markDirty();
    }
    /// @brief Get the texture handle.
    ig::retained::TextureHandle texture() const
    {
        return tex_;
    }

    /// @brief Source pixel rect within the texture.
    void setSrcRect(const FloatRect& r)
    {
        srcRect_ = r;
        markDirty();
        invalidateLayoutIfHintChanged(hint_);
    }
    /// @brief Get the source rect.
    const FloatRect& srcRect() const
    {
        return srcRect_;
    }

    /// @brief Icon padding inside the button (px from each edge).
    void setIconPadding(float p)
    {
        if (iconPad_ == p) return;
        iconPad_ = p;
        markDirty();
        invalidateLayout();
    }
    /// @brief Get the icon padding.
    float iconPadding() const
    {
        return iconPad_;
    }

    /// @brief Tint color multiplied with texture (white = no tint).
    void setTint(const Color& c)
    {
        tint_ = c;
        markDirty();
    }
    /// @brief Get the tint color.
    const Color& tint() const
    {
        return tint_;
    }

    /// @brief Custom background color (alpha=0 uses theme).
    void setBgColor(const Color& c)
    {
        bgColor_ = c;
    }
    /// @brief Get the background color.
    const Color& bgColor() const
    {
        return bgColor_;
    }

    Vec2f sizeHint() const override;
    void paint(PaintContext& ctx) override;

private:
    ig::retained::TextureHandle tex_;
    int texW_ = 0;
    int texH_ = 0;
    FloatRect srcRect_ = { 0, 0, 0, 0 };
    float iconPad_ = 3.0f;
    Color tint_ = Color(255, 255, 255, 255);
    Color bgColor_ = Color(0, 0, 0, 0);
    mutable HintMemo hint_;
};

// ═════════════════════════════════════════════════════════════════════════════
//  IconButton — button that draws a built-in icon using lines/shapes
//    Supports animated transitions (e.g. hamburger ↔ X)
// ═════════════════════════════════════════════════════════════════════════════

class IconButton : public Widget
{
public:
    IG_WIDGET_CLASS(IconButton, Widget);

    enum Icon
    {
        Hamburger,  // ≡  three horizontal lines
        Close,      // ×  X mark
        ArrowLeft,  // ←
        ArrowRight, // →
        ArrowUp,    // ↑
        ArrowDown,  // ↓
        Plus,       // +
        Minus,      // −
        Check,      // ✓
        Chevron,    // >  (rotates with direction)
    };

    explicit IconButton(Icon icon = Hamburger);

    /// @brief Set the displayed icon.
    void setIcon(Icon icon);
    /// @brief Get the current icon.
    Icon icon() const
    {
        return icon_;
    }

    /// @brief Enable animated transitions between icons.
    void setAnimated(bool a)
    {
        animated_ = a;
    }
    /// @brief Check if icon transitions are animated.
    bool isAnimated() const
    {
        return animated_;
    }

    /// @brief Set the icon drawing color.
    void setIconColor(const Color& c)
    {
        iconColor_ = c;
        markDirty();
    }
    /// @brief Get the icon color.
    const Color& iconColor() const
    {
        return iconColor_.a > 0 ? iconColor_ : Theme::instance().textColor;
    }

    /// @brief Set the icon stroke width.
    void setLineWidth(float w)
    {
        lineWidth_ = w;
        markDirty();
    }
    /// @brief Get the icon stroke width.
    float lineWidth() const
    {
        return lineWidth_;
    }

    Vec2f sizeHint() const override;
    void paint(PaintContext& ctx) override;

private:
    Icon icon_ = Hamburger;
    Icon targetIcon_ = Hamburger;
    bool animated_ = false;
    float animProgress_ = 1.0f;
    Color iconColor_ = Color(0, 0, 0, 0); // alpha 0: the theme's text colour, whichever the theme is
    float lineWidth_ = 2.0f;

    void drawIcon(PaintContext& ctx, const Rect& abs, Icon icon, float t);
};

// ═════════════════════════════════════════════════════════════════════════════
//  Panel — container with background
// ═════════════════════════════════════════════════════════════════════════════

class Panel : public Widget
{
public:
    IG_WIDGET_CLASS(Panel, Widget);

    Panel() = default;

    /// @brief Set the panel background color.
    void setBgColor(const Color& c);
    /// @brief Get the panel background color.
    Color bgColor() const
    {
        return bgColor_.a > 0 ? bgColor_ : Theme::instance().panelColor;
    }

    /// @brief Set the colour of the border (alpha 0: the theme's border colour). A card that has to stand out (an error, a question) has its own.
    void setBorderColor(const Color& c);
    /// @brief Get the border colour.
    Color borderColor() const
    {
        return borderColor_.a > 0 ? borderColor_ : Theme::instance().borderColor;
    }

    void layout() override;
    void paint(PaintContext& ctx) override;

private:
    Color bgColor_ = Color(0, 0, 0, 0); // alpha 0: follow the theme's panel colour
    Color borderColor_ = Color(0, 0, 0, 0); // alpha 0: follow the theme's border colour
};

// ═════════════════════════════════════════════════════════════════════════════
//  CheckBox
// ═════════════════════════════════════════════════════════════════════════════

class CheckBox : public Widget
{
public:
    IG_WIDGET_CLASS(CheckBox, Widget);

    explicit CheckBox(const String& text = "");

    /// @brief Set the checkbox label text.
    void setText(const String& t);
    /// @brief Get the checkbox label text.
    const String& text() const
    {
        return text_;
    }
    /// @brief Check if the checkbox is checked.
    bool isChecked() const
    {
        return checked_;
    }
    /// @brief Set the checked state programmatically.
    void setChecked(bool c);

    /// @brief Emitted when the checked state changes.
    Signal<bool> toggled;

    Vec2f sizeHint() const override;
    void paint(PaintContext& ctx) override;

private:
    mutable HintMemo hint_; // what sizeHint() was last time (see Label)
    String text_;
    bool checked_ = false;
};

// ═════════════════════════════════════════════════════════════════════════════
//  RadioGroup — manages mutual exclusion for a set of RadioButtons
// ═════════════════════════════════════════════════════════════════════════════

class RadioGroup
{
public:
    RadioGroup() = default;
    ~RadioGroup();

    /// @brief Add a radio button to this group.
    void add(RadioButton* rb);
    /// @brief Remove a radio button from this group.
    void remove(RadioButton* rb);

    /// @brief Get the currently selected radio button.
    RadioButton* selected() const
    {
        return selected_;
    }
    /// @brief Get the index of the selected button (-1 if none).
    int selectedIndex() const;

    /// @brief Emitted when the selected button changes.
    Signal<int> selectionChanged;

private:
    friend class RadioButton;
    ct::Vector<RadioButton*> buttons_;
    RadioButton* selected_ = nullptr;
    void select(RadioButton* rb);
};

// ═════════════════════════════════════════════════════════════════════════════
//  RadioButton
// ═════════════════════════════════════════════════════════════════════════════

class RadioButton : public Widget
{
public:
    IG_WIDGET_CLASS(RadioButton, Widget);

    explicit RadioButton(const String& text = "", RadioGroup* group = nullptr);
    ~RadioButton() override;

    /// @brief Set the radio button label text.
    void setText(const String& t)
    {
        if (text_ == t) return;
        text_ = t;
        markDirty();
        invalidateLayoutIfHintChanged(hint_);
    }
    /// @brief Get the radio button label text.
    const String& text() const
    {
        return text_;
    }

    /// @brief Check if this radio button is selected.
    bool isSelected() const
    {
        return selected_;
    }
    /// @brief Set the selected state. Without a group it takes the selection from the others without one in the same parent.
    void setSelected(bool s);

    /// @brief Assign this button to a RadioGroup.
    void setGroup(RadioGroup* g);
    /// @brief Get the owning RadioGroup.
    RadioGroup* group() const
    {
        return group_;
    }

    /// @brief Emitted when selection state changes.
    Signal<bool> toggled;

    Vec2f sizeHint() const override;
    void paint(PaintContext& ctx) override;

private:
    friend class RadioGroup;
    String text_;
    bool selected_ = false;
    RadioGroup* group_ = nullptr;
    mutable HintMemo hint_;
};

// ═════════════════════════════════════════════════════════════════════════════
//  Switch — on/off toggle
// ═════════════════════════════════════════════════════════════════════════════

class Switch : public Widget
{
public:
    IG_WIDGET_CLASS(Switch, Widget);

    explicit Switch(const String& text = "");

    /// @brief Set the switch label text.
    void setText(const String& t)
    {
        if (text_ == t) return;
        text_ = t;
        markDirty();
        invalidateLayoutIfHintChanged(hint_);
    }
    /// @brief Get the switch label text.
    const String& text() const
    {
        return text_;
    }

    /// @brief Check if the switch is on.
    bool isOn() const
    {
        return on_;
    }
    /// @brief Set the switch on/off state.
    void setOn(bool v);

    /// @brief Set the color when switch is on (without one, the theme's switchOn).
    void setOnColor(const Color& c)
    {
        onColor_ = c;
        markDirty();
    }
    /// @brief Set the color when switch is off.
    void setOffColor(const Color& c)
    {
        offColor_ = c;
        markDirty();
    }

    /// @brief Emitted when the switch state changes.
    Signal<bool> toggled;

    Vec2f sizeHint() const override;
    void paint(PaintContext& ctx) override;

private:
    String text_;
    bool on_ = false;
    Color onColor_ = Color(0, 0, 0, 0);  // alpha 0: the theme's switchOn
    Color offColor_ = Color(0, 0, 0, 0); // alpha 0: the theme's switchOff
    mutable HintMemo hint_;
};

// ═════════════════════════════════════════════════════════════════════════════
//  Toolbar — horizontal bar of buttons/widgets with optional separators
//    auto* tb = parent->createChild<Toolbar>();
//    tb->addButton("Save", IconButton::Check, [](){ ... });
//    tb->addSeparator();
//    tb->addButton("Undo", IconButton::ArrowLeft, [](){ ... });
//    tb->addWidget(myComboBox);  // arbitrary widget
// ═════════════════════════════════════════════════════════════════════════════

class Toolbar : public Widget
{
public:
    IG_WIDGET_CLASS(Toolbar, Widget);

    explicit Toolbar(float height = 32.0f);

    /// @brief Add an icon button with callback.
    IconButton* addButton(const String& tooltip, IconButton::Icon icon,
            ct::Function<void()> onClick = {});

    /// @brief Add an arbitrary widget to the toolbar.
    Widget* addWidget(Widget* w);

    /// @brief Add a vertical separator line.
    void addSeparator();

    /// @brief Set the toolbar height in pixels.
    void setHeight(float h)
    {
        if (height_ == h) return;
        height_ = h;
        markDirty();
        invalidateLayout();
    }
    /// @brief Get the toolbar height.
    float height() const
    {
        return height_;
    }

    /// @brief Set spacing between toolbar items.
    void setSpacing(float s)
    {
        if (spacing_ == s) return;
        spacing_ = s;
        markDirty();
        invalidateLayout();
    }
    /// @brief Get the spacing.
    float spacing() const
    {
        return spacing_;
    }

    /// @brief Set the toolbar background color.
    void setBgColor(const Color& c)
    {
        bgColor_ = c;
        markDirty();
    }

    void layout() override;
    Vec2f sizeHint() const override;
    void paint(PaintContext& ctx) override;

private:
    float height_ = 32.0f;
    float spacing_ = 2.0f;
    Color bgColor_ = Color(0, 0, 0, 0); // 0 alpha = use theme panelColor
};


} // namespace retained
} // namespace ig
