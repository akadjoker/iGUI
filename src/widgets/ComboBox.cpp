#include "ComboBox.hpp"
#include "TextInputWidgets.hpp"
#include "WidgetApp.hpp"
#include "pch.hpp"
#include <algorithm>

// ─────────────────────────────────────────────────────────────────────────────
//  ComboPopup_ — internal popup widget
// ─────────────────────────────────────────────────────────────────────────────

namespace ig
{
namespace retained
{

namespace
{

// A letter as the search compares it: the capitals of ASCII and of Latin-1 (the second byte of \xC3 ..) made small.
char folded(const String& s, size_t i)
{
    const unsigned char c = static_cast<unsigned char>(s[i]);
    if (c >= 'A' && c <= 'Z') return static_cast<char>(c + 32);
    if (c >= 0x80 && c <= 0x9E && c != 0x97 && i > 0 && static_cast<unsigned char>(s[i - 1]) == 0xC3) return static_cast<char>(c + 32);
    return static_cast<char>(c);
}

bool contains(const String& text, const String& word)
{
    for (size_t at = 0; at + word.size() <= text.size(); ++at)
    {
        size_t k = 0;
        while (k < word.size() && folded(text, at + k) == word[k]) ++k;
        if (k == word.size()) return true;
    }
    return false;
}

} // namespace

class ComboPopup_ : public Widget
{
public:
    ComboPopup_(ComboBox* owner, const ct::Vector<String>& items, int selected, float rowH, const ig::retained::Font* font)
            : owner_(owner),
              items_(items),
              selected_(selected),
              font_(font),
              rowHeight_(rowH)
    {
        scrollable_ = true;
    }

    // The field over the list; the keys it has no use for come up to the popup.
    TextInput* addSearch(const String& placeholder)
    {
        search_ = createChild<TextInput>();
        search_->setPlaceholder(placeholder);
        search_->setPlaceholderStays(true);
        search_->setIcon(IconId::Search);
        search_->textChanged.connect([this](const String& text) { filter(text); });
        search_->submitted.connect([this](const String&) { choose(hovered_); });
        return search_;
    }

    static float searchHeight()
    {
        return Theme::instance().inputHeight + 8.0f;
    }

    void place(const Rect& r)
    {
        setRect(r);
        width_ = r.w;
        if (search_) search_->setRect({ 4.0f, 4.0f, r.w - 8.0f, Theme::instance().inputHeight });
        hovered_ = selected_;
        scrollOff_ = static_cast<float>(selected_ - static_cast<int>(listHeight() / rowHeight_) / 2) * rowHeight_;
        clampScroll();
    }

    bool popupHoldsWidgets() const override
    {
        return search_ != nullptr;
    }

