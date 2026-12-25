#include "NodeEditor.hpp"
#include "Theme.hpp"
#include "WidgetApp.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <ct/sort.hpp>

// ─────────────────────────────────────────────────────────────────────────────
//  Font helper — sets up size / batch / colour, returns ascender for baseline
// ─────────────────────────────────────────────────────────────────────────────
namespace
{
inline float setupFont(PaintContext& ctx, const Color& color)
{
    auto& t = Theme::instance();
    ctx.font.SetFontSize(t.fontSize);
    ctx.font.SetBatch(&ctx.text);
    ctx.font.SetColor(color);
    return ctx.font.GetAscender();
}
} // namespace

// ═════════════════════════════════════════════════════════════════════════════
//  NodeEditor
// ═════════════════════════════════════════════════════════════════════════════

NodeEditor::NodeEditor()
{
}

// ─────────────────────────────────────────────────────────────────────────────
//  Node / Pin / Link management
// ─────────────────────────────────────────────────────────────────────────────

int NodeEditor::addNode(const String& title, float x, float y)
{
    Node n;
    n.title = title;
    n.x = x;
    n.y = y;
    nodes_.push_back(std::move(n));
    markDirty();
    return static_cast<int>(nodes_.size()) - 1;
}

void NodeEditor::removeNode(int nodeId)
{
    if (nodeId < 0 || nodeId >= static_cast<int>(nodes_.size())) return;
    // Remove links referencing this node
    links_.erase(std::remove_if(links_.begin(), links_.end(), [nodeId](const Link& l)
                         { return l.srcNode == nodeId || l.dstNode == nodeId; }),
            links_.end());
    nodes_.erase(nodes_.begin() + nodeId);
    // The drag goes on with its node, or ends with it
    if ((dragMode_ == DragMode::MoveNode && dragNode_ == nodeId) ||
            (dragMode_ == DragMode::ConnectPin && connSrcNode_ == nodeId))
        endDrag();
    for (size_t i = 0; i < dragGroup_.size();)
    {
        if (dragGroup_[i].node == nodeId)
        {
            dragGroup_.erase(dragGroup_.begin() + i);
            continue;
        }
        if (dragGroup_[i].node > nodeId) --dragGroup_[i].node;
        ++i;
    }
    if (nodeId < static_cast<int>(selBefore_.size())) selBefore_.erase(selBefore_.begin() + nodeId);
    if (dragNode_ > nodeId) --dragNode_;
    if (connSrcNode_ > nodeId) --connSrcNode_;
    // Fix link indices after removal
    for (auto& l: links_)
    {
        if (l.srcNode > nodeId) --l.srcNode;
        if (l.dstNode > nodeId) --l.dstNode;
    }
    markDirty();
}

void NodeEditor::endDrag()
{
    dragMode_ = DragMode::None;
    dragNode_ = -1;
    connSrcNode_ = -1;
    connSrcPin_ = -1;
    dragMoved_ = false;
    dragStarted_ = false;
    reduceOnRelease_ = false;
    dragGroup_.clear();
    selBefore_.clear();
    dragGroupId_ = -1;
    dragFrames_.clear();
}

void NodeEditor::clearAll()
{
    endDrag();
    nodes_.clear();
    links_.clear();
    groups_.clear();
    groupTitles_.clear();
    groupOrderDirty_ = true;
    updateFocusable();
    markDirty();
}

void NodeEditor::setNodeHeader(int nodeId, const Color& c)
{
    if (nodeId < 0 || nodeId >= static_cast<int>(nodes_.size())) return;
    nodes_[nodeId].headerColor = c;
    markDirty();
}

void NodeEditor::setNodeError(int nodeId, const String& message)
{
    if (nodeId < 0 || nodeId >= static_cast<int>(nodes_.size())) return;
    nodes_[nodeId].error = message;
    markDirty();
}

void NodeEditor::clearNodeErrors()
{
    for (auto& n: nodes_) n.error = String();
    markDirty();
}

void NodeEditor::setNodeImage(int nodeId, TextureHandle texture, float width, float height, Rect uv)
{
    if (nodeId < 0 || nodeId >= static_cast<int>(nodes_.size())) return;
    auto& n = nodes_[nodeId];
    n.image = texture;
    n.imageUv = uv;
    n.imageW = texture.value != 0 ? width : 0.0f;
    n.imageH = texture.value != 0 ? height : 0.0f;
    n.h = nodeHeight(n);
    markDirty();
}

int NodeEditor::addPin(int nodeId, const String& name, PinDir dir, PinType type)
{
    if (nodeId < 0 || nodeId >= static_cast<int>(nodes_.size())) return -1;
    auto& n = nodes_[nodeId];
    n.pins.push_back({ name, dir, type });
    n.h = nodeHeight(n);
    markDirty();
    return static_cast<int>(n.pins.size()) - 1;
}

int NodeEditor::addLink(int srcNode, int srcPin, int dstNode, int dstPin)
{
    if (!canLink(srcNode, srcPin, dstNode, dstPin)) return -1;
    links_.push_back({ srcNode, srcPin, dstNode, dstPin });
    markDirty();
    int id = static_cast<int>(links_.size()) - 1;
    onLinkCreated.emit(id, (srcNode << 16) | dstNode);
    return id;
}

void NodeEditor::removeLink(int linkId)
{
    if (linkId < 0 || linkId >= static_cast<int>(links_.size())) return;
    links_.erase(links_.begin() + linkId);
    markDirty();
    onLinkRemoved.emit(linkId);
}

bool NodeEditor::canLink(int srcNode, int srcPin, int dstNode, int dstPin) const
{
    if (srcNode < 0 || srcNode >= static_cast<int>(nodes_.size())) return false;
    if (dstNode < 0 || dstNode >= static_cast<int>(nodes_.size())) return false;
    if (srcNode == dstNode) return false;
    const auto& sn = nodes_[srcNode];
    const auto& dn = nodes_[dstNode];
    if (srcPin < 0 || srcPin >= static_cast<int>(sn.pins.size())) return false;
    if (dstPin < 0 || dstPin >= static_cast<int>(dn.pins.size())) return false;
    if (sn.pins[srcPin].dir != PinDir::Output) return false;
    if (dn.pins[dstPin].dir != PinDir::Input) return false;
    // Type compatibility: Any matches anything, otherwise must match; with edit requests the
    // application decides (it may convert between types)
    auto st = sn.pins[srcPin].type, dt = dn.pins[dstPin].type;
    if (!editRequests_ && st != PinType::Any && dt != PinType::Any && st != dt) return false;
    // No duplicate link on same input pin
    for (const auto& l: links_)
        if (l.dstNode == dstNode && l.dstPin == dstPin) return false;
    return true;
}

void NodeEditor::fitView()
{
    if (nodes_.empty() && groups_.empty())
    {
        panX_ = 0;
        panY_ = 0;
        zoom_ = 1;
        return;
    }
    float cx = 0, cy = 0;
    for (const auto& n: nodes_)
    {
        cx += n.x + n.w * 0.5f;
        cy += n.y + nodeHeight(n) * 0.5f;
    }
    for (const auto& g: groups_)
    {
        cx += g.x + g.w * 0.5f;
        cy += g.y + g.h * 0.5f;
    }
    cx /= static_cast<float>(nodes_.size() + groups_.size());
    cy /= static_cast<float>(nodes_.size() + groups_.size());
    Rect b = absoluteRect();
    panX_ = cx - (b.w * 0.5f) / zoom_;
    panY_ = cy - (b.h * 0.5f) / zoom_;
    markDirty();
}

void NodeEditor::selectNode(int nodeId)
{
    for (auto& n: nodes_) n.selected = false;
    if (nodeId >= 0 && nodeId < static_cast<int>(nodes_.size()))
    {
        nodes_[nodeId].selected = true;
        deselectGroups();
    }
    markDirty();
}

void NodeEditor::clearSelection()
{
    deselectGroups();
    selectNode(-1);
}

int NodeEditor::selectedNode() const
{
    for (size_t i = 0; i < nodes_.size(); ++i)
        if (nodes_[i].selected) return static_cast<int>(i);
    return -1;
}

// ─────────────────────────────────────────────────────────────────────────────
//  Multi selection
// ─────────────────────────────────────────────────────────────────────────────

void NodeEditor::setMultiSelect(bool on)
{
    if (on == multiSelect_) return;
    multiSelect_ = on;
    updateFocusable();
    if (on) return;
    if (dragMode_ == DragMode::Box || dragMode_ == DragMode::MoveNode) endDrag();
    selectNode(selectedNode());
}

void NodeEditor::selectedNodes(ct::Vector<int>& out) const
{
    out.clear();
    for (size_t i = 0; i < nodes_.size(); ++i)
        if (nodes_[i].selected) out.push_back(static_cast<int>(i));
}

void NodeEditor::setSelectedNodes(const ct::Vector<int>& ids)
{
    for (auto& n: nodes_) n.selected = false;
    for (int id: ids)
    {
        if (id < 0 || id >= static_cast<int>(nodes_.size())) continue;
        nodes_[id].selected = true;
        deselectGroups();
        if (!multiSelect_) break;
    }
    markDirty();
}

