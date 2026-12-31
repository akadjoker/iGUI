#pragma once

#include "Widget.hpp"
#include <igui/detail/SplitterHandle.hpp>


namespace ig
{
namespace retained
{
// ─────────────────────────────────────────────────────────────────────────────
//  DockSide - where to dock relative to a panel
// ─────────────────────────────────────────────────────────────────────────────
/// @brief Side to dock a panel relative to another.
enum class DockSide
{
    Left,
    Right,
    Top,
    Bottom,
    Center
};

// ─────────────────────────────────────────────────────────────────────────────
//  DockNode - internal tree node (not a Widget)
//  Either a split with two children, or a leaf with N tab entries.
//  Rects stored in DockPanel-local coordinates.
// ─────────────────────────────────────────────────────────────────────────────
struct DockNode
{
    bool isSplit = false;

    // ── Split ─────────────────────────────────────────────────────────────
    LayoutDir splitDir = LayoutDir::Horizontal;
    float ratio = 0.5f; // fraction for first child
    DockNode* first = nullptr;
    DockNode* second = nullptr;

    int outer = -1;
    bool collapsible = false;
    bool collapsed = false;
    float restoreSize = -1.0f;
    ig::detail::SplitterTween tween;
    Widget* focusHandle = nullptr;

    // ── Leaf ──────────────────────────────────────────────────────────────
    struct Tab
    {
        String name; // what the tab shows
        String id;   // what a saved layout names the panel by: it does not change with the name
        Widget* content = nullptr;
        float cachedWidth = 0.f; // measured during paint
        IconId icon = IconId::None;
        bool compact = false; // only its icon is drawn: the names do not fit
        bool shown = true;    // false when its icon would be cut by the edge of the bar
        bool cut = false;     // wider than the bar: the name ends in an ellipsis before the cross
        ElideMemo nameMemo;
    };
    ct::Vector<Tab> tabs;
    int currentTab = 0;

    // The tab bar as it was painted last: a bar too narrow for its tabs scrolls
    float tabScroll = 0.0f;
    float tabRoom = -1.0f; // what the tabs have, less than the bar when there is the button with the list of them
    bool tabOverflow = false;
    const Widget* shownTab = nullptr; // the current tab last brought into view (only compared)

    // DockPanel-local geometry (assigned in layoutNode)
    Rect rect = {};

    /// @brief Check if the node has no content.
    bool isEmpty() const
    {
        return !isSplit && tabs.empty();
    }

    /// @brief Find a tab by name, optionally returning its index.
    DockNode* findTab(const String& name, int* outIdx = nullptr);
    /// @brief Find a tab by its id.
    const Tab* findById(const String& id) const;
};

// ─────────────────────────────────────────────────────────────────────────────
//  DockPanel - docking layout system
//
//  Usage:
//    auto* dock = stage->createChild<DockPanel>();
//    dock->setStretch(1);
//    dock->addPanel("Scene",      sceneWidget);
//    dock->addPanel("Properties", propWidget);
//    dock->addPanel("Console",    consoleWidget);
//    dock->splitOff("Properties", DockSide::Right,  0.28f);
//    dock->splitOff("Console",    DockSide::Bottom,  0.30f);
//
//  At runtime the user can:
//     Click a tab to bring that panel to the front
//     Drag a tab along its bar to change its place
//     Drag a tab and drop it on another panel to merge or split
//     Drag the splitter handles to resize panels
// ─────────────────────────────────────────────────────────────────────────────
class DockPanel : public Widget
{
public:
    IG_WIDGET_CLASS(DockPanel, Widget);

    DockPanel() = default;
    ~DockPanel() override;

    /// @brief Add a widget as a named panel tab.
    void addPanel(const String& name, Widget* content);

    /// @brief Add a panel that a saved layout names by id, not by the name it shows.
    void addPanel(const String& name, Widget* content, const String& id);
    /// @brief The id a saved layout uses for the panel shown as name (the name itself unless set).
    String panelId(const String& name) const;
    /// @brief Change the id of a panel (false if the panel is unknown or another one has the id).
    bool setPanelId(const String& name, const String& id);
    /// @brief Change what the panel shows (a translation, a new title). Its id and its place stay.
    ///        False if the panel is unknown or another one has newName.
    bool renamePanel(const String& name, const String& newName);

    /// @brief Create and add a typed panel.
    template<typename T, typename... Args>
    T* addPanel(const String& name, Args&&... args)
    {
        auto* w = new T(std::forward<Args>(args)...);
        addPanel(name, w);
        return w;
    }

