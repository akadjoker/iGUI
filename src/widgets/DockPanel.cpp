#include "DockPanel.hpp"
#include "MenuWidgets.hpp"
#include "WidgetApp.hpp"

#include <cstdlib>
#include <float.h>

using namespace ig::retained;

// ─────────────────────────────────────────────────────────────────────────────
//  Helpers
// ─────────────────────────────────────────────────────────────────────────────

namespace
{

inline float setupFont(PaintContext& ctx, const Color& color, float size = 12.f)
{
    ctx.font.SetFontSize(size);
    ctx.font.SetBatch(&ctx.text);
    ctx.font.SetColor(color);
    return ctx.font.GetAscender();
}

} // namespace

// ─────────────────────────────────────────────────────────────────────────────
//  DockNode helpers
// ─────────────────────────────────────────────────────────────────────────────

const DockNode::Tab* DockNode::findById(const String& id) const
{
    if (isSplit)
    {
        const Tab* r = first ? first->findById(id) : nullptr;
        return r ? r : (second ? second->findById(id) : nullptr);
    }
    for (const auto& t: tabs)
        if (t.id == id) return &t;
    return nullptr;
}

DockNode* DockNode::findTab(const String& name, int* outIdx)
{
    if (isSplit)
    {
        DockNode* r = first ? first->findTab(name, outIdx) : nullptr;
        if (r) return r;
        return second ? second->findTab(name, outIdx) : nullptr;
    }
    for (int i = 0; i < (int) tabs.size(); ++i)
    {
        if (tabs[i].name == name)
        {
            if (outIdx) *outIdx = i;
            return this;
        }
    }
    return nullptr;
}

// ─────────────────────────────────────────────────────────────────────────────
//  DockPanel - lifecycle
// ─────────────────────────────────────────────────────────────────────────────

class DockPanel::SplitFocus : public Widget
{
public:
    IG_WIDGET_CLASS(SplitFocus, Widget);

    SplitFocus(DockPanel& dock, DockNode* node) : dock_(dock), node_(node)
    {
        acceptsFocus_ = true;
        setRect({-1, -1, 0, 0});
    }

    void onKeyPress(KeyEvent& e) override
    {
        if (focused_ && isEnabledInTree()) dock_.splitKey(node_, e);
    }

private:
    DockPanel& dock_;
    DockNode* node_;
};

bool DockPanel::isSplitterFocus(const Widget* widget) const
{
    return widget_cast<SplitFocus>(widget);
}

DockPanel::~DockPanel()
{
    freeNode(root_);
}

void DockPanel::freeNode(DockNode* n)
{
    if (!n) return;
    if (n->focusHandle) removeChild(n->focusHandle);
    if (splitDrag_.node == n) splitDrag_ = {};
    if (hoveredSplit_ == n)
    {
        hoveredSplit_ = nullptr;
        hoverSplitPart_ = ig::detail::SplitterPart::None;
        cursor_ = CursorType::Arrow;
    }
    freeNode(n->first);
    freeNode(n->second);
    delete n;
}

void DockPanel::ensureRoot()
{
    if (!root_)
    {
        root_ = new DockNode();
        root_->isSplit = false;
    }
}

// ─────────────────────────────────────────────────────────────────────────────
//  Panel management
// ─────────────────────────────────────────────────────────────────────────────

void DockPanel::addPanel(const String& name, Widget* content, const String& id)
{
    addPanel(name, content);
    int index = -1;
    DockNode* leaf = root_->findTab(name, &index);
    if (leaf && index >= 0) leaf->tabs[index].id = id;
}

String DockPanel::panelId(const String& name) const
{
    int index = -1;
    if (root_)
        if (DockNode* leaf = const_cast<DockNode*>(root_)->findTab(name, &index)) return leaf->tabs[index].id;
    for (const auto& t: hidden_)
        if (t.name == name) return t.id;
    return String();
}

DockNode::Tab* DockPanel::findAnyTab(const String& name)
{
    int index = -1;
    if (root_)
        if (DockNode* leaf = root_->findTab(name, &index)) return &leaf->tabs[index];
    for (auto& t: hidden_)
        if (t.name == name) return &t;
    return nullptr;
}

bool DockPanel::idInUse(const String& id, const DockNode::Tab* except) const
{
    const DockNode::Tab* found = root_ ? root_->findById(id) : nullptr;
    if (found && found != except) return true;
    for (const auto& t: hidden_)
        if (t.id == id && &t != except) return true;
    return false;
}

bool DockPanel::setPanelId(const String& name, const String& id)
{
    DockNode::Tab* tab = findAnyTab(name);
    if (!tab || id.empty() || idInUse(id, tab)) return false;
    tab->id = id;
    return true;
}

bool DockPanel::renamePanel(const String& name, const String& newName)
{
    DockNode::Tab* tab = findAnyTab(name);
    if (!tab || newName.empty()) return false;
    if (newName == name) return true;
    if (findAnyTab(newName)) return false;
    tab->name = newName;
    markDirty();
    return true;
}

bool DockPanel::setPanelIcon(const String& name, IconId icon)
{
    DockNode::Tab* tab = findAnyTab(name);
    if (!tab) return false;
    tab->icon = icon;
    markDirty();
    return true;
}

IconId DockPanel::panelIcon(const String& name) const
{
    const DockNode::Tab* tab = const_cast<DockPanel*>(this)->findAnyTab(name);
    return tab ? tab->icon : IconId::None;
}

void DockPanel::addPanel(const String& name, Widget* content)
{
    ensureRoot();
    addChild(content);
    content->setVisible(false);

    DockNode* leaf = root_;
    while (leaf->isSplit) leaf = leaf->first;

    DockNode::Tab t;
    t.name = name;
    t.id = name;
    t.content = content;
    leaf->tabs.push_back(t);

    if (leaf->tabs.size() == 1)
    {
        leaf->currentTab = 0;
        content->setVisible(true);
    }
    markDirty();
}

void DockPanel::splitOff(const String& tabName, DockSide side, float ratio)
{
    ensureRoot();
    int tabIdx = -1;
    DockNode* leaf = root_->findTab(tabName, &tabIdx);
    if (!leaf || tabIdx < 0) return;
    if (leaf->tabs.size() < 2) return;

    DockNode::Tab movedTab = leaf->tabs[tabIdx];
    leaf->tabs.erase(leaf->tabs.begin() + tabIdx);
    if (leaf->currentTab >= (int) leaf->tabs.size()) leaf->currentTab = (int) leaf->tabs.size() - 1;
    if (leaf->currentTab >= 0) leaf->tabs[leaf->currentTab].content->setVisible(true);

    DockNode* newLeaf = new DockNode();
    newLeaf->isSplit = false;
    newLeaf->tabs.push_back(movedTab);
    newLeaf->currentTab = 0;
    movedTab.content->setVisible(true);

    DockNode* split = new DockNode();
    split->isSplit = true;
    split->ratio = 1.0f - ratio;

    bool firstIsNew = (side == DockSide::Left || side == DockSide::Top);
    bool horizontal = (side == DockSide::Left || side == DockSide::Right);
    split->splitDir = horizontal ? LayoutDir::Horizontal : LayoutDir::Vertical;
    split->outer = firstIsNew ? 0 : 1;

    if (firstIsNew)
    {
        split->ratio = ratio;
        split->first = newLeaf;
        split->second = leaf;
    }
    else
    {
        split->ratio = 1.0f - ratio;
        split->first = leaf;
        split->second = newLeaf;
    }

    if (root_ == leaf)
    {
        root_ = split;
    }
    else
    {
        DockNode** slot = findRef(root_, leaf);
        if (slot) *slot = split;
    }
    markDirty();
}

DockNode* DockPanel::collapseNode(DockNode* node, const String& name) const
{
    if (!node || !node->isSplit) return nullptr;
    if (DockNode* split = collapseNode(node->first, name)) return split;
    if (DockNode* split = collapseNode(node->second, name)) return split;
    DockNode* outer = node->outer == 0 ? node->first : node->second;
    return outer && outer->findTab(name) ? node : nullptr;
}

