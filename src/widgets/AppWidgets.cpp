#include "AppWidgets.hpp"
#include "TreePropertyColorWidgets.hpp"
#include "TextInputWidgets.hpp"
#include "TextMatch.hpp"
#include "WidgetApp.hpp"
#include "pch.hpp"
#include <algorithm>
#include <cctype>
#include <cmath>

// ═════════════════════════════════════════════════════════════════════════════
//  Breadcrumbs
// ═════════════════════════════════════════════════════════════════════════════

Breadcrumbs::Breadcrumbs()
{
    acceptsFocus_ = false;
}

void Breadcrumbs::setPath(const ct::Vector<String>& segments)
{
    segments_ = segments;
    hoveredIndex_ = -1;
    markDirty();
    invalidateLayoutIfHintChanged(hint_);
}

Widget::Vec2f Breadcrumbs::sizeHint() const
{
    const auto& t = Theme::instance();
    float w = t.padding;
    for (size_t i = 0; i < segments_.size(); ++i)
    {
        w += segments_[i].size() * t.fontSize * 0.6f;
        if (i + 1 < segments_.size()) w += t.fontSize * 1.2f; // separator space
    }
    w += t.padding;
    return hint_.note(Vec2f{ w, t.fontSize + t.padding * 2 });
}

void Breadcrumbs::paint(PaintContext& ctx)
{
    if (!visible_) return;
    Rect abs = absoluteRect();
    if (ctx.isClipped(abs)) return;

    const auto& t = Theme::instance();

    // Background
    ctx.fill.SetColor(t.panelColor);
    ctx.fill.RoundedRectangle(abs.x, abs.y, abs.w, abs.h, t.borderRadius, 6, true);

    float asc = ctx.font.GetAscender();
    float ty = abs.y + (abs.h + asc) * 0.5f;
    float cx = abs.x + t.padding;
    // a path longer than the widget is cut at its right edge (printWithin clips only a text that
    // crosses it), and what starts past the edge is not drawn
    const float right = abs.x + abs.w - t.padding;
    const Rect room = { abs.x, abs.y, abs.w - t.padding, abs.h };

    segRects_.clear();
    segRects_.resize(segments_.size());

    for (size_t i = 0; i < segments_.size(); ++i)
    {
        float tw = ctx.font.GetTextWidth(segments_[i].c_str());
        segRects_[i] = { cx, tw };

        bool isLast = (i + 1 == segments_.size());
        bool isHov = (static_cast<int>(i) == hoveredIndex_);

        // Clickable segments (not last) are styled as links
        if (!isLast && isHov)
        {
            ctx.font.SetColor(t.app.crumbHover);
            // Underline
            ctx.line.SetColor(t.app.crumbHover);
            ctx.line.Line2D(cx, ty + 2, cx + tw < right ? cx + tw : right, ty + 2);
        }
        else if (!isLast)
        {
            ctx.font.SetColor(t.textSecondary);
        }
        else
        {
            ctx.font.SetColor(t.textColor);
        }
        if (cx < right) ctx.printWithin(room, segments_[i], cx, tw, ty, asc);
        cx += tw;

        // Separator
        if (!isLast)
        {
            float sepW = ctx.font.GetTextWidth(separator_.c_str());
            float sepPad = t.fontSize * 0.3f;
            cx += sepPad;
            ctx.font.SetColor(t.app.crumbSeparator);
            if (cx < right) ctx.printWithin(room, separator_, cx, sepW, ty, asc);
            cx += sepW + sepPad;
        }
    }

    Widget::paint(ctx);
}

int Breadcrumbs::hitTestSegment(float localX, float /*localY*/) const
{
    for (size_t i = 0; i + 1 < segRects_.size(); ++i)
    { // not last
        if (localX >= segRects_[i].x - absoluteRect().x &&
                localX < segRects_[i].x - absoluteRect().x + segRects_[i].w)
            return static_cast<int>(i);
    }
    return -1;
}

void Breadcrumbs::onMousePress(MouseEvent& e)
{
    int idx = hitTestSegment(e.localX, e.localY);
    if (idx >= 0)
    {
        itemClicked.emit(idx);
        e.consumed = true;
    }
}

void Breadcrumbs::onMouseMove(MouseEvent& e)
{
    int idx = hitTestSegment(e.localX, e.localY);
    if (idx != hoveredIndex_)
    {
        hoveredIndex_ = idx;
        markDirty();
    }
}

void Breadcrumbs::onMouseLeave()
{
    if (hoveredIndex_ >= 0)
    {
        hoveredIndex_ = -1;
        markDirty();
    }
    Widget::onMouseLeave();
}

// ═════════════════════════════════════════════════════════════════════════════
//  SearchBar
// ═════════════════════════════════════════════════════════════════════════════

SearchBar::SearchBar()
{
    acceptsFocus_ = true;
    cursor_ = CursorType::IBeam;
}

float SearchBar::iconW() const
{
    return 24.0f;
}
float SearchBar::clearBtnW() const
{
    return text_.empty() ? 0.0f : 20.0f;
}
float SearchBar::textAreaX() const
{
    return iconW();
}
float SearchBar::textAreaW() const
{
    return rect_.w - iconW() - clearBtnW() - Theme::instance().padding;
}

void SearchBar::setText(const String& t)
{
    text_ = t;
    cursorPos_ = static_cast<int>(t.size());
    markDirty();
}

void SearchBar::clear()
{
    if (!text_.empty())
    {
        text_.clear();
        cursorPos_ = 0;
        scrollX_ = 0;
        markDirty();
        onTextChanged.emit(text_);
    }
}

Widget::Vec2f SearchBar::sizeHint() const
{
    const auto& t = Theme::instance();
    return { 200, t.inputHeight };
}

void SearchBar::paint(PaintContext& ctx)
{
    if (!visible_) return;
    Rect abs = absoluteRect();
    if (ctx.isClipped(abs)) return;

    const auto& t = Theme::instance();

    // Background
    Color bg = isHovered() ? t.inputBgHover : t.inputBg;
    Color border = isHovered() ? t.inputBorderHover : t.inputBorder;
    if (isFocused()) border = t.focusColor;

    ctx.fill.SetColor(bg);
    ctx.fill.RoundedRectangle(abs.x, abs.y, abs.w, abs.h, t.borderRadius, 6, true);
    ctx.line.SetColor(border);
    ctx.line.RoundedRectangle(abs.x, abs.y, abs.w, abs.h, t.borderRadius, 6, false);

    float asc = ctx.font.GetAscender();
    float ty = abs.y + (abs.h + asc) * 0.5f;

    // Search icon (magnifying glass)
    float icX = abs.x + 8;
    float icY = abs.y + abs.h * 0.5f;
    ctx.line.SetColor(t.app.searchIcon);
    ctx.line.Circle(icX + 5, icY - 1, 5, false);
    ctx.line.Line2D(icX + 9, icY + 3, icX + 13, icY + 7);

    // Text area clip
    float taX = abs.x + textAreaX();
    float taW = textAreaW();
    Rect textClip = { taX, abs.y, taW, abs.h };
    ctx.pushClip(textClip);

    if (text_.empty() && !isFocused())
    {
        // Placeholder
        ctx.font.SetColor(t.textDisabled);
        ctx.font.Print(placeholder_.c_str(), taX - scrollX_, ty);
    }
    else
    {
        // Text
        ctx.font.SetColor(t.textColor);
        ctx.font.Print(text_.c_str(), taX - scrollX_, ty);

        // Cursor
        WidgetApp& app = WidgetApp::instance();
        blinkTimer_ = app.blinkTime(blinkTimer_, blinkClock_); // (by the application's clock: see TextInput::paint)
        if (isFocused())
        {
            const float phase = fmodf(blinkTimer_, 1.0f);
            app.requestFrameIn((phase < 0.5f ? 0.5f - phase : 1.0f - phase) + 0.001f);
            if (phase < 0.5f)
            {
                String beforeCursor = text_.substr(0, cursorPos_);
                float curX = taX - scrollX_ + ctx.font.GetTextWidth(beforeCursor.c_str());
                ctx.fill.SetColor(t.textColor);
                ctx.fill.Rectangle(curX, abs.y + 3, 1.0f, abs.h - 6, true);
            }
        }
    }

    ctx.popClip();

    // Clear button (X)
    if (!text_.empty())
    {
        float cbX = abs.x + abs.w - clearBtnW() - 4;
        float cbY = abs.y + abs.h * 0.5f;
        Color xCol = t.app.searchIcon;
        ctx.line.SetColor(xCol);
        ctx.line.Line2D(cbX, cbY - 4, cbX + 8, cbY + 4);
        ctx.line.Line2D(cbX + 8, cbY - 4, cbX, cbY + 4);
    }

    Widget::paint(ctx);
}

void SearchBar::onMousePress(MouseEvent& e)
{
    // Check clear button
    if (!text_.empty())
    {
        float clearX = rect_.w - clearBtnW() - 4;
        if (e.localX >= clearX)
        {
            clear();
            e.consumed = true;
            return;
        }
    }

    if (textclip::onMouse(*this, e)) return; // the right button: the menu; the middle one: paste at the click
    clipPlaceCursor(e);
    e.consumed = true;
}

// The cursor goes to the character boundary nearest to the click (an approximation from the width of the text before each).
void SearchBar::clipPlaceCursor(const MouseEvent& e)
{
    float taX = textAreaX();
    float clickX = e.localX - taX + scrollX_;
    ct::Vector<int> marks;
    for (int i = 0; i <= static_cast<int>(text_.size()); ++i)
        if (i == static_cast<int>(text_.size()) || (static_cast<unsigned char>(text_[i]) & 0xC0) != 0x80) marks.push_back(i);
    auto widthTo = [&](int mark) { return WidgetApp::instance().textWidth(text_.substr(0, marks[mark]).c_str()); };
    int lo = 0, hi = static_cast<int>(marks.size()) - 1;
    while (lo < hi)
    {
        const int mid = lo + (hi - lo) / 2;
        if (widthTo(mid) < clickX) lo = mid + 1;
        else hi = mid;
    }
    int best = lo;
    if (best > 0 && std::abs(widthTo(best - 1) - clickX) <= std::abs(widthTo(best) - clickX)) best = best - 1;
    best = marks[best];
    cursorPos_ = best;
    blinkTimer_ = 0;
    markDirty();
}

void SearchBar::clipChanged()
{
    blinkTimer_ = 0;
    markDirty();
    onTextChanged.emit(text_); // (last)
}