    /// @brief The icon on the tab of a panel, before its name (IconId::None takes it away). In a bar too narrow for its tabs the
    ///        ones with an icon, but for the current one, show it alone, and their name as a tooltip. False if the panel is unknown.
    bool setPanelIcon(const String& name, IconId icon);
    IconId panelIcon(const String& name) const;

    /// @brief Split a panel off to a given side with ratio.
    void splitOff(const String& tabName, DockSide side, float ratio = 0.5f);
    // A named tab identifies the nearest split whose outer pane contains it.
    void setCollapsible(const String& name, bool enabled);
    bool isCollapsible(const String& name) const;
    void setCollapsed(const String& name, bool collapsed);
    bool isCollapsed(const String& name) const;

    // The index is 0 for the split's left or top pane and 1 for its right or bottom pane.
    Signal<int, bool> collapsedChanged;

    /// @brief Close and remove a panel by name.
    void closePanel(const String& name);
    /// @brief Bring a panel to front in its tab group. A hidden panel comes back first, into the
    ///        first leaf.
    void showPanel(const String& name);
    /// @brief Take a panel out of the arrangement without deleting its content: the widget stays
    ///        alive and hidden, and showPanel() or restoreLayout() puts it back.
    void hidePanel(const String& name);
    /// @brief True when the panel was taken out by hidePanel() (or by a close with closeHides).
    bool isPanelHidden(const String& name) const;
    /// @brief True when the panel is in the arrangement (not hidden, not closed).
    bool hasPanel(const String& name) const;
    struct TabView
    {
        String name;
        bool current = false;
        bool placed = false; // false: not in sight (or not painted yet), rect is empty
        Rect rect = {};      // window coordinates
    };
    /// @brief The tabs of the arrangement, leaf by leaf, where they were last painted.
    void tabViews(ct::Vector<TabView>& out) const;
    /// @brief With true the close cross of a tab hides the panel (hidePanel) instead of deleting
    ///        it; panelClosed is emitted either way. Default false.
    void setCloseHides(bool on)
    {
        closeHides_ = on;
    }
    /// @brief Move a panel tab into the same leaf as another named panel.
    void moveTabToLeaf(const String& sourceName, const String& targetName);

    /// @brief The split tree, the tab arrangement and the hidden panels as one line of text, by panel id.
    String saveLayout() const;
    /// @brief Rebuild the arrangement from saveLayout() text. Panels the text does
    ///        not name go to the first leaf and unknown ids are skipped. The panels the
    ///        text lists as hidden are hidden again; older text, which has no list,
    ///        brings every unnamed panel back. Returns false, keeping the current
    ///        layout, when the text does not parse.
    bool restoreLayout(const String& text);

    /// @brief Name this panel's layout is remembered under, so that
    ///        WidgetApp::setWindowStatePath and its state file can restore it
    ///        on the next run. Empty - the default - means the panel is never
    ///        remembered.
    void setSettingsKey(const String& key)
    {
        settingsKey_ = key;
    }
    /// @brief Get the settings key (empty when the panel is not remembered).
    const String& settingsKey() const
    {
        return settingsKey_;
    }

    /// @brief True once the state file has given this panel its layout (or was
    ///        asked for one and had none). The file is applied to a panel once,
    ///        so a stage built later cannot reset an arrangement the user has
    ///        changed since.
    bool settingsApplied() const
    {
        return settingsApplied_;
    }
    /// @brief Mark the panel as having taken its layout from the state file.
    void setSettingsApplied(bool applied)
    {
        settingsApplied_ = applied;
    }

    /// @brief Set the tab bar height.
    void setTabBarHeight(float h)
    {
        tabBarH_ = h;
        markDirty();
    }
    /// @brief Get the tab bar height.
    float tabBarHeight() const
    {
        return tabBarH_;
    }

    /// @brief Set the splitter handle thickness.
    void setHandleSize(float s)
    {
        if (handleW_ == s) return;
        handleW_ = s;
        invalidateLayout();
    }
    /// @brief Get the splitter handle thickness.
    float handleSize() const
    {
        return handleW_;
    }

    /// @brief Emitted when a panel tab is activated.
    Signal<String> panelActivated;
    /// @brief Emitted when a panel is closed.
    Signal<String> panelClosed;
    /// @brief Emitted on a right click on a tab (its name); menuX/menuY give the click position.
    Signal<String> tabMenuRequested;
    float menuX() const
    {
        return menuX_;
    }
    float menuY() const
    {
        return menuY_;
    }

