#include "MenuWidgets.hpp"
#include "ToolBar.hpp"
#include "WidgetApp.hpp"
#include "pch.hpp"
#include "FitClip.hpp"
#include <algorithm>
#include <cmath>

// ═════════════════════════════════════════════════════════════════════════════
//  ToolBar
// ═════════════════════════════════════════════════════════════════════════════

ToolBar::ToolBar()
{
    cursor_ = CursorType::Arrow;
}

ToolBar::~ToolBar()
{
    for (auto& item : items_)
    {
        disconnectAction(item);
        delete item.menu;
    }
    if (gridTex_) WidgetApp::instance().destroyTexture(gridTex_);
    delete gridImg_;
}

// ── Sprite sheet ─────────────────────────────────────────────────────────────

void ToolBar::setImageGrid(ig::retained::BuImage* img, int cellW, int cellH)
{
    delete gridImg_;
    gridImg_ = img;
    cellW_ = cellW;
    cellH_ = cellH;
    gridCols_ = img ? (img->width / cellW) : 0;
    texDirty_ = true;
    markDirty();
}

bool ToolBar::loadImageGrid(const String& path, int cellW, int cellH)
{
    auto* img = new ig::retained::BuImage();
    if (!img->Load(path.c_str()))
    {
        delete img;
        return false;
    }
    setImageGrid(img, cellW, cellH);
    return true;
}

void ToolBar::setTexture(ig::retained::TextureHandle tex, int texW, int texH, int cellW, int cellH)
{
    gridTex_ = tex;
    gridTexW_ = texW;
    gridTexH_ = texH;
    cellW_ = cellW;
    cellH_ = cellH;
    gridCols_ = (texW > 0 && cellW > 0) ? (texW / cellW) : 0;
    texDirty_ = false;
    markDirty();
}

int ToolBar::cellCount() const
{
    if (!gridImg_ || cellW_ <= 0 || cellH_ <= 0) return 0;
    int cols = gridImg_->width / cellW_;
    int rows = gridImg_->height / cellH_;
    return cols * rows;
}

// ── Item management ──────────────────────────────────────────────────────────

int ToolBar::addButton(int iconIndex, const String& tooltip)
{
    Item it;
    it.id = nextId_++;
    it.type = ItemType::Button;
    it.iconIndex = iconIndex;
    it.tooltip = tooltip;
    items_.push_back(std::move(it));
    markDirty();
    return items_.back().id;
}

int ToolBar::addButton(IconId icon, const String& tooltip)
{
    Item it;
    it.id = nextId_++;
    it.type = ItemType::Button;
    it.iconId = icon;
    it.tooltip = tooltip;
    items_.push_back(std::move(it));
    markDirty();
    return items_.back().id;
}

int ToolBar::addToggle(int iconIndex, const String& tooltip, bool checked)
{
    Item it;
    it.id = nextId_++;
    it.type = ItemType::Toggle;
    it.iconIndex = iconIndex;
    it.tooltip = tooltip;
    it.checked = checked;
    items_.push_back(std::move(it));
    markDirty();
    return items_.back().id;
}

int ToolBar::addToggle(IconId icon, const String& tooltip, bool checked)
{
    Item it;
    it.id = nextId_++;
    it.type = ItemType::Toggle;
    it.iconId = icon;
    it.tooltip = tooltip;
    it.checked = checked;
    items_.push_back(std::move(it));
    markDirty();
    return items_.back().id;
}

int ToolBar::addDropdown(IconId icon, const String& tooltip, Menu* menu)
{
    const int id = addButton(icon, tooltip);
    findItem(id)->menu = menu;
    return id;
}

Menu* ToolBar::itemMenu(int id) const
{
    const Item* it = findItem(id);
    return it ? it->menu : nullptr;
}

void ToolBar::setItemGroup(int id, int group)
{
    if (auto* it = findItem(id)) it->group = group > 0 ? group : 0;
}

int ToolBar::itemGroup(int id) const
{
    const Item* it = findItem(id);
    return it ? it->group : 0;
}

int ToolBar::addSeparator()
{
    Item it;
    it.id = nextId_++;
    it.type = ItemType::Separator;
    items_.push_back(std::move(it));
    markDirty();
    return items_.back().id;
}