void NodeEditor::selectAll()
{
    if (!multiSelect_) return;
    if (!nodes_.empty()) deselectGroups();
    for (auto& n: nodes_) n.selected = true;
    markDirty();
}

void NodeEditor::setView(float panX, float panY, float zoom)
{
    panX_ = Math::sane(panX, panX_, -1e7f, 1e7f);
    panY_ = Math::sane(panY, panY_, -1e7f, 1e7f);
    zoom_ = Math::sane(zoom, zoom_, 0.2f, 4.0f);
    fitPending_ = false;
    autoFit_ = false;
    markDirty();
}

void NodeEditor::readSelection(ct::Vector<uint8_t>& out) const
{
    out.clear();
    for (const auto& n: nodes_) out.push_back(n.selected ? 1 : 0);
}

bool NodeEditor::selectionDiffers(const ct::Vector<uint8_t>& before) const
{
    for (size_t i = 0; i < nodes_.size(); ++i)
        if (nodes_[i].selected != (i < before.size() && before[i] != 0)) return true;
    return false;
}

void NodeEditor::pressNode(int nodeId, MouseEvent& e)
{
    ct::Vector<uint8_t> before;
    readSelection(before);
    endDrag();
    deselectGroups();
    const bool plain = !e.ctrl && !e.shift;
    Node& n = nodes_[nodeId];
    if (e.ctrl) n.selected = !n.selected;
    else if (e.shift)
        n.selected = true;
    else if (!n.selected)
        selectNode(nodeId);
    else
        reduceOnRelease_ = true;

    if (n.selected)
    {
        dragMode_ = DragMode::MoveNode;
        dragNode_ = nodeId;
        dragStartX_ = e.x;
        dragStartY_ = e.y;
        nodeStartX_ = n.x;
        nodeStartY_ = n.y;
        for (size_t i = 0; i < nodes_.size(); ++i)
            if (nodes_[i].selected) dragGroup_.push_back({ static_cast<int>(i), nodes_[i].x, nodes_[i].y });
    }
    e.consumed = true;
    markDirty();
    const bool twice = e.clickCount >= 2;
    if (selectionDiffers(before) && WidgetApp::instance().emitGone(this, selectionSetChanged)) return;
    // (a handler may have removed nodes: dragNode_ follows the pressed one, or is -1)
    if (!plain || dragNode_ < 0) return;
    if (twice) onNodeActivated.emit(dragNode_);
    else
        onNodeSelected.emit(dragNode_);
}

void NodeEditor::updateBox()
{
    const float ax = gx(boxAnchorX_), ay = gy(boxAnchorY_);
    const float x0 = fminf(ax, boxX_), x1 = fmaxf(ax, boxX_);
    const float y0 = fminf(ay, boxY_), y1 = fmaxf(ay, boxY_);
    for (size_t i = 0; i < nodes_.size(); ++i)
    {
        Node& n = nodes_[i];
        const float nx = gx(n.x), ny = gy(n.y);
        const bool touched = nx <= x1 && nx + n.w * zoom_ >= x0 && ny <= y1 && ny + nodeHeight(n) * zoom_ >= y0;
        n.selected = touched || (boxAdd_ && i < selBefore_.size() && selBefore_[i] != 0);
    }
    markDirty();
}

void NodeEditor::releaseMulti(DragMode mode, int grabbed)
{
    WidgetApp& app = WidgetApp::instance();
    if (mode == DragMode::Box)
    {
        const bool boxed = dragStarted_, add = boxAdd_;
        if (!boxed && !add)
            for (auto& n: nodes_) n.selected = false;
        const bool changed = selectionDiffers(selBefore_);
        endDrag();
        if (changed && app.emitGone(this, selectionSetChanged)) return;
        if (!boxed && !add) onNothingSelected.emit();
        return;
    }
    if (!dragStarted_)
    {
        const bool reduce = reduceOnRelease_ && grabbed >= 0 && grabbed < static_cast<int>(nodes_.size());
        endDrag();
        if (!reduce) return;
        ct::Vector<uint8_t> before;
        readSelection(before);
        selectNode(grabbed);
        if (selectionDiffers(before)) selectionSetChanged.emit();
        return;
    }
    ct::Vector<int> moved;
    for (const DragStart& s: dragGroup_)
        if (s.node < static_cast<int>(nodes_.size()) && (nodes_[s.node].x != s.x || nodes_[s.node].y != s.y))
            moved.push_back(s.node);
    endDrag();
    for (size_t k = moved.size(); k-- > 0;)
    {
        const int i = moved[k];
        if (i >= static_cast<int>(nodes_.size())) continue;
        if (app.emitGone(this, onNodeMoved, i, nodes_[i].x, nodes_[i].y)) return;
    }
}

void NodeEditor::cancelDrag()
{
    if (dragMode_ == DragMode::Box)
    {
        for (size_t i = 0; i < nodes_.size(); ++i) nodes_[i].selected = i < selBefore_.size() && selBefore_[i] != 0;
    }
    else
    {
        for (const DragStart& s: dragGroup_)
        {
            if (s.node >= static_cast<int>(nodes_.size())) continue;
            nodes_[s.node].x = s.x;
            nodes_[s.node].y = s.y;
        }
        for (const DragStart& s: dragFrames_)
        {
            if (s.node >= groupCount()) continue;
            groups_[s.node].x = s.x;
            groups_[s.node].y = s.y;
        }
        if (dragGroupId_ >= 0 && dragGroupId_ < groupCount())
        {
            NodeGroup& g = groups_[dragGroupId_];
            g.x = groupStartX_;
            g.y = groupStartY_;
            g.w = groupStartW_;
            g.h = groupStartH_;
            groupOrderDirty_ = true;
        }
    }
    endDrag();
    markDirty();
}

void NodeEditor::keyMulti(KeyEvent& e)
{
    WidgetApp& app = WidgetApp::instance();
    if (e.key == Key::Escape)
    {
        if (dragMode_ == DragMode::Box || dragMode_ == DragMode::MoveNode)
        {
            e.consumed = true;
            cancelDrag();
        }
        else if (dragMode_ == DragMode::None && selectedNode() >= 0)
        {
            e.consumed = true;
            clearSelection();
            selectionSetChanged.emit();
        }
        return;
    }
    if (dragMode_ != DragMode::None) return;
    if (e.ctrl && e.key == Key::A)
    {
        e.consumed = true;
        ct::Vector<uint8_t> before;
        readSelection(before);
        selectAll();
        if (selectionDiffers(before)) selectionSetChanged.emit();
        return;
    }
    const float step = gridSnap_ > 0.0f && gridSnap_ < 1e6f ? gridSnap_ : 1.0f;
    float dx = 0.0f, dy = 0.0f;
    if (!e.ctrl && !e.alt)
    {
        if (e.key == Key::Left) dx = -step;
        else if (e.key == Key::Right)
            dx = step;
        else if (e.key == Key::Up)
            dy = -step;
        else if (e.key == Key::Down)
            dy = step;
    }
    const bool remove = editRequests_ && e.key == Key::Delete;
    if (dx == 0.0f && dy == 0.0f && !remove) return;
    ct::Vector<int> ids;
    selectedNodes(ids);
    if (ids.empty() && !remove) return;
    e.consumed = true;
    if (!remove)
    {
        for (int i: ids)
        {
            nodes_[i].x += dx;
            nodes_[i].y += dy;
        }
        markDirty();
    }
    for (size_t k = ids.size(); k-- > 0;)
    {
        const int i = ids[k];
        if (i >= static_cast<int>(nodes_.size())) continue;
        if (remove)
        {
            if (app.emitGone(this, onNodeDeleteRequested, i)) return;
        }
        else if (app.emitGone(this, onNodeMoved, i, nodes_[i].x, nodes_[i].y))
            return;
    }
}

// ─────────────────────────────────────────────────────────────────────────────
//  Groups
// ─────────────────────────────────────────────────────────────────────────────

int NodeEditor::addGroup(const String& title, float x, float y, float w, float h)
{
    NodeGroup g;
    g.title = title;
    groups_.push_back(std::move(g));
    groupTitles_.resize(groups_.size());
    const int id = groupCount() - 1;
    setGroupRect(id, x, y, w, h);
    updateFocusable();
    return id;
}

int NodeEditor::groupAround(const ct::Vector<int>& nodes, const String& title)
{
    float minX = 0, minY = 0, maxX = 0, maxY = 0;
    bool any = false;
    for (int i: nodes)
    {
        if (i < 0 || i >= nodeCount()) continue;
        const Node& n = nodes_[i];
        const float r = n.x + n.w, b = n.y + nodeHeight(n);
        minX = any ? fminf(minX, n.x) : n.x;
        minY = any ? fminf(minY, n.y) : n.y;
        maxX = any ? fmaxf(maxX, r) : r;
        maxY = any ? fmaxf(maxY, b) : b;
        any = true;
    }
    if (!any) return -1;
    const float top = minY - kGroupMargin - kNodeHeaderH;
    return addGroup(title, minX - kGroupMargin, top, maxX - minX + 2.0f * kGroupMargin, maxY + kGroupMargin - top);
}

