#include "TreePropertyColorWidgets.hpp"
#include "AppWidgets.hpp"
#include "EditText.hpp"
#include "ScrollWidgets.hpp"
#include "SpinSlider.hpp"
#include "TextInputWidgets.hpp"
#include "TextMatch.hpp"
#include "Theme.hpp"
#include "Utf8.hpp"
#include "WidgetApp.hpp"
#include "pch.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>

using ig::retained::clamp;

namespace
{
// Space between a text and the edge of its room, at the right
const float kTextPad = 4.0f;
const float kActionWidth = 22.0f;
// The memos of a row (PropertyGrid::memos_): the name, then the texts of the value (up to four, the
// components of a vector)
const size_t kName = 0;
const size_t kValue = 1;
const size_t kMemosPerRow = 5;

// Inside the range, except past an end that the row's slider lets a value through.
template <typename T> T held(T value, T minimum, T maximum, const SpinSlider* spin)
{
    if (spin && spin->greaterAllowed() && value > maximum) return value;
    if (spin && spin->lesserAllowed() && value < minimum) return value;
    return ig::retained::clamp(value, minimum, maximum);
}
// The room of the reset button of a row, at the right of the name
const float kResetW = 20.0f;
} // namespace
// ─────────────────────────────────────────────────────────────────────────────
//  PropPopup_ — what a PropertyGrid opens for a row: the grid and the popup know
//  of each other until one of them goes, or the rows do
// ─────────────────────────────────────────────────────────────────────────────
namespace ig
{
namespace retained
{
class PropPopup_ : public Widget
{
public:
    PropPopup_(PropertyGrid* grid, int row)
            : grid_(grid),
              row_(row)
    {
        release(grid);
        grid->popup_ = this;
    }
    ~PropPopup_() override
    {
        if (grid_) grid_->popup_ = nullptr;
    }
    static void release(PropertyGrid* grid)
    {
        if (grid->popup_) static_cast<PropPopup_*>(grid->popup_)->grid_ = nullptr;
        grid->popup_ = nullptr;
    }

protected:
    // After the callback of the row: tells the grid, unless the callback took it (or its rows) away.
    void changed(uint32_t seen)
    {
        WidgetApp& app = WidgetApp::instance();
        if (!grid_ || app.hasGone(grid_, seen)) return;
        grid_->markDirty();
        grid_->propertyChanged.emit(row_);
    }

    PropertyGrid* grid_;
    int row_;
};
} // namespace retained
} // namespace ig

// ─────────────────────────────────────────────────────────────────────────────
//  ColorPickerPopup_ — popup wrapper for PropertyGrid color editing
// ─────────────────────────────────────────────────────────────────────────────
class ColorPickerPopup_ : public PropPopup_
{
public:
    ColorPickerPopup_(PropertyGrid* grid, int row)
            : PropPopup_(grid, row)
    {
        acceptsFocus_ = true;
        picker_ = new ColorPicker();
        picker_->setShowAlpha(true);
        picker_->setColor(grid->propData<PropertyGrid::PropColor>(row).value);

        picker_->colorChanged.connect(
                [this](const Color& c)
                {
                    if (grid_ && row_ >= 0 && row_ < static_cast<int>(grid_->rows_.size()))
                    {
                        auto& d = grid_->propData<PropertyGrid::PropColor>(row_);
                        d.value = c;
                        const uint32_t seen = WidgetApp::instance().deletions();
                        if (d.onChange) d.onChange(c);
                        changed(seen);
                    }
                });
    }

    ~ColorPickerPopup_() override
    {
        delete picker_;
    }

    void syncPickerRect()
    {
        Rect r = rect_;
        float pad = 6.0f;
        Rect pr{ r.x + pad, r.y + pad, r.w - pad * 2, r.h - pad * 2 };
        if (pr.x != picker_->rect().x || pr.y != picker_->rect().y || pr.w != picker_->rect().w ||
                pr.h != picker_->rect().h)
            picker_->setRect(pr);
    }

    void paint(PaintContext& ctx) override
    {
        Rect abs = absoluteRect();
        const auto& t = Theme::instance();

        ctx.fill.SetColor(0, 0, 0, 60);
        ctx.fillRect(abs.x + 3, abs.y + 3, abs.w, abs.h);

        ctx.fill.SetColor(t.panelColor.r, t.panelColor.g, t.panelColor.b, 250);
        ctx.fillRoundedRect(abs.x, abs.y, abs.w, abs.h, t.borderRadius, 6);
        ctx.line.SetColor(t.inputBorderHover.r, t.inputBorderHover.g, t.inputBorderHover.b, 200);
        ctx.lineRoundedRect(abs.x, abs.y, abs.w, abs.h, t.borderRadius, 6);

        syncPickerRect();
        picker_->paint(ctx);
    }

    void onMousePress(MouseEvent& e) override
    {
        syncPickerRect();
        Rect abs = absoluteRect();
        if (abs.contains(e.x, e.y))
        {
            picker_->onMousePress(e);
            e.consumed = true;
        }
    }

    void onMouseRelease(MouseEvent& e) override
    {
        syncPickerRect();
        picker_->onMouseRelease(e);
    }

    void onMouseMove(MouseEvent& e) override
    {
        syncPickerRect();
        picker_->onMouseMove(e);
    }

    void onMouseScroll(MouseEvent& e) override { picker_->onMouseScroll(e); }
    void onKeyPress(KeyEvent& e) override { picker_->onKeyPress(e); }

    bool popupContains(float x, float y) const override
    {
        return absoluteRect().contains(x, y);
    }

private:
    ColorPicker* picker_;
};

// ─────────────────────────────────────────────────────────────────────────────
//  PropComboPopup_ — dropdown list for PropertyGrid combo properties
// ─────────────────────────────────────────────────────────────────────────────
class PropComboPopup_ : public PropPopup_
{
public:
    PropComboPopup_(PropertyGrid* grid, int row)
            : PropPopup_(grid, row)
    {
        acceptsFocus_ = true;
        auto& d = grid->propData<PropertyGrid::PropCombo>(row);
        items_ = d.options;
        selected_ = d.index;
    }

    void paint(PaintContext& ctx) override
    {
        Rect abs = absoluteRect();
        const auto& t = Theme::instance();

        ctx.fill.SetColor(t.panelColor.r, t.panelColor.g, t.panelColor.b, 250);
        ctx.fillRoundedRect(abs.x, abs.y, abs.w, abs.h, t.borderRadius, 6);
        ctx.line.SetColor(t.inputBorderHover.r, t.inputBorderHover.g, t.inputBorderHover.b, 200);
        ctx.lineRoundedRect(abs.x, abs.y, abs.w, abs.h, t.borderRadius, 6);

        ctx.pushClip(abs);
        float rowH = 22.0f;
        int n = static_cast<int>(items_.size());
        ctx.font.SetFontSize(t.fontSize);
        ctx.font.SetBatch(&ctx.text);

        for (int i = 0; i < n; ++i)
        {
            float ry = abs.y + i * rowH - scroll_;
            if (ry + rowH < abs.y || ry > abs.y + abs.h) continue;
            bool isHov = (i == hovered_);
            bool isSel = (i == selected_);

            if (isHov || isSel)
            {
                Color c = isSel ? t.selectionColor
                                : Color(t.buttonHover.r, t.buttonHover.g, t.buttonHover.b, 120);
                ctx.fill.SetColor(c.r, c.g, c.b, c.a);
                ctx.fillRect(abs.x + 1, ry, abs.w - 2, rowH);
            }

            ctx.font.SetColor(isHov ? t.selectionText : t.textColor);
            ctx.font.Print(items_[i].c_str(), abs.x + 6,
                    ry + (rowH - t.fontSize) * 0.5f + ctx.font.GetAscender());
        }
        ctx.popClip();
    }

    void onMousePress(MouseEvent& e) override
    {
        Rect abs = absoluteRect();
        if (!abs.contains(e.x, e.y)) return;
        e.consumed = true;

        choose(static_cast<int>((e.y - abs.y + scroll_) / 22.0f));
    }

    void onKeyPress(KeyEvent& e) override
    {
        if (e.key == Key::Return || e.key == Key::KPEnter || e.key == Key::Space)
        {
            e.consumed = true;
            choose(selected_);
            return;
        }
        if (e.key != Key::Up && e.key != Key::Down && e.key != Key::Home && e.key != Key::End &&
                e.key != Key::PageUp && e.key != Key::PageDown) return;
        const int next = listKeyTarget(e.key, selected_, static_cast<int>(items_.size()), static_cast<int>(rect_.h / 22.0f));
        e.consumed = true;
        if (selected_ != next)
        {
            selected_ = next;
            hovered_ = -1;
            revealSelected();
            markDirty();
        }
    }

    void choose(int idx)
    {
        if (idx >= 0 && idx < static_cast<int>(items_.size()))
        {
            if (grid_ && row_ >= 0 && row_ < static_cast<int>(grid_->rows_.size()))
            {
                auto& d = grid_->propData<PropertyGrid::PropCombo>(row_);
                d.index = idx;
                const uint32_t seen = WidgetApp::instance().deletions();
                if (d.onChange) d.onChange(idx);
                changed(seen);
            }
        }
        // (a handler may have opened another popup: that one stays)
        if (WidgetApp::instance().popup() == this) WidgetApp::instance().closePopup();
    }

    void onMouseMove(MouseEvent& e) override
    {
        Rect abs = absoluteRect();
        float rowH = 22.0f;
        int idx = static_cast<int>((e.y - abs.y + scroll_) / rowH);
        if (idx < 0 || idx >= static_cast<int>(items_.size())) idx = -1;
        if (idx != hovered_)
        {
            hovered_ = idx;
            markDirty();
        }
    }

    void onMouseLeave() override
    {
        if (hovered_ != -1)
        {
            hovered_ = -1;
            markDirty();
        }
    }

    void onMouseScroll(MouseEvent& e) override
    {
        setScroll(scroll_ - e.scrollY * 22.0f * 3.0f);
        e.consumed = true;
    }

    // Scrolls so the selected item sits inside the list (call after setRect).
    void revealSelected()
    {
        const float rowH = 22.0f;
        setScroll(selected_ * rowH - (rect_.h - rowH) * 0.5f);
    }

    bool popupContains(float x, float y) const override
    {
        return absoluteRect().contains(x, y);
    }

private:
    ct::Vector<String> items_;
    int selected_ = -1;
    int hovered_ = -1;
    float scroll_ = 0.0f;

    void setScroll(float value)
    {
        const float maxScroll = static_cast<float>(items_.size()) * 22.0f + 2.0f - rect_.h;
        if (value > maxScroll) value = maxScroll;
        if (value < 0.0f) value = 0.0f;
        if (value != scroll_)
        {
            scroll_ = value;
            markDirty();
        }
    }
};

// ═════════════════════════════════════════════════════════════════════════════
//  TreeNode
// ═════════════════════════════════════════════════════════════════════════════

unsigned int TreeNode::sRevision_ = 0;

TreeNode::TreeNode(const String& text)
        : text_(text)
{
}

TreeNode::~TreeNode()
{
    for (auto* c: children_) delete c;
    if (view_) view_->forgetNode(this);
    if (outliner_) outliner_->forgetNode(this);
}

void TreeNode::tellOutliner()
{
    if (outliner_) outliner_->markDirty();
}

// What a node shows changed (not its place in the tree): the view that shows it paints again.
void TreeNode::setText(const String& text)
{
    if (text_ == text) return;
    text_ = text;
    textW_ = -1.0f;
    if (outliner_) outliner_->nodeTextChanged();
    if (!view_) return;
    if (!view_->filter_.empty()) view_->flatDirty_ = true;
    view_->markDirty();
}

void TreeNode::setDimmed(bool dim)
{
    if (dimmed_ == dim) return;
    dimmed_ = dim;
    if (view_) view_->markDirty();
}

void TreeNode::setIconColor(const Color& color)
{
    if (iconColor_.r == color.r && iconColor_.g == color.g && iconColor_.b == color.b && iconColor_.a == color.a) return;
    iconColor_ = color;
    if (view_) view_->markDirty();
    tellOutliner();
}

void TreeNode::clearIconColor()
{
    setIconColor(Color(0, 0, 0, 0));
}

void TreeNode::setTextColor(const Color& color)
{
    if (textColor_.r == color.r && textColor_.g == color.g && textColor_.b == color.b && textColor_.a == color.a) return;
    textColor_ = color;
    if (view_) view_->markDirty();
}

void TreeNode::setSecondaryText(const String& text)
{
    if (secondary_ == text) return;
    secondary_ = text;
    if (view_) view_->markDirty();
}

TreeNode* TreeNode::addChild(const String& text)
{
    auto* n = new TreeNode(text);
    n->parent_ = this;
    n->view_ = view_;
    n->outliner_ = outliner_;
    children_.push_back(n);
    bumpRevision();
    tellOutliner();
    return n;
}

void TreeNode::removeChild(int index)
{
    if (index < 0 || index >= static_cast<int>(children_.size())) return;
    delete children_[index];
    children_.erase(children_.begin() + index);
    bumpRevision();
    if (view_) view_->reportLostSelection();
    if (outliner_) outliner_->reportLostSelection(); // (last)
}

void TreeNode::clear()
{
    for (auto* c: children_) delete c;
    children_.clear();
    bumpRevision();
    if (view_) view_->reportLostSelection();
    if (outliner_) outliner_->reportLostSelection(); // (last)
}

int TreeNode::addToggle(IconId iconOn, IconId iconOff, bool on, const String& tipOn,
        const String& tipOff, const Color& color)
{
    Toggle toggle;
    toggle.iconOn = iconOn;
    toggle.iconOff = iconOff;
    toggle.on = on;
    toggle.tipOn = tipOn;
    toggle.tipOff = tipOff;
    toggle.color = color;
    toggles_.push_back(toggle);
    if (view_) view_->markDirty();
    return static_cast<int>(toggles_.size()) - 1;
}

void TreeNode::setToggleColor(int index, const Color& color)
{
    if (index < 0 || index >= toggleCount()) return;
    Color& have = toggles_[index].color;
    if (have.r == color.r && have.g == color.g && have.b == color.b && have.a == color.a) return;
    have = color;
    if (view_) view_->markDirty();
}

void TreeNode::setToggleState(int index, bool on)
{
    if (index < 0 || index >= toggleCount() || toggles_[index].on == on) return;
    toggles_[index].on = on;
    if (view_) view_->markDirty();
}

void TreeNode::setIcon(const String& name)
{
    iconStr_ = name;
    if (name == "folder") iconId_ = IconId::Folder;
    else if (name == "folder_open")
        iconId_ = IconId::FolderOpen;
    else if (name == "file")
        iconId_ = IconId::File;
    else if (name == "file_code")
        iconId_ = IconId::FileCode;
    else if (name == "book")
        iconId_ = IconId::Book;
    else if (name == "gear")
        iconId_ = IconId::Gear;
    else if (name == "star")
        iconId_ = IconId::Star;
    else if (name == "heart")
        iconId_ = IconId::Heart;
    else if (name == "search")
        iconId_ = IconId::Search;
    else if (name == "plus")
        iconId_ = IconId::Plus;
    else if (name == "minus")
        iconId_ = IconId::Minus;
    else if (name == "check")
        iconId_ = IconId::Check;
    else if (name == "cross")
        iconId_ = IconId::Cross;
    else if (name == "arrow_right")
        iconId_ = IconId::ArrowRight;
    else if (name == "arrow_down")
        iconId_ = IconId::ArrowDown;
    else if (name == "arrow_up")
        iconId_ = IconId::ArrowUp;
    else if (name == "arrow_left")
        iconId_ = IconId::ArrowLeft;
    else if (name == "eye")
        iconId_ = IconId::Eye;
    else if (name == "eye_off")
        iconId_ = IconId::EyeOff;
    else if (name == "lock")
        iconId_ = IconId::Lock;
    else if (name == "unlock")
        iconId_ = IconId::Unlock;
    else if (name == "refresh")
        iconId_ = IconId::Refresh;
    else if (name == "trash")
        iconId_ = IconId::Trash;
    else if (name == "edit")
        iconId_ = IconId::Edit;
    else if (name == "home")
        iconId_ = IconId::Home;
    else if (name == "user")
        iconId_ = IconId::User;
    else if (name == "warning")
        iconId_ = IconId::Warning;
    else if (name == "info")
        iconId_ = IconId::Info;
    else if (name == "error")
        iconId_ = IconId::Error;
    else
        iconId_ = IconId::None;
    tellOutliner();
}

// ═════════════════════════════════════════════════════════════════════════════
//  TreeView
// ═════════════════════════════════════════════════════════════════════════════

// The field that renames a node in its row. Every key it gets is its own, so typing a name never reaches the shortcuts behind it.
class TreeView::RenameInput : public TextInput
{
public:
    explicit RenameInput(TreeView* owner)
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
        owner_->finishRename(true, false); // (last: a handler may take the tree out of the tree)
    }

private:
    TreeView* owner_;
};

TreeView::TreeView()
{
    acceptsFocus_ = true;
}
TreeView::~TreeView()
{
    renaming_ = nullptr;
    renameInput_ = nullptr; // (a child: it goes with the widget)
    detachModel();
    clear();
}

void TreeView::detachModel()
{
    if (model_) model_->disconnect(modelSlots_);
    model_ = nullptr;
}

void TreeView::setModel(TreeModel* model)
{
    if (model_ == model) return;
    detachModel();
    clear();
    model_ = model;
    if (!model_) return;

    modelSlots_.changed = model_->modelChanged.connect([this](const AbstractItemModel::Change& change)
    {
        if (change.kind == AbstractItemModel::Change::Data)
        {
            auto* source = model_->nodeFromIndex(change.cell);
            auto* node = modelNodes_.find(model_->itemId(change.cell));
            if (node) updateModelNode(*node, source);
            flatDirty_ = true;
            markDirty();
            return;
        }
        if (change.kind == AbstractItemModel::Change::Reset) clear();
        syncModel();
    });
    modelSlots_.destroyed = model_->destroyed.connect([this]
    {
        model_ = nullptr;
        modelSlots_ = AbstractItemModel::Connections();
        clear();
    });
    syncModel();
}

TreeNode* TreeView::syncNode(TreeModel::Node* source, TreeNode* parent)
{
    const auto id = model_->itemId(ModelIndex(0, 0, source));
    auto* existing = modelNodes_.find(id);
    auto* node = existing ? *existing : new TreeNode(String());
    modelNodes_[id] = node;
    node->view_ = this;
    node->parent_ = parent;
    node->modelId_ = id;
    node->inModel_ = true;
    updateModelNode(node, source);
    node->children_.clear();
    for (auto* child : source->children) node->children_.push_back(syncNode(child, node));
    return node;
}

void TreeView::updateModelNode(TreeNode* node, const TreeModel::Node* source)
{
    node->setText(source->cells.empty() ? String() : source->cells[0]);
    if (node->iconStr_ != source->iconName) node->setIcon(source->iconName);
    if (node->modelExpanded_ != source->expanded)
    {
        node->expanded_ = source->expanded;
        node->modelExpanded_ = source->expanded;
    }
}

void TreeView::syncModel()
{
    ct::Vector<TreeNode*> previous = roots_;
    for (size_t i = 0; i < previous.size(); ++i)
    {
        auto* node = previous[i];
        node->inModel_ = false;
        for (auto* child : node->children_) previous.push_back(child);
    }

    roots_.clear();
    for (auto* root : model_->roots()) roots_.push_back(syncNode(root, nullptr));

    for (auto* node : previous)
    {
        if (node->inModel_) continue;
        node->children_.clear();
        delete node;
    }
    flatDirty_ = true;
    markDirty();
    reportLostSelection();
}

TreeNode* TreeView::addRoot(const String& text)
{
    auto* n = new TreeNode(text);
    n->view_ = this;
    roots_.push_back(n);
    flatDirty_ = true;
    markDirty();
    return n;
}

void TreeView::clear()
{
    endDrag();
    for (auto* r: roots_) delete r;
    roots_.clear();
    modelNodes_.clear();
    selected_ = nullptr;
    extra_.clear();
    lead_ = nullptr;
    selectionLost_ = false;
    scrollOffset_ = 0;
    flatDirty_ = true;
    markDirty();
    refocusAfterRename();
}

void TreeView::setSelectedNode(TreeNode* n)
{
    if (!extra_.empty())
    {
        extra_.clear();
        markDirty();
    }
    if (selected_ != n)
    {
        selected_ = n;
        lead_ = nullptr;
        markDirty();
        selectionChanged.emit(n); // (last: a handler may take the tree out of the tree, see WidgetApp::hasGone)
    }
}