int ToolBar::addSpacer()
{
    Item it;
    it.id = nextId_++;
    it.type = ItemType::Spacer;
    items_.push_back(std::move(it));
    markDirty();
    return items_.back().id;
}

int ToolBar::addItemWithId(int id, ItemType type, int iconIndex, IconId icon, const String& tooltip, bool checked)
{
    constexpr int kMaxId = 1 << 30; // (so that the next id cannot overflow)
    Item it;
    it.id = (id >= 1 && id < kMaxId && !findItem(id)) ? id : nextId_;
    it.type = type;
    if (type == ItemType::Button || type == ItemType::Toggle)
    {
        it.iconIndex = iconIndex;
        it.iconId = icon;
        it.tooltip = tooltip;
        it.checked = type == ItemType::Toggle && checked;
    }
    if (it.id >= nextId_) nextId_ = it.id + 1;
    items_.push_back(it); // (a copy: Item is small)
    markDirty();
    return items_.back().id;
}

int ToolBar::addAction(Action* action)
{
    if (!action) return -1;
    const int id = addItemWithId(0, ItemType::Button);
    auto* item = findItem(id);
    item->action = action;
    item->actionChanged = action->changed.connect([this, id] { syncAction(id); });
    item->actionDestroyed = action->destroyed.connect([this, id] { removeItem(id); });
    syncAction(id);
    return id;
}

Action* ToolBar::itemAction(int id) const
{
    const auto* item = findItem(id);
    return item && item->visible ? item->action : nullptr;
}

void ToolBar::syncAction(int id)
{
    auto* item = findItem(id);
    const auto* action = item->action;
    item->type = action->isCheckable() ? ItemType::Toggle : ItemType::Button;
    item->checked = action->isCheckable() && action->isChecked();
    item->enabled = action->isEnabled();
    item->iconId = action->icon();
    item->tooltip = action->text();
    markDirty();
}

void ToolBar::disconnectAction(Item& item)
{
    if (!item.action) return;
    item.action->changed.disconnect(item.actionChanged);
    item.action->destroyed.disconnect(item.actionDestroyed);
    item.action = nullptr;
}

void ToolBar::removeItem(int id)
{
    for (auto it = items_.begin(); it != items_.end(); ++it)
    {
        if (it->id != id) continue;
        disconnectAction(*it);
        delete it->menu;
        items_.erase(it);
        if (drag_.itemId == id) drag_ = DragState();
        markDirty();
        return;
    }
}

// ── Item state ───────────────────────────────────────────────────────────────

ToolBar::Item* ToolBar::findItem(int id)
{
    for (auto& it: items_)
        if (it.id == id) return &it;
    return nullptr;
}

const ToolBar::Item* ToolBar::findItem(int id) const
{
    for (auto& it: items_)
        if (it.id == id) return &it;
    return nullptr;
}

ToolBar::ItemType ToolBar::itemType(int id) const
{
    const Item* it = findItem(id);
    return it ? it->type : ItemType::Button;
}

int ToolBar::itemCell(int id) const
{
    const Item* it = findItem(id);
    return it ? it->iconIndex : -1;
}

IconId ToolBar::itemIcon(int id) const
{
    const Item* it = findItem(id);
    return it ? it->iconId : IconId::None;
}

String ToolBar::itemTooltip(int id) const
{
    const Item* it = findItem(id);
    return it ? it->tooltip : String();
}

void ToolBar::setItemEnabled(int id, bool enabled)
{
    if (auto* it = findItem(id))
    {
        if (it->enabled == enabled) return;
        it->enabled = enabled;
        markDirty();
    }
}
bool ToolBar::isItemEnabled(int id) const
{
    auto* it = findItem(id);
    return it ? it->enabled : false;
}

void ToolBar::setItemChecked(int id, bool checked)
{
    if (auto* it = findItem(id))
    {
        if (it->checked == checked) return;
        it->checked = checked;
        markDirty();
    }
}
bool ToolBar::isItemChecked(int id) const
{
    auto* it = findItem(id);
    return it ? it->checked : false;
}