void SearchBar::onKeyPress(KeyEvent& e)
{
    if (textclip::onKey(*this, e)) return; // Ctrl+V / Shift+Insert paste, Ctrl+C / Ctrl+Insert copy the text, Ctrl+X / Shift+Delete cut it (TextClip.hpp)
    if (e.key == ig::retained::Key::Return || e.key == ig::retained::Key::KPEnter)
    {
        onSearch.emit(text_);
        e.consumed = true;
        return;
    }
    if (e.key == ig::retained::Key::Backspace)
    {
        if (cursorPos_ > 0)
        {
            text_.erase(cursorPos_ - 1, 1);
            cursorPos_--;
            blinkTimer_ = 0;
            markDirty();
            onTextChanged.emit(text_);
        }
        e.consumed = true;
        return;
    }
    if (e.key == ig::retained::Key::Delete)
    {
        if (cursorPos_ < static_cast<int>(text_.size()))
        {
            text_.erase(cursorPos_, 1);
            blinkTimer_ = 0;
            markDirty();
            onTextChanged.emit(text_);
        }
        e.consumed = true;
        return;
    }
    if (e.key == ig::retained::Key::Left)
    {
        if (cursorPos_ > 0) cursorPos_--;
        blinkTimer_ = 0;
        markDirty();
        e.consumed = true;
        return;
    }
    if (e.key == ig::retained::Key::Right)
    {
        if (cursorPos_ < static_cast<int>(text_.size())) cursorPos_++;
        blinkTimer_ = 0;
        markDirty();
        e.consumed = true;
        return;
    }
    if (e.key == ig::retained::Key::Home)
    {
        cursorPos_ = 0;
        blinkTimer_ = 0;
        markDirty();
        e.consumed = true;
        return;
    }
    if (e.key == ig::retained::Key::End)
    {
        cursorPos_ = static_cast<int>(text_.size());
        blinkTimer_ = 0;
        markDirty();
        e.consumed = true;
        return;
    }
    if (e.key == ig::retained::Key::Escape)
    {
        clear();
        e.consumed = true;
        return;
    }
    // Ctrl+A select all (just move cursor to end for now)
    if (e.ctrl && e.key == ig::retained::Key::A)
    {
        cursorPos_ = static_cast<int>(text_.size());
        blinkTimer_ = 0;
        markDirty();
        e.consumed = true;
        return;
    }
}

void SearchBar::onTextInput(KeyEvent& e)
{
    if (e.text[0] == '\0') return;
    String inp(e.text);
    text_.insert(cursorPos_, inp);
    cursorPos_ += static_cast<int>(inp.size());
    blinkTimer_ = 0;
    markDirty();
    onTextChanged.emit(text_);
    e.consumed = true;
}

// ═════════════════════════════════════════════════════════════════════════════
//  SplitButton
// ═════════════════════════════════════════════════════════════════════════════

SplitButton::SplitButton(const String& text)
        : text_(text)
{
    dropMenu_ = new Menu();
}

SplitButton::~SplitButton()
{
    WidgetApp::instance().forgetPopup(dropMenu_);
    delete dropMenu_;
}

void SplitButton::addAction(const String& text, ct::Function<void()> cb)
{
    auto* act = dropMenu_->addAction(text);
    if (cb) act->triggered.connect(std::move(cb));
}

void SplitButton::addSeparator()
{
    dropMenu_->addSeparator();
}

float SplitButton::dropArrowW() const
{
    return 22.0f;
}

Widget::Vec2f SplitButton::sizeHint() const
{
    const auto& t = Theme::instance();
    // paint cuts a text wider than the main button less its four paddings: the hint holds all of it
    float tw = text_.size() * t.fontSize * 0.6f;
    if (!text_.empty())
    {
        const float real = WidgetApp::instance().textWidth(text_.c_str()); // paint takes the theme font
        if (real > tw) tw = real;
    }
    return hint_.note(Vec2f{ tw + t.padding * 4 + dropArrowW(), t.buttonHeight });
}

void SplitButton::paint(PaintContext& ctx)
{
    if (!visible_) return;
    Rect abs = absoluteRect();
    if (ctx.isClipped(abs)) return;

    const auto& t = Theme::instance();

    float arrowW = dropArrowW();
    float mainW = abs.w - arrowW;

    // Main button
    Color mainBg = hoverMain_ ? t.buttonHover : t.buttonNormal;
    ctx.fill.SetColor(mainBg);
    ctx.fill.RoundedRectangle(abs.x, abs.y, mainW, abs.h, t.borderRadius, 6, true);

    // Arrow button
    Color dropBg = hoverDrop_ ? t.buttonHover : t.buttonNormal;
    ctx.fill.SetColor(dropBg);
    ctx.fill.RoundedRectangle(abs.x + mainW + 1, abs.y, arrowW - 1, abs.h, t.borderRadius, 6, true);

    // Divider line
    ctx.line.SetColor(t.borderColor);
    ctx.line.Line2D(abs.x + mainW, abs.y + 4, abs.x + mainW, abs.y + abs.h - 4);

    // Border
    ctx.line.SetColor(t.buttonBorder);
    ctx.line.RoundedRectangle(abs.x, abs.y, abs.w, abs.h, t.borderRadius, 6, false);

    // Text
    float asc = ctx.font.GetAscender();
    float ty = abs.y + (abs.h + asc) * 0.5f;
    float tw = ctx.font.GetTextWidth(text_.c_str());
    float tx = abs.x + (mainW - tw) * 0.5f;
    ctx.font.SetColor(t.textColor);
    // a text wider than the main button is cut with "..." before the arrow button, as a Button's is
    const float room = mainW - t.padding * 4;
    if (tw <= room + 0.01f) ctx.font.Print(text_.c_str(), tx, ty);
    else
        ctx.printElided({ abs.x + t.padding * 2, abs.y, room, abs.h }, text_, ty, asc, textMemo_);

    // Down arrow
    float ax = abs.x + mainW + arrowW * 0.5f;
    float ay = abs.y + abs.h * 0.5f;
    ctx.fill.SetColor(t.textColor);
    ctx.fill.Triangle(ax - 4, ay - 2, ax + 4, ay - 2, ax, ay + 3, true);

    Widget::paint(ctx);
}

void SplitButton::onMousePress(MouseEvent& e)
{
    Rect abs = absoluteRect();
    float arrowW = dropArrowW();
    float mainW = abs.w - arrowW;

    if (e.localX >= mainW)
    {
        // Dropdown clicked
        dropMenu_->exec(abs.x, abs.y + abs.h);
    }
    else
    {
        // Main button clicked
        clicked.emit();
    }
    e.consumed = true;
}

void SplitButton::onMouseMove(MouseEvent& e)
{
    float arrowW = dropArrowW();
    float mainW = rect_.w - arrowW;
    bool hm = (e.localX < mainW);
    bool hd = (e.localX >= mainW);
    if (hm != hoverMain_ || hd != hoverDrop_)
    {
        hoverMain_ = hm;
        hoverDrop_ = hd;
        markDirty();
    }
}

void SplitButton::onMouseLeave()
{
    if (hoverMain_ || hoverDrop_)
    {
        hoverMain_ = false;
        hoverDrop_ = false;
        markDirty();
    }
    Widget::onMouseLeave();
}

// ═════════════════════════════════════════════════════════════════════════════
//  ContextMenuBuilder
// ═════════════════════════════════════════════════════════════════════════════

Menu* ContextMenuBuilder::build(Widget* target, const ct::Vector<ContextMenuItem>& items)
{
    // Clean up previous context menu if one exists
    if (target) target->setContextMenu(nullptr); // setter deletes old menu

    auto* menu = new Menu();
    for (const auto& item: items)
    {
        if (item.text.empty() || item.text == "-")
        {
            menu->addSeparator();
            continue;
        }
        auto* act = menu->addAction(item.text);
        if (!item.shortcut.empty()) act->setShortcut(item.shortcut);
        act->setEnabled(item.enabled);
        if (item.checkable)
        {
            act->setCheckable(true);
            act->setChecked(item.checked);
        }
        if (item.callback)
        {
            auto cb = item.callback;
            act->triggered.connect([cb]() { cb(); });
        }
    }
    if (target) target->setContextMenu(menu);
    return menu;
}

// ═════════════════════════════════════════════════════════════════════════════
//  Outliner
// ═════════════════════════════════════════════════════════════════════════════

// The text field that names a node in its row. Every key it gets is its own.
class Outliner::RenameInput : public TextInput
{
public:
    explicit RenameInput(Outliner* owner)
            : owner_(owner)
    {
        setTabStop(false);
    }

    void onKeyPress(KeyEvent& e) override
    {
        const bool accept = e.key == Key::Return || e.key == Key::KPEnter;
        if (e.key != Key::Escape && !accept && e.key != Key::Tab)
        {
            TextInput::onKeyPress(e); // (what it does not use goes on to the shortcuts)
            if (!e.consumed && textclip::commitsFirst(e) && canUndo()) owner_->finishRename(true, true); // (only when typed in)
            return;
        }
        e.consumed = true;
        if (e.key == Key::Escape) owner_->finishRename(false, true);
        else if (accept)
            owner_->finishRename(true, true);
    }

    void onKeyRelease(KeyEvent& e) override
    {
        e.consumed = true;
    }

    void onFocusLost() override
    {
        TextInput::onFocusLost();
        owner_->finishRename(true, false); // (last: a handler may take the outliner out of the tree)
    }

private:
    Outliner* owner_;
};

Outliner::Outliner()
{
    acceptsFocus_ = true;
}

Outliner::~Outliner()
{
    tearingDown_ = true;
    renaming_ = nullptr;
    for (auto* r: roots_) delete r;
}

TreeNode* Outliner::addRoot(const String& text)
{
    auto* n = new TreeNode(text);
    n->outliner_ = this;
    roots_.push_back(n);
    flatDirty_ = true;
    markDirty();
    return n;
}

void Outliner::clear()
{
    tearingDown_ = true;
    for (auto* r: roots_) delete r;
    tearingDown_ = false;
    roots_.clear();
    flatRows_.clear();
    visMap_.clear();
    lockMap_.clear();
    extra_.clear();
    selected_ = nullptr;
    lead_ = nullptr;
    selectionLost_ = false;
    reducePending_ = false;
    dragCandidate_ = nullptr;
    dragNode_ = nullptr;
    dropSpot_ = DropSpot();
    hoveredRow_ = -1;
    flatDirty_ = true;
    if (renaming_)
    {
        renaming_ = nullptr;
        renameInput_->setVisible(false);
    }
    markDirty();
    refocusAfterRename();
}