void NodeEditor::removeGroup(int id)
{
    if (id < 0 || id >= groupCount()) return;
    groups_.erase(groups_.begin() + id);
    groupTitles_.erase(groupTitles_.begin() + id);
    groupOrderDirty_ = true;
    // The drag goes on with its frame, or ends with it
    if (dragGroupId_ == id) endDrag();
    else if (dragGroupId_ > id)
        --dragGroupId_;
    for (size_t i = 0; i < dragFrames_.size();)
    {
        if (dragFrames_[i].node == id)
        {
            dragFrames_.erase(dragFrames_.begin() + i);
            continue;
        }
        if (dragFrames_[i].node > id) --dragFrames_[i].node;
        ++i;
    }
    updateFocusable();
    markDirty();
}

void NodeEditor::setGroupTitle(int id, const String& title)
{
    if (id < 0 || id >= groupCount() || groups_[id].title == title) return;
    groups_[id].title = title;
    markDirty();
}

void NodeEditor::setGroupColor(int id, const Color& c)
{
    if (id < 0 || id >= groupCount()) return;
    groups_[id].color = c;
    markDirty();
}

void NodeEditor::setGroupRect(int id, float x, float y, float w, float h)
{
    if (id < 0 || id >= groupCount()) return;
    NodeGroup& g = groups_[id];
    g.x = Math::sane(x, g.x, -1e7f, 1e7f);
    g.y = Math::sane(y, g.y, -1e7f, 1e7f);
    g.w = Math::sane(w, g.w, kGroupMinW, 1e7f);
    g.h = Math::sane(h, g.h, kGroupMinH, 1e7f);
    groupOrderDirty_ = true;
    markDirty();
}

void NodeEditor::groupNodes(int id, ct::Vector<int>& out) const
{
    out.clear();
    if (id < 0 || id >= groupCount()) return;
    const NodeGroup& g = groups_[id];
    for (int i = 0; i < nodeCount(); ++i)
    {
        const Node& n = nodes_[i];
        if (n.x >= g.x && n.y >= g.y && n.x + n.w <= g.x + g.w && n.y + nodeHeight(n) <= g.y + g.h) out.push_back(i);
    }
}

int NodeEditor::selectedGroup() const
{
    for (int i = 0; i < groupCount(); ++i)
        if (groups_[i].selected) return i;
    return -1;
}

void NodeEditor::deselectGroups()
{
    for (auto& g: groups_)
    {
        if (!g.selected) continue;
        g.selected = false;
        markDirty();
    }
}

void NodeEditor::selectGroup(int id)
{
    deselectGroups();
    if (id < 0 || id >= groupCount()) return;
    for (auto& n: nodes_) n.selected = false;
    groups_[id].selected = true;
    markDirty();
}

void NodeEditor::orderGroups()
{
    if (!groupOrderDirty_ && groupOrder_.size() == groups_.size()) return;
    groupOrderDirty_ = false;
    groupOrder_.resize(groups_.size());
    for (int i = 0; i < groupCount(); ++i) groupOrder_[i] = i;
    ct::sort(groupOrder_.begin(), groupOrder_.end(), [this](int a, int b)
            {
                const float aa = groups_[a].w * groups_[a].h, ab = groups_[b].w * groups_[b].h;
                return aa != ab ? aa > ab : a < b;
            });
}

// The frame whose title bar or resize corner is at the point, the one painted on top first
int NodeEditor::groupAt(float mx, float my, bool& corner)
{
    orderGroups();
    const float grip = fmaxf(10.0f, kGroupCorner * zoom_);
    for (size_t k = groupOrder_.size(); k-- > 0;)
    {
        const NodeGroup& g = groups_[groupOrder_[k]];
        const float x = gx(g.x), y = gy(g.y), r = x + g.w * zoom_, b = y + g.h * zoom_;
        if (mx < x || mx > r || my < y || my > b) continue;
        corner = mx >= r - grip && my >= b - grip;
        if (corner || my < y + kNodeHeaderH * zoom_) return groupOrder_[k];
    }
    return -1;
}

void NodeEditor::pressGroup(int id, bool corner, MouseEvent& e)
{
    ct::Vector<uint8_t> before;
    if (multiSelect_) readSelection(before);
    endDrag();
    selectGroup(id);

    const NodeGroup& g = groups_[id];
    dragMode_ = corner ? DragMode::ResizeGroup : DragMode::MoveGroup;
    dragGroupId_ = id;
    dragStartX_ = e.x;
    dragStartY_ = e.y;
    groupStartX_ = g.x;
    groupStartY_ = g.y;
    groupStartW_ = g.w;
    groupStartH_ = g.h;
    // What is inside at the press goes with the frame; Alt takes the frame alone
    if (!corner && !e.alt)
    {
        ct::Vector<int> inside;
        groupNodes(id, inside);
        for (int i: inside) dragGroup_.push_back({ i, nodes_[i].x, nodes_[i].y });
        for (int i = 0; i < groupCount(); ++i)
        {
            const NodeGroup& o = groups_[i];
            if (i != id && o.x >= g.x && o.y >= g.y && o.x + o.w <= g.x + g.w && o.y + o.h <= g.y + g.h)
                dragFrames_.push_back({ i, o.x, o.y });
        }
    }
    e.consumed = true;
    const bool twice = e.clickCount >= 2 && !corner;
    if (multiSelect_ && selectionDiffers(before) && WidgetApp::instance().emitGone(this, selectionSetChanged)) return;
    // (a handler may have removed frames: dragGroupId_ follows the pressed one, or is -1)
    if (dragGroupId_ < 0) return;
    if (twice) onGroupActivated.emit(dragGroupId_);
    else
        onGroupSelected.emit(dragGroupId_);
}

void NodeEditor::moveGroupDrag(float x, float y)
{
    if (dragGroupId_ < 0 || dragGroupId_ >= groupCount()) return;
    if (!dragStarted_ && fabsf(x - dragStartX_) < kDragThreshold && fabsf(y - dragStartY_) < kDragThreshold) return;
    dragStarted_ = true;
    const float dx = (x - dragStartX_) / zoom_, dy = (y - dragStartY_) / zoom_;
    auto snap = [this](float v) { return gridSnap_ > 0 ? roundf(v / gridSnap_) * gridSnap_ : v; };
    NodeGroup& g = groups_[dragGroupId_];
    if (dragMode_ == DragMode::ResizeGroup)
    {
        const float r = snap(groupStartX_ + groupStartW_ + dx), b = snap(groupStartY_ + groupStartH_ + dy);
        setGroupRect(dragGroupId_, g.x, g.y, r - g.x, b - g.y);
        return;
    }
    g.x = snap(groupStartX_ + dx);
    g.y = snap(groupStartY_ + dy);
    const float mx = g.x - groupStartX_, my = g.y - groupStartY_;
    for (const DragStart& s: dragFrames_)
    {
        if (s.node >= groupCount()) continue;
        groups_[s.node].x = s.x + mx;
        groups_[s.node].y = s.y + my;
    }
    for (const DragStart& s: dragGroup_)
    {
        if (s.node >= nodeCount()) continue;
        nodes_[s.node].x = s.x + mx;
        nodes_[s.node].y = s.y + my;
    }
    markDirty();
}

void NodeEditor::releaseGroup()
{
    ct::Vector<int> moved, frames;
    for (const DragStart& s: dragGroup_)
        if (s.node < nodeCount() && (nodes_[s.node].x != s.x || nodes_[s.node].y != s.y)) moved.push_back(s.node);
    if (dragGroupId_ >= 0 && dragGroupId_ < groupCount())
    {
        const NodeGroup& g = groups_[dragGroupId_];
        const bool changed = g.x != groupStartX_ || g.y != groupStartY_ || g.w != groupStartW_ || g.h != groupStartH_;
        // highest first
        for (size_t k = dragFrames_.size(); k-- > 0;)
        {
            const DragStart& s = dragFrames_[k];
            if (changed && s.node > dragGroupId_ && s.node < groupCount()) frames.push_back(s.node);
        }
        if (changed) frames.push_back(dragGroupId_);
        for (size_t k = dragFrames_.size(); k-- > 0;)
        {
            const DragStart& s = dragFrames_[k];
            if (changed && s.node < dragGroupId_) frames.push_back(s.node);
        }
    }
    endDrag();
    WidgetApp& app = WidgetApp::instance();
    for (size_t k = moved.size(); k-- > 0;)
    {
        const int i = moved[k];
        if (i >= nodeCount()) continue;
        if (app.emitGone(this, onNodeMoved, i, nodes_[i].x, nodes_[i].y)) return;
    }
    for (int i: frames)
    {
        if (i >= groupCount()) continue;
        if (app.emitGone(this, onGroupMoved, i)) return;
    }
}

bool NodeEditor::keyGroup(KeyEvent& e)
{
    const bool dragging = dragMode_ == DragMode::MoveGroup || dragMode_ == DragMode::ResizeGroup;
    if (dragging)
    {
        e.consumed = true;
        if (e.key == Key::Escape) cancelDrag();
        return true;
    }
    const int id = selectedGroup();
    if (id < 0 || dragMode_ != DragMode::None) return false;
    if (e.key == Key::Escape)
    {
        e.consumed = true;
        deselectGroups();
        return true;
    }
    if (e.key != Key::Delete) return false;
    e.consumed = true;
    if (editRequests_) onGroupDeleteRequested.emit(id);
    else
    {
        removeGroup(id);
        onGroupRemoved.emit(id); // (last: a handler may destroy the editor)
    }
    return true;
}