void ToolBar::setItemVisible(int id, bool visible)
{
    if (auto* it = findItem(id))
    {
        if (it->visible == visible) return;
        it->visible = visible;
        markDirty();
        // The rectangles of the items are worked out by layout(): without a new pass an item that
        // was hidden at the last one is still a 0x0 rectangle when it is shown (an empty slot),
        // and the ones after a hidden or shown item are not moved.
        WidgetApp::instance().requestLayout();
    }
}
bool ToolBar::isItemVisible(int id) const
{
    auto* it = findItem(id);
    return it ? it->visible : true;
}

void ToolBar::setItemIcon(int id, IconId icon)
{
    if (auto* it = findItem(id))
    {
        if (it->iconId == icon && it->iconIndex == -1) return;
        it->iconId = icon;
        it->iconIndex = -1;
        markDirty();
    }
}

void ToolBar::setItemTooltip(int id, const String& tip)
{
    if (auto* it = findItem(id)) it->tooltip = tip;
}

void ToolBar::setItemDraggable(int id, bool draggable)
{
    if (auto* it = findItem(id)) it->draggable = draggable;
}

bool ToolBar::isItemDraggable(int id) const
{
    if (auto* it = findItem(id)) return it->draggable;
    return false;
}

// ── Layout ───────────────────────────────────────────────────────────────────

Widget::Vec2f ToolBar::sizeHint() const
{
    float w = 0;
    for (size_t i = 0; i < items_.size(); ++i)
    {
        const Item& it = items_[i];
        if (!takesRoom(i)) continue;
        switch (it.type)
        {
            case ItemType::Button:
            case ItemType::Toggle:
                w += btnSize_ + spacing_;
                break;
            case ItemType::Separator:
                w += 8.f + spacing_;
                break;
            case ItemType::Spacer:
                w += 16.f; // minimum spacer width
                break;
        }
    }
    return { w, btnSize_ + 4.f };
}

// Not for a separator whose neighbours are all hidden: the group before it, or everything after it.
bool ToolBar::takesRoom(size_t index) const
{
    if (!items_[index].visible) return false;
    if (items_[index].type != ItemType::Separator) return true;
    bool any = false, shown = false;
    for (size_t i = index; i-- > 0 && items_[i].type != ItemType::Separator;)
    {
        any = true;
        shown = shown || items_[i].visible;
    }
    if (any && !shown) return false;
    any = shown = false;
    for (size_t i = index + 1; i < items_.size() && !shown; ++i)
    {
        if (items_[i].type == ItemType::Separator) continue;
        any = true;
        shown = items_[i].visible;
    }
    return !any || shown;
}

void ToolBar::layout()
{
    // Compute rects for all items (local coordinates)
    float x = 2.f;
    float y = 2.f;
    float h = rect_.h - 4.f;
    float itemH = std::min(h, btnSize_);

    // Count spacers for flex distribution
    int spacerCount = 0;
    float fixedW = 0;
    for (size_t i = 0; i < items_.size(); ++i)
    {
        const Item& it = items_[i];
        if (!takesRoom(i)) continue;
        switch (it.type)
        {
            case ItemType::Button:
            case ItemType::Toggle:
                fixedW += btnSize_ + spacing_;
                break;
            case ItemType::Separator:
                fixedW += 8.f + spacing_;
                break;
            case ItemType::Spacer:
                spacerCount++;
                break;
        }
    }

    float totalSpace = rect_.w - 4.f;
    float spacerW = (spacerCount > 0) ? std::max(4.f, (totalSpace - fixedW) / spacerCount) : 0.f;

    for (size_t i = 0; i < items_.size(); ++i)
    {
        Item& it = items_[i];
        if (!takesRoom(i))
        {
            it.rect = { 0, 0, 0, 0 };
            continue;
        }
        float iy = y + (h - itemH) * 0.5f;
        switch (it.type)
        {
            case ItemType::Button:
            case ItemType::Toggle:
                it.rect = { x, iy, btnSize_, itemH };
                x += btnSize_ + spacing_;
                break;
            case ItemType::Separator:
                it.rect = { x, iy, 8.f, itemH };
                x += 8.f + spacing_;
                break;
            case ItemType::Spacer:
                it.rect = { x, iy, spacerW, itemH };
                x += spacerW;
                break;
        }
    }

    Widget::layout();
}