    // ── Widget overrides ──────────────────────────────────────────────────
    void layout() override;
    bool childShown(const Widget* child) const override { return child->isVisible(); }
    Vec2f sizeHint() const override
    {
        return { 200, 200 };
    }
    void paint(PaintContext& ctx) override;
    void onMousePress(MouseEvent& e) override;
    void onMouseRelease(MouseEvent& e) override;
    void onMouseMove(MouseEvent& e) override;
    void onMouseLeave() override;
    void onMouseScroll(MouseEvent& e) override;

private:
    class SplitFocus;
    friend class WidgetSerializer;
    bool isSplitterFocus(const Widget* widget) const;
    DockNode::Tab* findAnyTab(const String& name);
    bool idInUse(const String& id, const DockNode::Tab* except) const;
    void splitKey(DockNode* node, KeyEvent& e);
    DockNode* root_ = nullptr;
    ct::Vector<DockNode::Tab> hidden_;
    bool closeHides_ = false;
    float tabBarH_ = 26.0f;
    float handleW_ = 5.0f;
    String settingsKey_;           // name the layout is remembered under ("" = never)
    bool settingsApplied_ = false; // took its layout from the state file

    // ── Tab drag state ─────────────────────────────────────────────────────
    struct DragState
    {
        bool active = false;
        DockNode* srcNode = nullptr;
        int srcIdx = 0;
        float startX = 0, startY = 0;
        float curX = 0, curY = 0;
    } drag_;

    // ── Drop target ────────────────────────────────────────────────────────
    DockNode* dropNode_ = nullptr;
    DockSide dropZone_ = DockSide::Center;
    bool dropValid_ = false;

    // ── Splitter drag ──────────────────────────────────────────────────────
    struct SplitDrag
    {
        bool active = false;
        DockNode* node = nullptr;
        float restoreRatio = 0.0f;
        ig::detail::SplitterGesture gesture;
    } splitDrag_;

    DockNode* hoveredSplit_ = nullptr;
    ig::detail::SplitterPart hoverSplitPart_ = ig::detail::SplitterPart::None;
    DockNode* hoverCloseNode_ = nullptr; // tab whose close button is under the mouse
    int hoverCloseIdx_ = -1;
    DockNode* hoverList_ = nullptr; // the bar whose list button is under the mouse
    bool ownTip_ = false;           // the tooltip is the name of a tab
    float menuX_ = 0, menuY_ = 0;

    // ── Internal helpers ───────────────────────────────────────────────────
    void ensureRoot();
    void freeNode(DockNode* n);

    void layoutNode(DockNode* node, const Rect& r);
    DockNode* collapseNode(DockNode* node, const String& name) const;
    void changeCollapsed(DockNode* node, bool collapsed, bool animate, bool fromDrag = false);
    ig::detail::SplitterHandle splitHandle(const DockNode* node, float ox, float oy) const;
    void updateSplitHover(float x, float y);

    void paintNode(DockNode* node, PaintContext& ctx);
    void paintTabBar(DockNode* leaf, const Rect& barR, PaintContext& ctx);
    void paintDraggedTab(PaintContext& ctx);
    void paintDropOverlay(PaintContext& ctx);

    Rect toScreen(const Rect& local) const;

    DockNode* hitLeaf(float sx, float sy) const;
    DockNode* hitLeafImpl(DockNode* n, float ox, float oy, float sx, float sy) const;
    int hitTab(DockNode* leaf, float ox, float oy, float sx, float sy) const;
    float tabsLeft(const DockNode* leaf, float ox) const;
    bool hitTabList(const DockNode* leaf, float ox, float oy, float sx, float sy) const;
    void measureTabs(DockNode* leaf, float barWidth, PaintContext& ctx);
    void openTabList(DockNode* leaf);
    void showTabTip(const String& tip);
    void reorderTab(int to, float x);
    int hitTabClose(DockNode* leaf, float ox, float oy, float sx, float sy) const;
    DockNode* hitSplitter(float sx, float sy) const;
    DockNode* hitSplitterImpl(DockNode* n, float ox, float oy, float sx, float sy) const;

    DockSide computeDropZone(DockNode* leaf, float ox, float oy, float sx, float sy) const;

    DockNode** findRef(DockNode* searchFrom, DockNode* target);
    // True when @p target is still in the tree that starts at @p node. Only
    // pointers are compared: @p target may already have been freed.
    static bool nodeInTree(const DockNode* node, const DockNode* target);
    // Forget a drag whose node (or drop target) is no longer in the tree.
    void dropStaleDrag();
    void performDrop();
    void pruneNode(DockNode*& slot);
};

} // namespace retained
} // namespace ig