void NodeEditor::paintGroups(PaintContext& ctx, const Rect& view)
{
    if (groups_.empty()) return;
    orderGroups();
    setupFont(ctx, Color(230, 232, 240, 255));
    ctx.font.scale = zoom_;
    const float asc = ctx.font.GetAscender();
    const float textH = ctx.font.GetFontSize();
    const uint32_t fontId = ctx.fontStamp().id;
    for (int id: groupOrder_)
    {
        const NodeGroup& g = groups_[id];
        const float x = gx(g.x), y = gy(g.y), w = g.w * zoom_, h = g.h * zoom_;
        if (x > view.x + view.w || y > view.y + view.h || x + w < view.x || y + h < view.y) continue;
        const Color c = g.color;
        const float bar = kNodeHeaderH * zoom_;
        ctx.fill.SetColor(c.r, c.g, c.b, static_cast<uint8_t>(c.a * 45 / 255));
        ctx.fillRect(x, y, w, h);
        ctx.fill.SetColor(c.r, c.g, c.b, static_cast<uint8_t>(c.a * 150 / 255));
        ctx.fillRect(x, y, w, bar);
        const Color edge = g.selected ? Color(255, 200, 60, 255) : Color(c.r, c.g, c.b, c.a);
        const float t = g.selected ? 2.0f : 1.0f;
        ctx.fill.SetColor(edge.r, edge.g, edge.b, edge.a);
        ctx.fillRect(x, y, w, t);
        ctx.fillRect(x, y + h - t, w, t);
        ctx.fillRect(x, y, t, h);
        ctx.fillRect(x + w - t, y, t, h);
        // the resize grip
        const float grip = kGroupCorner * zoom_;
        for (int i = 1; i <= 3; ++i)
        {
            const float len = grip * i / 3.0f;
            ctx.fillRect(x + w - len, y + h - 4.0f * zoom_ * (4 - i), len, 1.0f);
        }
        ctx.font.SetColor(Color(230, 232, 240, 255));
        ctx.printElided(Rect(x + 8 * zoom_, y, w - 16 * zoom_, bar), g.title, y + (bar - textH) * 0.5f + asc, asc,
                groupTitles_[id], fontId);
    }
    ctx.font.scale = 1.0f;
}

// ─────────────────────────────────────────────────────────────────────────────
//  Minimap
// ─────────────────────────────────────────────────────────────────────────────

void NodeEditor::setMinimap(bool on)
{
    if (on == minimap_) return;
    minimap_ = on;
    if (!on && dragMode_ == DragMode::Minimap) endDrag();
    markDirty();
}

void NodeEditor::setMinimapSize(float w, float h)
{
    const float nw = Math::sane(w, minimapW_, 40.0f, 2000.0f), nh = Math::sane(h, minimapH_, 40.0f, 2000.0f);
    if (nw == minimapW_ && nh == minimapH_) return;
    minimapW_ = nw;
    minimapH_ = nh;
    if (minimap_) markDirty();
}

// Empty when the editor is too small for it
Rect NodeEditor::minimapRect() const
{
    const Rect b = absoluteRect();
    const float w = fminf(minimapW_, b.w - 2.0f * kMinimapMargin), h = fminf(minimapH_, b.h - 2.0f * kMinimapMargin);
    if (w < 16.0f || h < 16.0f) return Rect(0, 0, 0, 0);
    return Rect(b.x + b.w - kMinimapMargin - w, b.y + b.h - kMinimapMargin - h, w, h);
}

// The whole graph together with the view, centred in the box with its aspect kept
NodeEditor::MinimapMap NodeEditor::minimapMap() const
{
    MinimapMap m;
    m.box = minimapRect();
    const Rect b = absoluteRect();
    float x0 = panX_, y0 = panY_, x1 = panX_ + b.w / zoom_, y1 = panY_ + b.h / zoom_;
    auto add = [&](float x, float y, float w, float h)
    {
        x0 = fminf(x0, x);
        y0 = fminf(y0, y);
        x1 = fmaxf(x1, x + w);
        y1 = fmaxf(y1, y + h);
    };
    for (const auto& g: groups_) add(g.x, g.y, g.w, g.h);
    for (const auto& n: nodes_) add(n.x, n.y, n.w, nodeHeight(n));
    const float w = fmaxf(x1 - x0, 1.0f), h = fmaxf(y1 - y0, 1.0f);
    m.scale = fminf((m.box.w - 8.0f) / w, (m.box.h - 8.0f) / h);
    m.x = m.box.x + (m.box.w - w * m.scale) * 0.5f - x0 * m.scale;
    m.y = m.box.y + (m.box.h - h * m.scale) * 0.5f - y0 * m.scale;
    return m;
}

void NodeEditor::centreFromMinimap(float mx, float my)
{
    const Rect b = absoluteRect();
    const float x = (mx - minimapDrag_.x) / minimapDrag_.scale - b.w * 0.5f / zoom_;
    const float y = (my - minimapDrag_.y) / minimapDrag_.scale - b.h * 0.5f / zoom_;
    setView(x, y, zoom_);
}

void NodeEditor::paintMinimap(PaintContext& ctx)
{
    const MinimapMap m = dragMode_ == DragMode::Minimap ? minimapDrag_ : minimapMap();
    if (m.box.w <= 0.0f) return;
    const EditorColors& ec = Theme::instance().editor;
    const Color& canvas = bgColor_.a > 0 ? bgColor_ : ec.nodeBg;
    ctx.pushClip(m.box);
    ctx.fill.SetColor(canvas.r, canvas.g, canvas.b, 235);
    ctx.fillRect(m.box.x, m.box.y, m.box.w, m.box.h);
    for (const auto& g: groups_)
    {
        ctx.fill.SetColor(g.color.r, g.color.g, g.color.b, static_cast<uint8_t>(g.color.a * 90 / 255));
        ctx.fillRect(m.x + g.x * m.scale, m.y + g.y * m.scale, fmaxf(1.0f, g.w * m.scale), fmaxf(1.0f, g.h * m.scale));
    }
    for (const auto& n: nodes_)
    {
        const Color c = !n.error.empty() ? Color(235, 60, 60, 255)
                : n.selected             ? Color(255, 200, 60, 255)
                                         : n.headerColor;
        ctx.fill.SetColor(c.r, c.g, c.b, c.a);
        ctx.fillRect(m.x + n.x * m.scale, m.y + n.y * m.scale, fmaxf(1.0f, n.w * m.scale),
                fmaxf(1.0f, nodeHeight(n) * m.scale));
    }
    // the view
    const Rect b = absoluteRect();
    const float vx = m.x + panX_ * m.scale, vy = m.y + panY_ * m.scale;
    const float vw = b.w / zoom_ * m.scale, vh = b.h / zoom_ * m.scale;
    ctx.fill.SetColor(255, 200, 60, 200);
    ctx.fillRect(vx, vy, vw, 1);
    ctx.fillRect(vx, vy + vh - 1, vw, 1);
    ctx.fillRect(vx, vy, 1, vh);
    ctx.fillRect(vx + vw - 1, vy, 1, vh);
    ctx.popClip();
    ctx.fill.SetColor(ec.nodeBorder);
    ctx.fillRect(m.box.x, m.box.y, m.box.w, 1);
    ctx.fillRect(m.box.x, m.box.y + m.box.h - 1, m.box.w, 1);
    ctx.fillRect(m.box.x, m.box.y, 1, m.box.h);
    ctx.fillRect(m.box.x + m.box.w - 1, m.box.y, 1, m.box.h);
}

void NodeEditor::paintBox(PaintContext& ctx)
{
    const float ax = gx(boxAnchorX_), ay = gy(boxAnchorY_);
    const float x0 = fminf(ax, boxX_), x1 = fmaxf(ax, boxX_);
    const float y0 = fminf(ay, boxY_), y1 = fmaxf(ay, boxY_);
    // (the colours of the Timeline's box)
    ctx.fill.SetColor(255, 200, 60, 36);
    ctx.fillRect(x0, y0, x1 - x0, y1 - y0);
    ctx.fill.SetColor(255, 200, 60, 200);
    ctx.fillRect(x0, y0, x1 - x0, 1);
    ctx.fillRect(x0, y1 - 1, x1 - x0, 1);
    ctx.fillRect(x0, y0, 1, y1 - y0);
    ctx.fillRect(x1 - 1, y0, 1, y1 - y0);
}

void NodeEditor::fitAll()
{
    fitAll(0.0f);
}

void NodeEditor::fitAll(float minZoom)
{
    fitMinZoom_ = minZoom;
    fitPending_ = true;
    markDirty();
}