// ── Texture upload ───────────────────────────────────────────────────────────

void ToolBar::ensureTexture(PaintContext& /*ctx*/)
{
    if (!texDirty_ || !gridImg_) return;
    texDirty_ = false;

    // Ensure the image is RGBA (4 components) for GPU upload
    ig::retained::BuImage* rgba = gridImg_;
    bool ownsRgba = false;
    if (gridImg_->components != 4)
    {
        rgba = gridImg_->ConvertToRGBA();
        if (!rgba) return;
        ownsRgba = true;
    }

    // Destroy old texture if any
    if (gridTex_)
    {
        WidgetApp::instance().destroyTexture(gridTex_);
        gridTex_ = {};
    }

    // Upload via WidgetApp's backend-registered texture service
    gridTex_ = WidgetApp::instance().uploadTexture(rgba->pixels, rgba->width, rgba->height);
    gridTexW_ = rgba->width;
    gridTexH_ = rgba->height;

    if (ownsRgba) delete rgba;
}

void ToolBar::drawGridIcon(PaintContext& ctx, int cellIdx, float x, float y, float sz, const Color& tint)
{
    if (!gridTex_ || gridCols_ <= 0) return;

    int col = cellIdx % gridCols_;
    int row = cellIdx / gridCols_;
    float srcX = static_cast<float>(col * cellW_);
    float srcY = static_cast<float>(row * cellH_);

    float tw = static_cast<float>(gridTexW_);
    float th = static_cast<float>(gridTexH_);
    if (tw <= 0 || th <= 0) return;

    ig::retained::Rect uv{ srcX / tw, srcY / th, static_cast<float>(cellW_) / tw,
        static_cast<float>(cellH_) / th };
    ctx.drawImage(gridTex_, { x, y, sz, sz }, uv, tint);
}

// ── Hit test ─────────────────────────────────────────────────────────────────

bool ToolBar::itemRect(int id, Rect& out) const
{
    const Item* it = findItem(id);
    if (!it || !it->visible) return false;
    const Rect abs = absoluteRect();
    out = { abs.x + it->rect.x, abs.y + it->rect.y, it->rect.w, it->rect.h };
    return true;
}

int ToolBar::itemByTooltip(const String& text) const
{
    auto lower = [](char c) { return (c >= 'A' && c <= 'Z') ? static_cast<char>(c + 32) : c; };
    const size_t n = text.size();
    int prefix = -1;
    for (const auto& it: items_)
    {
        if (!it.visible || it.type == ItemType::Separator || it.type == ItemType::Spacer) continue;
        if (it.tooltip.size() < n || n == 0) continue;
        bool same = true;
        for (size_t i = 0; same && i < n; ++i) same = lower(it.tooltip[i]) == lower(text[i]);
        if (!same) continue;
        if (it.tooltip.size() == n) return it.id;
        if (prefix < 0) prefix = it.id;
    }
    return prefix;
}

int ToolBar::hitItem(float absX, float absY) const
{
    Rect abs = absoluteRect();
    float lx = absX - abs.x;
    float ly = absY - abs.y;
    for (const auto& it: items_)
    {
        if (!it.visible) continue;
        if (it.type == ItemType::Spacer) continue;
        if (lx >= it.rect.x && lx <= it.rect.x + it.rect.w && ly >= it.rect.y &&
                ly <= it.rect.y + it.rect.h)
            return it.id;
    }
    return -1;
}

// ── Paint ────────────────────────────────────────────────────────────────────