    void paint(PaintContext& ctx) override
    {
        Rect abs = absoluteRect();
        const auto& t = Theme::instance();

        // Background + border — draw over the full popup rect, ignoring the
        // inherited clip so the solid background covers whatever is underneath
        // (important when the popup opens upward over other widgets).
        ctx.fill.SetColor(t.panelColor.r, t.panelColor.g, t.panelColor.b, 255);
        ctx.fill.RoundedRectangle(static_cast<int>(abs.x), static_cast<int>(abs.y),
                static_cast<int>(abs.w), static_cast<int>(abs.h), t.borderRadius, 6, true);
        ctx.line.SetColor(t.inputBorderHover.r, t.inputBorderHover.g, t.inputBorderHover.b, 255);
        ctx.line.Rectangle(static_cast<int>(abs.x), static_cast<int>(abs.y),
                static_cast<int>(abs.w), static_cast<int>(abs.h), false);

        const Rect list = { abs.x, abs.y + top(), abs.w, abs.h - top() };
        ctx.pushClip(list);
        const int n = count();
        const int first = Math::max2(0, static_cast<int>(scrollOff_ / rowHeight_));
        const int last = Math::min2(n, static_cast<int>((scrollOff_ + list.h) / rowHeight_) + 1);

        if (font_) ctx.pushFont(font_);
        ctx.font.SetFontSize(t.fontSize);
        ctx.font.SetBatch(&ctx.text);
        float asc = ctx.font.GetAscender();
        const float room = abs.w - t.padding * 2 - (overflows() ? t.scrollbarWidth : 0.0f);
        cut_.resize(items_.size());

        for (int i = first; i < last; ++i)
        {
            const int item = itemOf(i);
            float ry = list.y + i * rowHeight_ - scrollOff_;
            Rect rowR = { abs.x, ry, abs.w, rowHeight_ };

            bool isHov = (i == hovered_);
            bool isSel = (item == selected_);
            if (isHov || isSel)
            {
                Rect rc;
                if (ctx.clipRectIntersect(rowR, rc))
                {
                    Color c = isSel ? t.selectionColor
                                    : Color(t.buttonHover.r, t.buttonHover.g, t.buttonHover.b, 120);
                    ctx.fill.SetColor(c.r, c.g, c.b, c.a);
                    ctx.fill.Rectangle(static_cast<int>(rc.x), static_cast<int>(rc.y),
                            static_cast<int>(rc.w), static_cast<int>(rc.h), true);
                }
            }

            ctx.font.SetColor(isSel ? t.selectionText : t.textColor);
            float ty = ry + (rowHeight_ + asc) * 0.5f;
            Rect textClipR{ abs.x + t.padding, list.y, room, list.h };
            ctx.pushClip(textClipR);
            String& cut = cut_[static_cast<size_t>(item)];
            if (cut.empty()) cut = ctx.fitTextMiddle(items_[static_cast<size_t>(item)], width_ - t.padding * 2 - (overflows() ? t.scrollbarWidth : 0.0f));
            ctx.font.Print(cut.c_str(), abs.x + t.padding, ty);
            ctx.popClip();
        }
        if (n == 0)
        {
            ctx.font.SetColor(t.textDisabled);
            ctx.font.Print("No matches", abs.x + t.padding, list.y + (rowHeight_ + asc) * 0.5f);
        }
        if (font_) ctx.popFont();
        if (overflows())
        {
            const Rect bar = thumb();
            ctx.fill.SetColor(t.scrollbarThumb.r, t.scrollbarThumb.g, t.scrollbarThumb.b, t.scrollbarThumb.a);
            ctx.fillRect(bar.x, bar.y, bar.w, bar.h);
        }
        ctx.popClip();
        Widget::paint(ctx);
    }

    void onMousePress(MouseEvent& e) override
    {
        e.consumed = true;
        if (e.button != 0) return;
        const Rect abs = absoluteRect();
        if (overflows() && e.x >= abs.x + abs.w - Theme::instance().scrollbarWidth && e.y >= abs.y + top())
        {
            const Rect bar = thumb();
            grab_ = e.y >= bar.y && e.y <= bar.y + bar.h ? e.y - bar.y : bar.h * 0.5f;
            dragging_ = true;
            dragTo(e.y);
            return;
        }
        const int row = rowAt(e.y);
        if (row >= 0) choose(row);
    }

    void onMouseMove(MouseEvent& e) override
    {
        if (dragging_)
        {
            dragTo(e.y);
            return;
        }
        const int row = rowAt(e.y);
        if (row != hovered_ && !(row < 0 && search_)) // (the row the keys are at stays while the pointer is on the field)
        {
            hovered_ = row;
            markDirty();
        }
    }

    void onMouseRelease(MouseEvent& e) override
    {
        dragging_ = false;
        Widget::onMouseRelease(e);
    }

    void onMouseScroll(MouseEvent& e) override
    {
        if (!overflows()) return;
        scrollOff_ -= e.scrollY * rowHeight_ * 0.5f;
        clampScroll();
        e.consumed = true;
        markDirty();
    }

    void onMouseLeave() override
    {
        if (!search_) hovered_ = -1;
        markDirty();
    }

    bool rowRect(int index, Rect& out) const
    {
        const int n = count();
        int row = 0;
        while (row < n && itemOf(row) != index) ++row;
        if (row >= n) return false;
        const Rect abs = absoluteRect();
        const float listY = abs.y + top();
        const float y = listY + static_cast<float>(row) * rowHeight_ - scrollOff_;
        const float from = Math::max2(y, listY);
        const float to = Math::min2(y + rowHeight_, abs.y + abs.h);
        if (!(to > from)) return false;
        out = { abs.x, from, abs.w, to - from };
        return true;
    }

    void onKeyPress(KeyEvent& e) override
    {
        if (e.ctrl || e.alt || e.super) return;
        if (e.key == Key::Return || e.key == Key::KPEnter || (e.key == Key::Space && !search_))
        {
            e.consumed = true;
            choose(hovered_);
            return;
        }
        const int page = Math::max2(1, static_cast<int>(listHeight() / rowHeight_));
        const int row = listKeyTarget(e.key, hovered_, count(), page);
        if (row == hovered_) return;
        e.consumed = true;
        goTo(row);
    }