void NodeEditor::startFit()
{
    const Rect b = absoluteRect();
    float zoom = 1.0f;
    float cx = 0.0f;
    float cy = 0.0f;
    const bool any = !nodes_.empty() || !groups_.empty();
    float right = 0.0f;
    if (any)
    {
        float minX = nodes_.empty() ? groups_[0].x : nodes_[0].x;
        float minY = nodes_.empty() ? groups_[0].y : nodes_[0].y;
        float maxX = minX, maxY = minY;
        for (const auto& g: groups_)
        {
            minX = std::min(minX, g.x);
            maxX = std::max(maxX, g.x + g.w);
            minY = std::min(minY, g.y);
            maxY = std::max(maxY, g.y + g.h);
        }
        for (const auto& n: nodes_)
        {
            minX = std::min(minX, n.x);
            maxX = std::max(maxX, n.x + n.w);
            minY = std::min(minY, n.y);
            maxY = std::max(maxY, n.y + nodeHeight(n));
        }
        right = maxX;
        cx = (minX + maxX) * 0.5f;
        cy = (minY + maxY) * 0.5f;
        const float w = (maxX - minX) + 80.0f;
        const float h = (maxY - minY) + 80.0f;
        zoom = std::min(1.0f, std::min(b.w / w, b.h / h));
    }
    const bool cropped = fitMinZoom_ > zoom && any;
    if (cropped) zoom = fitMinZoom_;
    zoom_ = std::clamp(zoom, 0.2f, 4.0f);
    panX_ = cx - b.w * 0.5f / zoom_;
    panY_ = cy - b.h * 0.5f / zoom_;
    if (cropped) panX_ = right + 20.0f - b.w / zoom_;
    fitPending_ = false;
    autoFit_ = true;
    fitW_ = b.w;
    fitH_ = b.h;
}

// ─────────────────────────────────────────────────────────────────────────────
//  Coordinate transforms
// ─────────────────────────────────────────────────────────────────────────────

float NodeEditor::gx(float x) const
{
    Rect b = absoluteRect();
    return b.x + (x - panX_) * zoom_;
}
float NodeEditor::gy(float y) const
{
    Rect b = absoluteRect();
    return b.y + (y - panY_) * zoom_;
}
float NodeEditor::sx(float x) const
{
    Rect b = absoluteRect();
    return (x - b.x) / zoom_ + panX_;
}
float NodeEditor::sy(float y) const
{
    Rect b = absoluteRect();
    return (y - b.y) / zoom_ + panY_;
}

float NodeEditor::nodeHeight(const Node& n) const
{
    int inputs = 0, outputs = 0;
    for (const auto& p: n.pins)
    {
        if (p.dir == PinDir::Input) ++inputs;
        else
            ++outputs;
    }
    const float rows = pinsTop(n) + std::max(inputs, outputs) * kPinH;
    if (n.image.value != 0) return rows + 4.0f + n.imageH + 8.0f;
    return rows + 8.0f;
}

float NodeEditor::imageTop(const Node& n) const
{
    int inputs = 0, outputs = 0;
    for (const auto& p: n.pins)
    {
        if (p.dir == PinDir::Input) ++inputs;
        else
            ++outputs;
    }
    return pinsTop(n) + std::max(inputs, outputs) * kPinH + 4.0f;
}

float NodeEditor::requiredWidth(PaintContext& ctx, const Node& n) const
{
    constexpr float kTextMargin = 8.0f;
    constexpr float kPinInset = kPinRadius + 4.0f;
    constexpr float kLabelGap = 14.0f;
    float w = std::max(n.minW, ctx.font.GetTextWidth(n.title.c_str()) + 2.0f * kTextMargin + 8.0f);
    if (!n.detail.empty())
        w = std::max(w, ctx.font.GetTextWidth(n.detail.c_str()) + 2.0f * kTextMargin);
    size_t inputs = 0, outputs = 0;
    for (const auto& p: n.pins) (p.dir == PinDir::Input ? inputs : outputs)++;
    const size_t rows = std::max(inputs, outputs);
    // the i-th pin of a side: the widths are read as they are needed, nothing is collected (this runs in every paint)
    auto nthWidth = [&](PinDir dir, size_t index)
    {
        size_t seen = 0;
        for (const auto& p: n.pins)
            if (p.dir == dir && seen++ == index) return ctx.font.GetTextWidth(p.name.c_str());
        return 0.0f;
    };
    for (size_t i = 0; i < rows; ++i)
    {
        const float a = i < inputs ? nthWidth(PinDir::Input, i) : 0.0f;
        const float b = i < outputs ? nthWidth(PinDir::Output, i) : 0.0f;
        const float gap = (a > 0.0f && b > 0.0f) ? kLabelGap : 0.0f;
        w = std::max(w, a + b + gap + 2.0f * kPinInset);
    }
    if (n.image.value != 0) w = std::max(w, n.imageW + 2.0f * kTextMargin);
    return std::ceil(w);
}

static uint64_t mix(uint64_t h, uint64_t v)
{
    h = (h ^ v) * 0x9E3779B97F4A7C15ull;
    return h ^ (h >> 32);
}

static uint64_t mixText(uint64_t h, const String& s)
{
    const char* p = s.data();
    size_t left = s.size();
    h = mix(h, left);
    for (; left >= 8; left -= 8, p += 8)
    {
        uint64_t w;
        memcpy(&w, p, 8);
        h = mix(h, w);
    }
    uint64_t w = 0;
    if (left > 0) memcpy(&w, p, left);
    return mix(h, w);
}

static uint64_t mixFloat(uint64_t h, float v)
{
    uint32_t bits;
    memcpy(&bits, &v, 4);
    return mix(h, bits);
}

bool NodeEditor::updateNodeWidths(PaintContext& ctx)
{
    setupFont(ctx, Color(230, 232, 240, 255));
    const Font* font = ctx.activeFont();
    uint64_t with = mix(1, static_cast<uint64_t>(reinterpret_cast<uintptr_t>(font)));
    with = mixFloat(mixFloat(with, ctx.font.scale), ctx.font.GetFontSize());
    with = mix(mix(with, font ? font->atlasGeneration() : 0u), Font::epoch() * 4u + static_cast<uint32_t>(ctx.drawList.kerning()));
    if (with != measuredWith_ || !font)
    {
        measured_.clear();
        measuredWith_ = with;
    }
    measured_.resize(nodes_.size());
    bool changed = false;
    size_t at = 0;
    for (auto& n: nodes_)
    {
        uint64_t texts = mixText(mixText(2, n.title), n.detail);
        for (const Pin& p: n.pins) texts = mixText(mix(texts, static_cast<uint64_t>(p.dir)), p.name);
        texts = mixFloat(mix(texts, n.image.value != 0 ? 1u : 0u), n.imageW);
        texts = mixFloat(texts, n.minW);
        Measured& m = measured_[at++];
        if (m.texts != texts)
        {
            m.width = requiredWidth(ctx, n);
            m.texts = texts;
        }
        const float w = m.width;
        if (w != n.w)
        {
            n.w = w;
            changed = true;
        }
    }
    return changed;
}

float NodeEditor::pinsTop(const Node& n) const
{
    return kNodeHeaderH + (n.detail.empty() ? 0.0f : kPinH);
}

void NodeEditor::getPinPos(int nodeId, int pinIdx, float& px, float& py) const
{
    const auto& n = nodes_[nodeId];
    const auto& pin = n.pins[pinIdx];

    int idx = 0;
    for (int i = 0; i < pinIdx; ++i)
        if (n.pins[i].dir == pin.dir) ++idx;

    if (pin.dir == PinDir::Input)
    {
        px = gx(n.x);
        py = gy(n.y + pinsTop(n) + idx * kPinH + kPinH * 0.5f);
    }
    else
    {
        px = gx(n.x + n.w);
        py = gy(n.y + pinsTop(n) + idx * kPinH + kPinH * 0.5f);
    }
}

Color NodeEditor::pinColor(PinType t) const
{
    switch (t)
    {
        case PinType::Float:
            return Color(160, 200, 100, 255);
        case PinType::Vec2:
            return Color(100, 200, 160, 255);
        case PinType::Vec3:
            return Color(100, 160, 220, 255);
        case PinType::Vec4:
            return Color(180, 100, 220, 255);
        case PinType::Color:
            return Color(255, 200, 60, 255);
        case PinType::Bool:
            return Color(220, 100, 100, 255);
        case PinType::Int:
            return Color(100, 220, 200, 255);
        case PinType::String:
            return Color(200, 180, 140, 255);
        case PinType::Any:
            return Color(180, 180, 180, 255);
    }
    return Color(180, 180, 180, 255);
}

// ─────────────────────────────────────────────────────────────────────────────
//  Hit testing
// ─────────────────────────────────────────────────────────────────────────────

NodeEditor::NodeHit NodeEditor::hitTest(float mx, float my) const
{
    const float pinR = std::max(8.0f, kPinRadius * zoom_ + 4.0f);
    const float pinR2 = pinR * pinR;

    // Iterate in reverse so topmost (last-drawn) nodes are tested first
    for (int i = static_cast<int>(nodes_.size()) - 1; i >= 0; --i)
    {
        const auto& n = nodes_[i];
        const float nh = nodeHeight(n);

        // Pins
        for (int pi = 0; pi < static_cast<int>(n.pins.size()); ++pi)
        {
            float px, py;
            getPinPos(i, pi, px, py);
            float dx = mx - px, dy = my - py;
            if (dx * dx + dy * dy < pinR2) return { i, pi, false };
        }

        // Node body
        float nx = gx(n.x), ny = gy(n.y);
        float nw = n.w * zoom_, nhz = nh * zoom_;
        if (mx >= nx && mx <= nx + nw && my >= ny && my <= ny + nhz)
        {
            bool onHdr = (my < ny + kNodeHeaderH * zoom_);
            return { i, -1, onHdr };
        }
    }
    return {};
}