void TreeView::forgetNode(TreeNode* n)
{
    if (n->modelId_) modelNodes_.erase(n->modelId_);
    if (dragNode_ == n || dragCandidate_ == n || dropSpot_.target == n) endDrag();
    if (lead_ == n) lead_ = nullptr;
    if (renaming_ == n)
    {
        renaming_ = nullptr;
        if (renameInput_) renameInput_->setVisible(false);
    }
    for (int i = static_cast<int>(extra_.size()) - 1; i >= 0; --i)
        if (extra_[i] == n) extra_.erase(extra_.begin() + i);
    if (selected_ != n) return;
    selected_ = nullptr;
    selectionLost_ = true;
    markDirty();
}

bool TreeView::isNodeSelected(const TreeNode* n) const
{
    if (n && n == selected_) return true;
    for (const TreeNode* e: extra_)
        if (e == n) return true;
    return false;
}

void TreeView::selectedNodes(ct::Vector<TreeNode*>& out) const
{
    out.clear();
    if (selected_) out.push_back(selected_);
    for (TreeNode* e: extra_) out.push_back(e);
}

void TreeView::setExtraSelection(const ct::Vector<TreeNode*>& nodes)
{
    extra_.clear();
    for (TreeNode* n: nodes)
        if (n && n != selected_ && !isNodeSelected(n)) extra_.push_back(n);
    markDirty();
}

void TreeView::reportLostSelection()
{
    // Told once the node that held the selection is out of the tree, not from
    // inside its destructor, so a handler sees a whole tree.
    WidgetApp& app = WidgetApp::instance();
    const uint32_t seen = app.deletions();
    refocusAfterRename();
    if (app.hasGone(this, seen) || !selectionLost_) return;
    selectionLost_ = false;
    selectionChanged.emit(nullptr);
}

Widget::Vec2f TreeView::sizeHint() const
{
    return { 200.f, 200.f };
}

void TreeView::rebuildFlat()
{
    // A node added or removed behind the view's back leaves the cached rows
    // pointing at nodes that are gone (or missing ones that exist): the shared
    // revision counter says when the tree changed at all.
    if (!flatDirty_ && revisionSeen_ == TreeNode::revision()) return;
    flatRows_.clear();
    matches_ = 0;
    if (filter_.empty())
        for (auto* r: roots_) flattenNode(r, 0);
    else
        for (auto* r: roots_) flattenMatches(r, 0);
    revisionSeen_ = TreeNode::revision();
    flatDirty_ = false;
    // (rows that went away may leave it scrolled past the last one)
    scrollOffset_ = clamp(scrollOffset_, 0.f, maxScroll());
}

void TreeView::flattenNode(TreeNode* n, int depth)
{
    flatRows_.push_back({ n, depth, n->isExpanded(), true });
    if (n->isExpanded())
        for (auto* c: n->children()) flattenNode(c, depth + 1);
}