// A node is being deleted: nothing may go on pointing at it
void Outliner::forgetNode(TreeNode* n)
{
    if (tearingDown_) return;
    if (dragNode_ == n) dragNode_ = nullptr;
    if (dragCandidate_ == n)
    {
        dragCandidate_ = nullptr;
        reducePending_ = false;
    }
    if (dropSpot_.target == n) dropSpot_ = DropSpot();
    if (lead_ == n) lead_ = nullptr;
    if (renaming_ == n)
    {
        renaming_ = nullptr;
        renameInput_->setVisible(false);
    }
    extra_.erase(n);
    visMap_.erase(n);
    lockMap_.erase(n);
    flatRows_.clear();
    flatDirty_ = true;
    if (selected_ == n)
    {
        selected_ = nullptr;
        selectionLost_ = true;
    }
    markDirty();
}

// Told once the node is out of the tree, not from inside its destructor
void Outliner::reportLostSelection()
{
    WidgetApp& app = WidgetApp::instance();
    const uint32_t seen = app.deletions();
    refocusAfterRename();
    if (app.hasGone(this, seen) || !selectionLost_) return;
    selectionLost_ = false;
    selectionChanged.emit(nullptr);
}

void Outliner::nodeTextChanged()
{
    if (!filter_.empty()) flatDirty_ = true;
    markDirty();
}

void Outliner::setNodeVisible(TreeNode* node, bool vis)
{
    if (!node || node->outliner_ != this) return;
    visMap_[node] = vis;
    markDirty();
}
bool Outliner::isNodeVisible(TreeNode* node) const
{
    const bool* visible = visMap_.find(node);
    return visible ? *visible : true;
}

void Outliner::setNodeLocked(TreeNode* node, bool locked)
{
    if (!node || node->outliner_ != this) return;
    lockMap_[node] = locked;
    markDirty();
}
bool Outliner::isNodeLocked(TreeNode* node) const
{
    const bool* locked = lockMap_.find(node);
    return locked ? *locked : false;
}

TreeNode* Outliner::selectedNode() const
{
    return selected_;
}

// ── Selection ─────────────────────────────────────────────────────────────

void Outliner::setSelectedNode(TreeNode* node)
{
    if (node && node->outliner_ != this) return;
    extra_.clear();
    selected_ = node;
    lead_ = nullptr;
    reducePending_ = false;
    markDirty();
}

void Outliner::setMultiSelect(bool on)
{
    if (on == multiSelect_) return;
    multiSelect_ = on;
    reducePending_ = false;
    lead_ = nullptr;
    if (!on) extra_.clear();
    markDirty();
}

bool Outliner::isNodeSelected(const TreeNode* node) const
{
    return node && (node == selected_ || extra_.find(const_cast<TreeNode*>(node)) != nullptr);
}

void Outliner::selectedNodes(ct::Vector<TreeNode*>& out) const
{
    out.clear();
    if (selected_) out.push_back(selected_);
    if (extra_.empty()) return;
    ct::Vector<TreeNode*> stack;
    for (int i = static_cast<int>(roots_.size()) - 1; i >= 0; --i) stack.push_back(roots_[i]);
    while (!stack.empty())
    {
        TreeNode* const n = stack.back();
        stack.pop_back();
        if (n != selected_ && extra_.find(n)) out.push_back(n);
        for (int i = static_cast<int>(n->children().size()) - 1; i >= 0; --i) stack.push_back(n->children()[i]);
    }
}

void Outliner::setSelectedNodes(const ct::Vector<TreeNode*>& nodes)
{
    TreeNode* first = nullptr;
    bool keep = false;
    for (TreeNode* n: nodes)
    {
        if (!n || n->outliner_ != this) continue;
        if (!first) first = n;
        if (n == selected_) keep = true;
        if (!multiSelect_) break;
    }
    if (!keep) selected_ = first;
    extra_.clear();
    if (multiSelect_)
        for (TreeNode* n: nodes)
            if (n && n->outliner_ == this && n != selected_) extra_[n] = true;
    lead_ = nullptr;
    reducePending_ = false;
    markDirty();
}

// The rows from one to the other, besides the selected one; true when that changed the set
bool Outliner::selectRows(int from, int to)
{
    ct::HashMap<TreeNode*, bool> next;
    bool changed = false;
    for (int i = from < to ? from : to; i <= (from < to ? to : from); ++i)
    {
        TreeNode* const n = flatRows_[i].node;
        if (n == selected_) continue;
        next[n] = true;
        if (!extra_.find(n)) changed = true;
    }
    changed = changed || next.size() != extra_.size();
    extra_ = next;
    return changed;
}

bool Outliner::emitSelection(TreeNode* was, bool setChanged)
{
    markDirty();
    WidgetApp& app = WidgetApp::instance();
    if (selected_ != was && app.emitGone(this, selectionChanged, selected_)) return true;
    return setChanged && app.emitGone(this, selectionSetChanged);
}

// A key went to this node: it alone is selected
void Outliner::moveSelection(TreeNode* node)
{
    TreeNode* const was = selected_;
    const bool had = !extra_.empty();
    extra_.clear();
    selected_ = node;
    lead_ = nullptr;
    const int row = rowOf(node);
    if (row >= 0) scrollToRow(row);
    emitSelection(was, had);
}

void Outliner::pressSelect(MouseEvent& e, int row, TreeNode* pressed)
{
    TreeNode* const was = selected_;
    bool setChanged = false;
    const int from = multiSelect_ && selected_ && e.button == 0 && e.shift ? rowOf(selected_) : -1;
    if (from >= 0)
    {
        setChanged = selectRows(from, row);
        lead_ = pressed;
    }
    else if (multiSelect_ && selected_ && e.button == 0 && e.ctrl)
    {
        lead_ = nullptr;
        if (pressed == selected_)
        {
            // the next one of the set takes its place
            selected_ = nullptr;
            ct::Vector<TreeNode*> rest;
            selectedNodes(rest);
            if (!rest.empty())
            {
                selected_ = rest[0];
                extra_.erase(selected_);
                setChanged = true;
            }
        }
        else
        {
            if (!extra_.erase(pressed)) extra_[pressed] = true;
            setChanged = true;
        }
    }
    else if (multiSelect_ && isNodeSelected(pressed))
    {
        // the set stays, for a drag or a menu on it
        if (pressed != selected_)
        {
            extra_.erase(pressed);
            if (selected_) extra_[selected_] = true;
            selected_ = pressed;
            lead_ = nullptr;
        }
        reducePending_ = e.button == 0 && !extra_.empty();
    }
    else
    {
        setChanged = !extra_.empty();
        extra_.clear();
        if (selected_ != pressed) lead_ = nullptr;
        selected_ = pressed;
    }
    if (!isNodeSelected(pressed)) dragCandidate_ = nullptr; // (taken out of the set: it is not dragged)
    if (selected_ != was || setChanged) emitSelection(was, setChanged);
}

// ── Rows ──────────────────────────────────────────────────────────────────

void Outliner::rebuildFlat()
{
    // the app may add nodes, or open them, without a word to the outliner
    if (!flatDirty_ && revisionSeen_ == TreeNode::revision()) return;
    flatRows_.clear();
    matches_ = 0;
    if (filter_.empty())
        for (auto* r: roots_) flattenNode(r, 0);
    else
        for (auto* r: roots_) flattenMatches(r, 0);
    revisionSeen_ = TreeNode::revision();
    flatDirty_ = false;
    if (!filter_.empty()) scrollOffset_ = fmaxf(0.f, fminf(scrollOffset_, maxScroll()));
}

void Outliner::flattenNode(TreeNode* n, int depth)
{
    flatRows_.push_back({ n, depth, n->isExpanded() && n->hasChildren() });
    if (n->isExpanded())
    {
        for (auto* c: n->children()) flattenNode(c, depth + 1);
    }
}

bool Outliner::flattenMatches(TreeNode* n, int depth)
{
    const size_t at = flatRows_.size();
    const bool match = containsIgnoringCase(n->text(), filter_);
    if (match) ++matches_;
    flatRows_.push_back({ n, depth, false });
    bool open = false;
    for (auto* c: n->children())
        if (flattenMatches(c, depth + 1)) open = true;
    if (!open && !match)
    {
        flatRows_.pop_back();
        return false;
    }
    flatRows_[at].open = open;
    return true;
}

void Outliner::setFilter(const String& text)
{
    if (text == filter_) return;
    WidgetApp& app = WidgetApp::instance();
    const uint32_t seen = app.deletions();
    cancelRename();
    if (app.hasGone(this, seen)) return;
    filter_ = text;
    flatDirty_ = true;
    markDirty();
    rebuildFlat();
    scrollOffset_ = 0.f;
    const int row = rowOf(selected_);
    if (row >= 0) scrollToRow(row);
}

int Outliner::filterMatchCount()
{
    rebuildFlat();
    return matches_;
}

int Outliner::rowOf(const TreeNode* n) const
{
    if (!n) return -1;
    for (size_t i = 0; i < flatRows_.size(); ++i)
        if (flatRows_[i].node == n) return static_cast<int>(i);
    return -1;
}

void Outliner::scrollToRow(int row)
{
    const float top = static_cast<float>(row) * rowHeight_;
    if (top < scrollOffset_) scrollOffset_ = top;
    else if (top + rowHeight_ > scrollOffset_ + rect_.h)
        scrollOffset_ = top + rowHeight_ - rect_.h;
    scrollOffset_ = fmaxf(0.f, fminf(scrollOffset_, maxScroll()));
    markDirty();
}

void Outliner::revealNode(TreeNode* node)
{
    if (!node || node->outliner_ != this) return;
    for (TreeNode* p = node->parent(); p; p = p->parent())
        if (!p->isExpanded()) p->setExpanded(true);
    flatDirty_ = true;
    rebuildFlat();
    const int row = rowOf(node);
    if (row >= 0) scrollToRow(row);
}

// ── Naming a node in its row ──────────────────────────────────────────────

bool Outliner::beginRename(TreeNode* node)
{
    if (!node || node->outliner_ != this || !isEnabledInTree()) return false;
    WidgetApp& app = WidgetApp::instance();
    const uint32_t seen = app.deletions();
    if (renaming_)
    {
        // (the handler of the last name may remove the node asked for)
        dragCandidate_ = node;
        finishRename(true, false);
        if (app.hasGone(this, seen) || dragCandidate_ != node) return false;
        dragCandidate_ = nullptr;
    }
    rebuildFlat();
    const int row = rowOf(node);
    if (row < 0) return false;
    scrollToRow(row);
    if (!renameInput_)
    {
        renameInput_ = createChild<RenameInput>(this);
        renameInput_->setVisible(false);
    }
    renaming_ = node;
    renameInput_->setText(node->text());
    renameInput_->setVisible(true);
    placeRename();
    app.setFocused(renameInput_);
    if (app.hasGone(this, seen) || !renaming_) return false;
    renameInput_->selectAll();
    markDirty();
    return true;
}

void Outliner::cancelRename()
{
    finishRename(false, true);
}