// ─────────────────────────────────────────────────────────────────────────────
//  Mouse interaction
// ─────────────────────────────────────────────────────────────────────────────

void NodeEditor::onMousePress(MouseEvent& e)
{
    // Another button does not break into a box or a group move
    if (e.button != 0 && (dragMode_ == DragMode::MoveGroup || dragMode_ == DragMode::ResizeGroup ||
                                 dragMode_ == DragMode::Minimap ||
                                 (multiSelect_ && (dragMode_ == DragMode::Box || dragMode_ == DragMode::MoveNode))))
    {
        e.consumed = true;
        return;
    }

    // Nothing under the minimap gets the press
    if (minimap_ && minimapRect().contains(e.x, e.y))
    {
        e.consumed = true;
        if (e.button != 0) return;
        endDrag();
        minimapDrag_ = minimapMap();
        dragMode_ = DragMode::Minimap;
        centreFromMinimap(e.x, e.y);
        return;
    }

    // ── Middle button → pan ──────────────────────────────────────────────
    if (e.button == 2)
    {
        autoFit_ = false;
        dragMode_ = DragMode::Pan;
        dragStartX_ = e.x;
        dragStartY_ = e.y;
        panStartX_ = panX_;
        panStartY_ = panY_;
        e.consumed = true;
        return;
    }

    // ── Right button → delete nearest link ───────────────────────────────
    if (e.button == 1)
    {
        e.consumed = true;
        float bestD2 = 12.0f * 12.0f;
        int del = -1;
        for (int li = 0; li < static_cast<int>(links_.size()); ++li)
        {
            float x0, y0, x1, y1;
            getPinPos(links_[li].srcNode, links_[li].srcPin, x0, y0);
            getPinPos(links_[li].dstNode, links_[li].dstPin, x1, y1);
            float dist = std::max(30.0f, std::fabs(x1 - x0) * 0.5f);
            float cx0 = x0 + dist, cx1 = x1 - dist;
            // Sample Bezier at 16 points
            for (int si = 1; si <= 16; ++si)
            {
                float t = float(si) / 16.0f, it = 1.0f - t;
                float bx = it * it * it * x0 + 3 * it * it * t * cx0 + 3 * it * t * t * cx1 +
                           t * t * t * x1;
                float by = it * it * it * y0 + 3 * it * it * t * y0 + 3 * it * t * t * y1 +
                           t * t * t * y1;
                float d2 = (e.x - bx) * (e.x - bx) + (e.y - by) * (e.y - by);
                if (d2 < bestD2)
                {
                    bestD2 = d2;
                    del = li;
                }
            }
        }
        // The title bar of a frame, where no link or node is in front of it
        bool corner = false;
        const int frame = del < 0 && hitTest(e.x, e.y).node < 0 ? groupAt(e.x, e.y, corner) : -1;
        if (frame >= 0 && !corner)
        {
            ct::Vector<uint8_t> before;
            if (multiSelect_) readSelection(before);
            selectGroup(frame);
            if (multiSelect_ && selectionDiffers(before))
            {
                if (WidgetApp::instance().emitGone(this, selectionSetChanged) || frame >= groupCount()) return;
            }
            onGroupContextRequested.emit(frame, e.x, e.y);
            return;
        }
        if (editRequests_)
        {
            if (del >= 0)
            {
                const Link link = links_[del];
                onLinkRemoveRequested.emit(link.srcNode, link.srcPin, link.dstNode, link.dstPin);
                return;
            }
            const auto hit = hitTest(e.x, e.y);
            if (hit.node >= 0)
            {
                // With several selected, a right click on one of them keeps them
                if (!multiSelect_ || !nodes_[hit.node].selected)
                {
                    ct::Vector<uint8_t> before;
                    if (multiSelect_) readSelection(before);
                    selectNode(hit.node);
                    if (multiSelect_ && selectionDiffers(before))
                    {
                        if (WidgetApp::instance().emitGone(this, selectionSetChanged) || hit.node >= nodeCount()) return;
                    }
                    onNodeSelected.emit(hit.node);
                }
                else
                {
                    ct::Vector<int> ids;
                    selectedNodes(ids);
                    if (ids.size() == 1) onNodeSelected.emit(hit.node);
                }
                if (hit.node >= nodeCount()) return;
                onNodeContextRequested.emit(hit.node, e.x, e.y);
                return;
            }
            onContextRequested.emit(e.x, e.y, sx(e.x), sy(e.y));
            return;
        }
        if (del >= 0) removeLink(del);
        return;
    }

    if (e.button != 0) return;

    // ── Left button ──────────────────────────────────────────────────────
    auto hit = hitTest(e.x, e.y);

    // Pin hit → start connection (or detach existing input link)
    if (hit.pin >= 0)
    {
        auto& hitPin = nodes_[hit.node].pins[hit.pin];

        // If dragging from an input that already has a link → detach & re-drag
        if (hitPin.dir == PinDir::Input)
        {
            for (int li = 0; li < static_cast<int>(links_.size()); ++li)
            {
                if (links_[li].dstNode == hit.node && links_[li].dstPin == hit.pin)
                {
                    int sn = links_[li].srcNode;
                    int sp = links_[li].srcPin;
                    const Link link = links_[li];
                    dragMode_ = DragMode::ConnectPin;
                    connSrcNode_ = sn;
                    connSrcPin_ = sp;
                    connEndX_ = e.x;
                    connEndY_ = e.y;
                    e.consumed = true;
                    if (editRequests_)
                    {
                        onLinkRemoveRequested.emit(link.srcNode, link.srcPin, link.dstNode,
                                link.dstPin);
                        return;
                    }
                    removeLink(li);
                    return;
                }
            }
        }

        dragMode_ = DragMode::ConnectPin;
        connSrcNode_ = hit.node;
        connSrcPin_ = hit.pin;
        connEndX_ = e.x;
        connEndY_ = e.y;
        e.consumed = true;
        return;
    }

    if (hit.node < 0 && !groups_.empty())
    {
        bool corner = false;
        const int frame = groupAt(e.x, e.y, corner);
        if (frame >= 0)
        {
            pressGroup(frame, corner, e);
            return;
        }
    }
    deselectGroups();

    // Node body hit → select + start move
    if (hit.node >= 0 && multiSelect_)
    {
        pressNode(hit.node, e);
        return;
    }
    if (hit.node >= 0)
    {
        for (auto& n: nodes_) n.selected = false;
        nodes_[hit.node].selected = true;

        dragMode_ = DragMode::MoveNode;
        dragNode_ = hit.node;
        dragStartX_ = e.x;
        dragStartY_ = e.y;
        nodeStartX_ = nodes_[hit.node].x;
        nodeStartY_ = nodes_[hit.node].y;
        dragMoved_ = false;
        e.consumed = true;
        if (e.clickCount >= 2) onNodeActivated.emit(hit.node);
        else
            onNodeSelected.emit(hit.node); // (last: a handler may take the editor out of the tree,
                                           // see WidgetApp::hasGone)
        return;
    }

    // Background with multi selection → box
    if (multiSelect_)
    {
        endDrag();
        dragMode_ = DragMode::Box;
        dragStartX_ = boxX_ = e.x;
        dragStartY_ = boxY_ = e.y;
        boxAnchorX_ = sx(e.x);
        boxAnchorY_ = sy(e.y);
        boxAdd_ = e.ctrl || e.shift;
        readSelection(selBefore_);
        e.consumed = true;
        return;
    }

    // Background → deselect + pan
    for (auto& n: nodes_) n.selected = false;
    autoFit_ = false;
    dragMode_ = DragMode::Pan;
    dragStartX_ = e.x;
    dragStartY_ = e.y;
    panStartX_ = panX_;
    panStartY_ = panY_;
    e.consumed = true;
    onNothingSelected.emit();
}