void ToolBar::paint(PaintContext& ctx)
{
    if (!visible_) return;

    Rect abs = absoluteRect();
    if (ctx.isClipped(abs)) return;
    const Vec2f room = sizeHint();
    FitClip fit(ctx, abs, room.x, room.y);

    ensureTexture(ctx);

    const auto& t = Theme::instance();

    // Toolbar background
    Rect clipped;
    if (ctx.clipRectIntersect(abs, clipped))
    {
        ctx.fill.SetColor(t.panelColor.r, t.panelColor.g, t.panelColor.b, t.panelColor.a);
        ctx.fill.Rectangle(static_cast<int>(clipped.x), static_cast<int>(clipped.y),
                static_cast<int>(clipped.w), static_cast<int>(clipped.h), true);
    }

    // Draw items
    for (int idx = 0; idx < static_cast<int>(items_.size()); ++idx)
    {
        const auto& it = items_[idx];
        if (!it.visible) continue;

        Rect ir = { abs.x + it.rect.x, abs.y + it.rect.y, it.rect.w, it.rect.h };

        // Skip if being dragged (we'll draw it at the drag position)
        if (drag_.active && it.id == drag_.itemId) continue;

        switch (it.type)
        {
            case ItemType::Button:
            case ItemType::Toggle:
            {
                Rect cr;
                if (!ctx.clipRectIntersect(ir, cr)) break;

                // Background
                Color bg;
                if (it.type == ItemType::Toggle && it.checked) bg = t.toolbarChecked;
                else if (it.pressed)
                    bg = t.buttonPressed;
                else if (it.hovered)
                    bg = t.buttonHover;
                else
                    bg = Color(0, 0, 0, 0); // transparent when idle

                if (!it.enabled) bg = Color(0, 0, 0, 0);

                if (bg.a > 0)
                {
                    ctx.fill.SetColor(bg.r, bg.g, bg.b, bg.a);
                    ctx.fill.RoundedRectangle(ir.x, ir.y, ir.w, ir.h, t.borderRadius, 6, true);
                }

                // Hover border
                if (it.hovered && it.enabled)
                {
                    ctx.line.SetColor(t.buttonBorder.r, t.buttonBorder.g, t.buttonBorder.b, 120);
                    ctx.line.RoundedRectangle(ir.x, ir.y, ir.w, ir.h, t.borderRadius, 6, false);
                }

                // Icon
                float iconSz = btnSize_ - iconPad_ * 2;
                float ix = ir.x + (ir.w - iconSz) * 0.5f;
                float iy = ir.y + (ir.h - iconSz) * 0.5f;

                Color iconTint = it.enabled ? t.toolbarIcon : t.toolbarIconDisabled;
                if (coloredIcons_ || (it.iconIndex < 0 && ig::retained::imageIconColored(it.iconId)))
                {
                    // their own colours; how faint they are says the state
                    const bool idleToggle = it.type == ItemType::Toggle && !it.checked && !it.hovered;
                    iconTint = Color(255, 255, 255, !it.enabled ? 80 : idleToggle ? 190 : 255);
                }

                if (it.iconIndex >= 0 && gridTex_)
                {
                    // sprite-sheet icons are tinted too (the sheet is white): with the theme's icon colour, or
                    // faint or full when the sheet has colours of its own (coloredIcons_)
                    drawGridIcon(ctx, it.iconIndex, ix, iy, iconSz, iconTint);
                }
                else if (it.iconId != IconId::None)
                {
                    ctx.drawIcon(it.iconId, ix, iy, iconSz, iconTint);
                }

                if (it.menu)
                {
                    const float arrow = 8.f;
                    ctx.drawIcon(IconId::ArrowDown, ir.x + ir.w - arrow - 1.f, ir.y + ir.h - arrow - 1.f, arrow, iconTint);
                }

                // Toggle check indicator (small dot in bottom-right)
                if (it.type == ItemType::Toggle && it.checked && t.toolbarCheckedDot.a > 0)
                {
                    ctx.fill.SetColor(t.toolbarCheckedDot.r, t.toolbarCheckedDot.g, t.toolbarCheckedDot.b, t.toolbarCheckedDot.a);
                    float dotR = 2.5f;
                    ctx.fill.Circle(ir.x + ir.w - 5.f, ir.y + ir.h - 5.f, dotR, true);
                }
                break;
            }
            case ItemType::Separator:
            {
                if (it.rect.w <= 0.f) break;
                float sx = ir.x + ir.w * 0.5f;
                float sy1 = ir.y + 3.f;
                float sy2 = ir.y + ir.h - 3.f;
                ctx.line.SetColor(t.borderColor.r, t.borderColor.g, t.borderColor.b, 150);
                ctx.line.Line2D(static_cast<int>(sx), static_cast<int>(sy1), static_cast<int>(sx),
                        static_cast<int>(sy2));
                break;
            }
            case ItemType::Spacer:
                break;
        }
    }

    // Draw drag ghost
    if (drag_.active)
    {
        auto* it = findItem(drag_.itemId);
        if (it)
        {
            float dx = drag_.curX - drag_.startX;
            Rect ir = { abs.x + it->rect.x + dx, abs.y + it->rect.y, it->rect.w, it->rect.h };

            // Semi-transparent background
            ctx.fill.SetColor(80, 120, 180, 150);
            ctx.fill.RoundedRectangle(ir.x, ir.y, ir.w, ir.h, t.borderRadius, 6, true);

            // Icon
            float iconSz = btnSize_ - iconPad_ * 2;
            float ix = ir.x + (ir.w - iconSz) * 0.5f;
            float iy = ir.y + (ir.h - iconSz) * 0.5f;
            if (it->iconIndex >= 0 && gridTex_) drawGridIcon(ctx, it->iconIndex, ix, iy, iconSz);
            else if (it->iconId != IconId::None)
                ctx.drawIcon(it->iconId, ix, iy, iconSz);
        }
    }

    // Bottom border line
    if (bottomBorder_)
    {
        ctx.line.SetColor(t.borderColor.r, t.borderColor.g, t.borderColor.b, t.borderColor.a);
        ctx.line.Line2D(static_cast<int>(abs.x), static_cast<int>(abs.y + abs.h - 1),
                static_cast<int>(abs.x + abs.w), static_cast<int>(abs.y + abs.h - 1));
    }
}