void Outliner::finishRename(bool keep, bool refocus)
{
    if (!renaming_) return;
    TreeNode* const node = renaming_;
    renaming_ = nullptr;
    const String text = renameInput_->text();
    WidgetApp& app = WidgetApp::instance();
    const uint32_t seen = app.deletions();
    if (refocus) refocusAfterRename();
    if (app.hasGone(this, seen)) return;
    renameInput_->setVisible(false);
    markDirty();
    if (!keep || text.empty() || text == node->text()) return;
    const String before = node->text();
    node->setText(text);
    nodeRenamed.emit(node, before); // (last)
}

void Outliner::refocusAfterRename()
{
    if (renaming_ || !renameInput_) return;
    WidgetApp& app = WidgetApp::instance();
    if (app.focused() == renameInput_) app.setFocused(this);
}

void Outliner::placeRename()
{
    const int row = rowOf(renaming_);
    if (row < 0) return;
    const float right = eyeColX() - 4.f;
    const float x = fmaxf(0.f, fminf(textColX(flatRows_[row].depth) - 4.f, right - 60.f));
    const Rect to = { x, row * rowHeight_ - scrollOffset_ + 1.f, fmaxf(20.f, right - x), rowHeight_ - 2.f };
    const Rect now = renameInput_->rect();
    if (to.x != now.x || to.y != now.y || to.w != now.w || to.h != now.h) renameInput_->setRect(to);
}

float Outliner::maxScroll() const
{
    float totalH = flatRows_.size() * rowHeight_;
    return std::max(0.0f, totalH - rect_.h);
}

int Outliner::hitTestRow(float localY) const
{
    int row = static_cast<int>((localY + scrollOffset_) / rowHeight_);
    if (row < 0 || row >= static_cast<int>(flatRows_.size())) return -1;
    return row;
}

float Outliner::eyeColX() const
{
    return rect_.w - 40;
}
float Outliner::lockColX() const
{
    return rect_.w - 20;
}
float Outliner::textColX(int depth) const
{
    return 4 + indent_ * depth + 16;
}

void Outliner::layout()
{
    Widget::layout();
}

void Outliner::paint(PaintContext& ctx)
{
    if (!visible_) return;
    rebuildFlat();
    if (renaming_) placeRename();

    Rect abs = absoluteRect();
    if (ctx.isClipped(abs)) return;

    const auto& t = Theme::instance();

    // Background
    ctx.fill.SetColor(t.panelColor);
    ctx.fill.Rectangle(abs.x, abs.y, abs.w, abs.h, true);

    ctx.pushClip(abs);

    float asc = ctx.font.GetAscender();
    int firstRow = static_cast<int>(scrollOffset_ / rowHeight_);
    int visRows = static_cast<int>(abs.h / rowHeight_) + 2;

    for (int i = firstRow; i < firstRow + visRows && i < static_cast<int>(flatRows_.size()); ++i)
    {
        auto& fr = flatRows_[i];
        float ry = abs.y + i * rowHeight_ - scrollOffset_;

        // Selection highlight
        const bool picked = fr.node == selected_ || (!extra_.empty() && extra_.find(fr.node));
        if (picked)
        {
            ctx.fill.SetColor(t.selectionColor);
            ctx.fill.Rectangle(abs.x, ry, abs.w, rowHeight_, true);
        }
        // Hover highlight
        if (i == hoveredRow_ && !picked)
        {
            ctx.fill.SetColor(t.app.rowHover);
            ctx.fill.Rectangle(abs.x, ry, abs.w, rowHeight_, true);
        }

        float tx = abs.x + textColX(fr.depth);
        float tty = ry + (rowHeight_ + asc) * 0.5f;

        // Expand triangle
        if (fr.node->hasChildren())
        {
            float triX = abs.x + 4 + indent_ * fr.depth;
            float triY = ry + rowHeight_ * 0.5f;
            ctx.fill.SetColor(t.app.outlinerArrow);
            if (filter_.empty() ? fr.node->isExpanded() : fr.open)
            {
                ctx.fill.Triangle(triX, triY - 3, triX + 7, triY - 3, triX + 3.5f, triY + 3, true);
            }
            else
            {
                ctx.fill.Triangle(triX, triY - 4, triX + 6, triY, triX, triY + 4, true);
            }
        }

        // Icon (if any)
        if (fr.node->iconId() != IconId::None)
        {
            const Color& tint = fr.node->iconColor();
            if (tint.a > 0) ctx.drawIcon(fr.node->iconId(), tx - 16, ry + 3, 16, tint);
            else
                ctx.drawIcon(fr.node->iconId(), tx - 16, ry + 3, 16);
        }

        // Node text
        bool vis = isNodeVisible(fr.node);
        float eyeX = abs.x + eyeColX();
        ctx.font.SetColor(vis ? t.textColor : t.textDisabled);
        ctx.pushClip(Rect{ tx, ry, std::max(0.0f, eyeX - 4.0f - tx), rowHeight_ });
        ctx.font.Print(fr.node->text().c_str(), tx, tty);
        ctx.popClip();

        // Eye icon (visibility toggle)
        Color eyeCol = vis ? t.app.eyeOn : t.app.eyeOff;
        ctx.fill.SetColor(eyeCol);
        // Simple eye: circle + dot
        ctx.line.SetColor(eyeCol);
        ctx.line.Circle(eyeX + 8, ry + rowHeight_ * 0.5f, 5, false);
        if (vis) ctx.fill.Circle(eyeX + 8, ry + rowHeight_ * 0.5f, 2, true);

        // Lock icon
        bool locked = isNodeLocked(fr.node);
        float lockX = abs.x + lockColX();
        Color lockCol = locked ? t.app.lockOn : t.app.lockOff;
        ctx.line.SetColor(lockCol);
        // Simple lock: rect + arc
        ctx.line.Rectangle(lockX + 3, ry + rowHeight_ * 0.5f - 4, 10, 8, false);
        if (locked) ctx.line.Circle(lockX + 8, ry + rowHeight_ * 0.5f - 6, 4, false);
    }

    if (dragNode_ && dropSpot_.valid && dropSpot_.row < static_cast<int>(flatRows_.size()))
    {
        const Color accent(100, 170, 255, 255);
        const float scrolled = abs.y - scrollOffset_;
        if (dropSpot_.row >= 0 && dropSpot_.zone == DropZone::Inside)
        {
            const float ry = scrolled + dropSpot_.row * rowHeight_;
            ctx.fill.SetColor(Color(100, 170, 255, 40));
            ctx.fill.Rectangle(abs.x, ry, abs.w, rowHeight_, true);
            ctx.line.SetColor(accent);
            ctx.line.Rectangle(abs.x + 1, ry + 1, abs.w - 2, rowHeight_ - 2, false);
        }
        else
        {
            const int rows = static_cast<int>(flatRows_.size());
            const int below = dropSpot_.row < 0
                                      ? rows
                                      : dropSpot_.row + (dropSpot_.zone == DropZone::After ? 1 : 0);
            const int depth = dropSpot_.row < 0 ? 0 : flatRows_[dropSpot_.row].depth;
            const float x = abs.x + textColX(depth) - 16;
            ctx.fill.SetColor(accent);
            ctx.fill.Rectangle(x, scrolled + below * rowHeight_ - 1, abs.x + abs.w - x, 2, true);
        }
    }

    ctx.popClip();

    // a name field scrolled out of the view stays inside the outliner
    const bool cut = renaming_ != nullptr;
    if (cut) ctx.pushClip(abs);
    Widget::paint(ctx);
    if (cut) ctx.popClip();
}

void Outliner::onMousePress(MouseEvent& e)
{
    rebuildFlat();

    dragCandidate_ = nullptr;
    reducePending_ = false;
    pressX_ = e.x;
    pressY_ = e.y;
    int row = hitTestRow(e.localY);
    if (row < 0 || row >= static_cast<int>(flatRows_.size()))
    {
        e.consumed = true;
        if (e.button == 1) nodeContextMenu.emit(nullptr, e.x, e.y);
        return;
    }

    const FlatRow& fr = flatRows_[row];
    TreeNode* const pressed = fr.node; // (read before any handler runs: a handler may change the rows)

    // Eye toggle
    float eyeX = eyeColX();
    if (e.localX >= eyeX && e.localX < eyeX + 16)
    {
        bool vis = !isNodeVisible(pressed);
        setNodeVisible(pressed, vis);
        e.consumed = true;
        visibilityChanged.emit(pressed, vis);
        return;
    }

    // Lock toggle
    float lckX = lockColX();
    if (e.localX >= lckX && e.localX < lckX + 16)
    {
        bool lock = !isNodeLocked(pressed);
        setNodeLocked(pressed, lock);
        e.consumed = true;
        lockChanged.emit(pressed, lock);
        return;
    }

    // Triangle expand/collapse (a filtered tree is open where it has to be)
    float triX = 4 + indent_ * fr.depth;
    if (filter_.empty() && e.localX >= triX && e.localX < triX + 16 && pressed->hasChildren())
    {
        pressed->setExpanded(!pressed->isExpanded());
        flatDirty_ = true;
        markDirty();
        e.consumed = true;
        return;
    }

    // Select
    e.consumed = true;
    dragCandidate_ = pressed; // (forgetNode takes it away if a handler removes the node)
    WidgetApp& app = WidgetApp::instance();
    const uint32_t seen = app.deletions();
    pressSelect(e, row, pressed);
    if (app.hasGone(this, seen)) return;
    if (e.button == 1)
    {
        if (isNodeSelected(pressed)) nodeContextMenu.emit(pressed, e.x, e.y);
        return;
    }
    if (dragCandidate_ == pressed && e.button == 0 && e.clickCount == 2 && !(multiSelect_ && (e.ctrl || e.shift)))
        nodeActivated.emit(pressed);
}

void Outliner::onMouseRelease(MouseEvent& e)
{
    Widget::onMouseRelease(e);
    if (e.button != 0 || !reducePending_) return;
    reducePending_ = false;
    if (extra_.empty()) return;
    extra_.clear();
    markDirty();
    selectionSetChanged.emit(); // (last)
}