void NodeEditor::onMouseRelease(MouseEvent& e)
{
    if (dragMode_ == DragMode::Minimap)
    {
        e.consumed = true;
        if (e.button != 0) return;
        endDrag();
        markDirty(); // (the map is made again around the new view)
        return;
    }
    if (dragMode_ == DragMode::MoveGroup || dragMode_ == DragMode::ResizeGroup)
    {
        e.consumed = true;
        if (e.button != 0) return;
        markDirty();
        releaseGroup();
        return;
    }
    if (multiSelect_ && (dragMode_ == DragMode::Box || dragMode_ == DragMode::MoveNode))
    {
        e.consumed = true;
        if (e.button != 0) return;
        markDirty();
        releaseMulti(dragMode_, dragNode_);
        return;
    }
    const DragMode mode = dragMode_;
    const int movedNode = dragNode_;
    const int srcNode = connSrcNode_;
    const int srcPin = connSrcPin_;
    const bool moved = dragMoved_;
    dragMode_ = DragMode::None;
    dragNode_ = -1;
    connSrcNode_ = -1;
    connSrcPin_ = -1;
    dragMoved_ = false;
    markDirty();
    e.consumed = true;

    if (mode == DragMode::ConnectPin && srcNode >= 0 && srcNode < static_cast<int>(nodes_.size()) &&
            srcPin >= 0 && srcPin < static_cast<int>(nodes_[srcNode].pins.size()))
    {
        // A link let go over the minimap is just dropped
        if (minimap_ && minimapRect().contains(e.x, e.y)) return;
        auto hit = hitTest(e.x, e.y);
        if (hit.pin >= 0 && hit.node != srcNode)
        {
            auto& srcP = nodes_[srcNode].pins[srcPin];
            int outNode = srcNode, outPin = srcPin, inNode = hit.node, inPin = hit.pin;
            if (srcP.dir != PinDir::Output)
            {
                outNode = hit.node;
                outPin = hit.pin;
                inNode = srcNode;
                inPin = srcPin;
            }
            if (editRequests_)
            {
                if (nodes_[outNode].pins[outPin].dir == PinDir::Output &&
                        nodes_[inNode].pins[inPin].dir == PinDir::Input)
                    onLinkRequested.emit(outNode, outPin, inNode, inPin);
            }
            else
                addLink(outNode, outPin, inNode, inPin);
        }
        else if (editRequests_ && hit.node < 0)
            onLinkDropped.emit(srcNode, srcPin, e.x, e.y, sx(e.x), sy(e.y));
        return;
    }
    if (mode == DragMode::MoveNode && moved && movedNode >= 0 &&
            movedNode < static_cast<int>(nodes_.size()))
        onNodeMoved.emit(movedNode, nodes_[movedNode].x, nodes_[movedNode].y);
}

void NodeEditor::onMouseMove(MouseEvent& e)
{
    if (dragMode_ == DragMode::Pan)
    {
        float dx = (e.x - dragStartX_) / zoom_;
        float dy = (e.y - dragStartY_) / zoom_;
        panX_ = panStartX_ - dx;
        panY_ = panStartY_ - dy;
        markDirty();
        e.consumed = true;
    }
    else if (dragMode_ == DragMode::Minimap)
    {
        centreFromMinimap(e.x, e.y);
        e.consumed = true;
    }
    else if (dragMode_ == DragMode::MoveGroup || dragMode_ == DragMode::ResizeGroup)
    {
        moveGroupDrag(e.x, e.y);
        e.consumed = true;
    }
    else if ((dragMode_ == DragMode::Box || (dragMode_ == DragMode::MoveNode && multiSelect_)) && !dragStarted_ &&
             fabsf(e.x - dragStartX_) < kDragThreshold && fabsf(e.y - dragStartY_) < kDragThreshold)
    {
        e.consumed = true;
    }
    else if (dragMode_ == DragMode::Box)
    {
        dragStarted_ = true;
        boxX_ = e.x;
        boxY_ = e.y;
        updateBox();
        e.consumed = true;
    }
    else if (dragMode_ == DragMode::MoveNode && dragNode_ >= 0)
    {
        float dx = (e.x - dragStartX_) / zoom_;
        float dy = (e.y - dragStartY_) / zoom_;
        float nx = nodeStartX_ + dx;
        float ny = nodeStartY_ + dy;
        if (gridSnap_ > 0)
        {
            nx = std::round(nx / gridSnap_) * gridSnap_;
            ny = std::round(ny / gridSnap_) * gridSnap_;
        }
        nodes_[dragNode_].x = nx;
        nodes_[dragNode_].y = ny;
        if (multiSelect_)
        {
            dragStarted_ = true;
            // The others keep their places around the grabbed one
            for (const DragStart& s: dragGroup_)
            {
                if (s.node == dragNode_ || s.node >= static_cast<int>(nodes_.size())) continue;
                nodes_[s.node].x = s.x + (nx - nodeStartX_);
                nodes_[s.node].y = s.y + (ny - nodeStartY_);
            }
        }
        if (nx != nodeStartX_ || ny != nodeStartY_) dragMoved_ = true;
        markDirty();
        e.consumed = true;
    }
    else if (dragMode_ == DragMode::ConnectPin)
    {
        connEndX_ = e.x;
        connEndY_ = e.y;
        markDirty();
        e.consumed = true;
    }
}

void NodeEditor::onMouseScroll(MouseEvent& e)
{
    autoFit_ = false;
    float oldZoom = zoom_;
    float factor = (e.scrollY > 0) ? 1.1f : 0.9f;
    zoom_ = std::clamp(zoom_ * factor, 0.2f, 4.0f);

    // Zoom towards mouse position
    Rect b = absoluteRect();
    float mx = (e.x - b.x) / oldZoom + panX_;
    float my = (e.y - b.y) / oldZoom + panY_;
    panX_ = mx - (e.x - b.x) / zoom_;
    panY_ = my - (e.y - b.y) / zoom_;
    if (dragMode_ == DragMode::Box && dragStarted_) updateBox();

    markDirty();
    e.consumed = true;
}

void NodeEditor::onKeyPress(KeyEvent& e)
{
    if (!groups_.empty() && keyGroup(e)) return;
    if (multiSelect_)
    {
        keyMulti(e);
        return;
    }
    if (!editRequests_ || e.key != Key::Delete) return;
    const int selected = selectedNode();
    e.consumed = true;
    if (selected >= 0) onNodeDeleteRequested.emit(selected);
}

// ─────────────────────────────────────────────────────────────────────────────
//  Painting — main entry
// ─────────────────────────────────────────────────────────────────────────────

void NodeEditor::paint(PaintContext& ctx)
{
    if (!visible_) return;
    Rect b = absoluteRect();
    if (updateNodeWidths(ctx) && autoFit_) fitPending_ = true;
    if (b.w > 8.0f && b.h > 8.0f && (fitPending_ || (autoFit_ && (b.w != fitW_ || b.h != fitH_))))
        startFit();

    ctx.pushClip(b);

    // Background
    const EditorColors& ec = Theme::instance().editor;
    const Color& canvas = bgColor_.a > 0 ? bgColor_ : ec.nodeBg;
    ctx.fill.SetColor(canvas.r, canvas.g, canvas.b, canvas.a);
    ctx.fillRect(b.x, b.y, b.w, b.h);

    paintGrid(ctx, b);
    paintGroups(ctx, b);
    paintLinks(ctx, b);
    paintNodes(ctx, b);
    if (dragMode_ == DragMode::ConnectPin) paintDragLink(ctx);
    if (dragMode_ == DragMode::Box && dragStarted_) paintBox(ctx);
    if (minimap_) paintMinimap(ctx);

    // Thin border
    ctx.fill.SetColor(ec.nodeBorder);
    ctx.fillRect(b.x, b.y, b.w, 1);
    ctx.fillRect(b.x, b.y + b.h - 1, b.w, 1);
    ctx.fillRect(b.x, b.y, 1, b.h);
    ctx.fillRect(b.x + b.w - 1, b.y, 1, b.h);

    ctx.popClip();

    Widget::paint(ctx);
}

// ─────────────────────────────────────────────────────────────────────────────
//  Grid — minor + major lines
// ─────────────────────────────────────────────────────────────────────────────

void NodeEditor::paintGrid(PaintContext& ctx, const Rect& b)
{
    float step = gridSnap_ * zoom_;
    if (step < 8) step *= std::ceil(8.0f / step);

    float offX = std::fmod(-(panX_ * zoom_), step);
    float offY = std::fmod(-(panY_ * zoom_), step);
    if (offX < 0) offX += step;
    if (offY < 0) offY += step;

    // Minor grid
    ctx.fill.SetColor(Theme::instance().editor.nodeGridMinor);
    for (float x = b.x + offX; x < b.x + b.w; x += step) ctx.fillRect(x, b.y, 1, b.h);
    for (float y = b.y + offY; y < b.y + b.h; y += step) ctx.fillRect(b.x, y, b.w, 1);

    // Major grid (every 4 cells)
    float major = step * 4;
    float mOffX = std::fmod(-(panX_ * zoom_), major);
    float mOffY = std::fmod(-(panY_ * zoom_), major);
    if (mOffX < 0) mOffX += major;
    if (mOffY < 0) mOffY += major;

    ctx.fill.SetColor(Theme::instance().editor.nodeGridMajor);
    for (float x = b.x + mOffX; x < b.x + b.w; x += major) ctx.fillRect(x, b.y, 1, b.h);
    for (float y = b.y + mOffY; y < b.y + b.h; y += major) ctx.fillRect(b.x, y, b.w, 1);
}

// ─────────────────────────────────────────────────────────────────────────────
//  Links — cubic Bezier rendered as triangle strips for line thickness
// ─────────────────────────────────────────────────────────────────────────────

void ig::retained::buildLinkCurve(float x0, float y0, float x1, float y1, float zoom,
        ct::Vector<Vec2>& out)
{
    out.clear();
    const float dist = std::max(30.0f * zoom, std::fabs(x1 - x0) * 0.5f);
    const float cx0 = x0 + dist;
    const float cx1 = x1 - dist;
    const float reach = dist + std::fabs(x1 - x0 - 2.0f * dist) + dist;
    const float hull = reach + std::fabs(y1 - y0);
    const int segs = std::clamp(static_cast<int>(std::ceil(hull / 5.0f)), 8, 160);
    out.push_back(Vec2{ x0, y0 });
    for (int i = 1; i < segs; ++i)
    {
        const float t = static_cast<float>(i) / static_cast<float>(segs);
        const float it = 1.0f - t;
        const float a = it * it * it;
        const float b = 3.0f * it * it * t;
        const float c = 3.0f * it * t * t;
        const float d = t * t * t;
        out.push_back(Vec2{ a * x0 + b * cx0 + c * cx1 + d * x1, (a + b) * y0 + (c + d) * y1 });
    }
    out.push_back(Vec2{ x1, y1 });
}