// The rows of a branch the filter leaves; whether there is any.
bool TreeView::flattenMatches(TreeNode* n, int depth)
{
    const size_t at = flatRows_.size();
    const bool match = containsIgnoringCase(n->text(), filter_);
    if (match) ++matches_;
    flatRows_.push_back({ n, depth, false, match });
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

void TreeView::setFilter(const String& text)
{
    if (text == filter_) return;
    cancelRename();
    filter_ = text;
    flatDirty_ = true;
    markDirty();
    rebuildFlat();
    scrollOffset_ = 0.f;
    const int row = rowOf(selected_);
    if (row >= 0) scrollToRow(row);
}

int TreeView::filterMatchCount()
{
    rebuildFlat();
    return matches_;
}

void TreeView::reveal(TreeNode* node)
{
    if (!node) return;
    for (TreeNode* p = node->parent(); p; p = p->parent())
        if (!p->isExpanded()) p->setExpanded(true);
    scrollTo(node);
}

void TreeView::setAllExpanded(bool on)
{
    ct::Vector<TreeNode*> stack;
    for (auto* r: roots_) stack.push_back(r);
    while (!stack.empty())
    {
        TreeNode* n = stack.back();
        stack.pop_back();
        if (!n->hasChildren()) continue;
        n->expanded_ = on;
        for (auto* c: n->children_) stack.push_back(c);
    }
    flatDirty_ = true;
    markDirty();
    rebuildFlat();
    scrollOffset_ = clamp(scrollOffset_, 0.f, maxScroll());
}

void TreeView::expandAll()
{
    setAllExpanded(true);
}

void TreeView::collapseAll()
{
    setAllExpanded(false);
}

// Where the text of a row begins, from the left of the widget: after the arrow and the icon, as paint draws it.
float TreeView::labelX(const FlatRow& row) const
{
    const float x = 4.f + row.depth * indent_ + 11.f;
    return row.node->iconId() != IconId::None ? x + Theme::instance().fontSize + 3.f : x;
}

bool TreeView::beginRename(TreeNode* node)
{
    if (!node || !isEnabledInTree()) return false;
    WidgetApp& app = WidgetApp::instance();
    const uint32_t seen = app.deletions();
    if (renaming_) finishRename(true, false);
    if (app.hasGone(this, seen)) return false;
    rebuildFlat();
    const int row = rowOf(node); // (also what says that the handler of the last rename left the node alive)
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

void TreeView::cancelRename()
{
    finishRename(false, true);
}

void TreeView::finishRename(bool keep, bool refocus)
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
    const auto id = node->modelId_;
    if (model_ && id)
    {
        // The model tells its views, this one too.
        if (!model_->setData(model_->indexForId(id), text)) return;
        if (app.hasGone(this, seen)) return;
        auto* still = modelNodes_.find(id);
        if (!still || *still != node) return;
    }
    else
        node->setText(text);
    nodeRenamed.emit(node, before); // (last)
}

// The keys go back to the tree when the field that had them closed.
void TreeView::refocusAfterRename()
{
    if (renaming_ || !renameInput_) return;
    WidgetApp& app = WidgetApp::instance();
    if (app.focused() == renameInput_) app.setFocused(this);
}

// The field over the text of its row, which moves with the scroll.
void TreeView::placeRename()
{
    const int row = rowOf(renaming_);
    if (row < 0) return;
    Rect track, thumb;
    const float right = rect_.w - (scrollbar(track, thumb) ? barW_ + 2.f : 2.f);
    const float x = fmaxf(0.f, fminf(labelX(flatRows_[row]) - 4.f, right - 60.f));
    renameInput_->setRect({ x, row * rowHeight_ - scrollOffset_ + 1.f, fmaxf(20.f, right - x), rowHeight_ - 2.f });
}

// The rows between two, both ends in, selected with the selected one.
void TreeView::selectRows(int from, int to)
{
    extra_.clear();
    for (int i = from < to ? from : to; i <= (from < to ? to : from); ++i)
        if (flatRows_[i].node != selected_) extra_.push_back(flatRows_[i].node);
}

float TreeView::maxScroll() const
{
    float total = static_cast<float>(flatRows_.size()) * rowHeight_;
    float visible = rect_.h;
    return (total > visible) ? total - visible : 0.f;
}

void TreeView::layout()
{
    Widget::layout();
    barW_ = ScrollBar::thickness(); // (the bar uses this one: the theme is asked at layout, not at every paint and mouse move)
}

bool TreeView::scrollbar(Rect& track, Rect& thumb) const
{
    const float range = maxScroll();
    if (range <= 0.f) return false;
    const Rect abs = absoluteRect();
    const float barW = barW_;
    const float total = static_cast<float>(flatRows_.size()) * rowHeight_;
    const float thumbH = std::max(20.f, abs.h * (abs.h / total));
    const float thumbY = abs.y + (scrollOffset_ / range) * (abs.h - thumbH);
    track = Rect(abs.x + abs.w - barW, abs.y, barW, abs.h);
    thumb = Rect(track.x + 1.f, thumbY, barW - 2.f, thumbH);
    return true;
}

void TreeView::paint(PaintContext& ctx)
{
    if (!visible_) return;
    Rect abs = absoluteRect();
    if (ctx.isClipped(abs)) return;

    const auto& t = Theme::instance();

    ctx.fill.SetColor(t.panelColor.r, t.panelColor.g, t.panelColor.b, t.panelColor.a);
    ctx.fillRect(abs.x, abs.y, abs.w, abs.h);

    ctx.pushClip(abs);
    rebuildFlat();
    scrollOffset_ = clamp(scrollOffset_, 0.f, maxScroll()); // (it may have been scrolled while it was not so high)

    int first = static_cast<int>(scrollOffset_ / rowHeight_);
    int last = first + static_cast<int>(abs.h / rowHeight_) + 2;
    last = std::min(last, static_cast<int>(flatRows_.size()));

    ctx.font.SetFontSize(t.fontSize);
    ctx.font.SetBatch(&ctx.text);
    float asc = ctx.font.GetAscender();
    // a text that is surely short enough is printed as it always was, with no measure; one that may not be is measured once for each node and
    // font (kept in the node), and a label that does not fit, or has a second text, is worked out once in the memo of its row
    uint32_t fontIdValue = 0;
    bool haveFontId = false;
    auto fontOf = [&]() -> uint32_t
    {
        if (!haveFontId)
        {
            fontIdValue = ctx.fontStamp().id; // (a probe text is measured the first time a context is asked: only a row that has to be measured asks)
            haveFontId = true;
        }
        return fontIdValue;
    };
    const float emBound = ctx.fontHeight() * 1.1f; // no glyph of a face is wider than this (bytes are at least as many as the characters)
    Rect barTrack, barThumb;
    const bool hasBar = scrollbar(barTrack, barThumb);
    bool memosReady = false;
    auto memoOf = [&](int rowIndex) -> ElideMemo*
    {
        if (!memosReady)
        {
            memos_.reserve(last - first + 4, 2); // (a slot for each row of the window and a few spare: what it holds is lost when it has to grow)
            memosReady = true;
        }
        return memos_.row(rowIndex);
    };

    for (int i = first; i < last; ++i)
    {
        const auto& row = flatRows_[i];
        float rowY = abs.y + i * rowHeight_ - scrollOffset_;
        float indX = abs.x + 4.f + row.depth * indent_;

        if (isNodeSelected(row.node))
        {
            ctx.fill.SetColor(t.selectionColor.r, t.selectionColor.g, t.selectionColor.b,
                    static_cast<u8>(row.node == selected_ ? t.selectionColor.a
                                                          : t.selectionColor.a * 2 / 3));
            ctx.fillRect(abs.x, rowY, abs.w, rowHeight_);
        }

        if (row.node->hasChildren())
        {
            float ts = 7.f;
            float tx = indX;
            float tcy = rowY + rowHeight_ * 0.5f;
            ctx.fill.SetColor(t.textColor.r, t.textColor.g, t.textColor.b, t.textColor.a);
            if (row.open)
                ctx.fillTriangle(tx, tcy - ts * 0.35f, tx + ts, tcy - ts * 0.35f, tx + ts * 0.5f,
                        tcy + ts * 0.5f);
            else
                ctx.fillTriangle(tx + 1, tcy - ts * 0.5f, tx + 1, tcy + ts * 0.5f, tx + ts, tcy);
            indX += ts + 4.f;
        }
        else
        {
            indX += 11.f;
        }

        if (row.node->iconId() != IconId::None)
        {
            float isz = t.fontSize;
            const Color& tint = row.node->iconColor();
            if (tint.a > 0) ctx.drawIcon(row.node->iconId(), indX, rowY + (rowHeight_ - isz) * 0.5f, isz, tint);
            else
                ctx.drawIcon(row.node->iconId(), indX, rowY + (rowHeight_ - isz) * 0.5f, isz);
            indX += isz + 3.f;
        }

        // the room of the texts: from here to the toggles of the row, or to the edge (and the bar)
        const int toggles = row.node->toggleCount();
        float textRight = abs.x + abs.w - (hasBar ? barW_ + 4.f : 4.f);
        if (toggles > 0) textRight = toggleEdge(abs) - toggleSlot() * toggles - 4.f;
        float labelRight = textRight;

        Color labelColor = row.node->textColor_.a ? row.node->textColor_ : t.textColor;
        if (row.node->dimmed() || !row.match) labelColor.a = uint8_t(labelColor.a * 0.5f);
        float ty = rowY + (rowHeight_ - t.fontSize) * 0.5f + asc;

        // the second text: dim, right-aligned, first in line for room (at most half of what is left of the row)
        const String& second = row.node->secondaryText();
        if (!second.empty() && textRight > indX)
        {
            const ElideMemo& shown = ctx.fitTextMemo(second, (textRight - indX) * 0.5f, memoOf(i)[1]);
            if (shown.shownWidth > 0.0f)
            {
                const float sx = textRight - shown.shownWidth;
                Color sc = row.node == selected_ ? t.selectionText : t.textSecondary;
                if (row.node == selected_) sc.a = 210;
                ctx.font.SetColor(sc);
                ctx.font.Print((shown.elided ? shown.shown : second).c_str(), sx, ty);
                labelRight = sx - 6.f;
            }
        }

        // the label: all of it when it fits, else cut with "..." (measured once, kept in the memo of the row)
        ctx.font.SetColor(row.node == selected_ ? t.selectionText : labelColor);
        if (labelRight > indX)
        {
            const String& label = row.node->text();
            const float room = labelRight - indX;
            bool fits = static_cast<float>(label.size()) * emBound <= room;
            if (!fits)
            {
                TreeNode* node = row.node;
                if (node->textW_ < 0.0f || node->textWFont_ != fontOf())
                {
                    node->textW_ = ctx.font.GetTextWidth(label.c_str());
                    node->textWFont_ = fontOf();
                }
                fits = node->textW_ <= room;
            }
            if (fits) ctx.font.Print(label.c_str(), indX, ty);
            else
                ctx.printElided({ indX, rowY, room, rowHeight_ }, label, ty, asc, memoOf(i)[0], fontOf());
        }

        if (toggles > 0)
        {
            const float slot = toggleSlot();
            const float edge = toggleEdge(abs);
            const float left = edge - slot * toggles;
            if (row.node == selected_)
                ctx.fill.SetColor(t.selectionColor.r, t.selectionColor.g, t.selectionColor.b,
                        t.selectionColor.a);
            else
                ctx.fill.SetColor(t.panelColor.r, t.panelColor.g, t.panelColor.b, t.panelColor.a);
            ctx.fillRect(left - 2.f, rowY, edge - left + 4.f, rowHeight_);
            const float isz = t.fontSize;
            for (int k = 0; k < toggles; ++k)
            {
                const TreeNode::Toggle& toggle = row.node->toggles_[k];
                const bool off = !toggle.on;
                const IconId icon =
                        off && toggle.iconOff != IconId::None ? toggle.iconOff : toggle.iconOn;
                const bool dim = off && toggle.iconOff == IconId::None;
                const Color& tint = toggle.color.a != 0 ? toggle.color : t.iconColor; // (its own, else the theme's: it follows a theme change)
                ctx.drawIcon(icon, left + slot * k + (slot - isz) * 0.5f,
                        rowY + (rowHeight_ - isz) * 0.5f, isz,
                        dim ? Color(tint.r, tint.g, tint.b, 80) : tint);
            }
        }
    }

    if (dragNode_ && dropSpot_.valid)
    {
        // Where the node would land: a box round the new parent, or a line between rows.
        const Color accent(100, 170, 255, 255);
        const float scrolled = abs.y - scrollOffset_;
        if (dropSpot_.row >= 0 && dropSpot_.zone == DropZone::Inside)
        {
            const float ry = scrolled + dropSpot_.row * rowHeight_;
            ctx.fill.SetColor(Color(100, 170, 255, 40));
            ctx.fillRect(abs.x, ry, abs.w, rowHeight_);
            ctx.line.SetColor(accent);
            ctx.lineRect(abs.x + 1.f, ry + 1.f, abs.w - 2.f, rowHeight_ - 2.f);
        }
        else
        {
            const int rows = static_cast<int>(flatRows_.size());
            const int below = dropSpot_.row < 0
                                      ? rows
                                      : dropSpot_.row + (dropSpot_.zone == DropZone::After ? 1 : 0);
            const int depth = dropSpot_.row < 0 ? 0 : flatRows_[dropSpot_.row].depth;
            const float x = abs.x + 4.f + depth * indent_;
            ctx.fill.SetColor(accent);
            ctx.fillRect(x, scrolled + below * rowHeight_ - 1.f, abs.x + abs.w - x, 2.f);
        }
    }

    if (hasBar)
    {
        ctx.fill.SetColor(ScrollBar::trackColor());
        ctx.fillRect(barTrack.x, barTrack.y, barTrack.w, barTrack.h);
        ctx.fill.SetColor(ScrollBar::thumbColor(draggingBar_));
        ctx.fillRoundedRect(barThumb.x, barThumb.y, barThumb.w, barThumb.h, 3.f);
    }

    if (renaming_)
    {
        placeRename();
        renameInput_->paint(ctx);
    }

    ctx.line.SetColor(t.borderColor.r, t.borderColor.g, t.borderColor.b, t.borderColor.a);
    ctx.lineRect(abs.x, abs.y, abs.w, abs.h);
    ctx.popClip();
}

float TreeView::toggleSlot() const
{
    return Theme::instance().fontSize + 8.f;
}

float TreeView::toggleEdge(const Rect& abs) const
{
    Rect track, thumb;
    const bool bar = scrollbar(track, thumb);
    return abs.x + abs.w - (bar ? 12.f : 4.f);
}

int TreeView::toggleAt(const Rect& abs, const TreeNode* node, float x) const
{
    const int count = node->toggleCount();
    if (count == 0) return -1;
    const float slot = toggleSlot();
    const float left = toggleEdge(abs) - slot * count;
    if (x < left || x >= left + slot * count) return -1;
    return static_cast<int>((x - left) / slot);
}

void TreeView::showToggleTip(MouseEvent& e)
{
    rebuildFlat();
    const Rect abs = absoluteRect();
    const int idx = static_cast<int>((e.y - abs.y + scrollOffset_) / rowHeight_);
    String tip;
    if (e.y >= abs.y && idx >= 0 && idx < static_cast<int>(flatRows_.size()))
    {
        const TreeNode* node = flatRows_[idx].node;
        const int hit = toggleAt(abs, node, e.x);
        if (hit >= 0)
            tip = node->toggles_[hit].on ? node->toggles_[hit].tipOn : node->toggles_[hit].tipOff;
    }
    if (tip != tooltip()) setTooltip(tip);
}

void TreeView::onMouseLeave()
{
    hoverRow_ = -1;
    if (dragNode_)
    {
        dropSpot_ = DropSpot();
        markDirty();
    }
    Widget::onMouseLeave();
    if (!tooltip().empty()) setTooltip("");
}

void TreeView::onContextMenu(float x, float y)
{
    const Rect abs = absoluteRect();
    if (!isEnabledInTree() || !abs.contains(x, y)) return;
    rebuildFlat();
    const int idx = static_cast<int>((y - abs.y + scrollOffset_) / rowHeight_);
    if (idx < 0 || idx >= static_cast<int>(flatRows_.size())) return;
    TreeNode* const node = flatRows_[idx].node;
    if (node == selected_) return;
    for (int i = 0; i < static_cast<int>(extra_.size()); ++i)
        if (extra_[i] == node) return; // (a row of the selection keeps all of it)
    const bool hadExtra = !extra_.empty();
    WidgetApp& app = WidgetApp::instance();
    const uint32_t seen = app.deletions();
    setSelectedNode(node);
    if (app.hasGone(this, seen)) return;
    if (hadExtra) app.emitGone(this, selectionSetChanged);
}

void TreeView::onMousePress(MouseEvent& e)
{
    if (!visible_ || !isEnabledInTree()) return;
    Rect abs = absoluteRect();
    if (!abs.contains(e.x, e.y)) return;
    e.consumed = true;
    dragCandidate_ = nullptr;

    rebuildFlat();
    Rect track, thumb;
    if (scrollbar(track, thumb) && e.x >= track.x)
    {
        // A press on the track away from the thumb centres the thumb under the cursor.
        if (e.y < thumb.y || e.y > thumb.y + thumb.h)
        {
            const float range = maxScroll();
            const float travel = abs.h - thumb.h;
            scrollOffset_ = travel > 0.f ? clamp((e.y - thumb.h * 0.5f - abs.y) / travel * range,
                                                   0.f, range)
                                         : 0.f;
            scrollbar(track, thumb);
        }
        draggingBar_ = true;
        barGrab_ = e.y - thumb.y;
        markDirty();
        return;
    }

    rebuildFlat();
    float localY = e.y - abs.y + scrollOffset_;
    int idx = static_cast<int>(localY / rowHeight_);
    if (idx < 0 || idx >= static_cast<int>(flatRows_.size())) return;

    auto& row = flatRows_[idx];
    float indX = 4.f + row.depth * indent_;

    const int hit = toggleAt(abs, row.node, e.x);
    if (hit >= 0)
    {
        TreeNode* node = row.node;
        const bool state = !node->toggles_[hit].on;
        node->toggles_[hit].on = state;
        markDirty();
        toggleChanged.emit(node, hit, state);
        return;
    }

    if (row.node->hasChildren())
    {
        float triEnd = indX + 11.f;
        if ((e.x - abs.x) < triEnd)
        {
            if (!filter_.empty()) return; // (the filter says what is open)
            TreeNode* const toggled = row.node;
            toggled->setExpanded(!toggled->isExpanded());
            flatDirty_ = true;
            markDirty();
            if (toggled->isExpanded()) nodeExpanded.emit(toggled); // (last: a handler may take the tree out of the tree)
            else
                nodeCollapsed.emit(toggled);
            return;
        }
    }
    TreeNode* pressed = row.node;
    if (multiSelect_ && selected_ && (e.ctrl || e.shift))
    {
        if (e.shift)
        {
            // The rows between the selected one and this one, both ends in.
            const int from = rowOf(selected_);
            selectRows(from < 0 ? idx : from, idx);
            lead_ = pressed;
        }
        else if (pressed == selected_)
        {
            TreeNode* next = extra_.empty() ? nullptr : extra_[0];
            if (!extra_.empty()) extra_.erase(extra_.begin());
            selected_ = next;
            markDirty();
            if (WidgetApp::instance().emitGone(this, selectionChanged, next)) return; // (a handler took the tree out of the tree)
        }
        else
        {
            bool removed = false;
            for (int i = static_cast<int>(extra_.size()) - 1; i >= 0; --i)
                if (extra_[i] == pressed)
                {
                    extra_.erase(extra_.begin() + i);
                    removed = true;
                }
            if (!removed) extra_.push_back(pressed);
        }
        markDirty();
        selectionSetChanged.emit();
        return;
    }
    const bool hadExtra = !extra_.empty();
    WidgetApp& app = WidgetApp::instance();
    const uint32_t seen = app.deletions();
    setSelectedNode(pressed);
    if (app.hasGone(this, seen)) return; // (a handler of selectionChanged took the tree out of the tree: see WidgetApp::hasGone)
    if (hadExtra && app.emitGone(this, selectionSetChanged)) return;
    // The selection handler may have rebuilt the tree.
    if (selected_ == pressed) dragCandidate_ = pressed;
    if (selected_ == pressed && e.button == 0 && e.clickCount >= 2) nodeActivated.emit(pressed);
}

void TreeView::onMouseMove(MouseEvent& e)
{
    const Rect abs = absoluteRect();
    hoverX_ = e.x - abs.x;
    const float localY = e.y - abs.y + scrollOffset_;
    hoverRow_ = e.y >= abs.y ? static_cast<int>(localY / rowHeight_) : -1;
    if (dragNode_)
    {
        const float edge = 14.f;
        if (e.y - abs.y < edge) scrollOffset_ = std::max(0.f, scrollOffset_ - 6.f);
        else if (e.y - abs.y > abs.h - edge)
            scrollOffset_ = std::min(scrollOffset_ + 6.f, maxScroll());
        dropSpot_ = dropSpotAt(e.y - abs.y);
        e.consumed = true;
        markDirty();
        return;
    }
    if (!draggingBar_)
    {
        showToggleTip(e);
        return;
    }
    Rect track, thumb;
    if (!scrollbar(track, thumb)) return;
    const float travel = abs.h - thumb.h;
    const float range = maxScroll();
    scrollOffset_ =
            travel > 0.f ? clamp((e.y - barGrab_ - abs.y) / travel * range, 0.f, range) : 0.f;
    e.consumed = true;
    markDirty();
}

void TreeView::onMouseRelease(MouseEvent& e)
{
    if (!draggingBar_) return;
    draggingBar_ = false;
    e.consumed = true;
    markDirty();
}

void TreeView::onMouseScroll(MouseEvent& e)
{
    if (!visible_ || !isEnabledInTree()) return;
    if (!absoluteRect().contains(e.x, e.y)) return;
    e.consumed = true;
    scrollOffset_ -= e.scrollY * rowHeight_ * 2.f;
    scrollOffset_ = clamp(scrollOffset_, 0.f, maxScroll());
    markDirty();
}

bool TreeView::isDragSource() const
{
    if (!dragEnabled_) return false;
    const_cast<TreeView*>(this)->rebuildFlat(); // (asked before the press: the nodes may have changed since the last paint)
    if (draggingBar_ || hoverRow_ < 0 ||
            hoverRow_ >= static_cast<int>(flatRows_.size()))
        return false;
    const Rect abs = absoluteRect();
    const FlatRow& fr = flatRows_[hoverRow_];
    // Not from the toggles, the expand arrow or the scrollbar.
    if (toggleAt(abs, fr.node, abs.x + hoverX_) >= 0) return false;
    Rect track, thumb;
    if (scrollbar(track, thumb) && abs.x + hoverX_ >= track.x) return false;
    const float indX = 4.f + fr.depth * indent_;
    if (renaming_) return false;
    if (fr.node->hasChildren() && hoverX_ < indX + 11.f) return false;
    return !dragFilter_ || dragFilter_(fr.node);
}

DragPayload TreeView::onDragBegin()
{
    DragPayload payload;
    if (!dragCandidate_) return payload;
    dragNode_ = dragCandidate_;
    payload.type = "tree-node";
    payload.data = dragNode_;
    return payload;
}

void TreeView::endDrag()
{
    dragCandidate_ = nullptr;
    dragNode_ = nullptr;
    dropSpot_ = DropSpot();
    markDirty();
}

void TreeView::onDragEnd(bool accepted)
{
    (void) accepted;
    endDrag();
}

bool TreeView::acceptsDrop(const DragPayload& p)
{
    if (p.source == this) return dragEnabled_ && dragNode_;
    return externalAccept_ && externalAccept_(p);
}

void TreeView::onDropReceive(const DragPayload& p)
{
    if (p.source != this)
    {
        rebuildFlat();
        const Rect abs = absoluteRect();
        const int row = static_cast<int>((p.dropY - abs.y + scrollOffset_) / rowHeight_);
        TreeNode* target = p.dropY >= abs.y && row >= 0 && row < static_cast<int>(flatRows_.size())
                                   ? flatRows_[row].node
                                   : nullptr;
        externalDropped.emit(p, target);
        return;
    }
    if (!dragNode_) return;
    const DropSpot spot = dropSpotAt(p.dropY - absoluteRect().y);
    if (!spot.valid) return;
    TreeNode* node = dragNode_;
    // Last: the handler may rebuild the tree and delete these nodes.
    endDrag();
    nodeDropped.emit(node, spot.target, spot.zone);
}

TreeView::DropSpot TreeView::dropSpotAt(float localY)
{
    DropSpot spot;
    if (!dragNode_) return spot;
    rebuildFlat();
    const float content = std::max(0.f, localY + scrollOffset_);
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
    // Never onto the node itself or into its own branch.
    for (TreeNode* n = spot.target; n; n = n->parent())
        if (n == dragNode_) return spot;
    spot.valid = !dropFilter_ || dropFilter_(dragNode_, spot.target, spot.zone);
    return spot;
}

int TreeView::rowOf(const TreeNode* n) const
{
    for (int i = 0; i < static_cast<int>(flatRows_.size()); ++i)
        if (flatRows_[i].node == n) return i;
    return -1;
}

void TreeView::scrollToRow(int row)
{
    const float top = static_cast<float>(row) * rowHeight_;
    if (top < scrollOffset_) scrollOffset_ = top;
    else if (top + rowHeight_ > scrollOffset_ + rect_.h)
        scrollOffset_ = top + rowHeight_ - rect_.h;
    scrollOffset_ = clamp(scrollOffset_, 0.f, maxScroll());
}

TreeNode* TreeView::nodeAt(float x, float y)
{
    const Rect abs = absoluteRect();
    if (!abs.contains(x, y)) return nullptr;
    rebuildFlat();
    Rect track, thumb;
    if (scrollbar(track, thumb) && x >= track.x) return nullptr;
    const float localY = y - abs.y + scrollOffset_;
    const int row = static_cast<int>(localY / rowHeight_);
    if (localY < 0.f || row < 0 || row >= static_cast<int>(flatRows_.size())) return nullptr;
    return flatRows_[row].node;
}

void TreeView::scrollTo(const TreeNode* node)
{
    rebuildFlat();
    const int row = rowOf(node);
    if (row < 0) return;
    scrollToRow(row);
    markDirty();
}

bool TreeView::visibleRowRect(const TreeNode* node, Rect& out) const
{
    // Counted from the tree: the cached rows may be older than it, and are not rebuilt here.
    int row = -1;
    int rows = 0;
    const bool filtered = !filter_.empty();
    const auto count = [&](const auto& visit, const TreeNode* n) -> bool
    {
        const int at = rows++;
        if (n == node) row = at;
        bool open = false;
        if (filtered || n->isExpanded())
            for (const TreeNode* child: n->children())
                if (visit(visit, child)) open = true;
        if (filtered && !open && !containsIgnoringCase(n->text(), filter_))
        {
            rows = at;
            if (row == at) row = -1;
            return false;
        }
        return true;
    };
    for (const TreeNode* root: roots_) count(count, root);
    if (row < 0) return false;
    const Rect abs = absoluteRect();
    const float barW = static_cast<float>(rows) * rowHeight_ > rect_.h ? barW_ : 0.0f;
    const float y = abs.y + static_cast<float>(row) * rowHeight_ - scrollOffset_;
    const float top = std::max(y, abs.y);
    const float bottom = std::min(y + rowHeight_, abs.y + abs.h);
    if (!(bottom > top && abs.w > barW)) return false;
    out = { abs.x, top, abs.w - barW, bottom - top };
    return true;
}

bool TreeView::rowRect(const TreeNode* node, Rect& out)
{
    rebuildFlat();
    const int row = rowOf(node);
    if (row < 0) return false;
    scrollToRow(row);
    const Rect abs = absoluteRect();
    out = { abs.x, abs.y + row * rowHeight_ - scrollOffset_, abs.w, rowHeight_ };
    return true;
}

bool TreeView::labelPoint(const TreeNode* node, float& x, float& y)
{
    Rect row;
    if (!rowRect(node, row)) return false;
    x = row.x + labelX(flatRows_[rowOf(node)]) + 24.f;
    y = row.y + row.h * 0.5f;
    return true;
}

bool TreeView::toggleRect(const TreeNode* node, int index, Rect& out)
{
    Rect row;
    if (!rowRect(node, row) || index < 0 || index >= node->toggleCount()) return false;
    const float slot = toggleSlot();
    const float left = toggleEdge(absoluteRect()) - slot * node->toggleCount();
    out = { left + slot * index, row.y, slot, row.h };
    return true;
}

void TreeView::onKeyPress(KeyEvent& e)
{
    if (!focused_ || !isEnabledInTree()) return;
    rebuildFlat();
    const int count = static_cast<int>(flatRows_.size());
    const int cur = rowOf(selected_);
    // Only a node on a row is touched: the selection may name one that was
    // deleted behind the view's back.
    TreeNode* node = cur >= 0 ? flatRows_[cur].node : nullptr;
    TreeNode* const before = selected_;
    WidgetApp& app = WidgetApp::instance();
    const uint32_t seen = app.deletions();

    if (renameEnabled_ && node && e.key == ig::retained::Key::F2)
    {
        e.consumed = true;
        beginRename(node);
        return;
    }
    if (multiSelect_ && node && e.shift && !e.ctrl)
    {
        // The rows from the selected one to where the keys have gone
        const int lead = lead_ ? rowOf(lead_) : -1;
        const int from = lead >= 0 ? lead : cur;
        const int to = listKeyTarget(e.key, from, count, static_cast<int>(rect_.h / rowHeight_));
        if (to != from)
        {
            e.consumed = true;
            selectRows(cur, to);
            lead_ = flatRows_[to].node;
            scrollToRow(to);
            markDirty();
            selectionSetChanged.emit(); // (last)
            return;
        }
    }
    if (multiSelect_ && count > 0 && e.ctrl && e.key == ig::retained::Key::A)
    {
        e.consumed = true;
        if (!node)
        {
            setSelectedNode(flatRows_[0].node);
            if (app.hasGone(this, seen)) return;
            rebuildFlat(); // (a handler may have changed the tree)
        }
        if (flatRows_.empty()) return;
        selectRows(0, static_cast<int>(flatRows_.size()) - 1);
        markDirty();
        selectionSetChanged.emit(); // (last)
        return;
    }
    const bool hadExtra = !extra_.empty();
    const bool filtered = !filter_.empty();

    const int target = listKeyTarget(e.key, cur, count, static_cast<int>(rect_.h / rowHeight_));
    if (target != cur)
    {
        e.consumed = true;
        setSelectedNode(flatRows_[target].node);
    }
    else if (e.key == ig::retained::Key::Left && node)
    {
        e.consumed = true;
        if (!filtered && node->isExpanded() && node->hasChildren())
        {
            node->setExpanded(false);
            flatDirty_ = true;
            markDirty();
            nodeCollapsed.emit(node);
        }
        else if (node->parent())
            setSelectedNode(node->parent());
    }
    else if (e.key == ig::retained::Key::Right && node)
    {
        e.consumed = true;
        if (filtered)
        {
            if (flatRows_[cur].open) setSelectedNode(flatRows_[cur + 1].node);
        }
        else if (!node->isExpanded() && node->hasChildren())
        {
            node->setExpanded(true);
            flatDirty_ = true;
            markDirty();
            nodeExpanded.emit(node);
        }
        else if (node->hasChildren())
            setSelectedNode(node->children()[0]);
    }
    if (app.hasGone(this, seen)) return; // (a handler took the tree out of the tree: nothing of it is touched)

    if (selected_ != before && selected_)
    {
        rebuildFlat();
        const int row = rowOf(selected_);
        if (row >= 0) scrollToRow(row);
    }
    if (hadExtra && extra_.empty()) selectionSetChanged.emit(); // (last)
}

// ═════════════════════════════════════════════════════════════════════════════
//  PropertyGrid
// ═════════════════════════════════════════════════════════════════════════════

PropertyGrid::PropertyGrid()
{
    acceptsFocus_ = true;
}

PropertyGrid::~PropertyGrid()
{
    PropPopup_::release(this);
}

bool PropertyGrid::left(const PropertyGrid* grid, uint32_t seen, uint32_t generation)
{
    return WidgetApp::instance().hasGone(grid, seen) || grid->generation_ != generation;
}

void PropertyGrid::clearRows()
{
    ++generation_;
    ct::Vector<Widget*> spins;
    for (const auto& r: rows_)
    {
        SpinSlider* spin = nullptr;
        if (r.type == PropType::Float) spin = std::get<PropFloat>(r.data).spin;
        else if (r.type == PropType::Int)
            spin = std::get<PropInt>(r.data).spin;
        if (spin) spins.push_back(spin);
    }
    if (!rows_.empty())
    {
        retired_.push_back(ct::Vector<PropRow>());
        retired_.back().swap(rows_);
    }
    memos_.clear();
    visDirty_ = true;
    selectedRow_ = hoveredRow_ = hoveredReset_ = hoveredAction_ = activeRow_ = -1;
    editing_ = draggingSlider_ = draggingLabel_ = false;
    typing_ = 0;
    scrollOffset_ = 0.f;
    markDirty();
    if (!spins.empty()) removeChildren(spins);
    if (popup_)
    {
        Widget* const popup = popup_;
        PropPopup_::release(this);
        WidgetApp& app = WidgetApp::instance();
        if (app.popup() == popup) app.closePopup();
    }
}

int PropertyGrid::addSection(const String& title)
{
    PropRow r{ PropType::Section, title, "", PropSection{} };
    rows_.push_back(std::move(r));
    visDirty_ = true;
    markDirty();
    return static_cast<int>(rows_.size()) - 1;
}

int PropertyGrid::addString(const String& name, const String& value,
        ct::Function<void(const String&)> onChange, const String& desc)
{
    PropRow r{ PropType::String, name, desc, PropString{ value, std::move(onChange) } };
    rows_.push_back(std::move(r));
    visDirty_ = true;
    markDirty();
    return static_cast<int>(rows_.size()) - 1;
}

namespace
{

// The unit of a row named "Length (m)" or "Angle (deg, + left)": the text in the last brackets up
// to a comma, when it is short.
String unitOfName(const String& name)
{
    const size_t close = name.rfind(')');
    const size_t open = name.rfind('(');
    if (close == String::npos || open == String::npos || open > close || close + 1 != name.size())
        return String();
    String unit = name.substr(open + 1, close - open - 1);
    const size_t comma = unit.find(',');
    if (comma != String::npos) unit = unit.substr(0, comma);
    if (unit.empty() || unit.size() > 5) return String();
    return unit;
}

// A step that gives about three significant digits over the range.
double stepOfRange(double range)
{
    if (!(range > 0.0)) return 0.01;
    double step = std::pow(10.0, std::floor(std::log10(range)) - 2.0);
    if (step < 0.001) step = 0.001;
    if (step > 1.0) step = 1.0;
    return step;
}

} // namespace

SpinSlider* PropertyGrid::makeSpin(int row, double value, double minimum, double maximum,
        bool integer, const String& name)
{
    auto* spin = createChild<SpinSlider>();
    spin->setEditingInteger(integer);
    spin->setMin(minimum);
    spin->setMax(maximum);
    spin->setStep(integer ? 1.0 : stepOfRange(maximum - minimum));
    spin->setValueNoSignal(value);
    spin->setSuffix(unitOfName(name));
    spin->setVisible(false);
    // (the generation: a spin of rows taken out may still finish what it was doing)
    const uint32_t generation = generation_;
    spin->tabAway_ = [this, row, generation](bool back)
    {
        if (generation == generation_) tabFromSpin(row, back ? -1 : 1);
    };
    spin->valueChanged.connect(
            [this, row, generation](double v)
            {
                if (generation == generation_) spinChanged(row, v);
            });
    spin->valueFocusEntered.connect(
            [this, generation]()
            {
                if (generation == generation_) ++typing_;
            });
    spin->valueFocusExited.connect(
            [this, spin, generation]()
            {
                if (generation != generation_) return;
                if (typing_ > 0) --typing_;
                if (!spinFromKeys_) return;
                // opened from the keys of the grid: they come back to it, unless the focus went elsewhere
                spinFromKeys_ = false;
                WidgetApp& app = WidgetApp::instance();
                app.callDeferred(spin,
                        [this, spin]()
                        {
                            WidgetApp& a = WidgetApp::instance();
                            if (a.focused() == spin) a.setFocused(this);
                        });
            });
    return spin;
}

void PropertyGrid::spinChanged(int row, double value)
{
    if (row < 0 || row >= (int) rows_.size()) return;
    WidgetApp& app = WidgetApp::instance();
    const uint32_t seen = app.deletions();
    const uint32_t generation = generation_;
    auto& r = rows_[row];
    if (r.type == PropType::Float)
    {
        auto& d = std::get<PropFloat>(r.data);
        d.value = static_cast<float>(value);
        if (d.onChange) d.onChange(d.value);
    }
    else if (r.type == PropType::Int)
    {
        auto& d = std::get<PropInt>(r.data);
        d.value = static_cast<int>(std::lround(value));
        if (d.onChange) d.onChange(d.value);
    }
    else
        return;
    // (the row's callback is a handler that may take the grid out of the tree: nothing of it is touched after that, and
    // propertyChanged is not emitted for a grid that is gone, see WidgetApp::hasGone)
    if (left(this, seen, generation)) return;
    markDirty();
    propertyChanged.emit(row); // (last)
}

void PropertyGrid::setSuffix(int row, const String& suffix)
{
    if (row < 0 || row >= (int) rows_.size()) return;
    auto& r = rows_[row];
    if (r.type == PropType::Float && std::get<PropFloat>(r.data).spin)
        std::get<PropFloat>(r.data).spin->setSuffix(suffix);
    else if (r.type == PropType::Int && std::get<PropInt>(r.data).spin)
        std::get<PropInt>(r.data).spin->setSuffix(suffix);
}

void PropertyGrid::setAllowOutOfRange(int row, bool greater, bool lesser)
{
    if (row < 0 || row >= (int) rows_.size()) return;
    auto& r = rows_[row];
    SpinSlider* spin = nullptr;
    if (r.type == PropType::Float) spin = std::get<PropFloat>(r.data).spin;
    else if (r.type == PropType::Int)
        spin = std::get<PropInt>(r.data).spin;
    if (!spin) return;
    spin->setAllowGreater(greater);
    spin->setAllowLesser(lesser);
}

bool PropertyGrid::isEditing() const
{
    if (editing_ || draggingSlider_ || typing_ > 0) return true;
    for (const auto& r: rows_)
    {
        const SpinSlider* spin = nullptr;
        if (r.type == PropType::Float) spin = std::get<PropFloat>(r.data).spin;
        else if (r.type == PropType::Int)
            spin = std::get<PropInt>(r.data).spin;
        if (spin && spin->isGrabbing()) return true;
    }
    return false;
}

int PropertyGrid::addFloat(const String& name, float value, float mn, float mx,
        ct::Function<void(float)> onChange, const String& desc)
{
    PropRow r{ PropType::Float, name, desc, PropFloat{ value, mn, mx, std::move(onChange) } };
    rows_.push_back(std::move(r));
    const int row = static_cast<int>(rows_.size()) - 1;
    std::get<PropFloat>(rows_[row].data).spin = makeSpin(row, value, mn, mx, false, name);
    visDirty_ = true;
    markDirty();
    return row;
}

int PropertyGrid::addInt(const String& name, int value, int mn, int mx,
        ct::Function<void(int)> onChange, const String& desc)
{
    PropRow r{ PropType::Int, name, desc, PropInt{ value, mn, mx, std::move(onChange) } };
    rows_.push_back(std::move(r));
    const int row = static_cast<int>(rows_.size()) - 1;
    std::get<PropInt>(rows_[row].data).spin = makeSpin(row, value, mn, mx, true, name);
    visDirty_ = true;
    markDirty();
    return row;
}

int PropertyGrid::addBool(const String& name, bool value, ct::Function<void(bool)> onChange,
        const String& desc)
{
    PropRow r{ PropType::Bool, name, desc, PropBool{ value, std::move(onChange) } };
    rows_.push_back(std::move(r));
    visDirty_ = true;
    markDirty();
    return static_cast<int>(rows_.size()) - 1;
}

int PropertyGrid::addColor(const String& name, const Color& value,
        ct::Function<void(const Color&)> onChange, const String& desc)
{
    PropRow r{ PropType::Color, name, desc, PropColor{ value, std::move(onChange) } };
    rows_.push_back(std::move(r));
    visDirty_ = true;
    markDirty();
    return static_cast<int>(rows_.size()) - 1;
}

int PropertyGrid::addCombo(const String& name, const ct::Vector<String>& opts, int sel,
        ct::Function<void(int)> onChange, const String& desc)
{
    PropRow r{ PropType::Combo, name, desc, PropCombo{ opts, sel, std::move(onChange) } };
    rows_.push_back(std::move(r));
    visDirty_ = true;
    markDirty();
    return static_cast<int>(rows_.size()) - 1;
}

int PropertyGrid::addVec2(const String& name, float x, float y, float mn, float mx,
        ct::Function<void(float, float)> onChange, const String& desc)
{
    PropVec v;
    v.value[0] = x;
    v.value[1] = y;
    v.components = 2;
    v.min = mn;
    v.max = mx;
    v.onChange2 = std::move(onChange);
    PropRow r{ PropType::Vec2, name, desc, std::move(v) };
    rows_.push_back(std::move(r));
    visDirty_ = true;
    markDirty();
    return static_cast<int>(rows_.size()) - 1;
}

int PropertyGrid::addVec3(const String& name, float x, float y, float z, float mn, float mx,
        ct::Function<void(float, float, float)> onChange, const String& desc)
{
    PropVec v;
    v.value[0] = x;
    v.value[1] = y;
    v.value[2] = z;
    v.components = 3;
    v.min = mn;
    v.max = mx;
    v.onChange3 = std::move(onChange);
    PropRow r{ PropType::Vec3, name, desc, std::move(v) };
    rows_.push_back(std::move(r));
    visDirty_ = true;
    markDirty();
    return static_cast<int>(rows_.size()) - 1;
}

int PropertyGrid::addVec4(const String& name, float x, float y, float z, float w, float mn,
        float mx, ct::Function<void(float, float, float, float)> onChange, const String& desc)
{
    PropVec v;
    v.value[0] = x;
    v.value[1] = y;
    v.value[2] = z;
    v.value[3] = w;
    v.components = 4;
    v.min = mn;
    v.max = mx;
    v.onChange4 = std::move(onChange);
    PropRow r{ PropType::Vec4, name, desc, std::move(v) };
    rows_.push_back(std::move(r));
    visDirty_ = true;
    markDirty();
    return static_cast<int>(rows_.size()) - 1;
}

int PropertyGrid::addButton(const String& name, ct::Function<void()> onClick, const String& desc)
{
    PropRow r{ PropType::Button, name, desc, PropButton{ std::move(onClick) } };
    rows_.push_back(std::move(r));
    visDirty_ = true;
    markDirty();
    return static_cast<int>(rows_.size()) - 1;
}

void PropertyGrid::setButtonIcon(int row, IconId icon)
{
    if (row < 0 || row >= (int) rows_.size() || rows_[row].type != PropType::Button) return;
    std::get<PropButton>(rows_[row].data).icon = icon;
    markDirty();
}

void PropertyGrid::addRowAction(int row, IconId icon, const String& tooltip, ct::Function<void()> onClick)
{
    if (row < 0 || row >= (int) rows_.size()) return;
    rows_[row].actions.push_back(RowAction{ icon, tooltip, std::move(onClick) });
    markDirty();
}

float PropertyGrid::actionsWidth(const PropRow& row) const
{
    return row.actions.empty() ? 0.f : static_cast<float>(row.actions.size()) * kActionWidth + 2.f;
}

int PropertyGrid::actionAt(int row, float x) const
{
    if (row < 0 || row >= (int) rows_.size() || rows_[row].actions.empty()) return -1;
    const Rect abs = absoluteRect();
    const float from = x - (abs.x + abs.w - actionsWidth(rows_[row]));
    const int at = static_cast<int>(from / kActionWidth);
    return from >= 0.f && at < (int) rows_[row].actions.size() ? at : -1;
}

bool PropertyGrid::overLabelLine(int row, float x) const
{
    if (!labelDraggable_ || row < 0 || rows_[row].type == PropType::Section || rows_[row].type == PropType::Separator) return false;
    const Rect abs = absoluteRect();
    return std::abs(x - (abs.x + abs.w * labelRatio_)) <= 3.f;
}

int PropertyGrid::addSeparator()
{
    PropRow r{ PropType::Separator, "", "", PropSeparator{} };
    rows_.push_back(std::move(r));
    visDirty_ = true;
    markDirty();
    return static_cast<int>(rows_.size()) - 1;
}

int PropertyGrid::addRange(const String& name, float lo, float hi, float mn, float mx,
        ct::Function<void(float, float)> onChange, const String& desc)
{
    PropRow r{ PropType::Range, name, desc, PropRange{ lo, hi, mn, mx, std::move(onChange) } };
    rows_.push_back(std::move(r));
    visDirty_ = true;
    markDirty();
    return static_cast<int>(rows_.size()) - 1;
}

void PropertyGrid::setString(int row, const String& v)
{
    if (row >= 0 && row < (int) rows_.size() && rows_[row].type == PropType::String)
        std::get<PropString>(rows_[row].data).value = v;
    markDirty();
}
void PropertyGrid::setFloat(int row, float v)
{
    if (row >= 0 && row < (int) rows_.size() && rows_[row].type == PropType::Float)
    {
        auto& d = std::get<PropFloat>(rows_[row].data);
        d.value = held(v, d.min, d.max, d.spin);
    }
    markDirty();
}
void PropertyGrid::setInt(int row, int v)
{
    if (row >= 0 && row < (int) rows_.size() && rows_[row].type == PropType::Int)
    {
        auto& d = std::get<PropInt>(rows_[row].data);
        d.value = held(v, d.min, d.max, d.spin);
    }
    markDirty();
}
void PropertyGrid::setBool(int row, bool v)
{
    if (row >= 0 && row < (int) rows_.size() && rows_[row].type == PropType::Bool)
        std::get<PropBool>(rows_[row].data).value = v;
    markDirty();
}
void PropertyGrid::setColor(int row, const Color& c)
{
    if (row >= 0 && row < (int) rows_.size() && rows_[row].type == PropType::Color)
        std::get<PropColor>(rows_[row].data).value = c;
    markDirty();
}
void PropertyGrid::setCombo(int row, int idx)
{
    if (row >= 0 && row < (int) rows_.size() && rows_[row].type == PropType::Combo)
    {
        auto& d = std::get<PropCombo>(rows_[row].data);
        if (idx >= 0 && idx < (int) d.options.size()) d.index = idx;
        markDirty();
    }
}
void PropertyGrid::setComboOptions(int row, const ct::Vector<String>& options, int idx)
{
    if (row < 0 || row >= (int) rows_.size() || rows_[row].type != PropType::Combo) return;
    auto& d = std::get<PropCombo>(rows_[row].data);
    d.options = options;
    d.index = idx >= 0 && idx < (int) options.size() ? idx : 0;
    markDirty();
}
void PropertyGrid::setVec2(int row, float x, float y)
{
    if (row >= 0 && row < (int) rows_.size() && rows_[row].type == PropType::Vec2)
    {
        auto& d = std::get<PropVec>(rows_[row].data);
        d.value[0] = clamp(x, d.min, d.max);
        d.value[1] = clamp(y, d.min, d.max);
        markDirty();
    }
}
void PropertyGrid::setIntegerVector(int row, bool integer)
{
    if (row < 0 || row >= (int) rows_.size()) return;
    const PropType type = rows_[row].type;
    if (type != PropType::Vec2 && type != PropType::Vec3 && type != PropType::Vec4) return;
    auto& d = std::get<PropVec>(rows_[row].data);
    d.integer = integer;
    if (integer)
        for (int c = 0; c < d.components; ++c) d.value[c] = roundf(d.value[c]);
    markDirty();
}

void PropertyGrid::setDragStep(int row, float perPixel)
{
    if (row >= 0 && row < (int) rows_.size() && std::isfinite(perPixel))
        rows_[row].dragStep = std::max(0.0f, perPixel);
}

void PropertyGrid::setVec3(int row, float x, float y, float z)
{
    if (row >= 0 && row < (int) rows_.size() && rows_[row].type == PropType::Vec3)
    {
        auto& d = std::get<PropVec>(rows_[row].data);
        d.value[0] = clamp(x, d.min, d.max);
        d.value[1] = clamp(y, d.min, d.max);
        d.value[2] = clamp(z, d.min, d.max);
        markDirty();
    }
}
void PropertyGrid::setVec4(int row, float x, float y, float z, float w)
{
    if (row >= 0 && row < (int) rows_.size() && rows_[row].type == PropType::Vec4)
    {
        auto& d = std::get<PropVec>(rows_[row].data);
        d.value[0] = clamp(x, d.min, d.max);
        d.value[1] = clamp(y, d.min, d.max);
        d.value[2] = clamp(z, d.min, d.max);
        d.value[3] = clamp(w, d.min, d.max);
        markDirty();
    }
}
void PropertyGrid::setRange(int row, float lo, float hi)
{
    if (row >= 0 && row < (int) rows_.size() && rows_[row].type == PropType::Range)
    {
        auto& d = std::get<PropRange>(rows_[row].data);
        d.lo = clamp(lo, d.min, d.max);
        d.hi = clamp(hi, d.min, d.max);
        if (d.lo > d.hi) std::swap(d.lo, d.hi);
        markDirty();
    }
}

const ct::Vector<int>& PropertyGrid::visibleRows() const
{
    if (!visDirty_) return cachedVisibleRows_;
    cachedVisibleRows_.clear();
    if (!filter_.empty())
    {
        int section = -1; // the one these rows are in, until it is listed
        bool all = false;
        for (int i = 0; i < (int) rows_.size(); ++i)
        {
            const PropRow& r = rows_[i];
            const bool match = r.type != PropType::Separator && containsIgnoringCase(r.name, filter_);
            if (r.type == PropType::Section)
            {
                section = i;
                all = match;
                if (!match) continue;
            }
            else if (!all && !match)
                continue;
            else if (section >= 0)
                cachedVisibleRows_.push_back(section);
            section = -1;
            cachedVisibleRows_.push_back(i);
        }
        visDirty_ = false;
        return cachedVisibleRows_;
    }
    bool collapsed = false;
    for (int i = 0; i < (int) rows_.size(); ++i)
    {
        if (rows_[i].type == PropType::Section)
        {
            collapsed = !std::get<PropSection>(rows_[i].data).expanded;
            cachedVisibleRows_.push_back(i);
        }
        else if (!collapsed)
            cachedVisibleRows_.push_back(i);
    }
    visDirty_ = false;
    return cachedVisibleRows_;
}

float PropertyGrid::visibleTotalHeight() const
{
    return static_cast<float>(visibleRows().size()) * rowHeight_;
}
float PropertyGrid::totalHeight() const
{
    return visibleTotalHeight();
}
float PropertyGrid::gridHeight() const
{
    return rect_.h - (descHeight_ > 0 ? descHeight_ : 0);
}
float PropertyGrid::maxScroll() const
{
    float t = totalHeight(), v = gridHeight();
    return (t > v) ? t - v : 0.f;
}

int PropertyGrid::hitRow(float localY) const
{
    const auto& vis = visibleRows();
    int vi = static_cast<int>((localY + scrollOffset_) / rowHeight_);
    if (vi < 0 || vi >= (int) vis.size()) return -1;
    return vis[vi];
}

void PropertyGrid::setRowMarked(int row, bool marked)
{
    if (row < 0 || row >= (int) rows_.size() || rows_[row].marked == marked) return;
    rows_[row].marked = marked;
    markDirty();
}

void PropertyGrid::setRowChanged(int row, bool changed)
{
    if (row < 0 || row >= (int) rows_.size() || rows_[row].changed == changed) return;
    rows_[row].changed = changed;
    markDirty();
}

void PropertyGrid::setVectorLabels(int row, const char* first, const char* second, const char* third, const char* fourth)
{
    if (row < 0 || row >= (int) rows_.size()) return;
    PropVec* d = std::get_if<PropVec>(&rows_[row].data);
    if (!d) return;
    const char* const labels[4] = { first, second, third, fourth };
    for (int i = 0; i < 4; ++i) d->labels[i] = labels[i];
    markDirty();
}

void PropertyGrid::setSectionIcon(int row, IconId icon, const Color& tint)
{
    if (row < 0 || row >= (int) rows_.size() || rows_[row].type != PropType::Section) return;
    PropSection& d = std::get<PropSection>(rows_[row].data);
    d.icon = icon;
    d.tint = tint;
    markDirty();
}

void PropertyGrid::setSectionOpen(int row, bool open)
{
    setSectionExpanded(row, open);
}

void PropertyGrid::setSectionExpanded(int row, bool expanded)
{
    if (row < 0 || row >= (int) rows_.size() || rows_[row].type != PropType::Section) return;
    PropSection& d = std::get<PropSection>(rows_[row].data);
    if (d.expanded == expanded) return;
    d.expanded = expanded;
    visDirty_ = true;
    clampScroll();
    invalidateLayout();
    markDirty();
}

int PropertyGrid::rowAt(float y) const
{
    const Rect abs = absoluteRect();
    if (y < abs.y || y >= abs.y + gridHeight()) return -1;
    return hitRow(y - abs.y);
}

bool PropertyGrid::rowRect(int row, Rect& out) const
{
    const auto& vis = visibleRows();
    for (int i = 0; i < (int) vis.size(); ++i)
    {
        if (vis[i] != row) continue;
        const Rect abs = absoluteRect();
        const float y = static_cast<float>(i) * rowHeight_ - scrollOffset_;
        if (y + rowHeight_ <= 0.0f || y >= gridHeight()) return false;
        out = Rect{ abs.x, abs.y + y, abs.w, rowHeight_ };
        return true;
    }
    return false;
}

bool PropertyGrid::visibleRowRect(int row, Rect& out) const
{
    Rect whole;
    if (!rowRect(row, whole)) return false;
    const Rect abs = absoluteRect();
    const float top = std::max(whole.y, abs.y);
    const float bottom = std::min(whole.y + whole.h, abs.y + gridHeight());
    if (!(bottom > top)) return false;
    out = { whole.x, top, whole.w, bottom - top };
    return true;
}

const String& PropertyGrid::rowName(int row) const
{
    static const String none;
    return row >= 0 && row < static_cast<int>(rows_.size()) ? rows_[row].name : none;
}

bool PropertyGrid::rowValueText(int row, String& out) const
{
    if (row < 0 || row >= static_cast<int>(rows_.size())) return false;
    const PropRow& r = rows_[row];
    out.clear();
    const auto number = [&out](float value)
    {
        char text[48];
        numtext::cformat(text, sizeof(text), "%g", value);
        out += text;
    };
    switch (r.type)
    {
        case PropType::String:
            out = std::get<PropString>(r.data).value;
            return true;
        case PropType::Float:
            number(std::get<PropFloat>(r.data).value);
            return true;
        case PropType::Int:
        {
            char text[16];
            snprintf(text, sizeof(text), "%d", std::get<PropInt>(r.data).value);
            out = text;
            return true;
        }
        case PropType::Bool:
            out = std::get<PropBool>(r.data).value ? "true" : "false";
            return true;
        case PropType::Color:
        {
            const Color& c = std::get<PropColor>(r.data).value;
            char text[20];
            snprintf(text, sizeof(text), "#%02X%02X%02X", c.r, c.g, c.b);
            out = text;
            return true;
        }
        case PropType::Combo:
        {
            const PropCombo& d = std::get<PropCombo>(r.data);
            if (d.index >= 0 && d.index < static_cast<int>(d.options.size()))
                out = d.options[d.index];
            return true;
        }
        case PropType::Vec2:
        case PropType::Vec3:
        case PropType::Vec4:
        {
            const PropVec& d = std::get<PropVec>(r.data);
            for (int i = 0; i < d.components; ++i)
            {
                if (i) out += ", ";
                number(d.value[i]);
            }
            return true;
        }
        case PropType::Range:
        {
            const PropRange& d = std::get<PropRange>(r.data);
            number(d.lo);
            out += " - ";
            number(d.hi);
            return true;
        }
        default:
            return false;
    }
}

void PropertyGrid::clampScroll()
{
    scrollOffset_ = clamp(scrollOffset_, 0.f, maxScroll());
}

void PropertyGrid::scrollToRow(int row)
{
    const auto& vis = visibleRows();
    for (int i = 0; i < (int) vis.size(); ++i)
    {
        if (vis[i] != row) continue;
        const float top = static_cast<float>(i) * rowHeight_, room = gridHeight();
        if (top < scrollOffset_) scrollOffset_ = top;
        else if (top + rowHeight_ > scrollOffset_ + room)
            scrollOffset_ = top + rowHeight_ - room;
        break;
    }
    clampScroll();
    markDirty();
}

void PropertyGrid::setFilter(const String& text)
{
    if (text == filter_) return;
    if (editing_)
    {
        WidgetApp& app = WidgetApp::instance();
        const uint32_t seen = app.deletions();
        commitEdit();
        if (app.hasGone(this, seen)) return;
        if (editing_) cancelEdit(); // (not a number)
    }
    filter_ = text;
    visDirty_ = true;
    scrollOffset_ = 0.f;
    hoveredRow_ = hoveredReset_ = hoveredAction_ = -1;
    if (selectedRow_ >= 0) scrollToRow(selectedRow_);
    markDirty();
}

bool PropertyGrid::sectionExpanded(int row) const
{
    return row >= 0 && row < (int) rows_.size() && rows_[row].type == PropType::Section &&
           std::get<PropSection>(rows_[row].data).expanded;
}

void PropertyGrid::toggleSection(int row)
{
    if (!filter_.empty()) return; // (the filter says what is open)
    const bool open = !sectionExpanded(row);
    setSectionExpanded(row, open);
    sectionToggled.emit(row, open); // (last)
}

bool PropertyGrid::revealRow(int row)
{
    if (row < 0 || row >= (int) rows_.size()) return false;
    if (rows_[row].type != PropType::Section)
        for (int i = row - 1; i >= 0; --i)
            if (rows_[i].type == PropType::Section)
            {
                setSectionExpanded(i, true);
                break;
            }
    scrollToRow(row);
    Rect r;
    return rowRect(row, r);
}

void PropertyGrid::setResetButtons(bool on)
{
    if (resetButtons_ == on) return;
    resetButtons_ = on;
    hoveredReset_ = -1;
    markDirty();
}

bool PropertyGrid::hasReset(int row) const
{
    return resetButtons_ && rowMarked(row) && rows_[row].type != PropType::Section && rows_[row].type != PropType::Separator;
}

bool PropertyGrid::resetRect(int row, Rect& out) const
{
    if (!hasReset(row) || !rowRect(row, out)) return false;
    out.x += out.w * labelRatio_ - kResetW;
    out.w = kResetW;
    return true;
}

Widget::Vec2f PropertyGrid::sizeHint() const
{
    return { 280.f, std::max(100.f, visibleTotalHeight() + descHeight_) };
}

void PropertyGrid::spinStep(int row, int dir)
{
    if (row < 0 || row >= (int) rows_.size()) return;
    WidgetApp& app = WidgetApp::instance();
    const uint32_t seen = app.deletions();
    const uint32_t generation = generation_;
    auto& r = rows_[row];
    if (r.type == PropType::Int)
    {
        auto& d = std::get<PropInt>(r.data);
        int step = std::max(1, (d.max - d.min) / 100);
        d.value = held(d.value + dir * step, d.min, d.max, d.spin);
        if (d.onChange) d.onChange(d.value);
    }
    else if (r.type == PropType::Float)
    {
        auto& d = std::get<PropFloat>(r.data);
        float step = (d.max - d.min) / 100.f;
        d.value = held(d.value + dir * step, d.min, d.max, d.spin);
        if (d.onChange) d.onChange(d.value);
    }
    if (left(this, seen, generation)) return; // (the row's callback took the grid out of the tree: see WidgetApp::hasGone)
    markDirty();
    propertyChanged.emit(row); // (last)
}

// One step of one end of a range from the keys: the end last taken with the mouse (the lower one for a row reached by the
// keys), or the other one.
void PropertyGrid::nudgeRange(int row, int dir, bool coarse, bool other)
{
    scrollToRow(row);
    auto& r = rows_[row];
    auto& d = std::get<PropRange>(r.data);
    const float step = (r.dragStep > 0.0f ? r.dragStep : (d.max - d.min) / 100.0f) * (coarse ? 10.0f : 1.0f);
    const bool upper = (rangeHandle_ == 1) != other;
    float& value = upper ? d.hi : d.lo;
    const float next = clamp(value + static_cast<float>(dir) * step, upper ? d.lo : d.min, upper ? d.max : d.hi);
    if (!(fabsf(next) <= 3.402823e38f) || next == value) return; // (NaN and infinities too)
    value = next;
    markDirty();
    WidgetApp& app = WidgetApp::instance();
    const uint32_t seen = app.deletions();
    const uint32_t generation = generation_;
    if (d.onChange) d.onChange(d.lo, d.hi);
    if (left(this, seen, generation)) return; // (the row's callback took the grid out of the tree or the row out of the grid)
    propertyChanged.emit(row); // (last)
}

void PropertyGrid::startEdit(int row)
{
    if (row < 0 || row >= (int) rows_.size()) return;
    auto& r = rows_[row];
    if (r.type == PropType::Float || r.type == PropType::Int) return; // the SpinSlider types it
    editing_ = true;
    activeRow_ = row;
    switch (r.type)
    {
        case PropType::String:
            editBuf_ = std::get<PropString>(r.data).value;
            break;
        case PropType::Vec2:
        case PropType::Vec3:
        case PropType::Vec4:
        {
            char b[48];
            snprintf(b, sizeof(b), "%.9g", std::get<PropVec>(r.data).value[dragComponent_]);
            numtext::pointToDot(b, strlen(b)); // (what is edited has a '.', whatever the locale of the program writes)
            editBuf_ = b;
            break;
        }
        default:
            editing_ = false;
            return;
    }
    // Selected as a whole: what is typed takes its place.
    editCursor_ = static_cast<int>(editBuf_.size());
    editAnchor_ = 0;
    editTouched_ = false;
    editScroll_ = 0.f;
    markDirty();
}

bool PropertyGrid::clipHasSelection() const
{
    return !editBuf_.empty();
}

bool PropertyGrid::clipHasText() const
{
    return !editBuf_.empty();
}

String PropertyGrid::clipSelection() const
{
    if (editAnchor_ == editCursor_) return editBuf_;
    const int from = editAnchor_ < editCursor_ ? editAnchor_ : editCursor_;
    const int to = editAnchor_ < editCursor_ ? editCursor_ : editAnchor_;
    return editBuf_.substr(static_cast<size_t>(from), static_cast<size_t>(to - from));
}

bool PropertyGrid::eraseEditSelection()
{
    if (editAnchor_ == editCursor_) return false;
    const int from = editAnchor_ < editCursor_ ? editAnchor_ : editCursor_;
    const int to = editAnchor_ < editCursor_ ? editCursor_ : editAnchor_;
    editBuf_.erase(static_cast<size_t>(from), static_cast<size_t>(to - from));
    editCursor_ = editAnchor_ = from;
    editTouched_ = true;
    markDirty();
    return true;
}

void PropertyGrid::clipReplaceSelection(const String& text)
{
    const bool erased = eraseEditSelection();
    if (!erased || !text.empty()) LineClipTarget::clipReplaceSelection(text);
    editAnchor_ = editCursor_;
    editTouched_ = true;
}

void PropertyGrid::clipSelectAll()
{
    editAnchor_ = 0;
    editCursor_ = static_cast<int>(editBuf_.size());
    markDirty();
}

void PropertyGrid::moveEditCursor(int offset, bool extend)
{
    editCursor_ = offset;
    if (!extend) editAnchor_ = offset;
    markDirty();
}

// A value that was typed and left is taken, as with Enter; a field only looked at, and a text that is
// no number, are dropped.
void PropertyGrid::onFocusLost()
{
    Widget::onFocusLost();
    WidgetApp& app = WidgetApp::instance();
    if (!editing_ || app.refocusing()) return;
    leaveEdit();
}

void PropertyGrid::leaveEdit()
{
    WidgetApp& app = WidgetApp::instance();
    const uint32_t seen = app.deletions();
    if (editTouched_) commitEdit();
    if (app.hasGone(this, seen)) return;
    if (editing_) cancelEdit();
}

void PropertyGrid::commitEdit()
{
    if (!editing_ || activeRow_ < 0) return;
    WidgetApp& app = WidgetApp::instance();
    const uint32_t seen = app.deletions();
    const uint32_t generation = generation_;
    auto& r = rows_[activeRow_];
    // The number as a person typed it ('.' or ',' for the decimal point, see numtext::parseDecimal); text that is not one keeps the editor open. It is
    // brought into the row's own [min, max] below, so a value that is too big or too small for the row (or for an int) shows the limit.
    double typed = 0.0;
    if (r.type != PropType::String && !numtext::parseExpression(editBuf_, typed)) return;
    switch (r.type)
    {
        case PropType::String:
        {
            auto& d = std::get<PropString>(r.data);
            d.value = editBuf_;
            if (d.onChange) d.onChange(d.value);
            break;
        }
        case PropType::Float:
        {
            auto& d = std::get<PropFloat>(r.data);
            d.value = static_cast<float>(typed < d.min ? d.min : (typed > d.max ? d.max : typed)); // (limited as a double: 1e300 is not a float)
            if (d.onChange) d.onChange(d.value);
            break;
        }
        case PropType::Int:
        {
            auto& d = std::get<PropInt>(r.data);
            // (cut toward zero, in the double: a number past the int is the limit of the row, not a wrapped int)
            const double limited = typed < static_cast<double>(d.min) ? static_cast<double>(d.min) : (typed > static_cast<double>(d.max) ? static_cast<double>(d.max) : typed);
            d.value = clamp(static_cast<int>(limited), d.min, d.max);
            if (d.onChange) d.onChange(d.value);
            break;
        }
        case PropType::Vec2:
        case PropType::Vec3:
        case PropType::Vec4:
        {
            auto& d = std::get<PropVec>(r.data);
            d.value[dragComponent_] = static_cast<float>(typed < d.min ? d.min : (typed > d.max ? d.max : typed));
            if (d.integer) d.value[dragComponent_] = roundf(d.value[dragComponent_]);
            if (r.type == PropType::Vec2 && d.onChange2) d.onChange2(d.value[0], d.value[1]);
            if (r.type == PropType::Vec3 && d.onChange3)
                d.onChange3(d.value[0], d.value[1], d.value[2]);
            if (r.type == PropType::Vec4 && d.onChange4)
                d.onChange4(d.value[0], d.value[1], d.value[2], d.value[3]);
            break;
        }
        default:
            break;
    }
    // (the row's callback and propertyChanged are handlers that may take the grid out of the tree: nothing of it is touched
    // after one that did, see WidgetApp::hasGone)
    if (left(this, seen, generation)) return;
    propertyChanged.emit(activeRow_);
    if (left(this, seen, generation)) return;
    editing_ = false;
    activeRow_ = -1;
    markDirty();
}

// Tab in a vector: the number is taken and the next one opens
void PropertyGrid::tabFromEdit(int dir)
{
    if (activeRow_ < 0 || activeRow_ >= (int) rows_.size()) return;
    const int row = activeRow_;
    const PropType type = rows_[row].type;
    const bool vec = type == PropType::Vec2 || type == PropType::Vec3 || type == PropType::Vec4;
    const int next = dragComponent_ + dir;
    const bool within = vec && next >= 0 && next < std::get<PropVec>(rows_[row].data).components;
    WidgetApp& app = WidgetApp::instance();
    const uint32_t seen = app.deletions();
    const uint32_t generation = generation_;
    commitEdit();
    if (left(this, seen, generation) || editing_ || app.focused() != this) return;
    if (!within)
    {
        tabFromRow(row, dir); // (last)
        return;
    }
    dragComponent_ = next;
    startEdit(row);
}

void PropertyGrid::tabFromSpin(int row, int dir)
{
    if (row < 0 || row >= (int) rows_.size()) return;
    SpinSlider* spin = rows_[row].type == PropType::Int ? std::get<PropInt>(rows_[row].data).spin
                                                        : std::get<PropFloat>(rows_[row].data).spin;
    WidgetApp& app = WidgetApp::instance();
    const uint32_t seen = app.deletions();
    const uint32_t generation = generation_;
    spin->evaluateInputText();
    if (left(this, seen, generation)) return;
    spinFromKeys_ = false;
    app.setFocused(this);
    if (left(this, seen, generation)) return;
    tabFromRow(row, dir); // (last)
}

void PropertyGrid::tabFromRow(int row, int dir)
{
    if (!openNextRow(row, dir)) leaveByTab(dir);
}

// Opens the editable row that comes after `from` in that direction; with no `from`, the first one
// or the last.
bool PropertyGrid::openNextRow(int from, int dir)
{
    const auto& vis = visibleRows();
    const int count = static_cast<int>(vis.size());
    int at = dir > 0 ? -1 : count;
    if (from >= 0)
    {
        at = 0;
        while (at < count && vis[at] != from) ++at;
        if (at == count) return false;
    }
    for (int i = at + dir; i >= 0 && i < count; i += dir)
    {
        const int row = vis[i];
        const PropType type = rows_[row].type;
        const bool number = type == PropType::Float || type == PropType::Int;
        const bool vec = type == PropType::Vec2 || type == PropType::Vec3 || type == PropType::Vec4;
        if (!number && !vec && type != PropType::String) continue;
        if (number)
        {
            const SpinSlider* spin = type == PropType::Int
                                             ? std::get<PropInt>(rows_[row].data).spin
                                             : std::get<PropFloat>(rows_[row].data).spin;
            if (spin->readOnly() || !spin->isEnabledInTree()) continue;
        }
        selectedRow_ = row;
        rangeHandle_ = 0;
        WidgetApp& app = WidgetApp::instance();
        if (app.focused() != this)
        {
            const uint32_t seen = app.deletions();
            const uint32_t generation = generation_;
            app.setFocused(this);
            if (left(this, seen, generation)) return true;
        }
        scrollToRow(row);
        markDirty();
        if (number)
        {
            activateRow(row);
            return true;
        }
        if (vec) dragComponent_ = dir > 0 ? 0 : std::get<PropVec>(rows_[row].data).components - 1;
        startEdit(row);
        return true;
    }
    return false;
}

// The normal focus change, past the fields of the grid itself; a grid it lands on is opened at its
// near end.
void PropertyGrid::leaveByTab(int dir)
{
    Widget* from = this;
    if (dir > 0)
        for (Widget* child: children())
            if (child->isVisible() && child->isEnabled() && child->acceptsFocus() &&
                    child->isTabStop())
                from = child;
    WidgetApp& app = WidgetApp::instance();
    const uint32_t seen = app.deletions();
    const uint32_t generation = generation_;
    app.focusNeighbor(from, dir < 0);
    if (left(this, seen, generation)) return;
    Widget* to = app.focused();
    if (!to) return;
    PropertyGrid* grid = widget_cast<PropertyGrid>(to);
    SpinSlider* spin = nullptr;
    if (!grid)
    {
        spin = widget_cast<SpinSlider>(to);
        if (spin) grid = widget_cast<PropertyGrid>(to->parent());
    }
    if (!grid) return;
    if (spin) spin->cancelOpen();
    if (grid != this) grid->openNextRow(-1, dir); // (last)
    else if (spin)
        app.setFocused(this);
}

int PropertyGrid::editOffsetAt(float x) const
{
    // the gap between letters nearest to x, as TextInput places its caret
    const float at = x - editFieldX_ - kEditPad + editScroll_;
    WidgetApp& app = WidgetApp::instance();
    float edge = 0.f;
    size_t byte = 0;
    while (byte < editBuf_.size())
    {
        const size_t next = utf8NextOffset(editBuf_, byte);
        const float w = app.textWidth(editBuf_.substr(byte, next - byte).c_str(), app.font());
        if (at < edge + w * 0.5f) break;
        edge += w;
        byte = next;
    }
    return static_cast<int>(byte);
}

void PropertyGrid::pressInEdit(const MouseEvent& e, float boxX)
{
    editFieldX_ = boxX;
    if (e.clickCount == 2) clipSelectAll();
    else
    {
        moveEditCursor(editOffsetAt(e.x), false);
        textDragging_ = true;
    }
}

void PropertyGrid::cancelEdit()
{
    editing_ = false;
    activeRow_ = -1;
    markDirty();
}

// ── Paint ────────────────────────────────────────────────────────────────

void PropertyGrid::paintRow(PaintContext& ctx, const Rect& abs, int idx, float y)
{
    const auto& t = Theme::instance();
    const auto& row = rows_[idx];
    float labelW = abs.w * labelRatio_;
    float valueX = abs.x + labelW;
    float valueW = abs.w - labelW - actionsWidth(row);

    ctx.font.SetFontSize(t.fontSize);
    ctx.font.SetBatch(&ctx.text);
    float asc = ctx.font.GetAscender();
    float textY = y + (rowHeight_ - t.fontSize) * 0.5f + asc;
    // The texts of a row are cut with "..." to their room (the name to its column, a value to its box),
    // each with the memo of its place: a text that has not changed is not measured again.
    const uint32_t fontId = ctx.fontStamp().id;
    if (memos_.size() < rows_.size() * kMemosPerRow) memos_.resize(rows_.size() * kMemosPerRow);
    ElideMemo* const memo = &memos_[static_cast<size_t>(idx) * kMemosPerRow];

    const auto paintActions = [&]()
    {
        float x = abs.x + abs.w - actionsWidth(row);
        for (size_t i = 0; i < row.actions.size(); ++i, x += kActionWidth)
        {
            if (hoveredRow_ == idx && hoveredAction_ == static_cast<int>(i))
            {
                ctx.fill.SetColor(t.buttonHover.r, t.buttonHover.g, t.buttonHover.b, t.buttonHover.a);
                ctx.fillRoundedRect(x, y + 1.f, kActionWidth, rowHeight_ - 2.f, 3.f);
            }
            ctx.drawIcon(row.actions[i].icon, x + (kActionWidth - 16.f) * 0.5f, y + (rowHeight_ - 16.f) * 0.5f, 16.f, t.iconColor);
        }
        if (!row.actions.empty()) ctx.font.SetBatch(&ctx.text);
    };

    // ── Section header ───────────────────────────────────────────────────
    if (row.type == PropType::Section)
    {
        auto& ds = std::get<PropSection>(row.data);
        Color bg = t.collapsibleHeaderBg;
        if (hoveredRow_ == idx)
        {
            bg.r = std::min(255, bg.r + 12);
            bg.g = std::min(255, bg.g + 12);
            bg.b = std::min(255, bg.b + 12);
        }
        ctx.fill.SetColor(bg.r, bg.g, bg.b, bg.a);
        ctx.fillRect(abs.x, y, abs.w, rowHeight_);
        float ts = 7.f, tx = abs.x + 6.f, tcy = y + rowHeight_ * 0.5f;
        ctx.fill.SetColor(t.textColor.r, t.textColor.g, t.textColor.b, t.textColor.a);
        if (ds.expanded || !filter_.empty())
            ctx.fillTriangle(tx, tcy - ts * 0.35f, tx + ts, tcy - ts * 0.35f, tx + ts * 0.5f,
                    tcy + ts * 0.5f);
        else
            ctx.fillTriangle(tx + 1, tcy - ts * 0.5f, tx + 1, tcy + ts * 0.5f, tx + ts, tcy);
        ctx.font.SetColor(t.textColor);
        float nameX = tx + ts + 4.f;
        if (ds.icon != IconId::None)
        {
            const float size = rowHeight_ - 8.f;
            ctx.drawIcon(ds.icon, nameX + 1.f, y + 4.f, size, ds.tint);
            nameX += size + 7.f;
        }
        paintActions();
        ctx.font.SetColor(t.textColor);
        ctx.printElided({ nameX, y, abs.x + abs.w - actionsWidth(row) - kTextPad - nameX, rowHeight_ }, row.name, textY, asc, memo[kName], fontId);
        return;
    }

    // Row highlight
    if (idx == selectedRow_)
    {
        ctx.fill.SetColor(t.selectionColor.r, t.selectionColor.g, t.selectionColor.b,
                t.selectionColor.a);
        ctx.fillRect(abs.x, y, abs.w, rowHeight_);
    }
    else if (idx == hoveredRow_)
    {
        ctx.fill.SetColor(t.buttonHover.r, t.buttonHover.g, t.buttonHover.b, 30);
        ctx.fillRect(abs.x, y, abs.w, rowHeight_);
    }
    if (idx % 2 == 0 && idx != selectedRow_)
    {
        ctx.fill.SetColor(0, 0, 0, 10);
        ctx.fillRect(abs.x, y, abs.w, rowHeight_);
    }

    if (row.marked)
    {
        ctx.fill.SetColor(t.focusColor.r, t.focusColor.g, t.focusColor.b, 255);
        ctx.fillRect(abs.x, y + 1.0f, 3.0f, rowHeight_ - 2.0f);
    }

    if (row.changed)
    {
        const float middle = labelInset_ * 0.5f + 1.f;
        const bool arrow = idx == hoveredRow_ && resetIcon_ != IconId::None;
        const float size = std::min(labelInset_ - 2.f, 14.f);
        if (arrow && size > 6.f)
            ctx.drawIcon(resetIcon_, abs.x + middle - size * 0.5f, y + (rowHeight_ - size) * 0.5f, size, t.iconColor);
        else
        {
            ctx.fill.SetColor(t.focusColor.r, t.focusColor.g, t.focusColor.b, 255);
            ctx.fill.Circle(abs.x + middle, y + rowHeight_ * 0.5f, 2.5f, true);
        }
        ctx.font.SetBatch(&ctx.text);
    }

    paintActions();

    // Label
    ctx.font.SetColor(idx == selectedRow_ ? t.selectionText : t.textColor);
    const bool reset = hasReset(idx);
    ctx.printElided({ abs.x + labelInset_, y, labelW - labelInset_ - (reset ? kResetW : kTextPad), rowHeight_ }, row.name, textY, asc, memo[kName], fontId);
    if (reset)
    {
        const float size = t.fontSize;
        Color tint = idx == selectedRow_ ? t.selectionText : t.iconColor;
        if (hoveredReset_ != idx) tint.a = static_cast<uint8_t>(tint.a * 0.6f);
        ctx.drawIcon(IconId::Refresh, valueX - kResetW + (kResetW - size) * 0.5f, y + (rowHeight_ - size) * 0.5f, size, tint);
    }

    // Column separator
    ctx.line.SetColor(t.borderColor.r, t.borderColor.g, t.borderColor.b, 50);
    ctx.drawLine(valueX, y, valueX, y + rowHeight_);

    float pad = 4.f, valTextX = valueX + pad, valW = valueW - pad * 2;

    // ── Editing ──────────────────────────────────────────────────────────
    if (editing_ && activeRow_ == idx)
    {
        if (row.type == PropType::Vec2 || row.type == PropType::Vec3 || row.type == PropType::Vec4)
        {
            const int count = std::get<PropVec>(row.data).components;
            const float componentWidth = (valW - 2.0f * (count - 1)) / count;
            valTextX += dragComponent_ * (componentWidth + 2.0f);
            valW = componentWidth;
        }
        ctx.fill.SetColor(t.inputBg.r, t.inputBg.g, t.inputBg.b, t.inputBg.a);
        ctx.fillRect(valTextX, y + 1, valW, rowHeight_ - 2);
        ctx.line.SetColor(t.focusColor.r, t.focusColor.g, t.focusColor.b, t.focusColor.a);
        ctx.lineRect(valTextX, y + 1, valW, rowHeight_ - 2);
        ctx.font.SetColor(t.inputText);
        // the text is cut at the box and moved to the left as far as the cursor needs to stay in it
        paintEditText(ctx, editBuf_, editCursor_, editScroll_, valTextX, valW, y, rowHeight_, textY, asc,
                editAnchor_);
        return;
    }

    auto scratch = [this](const char* text) -> const String&
    {
        textScratch_.assign(text, strlen(text));
        return textScratch_;
    };

    // ── Slider helper ────────────────────────────────────────────────────
    auto drawSliderBar = [&](float sx, float sy, float sw, float sh, float val, float mn, float mxa,
                                 const String& label, ElideMemo& labelMemo, Color barCol)
    {
        ctx.fill.SetColor(t.inputBg.r, t.inputBg.g, t.inputBg.b, t.inputBg.a);
        ctx.fillRect(sx, sy, sw, sh);
        float ratio = (mxa - mn > 0.0001f) ? clamp((val - mn) / (mxa - mn), 0.f, 1.f) : 0.f;
        ctx.fill.SetColor(barCol.r, barCol.g, barCol.b, barCol.a);
        ctx.fillRect(sx, sy, sw * ratio, sh);
        ctx.line.SetColor(t.inputBorder.r, t.inputBorder.g, t.inputBorder.b, t.inputBorder.a);
        ctx.lineRect(sx, sy, sw, sh);
        ctx.font.SetColor(t.prop.sliderText);
        ctx.printElided({ sx + 3, sy, sw - 6, sh }, label, sy + (sh - t.fontSize) * 0.5f + asc, asc, labelMemo, fontId);
    };

    switch (row.type)
    {
        case PropType::String:
        {
            auto& d = std::get<PropString>(row.data);
            ctx.fill.SetColor(t.inputBg.r, t.inputBg.g, t.inputBg.b, t.inputBg.a);
            ctx.fillRect(valTextX, y + 2, valW, rowHeight_ - 4);
            ctx.line.SetColor(t.inputBorder.r, t.inputBorder.g, t.inputBorder.b, t.inputBorder.a);
            ctx.lineRect(valTextX, y + 2, valW, rowHeight_ - 4);
            ctx.font.SetColor(t.prop.stringValue);
            ctx.printElided({ valTextX + 3, y, valW - 6, rowHeight_ }, d.value, textY, asc, memo[kValue], fontId);
            break;
        }
        case PropType::Float:
        case PropType::Int:
            break; // the SpinSlider child paints the number
        case PropType::Bool:
        {
            auto& d = std::get<PropBool>(row.data);
            float bs = 14.f, bx = valTextX, by = y + (rowHeight_ - bs) * 0.5f;
            ctx.fill.SetColor(t.inputBg.r, t.inputBg.g, t.inputBg.b, t.inputBg.a);
            ctx.fillRect(bx, by, bs, bs);
            ctx.line.SetColor(t.inputBorder.r, t.inputBorder.g, t.inputBorder.b, t.inputBorder.a);
            ctx.lineRect(bx, by, bs, bs);
            if (d.value)
            {
                ctx.line.SetColor(t.checkMark.r, t.checkMark.g, t.checkMark.b, t.checkMark.a);
                ctx.drawLine(bx + 3, by + bs * 0.5f, bx + bs * 0.4f, by + bs - 3);
                ctx.drawLine(bx + bs * 0.4f, by + bs - 3, bx + bs - 3, by + 3);
            }
            break;
        }
        case PropType::Color:
        {
            auto& d = std::get<PropColor>(row.data);
            float sh2 = rowHeight_ - 6.f, sw2 = std::min(valW, sh2 * 3.f), sy2 = y + 3.f;
            ctx.fill.SetColor(d.value.r, d.value.g, d.value.b, d.value.a);
            ctx.fillRect(valTextX, sy2, sw2, sh2);
            ctx.line.SetColor(t.borderColor.r, t.borderColor.g, t.borderColor.b, t.borderColor.a);
            ctx.lineRect(valTextX, sy2, sw2, sh2);
            char buf[20];
            snprintf(buf, 20, "#%02X%02X%02X", d.value.r, d.value.g, d.value.b);
            ctx.font.SetColor(t.prop.colorHex);
            const float hexX = valTextX + sw2 + 4.f;
            ctx.printElided({ hexX, y, valTextX + valW - hexX, rowHeight_ }, scratch(buf), textY, asc, memo[kValue], fontId);
            break;
        }
        case PropType::Combo:
        {
            auto& d = std::get<PropCombo>(row.data);
            ctx.fill.SetColor(t.inputBg.r, t.inputBg.g, t.inputBg.b, t.inputBg.a);
            ctx.fillRect(valTextX, y + 2, valW, rowHeight_ - 4);
            ctx.line.SetColor(t.inputBorder.r, t.inputBorder.g, t.inputBorder.b, t.inputBorder.a);
            ctx.lineRect(valTextX, y + 2, valW, rowHeight_ - 4);
            const String& txt =
                    (d.index >= 0 && d.index < (int) d.options.size()) ? d.options[d.index] : "";
            ctx.font.SetColor(t.prop.comboValue);
            float ax = valueX + valueW - 14.f, ay = y + rowHeight_ * 0.5f;
            // the text ends before the arrow
            ctx.printElided({ valTextX + 3, y, ax - 4.f - (valTextX + 3), rowHeight_ }, txt, textY, asc, memo[kValue], fontId);
            ctx.fill.SetColor(t.textColor.r, t.textColor.g, t.textColor.b, t.textColor.a);
            ctx.fillTriangle(ax, ay - 3, ax + 8, ay - 3, ax + 4, ay + 3);
            break;
        }
        case PropType::Vec2:
        case PropType::Vec3:
        case PropType::Vec4:
        {
            auto& d = std::get<PropVec>(row.data);
            int nc = d.components;
            static const Color ccs[] = { { 180, 60, 60, 200 }, { 60, 140, 60, 200 },
                { 60, 80, 180, 200 }, { 140, 120, 60, 200 } };
            float gap = 2.f, compW = (valW - gap * (nc - 1)) / nc;
            for (int c = 0; c < nc; ++c)
            {
                float cx2 = valTextX + c * (compW + gap);
                if (row.dragStep > 0.0f)
                {
                    // A drag that is by the pixel has no range to show: the number has the whole box.
                    paintNumber(ctx, { cx2, y + 2, compW, rowHeight_ - 4 }, d, c, textY);
                    continue;
                }
                char buf[32];
                if (d.integer)
                    numtext::cformat(buf, 32, "%s %d", d.labels[c], static_cast<int>(lroundf(d.value[c])));
                else
                    numtext::cformat(buf, 32, "%s %.1f", d.labels[c], d.value[c]);
                Color bc = ccs[c];
                if (draggingSlider_ && activeRow_ == idx && dragComponent_ == c)
                    bc = Color(std::min(255, bc.r + 30), std::min(255, bc.g + 30),
                            std::min(255, bc.b + 30), 220);
                drawSliderBar(cx2, y + 2, compW, rowHeight_ - 4, d.value[c], d.min, d.max, scratch(buf), memo[kValue + c], bc);
            }
            break;
        }
        case PropType::Button:
        {
            Color bc = (hoveredRow_ == idx) ? t.buttonHover : t.buttonNormal;
            ctx.fill.SetColor(bc.r, bc.g, bc.b, bc.a);
            ctx.fillRoundedRect(valTextX, y + 2, valW, rowHeight_ - 4, 3.f);
            ctx.line.SetColor(t.borderColor.r, t.borderColor.g, t.borderColor.b, t.borderColor.a);
            ctx.lineRoundedRect(valTextX, y + 2, valW, rowHeight_ - 4, 3.f);
            const IconId icon = std::get<PropButton>(row.data).icon;
            const float iconW = icon != IconId::None ? 22.f : 0.f;
            float tw = ctx.font.GetTextWidth(row.name.c_str());
            const float textX = valTextX + std::max(3.f, (valW - tw - iconW) * 0.5f);
            if (icon != IconId::None)
            {
                ctx.drawIcon(icon, textX, y + (rowHeight_ - 16.f) * 0.5f, 16.f, t.iconColor);
                ctx.font.SetBatch(&ctx.text);
            }
            ctx.font.SetColor(t.textColor);
            ctx.printElided({ textX + iconW, y, valTextX + valW - textX - iconW, rowHeight_ }, row.name, textY, asc, memo[kValue], fontId);
            break;
        }
        case PropType::Separator:
        {
            float ly = y + rowHeight_ * 0.5f;
            ctx.line.SetColor(t.borderColor.r, t.borderColor.g, t.borderColor.b, t.borderColor.a);
            ctx.drawLine(abs.x + 4.f, ly, abs.x + abs.w - 4.f, ly);
            break;
        }
        case PropType::Range:
        {
            auto& d = std::get<PropRange>(row.data);
            float range = d.max - d.min;
            float rlo = (range > 0.0001f) ? (d.lo - d.min) / range : 0.f;
            float rhi = (range > 0.0001f) ? (d.hi - d.min) / range : 1.f;
            rlo = clamp(rlo, 0.f, 1.f);
            rhi = clamp(rhi, 0.f, 1.f);
            float barY2 = y + 2, barH2 = rowHeight_ - 4;
            ctx.fill.SetColor(t.inputBg.r, t.inputBg.g, t.inputBg.b, t.inputBg.a);
            ctx.fillRect(valTextX, barY2, valW, barH2);
            float loX = valTextX + rlo * valW, hiX = valTextX + rhi * valW;
            Color bc(80, 140, 180, 200);
            if (draggingSlider_ && activeRow_ == idx) bc = Color(100, 170, 210, 230);
            else if (hoveredRow_ == idx)
                bc = Color(90, 155, 195, 215);
            ctx.fill.SetColor(bc.r, bc.g, bc.b, bc.a);
            ctx.fillRect(loX, barY2, hiX - loX, barH2);
            ctx.fill.SetColor(220, 220, 220, 240);
            ctx.fillRect(loX - 1.5f, barY2, 3.f, barH2);
            ctx.fillRect(hiX - 1.5f, barY2, 3.f, barH2);
            ctx.line.SetColor(t.inputBorder.r, t.inputBorder.g, t.inputBorder.b, t.inputBorder.a);
            ctx.lineRect(valTextX, barY2, valW, barH2);
            char buf[48];
            numtext::cformat(buf, 48, "%.1f - %.1f", d.lo, d.hi);
            ctx.font.SetColor(t.prop.sliderText);
            ctx.printElided({ valTextX + 3, y, valW - 6, rowHeight_ }, scratch(buf), textY, asc, memo[kValue], fontId);
            break;
        }
        default:
            break;
    }
}

// The number of a component at the right of its box, with the decimals there is room for and the letter while there is
// room for it too: it is never cut.
void PropertyGrid::paintNumber(PaintContext& ctx, const Rect& box, const PropVec& data, int component, float textY)
{
    static const Color kEdges[] = { { 214, 84, 84, 255 }, { 92, 176, 92, 255 }, { 92, 124, 230, 255 }, { 190, 160, 80, 255 } };
    const auto& t = Theme::instance();
    ctx.fill.SetColor(t.inputBg.r, t.inputBg.g, t.inputBg.b, t.inputBg.a);
    ctx.fillRect(box.x, box.y, box.w, box.h);
    ctx.line.SetColor(t.inputBorder.r, t.inputBorder.g, t.inputBorder.b, t.inputBorder.a);
    ctx.lineRect(box.x, box.y, box.w, box.h);
    const Color& edge = kEdges[component];
    ctx.fill.SetColor(edge.r, edge.g, edge.b, edge.a);
    ctx.fillRect(box.x, box.y, 3.f, box.h);

    const float left = box.x + 6.f, right = box.x + box.w - 4.f;
    char text[48];
    float width = 0.f;
    for (int decimals = data.integer ? 0 : 3; decimals >= 0; --decimals)
    {
        int length = numtext::fixedInto(text, sizeof(text), data.value[component], decimals);
        if (length >= static_cast<int>(sizeof(text))) length = numtext::generalInto(text, sizeof(text), data.value[component], 4);
        else if (decimals > 0)
        {
            while (text[length - 1] == '0') --length;
            if (text[length - 1] == '.') --length;
            text[length] = '\0';
        }
        if (strcmp(text, "-0") == 0) strcpy(text, "0");
        width = ctx.font.GetTextWidth(text);
        if (width <= right - left) break;
    }
    if (width > right - left)
    {
        numtext::generalInto(text, sizeof(text), data.value[component], 2);
        width = ctx.font.GetTextWidth(text);
    }
    const char* label = data.labels[component];
    if (ctx.font.GetTextWidth(label) + 4.f + width <= right - left)
    {
        ctx.font.SetColor(t.textSecondary);
        ctx.font.Print(label, left, textY);
    }
    ctx.font.SetColor(t.inputText);
    ctx.font.Print(text, right - width, textY);
}

void PropertyGrid::paintDescPanel(PaintContext& ctx, const Rect& abs)
{
    if (descHeight_ <= 0) return;
    const auto& t = Theme::instance();
    float gh = gridHeight(), descY = abs.y + gh;
    ctx.line.SetColor(t.borderColor.r, t.borderColor.g, t.borderColor.b, t.borderColor.a);
    ctx.drawLine(abs.x, descY, abs.x + abs.w, descY);
    ctx.fill.SetColor(t.panelColor.r, t.panelColor.g, t.panelColor.b, t.panelColor.a);
    ctx.fillRect(abs.x, descY + 1, abs.w, descHeight_ - 1);
    if (selectedRow_ < 0 || selectedRow_ >= (int) rows_.size()) return;
    const auto& row = rows_[selectedRow_];
    ctx.font.SetFontSize(t.fontSize);
    ctx.font.SetBatch(&ctx.text);
    float asc = ctx.font.GetAscender();
    const uint32_t fontId = ctx.fontStamp().id;
    const float descW = abs.w - 6.f - kTextPad;
    ctx.font.SetColor(t.prop.descName);
    ctx.printElided({ abs.x + 6, descY + 4, descW, t.fontSize }, row.name, descY + 4 + asc, asc, descNameMemo_, fontId);
    if (!row.description.empty())
    {
        ctx.font.SetColor(t.textSecondary);
        ctx.printElided({ abs.x + 6, descY + 4 + t.fontSize + 2, descW, t.fontSize }, row.description,
                descY + 4 + t.fontSize + 2 + asc, asc, descTextMemo_, fontId);
    }
}

// The SpinSlider of every visible float and int row goes in its value cell, the others hide; the
// numbers follow what the application set.
void PropertyGrid::placeSpins(float gridY, float gh)
{
    (void) gridY;
    const auto& vis = visibleRows();
    const int count = (int) vis.size();
    const int first = static_cast<int>(scrollOffset_ / rowHeight_);
    const int last = std::min(first + static_cast<int>(gh / rowHeight_) + 2, count);
    const float labelW = rect_.w * labelRatio_, pad = 4.f;
    // One pass over the rows, each spin shown or hidden once (hiding them all and showing the visible ones again made every frame
    // ask for a layout: a widget that is hidden and shown in the same call has changed twice).
    int vi = first;
    for (size_t r = 0; r < rows_.size(); ++r)
    {
        auto& row = rows_[r];
        SpinSlider* spin = nullptr;
        double value = 0.0;
        if (row.type == PropType::Float)
        {
            auto& d = std::get<PropFloat>(row.data);
            spin = d.spin;
            value = d.value;
        }
        else if (row.type == PropType::Int)
        {
            auto& d = std::get<PropInt>(row.data);
            spin = d.spin;
            value = d.value;
        }
        if (!spin) continue;
        while (vi < last && static_cast<size_t>(vis[vi]) < r) ++vi;
        const bool shown = vi < last && static_cast<size_t>(vis[vi]) == r;
        spin->setVisible(shown);
        if (!shown) continue;
        spin->setRect({ labelW + pad, vi * rowHeight_ - scrollOffset_ + 1.f,
            rect_.w - labelW - actionsWidth(row) - pad * 2, rowHeight_ - 2.f });
        if (!spin->isGrabbing() && spin->value() != value) spin->setValueNoSignal(value);
    }
}

void PropertyGrid::paint(PaintContext& ctx)
{
    if (!retired_.empty()) retired_.clear(); // (no callback runs during a paint)
    if (!visible_) return;
    Rect abs = absoluteRect();
    if (ctx.isClipped(abs)) return;

    const auto& t = Theme::instance();
    float gh = gridHeight();

    ctx.fill.SetColor(t.panelColor.r, t.panelColor.g, t.panelColor.b, t.panelColor.a);
    ctx.fillRect(abs.x, abs.y, abs.w, abs.h);

    ctx.pushClip({ abs.x, abs.y, abs.w, gh });

    const auto& vis = visibleRows();
    int count = (int) vis.size();
    int first = static_cast<int>(scrollOffset_ / rowHeight_);
    int last = std::min(first + static_cast<int>(gh / rowHeight_) + 2, count);

    for (int vi = first; vi < last; ++vi)
    {
        float rowY = abs.y + vi * rowHeight_ - scrollOffset_;
        paintRow(ctx, abs, vis[vi], rowY);
    }

    ctx.line.SetColor(t.borderColor.r, t.borderColor.g, t.borderColor.b, 40);
    for (int vi = first; vi < last; ++vi)
    {
        float ry = abs.y + (vi + 1) * rowHeight_ - scrollOffset_;
        ctx.drawLine(abs.x, ry, abs.x + abs.w, ry);
    }

    placeSpins(abs.y, gh);
    Widget::paint(ctx);

    ctx.popClip();
    paintDescPanel(ctx, abs);

    ctx.line.SetColor(t.borderColor.r, t.borderColor.g, t.borderColor.b, t.borderColor.a);
    ctx.lineRect(abs.x, abs.y, abs.w, abs.h);
}

// Under the value of the row, or above it when there is no room below, always inside the window
Rect PropertyGrid::popupRect(int row, float width, float height)
{
    const Rect abs = absoluteRect();
    const auto& vis = visibleRows();
    float rowY = abs.y;
    for (int i = 0; i < (int) vis.size(); ++i)
        if (vis[i] == row)
        {
            rowY = abs.y + static_cast<float>(i) * rowHeight_ - scrollOffset_;
            break;
        }
    const auto& io = ig::retained::GetIO();
    float x = abs.x + abs.w * labelRatio_, y = rowY + rowHeight_;
    if (x + width > io.displayWidth) x = io.displayWidth - width;
    if (y + height > io.displayHeight) y = rowY - height >= 0.f ? rowY - height : io.displayHeight - height;
    return { fmaxf(x, 0.f), fmaxf(y, 0.f), width, height };
}

void PropertyGrid::openCombo(int row)
{
    const int count = static_cast<int>(std::get<PropCombo>(rows_[row].data).options.size());
    const float width = rect_.w - rect_.w * labelRatio_ - actionsWidth(rows_[row]);
    auto* popup = new PropComboPopup_(this, row);
    popup->setRect(popupRect(row, width, static_cast<float>(count < 16 ? count : 16) * 22.f + 2.f));
    popup->revealSelected();
    WidgetApp& app = WidgetApp::instance();
    app.showPopup(popup, nullptr);
    app.lendFocus(popup, popup);
    markDirty();
}

void PropertyGrid::openColor(int row)
{
    auto* popup = new ColorPickerPopup_(this, row);
    popup->setRect(popupRect(row, 230.f, 270.f));
    WidgetApp& app = WidgetApp::instance();
    app.showPopup(popup, nullptr);
    app.lendFocus(popup, popup);
}

// Enter on a row: what a click on its value does
void PropertyGrid::activateRow(int idx)
{
    WidgetApp& app = WidgetApp::instance();
    const uint32_t seen = app.deletions();
    const uint32_t generation = generation_;
    auto& row = rows_[idx];
    markDirty();
    switch (row.type)
    {
        case PropType::Section:
            toggleSection(idx); // (last)
            break;
        case PropType::String:
            startEdit(idx);
            break;
        case PropType::Vec2:
        case PropType::Vec3:
        case PropType::Vec4:
            dragComponent_ = 0;
            startEdit(idx);
            break;
        case PropType::Float:
        case PropType::Int:
        {
            SpinSlider* spin = row.type == PropType::Int ? std::get<PropInt>(row.data).spin : std::get<PropFloat>(row.data).spin;
            scrollToRow(idx);
            placeSpins(0.f, gridHeight()); // (a row scrolled in has its field hidden until the next paint)
            spinFromKeys_ = true;
            KeyEvent open;
            open.key = Key::Return;
            spin->onKeyPress(open);
            break;
        }
        case PropType::Bool:
        {
            auto& d = std::get<PropBool>(row.data);
            d.value = !d.value;
            if (d.onChange) d.onChange(d.value);
            if (left(this, seen, generation)) return;
            propertyChanged.emit(idx); // (last)
            break;
        }
        case PropType::Combo:
            scrollToRow(idx);
            openCombo(idx);
            break;
        case PropType::Color:
            scrollToRow(idx);
            openColor(idx);
            break;
        case PropType::Button:
        {
            auto& d = std::get<PropButton>(row.data);
            if (d.onClick) d.onClick(); // (last)
            break;
        }
        default:
            break;
    }
}

void PropertyGrid::onMousePress(MouseEvent& e)
{
    if (!visible_ || !isEnabledInTree()) return;
    Rect abs = absoluteRect();
    if (!abs.contains(e.x, e.y)) return;
    e.consumed = true;

    float gh = gridHeight();
    if (e.y > abs.y + gh) return;

    int idx = hitRow(e.y - abs.y);
    if (idx < 0) return;
    auto& row = rows_[idx];

    const int action = actionAt(idx, e.x);
    if (action >= 0)
    {
        // A copy: the command may make the rows again, or take the grid out of the tree.
        const ct::Function<void()> run = row.actions[static_cast<size_t>(action)].onClick;
        if (run) run();
        return;
    }
    if (overLabelLine(idx, e.x))
    {
        if (editing_)
        {
            WidgetApp& app = WidgetApp::instance();
            const uint32_t seen = app.deletions();
            const uint32_t generation = generation_;
            commitEdit();
            if (left(this, seen, generation)) return;
        }
        draggingLabel_ = true;
        return;
    }
    if (row.type == PropType::Section)
    {
        toggleSection(idx);
        return;
    }
    if (row.type == PropType::Separator) return;
    if (row.changed && e.x < abs.x + labelInset_)
    {
        resetRequested.emit(idx); // (last)
        return;
    }

    WidgetApp& app = WidgetApp::instance();
    const uint32_t seen = app.deletions();
    const uint32_t generation = generation_;
    if (selectedRow_ != idx)
    {
        if (editing_)
        {
            commitEdit();
            if (left(this, seen, generation)) return;
        }
        selectedRow_ = idx;
        rangeHandle_ = 0;
        markDirty();
    }

    float labelW = abs.w * labelRatio_, valueX = abs.x + labelW;
    if (e.x < valueX)
    {
        if (e.button == 0 && e.x >= valueX - kResetW && hasReset(idx)) resetRequested.emit(idx); // (last)
        return;
    }
    float valueW = abs.w - labelW - actionsWidth(row), pad = 4.f, valTextX = valueX + pad, valW = valueW - pad * 2;

    switch (row.type)
    {
        case PropType::Bool:
        {
            auto& d = std::get<PropBool>(row.data);
            d.value = !d.value;
            markDirty();
            if (d.onChange) d.onChange(d.value);
            if (left(this, seen, generation)) return; // (the row's callback took the grid out of the tree: see WidgetApp::hasGone)
            propertyChanged.emit(idx);
            break;
        }
        case PropType::Float:
        case PropType::Int:
            break; // the SpinSlider takes the press
        case PropType::Vec2:
        case PropType::Vec3:
        case PropType::Vec4:
        {
            auto& d = std::get<PropVec>(row.data);
            int nc = d.components;
            float gap = 2.f, compW = (valW - gap * (nc - 1)) / nc;
            int comp = clamp((int) ((e.x - valTextX) / (compW + gap)), 0, nc - 1);
            if (editing_ && activeRow_ == idx && comp == dragComponent_)
            {
                // in the box being typed: the caret and a selection, as in a text field
                if (e.button != 0) break;
                pressInEdit(e, valTextX + comp * (compW + gap));
                break;
            }
            if (editing_)
            {
                commitEdit();
                if (left(this, seen, generation) || editing_) break;
            }
            draggingSlider_ = true;
            activeRow_ = idx;
            dragStartX_ = e.x;
            dragComponent_ = comp;
            activeRow_ = idx;
            dragStartVal_ = d.value[comp];
            markDirty();
            break;
        }
        case PropType::String:
            if (!editing_ || activeRow_ != idx) startEdit(idx);
            else if (e.button == 0)
                pressInEdit(e, valTextX);
            break;
        case PropType::Combo:
            openCombo(idx);
            break;
        case PropType::Button:
        {
            auto& d = std::get<PropButton>(row.data);
            markDirty();
            if (d.onClick) d.onClick(); // (last: the callback may take the grid out of the tree)
            break;
        }
        case PropType::Range:
        {
            auto& d = std::get<PropRange>(row.data);
            float range = d.max - d.min;
            float rlo = (range > 0.0001f) ? (d.lo - d.min) / range : 0.f;
            float rhi = (range > 0.0001f) ? (d.hi - d.min) / range : 1.f;
            float loX = valTextX + rlo * valW, hiX = valTextX + rhi * valW;
            int handle = (std::abs(e.x - loX) <= std::abs(e.x - hiX)) ? 0 : 1;
            draggingSlider_ = true;
            activeRow_ = idx;
            dragStartX_ = e.x;
            dragComponent_ = handle;
            rangeHandle_ = handle;
            float ratio = clamp((e.x - valTextX) / valW, 0.f, 1.f), newVal = d.min + ratio * range;
            if (handle == 0) d.lo = clamp(newVal, d.min, d.hi);
            else
                d.hi = clamp(newVal, d.lo, d.max);
            dragStartVal_ = (handle == 0) ? d.lo : d.hi;
            markDirty();
            if (d.onChange) d.onChange(d.lo, d.hi); // (last)
            break;
        }
        case PropType::Color:
            openColor(idx);
            break;
        default:
            break;
    }
}

void PropertyGrid::onMouseRelease(MouseEvent& e)
{
    draggingLabel_ = textDragging_ = false;
    if (draggingSlider_)
    {
        draggingSlider_ = false;
        if (activeRow_ >= 0)
        {
            float dx = std::abs(e.x - dragStartX_);
            if (dx < 3.f)
            {
                auto& row = rows_[activeRow_];
                if (row.type == PropType::Float || row.type == PropType::Int ||
                        row.type == PropType::Vec2 || row.type == PropType::Vec3 ||
                        row.type == PropType::Vec4)
                    startEdit(activeRow_);
            }
            else
            {
                const int row = activeRow_;
                activeRow_ = -1;
                propertyChanged.emit(row); // (last)
                return;
            }
            if (!editing_) activeRow_ = -1;
        }
    }
    (void) e;
}

void PropertyGrid::onMouseMove(MouseEvent& e)
{
    if (!visible_ || !isEnabledInTree()) return;
    Rect abs = absoluteRect();

    if (textDragging_ && editing_)
    {
        e.consumed = true;
        moveEditCursor(editOffsetAt(e.x), true);
        return;
    }

    if (draggingLabel_)
    {
        e.consumed = true;
        const float ratio = abs.w > 1.f ? clamp((e.x - abs.x) / abs.w, 0.2f, 0.7f) : labelRatio_;
        if (ratio == labelRatio_) return;
        setLabelRatio(ratio);
        labelRatioChanged.emit(ratio); // (last)
        return;
    }

    if (draggingSlider_ && activeRow_ >= 0 && activeRow_ < (int) rows_.size())
    {
        e.consumed = true;
        auto& row = rows_[activeRow_];
        float labelW = abs.w * labelRatio_, valueX = abs.x + labelW, valueW = abs.w - labelW - actionsWidth(row);
        float pad = 4.f, valTextX = valueX + pad, valW = valueW - pad * 2;
        float mn = 0, mx2 = 1, sliderX = valTextX, sliderW = valW;
        if (row.type == PropType::Float)
        {
            auto& d = std::get<PropFloat>(row.data);
            mn = d.min;
            mx2 = d.max;
        }
        else if (row.type == PropType::Int)
        {
            auto& d = std::get<PropInt>(row.data);
            mn = (float) d.min;
            mx2 = (float) d.max;
        }
        else if (row.type == PropType::Vec2 || row.type == PropType::Vec3 ||
                 row.type == PropType::Vec4)
        {
            auto& d = std::get<PropVec>(row.data);
            mn = d.min;
            mx2 = d.max;
            int nc = d.components;
            float gap = 2.f, compW = (valW - gap * (nc - 1)) / nc;
            sliderX = valTextX + dragComponent_ * (compW + gap);
            sliderW = compW;
        }
        else if (row.type == PropType::Range)
        {
            auto& d = std::get<PropRange>(row.data);
            mn = d.min;
            mx2 = d.max;
        }

        float range = mx2 - mn;
        if (range > 0.0001f && sliderW > 1.f)
        {
            if (std::abs(e.x - dragStartX_) < 3.0f) return;
            markDirty(); // (before the callback of the row, which may take the grid out of the tree)
            float ratio = clamp((e.x - sliderX) / sliderW, 0.f, 1.f);
            const float sensitivity = e.shift ? 0.1f : (e.ctrl ? 10.0f : 1.0f);
            const float perPixel =
                    row.dragStep > 0.0f ? row.dragStep : range / std::max(200.0f, sliderW);
            float newVal =
                    row.type == PropType::Range
                            ? mn + ratio * range
                            : clamp(dragStartVal_ + (e.x - dragStartX_) * perPixel * sensitivity,
                                      mn, mx2);
            if (row.type == PropType::Float)
            {
                auto& d = std::get<PropFloat>(row.data);
                d.value = newVal;
                if (d.onChange) d.onChange(d.value);
            }
            else if (row.type == PropType::Int)
            {
                auto& d = std::get<PropInt>(row.data);
                d.value = (int) std::round(newVal);
                if (d.onChange) d.onChange(d.value);
            }
            else if (row.type == PropType::Range)
            {
                auto& d = std::get<PropRange>(row.data);
                if (dragComponent_ == 0) d.lo = clamp(newVal, d.min, d.hi);
                else
                    d.hi = clamp(newVal, d.lo, d.max);
                if (d.onChange) d.onChange(d.lo, d.hi);
            }
            else
            {
                auto& d = std::get<PropVec>(row.data);
                d.value[dragComponent_] = d.integer ? roundf(newVal) : newVal;
                if (row.type == PropType::Vec2 && d.onChange2) d.onChange2(d.value[0], d.value[1]);
                else if (row.type == PropType::Vec3 && d.onChange3)
                    d.onChange3(d.value[0], d.value[1], d.value[2]);
                else if (row.type == PropType::Vec4 && d.onChange4)
                    d.onChange4(d.value[0], d.value[1], d.value[2], d.value[3]);
            }
        }
        return;
    }

    if (abs.contains(e.x, e.y) && e.y < abs.y + gridHeight())
    {
        int idx = hitRow(e.y - abs.y);
        const float resetEnd = abs.x + abs.w * labelRatio_;
        const int reset = hasReset(idx) && e.x < resetEnd && e.x >= resetEnd - kResetW ? idx : -1;
        if (reset != hoveredReset_)
        {
            hoveredReset_ = reset;
            markDirty();
        }
        const int action = actionAt(idx, e.x);
        if (idx != hoveredRow_ || action != hoveredAction_)
        {
            if (action >= 0) setTooltip(rows_[idx].actions[static_cast<size_t>(action)].tooltip);
            else if (hoveredAction_ >= 0)
                setTooltip("");
            hoveredRow_ = idx;
            hoveredAction_ = action;
            markDirty();
        }
        if (labelDraggable_) setCursor(overLabelLine(idx, e.x) ? CursorType::SizeH : CursorType::Arrow);
    }
    else
    {
        if (hoveredRow_ != -1)
        {
            hoveredRow_ = hoveredAction_ = -1;
            markDirty();
        }
    }
}

void PropertyGrid::onMouseLeave()
{
    if (hoveredReset_ != -1)
    {
        hoveredReset_ = -1;
        markDirty();
    }
    if (hoveredRow_ != -1)
    {
        hoveredRow_ = hoveredAction_ = -1;
        markDirty();
    }
    Widget::onMouseLeave(); // (last: a handler may take the grid out of the tree)
}

void PropertyGrid::onMouseScroll(MouseEvent& e)
{
    if (!visible_ || !isEnabledInTree()) return;
    if (!absoluteRect().contains(e.x, e.y)) return;
    // A grid as tall as its rows leaves the wheel to the scroll area around it.
    if (maxScroll() <= 0.f) return;
    e.consumed = true;
    scrollOffset_ -= e.scrollY * rowHeight_ * 2.f;
    scrollOffset_ = clamp(scrollOffset_, 0.f, maxScroll());
    markDirty();
}

void PropertyGrid::onKeyPress(KeyEvent& e)
{
    if (!focused_ && !editing_) return;
    if (editing_)
    {
        e.consumed = true;
        if (textclip::onKey(*this, e)) return; // the clipboard keys of the value being edited (TextClip.hpp)
        switch (e.key)
        {
            case ig::retained::Key::Return:
            case ig::retained::Key::KPEnter:
                commitEdit();
                return;
            case ig::retained::Key::Escape:
                cancelEdit();
                return;
            case ig::retained::Key::Tab:
                tabFromEdit(e.shift ? -1 : 1);
                return;
            case ig::retained::Key::Backspace:
                if (eraseEditSelection()) return;
                if (editCursor_ > 0)
                {
                    const int prev = (int) utf8PrevOffset(editBuf_, editCursor_);
                    editBuf_.erase(prev, editCursor_ - prev);
                    editCursor_ = editAnchor_ = prev;
                    editTouched_ = true;
                    markDirty();
                }
                return;
            case ig::retained::Key::Delete:
                if (eraseEditSelection()) return;
                if (editCursor_ < (int) editBuf_.size())
                {
                    const int next = (int) utf8NextOffset(editBuf_, editCursor_);
                    editBuf_.erase(editCursor_, next - editCursor_);
                    editTouched_ = true;
                    markDirty();
                }
                return;
            case ig::retained::Key::Right:
                if (!e.shift && editAnchor_ != editCursor_)
                    moveEditCursor(editAnchor_ > editCursor_ ? editAnchor_ : editCursor_, false);
                else if (editCursor_ < (int) editBuf_.size())
                    moveEditCursor((int) utf8NextOffset(editBuf_, editCursor_), e.shift);
                return;
            case ig::retained::Key::Left:
                if (!e.shift && editAnchor_ != editCursor_)
                    moveEditCursor(editAnchor_ < editCursor_ ? editAnchor_ : editCursor_, false);
                else if (editCursor_ > 0)
                    moveEditCursor((int) utf8PrevOffset(editBuf_, editCursor_), e.shift);
                return;
            case ig::retained::Key::Home:
                moveEditCursor(0, e.shift);
                return;
            case ig::retained::Key::End:
                moveEditCursor((int) editBuf_.size(), e.shift);
                return;
            default:
                e.consumed = false; // (not a key of the value being edited)
                if (textclip::commitsFirst(e) && editTouched_) leaveEdit();
                return;
        }
    }
    if (!editing_)
    {
        const auto& vis = visibleRows();
        const int count = (int) vis.size();
        int at = -1;
        for (int i = 0; i < count; ++i)
            if (vis[i] == selectedRow_)
            {
                at = i;
                break;
            }
        // The nearest row from there on that is not a line between rows
        auto go = [&](int from, int dir)
        {
            e.consumed = true;
            while (from >= 0 && from < count && rows_[vis[from]].type == PropType::Separator) from += dir;
            if (from < 0 || from >= count || from == at) return;
            selectedRow_ = vis[from];
            rangeHandle_ = 0;
            scrollToRow(selectedRow_);
        };
        const int page = max2(1, static_cast<int>(gridHeight() / rowHeight_) - 1);
        const bool section = at >= 0 && rows_[selectedRow_].type == PropType::Section;
        switch (e.key)
        {
            case ig::retained::Key::Up:
                go(at - 1, -1);
                break;
            case ig::retained::Key::Down:
                go(at + 1, 1);
                break;
            case ig::retained::Key::PageUp:
                go(max2(0, at - page), 1);
                break;
            case ig::retained::Key::PageDown:
                go(min2(count - 1, at + page), -1);
                break;
            case ig::retained::Key::Home:
                go(0, 1);
                break;
            case ig::retained::Key::End:
                go(count - 1, -1);
                break;
            case ig::retained::Key::Left:
            case ig::retained::Key::Right:
                if (at >= 0 && rows_[selectedRow_].type == PropType::Range)
                {
                    if (e.alt) break;
                    e.consumed = true;
                    if (!draggingSlider_) // (the pointer has it)
                        nudgeRange(selectedRow_, e.key == ig::retained::Key::Right ? 1 : -1, e.shift, e.ctrl); // (last)
                    break;
                }
                if (!section || sectionExpanded(selectedRow_) == (e.key == ig::retained::Key::Right)) break;
                e.consumed = true;
                toggleSection(selectedRow_); // (last)
                break;
            case ig::retained::Key::Return:
            case ig::retained::Key::KPEnter:
                e.consumed = true;
                if (at >= 0) activateRow(selectedRow_); // (last)
                break;
            default:
                break;
        }
    }
}

void PropertyGrid::onTextInput(KeyEvent& e)
{
    if (!editing_) return;
    e.consumed = true;
    editTouched_ = true;
    if (activeRow_ >= 0 && activeRow_ < (int) rows_.size())
    {
        auto& row = rows_[activeRow_];
        if (row.type == PropType::Int)
        {
            for (int i = 0; e.text[i]; ++i)
            {
                char c = e.text[i];
                if ((c >= '0' && c <= '9') || c == '-')
                {
                    eraseEditSelection();
                    editBuf_.insert(editCursor_, 1, c);
                    editAnchor_ = ++editCursor_;
                }
            }
            markDirty();
            return;
        }
        if (row.type == PropType::Float)
        {
            for (int i = 0; e.text[i]; ++i)
            {
                char c = e.text[i];
                if ((c >= '0' && c <= '9') || c == '-' || c == '.')
                {
                    eraseEditSelection();
                    editBuf_.insert(editCursor_, 1, c);
                    editAnchor_ = ++editCursor_;
                }
            }
            markDirty();
            return;
        }
    }
    if (e.text[0]) eraseEditSelection();
    for (int i = 0; e.text[i]; ++i)
    {
        editBuf_.insert(editCursor_, 1, e.text[i]);
        editAnchor_ = ++editCursor_;
    }
    markDirty();
}

// ═════════════════════════════════════════════════════════════════════════════
//  ColorPicker
// ═════════════════════════════════════════════════════════════════════════════

ColorPicker::ColorPicker()
{
    acceptsFocus_ = true;
}
ColorPicker::~ColorPicker()
{
    releaseTextures();
}

void ColorPicker::releaseTextures()
{
    WidgetApp& app = WidgetApp::instance();
    if (wheelTex_) app.destroyTexture(wheelTex_);
    if (valueTex_) app.destroyTexture(valueTex_);
    if (alphaTex_) app.destroyTexture(alphaTex_);
    wheelTex_ = TextureHandle{};
    valueTex_ = TextureHandle{};
    alphaTex_ = TextureHandle{};
}

static unsigned char pickerChannel(float v)
{
    return (unsigned char) (std::min(1.f, std::max(0.f, v)) * 255.f + 0.5f);
}

TextureHandle ColorPicker::buildWheelTexture(float radius)
{
    // the picture is stretched to the widget: a huge widget does not get a huge texture
    if (!(radius >= 1.f)) radius = 1.f;
    if (radius > 256.f) radius = 256.f;
    const int scale = 2;
    const int n = (int) std::ceil(radius * 2.f) * scale;
    const float c = n * 0.5f, outer = radius * scale, inner = outer * 0.75f;
    texPixels_.assign((size_t) n * n * 4, 0);
    for (int y = 0; y < n; ++y)
    {
        for (int x = 0; x < n; ++x)
        {
            float dx = x + 0.5f - c, dy = y + 0.5f - c, d = std::sqrt(dx * dx + dy * dy);
            float cover = std::min(1.f, std::max(0.f, outer - d + 0.5f));
            if (cover <= 0.f) continue;
            float h = std::atan2(dy, dx) / (2.f * 3.14159265f);
            if (h < 0.f) h += 1.f;
            Color col = d >= inner ? hsvToRgb(h, 1.f, 1.f, 1.f)
                                   : hsvToRgb(h, std::min(1.f, d / inner), val_, 1.f);
            // blend the ring over the disc across the inner edge
            float ringMix = std::min(1.f, std::max(0.f, d - inner + 0.5f));
            if (ringMix > 0.f && ringMix < 1.f)
            {
                Color disc = hsvToRgb(h, 1.f, val_, 1.f), ring = hsvToRgb(h, 1.f, 1.f, 1.f);
                col.r = (unsigned char) (disc.r + (ring.r - disc.r) * ringMix);
                col.g = (unsigned char) (disc.g + (ring.g - disc.g) * ringMix);
                col.b = (unsigned char) (disc.b + (ring.b - disc.b) * ringMix);
            }
            unsigned char* p = &texPixels_[((size_t) y * n + x) * 4];
            p[0] = col.r;
            p[1] = col.g;
            p[2] = col.b;
            p[3] = pickerChannel(cover);
        }
    }
    return WidgetApp::instance().uploadTexture(texPixels_.data(), n, n);
}

TextureHandle ColorPicker::buildBarTexture(int height, bool alphaBar)
{
    const int scale = 2, h = std::min(2048, std::max(2, height * scale)), w = 2;
    texPixels_.assign((size_t) w * h * 4, 255);
    Color full = hsvToRgb(hue_, sat_, val_, 1.f);
    for (int y = 0; y < h; ++y)
    {
        float t = 1.f - (y + 0.5f) / h;
        Color col = alphaBar ? full : hsvToRgb(hue_, sat_, t, 1.f);
        for (int x = 0; x < w; ++x)
        {
            unsigned char* p = &texPixels_[((size_t) y * w + x) * 4];
            p[0] = col.r;
            p[1] = col.g;
            p[2] = col.b;
            p[3] = alphaBar ? pickerChannel(t) : 255;
        }
    }
    return WidgetApp::instance().uploadTexture(texPixels_.data(), w, h);
}

void ColorPicker::setColor(const Color& c)
{
    rgbToHsv(c, hue_, sat_, val_);
    alpha_ = c.a / 255.f;
    markDirty();
}
Color ColorPicker::color() const
{
    return hsvToRgb(hue_, sat_, val_, alpha_);
}

void ColorPicker::adjustColor(float hue, float value)
{
    const Color before = color();
    hue_ = hue_ + hue;
    if (hue_ < 0.0f) hue_ += 1.0f;
    if (hue_ >= 1.0f) hue_ -= 1.0f;
    val_ = ig::clamp(val_ + value, 0.0f, 1.0f);
    const Color after = color();
    if (before == after) return;
    markDirty();
    colorChanged.emit(after);
}

void ColorPicker::onMouseScroll(MouseEvent& e)
{
    if (!isEnabledInTree() || e.scrollY == 0.0f) return;
    e.consumed = true;
    adjustColor(0.0f, e.scrollY * 0.05f);
}

void ColorPicker::onKeyPress(KeyEvent& e)
{
    if (!isEnabledInTree() || e.ctrl || e.alt || e.super) return;
    float hue = 0.0f, value = 0.0f;
    switch (e.key)
    {
        case Key::Left: hue = -0.02f; break;
        case Key::Right: hue = 0.02f; break;
        case Key::Down: value = -0.05f; break;
        case Key::Up: value = 0.05f; break;
        default: return;
    }
    e.consumed = true;
    adjustColor(hue, value);
}
Widget::Vec2f ColorPicker::sizeHint() const
{
    return { 150.f, 170.f };
}

float ColorPicker::wheelRadius(const Rect& abs) const
{
    float bs = 30.f + (showAlpha_ ? 30.f : 0.f), av = std::min(abs.w - bs, abs.h - 44.f);
    return std::max(20.f, av * 0.5f);
}
float ColorPicker::wheelCenterX(const Rect& abs) const
{
    return abs.x + wheelRadius(abs) + 4.f;
}
float ColorPicker::wheelCenterY(const Rect& abs) const
{
    return abs.y + wheelRadius(abs) + 4.f;
}
Rect ColorPicker::valueBarRect(const Rect& abs) const
{
    float r = wheelRadius(abs), cx = wheelCenterX(abs);
    return { cx + r + 10.f, abs.y + 4.f, 18.f, r * 2.f };
}
Rect ColorPicker::alphaBarRect(const Rect& abs) const
{
    Rect v = valueBarRect(abs);
    return { v.x + v.w + 8.f, v.y, v.w, v.h };
}
Rect ColorPicker::previewRect(const Rect& abs) const
{
    float r = wheelRadius(abs);
    return { abs.x + 4.f, abs.y + r * 2.f + 12.f, 40.f, 28.f };
}
Rect ColorPicker::hexRect(const Rect& abs) const
{
    Rect p = previewRect(abs);
    return { p.x + p.w + 8.f, p.y, 100.f, p.h };
}

void ColorPicker::updateFromWheel(float mx, float my, const Rect& abs)
{
    float cx = wheelCenterX(abs), cy = wheelCenterY(abs), r = wheelRadius(abs), ir = r * 0.75f;
    float dx = mx - cx, dy = my - cy, dist = sqrtf(dx * dx + dy * dy);
    hue_ = atan2f(dy, dx) / (2.f * 3.14159265f);
    if (hue_ < 0) hue_ += 1.f;
    sat_ = std::min(dist / ir, 1.f);
}

void ColorPicker::updateFromValueBar(float my, const Rect& abs)
{
    Rect b = valueBarRect(abs);
    val_ = 1.f - clamp((my - b.y) / b.h, 0.f, 1.f);
}

void ColorPicker::updateFromAlphaBar(float my, const Rect& abs)
{
    Rect b = alphaBarRect(abs);
    alpha_ = 1.f - clamp((my - b.y) / b.h, 0.f, 1.f);
}

Color ColorPicker::hsvToRgb(float h, float s, float v, float a)
{
    float r = v, g = v, b = v;
    if (s > 0.f)
    {
        h = fmodf(h, 1.f) * 6.f;
        int i = (int) h;
        float f = h - i, p = v * (1 - s), q = v * (1 - s * f), t2 = v * (1 - s * (1 - f));
        switch (i)
        {
            case 0:
                r = v;
                g = t2;
                b = p;
                break;
            case 1:
                r = q;
                g = v;
                b = p;
                break;
            case 2:
                r = p;
                g = v;
                b = t2;
                break;
            case 3:
                r = p;
                g = q;
                b = v;
                break;
            case 4:
                r = t2;
                g = p;
                b = v;
                break;
            default:
                r = v;
                g = p;
                b = q;
                break;
        }
    }
    return Color((u8) (r * 255), (u8) (g * 255), (u8) (b * 255), (u8) (a * 255));
}

void ColorPicker::rgbToHsv(const Color& c, float& h, float& s, float& v)
{
    float r = c.r / 255.f, g = c.g / 255.f, b = c.b / 255.f;
    float mx = std::max({ r, g, b }), mn2 = std::min({ r, g, b }), d = mx - mn2;
    v = mx;
    s = (mx > 0) ? d / mx : 0;
    if (d < 0.00001f) h = 0;
    else if (mx == r)
        h = fmodf((g - b) / d, 6.f) / 6.f;
    else if (mx == g)
        h = ((b - r) / d + 2.f) / 6.f;
    else
        h = ((r - g) / d + 4.f) / 6.f;
    if (h < 0) h += 1.f;
}

void ColorPicker::paint(PaintContext& ctx)
{
    if (!visible_) return;
    Rect abs = absoluteRect();
    if (ctx.isClipped(abs)) return;

    const auto& t = Theme::instance();
    ctx.fill.SetColor(t.panelColor.r, t.panelColor.g, t.panelColor.b, t.panelColor.a);
    ctx.fillRect(abs.x, abs.y, abs.w, abs.h);
    ctx.pushClip(abs);

    float cx = wheelCenterX(abs), cy = wheelCenterY(abs), r = wheelRadius(abs);
    float innerR = r * 0.75f;

    // Wheel: hue ring and saturation disc for the current value
    if (!wheelTex_ || wheelTexRadius_ != r || wheelTexVal_ != val_)
    {
        if (wheelTex_) WidgetApp::instance().destroyTexture(wheelTex_);
        wheelTex_ = buildWheelTexture(r);
        wheelTexRadius_ = r;
        wheelTexVal_ = val_;
    }
    if (wheelTex_) ctx.drawImage(wheelTex_, { cx - r, cy - r, r * 2.f, r * 2.f });

    // Hue/sat cursor
    float ca = hue_ * 2.f * 3.14159265f, cd = sat_ * innerR;
    float curX = cx + cosf(ca) * cd, curY = cy + sinf(ca) * cd;
    ctx.line.SetColor(255, 255, 255, 255);
    ctx.lineCircle(curX, curY, 5.f);
    ctx.line.SetColor(0, 0, 0, 255);
    ctx.lineCircle(curX, curY, 4.f);

    // Value bar
    Rect vb = valueBarRect(abs);
    const int barH = (int) vb.h;
    if (!valueTex_ || barTexHue_ != hue_ || barTexSat_ != sat_ || barTexVal_ != val_ ||
            barTexHeight_ != barH)
    {
        if (valueTex_) WidgetApp::instance().destroyTexture(valueTex_);
        if (alphaTex_) WidgetApp::instance().destroyTexture(alphaTex_);
        valueTex_ = buildBarTexture(barH, false);
        alphaTex_ = showAlpha_ ? buildBarTexture(barH, true) : TextureHandle{};
        barTexHue_ = hue_;
        barTexSat_ = sat_;
        barTexVal_ = val_;
        barTexHeight_ = barH;
    }
    if (valueTex_) ctx.drawImage(valueTex_, vb);
    ctx.line.SetColor(t.borderColor.r, t.borderColor.g, t.borderColor.b, t.borderColor.a);
    ctx.lineRect(vb.x, vb.y, vb.w, vb.h);
    float valY = vb.y + (1.f - val_) * vb.h;
    ctx.fill.SetColor(255, 255, 255, 255);
    ctx.fillTriangle(vb.x - 4, valY - 4, vb.x - 4, valY + 4, vb.x, valY);
    ctx.fillTriangle(vb.x + vb.w + 4, valY - 4, vb.x + vb.w + 4, valY + 4, vb.x + vb.w, valY);

    // Alpha bar
    if (showAlpha_)
    {
        Rect ab2 = alphaBarRect(abs);
        if (alphaTex_) ctx.drawImage(alphaTex_, ab2);
        ctx.line.SetColor(t.borderColor.r, t.borderColor.g, t.borderColor.b, t.borderColor.a);
        ctx.lineRect(ab2.x, ab2.y, ab2.w, ab2.h);
        float alphaY = ab2.y + (1.f - alpha_) * ab2.h;
        ctx.fill.SetColor(255, 255, 255, 255);
        ctx.fillTriangle(ab2.x - 4, alphaY - 4, ab2.x - 4, alphaY + 4, ab2.x, alphaY);
        ctx.fillTriangle(ab2.x + ab2.w + 4, alphaY - 4, ab2.x + ab2.w + 4, alphaY + 4,
                ab2.x + ab2.w, alphaY);
    }

    // Preview swatch + hex
    Rect pr = previewRect(abs);
    Color cur = color();
    ctx.fill.SetColor(cur.r, cur.g, cur.b, cur.a);
    ctx.fillRect(pr.x, pr.y, pr.w, pr.h);
    ctx.line.SetColor(t.borderColor.r, t.borderColor.g, t.borderColor.b, t.borderColor.a);
    ctx.lineRect(pr.x, pr.y, pr.w, pr.h);
    Rect hr = hexRect(abs);
    char hexBuf[20];
    if (showAlpha_) snprintf(hexBuf, 20, "#%02X%02X%02X%02X", cur.r, cur.g, cur.b, cur.a);
    else
        snprintf(hexBuf, 20, "#%02X%02X%02X", cur.r, cur.g, cur.b);
    ctx.font.SetFontSize(t.fontSize);
    ctx.font.SetColor(t.textColor);
    ctx.font.SetBatch(&ctx.text);
    ctx.font.Print(hexBuf, hr.x, hr.y + (hr.h - t.fontSize) * 0.5f + ctx.font.GetAscender());

    ctx.line.SetColor(t.borderColor.r, t.borderColor.g, t.borderColor.b, t.borderColor.a);
    ctx.lineRect(abs.x, abs.y, abs.w, abs.h);
    ctx.popClip();
}

void ColorPicker::onMousePress(MouseEvent& e)
{
    if (!visible_ || !isEnabledInTree()) return;
    Rect abs = absoluteRect();
    if (!abs.contains(e.x, e.y)) return;
    e.consumed = true;

    float cx = wheelCenterX(abs), cy = wheelCenterY(abs), r = wheelRadius(abs);
    float dx = e.x - cx, dy = e.y - cy, dist = sqrtf(dx * dx + dy * dy);

    dragStart_ = color();
    Rect vb = valueBarRect(abs);
    if (vb.contains(e.x, e.y))
    {
        dragTarget_ = DragValueBar;
        updateFromValueBar(e.y, abs);
        markDirty();
        colorChanged.emit(color()); // (last: a handler may take the picker out of the tree, see WidgetApp::hasGone)
        return;
    }
    if (showAlpha_)
    {
        Rect ab2 = alphaBarRect(abs);
        if (ab2.contains(e.x, e.y))
        {
            dragTarget_ = DragAlphaBar;
            updateFromAlphaBar(e.y, abs);
            markDirty();
            colorChanged.emit(color());
            return;
        }
    }
    if (dist <= r)
    {
        dragTarget_ = DragWheel;
        updateFromWheel(e.x, e.y, abs);
        markDirty();
        colorChanged.emit(color());
    }
}

void ColorPicker::onMouseRelease(MouseEvent& e)
{
    (void) e;
    if (dragTarget_ == DragNone) return;
    dragTarget_ = DragNone;
    const Color now = color();
    if (now.r != dragStart_.r || now.g != dragStart_.g || now.b != dragStart_.b ||
            now.a != dragStart_.a)
        colorCommitted.emit(now);
}

// ─────────────────────────────────────────────────────────────────────────────
//  ColorButton
// ─────────────────────────────────────────────────────────────────────────────

namespace
{

// The popup a ColorButton opens: a panel holding the picker.
class ColorButtonPopup_ : public Widget
{
public:
    ColorButtonPopup_()
    {
        acceptsFocus_ = true;
        picker = createChild<ColorPicker>();
    }

    void placePicker()
    {
        const float pad = 6.0f;
        picker->setRect({ pad, pad, rect_.w - pad * 2.0f, rect_.h - pad * 2.0f });
    }

    void paint(PaintContext& ctx) override
    {
        placePicker();
        const Rect abs = absoluteRect();
        const auto& t = Theme::instance();
        ctx.fill.SetColor(0, 0, 0, 60);
        ctx.fillRect(abs.x + 3, abs.y + 3, abs.w, abs.h);
        ctx.fill.SetColor(t.panelColor.r, t.panelColor.g, t.panelColor.b, 250);
        ctx.fillRoundedRect(abs.x, abs.y, abs.w, abs.h, t.borderRadius, 6);
        ctx.line.SetColor(t.inputBorderHover.r, t.inputBorderHover.g, t.inputBorderHover.b, 200);
        ctx.lineRoundedRect(abs.x, abs.y, abs.w, abs.h, t.borderRadius, 6);
        Widget::paint(ctx);
    }

    ColorPicker* picker = nullptr;
};

} // namespace

ColorButton::ColorButton(const Color& color)
        : color_(color)
{
}

Widget::Vec2f ColorButton::sizeHint() const
{
    const char* widest = showAlpha_ ? "#WWWWWWWW" : "#WWWWWW";
    WidgetApp* app = WidgetApp::existing();
    const float text = app ? app->textWidth(widest)
                           : Theme::instance().fontSize * 0.62f * (showAlpha_ ? 9.0f : 7.0f);
    return { 36.0f + 6.0f + text, 22.0f };
}

void ColorButton::setColor(const Color& color)
{
    color_ = color;
    if (ColorPicker* open = picker()) open->setColor(color);
    markDirty();
}

ColorPicker* ColorButton::picker() const
{
    WidgetApp& app = WidgetApp::instance();
    if (!popup_ || app.popup() != popup_ || app.popupOwner() != this) return nullptr;
    return static_cast<ColorButtonPopup_*>(popup_)->picker;
}

void ColorButton::openPicker()
{
    auto* popup = new ColorButtonPopup_();
    ColorPicker* p = popup->picker;
    p->setShowAlpha(showAlpha_);
    p->setColor(color_);
    // The popup goes before this button does: WidgetApp drops it when its owner
    // is removed, so these never run on a button that is gone.
    p->colorChanged.connect(
            [this](Color c)
            {
                color_ = c;
                markDirty();
                colorChanged.emit(c);
            });
    p->colorCommitted.connect([this](Color c) { colorCommitted.emit(c); });

    const Rect abs = absoluteRect();
    const auto& io = GetIO();
    const float w = showAlpha_ ? 230.0f : 200.0f, h = 200.0f;
    float x = abs.x, y = abs.y + abs.h + 2.0f;
    if (io.displayWidth > 0.0f && x + w > io.displayWidth) x = io.displayWidth - w;
    if (io.displayHeight > 0.0f && y + h > io.displayHeight) y = abs.y - h - 2.0f;
    if (x < 0.0f) x = 0.0f;
    if (y < 0.0f) y = 0.0f;
    popup->setRect({ x, y, w, h });
    popup->placePicker();
    popup_ = popup;
    WidgetApp::instance().showPopup(popup, this);
}

void ColorButton::onMousePress(MouseEvent& e)
{
    if (!visible_ || !isEnabledInTree() || e.button != 0) return;
    e.consumed = true;
    // A second click on the swatch closes the picker it opened.
    if (picker())
    {
        WidgetApp::instance().closePopup();
        return;
    }
    openPicker();
}

void ColorButton::paint(PaintContext& ctx)
{
    if (!visible_) return;
    const Rect abs = absoluteRect();
    if (ctx.isClipped(abs)) return;
    const auto& t = Theme::instance();
    const float sw = std::min(abs.w, 36.0f);
    const Rect swatch{ abs.x + 2.0f, abs.y + 3.0f, sw - 4.0f, abs.h - 6.0f };
    // A checkerboard under the swatch, so the alpha shows.
    ctx.pushClip(swatch);
    const float cell = 5.0f;
    ctx.fill.SetColor(200, 200, 200, 255);
    ctx.fillRect(swatch.x, swatch.y, swatch.w, swatch.h);
    ctx.fill.SetColor(140, 140, 140, 255);
    for (int cy = 0; cy * cell < swatch.h; ++cy)
        for (int cx = 0; cx * cell < swatch.w; ++cx)
            if (((cx + cy) & 1) == 0)
                ctx.fillRect(swatch.x + cx * cell, swatch.y + cy * cell, cell, cell);
    ctx.fill.SetColor(color_.r, color_.g, color_.b, color_.a);
    ctx.fillRect(swatch.x, swatch.y, swatch.w, swatch.h);
    ctx.popClip();
    ctx.line.SetColor(isHovered() ? t.inputBorderHover : t.inputBorder);
    ctx.lineRect(swatch.x, swatch.y, swatch.w, swatch.h);
    // The hex beside it, when there is room.
    if (abs.w > sw + 40.0f)
    {
        char hex[16];
        if (showAlpha_)
            std::snprintf(hex, sizeof hex, "#%02X%02X%02X%02X", color_.r, color_.g, color_.b,
                    color_.a);
        else
            std::snprintf(hex, sizeof hex, "#%02X%02X%02X", color_.r, color_.g, color_.b);
        ctx.font.SetFontSize(t.fontSize);
        ctx.font.SetBatch(&ctx.text);
        ctx.font.SetColor(t.textColor);
        const float asc = ctx.font.GetAscender();
        ctx.font.Print(ctx.fitText(hex, abs.w - sw - 6.0f).c_str(), abs.x + sw + 4.0f,
                abs.y + (abs.h - t.fontSize) * 0.5f + asc);
    }
}

void ColorPicker::onMouseMove(MouseEvent& e)
{
    if (dragTarget_ == DragNone) return;
    Rect abs = absoluteRect();
    e.consumed = true;
    switch (dragTarget_)
    {
        case DragWheel:
            updateFromWheel(e.x, e.y, abs);
            break;
        case DragValueBar:
            updateFromValueBar(e.y, abs);
            break;
        case DragAlphaBar:
            updateFromAlphaBar(e.y, abs);
            break;
        default:
            break;
    }
    colorChanged.emit(color());
    markDirty();
}