void Outliner::onKeyPress(KeyEvent& e)
{
    if (!focused_ || !isEnabledInTree()) return;
    rebuildFlat();
    const int count = static_cast<int>(flatRows_.size());
    const int cur = rowOf(selected_);
    TreeNode* const node = cur >= 0 ? flatRows_[cur].node : nullptr;
    const int page = static_cast<int>(rect_.h / rowHeight_);

    if (e.key == ig::retained::Key::Return || e.key == ig::retained::Key::KPEnter)
    {
        // (with nothing listening the key goes on, to a dialog's default button)
        if (!node || nodeActivated.empty()) return;
        e.consumed = true;
        nodeActivated.emit(node);
        return;
    }
    if (renameEnabled_ && node && e.key == ig::retained::Key::F2)
    {
        e.consumed = true;
        beginRename(node);
        return;
    }
    if (multiSelect_ && e.key == ig::retained::Key::Escape)
    {
        if (!selected_ && extra_.empty()) return;
        e.consumed = true;
        TreeNode* const was = selected_;
        const bool had = !extra_.empty();
        extra_.clear();
        selected_ = nullptr;
        lead_ = nullptr;
        emitSelection(was, had);
        return;
    }
    if (multiSelect_ && count > 0 && e.ctrl && e.key == ig::retained::Key::A)
    {
        e.consumed = true;
        TreeNode* const was = selected_;
        if (!node) selected_ = flatRows_[0].node;
        const bool changed = selectRows(0, count - 1);
        if (selected_ != was || changed) emitSelection(was, changed);
        return;
    }
    if (multiSelect_ && node && e.shift && !e.ctrl)
    {
        // The rows from the selected one to where the keys have gone
        const int lead = lead_ ? rowOf(lead_) : -1;
        const int from = lead >= 0 ? lead : cur;
        const int to = listKeyTarget(e.key, from, count, page);
        if (to != from)
        {
            e.consumed = true;
            const bool changed = selectRows(cur, to);
            lead_ = flatRows_[to].node;
            scrollToRow(to);
            if (changed) selectionSetChanged.emit(); // (last)
            return;
        }
    }

    const int target = listKeyTarget(e.key, cur, count, page);
    if (target != cur)
    {
        e.consumed = true;
        moveSelection(flatRows_[target].node);
    }
    else if (e.key == ig::retained::Key::Left && node)
    {
        e.consumed = true;
        if (filter_.empty() && node->isExpanded() && node->hasChildren())
        {
            node->setExpanded(false);
            flatDirty_ = true;
        }
        else if (node->parent())
            moveSelection(node->parent());
    }
    else if (e.key == ig::retained::Key::Right && node)
    {
        e.consumed = true;
        if (!filter_.empty())
        {
            if (flatRows_[cur].open) moveSelection(flatRows_[cur + 1].node);
        }
        else if (!node->isExpanded() && node->hasChildren())
        {
            node->setExpanded(true);
            flatDirty_ = true;
        }
        else if (node->hasChildren())
            moveSelection(node->children()[0]);
    }
}

void Outliner::onMouseScroll(MouseEvent& e)
{
    rebuildFlat();
    scrollOffset_ -= e.scrollY * rowHeight_ * 3;
    scrollOffset_ = std::max(0.0f, std::min(scrollOffset_, maxScroll()));
    if (renaming_) placeRename();
    markDirty();
    e.consumed = true;
}

void Outliner::onMouseMove(MouseEvent& e)
{
    if (reducePending_ && (fabsf(e.x - pressX_) >= 3.f || fabsf(e.y - pressY_) >= 3.f))
        reducePending_ = false; // (it is a drag now)
    hoverX_ = e.localX;
    int row = hitTestRow(e.localY);
    if (row != hoveredRow_)
    {
        hoveredRow_ = row;
        markDirty();
    }
    if (dragNode_)
    {
        const float edge = 14.0f;
        if (e.localY < edge) scrollOffset_ = std::max(0.0f, scrollOffset_ - 6.0f);
        else if (e.localY > rect_.h - edge)
            scrollOffset_ = std::min(scrollOffset_ + 6.0f, maxScroll());
        dropSpot_ = dropSpotAt(e.localY);
        markDirty();
    }
}

void Outliner::onMouseLeave()
{
    if (hoveredRow_ >= 0)
    {
        hoveredRow_ = -1;
        markDirty();
    }
    if (dragNode_)
    {
        dropSpot_ = DropSpot();
        markDirty();
    }
    Widget::onMouseLeave();
}

bool Outliner::isDragSource() const
{
    // (dragging inside the name field selects text)
    const WidgetApp& app = WidgetApp::instance();
    if (renaming_ && renameInput_->absoluteRect().contains(app.mouseX(), app.mouseY())) return false;
    if (!dragEnabled_ || hoveredRow_ < 0 || hoveredRow_ >= static_cast<int>(flatRows_.size()))
        return false;
    if (hoverX_ >= rect_.w - 40) return false;
    const FlatRow& fr = flatRows_[hoveredRow_];
    const float triX = 4 + indent_ * fr.depth;
    if (fr.node->hasChildren() && hoverX_ >= triX && hoverX_ < triX + 16) return false;
    return !dragFilter_ || dragFilter_(fr.node);
}

DragPayload Outliner::onDragBegin()
{
    DragPayload payload;
    reducePending_ = false;
    if (!dragCandidate_) return payload;
    dragNode_ = dragCandidate_;
    payload.type = "outliner-node";
    payload.data = dragNode_;
    return payload;
}

void Outliner::onDragEnd(bool accepted)
{
    (void) accepted;
    dragNode_ = nullptr;
    dragCandidate_ = nullptr;
    dropSpot_ = DropSpot();
    markDirty();
}

bool Outliner::acceptsDrop(const DragPayload& p)
{
    return dragEnabled_ && dragNode_ && p.source == this;
}

void Outliner::onDropReceive(const DragPayload& p)
{
    if (!dragNode_) return;
    const DropSpot spot = dropSpotAt(p.dropY - absoluteRect().y);
    if (!spot.valid || !dragNode_) return;
    TreeNode* const dragged = dragNode_;
    nodeDropped.emit(dragged, spot.target, spot.zone);
}

Outliner::DropSpot Outliner::dropSpotAt(float localY)
{
    DropSpot spot;
    if (!dragNode_) return spot;
    rebuildFlat();
    const float content = std::max(0.0f, localY + scrollOffset_);
    const int rows = static_cast<int>(flatRows_.size());
    const int row = static_cast<int>(content / rowHeight_);
    if (row >= rows)
    {
        spot.zone = DropZone::After;
    }
    else
    {
        const float fraction = content / rowHeight_ - static_cast<float>(row);
        spot.row = row;
        spot.target = flatRows_[row].node;
        spot.zone = fraction < 0.25f   ? DropZone::Before
                    : fraction > 0.75f ? DropZone::After
                                       : DropZone::Inside;
    }
    spot.valid = !dropFilter_ || dropFilter_(dragNode_, spot.target, spot.zone);
    return spot;
}

// ═════════════════════════════════════════════════════════════════════════════
//  RichText
// ═════════════════════════════════════════════════════════════════════════════

RichText::RichText()
{
    acceptsFocus_ = true;
}

void RichText::setMarkdown(const String& md)
{
    if (md == rawMd_) return;
    rawMd_ = md;
    scrollY_ = 0;
    hasSel_ = false;
    dragging_ = false;
    parse();
    layoutDirty_ = true;
    markDirty();
    if (!scrollable_) invalidateLayoutIfHintChanged(hint_);
}