    // The next item that starts with the letter
    void onTextInput(KeyEvent& e) override
    {
        if (search_ || e.text[0] == 0 || e.text[0] == ' ') return;
        e.consumed = true;
        const String typed(e.text);
        const int n = count();
        for (int step = 1; step <= n; ++step)
        {
            const int row = (Math::max2(hovered_, -1) + step) % n;
            const String& item = items_[static_cast<size_t>(row)];
            size_t k = 0;
            while (k < typed.size() && k < item.size() && folded(item, k) == folded(typed, k)) ++k;
            if (k == typed.size())
            {
                goTo(row);
                return;
            }
        }
    }

    bool popupContains(float x, float y) const override
    {
        Rect abs = absoluteRect();
        return abs.contains(x, y);
    }

private:
    ComboBox* owner_;
    ct::Vector<String> items_;
    ct::Vector<String> cut_; // the items as drawn: cut in the middle when they do not fit (empty: not drawn yet)
    ct::Vector<int> found_;  // the items shown while something is searched for
    TextInput* search_ = nullptr;
    int selected_ = -1;
    int hovered_ = -1; // the row under the pointer, or where the keys went
    const ig::retained::Font* font_ = nullptr;
    float rowHeight_ = 24.0f;
    float width_ = 0.0f; // (rect_ is smaller while the popup opens)
    float scrollOff_ = 0.0f;
    float grab_ = 0.0f;
    bool dragging_ = false;
    bool filtered_ = false;

    float top() const { return search_ ? searchHeight() : 0.0f; }
    float listHeight() const { return rect_.h - top(); }
    int count() const { return static_cast<int>(filtered_ ? found_.size() : items_.size()); }
    int itemOf(int row) const { return filtered_ ? found_[static_cast<size_t>(row)] : row; }
    float contentHeight() const { return static_cast<float>(count()) * rowHeight_; }
    bool overflows() const { return contentHeight() > rect_.h - top() + 0.5f; }
    void clampScroll() { scrollOff_ = Math::max2(0.0f, Math::min2(scrollOff_, contentHeight() - listHeight())); }

    int rowAt(float y) const
    {
        const float local = y - absoluteRect().y - top();
        if (!(local >= 0.0f && local <= listHeight())) return -1;
        const int row = static_cast<int>((local + scrollOff_) / rowHeight_);
        return row < count() ? row : -1;
    }

    Rect thumb() const
    {
        const auto& t = Theme::instance();
        const Rect abs = absoluteRect();
        const float room = listHeight() - 2.0f;
        const float h = Math::min2(room, Math::max2(t.scrollbarMinThumb, room * listHeight() / contentHeight()));
        const float at = scrollOff_ / (contentHeight() - listHeight());
        return { abs.x + abs.w - t.scrollbarWidth, abs.y + top() + 1.0f + (room - h) * at, t.scrollbarWidth - 1.0f, h };
    }

    void dragTo(float y)
    {
        const Rect bar = thumb();
        const float room = listHeight() - 2.0f - bar.h;
        if (room > 0.0f) scrollOff_ = (y - grab_ - absoluteRect().y - top() - 1.0f) / room * (contentHeight() - listHeight());
        clampScroll();
        markDirty();
    }

    void goTo(int row)
    {
        hovered_ = row;
        const float y = static_cast<float>(row) * rowHeight_;
        if (y < scrollOff_) scrollOff_ = y;
        if (y + rowHeight_ > scrollOff_ + listHeight()) scrollOff_ = y + rowHeight_ - listHeight();
        clampScroll();
        markDirty();
    }

    void filter(const String& text)
    {
        ct::Vector<String> words;
        for (size_t i = 0; i < text.size();)
        {
            while (i < text.size() && text[i] == ' ') ++i;
            String word;
            for (; i < text.size() && text[i] != ' '; ++i) word += folded(text, i);
            if (!word.empty()) words.push_back(word);
        }
        found_.clear();
        filtered_ = !words.empty();
        int row = 0;
        for (int i = 0; filtered_ && i < static_cast<int>(items_.size()); ++i)
        {
            bool all = true;
            for (size_t w = 0; all && w < words.size(); ++w) all = contains(items_[static_cast<size_t>(i)], words[w]);
            if (all) found_.push_back(i);
        }
        if (!filtered_) row = selected_;
        scrollOff_ = 0.0f;
        if (row >= 0 && row < count()) goTo(row);
        else
            hovered_ = -1;
        markDirty();
    }