float ig::retained::linkThickness(float zoom)
{
    return std::clamp(2.2f * zoom, 1.5f, 5.0f);
}

void NodeEditor::paintLinks(PaintContext& ctx, const Rect& view)
{
    const float half = linkThickness(zoom_) + 2.0f;
    ct::Vector<Vec2>& points = linkPoints_;
    for (const auto& link: links_)
    {
        float x0, y0, x1, y1;
        getPinPos(link.srcNode, link.srcPin, x0, y0);
        getPinPos(link.dstNode, link.dstPin, x1, y1);
        // The curve stays inside the box of its four control points (buildLinkCurve): a link whose box is out of the view is not built
        const float dist = Math::max2(30.0f * zoom_, fabsf(x1 - x0) * 0.5f);
        if (Math::max2(x1, x0 + dist) + half < view.x || Math::min2(x0, x1 - dist) - half > view.x + view.w ||
                Math::max2(y0, y1) + half < view.y || Math::min2(y0, y1) - half > view.y + view.h)
            continue;
        const Color col = pinColor(nodes_[link.srcNode].pins[link.srcPin].type);
        ctx.line.SetColor(col.r, col.g, col.b, 220);
        buildLinkCurve(x0, y0, x1, y1, zoom_, points);
        ctx.drawPolyline(points, linkThickness(zoom_));
    }
}

// ─────────────────────────────────────────────────────────────────────────────
//  Nodes — shadow, body, header, border, title, pins, pin labels
// ─────────────────────────────────────────────────────────────────────────────

void NodeEditor::paintNodes(PaintContext& ctx, const Rect& view)
{
    setupFont(ctx, Color(230, 232, 240, 255));
    ctx.font.scale = zoom_;
    const float asc = ctx.font.GetAscender();

    for (int ni = 0; ni < static_cast<int>(nodes_.size()); ++ni)
    {
        const auto& n = nodes_[ni];
        float nh = nodeHeight(n);
        float nx = gx(n.x), ny = gy(n.y);
        float nw = n.w * zoom_;
        float nhz = nh * zoom_;
        float hdrH = kNodeHeaderH * zoom_;

        // Out of the view, with room for the shadow, the pins and a label a little wider than it was measured. The message under a
        // failed node is as wide as its text, so such a node is only left out below, above and to the right.
        const float room = 16.0f + nw * 0.25f + kPinRadius * zoom_;
        const float below = n.error.empty() ? 0.0f : 3.0f * zoom_ + ctx.font.GetFontSize() + 8.0f * zoom_;
        if (nx - room > view.x + view.w || ny - room > view.y + view.h || ny + nhz + below + room < view.y ||
                (n.error.empty() && nx + nw + room < view.x))
            continue;

        // ── Shadow ───────────────────────────────────────────────────────
        ctx.fill.SetColor(0, 0, 0, 50);
        ctx.fillRect(nx + 3, ny + 3, nw, nhz);

        // ── Body ─────────────────────────────────────────────────────────
        const EditorColors& ec = Theme::instance().editor;
        Color body = n.selected ? ec.nodeBodySelected : ec.nodeBody;
        ctx.fill.SetColor(body.r, body.g, body.b, body.a);
        ctx.fillRect(nx, ny, nw, nhz);

        // ── Header ───────────────────────────────────────────────────────
        Color hdr = n.headerColor;
        if (!n.error.empty()) hdr = Color(170, 40, 40, 255);
        if (n.selected)
        {
            hdr.r = static_cast<uint8_t>(std::min(255, hdr.r + 30));
            hdr.g = static_cast<uint8_t>(std::min(255, hdr.g + 30));
            hdr.b = static_cast<uint8_t>(std::min(255, hdr.b + 30));
        }
        ctx.fill.SetColor(hdr.r, hdr.g, hdr.b, hdr.a);
        ctx.fillRect(nx, ny, nw, hdrH);

        // ── Title (vertically centred in header, baseline-correct) ───────
        ctx.font.SetColor(Color(230, 232, 240, 255));
        {
            float textH = ctx.font.GetFontSize();
            float titleY = ny + (hdrH - textH) * 0.5f + asc;
            ctx.font.Print(n.title.c_str(), nx + 8 * zoom_, titleY);
        }

        // ── Border ───────────────────────────────────────────────────────
        const bool failed = !n.error.empty();
        Color border = n.selected ? Color(255, 200, 60, 255) : ec.nodeEdge;
        if (failed) border = Color(235, 60, 60, 255);
        const float edge = failed ? 2.0f : 1.0f;
        ctx.fill.SetColor(border.r, border.g, border.b, border.a);
        ctx.fillRect(nx, ny, nw, edge);
        ctx.fillRect(nx, ny + nhz - edge, nw, edge);
        ctx.fillRect(nx, ny, edge, nhz);
        ctx.fillRect(nx + nw - edge, ny, edge, nhz);

        // ── Image under the pins ─────────────────────────────────────────
        if (n.image.value != 0)
        {
            const float iw = n.imageW * zoom_, ih = n.imageH * zoom_;
            const float ix = nx + (nw - iw) * 0.5f;
            const float iy = ny + imageTop(n) * zoom_;
            ctx.drawImage(n.image, Rect(ix, iy, iw, ih), n.imageUv);
            ctx.fill.SetColor(0, 0, 0, 120);
            ctx.fillRect(ix, iy, iw, 1);
            ctx.fillRect(ix, iy + ih - 1, iw, 1);
            ctx.fillRect(ix, iy, 1, ih);
            ctx.fillRect(ix + iw - 1, iy, 1, ih);
        }

        // ── Error message under the node ─────────────────────────────────
        if (failed)
        {
            const float textH = ctx.font.GetFontSize();
            const float tw = ctx.font.GetTextWidth(n.error.c_str());
            const float pad = 4.0f * zoom_;
            const float by = ny + nhz + 3.0f * zoom_;
            ctx.fill.SetColor(60, 14, 14, 230);
            ctx.fillRect(nx, by, tw + 2.0f * pad, textH + 2.0f * pad);
            ctx.font.SetColor(Color(255, 130, 130, 255));
            ctx.font.Print(n.error.c_str(), nx + pad, by + pad + asc);
        }

        // ── Detail line under the header ─────────────────────────────────
        if (!n.detail.empty())
        {
            ctx.font.SetColor(ec.nodePinLabel);
            const float textH = ctx.font.GetFontSize();
            const float lineY = ny + hdrH + (kPinH * zoom_ - textH) * 0.5f + asc;
            ctx.font.Print(n.detail.c_str(), nx + 8 * zoom_, lineY);
        }

        // ── Pins ─────────────────────────────────────────────────────────
        for (int pi = 0; pi < static_cast<int>(n.pins.size()); ++pi)
        {
            float px, py;
            getPinPos(ni, pi, px, py);
            Color pc = pinColor(n.pins[pi].type);

            // Pin circle (outline ring + solid fill)
            ctx.fill.SetColor(220, 222, 230, 200);
            ctx.fillCircle(px, py, kPinRadius * zoom_ + 1.0f);
            ctx.fill.SetColor(pc.r, pc.g, pc.b, 255);
            ctx.fillCircle(px, py, kPinRadius * zoom_);

            // Pin label — vertically centred on pin, baseline-aware
            ctx.font.SetColor(ec.nodePinLabel);
            float labelY = py - ctx.font.GetFontSize() * 0.5f + asc;

            if (n.pins[pi].dir == PinDir::Input)
            {
                ctx.font.Print(n.pins[pi].name.c_str(), px + (kPinRadius + 4) * zoom_, labelY);
            }
            else
            {
                // Right-align output labels using measured text width
                float tw = ctx.font.GetTextWidth(n.pins[pi].name.c_str());
                ctx.font.Print(n.pins[pi].name.c_str(), px - (kPinRadius + 4) * zoom_ - tw, labelY);
            }
        }
    }
    ctx.font.scale = 1.0f;
}

// ─────────────────────────────────────────────────────────────────────────────
//  Drag-link — semi-transparent Bezier while connecting
// ─────────────────────────────────────────────────────────────────────────────

void NodeEditor::paintDragLink(PaintContext& ctx)
{
    if (connSrcNode_ < 0 || connSrcPin_ < 0) return;

    float x0, y0;
    getPinPos(connSrcNode_, connSrcPin_, x0, y0);
    const Color col = pinColor(nodes_[connSrcNode_].pins[connSrcPin_].type);
    ctx.line.SetColor(col.r, col.g, col.b, 180);
    const bool isOutput = (nodes_[connSrcNode_].pins[connSrcPin_].dir == PinDir::Output);
    ct::Vector<Vec2>& points = linkPoints_;
    if (isOutput) buildLinkCurve(x0, y0, connEndX_, connEndY_, zoom_, points);
    else
        buildLinkCurve(connEndX_, connEndY_, x0, y0, zoom_, points);
    ctx.drawPolyline(points, linkThickness(zoom_));
}