// ── Mouse events ─────────────────────────────────────────────────────────────

void ToolBar::onMousePress(MouseEvent& e)
{
    if (e.button != 0) return;

    WidgetApp& app = WidgetApp::instance();
    const uint32_t seen = app.deletions();
    app.takeTyped();
    if (app.hasGone(this, seen)) return;

    int id = hitItem(e.x, e.y);
    if (id < 0) return;

    auto* it = findItem(id);
    if (!it || !it->enabled) return;

    if (it->type == ItemType::Separator)
    {
        // Separators are not clickable, but they're drag handles
        // for reordering adjacent items
        return;
    }

    it->pressed = true;
    markDirty();

    // Start drag for reorder
    if (draggable_ && it->draggable &&
            (it->type == ItemType::Button || it->type == ItemType::Toggle))
    {
        drag_.active = false; // will activate on move
        drag_.itemId = id;
        drag_.startX = e.x;
        drag_.curX = e.x;
        // Find original index
        for (int i = 0; i < static_cast<int>(items_.size()); ++i)
        {
            if (items_[i].id == id)
            {
                drag_.origIdx = i;
                break;
            }
        }
    }

    e.consumed = true;
}

void ToolBar::onMouseRelease(MouseEvent& e)
{
    if (e.button != 0) return;

    // Check if any item was pressed and released inside. The walk is by index
    // and re-checks the size: a handler may add or remove items (a toolbar built
    // at runtime), which moves the vector, and nothing is read from it after the
    // handler ran.
    for (ct::Vector<Item>::size_type i = 0; i < items_.size(); ++i)
    {
        if (!items_[i].pressed) continue;
        items_[i].pressed = false;

        // Only fire click if not dragging
        if (drag_.active || !items_[i].enabled) continue;
        Rect abs = absoluteRect();
        Rect ir = { abs.x + items_[i].rect.x, abs.y + items_[i].rect.y, items_[i].rect.w,
            items_[i].rect.h };
        if (!ir.contains(e.x, e.y)) continue;

        const int id = items_[i].id;
        if (auto* action = items_[i].action)
        {
            drag_ = DragState();
            e.consumed = true;
            action->trigger();
            return;
        }
        if (items_[i].type == ItemType::Button)
        {
            if (WidgetApp::instance().emitGone(this, buttonClicked, id)) // (a handler took the bar out of the tree: see WidgetApp::hasGone)
            {
                e.consumed = true;
                return;
            }
            if (Item* item = findItem(id); item && item->menu)
            {
                drag_ = DragState();
                markDirty();
                e.consumed = true;
                item->menu->exec(abs.x + item->rect.x, abs.y + item->rect.y + item->rect.h, this);
                return;
            }
        }
        else if (items_[i].type == ItemType::Toggle)
        {
            const int group = items_[i].group;
            if (group > 0 && items_[i].checked) continue;
            const bool checked = !items_[i].checked;
            for (ct::Vector<Item>::size_type k = 0; k < items_.size(); ++k)
            {
                if (items_[k].id == id) items_[k].checked = checked;
                else if (group > 0 && items_[k].group == group && items_[k].type == ItemType::Toggle)
                    items_[k].checked = false;
            }
            markDirty();
            if (WidgetApp::instance().emitGone(this, toggleChanged, id, checked))
            {
                e.consumed = true;
                return;
            }
        }
    }

    // Finish drag
    if (drag_.active || drag_.itemId >= 0)
    {
        drag_.active = false;
        drag_.itemId = -1;
        markDirty();
        layout();
    }

    e.consumed = true;
}