    // The handler of the selection may take the box out of the tree, which closes this popup and, outside a frame, deletes
    // it: nothing of the popup is read after the call (WidgetApp::hasGone).
    void choose(int row)
    {
        ComboBox* owner = owner_;
        WidgetApp& app = WidgetApp::instance();
        const uint32_t seen = app.deletions();
        if (row >= 0 && row < count())
        {
            int item = itemOf(row);
            // The items of the box may have changed since it opened: the one with this text, or none
            const String& text = items_[static_cast<size_t>(item)];
            if (owner->itemText(item) != text || item >= owner->itemCount())
            {
                item = owner->itemCount() - 1;
                while (item >= 0 && owner->itemText(item) != text) --item;
            }
            if (item >= 0) owner->setSelectedIndex(item);
        }
        else if (search_)
            return; // (nothing found: the field stays)
        if (app.hasGone(owner, seen)) return;
        owner->closeDropdown();
    }
};

} // namespace retained
} // namespace ig

// ─────────────────────────────────────────────────────────────────────────────
//  ComboBox
// ─────────────────────────────────────────────────────────────────────────────

static const String kEmptyCombo;

ComboBox::ComboBox()
{
    acceptsFocus_ = true;
    setCursor(CursorType::Hand);
}

// The width sizeHint counts for an item: as the font measures it (the estimate of 0.6 em a letter where there is no font).
float ComboBox::itemWidth(const String& item) const
{
    float tw = item.empty() ? 0.0f : WidgetApp::instance().textWidth(item.c_str(), overrideFont_);
    if (!(tw > 0.0f)) tw = item.size() * Theme::instance().fontSize * 0.6f;
    return tw;
}

// The width sizeHint asks for when the widest item is `widest` wide.
float ComboBox::hintWidth(float widest) const
{
    const float w = widest + Theme::instance().padding * 3 + 16;
    return w < 100.0f ? 100.0f : w;
}

// Whether the widest item is remembered for this font and text height (sizeHint() has worked it out and nothing since
// has made it unknown). While it is not, the layout has not asked for the hint yet, or the items have changed too much to
// follow: a change asks for a layout pass, and sizeHint() measures when the layout does.
bool ComboBox::widestKnown() const
{
    const ig::retained::Font* font = overrideFont_ ? overrideFont_ : WidgetApp::instance().font();
    return widestItem_ >= 0.0f && widestFont_ == font && widestHeight_ == Theme::instance().fontSize;
}

// An item left (width `leaving`) and one arrived (`arriving`), a negative width for none, both measured only when `known`
// (widestKnown() before the change): asks for a layout pass only when the width of the hint changes, which it does not
// when the widest item stays the same (the common case of a list that is filled or renamed). When the widest item may
// have left it asks, and sizeHint() measures again. A list that nothing has laid out yet is not measured here: it is the
// layout that measures, in the order of the tree.
void ComboBox::itemsChanged(bool known, float leaving, float arriving)
{
    if (!known || leaving >= widestItem_)
    {
        widestItem_ = -1.0f;
        invalidateLayout();
        return;
    }
    const float before = hintWidth(widestItem_);
    if (arriving > widestItem_) widestItem_ = arriving;
    if (hintWidth(widestItem_) != before) invalidateLayout();
}

void ComboBox::addItem(const String& text)
{
    const bool known = widestKnown();
    items_.push_back(text);
    markDirty();
    itemsChanged(known, -1.0f, known ? itemWidth(text) : -1.0f);
}

void ComboBox::insertItem(int index, const String& text)
{
    if (index < 0) index = 0;
    if (index > static_cast<int>(items_.size())) index = static_cast<int>(items_.size());
    const bool known = widestKnown();
    items_.insert(items_.begin() + index, text);
    if (selectedIndex_ >= index) ++selectedIndex_;
    markDirty();
    itemsChanged(known, -1.0f, known ? itemWidth(text) : -1.0f);
}

void ComboBox::removeItem(int index)
{
    if (index < 0 || index >= static_cast<int>(items_.size())) return;
    const bool known = widestKnown();
    const float leaving = known ? itemWidth(items_[index]) : -1.0f;
    items_.erase(items_.begin() + index);
    const bool lostSelection = selectedIndex_ == index;
    if (lostSelection) selectedIndex_ = -1;
    else if (selectedIndex_ > index)
        --selectedIndex_;
    markDirty();
    itemsChanged(known, leaving, -1.0f);
    if (lostSelection) selectionChanged.emit(-1); // (last: a handler may take the box out of the tree, see WidgetApp::hasGone)
}