void DockPanel::setCollapsible(const String& name, bool enabled)
{
    DockNode* split = collapseNode(root_, name);
    if (!split || split->collapsible == enabled) return;
    split->collapsible = enabled;
    if (split->focusHandle) split->focusHandle->setVisible(enabled);
    invalidateLayout();
    markDirty();
    if (!enabled && split->collapsed) changeCollapsed(split, false, false);
}

bool DockPanel::isCollapsible(const String& name) const
{
    const DockNode* split = collapseNode(root_, name);
    return split && split->collapsible;
}

void DockPanel::setCollapsed(const String& name, bool collapsed)
{
    DockNode* split = collapseNode(root_, name);
    if (split && split->collapsible) changeCollapsed(split, collapsed, true);
}

bool DockPanel::isCollapsed(const String& name) const
{
    const DockNode* split = collapseNode(root_, name);
    return split && split->collapsed;
}

void DockPanel::changeCollapsed(DockNode* node, bool collapsed, bool animate, bool fromDrag)
{
    if (node->collapsed == collapsed) return;
    node->collapsed = collapsed;
    node->tween.active = false;
    auto& app = WidgetApp::instance();
    const bool vertical = node->splitDir == LayoutDir::Horizontal;
    const float total = (vertical ? node->rect.w : node->rect.h) - handleW_;
    const float first = vertical ? node->first->rect.w : node->first->rect.h;
    if (collapsed)
    {
        const float open = fromDrag ? splitDrag_.gesture.start : first;
        const float size = node->outer == 0 ? open : total - open;
        node->restoreSize = total > 0.0f && size > 0.0f ? size : -1.0f;
    }
    else
    {
        if (!fromDrag && node->restoreSize >= 0.0f && total > 0.0f)
        {
            const float size = node->restoreSize / total;
            node->ratio = ig::clamp(node->outer == 0 ? size : 1.0f - size, 0.0f, 1.0f);
        }
        node->restoreSize = -1.0f;
    }
    if (animate && total > 0.0f && Theme::instance().layout.splitAnimationSeconds > 0.0f)
        node->tween.begin(first / total, app.clockSeconds());
    invalidateLayout();
    app.emitGone(this, collapsedChanged, node->outer, collapsed);
}

void DockPanel::splitKey(DockNode* node, KeyEvent& e)
{
    if (!node->collapsible || e.ctrl || e.alt || e.super) return;
    if (e.key == Key::Return || e.key == Key::KPEnter || e.key == Key::Space)
    {
        e.consumed = true;
        changeCollapsed(node, !node->collapsed, true);
        return;
    }

    const bool vertical = node->splitDir == LayoutDir::Horizontal;
    const int decrease = vertical ? Key::Left : Key::Up;
    const int increase = vertical ? Key::Right : Key::Down;
    if (e.key != decrease && e.key != increase) return;
    e.consumed = true;
    const float total = (vertical ? node->rect.w : node->rect.h) - handleW_;
    if (total <= 0.0f) return;
    const float step = e.key == increase ? ig::detail::splitterKeyStep : -ig::detail::splitterKeyStep;
    if (node->collapsed)
    {
        if ((node->outer == 0) != (step > 0.0f)) return;
        auto& app = WidgetApp::instance();
        const auto seen = app.deletions();
        const auto* handle = node->focusHandle;
        changeCollapsed(node, false, false);
        if (app.hasGone(handle, seen) || node->collapsed) return;
    }
    node->tween.active = false;
    node->ratio = ig::clamp(node->ratio + step / total, 0.05f, 0.95f);
    invalidateLayout();
}

void DockPanel::closePanel(const String& nameRef)
{
    // a copy: the reference often points into the tab erased below (the close cross passes
    // the tab's own name) or into a record the panelClosed handler deletes
    const String name = nameRef;
    ensureRoot();
    int tabIdx = -1;
    DockNode* leaf = root_->findTab(name, &tabIdx);
    if (!leaf || tabIdx < 0) return;

    if (closeHides_)
    {
        hidePanel(name);
        return;
    }
    Widget* w = leaf->tabs[tabIdx].content;
    leaf->tabs.erase(leaf->tabs.begin() + tabIdx);
    if (leaf->currentTab >= (int) leaf->tabs.size()) leaf->currentTab = (int) leaf->tabs.size() - 1;
    for (auto& t: leaf->tabs) t.content->setVisible(false);
    if (leaf->currentTab >= 0 && !leaf->tabs.empty())
        leaf->tabs[leaf->currentTab].content->setVisible(true);

    removeChild(w); // deletes it, and clears the app's pointers into it
    pruneNode(root_);
    markDirty();
    panelClosed.emit(name); // (last: a handler may take the panel out of the tree, see WidgetApp::hasGone)
}

void DockPanel::moveTabToLeaf(const String& sourceName, const String& targetName)
{
    ensureRoot();
    int srcIdx = -1;
    DockNode* srcLeaf = root_->findTab(sourceName, &srcIdx);
    if (!srcLeaf || srcIdx < 0) return;
    int dstIdx = -1;
    DockNode* dstLeaf = root_->findTab(targetName, &dstIdx);
    if (!dstLeaf || dstIdx < 0 || srcLeaf == dstLeaf) return;

    DockNode::Tab movedTab = srcLeaf->tabs[srcIdx];
    movedTab.content->setVisible(false);

    srcLeaf->tabs.erase(srcLeaf->tabs.begin() + srcIdx);
    if (srcLeaf->currentTab >= (int) srcLeaf->tabs.size())
        srcLeaf->currentTab = (int) srcLeaf->tabs.size() - 1;
    if (srcLeaf->currentTab >= 0 && !srcLeaf->tabs.empty())
        srcLeaf->tabs[srcLeaf->currentTab].content->setVisible(true);

    dstLeaf->tabs.push_back(movedTab);

    pruneNode(root_);
    markDirty();
}

void DockPanel::hidePanel(const String& nameRef)
{
    const String name = nameRef;
    ensureRoot();
    int tabIdx = -1;
    DockNode* leaf = root_->findTab(name, &tabIdx);
    if (!leaf || tabIdx < 0) return;

    DockNode::Tab tab = leaf->tabs[tabIdx];
    leaf->tabs.erase(leaf->tabs.begin() + tabIdx);
    if (leaf->currentTab >= (int) leaf->tabs.size()) leaf->currentTab = (int) leaf->tabs.size() - 1;
    for (auto& t: leaf->tabs) t.content->setVisible(false);
    if (leaf->currentTab >= 0 && !leaf->tabs.empty())
        leaf->tabs[leaf->currentTab].content->setVisible(true);
    tab.content->setVisible(false);
    hidden_.push_back(tab);

    pruneNode(root_);
    markDirty();
    WidgetApp::instance().requestLayout();
    panelClosed.emit(name);
}

bool DockPanel::isPanelHidden(const String& name) const
{
    for (const auto& t: hidden_)
        if (t.name == name) return true;
    return false;
}

bool DockPanel::hasPanel(const String& name) const
{
    return root_ && const_cast<DockNode*>(root_)->findTab(name) != nullptr;
}

void DockPanel::showPanel(const String& name)
{
    ensureRoot();
    for (int i = 0; i < (int) hidden_.size(); ++i)
    {
        if (hidden_[i].name != name) continue;
        DockNode* first = root_;
        while (first->isSplit) first = first->first;
        DockNode::Tab tab = hidden_[i];
        hidden_.erase(hidden_.begin() + i);
        tab.content->setVisible(false);
        first->tabs.push_back(tab);
        break;
    }
    int idx = -1;
    DockNode* leaf = root_->findTab(name, &idx);
    if (!leaf || idx < 0) return;

    for (auto& t: leaf->tabs) t.content->setVisible(false);
    leaf->currentTab = idx;
    leaf->shownTab = nullptr; // (the bar brings it into view, also when it was the current one already)
    leaf->tabs[idx].content->setVisible(true);
    markDirty();
    // A tab hidden until now was never laid out: without this it stays 0x0.
    WidgetApp::instance().requestLayout();
    panelActivated.emit(name);
}