void ToolBar::onMouseMove(MouseEvent& e)
{
    Rect abs = absoluteRect();

    // Update hover state
    for (auto& it: items_)
    {
        if (!it.visible || it.type == ItemType::Spacer)
        {
            it.hovered = false;
            continue;
        }
        Rect ir = { abs.x + it.rect.x, abs.y + it.rect.y, it.rect.w, it.rect.h };
        bool wasHovered = it.hovered;
        it.hovered = ir.contains(e.x, e.y) && it.enabled;
        if (wasHovered != it.hovered) markDirty();
    }
    // The tooltip is the one of the button under the cursor.
    {
        String tip;
        for (const auto& it: items_)
            if (it.hovered)
            {
                tip = it.tooltip;
                break;
            }
        if (tip != tooltip()) setTooltip(tip);
    }

    // Drag reorder
    if (drag_.itemId >= 0)
    {
        float dx = e.x - drag_.startX;
        if (!drag_.active && std::abs(dx) > 4.f) drag_.active = true;

        if (drag_.active)
        {
            drag_.curX = e.x;
            markDirty();

            // Check if we should swap with neighbour
            auto* dragIt = findItem(drag_.itemId);
            if (dragIt)
            {
                // dragCenterX: where the dragged item's center currently appears (local coords)
                float dragCenterX = dragIt->rect.x + dragIt->rect.w * 0.5f + dx;

                // Find current index
                int curIdx = -1;
                for (int i = 0; i < static_cast<int>(items_.size()); ++i)
                {
                    if (items_[i].id == drag_.itemId)
                    {
                        curIdx = i;
                        break;
                    }
                }

                bool swapped = false;
                float oldRectX = dragIt->rect.x;

                // Try swap left
                if (curIdx > 0)
                {
                    auto& left = items_[curIdx - 1];
                    if (left.visible && left.draggable && left.type != ItemType::Separator &&
                            left.type != ItemType::Spacer &&
                            dragCenterX < left.rect.x + left.rect.w * 0.5f)
                    {
                        std::swap(items_[curIdx], items_[curIdx - 1]);
                        swapped = true;
                    }
                }

                // Try swap right (re-find index after possible left swap)
                if (!swapped && curIdx >= 0 && curIdx < static_cast<int>(items_.size()) - 1)
                {
                    auto& right = items_[curIdx + 1];
                    if (right.visible && right.draggable && right.type != ItemType::Separator &&
                            right.type != ItemType::Spacer &&
                            dragCenterX > right.rect.x + right.rect.w * 0.5f)
                    {
                        std::swap(items_[curIdx], items_[curIdx + 1]);
                        swapped = true;
                    }
                }

                if (swapped)
                {
                    layout();
                    // Adjust startX so ghost doesn't jump after layout changes rect.x
                    auto* movedIt = findItem(drag_.itemId);
                    if (movedIt)
                    {
                        drag_.startX += (movedIt->rect.x - oldRectX);
                    }
                }
            }
        }
    }
}