void ComboBox::clear()
{
    const bool had = !items_.empty();
    items_.clear();
    selectedIndex_ = -1;
    widestItem_ = -1.0f;
    markDirty();
    if (had) invalidateLayout();
}

const String& ComboBox::itemText(int index) const
{
    if (index >= 0 && index < static_cast<int>(items_.size())) return items_[index];
    return kEmptyCombo;
}

void ComboBox::setItemText(int index, const String& text)
{
    if (index >= 0 && index < static_cast<int>(items_.size()))
    {
        if (items_[index] == text) return;
        const bool known = widestKnown();
        const float leaving = known ? itemWidth(items_[index]) : -1.0f;
        items_[index] = text;
        markDirty();
        itemsChanged(known, leaving, known ? itemWidth(text) : -1.0f);
    }
}

const String& ComboBox::currentText() const
{
    return itemText(selectedIndex_);
}

void ComboBox::setSelectedIndex(int idx)
{
    if (idx < -1) idx = -1;
    if (idx >= static_cast<int>(items_.size())) idx = static_cast<int>(items_.size()) - 1;
    if (selectedIndex_ != idx)
    {
        selectedIndex_ = idx;
        markDirty();
        selectionChanged.emit(idx); // (last: a handler may take the box out of the tree, see WidgetApp::hasGone)
    }
}

Widget::Vec2f ComboBox::sizeHint() const
{
    const auto& t = Theme::instance();
    // the widest item as the font measures it (the estimate of 0.6 em a letter where there is no font), remembered
    const ig::retained::Font* font = overrideFont_ ? overrideFont_ : WidgetApp::instance().font();
    if (widestItem_ < 0.0f || widestFont_ != font || widestHeight_ != t.fontSize)
    {
        float widest = 0.0f;
        for (auto& it: items_)
        {
            const float tw = itemWidth(it);
            if (tw > widest) widest = tw;
        }
        widestItem_ = widest;
        widestFont_ = font;
        widestHeight_ = t.fontSize;
    }
    return { hintWidth(widestItem_), t.inputHeight };
}

void ComboBox::paint(PaintContext& ctx)
{
    if (!visible_) return;
    Rect abs = absoluteRect();
    if (ctx.isClipped(abs)) return;

    const auto& t = Theme::instance();
    Rect clipped;

    // Background
    if (ctx.clipRectIntersect(abs, clipped))
    {
        Color bg = pressed_ ? t.buttonPressed : (hovered_ ? t.buttonHover : t.buttonNormal);
        ctx.fill.SetColor(bg.r, bg.g, bg.b, bg.a);
        ctx.fill.RoundedRectangle(static_cast<int>(clipped.x), static_cast<int>(clipped.y),
                static_cast<int>(clipped.w), static_cast<int>(clipped.h), t.borderRadius, 6, true);

        Color brd = focused_ ? t.focusColor : (hovered_ ? t.inputBorderHover : t.buttonBorder);
        ctx.line.SetColor(brd.r, brd.g, brd.b, brd.a);
        ctx.line.Rectangle(static_cast<int>(clipped.x), static_cast<int>(clipped.y),
                static_cast<int>(clipped.w), static_cast<int>(clipped.h), false);
    }

    // Selected text
    if (overrideFont_) ctx.pushFont(overrideFont_);
    ctx.font.SetFontSize(t.fontSize);
    ctx.font.SetBatch(&ctx.text);
    float asc = ctx.font.GetAscender();
    float ty = abs.y + (abs.h + asc) * 0.5f;

    const Rect textClipR{ abs.x + t.padding, abs.y, abs.w - t.padding * 2 - 16, abs.h };
    if (selectedIndex_ >= 0 && selectedIndex_ < static_cast<int>(items_.size()))
    {
        const String& text = items_[selectedIndex_];
        const uint32_t font = ctx.fontStamp().id;
        if (cutFont_ != font || cutRoom_ != textClipR.w || cutFrom_ != text)
        {
            cut_ = ctx.fitTextMiddle(text, textClipR.w);
            cutFrom_ = text;
            cutRoom_ = textClipR.w;
            cutFont_ = font;
        }
        ctx.font.SetColor(t.textColor);
        ctx.pushClip(textClipR);
        ctx.font.Print(cut_.c_str(), abs.x + t.padding, ty);
        ctx.popClip();
    }
    else if (!items_.empty() || !placeholder_.empty())
    {
        ctx.font.SetColor(t.textDisabled);
        ctx.pushClip(textClipR);
        ctx.font.Print(placeholder_.empty() ? "Select..." : placeholder_.c_str(), abs.x + t.padding, ty);
        ctx.popClip();
    }

    // Chevron ▼
    float arrowSz = 5.0f;
    float ax = abs.x + abs.w - t.padding - arrowSz * 2 - 2;
    float ay = abs.y + abs.h * 0.5f - arrowSz * 0.35f;
    ctx.line.SetColor(t.textColor.r, t.textColor.g, t.textColor.b, t.textColor.a);
    ctx.line.Line2D(static_cast<int>(ax), static_cast<int>(ay), static_cast<int>(ax + arrowSz),
            static_cast<int>(ay + arrowSz));
    ctx.line.Line2D(static_cast<int>(ax + arrowSz), static_cast<int>(ay + arrowSz),
            static_cast<int>(ax + arrowSz * 2), static_cast<int>(ay));
    if (overrideFont_) ctx.popFont();
}