// Simple markdown parser
void RichText::parse()
{
    blocks_.clear();
    if (rawMd_.empty()) return;

    // Split into lines
    ct::Vector<String> lines;
    ct::Vector<size_t> offs;
    size_t pos = 0;
    while (pos < rawMd_.size())
    {
        size_t nl = rawMd_.find('\n', pos);
        offs.push_back(pos);
        if (nl == String::npos)
        {
            lines.push_back(rawMd_.substr(pos));
            break;
        }
        lines.push_back(rawMd_.substr(pos, nl - pos));
        pos = nl + 1;
    }

    bool inCodeBlock = false;
    String codeAccum;
    size_t fenceStart = 0, lineOff = 0;

    // Every block but a code block is one line of the source.
    auto push = [&](Block&& blk, const String& line)
    {
        blk.srcBegin = lineOff;
        blk.srcEnd = lineOff + line.size();
        fixSources(blk, lineOff);
        blocks_.push_back(std::move(blk));
    };

    for (size_t li = 0; li < lines.size(); ++li)
    {
        const String& line = lines[li];
        lineOff = offs[li];
        // Code blocks (```)
        if (line.size() >= 3 && line.substr(0, 3) == "```")
        {
            if (inCodeBlock)
            {
                Block b;
                b.type = BlockType::CodeBlock;
                b.spans.push_back({ codeAccum, SpanStyle::Code, "" });
                b.srcBegin = fenceStart;
                b.srcEnd = lineOff + line.size();
                fixSources(b, fenceStart);
                blocks_.push_back(std::move(b));
                codeAccum.clear();
                inCodeBlock = false;
            }
            else
            {
                inCodeBlock = true;
                fenceStart = lineOff;
            }
            continue;
        }
        if (inCodeBlock)
        {
            if (!codeAccum.empty()) codeAccum += '\n';
            codeAccum += line;
            continue;
        }

        // Empty line → skip (paragraph separator)
        if (line.empty()) continue;

        Block b;

        // Headings
        if (line.size() >= 4 && line.substr(0, 4) == "### ")
        {
            b.type = BlockType::Heading3;
            b.spans.push_back({ line.substr(4), SpanStyle::Bold, "" });
            push(std::move(b), line);
            continue;
        }
        if (line.size() >= 3 && line.substr(0, 3) == "## ")
        {
            b.type = BlockType::Heading2;
            b.spans.push_back({ line.substr(3), SpanStyle::Bold, "" });
            push(std::move(b), line);
            continue;
        }
        if (line.size() >= 2 && line.substr(0, 2) == "# ")
        {
            b.type = BlockType::Heading1;
            b.spans.push_back({ line.substr(2), SpanStyle::Bold, "" });
            push(std::move(b), line);
            continue;
        }

        // List items
        if (line.size() >= 2 && (line.substr(0, 2) == "- " || line.substr(0, 2) == "* "))
        {
            b.type = BlockType::ListItem;
            // Parse inline spans from the rest
            String content = line.substr(2);
            // Simple inline parsing
            size_t i = 0;
            String accum;
            while (i < content.size())
            {
                // Bold **...**
                if (i + 1 < content.size() && content[i] == '*' && content[i + 1] == '*')
                {
                    if (!accum.empty())
                    {
                        b.spans.push_back({ accum, SpanStyle::Normal, "" });
                        accum.clear();
                    }
                    i += 2;
                    size_t end = content.find("**", i);
                    if (end != String::npos)
                    {
                        b.spans.push_back({ content.substr(i, end - i), SpanStyle::Bold, "" });
                        i = end + 2;
                    }
                    continue;
                }
                // Italic *...*
                if (content[i] == '*')
                {
                    if (!accum.empty())
                    {
                        b.spans.push_back({ accum, SpanStyle::Normal, "" });
                        accum.clear();
                    }
                    i++;
                    size_t end = content.find('*', i);
                    if (end != String::npos)
                    {
                        b.spans.push_back({ content.substr(i, end - i), SpanStyle::Italic, "" });
                        i = end + 1;
                    }
                    continue;
                }
                // Code `...`
                if (content[i] == '`')
                {
                    if (!accum.empty())
                    {
                        b.spans.push_back({ accum, SpanStyle::Normal, "" });
                        accum.clear();
                    }
                    i++;
                    size_t end = content.find('`', i);
                    if (end != String::npos)
                    {
                        b.spans.push_back({ content.substr(i, end - i), SpanStyle::Code, "" });
                        i = end + 1;
                    }
                    continue;
                }
                // Link [text](url)
                if (content[i] == '[')
                {
                    size_t rb = content.find(']', i);
                    if (rb != String::npos && rb + 1 < content.size() && content[rb + 1] == '(')
                    {
                        size_t rp = content.find(')', rb + 2);
                        if (rp != String::npos)
                        {
                            if (!accum.empty())
                            {
                                b.spans.push_back({ accum, SpanStyle::Normal, "" });
                                accum.clear();
                            }
                            String text = content.substr(i + 1, rb - i - 1);
                            String url = content.substr(rb + 2, rp - rb - 2);
                            b.spans.push_back({ text, SpanStyle::Link, url });
                            i = rp + 1;
                            continue;
                        }
                    }
                }
                accum += content[i++];
            }
            if (!accum.empty()) b.spans.push_back({ accum, SpanStyle::Normal, "" });
            push(std::move(b), line);
            continue;
        }

        // Paragraph with inline parsing
        b.type = BlockType::Paragraph;
        size_t i = 0;
        String accum;
        while (i < line.size())
        {
            if (i + 1 < line.size() && line[i] == '*' && line[i + 1] == '*')
            {
                if (!accum.empty())
                {
                    b.spans.push_back({ accum, SpanStyle::Normal, "" });
                    accum.clear();
                }
                i += 2;
                size_t end = line.find("**", i);
                if (end != String::npos)
                {
                    b.spans.push_back({ line.substr(i, end - i), SpanStyle::Bold, "" });
                    i = end + 2;
                }
                continue;
            }
            if (line[i] == '*')
            {
                if (!accum.empty())
                {
                    b.spans.push_back({ accum, SpanStyle::Normal, "" });
                    accum.clear();
                }
                i++;
                size_t end = line.find('*', i);
                if (end != String::npos)
                {
                    b.spans.push_back({ line.substr(i, end - i), SpanStyle::Italic, "" });
                    i = end + 1;
                }
                continue;
            }
            if (line[i] == '`')
            {
                if (!accum.empty())
                {
                    b.spans.push_back({ accum, SpanStyle::Normal, "" });
                    accum.clear();
                }
                i++;
                size_t end = line.find('`', i);
                if (end != String::npos)
                {
                    b.spans.push_back({ line.substr(i, end - i), SpanStyle::Code, "" });
                    i = end + 1;
                }
                continue;
            }
            if (line[i] == '[')
            {
                size_t rb = line.find(']', i);
                if (rb != String::npos && rb + 1 < line.size() && line[rb + 1] == '(')
                {
                    size_t rp = line.find(')', rb + 2);
                    if (rp != String::npos)
                    {
                        if (!accum.empty())
                        {
                            b.spans.push_back({ accum, SpanStyle::Normal, "" });
                            accum.clear();
                        }
                        b.spans.push_back({ line.substr(i + 1, rb - i - 1), SpanStyle::Link,
                            line.substr(rb + 2, rp - rb - 2) });
                        i = rp + 1;
                        continue;
                    }
                }
            }
            accum += line[i++];
        }
        if (!accum.empty()) b.spans.push_back({ accum, SpanStyle::Normal, "" });
        push(std::move(b), line);
    }
    if (inCodeBlock)
    {
        // a fence that was never closed: the code so far is a block
        Block b;
        b.type = BlockType::CodeBlock;
        b.spans.push_back({ codeAccum, SpanStyle::Code, "" });
        b.srcBegin = fenceStart;
        b.srcEnd = rawMd_.size();
        fixSources(b, fenceStart);
        blocks_.push_back(std::move(b));
    }
}

void RichText::fixSources(Block& b, size_t from)
{
    size_t cursor = from;
    for (auto& sp: b.spans)
    {
        size_t at = rawMd_.find(sp.text, cursor);
        if (at == String::npos) at = cursor;
        sp.src = at;
        cursor = at + sp.text.size();
    }
}

// ── layout ───────────────────────────────────────────────────────────────────

static size_t richUtf8Len(const char* s)
{
    const unsigned char c = static_cast<unsigned char>(*s);
    if (c < 0x80) return 1;
    if ((c >> 5) == 6) return 2;
    if ((c >> 4) == 14) return 3;
    if ((c >> 3) == 30) return 4;
    return 1;
}

static size_t richNext(const String& tx, size_t i)
{
    const size_t n = i + richUtf8Len(tx.c_str() + i);
    return n < tx.size() ? n : tx.size();
}

float RichText::scaleOf(const Block& b) const
{
    switch (b.type)
    {
        case BlockType::Heading1: return 1.8f;
        case BlockType::Heading2: return 1.4f;
        case BlockType::Heading3: return 1.15f;
        default: return 1.0f;
    }
}

float RichText::lineHeightOf(const Block& b) const
{
    const auto& t = Theme::instance();
    switch (b.type)
    {
        case BlockType::Heading1: return t.fontSize * 1.8f + 8;
        case BlockType::Heading2: return t.fontSize * 1.4f + 6;
        case BlockType::Heading3: return t.fontSize * 1.15f + 4;
        case BlockType::ListItem: return t.fontSize + 4;
        case BlockType::CodeBlock: return t.fontSize * 1.1f;
        default: return t.fontSize + t.lineSpacing;
    }
}

float RichText::textW(const String& s, size_t c0, size_t c1, float scale) const
{
    if (c1 <= c0) return 0.0f;
    const size_t from = c0 < s.size() ? c0 : s.size();
    const size_t to = c1 < s.size() ? c1 : s.size();
    if (to <= from) return 0.0f;
    measure_.assign(s.data() + from, to - from);
    const float w = WidgetApp::instance().textWidth(measure_.c_str(), nullptr, scale);
    return w > 0.0f ? w : static_cast<float>(measure_.size()) * Theme::instance().fontSize * 0.6f * scale;
}

float RichText::viewWidth() const
{
    return rect_.w > 0.0f ? rect_.w : 300.0f;
}

void RichText::ensureLayout(float width) const
{
    const auto& t = Theme::instance();
    if (!layoutDirty_ && layoutW_ == width && layoutFont_ == t.fontSize) return;
    layoutDirty_ = false;
    layoutW_ = width;
    layoutFont_ = t.fontSize;
    lines_.clear();
    blockLay_.clear();

    const float availW = std::max(1.0f, width - t.padding * 2);
    float y = 0;
    for (int bi = 0; bi < static_cast<int>(blocks_.size()); ++bi)
    {
        const Block& b = blocks_[bi];
        const float lineH = lineHeightOf(b);
        const float scale = scaleOf(b);
        float gap = 4.0f;
        if (b.type == BlockType::Heading1) gap = 8;
        if (b.type == BlockType::Heading2) gap = 6;
        BlockLay bl;
        bl.y = y;
        bl.firstLine = static_cast<int>(lines_.size());

        if (b.type == BlockType::CodeBlock)
        {
            const String& code = b.spans.empty() ? String() : b.spans[0].text;
            size_t pos = 0;
            float maxW = 0;
            float cy = 4;
            for (;;)
            {
                size_t nl = code.find('\n', pos);
                const size_t end = nl == String::npos ? code.size() : nl;
                Line ln;
                ln.y = y + cy;
                ln.h = lineH;
                ln.block = bi;
                ln.indent = 4;
                const float w = textW(code, pos, end, 1.0f);
                maxW = std::max(maxW, w);
                if (end > pos) ln.pieces.push_back({ bi, 0, static_cast<int>(pos), static_cast<int>(end), 0.0f, w });
                lines_.push_back(std::move(ln));
                cy += lineH;
                if (nl == String::npos) break;
                pos = nl + 1;
            }
            bl.contentW = maxW;
            bl.h = cy + 4;
            bl.lastLine = static_cast<int>(lines_.size());
            blockLay_.push_back(bl);
            y += bl.h + 4;
            continue;
        }

        const float indent = b.type == BlockType::ListItem ? 14.0f : 0.0f;
        const float room = std::max(1.0f, availW - indent);
        float x = 0;
        Line cur;
        cur.y = y;
        cur.h = lineH;
        cur.block = bi;
        cur.indent = indent;
        auto flush = [&]()
        {
            lines_.push_back(std::move(cur));
            y += lineH;
            cur = Line();
            cur.y = y;
            cur.h = lineH;
            cur.block = bi;
            cur.indent = indent;
            x = 0;
        };
        auto put = [&](int si, size_t c0, size_t c1, float w)
        {
            if (!cur.pieces.empty())
            {
                Piece& last = cur.pieces[cur.pieces.size() - 1];
                if (last.span == si && last.c1 == static_cast<int>(c0))
                {
                    last.c1 = static_cast<int>(c1);
                    last.w += w;
                    x += w;
                    return;
                }
            }
            cur.pieces.push_back({ bi, si, static_cast<int>(c0), static_cast<int>(c1), x, w });
            x += w;
        };
        for (int si = 0; si < static_cast<int>(b.spans.size()); ++si)
        {
            const String& tx = b.spans[si].text;
            size_t i = 0;
            while (i < tx.size())
            {
                // a word and the spaces after it
                size_t j = i;
                while (j < tx.size() && tx[j] != ' ') j = richNext(tx, j);
                const size_t wordEnd = j;
                while (j < tx.size() && tx[j] == ' ') ++j;
                const float wordW = textW(tx, i, wordEnd, scale);
                const float fullW = j > wordEnd ? wordW + textW(tx, wordEnd, j, scale) : wordW;
                if (x > 0 && x + wordW > room) flush();
                if (wordW > room)
                {
                    // a word wider than the line breaks where the line ends
                    size_t k = i;
                    while (k < wordEnd)
                    {
                        size_t m = k;
                        float used = 0;
                        for (;;)
                        {
                            const size_t n = richNext(tx, m);
                            const float cw = textW(tx, m, n, scale);
                            if (m > k && x + used + cw > room) break;
                            used += cw;
                            m = n;
                            if (m >= wordEnd) break;
                        }
                        put(si, k, m, used);
                        k = m;
                        if (k < wordEnd) flush();
                    }
                    if (j > wordEnd) put(si, wordEnd, j, fullW - wordW);
                }
                else
                    put(si, i, j, fullW);
                i = j;
            }
        }
        flush();
        bl.h = y - bl.y;
        bl.lastLine = static_cast<int>(lines_.size());
        blockLay_.push_back(bl);
        y += gap;
    }
    contentH_ = y + t.padding * 2;
    if (blocks_.empty()) contentH_ = t.padding * 2;
}