// ─────────────────────────────────────────────────────────────────────────────
//  Layout persistence
//  One line of text: a split is H<permille>[<first>|<second>] (V for
//  vertical), a leaf is {Tab,Tab/current}. Only panel names go in, so the
//  text survives across runs as long as the panels keep their names.
// ─────────────────────────────────────────────────────────────────────────────

namespace
{

bool structuralChar(char c)
{
    return c == '{' || c == '}' || c == ',' || c == '/' || c == '|' || c == '[' || c == ']' || c == ';' || c == '%';
}

void appendId(String& out, const String& id)
{
    static const char digits[] = "0123456789ABCDEF";
    for (size_t i = 0; i < id.size(); ++i)
    {
        const char c = id[i];
        if (!structuralChar(c)) out.push_back(c);
        else
        {
            out.push_back('%');
            out.push_back(digits[(static_cast<unsigned char>(c) >> 4) & 15]);
            out.push_back(digits[static_cast<unsigned char>(c) & 15]);
        }
    }
}

int hexValue(char c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

// An escape is a % and two capital hex digits that stand for a structural character; any other % is itself.
String decodeId(const char* begin, const char* end)
{
    String id;
    for (const char* p = begin; p < end; ++p)
    {
        if (*p == '%' && end - p >= 3)
        {
            const int hi = hexValue(p[1]);
            const int lo = hexValue(p[2]);
            if (hi >= 0 && lo >= 0 && structuralChar(static_cast<char>(hi * 16 + lo)))
            {
                id.push_back(static_cast<char>(hi * 16 + lo));
                p += 2;
                continue;
            }
        }
        id.push_back(*p);
    }
    return id;
}

void saveNode(const DockNode* n, String& out)
{
    if (!n)
    {
        out.append("{}");
        return;
    }
    if (n->isSplit)
    {
        out.push_back(n->splitDir == LayoutDir::Horizontal ? 'H' : 'V');
        out.append(String::number((long long) (n->ratio * 1000.f + 0.5f)));
        if (n->collapsible)
        {
            out.push_back(n->collapsed ? '-' : '+');
            out.push_back(n->outer == 0 ? '0' : '1');
            out.push_back(':');
            out.append(String::number_shortest(n->ratio));
            if (n->restoreSize >= 0.0f)
            {
                out.push_back(':');
                out.append(String::number_shortest(n->restoreSize));
            }
        }
        out.push_back('[');
        saveNode(n->first, out);
        out.push_back('|');
        saveNode(n->second, out);
        out.push_back(']');
        return;
    }
    out.push_back('{');
    for (int i = 0; i < (int) n->tabs.size(); ++i)
    {
        if (i) out.push_back(',');
        appendId(out, n->tabs[i].id);
    }
    if (n->currentTab > 0)
    {
        out.push_back('/');
        out.append(String::number((long long) n->currentTab));
    }
    out.push_back('}');
}

// Builds nodes from the text, taking tabs out of the pool as they are named.
struct LayoutParser
{
    const char* p;
    const char* limit;
    ct::Vector<DockNode::Tab>& pool;
    bool ok = true;

    LayoutParser(const String& text, ct::Vector<DockNode::Tab>& tabs)
            : p(text.c_str()),
              limit(p + text.size()),
              pool(tabs)
    {
    }

    DockNode* parse()
    {
        if (*p == '{') return parseLeaf();
        if (*p == 'H' || *p == 'V') return parseSplit();
        ok = false;
        return nullptr;
    }

    DockNode* parseSplit()
    {
        auto* n = new DockNode();
        n->isSplit = true;
        n->splitDir = *p++ == 'H' ? LayoutDir::Horizontal : LayoutDir::Vertical;
        char* end = nullptr;
        long permille = std::strtol(p, &end, 10);
        if (end == p || permille < 0 || permille > 1000)
        {
            ok = false;
            return n;
        }
        n->ratio = static_cast<float>(permille) / 1000.0f;
        n->outer = permille <= 500 ? 0 : 1;
        p = end;
        if (*p == '+' || *p == '-')
        {
            n->collapsible = true;
            n->collapsed = *p++ == '-';
            if ((*p != '0' && *p != '1') || p[1] != ':')
            {
                ok = false;
                return n;
            }
            n->outer = *p - '0';
            p += 2;
            float ratio = 0.0f;
            const char* numberEnd = ct::parse_float(p, limit, ratio);
            if (numberEnd == p || !(ratio >= 0.0f && ratio <= 1.0f))
            {
                ok = false;
                return n;
            }
            n->ratio = ratio;
            p = numberEnd;
            if (n->collapsed && *p == ':')
            {
                float size = 0.0f;
                ++p;
                numberEnd = ct::parse_float(p, limit, size);
                if (numberEnd == p || !(size >= 0.0f && size <= FLT_MAX))
                {
                    ok = false;
                    return n;
                }
                n->restoreSize = size;
                p = numberEnd;
            }
        }
        if (*p != '[')
        {
            ok = false;
            return n;
        }
        ++p;
        n->first = parse();
        if (!ok || *p != '|')
        {
            ok = false;
            return n;
        }
        ++p;
        n->second = parse();
        if (!ok || *p != ']')
        {
            ok = false;
            return n;
        }
        ++p;
        return n;
    }

    DockNode* parseLeaf()
    {
        auto* n = new DockNode();
        ++p; // '{'
        while (*p && *p != '}' && *p != '/')
        {
            const char* start = p;
            while (*p && *p != ',' && *p != '/' && *p != '}') ++p;
            take(decodeId(start, p), *n);
            if (*p == ',') ++p;
        }
        if (*p == '/')
        {
            char* end = nullptr;
            n->currentTab = (int) std::strtol(p + 1, &end, 10);
            p = end;
        }
        if (*p != '}')
        {
            ok = false;
            return n;
        }
        ++p;
        if (n->currentTab < 0 || n->currentTab >= (int) n->tabs.size()) n->currentTab = 0;
        return n;
    }

    // The id first; a layout saved before panels had ids names them by what they showed.
    bool takeInto(const String& token, DockNode& leaf, bool byName)
    {
        for (int i = 0; i < (int) pool.size(); ++i)
        {
            if ((byName ? pool[i].name : pool[i].id) == token)
            {
                leaf.tabs.push_back(pool[i]);
                pool.erase(pool.begin() + i);
                return true;
            }
        }
        return false;
    }

    void take(const String& token, DockNode& leaf)
    {
        if (!takeInto(token, leaf, false)) takeInto(token, leaf, true);
    }

    // ";h{id,id}": the panels that were hidden
    void parseHidden(ct::Vector<DockNode::Tab>& hidden)
    {
        if (p[0] != ';' || p[1] != 'h' || p[2] != '{') return;
        p += 3;
        while (*p && *p != '}')
        {
            const char* start = p;
            while (*p && *p != ',' && *p != '}') ++p;
            const String token = decodeId(start, p);
            DockNode scratch;
            take(token, scratch);
            for (auto& t: scratch.tabs) hidden.push_back(t);
            if (*p == ',') ++p;
        }
        if (*p != '}')
        {
            ok = false;
            return;
        }
        ++p;
    }
};

void collectTabs(const DockNode* n, ct::Vector<DockNode::Tab>& out)
{
    if (!n) return;
    if (n->isSplit)
    {
        collectTabs(n->first, out);
        collectTabs(n->second, out);
        return;
    }
    for (const auto& t: n->tabs) out.push_back(t);
}

DockNode* firstLeaf(DockNode* n)
{
    while (n && n->isSplit) n = n->first ? n->first : n->second;
    return n;
}

} // namespace

String DockPanel::saveLayout() const
{
    String out;
    saveNode(root_, out);
    if (!hidden_.empty())
    {
        out.append(";h{");
        for (int i = 0; i < (int) hidden_.size(); ++i)
        {
            if (i) out.push_back(',');
            appendId(out, hidden_[i].id);
        }
        out.push_back('}');
    }
    return out;
}

bool DockPanel::restoreLayout(const String& text)
{
    ensureRoot();
    ct::Vector<DockNode::Tab> pool;
    collectTabs(root_, pool);
    for (const auto& t: hidden_) pool.push_back(t);

    LayoutParser parser(text, pool);
    DockNode* tree = parser.parse();
    ct::Vector<DockNode::Tab> nowHidden;
    if (parser.ok && tree) parser.parseHidden(nowHidden);
    if (!parser.ok || !tree || *parser.p != '\0')
    {
        freeNode(tree);
        return false;
    }
    hidden_.clear();
    for (auto& t: nowHidden)
    {
        t.content->setVisible(false);
        hidden_.push_back(t);
    }

    // panels the text did not name keep a place in the first leaf
    DockNode* leaf = firstLeaf(tree);
    for (const auto& t: pool) leaf->tabs.push_back(t);
    pruneNode(tree);

    freeNode(root_);
    root_ = tree;
    layout();
    invalidateLayout();
    return true;
}

// ─────────────────────────────────────────────────────────────────────────────
//  Tree helpers
// ─────────────────────────────────────────────────────────────────────────────

DockNode** DockPanel::findRef(DockNode* n, DockNode* target)
{
    if (!n || !n->isSplit) return nullptr;
    if (n->first == target) return &n->first;
    if (n->second == target) return &n->second;
    DockNode** r = findRef(n->first, target);
    if (r) return r;
    return findRef(n->second, target);
}

void DockPanel::pruneNode(DockNode*& slot)
{
    if (!slot) return;
    if (!slot->isSplit) return;

    pruneNode(slot->first);
    pruneNode(slot->second);

    bool emptyFirst = slot->first && slot->first->isEmpty() && !slot->first->isSplit;
    bool emptySecond = slot->second && slot->second->isEmpty() && !slot->second->isSplit;

    if (emptyFirst && emptySecond)
    {
        freeNode(slot);
        slot = new DockNode();
    }
    else if (emptyFirst)
    {
        DockNode* keep = slot->second;
        slot->second = nullptr;
        freeNode(slot);
        slot = keep;
    }
    else if (emptySecond)
    {
        DockNode* keep = slot->first;
        slot->first = nullptr;
        freeNode(slot);
        slot = keep;
    }
}

// ─────────────────────────────────────────────────────────────────────────────
//  Layout
// ─────────────────────────────────────────────────────────────────────────────

void DockPanel::layout()
{
    if (!root_) return;
    const Rect b = rect();
    layoutNode(root_, { 0, 0, b.w, b.h });
    Widget::layout();
}

void DockPanel::layoutNode(DockNode* node, const Rect& r)
{
    if (!node) return;
    node->rect = r;

    if (node->isSplit)
    {
        const bool vertical = node->splitDir == LayoutDir::Horizontal;
        const float available = (vertical ? r.w : r.h) - handleW_;
        if (node->collapsible && !node->focusHandle)
            node->focusHandle = addChild(new SplitFocus(*this, node));
        if (node->focusHandle)
            node->focusHandle->setVisible(node->collapsible && available > 0 && r.w > 0 && r.h > 0);
        const float total = available > 0.0f ? available : 0.0f;
        const float target = node->collapsed ? static_cast<float>(node->outer) : node->ratio;
        const float seconds = Theme::instance().layout.splitAnimationSeconds;
        const double now = WidgetApp::instance().clockSeconds();
        const float first = total * node->tween.position(target, now, seconds);
        node->tween.active = node->tween.running(now, seconds);
        const Rect rFirst = vertical ? Rect(r.x, r.y, first, r.h) : Rect(r.x, r.y, r.w, first);
        const Rect rSecond = vertical ? Rect(r.x + first + handleW_, r.y, total - first, r.h)
                                      : Rect(r.x, r.y + first + handleW_, r.w, total - first);
        layoutNode(node->first, rFirst);
        layoutNode(node->second, rSecond);
        return;
    }

    // Leaf - position the active content widget
    for (int i = 0; i < (int) node->tabs.size(); ++i)
    {
        Widget* w = node->tabs[i].content;
        const bool active = i == node->currentTab;
        const float contentHeight = r.h > tabBarH_ ? r.h - tabBarH_ : 0.0f;
        const bool shown = active && r.w > 0.0f && contentHeight > 0.0f;
        w->setVisible(shown);
        if (active) w->setRect({r.x, r.y + tabBarH_, r.w, contentHeight});
        if (shown) w->layout();
    }
}

// ─────────────────────────────────────────────────────────────────────────────
//  Coordinate helpers
// ─────────────────────────────────────────────────────────────────────────────

Rect DockPanel::toScreen(const Rect& local) const
{
    Rect abs = absoluteRect();
    return { abs.x + local.x, abs.y + local.y, local.w, local.h };
}

// ─────────────────────────────────────────────────────────────────────────────
//  Paint
// ─────────────────────────────────────────────────────────────────────────────

void DockPanel::paint(PaintContext& ctx)
{
    if (!visible_) return;
    if (!root_) return;
    const Rect b = absoluteRect();
    ctx.pushClip(b);
    paintNode(root_, ctx);

    // Visual drag feedback
    dropStaleDrag();
    if (drag_.active) paintDraggedTab(ctx);
    if (dropValid_) paintDropOverlay(ctx);

    ctx.popClip();
}

void DockPanel::paintNode(DockNode* node, PaintContext& ctx)
{
    if (!node || !(node->rect.w > 0.0f && node->rect.h > 0.0f)) return;
    Rect sr = toScreen(node->rect);
    const auto& theme = Theme::instance();
    const DockColors& dc = theme.dock;

    if (node->isSplit)
    {
        if (node->tween.active) WidgetApp::instance().requestRelayout();

        const bool hot = hoveredSplit_ == node || (splitDrag_.active && splitDrag_.node == node);
        const auto h = splitHandle(node, sr.x - node->rect.x, sr.y - node->rect.y);
        const bool focused = node->focusHandle && node->focusHandle->isFocused() &&
                node->focusHandle->isVisible();
        ctx.fill.SetColor(focused ? theme.focusColor : hot ? dc.handleHover : dc.handle);
        ctx.fillRect(h.rect.x, h.rect.y, h.rect.w, h.rect.h);

        if (node->collapsible)
        {
            const Color color = hoveredSplit_ == node && hoverSplitPart_ == ig::detail::SplitterPart::Grip
                    ? theme.layout.splitGripHot : theme.layout.splitGrip;
            h.drawGrip([&](const ig::Vec2& point, float radius) {
                ctx.drawList.addCircleFilled({point.x, point.y}, radius, color, 12);
            });
        }
        DockNode* children[] = {node->first, node->second};
        for (DockNode* child: children)
        {
            if (!node->collapsible)
            {
                paintNode(child, ctx);
                continue;
            }
            if (!(child->rect.w > 0.0f && child->rect.h > 0.0f)) continue;
            ctx.pushClip(toScreen(child->rect));
            paintNode(child, ctx);
            ctx.popClip();
        }
        return;
    }

    // Leaf background
    ctx.fill.SetColor(dc.leafBg);
    ctx.fillRect(sr.x, sr.y, sr.w, sr.h);

    // Tab bar
    Rect barR = { sr.x, sr.y, sr.w, tabBarH_ };
    paintTabBar(node, barR, ctx);

    // Active content — paint children
    if (node->currentTab >= 0 && node->currentTab < (int) node->tabs.size())
    {
        Widget* w = node->tabs[node->currentTab].content;
        if (w && w->isVisible())
        {
            Rect contentR = { sr.x, sr.y + tabBarH_, sr.w, sr.h - tabBarH_ };
            ctx.pushClip(contentR);
            w->paint(ctx);
            ctx.popClip();
        }
    }

    // Border
    ctx.line.SetColor(dc.border);
    ctx.lineRect(sr.x, sr.y, sr.w, sr.h);
}

static constexpr float kTabCloseW = 16.f; // room for the close cross in a tab
static constexpr float kTabIcon = 16.f;
static constexpr float kTabGap = 2.f;
static constexpr float kTabStart = 4.f;   // before the first tab
static constexpr float kTabListW = 22.f;  // the button with the list of the tabs
static constexpr float kTabPad = 10.f;
static constexpr float kTabCrossOnly = kTabCloseW + 8.f; // the least a named tab can be: its cross
static constexpr float kTabIconCross = kTabPad + kTabIcon + kTabCloseW + 4.f;

// With icons in it the bar stops only where a tab starts, so none is cut at the left:
// the first such place from `at` on, or the last one up to it.
static float snapTabScroll(const DockNode* leaf, float at, bool forward)
{
    bool icons = false;
    for (const auto& tab: leaf->tabs) icons = icons || tab.icon != IconId::None;
    if (!icons) return at;
    float start = 0.f, before = 0.f;
    for (const auto& tab: leaf->tabs)
    {
        // (the scroll is kept in whole pixels, below the real start)
        if (floorf(start) >= floorf(at)) return forward || floorf(start) == floorf(at) ? start : before;
        before = start;
        start += tab.cachedWidth + kTabGap;
    }
    return before;
}

// The width of each tab, whether they fit, and how far the bar is scrolled.
void DockPanel::measureTabs(DockNode* leaf, float barWidth, PaintContext& ctx)
{
    setupFont(ctx, { 200, 200, 200, 255 }, 12.f);
    const int count = static_cast<int>(leaf->tabs.size());
    float total = kTabStart;
    for (auto& tab: leaf->tabs)
    {
        tab.compact = false;
        tab.cut = false;
        tab.cachedWidth = ctx.font.GetTextWidth(tab.name.c_str()) + kTabPad * 2 + kTabCloseW + (tab.icon != IconId::None ? kTabIcon + 4.f : 0.f);
        total += tab.cachedWidth + kTabGap;
    }
    total -= kTabGap;
    if (total > barWidth)
        for (int i = 0; i < count; ++i)
        {
            auto& tab = leaf->tabs[i];
            if (tab.icon == IconId::None || i == leaf->currentTab) continue;
            const float width = kTabIcon + 12.f;
            total += width - tab.cachedWidth;
            tab.cachedWidth = width;
            tab.compact = true;
        }

    leaf->tabOverflow = total > barWidth;
    const float room = Math::max2(0.f, leaf->tabOverflow && barWidth > kTabListW * 2.f ? barWidth - kTabListW : barWidth);
    // No tab is wider than what the bar has, or its cross could not be reached.
    if (leaf->tabOverflow)
        for (auto& tab: leaf->tabs)
        {
            const float most = Math::max2(kTabCrossOnly, room - kTabStart);
            if (tab.compact || tab.cachedWidth <= most) continue;
            total += most - tab.cachedWidth;
            tab.cachedWidth = most;
            tab.cut = true;
        }
    const Widget* current = leaf->currentTab >= 0 && leaf->currentTab < count ? leaf->tabs[leaf->currentTab].content : nullptr;
    if (leaf->tabOverflow && current && (current != leaf->shownTab || room != leaf->tabRoom))
    {
        float left = kTabStart;
        for (int i = 0; i < leaf->currentTab; ++i) left += leaf->tabs[i].cachedWidth + kTabGap;
        const float right = left + leaf->tabs[leaf->currentTab].cachedWidth;
        if (right - leaf->tabScroll > room) leaf->tabScroll = right - room;
        if (left - kTabStart < leaf->tabScroll) leaf->tabScroll = left - kTabStart;
    }
    leaf->shownTab = current;
    leaf->tabRoom = room;
    leaf->tabScroll = leaf->tabOverflow ? floorf(snapTabScroll(leaf, Math::clamp(leaf->tabScroll, 0.f, Math::max2(0.f, total - room) + 0.99f), true)) : 0.f; // (whole pixels)

    float left = kTabStart - leaf->tabScroll;
    for (auto& tab: leaf->tabs)
    {
        // A named tab may lose the end of its name, never its icon, nor its cross once it is cut to the bar.
        const float whole = tab.compact ? tab.cachedWidth : tab.cut ? tab.cachedWidth - 5.f : kTabPad + kTabIcon;
        tab.shown = !leaf->tabOverflow || tab.icon == IconId::None || (left >= 0.f && left + whole <= room + 1.f); // (the scroll lost a fraction)
        left += tab.cachedWidth + kTabGap;
    }
}

void DockPanel::paintTabBar(DockNode* leaf, const Rect& barR, PaintContext& ctx)
{
    const DockColors& dc = Theme::instance().dock;
    // Bar background
    ctx.fill.SetColor(dc.barBg);
    ctx.fillRect(barR.x, barR.y, barR.w, barR.h);

    measureTabs(leaf, barR.w, ctx);
    const Rect tabsR = { barR.x, barR.y, leaf->tabRoom, barR.h };
    float tx = tabsLeft(leaf, barR.x - leaf->rect.x);
    if (leaf->tabOverflow) ctx.pushClip(tabsR);

    for (int i = 0; i < (int) leaf->tabs.size(); ++i)
    {
        auto& tab = leaf->tabs[i];
        const float tw = tab.cachedWidth;
        if (!tab.shown || (leaf->tabOverflow && (tx >= tabsR.x + tabsR.w || tx + tw <= tabsR.x)))
        {
            tx += tw + kTabGap;
            continue;
        }

        bool active = (i == leaf->currentTab);
        bool dragging = drag_.active && drag_.srcNode == leaf && drag_.srcIdx == i;

        if (!dragging)
        {
            // Tab bg
            ctx.fill.SetColor(active ? dc.tabActiveBg : dc.tabBg);
            ctx.fillRect(tx, barR.y, tw, barR.h);

            // Active indicator line
            if (active)
            {
                ctx.line.SetColor(dc.accent);
                ctx.drawLine(tx, barR.y + barR.h - 1, tx + tw, barR.y + barR.h - 1);
            }

            // Label
            Color tc = active ? dc.tabTextActive : dc.tabText;
            float asc = setupFont(ctx, tc, 12.f);
            float nameX = tx + kTabPad;
            // In a tab too narrow for both, the cross stays.
            if (tab.icon != IconId::None && (tab.compact || tw >= kTabIconCross))
            {
                ctx.drawIcon(tab.icon, tab.compact ? floorf(tx + (tw - kTabIcon) * 0.5f) : tx + kTabPad - 2.f,
                        floorf(barR.y + (barR.h - kTabIcon) * 0.5f), kTabIcon, tc);
                nameX += kTabIcon + 2.f;
            }
            if (tab.compact)
            {
                tx += tw + kTabGap;
                continue;
            }
            const float nameY = barR.y + (barR.h - 12.f) * 0.5f;
            if (tab.cut)
            {
                const Rect name(nameX, barR.y, tx + tw - kTabCloseW - 4.f - nameX, barR.h);
                if (name.w > 0.f)
                {
                    ctx.pushClip(name);
                    ctx.printElided(name, tab.name, nameY + asc, asc, tab.nameMemo);
                    ctx.popClip();
                }
            }
            else
            {
                ctx.pushClip(leaf->tabOverflow ? tabsR : barR);
                ctx.font.Print(tab.name.c_str(), nameX, nameY + asc);
                ctx.popClip();
            }

            // close button: a cross at the right of the tab, brighter under the mouse
            const bool hot = (hoverCloseNode_ == leaf && hoverCloseIdx_ == i);
            const float cx = std::floor(tx + tw - kTabCloseW * 0.5f - 4.f) + 0.5f;
            const float cy = std::floor(barR.y + barR.h * 0.5f) + 0.5f;
            const float r = 3.5f;
            if (hot)
            {
                ctx.fill.SetColor(dc.closeHotBg);
                ctx.fillRect(cx - 7.f, cy - 7.f, 14.f, 14.f);
            }
            ctx.line.SetColor(hot ? dc.closeIconHot : (active ? dc.closeIconActive : dc.closeIcon));
            ctx.drawLine(cx - r, cy - r, cx + r, cy + r);
            ctx.drawLine(cx - r, cy + r, cx + r, cy - r);
        }
        tx += tw + kTabGap;
    }
    if (leaf->tabOverflow)
    {
        ctx.popClip();
        if (leaf->tabRoom < barR.w)
        {
            const Rect button = { barR.x + leaf->tabRoom, barR.y, barR.w - leaf->tabRoom, barR.h };
            const bool hot = hoverList_ == leaf;
            ctx.fill.SetColor(hot ? dc.closeHotBg : dc.barBg);
            ctx.fillRect(button.x, button.y, button.w, button.h);
            const float cx = floorf(button.x + button.w * 0.5f), cy = floorf(button.y + button.h * 0.5f);
            ctx.fill.SetColor(hot ? dc.closeIconHot : dc.closeIconActive);
            ctx.fillTriangle(cx - 4.f, cy - 2.f, cx + 4.f, cy - 2.f, cx, cy + 3.f);
        }
    }

    // Bottom border
    ctx.line.SetColor(dc.barBorder);
    ctx.drawLine(barR.x, barR.y + barR.h, barR.x + barR.w, barR.y + barR.h);
}

void DockPanel::paintDraggedTab(PaintContext& ctx)
{
    if (!drag_.srcNode || drag_.srcIdx < 0 || drag_.srcIdx >= (int) drag_.srcNode->tabs.size())
        return;

    // Only show floating tab if moved beyond threshold
    float dx = drag_.curX - drag_.startX;
    float dy = drag_.curY - drag_.startY;
    if (dx * dx + dy * dy < 36.f) return;

    const DockColors& dc = Theme::instance().dock;
    auto& tab = drag_.srcNode->tabs[drag_.srcIdx];
    setupFont(ctx, { 220, 220, 220, 255 }, 12.f);
    float tw = ctx.font.GetTextWidth(tab.name.c_str()) + 20.f;
    float th = tabBarH_;

    float fx = drag_.curX - tw * 0.5f;
    float fy = drag_.curY - th * 0.5f;

    // Shadow
    ctx.fill.SetColor(0, 0, 0, 80);
    ctx.fillRoundedRect(fx + 3, fy + 3, tw, th, 4.f);

    // Tab body
    ctx.fill.SetColor(dc.dragBg);
    ctx.fillRoundedRect(fx, fy, tw, th, 4.f);

    // Border
    ctx.line.SetColor(dc.dragBorder);
    ctx.lineRoundedRect(fx, fy, tw, th, 4.f);

    // Label
    float asc = setupFont(ctx, dc.dragText, 12.f);
    ctx.font.Print(tab.name.c_str(), fx + 10.f, fy + (th - 12.f) * 0.5f + asc);
}

void DockPanel::paintDropOverlay(PaintContext& ctx)
{
    if (!dropNode_) return;
    Rect sr = toScreen(dropNode_->rect);

    Rect zone = sr;
    const float fifth = 0.2f;
    switch (dropZone_)
    {
        case DockSide::Left:
            zone.w = sr.w * fifth;
            break;
        case DockSide::Right:
            zone.x = sr.x + sr.w * (1.f - fifth);
            zone.w = sr.w * fifth;
            break;
        case DockSide::Top:
            zone.h = sr.h * fifth;
            break;
        case DockSide::Bottom:
            zone.y = sr.y + sr.h * (1.f - fifth);
            zone.h = sr.h * fifth;
            break;
        case DockSide::Center:
            break;
    }

    ctx.fill.SetColor(80, 120, 200, 60);
    ctx.fillRect(zone.x, zone.y, zone.w, zone.h);
    ctx.line.SetColor(80, 140, 220, 180);
    ctx.lineRect(zone.x, zone.y, zone.w, zone.h);
}

// ─────────────────────────────────────────────────────────────────────────────
//  Hit tests
// ─────────────────────────────────────────────────────────────────────────────

void DockPanel::tabViews(ct::Vector<TabView>& out) const
{
    const Rect abs = absoluteRect();
    const auto collect = [&](const auto& visit, const DockNode* node) -> void
    {
        if (!node) return;
        if (node->isSplit)
        {
            visit(visit, node->first);
            visit(visit, node->second);
            return;
        }
        const Rect& r = node->rect;
        const float height = std::min(tabBarH_, r.h);
        float tx = 4.f;
        for (int i = 0; i < static_cast<int>(node->tabs.size()); ++i)
        {
            const float width = node->tabs[i].cachedWidth;
            TabView view;
            view.name = node->tabs[i].name;
            view.current = i == node->currentTab;
            const float shown = std::min(tx + width, r.w) - tx;
            if (width > 0.f && shown > 0.f && height > 0.f)
            {
                view.placed = true;
                view.rect = { abs.x + r.x + tx, abs.y + r.y, shown, height };
            }
            out.push_back(view);
            tx += (width > 0.f ? width : 60.f) + 2.f;
        }
    };
    collect(collect, root_);
}

DockNode* DockPanel::hitLeaf(float sx, float sy) const
{
    if (!root_) return nullptr;
    const Rect abs = absoluteRect();
    return hitLeafImpl(root_, abs.x, abs.y, sx, sy);
}

DockNode* DockPanel::hitLeafImpl(DockNode* n, float ox, float oy, float sx, float sy) const
{
    if (!n) return nullptr;
    Rect sr = { ox + n->rect.x, oy + n->rect.y, n->rect.w, n->rect.h };
    if (!sr.contains(sx, sy)) return nullptr;
    if (!n->isSplit) return n;
    DockNode* r = hitLeafImpl(n->first, ox, oy, sx, sy);
    return r ? r : hitLeafImpl(n->second, ox, oy, sx, sy);
}

// Where the first tab starts on the screen, or would if the bar were not scrolled past it.
float DockPanel::tabsLeft(const DockNode* leaf, float ox) const
{
    return ox + leaf->rect.x + kTabStart - leaf->tabScroll;
}

bool DockPanel::hitTabList(const DockNode* leaf, float ox, float oy, float sx, float sy) const
{
    if (!leaf || !leaf->tabOverflow || !(leaf->tabRoom < leaf->rect.w)) return false;
    return Rect(ox + leaf->rect.x + leaf->tabRoom, oy + leaf->rect.y, leaf->rect.w - leaf->tabRoom, tabBarH_).contains(sx, sy);
}

// Every panel of the leaf, by name.
void DockPanel::openTabList(DockNode* leaf)
{
    Menu* menu = new Menu();
    for (int i = 0; i < static_cast<int>(leaf->tabs.size()); ++i)
    {
        const String name = leaf->tabs[i].name;
        MenuAction* action = menu->addCheckable(name, i == leaf->currentTab);
        action->setAutoToggle(false);
        action->setIcon(leaf->tabs[i].icon);
        action->triggered.connect([this, name]() { showPanel(name); });
    }
    const Rect bar = toScreen(leaf->rect);
    menu->execOwned(bar.x + bar.w - kTabListW, bar.y + tabBarH_, this);
}

void DockPanel::showTabTip(const String& tip)
{
    if (tip.empty())
    {
        if (ownTip_) setTooltip(tip);
        ownTip_ = false;
        return;
    }
    if (!ownTip_ && hasTooltip()) return; // (the application's own)
    ownTip_ = true;
    if (tip != tooltip()) setTooltip(tip);
}

void DockPanel::onMouseScroll(MouseEvent& e)
{
    const Rect abs = absoluteRect();
    DockNode* leaf = hitLeaf(e.x, e.y);
    if (!leaf || !leaf->tabOverflow || e.y >= abs.y + leaf->rect.y + tabBarH_) return;
    const float by = e.scrollY != 0.f ? e.scrollY : e.scrollX;
    if (by == 0.f) return;
    e.consumed = true;
    leaf->tabScroll = Math::max2(0.f, leaf->tabScroll - by * 60.f); // (paint keeps it inside)
    if (by > 0.f) leaf->tabScroll = snapTabScroll(leaf, leaf->tabScroll, false);
    markDirty();
}

int DockPanel::hitTab(DockNode* leaf, float ox, float oy, float sx, float sy) const
{
    if (!leaf) return -1;
    Rect barR = { ox + leaf->rect.x, oy + leaf->rect.y, leaf->tabOverflow ? leaf->tabRoom : leaf->rect.w, tabBarH_ };
    if (!barR.contains(sx, sy)) return -1;

    float tx = tabsLeft(leaf, ox);
    for (int i = 0; i < (int) leaf->tabs.size(); ++i)
    {
        float tw = leaf->tabs[i].cachedWidth;
        if (tw <= 0) tw = 60.f;
        if (sx >= tx && sx < tx + tw) return leaf->tabs[i].shown ? i : -1;
        tx += tw + 2.f;
    }
    return -1;
}

int DockPanel::hitTabClose(DockNode* leaf, float ox, float oy, float sx, float sy) const
{
    const int i = hitTab(leaf, ox, oy, sx, sy);
    if (i < 0) return -1;
    if (leaf->tabs[i].compact) return -1;
    float tx = tabsLeft(leaf, ox);
    for (int k = 0; k < i; ++k)
    {
        float tw = leaf->tabs[k].cachedWidth;
        if (tw <= 0) tw = 60.f;
        tx += tw + 2.f;
    }
    float tw = leaf->tabs[i].cachedWidth;
    if (tw <= 0) tw = 60.f;
    const float cx = tx + tw - kTabCloseW * 0.5f - 4.f;
    const float cy = oy + leaf->rect.y + tabBarH_ * 0.5f;
    return (sx >= cx - 7.f && sx <= cx + 7.f && sy >= cy - 7.f && sy <= cy + 7.f) ? i : -1;
}

DockNode* DockPanel::hitSplitter(float sx, float sy) const
{
    if (!root_) return nullptr;
    const Rect abs = absoluteRect();
    return hitSplitterImpl(root_, abs.x, abs.y, sx, sy);
}

ig::detail::SplitterHandle DockPanel::splitHandle(const DockNode* node, float ox, float oy) const
{
    const bool vertical = node->splitDir == LayoutDir::Horizontal;
    const Rect& r = node->rect;
    const float first = vertical ? node->first->rect.w : node->first->rect.h;
    return ig::detail::splitterHandle({ox + r.x, oy + r.y, r.w, r.h}, first, handleW_, vertical);
}

DockNode* DockPanel::hitSplitterImpl(DockNode* n, float ox, float oy, float sx, float sy) const
{
    if (!n || !n->isSplit || !n->rect.contains(sx - ox, sy - oy)) return nullptr;
    if (splitHandle(n, ox, oy).hit(sx, sy, n->collapsible) != ig::detail::SplitterPart::None)
        return n;
    DockNode* r = hitSplitterImpl(n->first, ox, oy, sx, sy);
    return r ? r : hitSplitterImpl(n->second, ox, oy, sx, sy);
}

void DockPanel::updateSplitHover(float x, float y)
{
    DockNode* node = hitSplitter(x, y);
    const Rect abs = absoluteRect();
    const auto part = node ? splitHandle(node, abs.x, abs.y).hit(x, y, node->collapsible)
                           : ig::detail::SplitterPart::None;
    if (node != hoveredSplit_ || part != hoverSplitPart_) markDirty();
    hoveredSplit_ = node;
    hoverSplitPart_ = part;
    if (splitDrag_.active && splitDrag_.gesture.moved) node = splitDrag_.node;
    const bool resizing = splitDrag_.active && splitDrag_.gesture.moved;
    cursor_ = !node ? CursorType::Arrow
            : part == ig::detail::SplitterPart::Grip && !resizing ? CursorType::Hand
            : node->splitDir == LayoutDir::Horizontal ? CursorType::SizeH : CursorType::SizeV;
}

DockSide DockPanel::computeDropZone(DockNode* leaf, float ox, float oy, float sx, float sy) const
{
    Rect sr = { ox + leaf->rect.x, oy + leaf->rect.y, leaf->rect.w, leaf->rect.h };
    float rx = (sx - sr.x) / sr.w;
    float ry = (sy - sr.y) / sr.h;
    const float edge = 0.2f;
    if (rx < edge) return DockSide::Left;
    if (rx > 1.f - edge) return DockSide::Right;
    if (ry < edge) return DockSide::Top;
    if (ry > 1.f - edge) return DockSide::Bottom;
    return DockSide::Center;
}

// ─────────────────────────────────────────────────────────────────────────────
//  Mouse events
// ─────────────────────────────────────────────────────────────────────────────

void DockPanel::onMousePress(MouseEvent& e)
{
    const Rect abs = absoluteRect();
    float ox = abs.x, oy = abs.y;
    if (e.button != 0)
    {
        // right: a menu for the tab; middle: close it
        DockNode* leaf = hitLeaf(e.x, e.y);
        const int i = leaf ? hitTab(leaf, ox, oy, e.x, e.y) : -1;
        if (i < 0) return;
        e.consumed = true;
        const String name = leaf->tabs[i].name;
        if (e.button == 1)
        {
            menuX_ = e.x;
            menuY_ = e.y;
            tabMenuRequested.emit(name);
        }
        else
            closePanel(name);
        return;
    }

    // Splitter drag
    DockNode* spl = hitSplitter(e.x, e.y);
    if (spl)
    {
        if (!isEnabledInTree()) return;
        if (splitDrag_.node != spl) splitDrag_ = {};
        splitDrag_.active = true;
        splitDrag_.node = spl;
        splitDrag_.restoreRatio = spl->ratio;
        const auto h = splitHandle(spl, ox, oy);
        const float first = h.vertical ? spl->first->rect.w : spl->first->rect.h;
        splitDrag_.gesture.begin({e.x, e.y}, first, h.hit(e.x, e.y, spl->collapsible),
                spl->collapsed, spl->collapsible && e.clickCount == 2);
        updateSplitHover(e.x, e.y);
        markDirty();
        e.consumed = true;
        return;
    }

    // Tab bar click
    DockNode* leaf = hitLeaf(e.x, e.y);
    if (!leaf) return;
    if (hitTabList(leaf, ox, oy, e.x, e.y))
    {
        e.consumed = true;
        openTabList(leaf);
        return;
    }
    int tabIdx = hitTab(leaf, ox, oy, e.x, e.y);
    if (tabIdx >= 0 && hitTabClose(leaf, ox, oy, e.x, e.y) == tabIdx)
    {
        e.consumed = true;
        hoverCloseNode_ = nullptr;
        hoverCloseIdx_ = -1;
        closePanel(leaf->tabs[tabIdx].name);
        return;
    }
    if (tabIdx >= 0)
    {
        // Switch tab (skip if already active)
        if (tabIdx != leaf->currentTab && leaf->tabs.size() > 1)
        {
            for (auto& t: leaf->tabs) t.content->setVisible(false);
            leaf->currentTab = tabIdx;
            leaf->tabs[tabIdx].content->setVisible(true);
            markDirty();
            layout();
            if (WidgetApp::instance().emitGone(this, panelActivated, leaf->tabs[tabIdx].name)) // (a handler took the dock out of the tree)
            {
                e.consumed = true;
                return;
            }
        }

        // Begin drag (allow even on active tab for rearranging)
        drag_.active = true;
        drag_.srcNode = leaf;
        drag_.srcIdx = tabIdx;
        drag_.startX = e.x;
        drag_.startY = e.y;
        drag_.curX = e.x;
        drag_.curY = e.y;
        e.consumed = true;
    }
}

void DockPanel::onMouseRelease(MouseEvent& e)
{
    if (splitDrag_.active)
    {
        if (e.button != 0) return;
        DockNode* node = splitDrag_.node;
        splitDrag_.active = false;
        updateSplitHover(e.x, e.y);
        markDirty();
        e.consumed = true;
        if (splitDrag_.gesture.release({e.x, e.y}) && node->collapsible)
            changeCollapsed(node, !node->collapsed, true);
        return;
    }

    if (drag_.active)
    {
        drag_.active = false;
        if (dropValid_) performDrop();
        dropValid_ = false;
        dropNode_ = nullptr;
        markDirty();
        layout();
    }
}

void DockPanel::onMouseMove(MouseEvent& e)
{
    const Rect abs = absoluteRect();

    if (splitDrag_.active)
    {
        DockNode* n = splitDrag_.node;
        const bool vertical = n->splitDir == LayoutDir::Horizontal;
        const float total = (vertical ? n->rect.w : n->rect.h) - handleW_;
        const float first = splitDrag_.gesture.move({e.x, e.y}, vertical);
        updateSplitHover(e.x, e.y);
        e.consumed = true;
        if (!(total > 0.0f) || !splitDrag_.gesture.moved) return;

        const float minimum = total * 0.05f;
        const bool collapse = ig::detail::splitterDragCollapse(first, total, minimum, minimum,
                n->collapsible && n->outer == 0, n->collapsible && n->outer == 1) >= 0;
        n->ratio = collapse ? splitDrag_.restoreRatio : ig::clamp(first / total, 0.05f, 0.95f);
        n->tween.active = false;
        invalidateLayout();
        changeCollapsed(n, collapse, false, true);
        return;
    }

    updateSplitHover(e.x, e.y);

    {
        DockNode* leaf = drag_.active ? nullptr : hitLeaf(e.x, e.y);
        const int i = leaf ? hitTabClose(leaf, abs.x, abs.y, e.x, e.y) : -1;
        DockNode* node = i >= 0 ? leaf : nullptr;
        if (node != hoverCloseNode_ || i != hoverCloseIdx_)
        {
            hoverCloseNode_ = node;
            hoverCloseIdx_ = i;
            markDirty();
        }
        DockNode* list = hitTabList(leaf, abs.x, abs.y, e.x, e.y) ? leaf : nullptr;
        if (list != hoverList_)
        {
            hoverList_ = list;
            markDirty();
        }
        const int over = leaf ? hitTab(leaf, abs.x, abs.y, e.x, e.y) : -1;
        showTabTip(over >= 0 && (leaf->tabs[over].compact || leaf->tabs[over].cut) ? leaf->tabs[over].name : String());
    }

    if (drag_.active)
    {
        drag_.curX = e.x;
        drag_.curY = e.y;

        float dx = e.x - drag_.startX, dy = e.y - drag_.startY;
        if (dx * dx + dy * dy > 36.f)
        {
            DockNode* target = hitLeaf(e.x, e.y);
            if (target && target != drag_.srcNode)
            {
                dropNode_ = target;
                dropZone_ = computeDropZone(target, abs.x, abs.y, e.x, e.y);
                dropValid_ = true;
            }
            else if (target == drag_.srcNode)
            {
                dropValid_ = false;
                dropNode_ = nullptr;
                reorderTab(hitTab(target, abs.x, abs.y, e.x, e.y), e.x);
            }
            else
            {
                dropValid_ = false;
                dropNode_ = nullptr;
            }
        }
        markDirty();
    }
}

// The tab being dragged takes the place of tab `to` of its own bar, once the pointer is past the middle of it.
void DockPanel::reorderTab(int to, float x)
{
    DockNode* leaf = drag_.srcNode;
    const int from = drag_.srcIdx;
    if (to < 0 || to == from || from < 0 || from >= static_cast<int>(leaf->tabs.size())) return;
    float middle = tabsLeft(leaf, absoluteRect().x) + leaf->tabs[to].cachedWidth * 0.5f;
    for (int i = 0; i < to; ++i) middle += leaf->tabs[i].cachedWidth + kTabGap;
    if (to > from ? x < middle : x > middle) return;
    const Widget* current = leaf->currentTab >= 0 && leaf->currentTab < static_cast<int>(leaf->tabs.size()) ? leaf->tabs[leaf->currentTab].content : nullptr;
    const DockNode::Tab moved = leaf->tabs[from];
    for (int i = from; i < to; ++i) leaf->tabs[i] = leaf->tabs[i + 1];
    for (int i = from; i > to; --i) leaf->tabs[i] = leaf->tabs[i - 1];
    leaf->tabs[to] = moved;
    drag_.srcIdx = to;
    for (int i = 0; i < static_cast<int>(leaf->tabs.size()); ++i)
        if (leaf->tabs[i].content == current) leaf->currentTab = i;
    markDirty();
}

void DockPanel::onMouseLeave()
{
    hoveredSplit_ = nullptr;
    hoverSplitPart_ = ig::detail::SplitterPart::None;
    cursor_ = CursorType::Arrow;
    hoverCloseNode_ = nullptr;
    hoverCloseIdx_ = -1;
    hoverList_ = nullptr;
    showTabTip(String());
    dropValid_ = false;
    dropNode_ = nullptr;
    markDirty();
}

// ─────────────────────────────────────────────────────────────────────────────
//  performDrop
// ─────────────────────────────────────────────────────────────────────────────

bool DockPanel::nodeInTree(const DockNode* node, const DockNode* target)
{
    if (!node) return false;
    if (node == target) return true;
    if (!node->isSplit) return false;
    return nodeInTree(node->first, target) || nodeInTree(node->second, target);
}

void DockPanel::dropStaleDrag()
{
    if (!drag_.active && !dropNode_) return;
    // srcNode is only read while it is still part of the tree: closePanel() and
    // restoreLayout() free nodes, and a drag that outlived its node would read
    // and write freed memory when it is painted or dropped.
    const bool sourceOk = drag_.active && drag_.srcIdx >= 0 && nodeInTree(root_, drag_.srcNode) &&
                          drag_.srcIdx < static_cast<int>(drag_.srcNode->tabs.size());
    if (sourceOk && (!dropNode_ || nodeInTree(root_, dropNode_))) return;
    drag_ = DragState();
    dropNode_ = nullptr;
    dropValid_ = false;
}

void DockPanel::performDrop()
{
    if (!dropNode_ || !drag_.srcNode) return;
    if (drag_.srcIdx < 0 || drag_.srcIdx >= static_cast<int>(drag_.srcNode->tabs.size()) ||
            !nodeInTree(root_, drag_.srcNode) || !nodeInTree(root_, dropNode_))
    {
        dropStaleDrag();
        return;
    }

    DockNode::Tab movedTab = drag_.srcNode->tabs[drag_.srcIdx];

    // Remove from source
    drag_.srcNode->tabs.erase(drag_.srcNode->tabs.begin() + drag_.srcIdx);
    if (drag_.srcNode->currentTab >= (int) drag_.srcNode->tabs.size())
        drag_.srcNode->currentTab = (int) drag_.srcNode->tabs.size() - 1;
    for (auto& t: drag_.srcNode->tabs) t.content->setVisible(false);
    if (!drag_.srcNode->tabs.empty())
        drag_.srcNode->tabs[drag_.srcNode->currentTab].content->setVisible(true);

    if (dropZone_ == DockSide::Center)
    {
        // Merge into target leaf
        dropNode_->tabs.push_back(movedTab);
        dropNode_->currentTab = (int) dropNode_->tabs.size() - 1;
        for (auto& t: dropNode_->tabs) t.content->setVisible(false);
        movedTab.content->setVisible(true);
    }
    else
    {
        // Split
        bool firstIsNew = (dropZone_ == DockSide::Left || dropZone_ == DockSide::Top);
        bool horiz = (dropZone_ == DockSide::Left || dropZone_ == DockSide::Right);

        DockNode* newLeaf = new DockNode();
        newLeaf->isSplit = false;
        newLeaf->tabs.push_back(movedTab);
        newLeaf->currentTab = 0;
        movedTab.content->setVisible(true);

        DockNode* split = new DockNode();
        split->isSplit = true;
        split->splitDir = horiz ? LayoutDir::Horizontal : LayoutDir::Vertical;
        split->outer = firstIsNew ? 0 : 1;

        if (firstIsNew)
        {
            split->ratio = 0.5f;
            split->first = newLeaf;
            split->second = dropNode_;
        }
        else
        {
            split->ratio = 0.5f;
            split->first = dropNode_;
            split->second = newLeaf;
        }

        if (root_ == dropNode_)
        {
            root_ = split;
        }
        else
        {
            DockNode** slot = findRef(root_, dropNode_);
            if (slot) *slot = split;
        }
    }

    pruneNode(root_);
}