void ComboBox::onMousePress(MouseEvent& e)
{
    if (!isEnabledInTree()) return;
    if (isOpen()) closeDropdown();
    else
        openDropdown();
    e.consumed = true;
}

void ComboBox::onKeyPress(KeyEvent& e)
{
    if (!isEnabledInTree() || e.ctrl || e.super || isOpen()) return;
    if (e.alt ? e.key == Key::Down : e.key == Key::Return || e.key == Key::KPEnter || e.key == Key::Space)
    {
        if (items_.empty()) return;
        e.consumed = true;
        openDropdown();
        return;
    }
    if (e.alt) return;
    const int to = listKeyTarget(e.key, selectedIndex_, itemCount(), Math::max2(1, maxVisible_));
    if (to == selectedIndex_) return;
    e.consumed = true;
    setSelectedIndex(to); // (last: see there)
}

void ComboBox::openDropdown()
{
    if (isOpen() || items_.empty()) return;

    const Rect abs = absoluteRect();
    const auto& io = ig::retained::GetIO();
    const auto& t = Theme::instance();
    const float rowH = t.inputHeight;
    const float extra = (searchable_ ? ComboPopup_::searchHeight() : 0.0f) + 2.0f;
    const int count = static_cast<int>(items_.size());
    int vis = Math::max2(1, Math::min2(count, maxVisible_));
    while (vis > 1 && io.displayHeight > 0.0f && static_cast<float>(vis) * rowH + extra > io.displayHeight) --vis;
    const float popH = static_cast<float>(vis) * rowH + extra;

    // As wide as its widest item asks, when the window has the room
    (void) sizeHint();
    float popW = widestItem_ + t.padding * 2 + (vis < count ? t.scrollbarWidth : 0.0f) + 2.0f;
    if (popW > io.displayWidth) popW = io.displayWidth;
    if (popW < abs.w) popW = abs.w;

    auto* popup = new ComboPopup_(this, items_, selectedIndex_, rowH, overrideFont_);

    // Open upward if there is not enough space below. Clamp horizontally too.
    float popX = abs.x;
    float popY = (abs.y + abs.h + popH > io.displayHeight && abs.y - popH >= 0.0f) ? abs.y - popH
                                                                                   : abs.y + abs.h;
    if (popY + popH > io.displayHeight) popY = io.displayHeight - popH;
    if (popY < 0.f) popY = 0.f;
    if (popX + popW > io.displayWidth) popX = io.displayWidth - popW;
    if (popX < 0.f) popX = 0.f;
    WidgetApp& app = WidgetApp::instance();
    TextInput* search = searchable_ ? popup->addSearch(searchPlaceholder_) : nullptr;
    popup->place({ popX, popY, popW, popH });
    dropdown_ = popup;
    app.showPopup(popup, this);
    if (search) app.lendFocus(popup, search);
    else app.lendFocus(popup, popup);
    markDirty();
}

void ComboBox::closeDropdown()
{
    if (!isOpen()) return;
    WidgetApp::instance().closePopup();
    markDirty();
}

bool ComboBox::dropdownItemRect(int index, Rect& out) const
{
    const Widget* popup = WidgetApp::instance().popup();
    if (!isOpen() || !popup || popup != dropdown_) return false;
    return static_cast<const ComboPopup_*>(popup)->rowRect(index, out);
}

bool ComboBox::isOpen() const
{
    return WidgetApp::instance().popupOwner() == this;
}