float RichText::contentHeight() const
{
    ensureLayout(viewWidth());
    return contentH_;
}

Widget::Vec2f RichText::sizeHint() const
{
    return hint_.note(Vec2f{ viewWidth(), contentHeight() });
}

float RichText::maxScrollY() const
{
    return std::max(0.0f, contentHeight() - rect_.h);
}

void RichText::setScrollable(bool on)
{
    if (scrollable_ == on) return;
    scrollable_ = on;
    scrollY_ = 0;
    markDirty();
    invalidateLayout();
}

void RichText::setSelectable(bool on)
{
    selectable_ = on;
    acceptsFocus_ = on;
    if (!on) clearSelection();
}

// ── selection ────────────────────────────────────────────────────────────────

bool RichText::hasSelection() const
{
    return hasSel_ && !(anchor_ == caret_);
}

void RichText::clearSelection()
{
    if (!hasSel_) return;
    hasSel_ = false;
    markDirty();
}

void RichText::selectionRange(Pos& lo, Pos& hi) const
{
    lo = anchor_;
    hi = caret_;
    if (hi < lo)
    {
        const Pos t = lo;
        lo = hi;
        hi = t;
    }
}

void RichText::selectAll()
{
    if (blocks_.empty()) return;
    const int lb = static_cast<int>(blocks_.size()) - 1;
    const Block& last = blocks_[lb];
    const int ls = last.spans.empty() ? 0 : static_cast<int>(last.spans.size()) - 1;
    anchor_ = { 0, 0, 0 };
    caret_ = { lb, ls, last.spans.empty() ? 0 : static_cast<int>(last.spans[ls].text.size()) };
    hasSel_ = true;
    markDirty();
}

// x of the character `ch` of the span of piece `pieceIndex`, from the left of the content.
float RichText::xOf(const Line& ln, int pieceIndex, int ch) const
{
    const Piece& pc = ln.pieces[pieceIndex];
    const Block& b = blocks_[pc.block];
    const float scale = scaleOf(b);
    return pc.x + textW(b.spans[pc.span].text, pc.c0, static_cast<size_t>(std::max(pc.c0, std::min(ch, pc.c1))), scale);
}

RichText::Pos RichText::posAt(float lx, float ly) const
{
    Pos none;
    if (lines_.empty()) return none;
    const auto& t = Theme::instance();
    ly -= t.padding;
    lx -= t.padding;
    // the line: the last one that starts above the point, with its lines' share of the gap
    int li = 0;
    for (int i = 0; i < static_cast<int>(lines_.size()); ++i)
    {
        if (lines_[i].y <= ly) li = i;
        else break;
    }
    const Line& ln = lines_[li];
    // a line with no piece (an empty line of code) takes the position of the nearest piece before it
    if (ln.pieces.empty())
    {
        for (int i = li; i >= 0; --i)
            if (!lines_[i].pieces.empty())
            {
                const Piece& pc = lines_[i].pieces[lines_[i].pieces.size() - 1];
                return { pc.block, pc.span, pc.c1 };
            }
        return none;
    }
    const float scrollX = blockLay_[ln.block].scrollX;
    const float px = lx - ln.indent + (blocks_[ln.block].type == BlockType::CodeBlock ? scrollX : 0.0f);
    for (int pi = 0; pi < static_cast<int>(ln.pieces.size()); ++pi)
    {
        const Piece& pc = ln.pieces[pi];
        const bool lastPiece = pi + 1 == static_cast<int>(ln.pieces.size());
        if (px >= pc.x + pc.w && !lastPiece) continue;
        // the character boundary nearest to px
        const Block& b = blocks_[pc.block];
        const String& tx = b.spans[pc.span].text;
        const float scale = scaleOf(b);
        size_t c = static_cast<size_t>(pc.c0);
        float prev = pc.x;
        while (c < static_cast<size_t>(pc.c1))
        {
            const size_t n = richNext(tx, c);
            const float nx = pc.x + textW(tx, pc.c0, n, scale);
            if (px < (prev + nx) * 0.5f) break;
            prev = nx;
            c = n;
        }
        return { pc.block, pc.span, static_cast<int>(c) };
    }
    return none;
}

void RichText::selectWordAt(Pos p)
{
    const Block& b = blocks_[p.block];
    if (b.spans.empty()) return;
    const String& tx = b.spans[p.span].text;
    auto isWord = [&](size_t i) { const unsigned char c = static_cast<unsigned char>(tx[i]); return c >= 0x80 || std::isalnum(c) || c == '_'; };
    size_t a = static_cast<size_t>(p.ch), e = a;
    if (a < tx.size() && !isWord(a) && a > 0 && isWord(a - 1)) { --a; --e; }
    if (a < tx.size() && isWord(a))
    {
        while (a > 0 && isWord(a - 1)) --a;
        while (e < tx.size() && isWord(e)) ++e;
    }
    anchor_ = { p.block, p.span, static_cast<int>(a) };
    caret_ = { p.block, p.span, static_cast<int>(e) };
    hasSel_ = true;
}

// The place in rawMd_ of a position; `end` for the end of a selection (a mark that closes after the text is taken along).
size_t RichText::srcOf(Pos p, bool end) const
{
    const Block& b = blocks_[p.block];
    if (b.spans.empty()) return end ? b.srcEnd : b.srcBegin;
    const Span& sp = b.spans[p.span];
    const int len = static_cast<int>(sp.text.size());
    size_t at = sp.src + static_cast<size_t>(p.ch);
    if (!end)
    {
        if (p.span == 0 && p.ch == 0) return b.srcBegin;
        if (p.ch == 0)
        {
            switch (sp.style)
            {
                case SpanStyle::Bold: return at >= 2 ? at - 2 : at;
                case SpanStyle::Italic:
                case SpanStyle::Code:
                case SpanStyle::Link: return at >= 1 ? at - 1 : at;
                default: break;
            }
        }
        return at;
    }
    if (p.span + 1 == static_cast<int>(b.spans.size()) && p.ch == len) return b.srcEnd;
    if (p.ch == len)
    {
        switch (sp.style)
        {
            case SpanStyle::Bold: return std::min(at + 2, rawMd_.size());
            case SpanStyle::Italic:
            case SpanStyle::Code: return std::min(at + 1, rawMd_.size());
            case SpanStyle::Link:
            {
                const size_t close = rawMd_.find(')', at);
                return close == String::npos ? at : close + 1;
            }
            default: break;
        }
    }
    return at;
}

String RichText::selectedText() const
{
    if (!hasSelection()) return String();
    Pos lo, hi;
    selectionRange(lo, hi);
    const size_t a = srcOf(lo, false), z = srcOf(hi, true);
    if (z <= a || a > rawMd_.size()) return String();
    return rawMd_.substr(a, std::min(z, rawMd_.size()) - a);
}

void RichText::clipPlaceCursor(const MouseEvent& e)
{
    const Rect abs = absoluteRect();
    ensureLayout(abs.w);
    anchor_ = caret_ = posAt(e.x - abs.x, e.y - abs.y + (scrollable_ ? scrollY_ : 0.0f));
    hasSel_ = false;
    markDirty();
}

bool RichText::clipPointInSelection(const MouseEvent& e) const
{
    if (!hasSelection()) return false;
    const Rect abs = absoluteRect();
    ensureLayout(abs.w);
    const Pos at = posAt(e.x - abs.x, e.y - abs.y + (scrollable_ ? scrollY_ : 0.0f));
    Pos lo, hi;
    selectionRange(lo, hi);
    return !(at < lo) && !(hi < at);
}

// ── painting ─────────────────────────────────────────────────────────────────

void RichText::paint(PaintContext& ctx)
{
    if (!visible_) return;
    Rect abs = absoluteRect();
    if (ctx.isClipped(abs)) return;

    const auto& t = Theme::instance();
    ensureLayout(abs.w);
    if (!scrollable_) invalidateLayoutIfHintChanged(hint_);
    if (scrollable_) scrollY_ = std::max(0.0f, std::min(scrollY_, std::max(0.0f, contentH_ - abs.h)));

    ctx.fill.SetColor(t.panelColor);
    ctx.fill.Rectangle(abs.x, abs.y, abs.w, abs.h, true);

    ctx.pushClip(abs);
    linkRects_.clear();

    const float ox = abs.x + t.padding;
    const float oy = abs.y + t.padding - (scrollable_ ? scrollY_ : 0.0f);
    const float maxW = abs.w - t.padding * 2;
    Pos lo, hi;
    const bool sel = hasSelection();
    if (sel) selectionRange(lo, hi);

    for (int bi = 0; bi < static_cast<int>(blocks_.size()); ++bi)
    {
        const Block& b = blocks_[bi];
        const BlockLay& bl = blockLay_[bi];
        const float top = oy + bl.y;
        if (top > abs.y + abs.h || top + bl.h < abs.y) continue;
        const float scale = scaleOf(b);
        const bool code = b.type == BlockType::CodeBlock;
        if (code)
        {
            ctx.fill.SetColor(t.app.richCodeBg);
            ctx.fill.RoundedRectangle(ox - 4, top, maxW + 8, bl.h, 3, 4, true);
            ctx.pushClip(Rect{ ox, top, maxW, bl.h });
        }
        if (b.type == BlockType::ListItem && bl.firstLine < bl.lastLine)
        {
            ctx.fill.SetColor(t.textColor);
            ctx.fill.Circle(ox + 3, top + lines_[bl.firstLine].h * 0.5f, 2, true);
        }
        if (b.type == BlockType::Heading1 || b.type == BlockType::Heading2)
        {
            ctx.line.SetColor(t.borderColor);
            ctx.line.Line2D(ox, top + bl.h - 2, ox + maxW, top + bl.h - 2);
        }
        const float hx = code ? bl.scrollX : 0.0f;
        for (int li = bl.firstLine; li < bl.lastLine; ++li)
        {
            const Line& ln = lines_[li];
            const float ly = oy + ln.y;
            if (ly > abs.y + abs.h || ly + ln.h < abs.y) continue;
            const float asc = ctx.font.GetAscender() * scale;
            for (int pi = 0; pi < static_cast<int>(ln.pieces.size()); ++pi)
            {
                const Piece& pc = ln.pieces[pi];
                const Span& sp = b.spans[pc.span];
                const float px = ox + ln.indent + pc.x - hx;
                part_.assign(sp.text.data() + pc.c0, static_cast<size_t>(pc.c1 - pc.c0));
                if (sel)
                {
                    // the part of the piece inside the selection
                    int s0 = pc.c0, s1 = pc.c1;
                    const Pos a0 { pc.block, pc.span, pc.c0 }, a1 { pc.block, pc.span, pc.c1 };
                    if (lo < a1 && a0 < hi)
                    {
                        if (a0 < lo) s0 = lo.ch;
                        if (hi < a1) s1 = hi.ch;
                        if (s1 > s0)
                        {
                            const float x0 = px + textW(sp.text, pc.c0, s0, scale);
                            const float x1 = px + textW(sp.text, pc.c0, s1, scale);
                            ctx.fill.SetColor(t.selectionColor.r, t.selectionColor.g, t.selectionColor.b, t.selectionColor.a);
                            ctx.fill.Rectangle(x0, ly, x1 - x0, ln.h, true);
                        }
                    }
                }
                Color col = t.textColor;
                switch (sp.style)
                {
                    case SpanStyle::Bold: col = t.app.richBold; break;
                    case SpanStyle::Italic: col = t.app.richItalic; break;
                    case SpanStyle::Code:
                        col = t.app.richCode;
                        if (!code)
                        {
                            ctx.fill.SetColor(t.app.richCodeBg);
                            ctx.fill.RoundedRectangle(px - 2, ly + 1, pc.w + 4, ln.h - 2, 2, 4, true);
                        }
                        break;
                    case SpanStyle::Link:
                        col = t.app.richLink;
                        linkRects_.push_back({ px, ly, pc.w, ln.h, bi, pc.span });
                        ctx.line.SetColor(col);
                        ctx.line.Line2D(px, ly + asc + 2, px + pc.w, ly + asc + 2);
                        break;
                    default: break;
                }
                ctx.font.SetColor(col);
                ctx.font.scale = scale;
                ctx.font.Print(part_.c_str(), px, ly + asc);
                ctx.font.scale = 1.0f;
            }
        }
        if (code) ctx.popClip();
    }

    ctx.popClip();
    Widget::paint(ctx);
}

// ── input ────────────────────────────────────────────────────────────────────

void RichText::onMousePress(MouseEvent& e)
{
    for (const auto& lr: linkRects_)
    {
        if (e.x >= lr.x && e.x < lr.x + lr.w && e.y >= lr.y && e.y < lr.y + lr.h)
        {
            e.consumed = true;
            if (lr.block < 0 || lr.block >= static_cast<int>(blocks_.size()) || lr.span < 0 ||
                    lr.span >= static_cast<int>(blocks_[lr.block].spans.size()))
                return;
            const String url = blocks_[lr.block].spans[lr.span].url;
            linkClicked.emit(url);
            return;
        }
    }
    if (!selectable_) return;
    if (e.button != 0 && textclip::onMouse(*this, e)) return;
    if (e.button != 0) return;
    const Rect abs = absoluteRect();
    ensureLayout(abs.w);
    const Pos at = posAt(e.x - abs.x, e.y - abs.y + (scrollable_ ? scrollY_ : 0.0f));
    if (blocks_.empty()) return;
    anchor_ = caret_ = at;
    hasSel_ = true;
    if (e.clickCount == 2) selectWordAt(at);
    else if (e.clickCount >= 3)
    {
        const Block& b = blocks_[at.block];
        anchor_ = { at.block, 0, 0 };
        const int ls = b.spans.empty() ? 0 : static_cast<int>(b.spans.size()) - 1;
        caret_ = { at.block, ls, b.spans.empty() ? 0 : static_cast<int>(b.spans[ls].text.size()) };
    }
    dragging_ = e.clickCount == 1;
    markDirty();
    e.consumed = true;
}

void RichText::onMouseMove(MouseEvent& e)
{
    if (dragging_)
    {
        const Rect abs = absoluteRect();
        ensureLayout(abs.w);
        caret_ = posAt(e.x - abs.x, e.y - abs.y + (scrollable_ ? scrollY_ : 0.0f));
        markDirty();
        e.consumed = true;
        return;
    }
    int prev = hoveredLink_;
    hoveredLink_ = -1;
    for (int i = 0; i < static_cast<int>(linkRects_.size()); ++i)
    {
        auto& lr = linkRects_[i];
        if (e.x >= lr.x && e.x < lr.x + lr.w && e.y >= lr.y && e.y < lr.y + lr.h)
        {
            hoveredLink_ = i;
            break;
        }
    }
    if (hoveredLink_ != prev) markDirty();
}

void RichText::onMouseRelease(MouseEvent& e)
{
    if (!dragging_) return;
    dragging_ = false;
    e.consumed = true;
    textclip::publishSelection(*this);
}

void RichText::onMouseLeave()
{
    if (hoveredLink_ >= 0)
    {
        hoveredLink_ = -1;
        markDirty();
    }
    Widget::onMouseLeave();
}

void RichText::onKeyPress(KeyEvent& e)
{
    if (!selectable_) return;
    if (textclip::onKey(*this, e)) return;
    Widget::onKeyPress(e);
}

void RichText::onMouseScroll(MouseEvent& e)
{
    ensureLayout(rect_.w);
    // sideways (or Shift): the code block under the mouse, when it is wider than the room
    const float horizontal = (e.scrollX != 0.0f) ? e.scrollX : (e.shift ? e.scrollY : 0.0f);
    if (horizontal != 0.0f)
    {
        const Rect abs = absoluteRect();
        const float ly = e.y - abs.y + (scrollable_ ? scrollY_ : 0.0f) - Theme::instance().padding;
        for (int bi = 0; bi < static_cast<int>(blocks_.size()); ++bi)
        {
            BlockLay& bl = blockLay_[bi];
            if (blocks_[bi].type != BlockType::CodeBlock || ly < bl.y || ly > bl.y + bl.h) continue;
            const float more = bl.contentW + 8 - (abs.w - Theme::instance().padding * 2);
            if (more <= 0) break;
            bl.scrollX = std::max(0.0f, std::min(bl.scrollX - horizontal * 30, more));
            markDirty();
            e.consumed = true;
            return;
        }
    }
    if (!scrollable_) return;
    scrollY_ -= e.scrollY * 30;
    scrollY_ = std::max(0.0f, std::min(scrollY_, maxScrollY()));
    markDirty();
    e.consumed = true;
}

// ═════════════════════════════════════════════════════════════════════════════
//  Viewport3D
// ═════════════════════════════════════════════════════════════════════════════

Viewport3D::Viewport3D()
{
    acceptsFocus_ = true;
}

void Viewport3D::setTexture(ig::retained::TextureHandle tex, int w, int h)
{
    tex_ = tex;
    texW_ = w;
    texH_ = h;
    markDirty();
}

void Viewport3D::setOrbit(float y, float p)
{
    yaw_ = y;
    pitch_ = p;
    markDirty();
}

Widget::Vec2f Viewport3D::sizeHint() const
{
    return { 400, 300 };
}

void Viewport3D::paint(PaintContext& ctx)
{
    if (!visible_) return;
    Rect abs = absoluteRect();
    if (ctx.isClipped(abs)) return;

    // Detect resize
    int w = static_cast<int>(abs.w);
    int h = static_cast<int>(abs.h);
    if (w != lastW_ || h != lastH_)
    {
        lastW_ = w;
        lastH_ = h;
        onResize.emit(w, h);
    }

    if (tex_)
    {
        // Draw the FBO texture filling the widget area
        const Rect uv = flipY_ ? Rect(0.0f, 1.0f, 1.0f, -1.0f) : Rect(0.0f, 0.0f, 1.0f, 1.0f);
        ctx.drawImage(tex_, abs, uv);
    }
    else
    {
        // No texture → dark background with grid hint
        ctx.fill.SetColor(Color(20, 20, 22, 255));
        ctx.fill.Rectangle(abs.x, abs.y, abs.w, abs.h, true);

        // Grid pattern
        ctx.line.SetColor(Color(40, 40, 44, 255));
        float step = 32.0f;
        for (float gx = abs.x; gx < abs.x + abs.w; gx += step)
            ctx.line.Line2D(gx, abs.y, gx, abs.y + abs.h);
        for (float gy = abs.y; gy < abs.y + abs.h; gy += step)
            ctx.line.Line2D(abs.x, gy, abs.x + abs.w, gy);

        // Center label
        const char* msg = "No render target";
        float tw = ctx.font.GetTextWidth(msg);
        float asc = ctx.font.GetAscender();
        ctx.font.SetColor(Color(100, 100, 105, 255));
        ctx.font.Print(msg, abs.x + (abs.w - tw) * 0.5f, abs.y + (abs.h + asc) * 0.5f);
    }

    // Border
    ctx.line.SetColor(Color(60, 60, 65, 255));
    ctx.line.Rectangle(abs.x, abs.y, abs.w, abs.h, false);

    Widget::paint(ctx);
}

void Viewport3D::onMousePress(MouseEvent& e)
{
    if (e.button == 1 || (e.button == 0 && e.alt))
    {
        // Middle button or Alt+Left → orbit
        dragMode_ = DragMode::Orbit;
        dragStartX_ = e.x;
        dragStartY_ = e.y;
        dragYaw_ = yaw_;
        dragPitch_ = pitch_;
        e.consumed = true;
    }
    else if (e.button == 2 || (e.button == 0 && e.shift))
    {
        // Right button or Shift+Left → pan
        dragMode_ = DragMode::Pan;
        dragStartX_ = e.x;
        dragStartY_ = e.y;
        e.consumed = true;
    }
}

void Viewport3D::onMouseRelease(MouseEvent& e)
{
    if (dragMode_ != DragMode::None)
    {
        dragMode_ = DragMode::None;
        e.consumed = true;
    }
}

void Viewport3D::onMouseMove(MouseEvent& e)
{
    if (dragMode_ == DragMode::Orbit)
    {
        float dx = e.x - dragStartX_;
        float dy = e.y - dragStartY_;
        yaw_ = dragYaw_ + dx * orbitSpeed_;
        pitch_ = dragPitch_ + dy * orbitSpeed_;
        pitch_ = std::max(-89.0f, std::min(89.0f, pitch_));
        markDirty();
        e.consumed = true;
        onOrbit.emit(yaw_, pitch_); // (last: a handler may take the viewport out of the tree)
    }
    else if (dragMode_ == DragMode::Pan)
    {
        float dx = e.x - dragStartX_;
        float dy = e.y - dragStartY_;
        dragStartX_ = e.x;
        dragStartY_ = e.y;
        markDirty();
        e.consumed = true;
        onPan.emit(dx * panSpeed_, dy * panSpeed_);
    }
}

void Viewport3D::onMouseScroll(MouseEvent& e)
{
    if (e.scrollY != 0.0f)
    {
        markDirty();
        e.consumed = true;
        onZoom.emit(e.scrollY * zoomSpeed_);
    }
}
