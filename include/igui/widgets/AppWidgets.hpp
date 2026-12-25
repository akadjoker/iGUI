#pragma once

#include "MenuWidgets.hpp"
#include "Signal.hpp"
#include "TextClip.hpp"
#include "Theme.hpp"
#include "Widget.hpp"
#include <ct/function.hpp>
#include <ct/vector.hpp>
#include <igui/widgets/String.hpp>

// ═════════════════════════════════════════════════════════════════════════════
//  Breadcrumbs — navigation path display
//
//  Usage:
//      auto* bc = parent->createChild<Breadcrumbs>();
//      bc->setPath({"Home", "Documents", "Project"});
//      bc->itemClicked.connect([](int index) { /* navigate */ });
// ═════════════════════════════════════════════════════════════════════════════

namespace ig
{
namespace retained
{
class Breadcrumbs : public Widget
{
public:
    IG_WIDGET_CLASS(Breadcrumbs, Widget);

    Breadcrumbs();

    /// @brief Set the path segments.
    void setPath(const ct::Vector<String>& segments);
    /// @brief Get the current path segments.
    const ct::Vector<String>& path() const
    {
        return segments_;
    }
    /// @brief Set the separator string (default ">").
    void setSeparator(const String& sep)
    {
        separator_ = sep;
        markDirty();
    }

    /// @brief Emitted when a segment is clicked (index).
    Signal<int> itemClicked;

    Vec2f sizeHint() const override;
    void paint(PaintContext& ctx) override;
    void onMousePress(MouseEvent& e) override;
    void onMouseMove(MouseEvent& e) override;
    void onMouseLeave() override;

private:
    ct::Vector<String> segments_;
    String separator_ = ">";
    int hoveredIndex_ = -1;

    // Cached segment positions (rebuilt in paint)
    struct SegmentRect
    {
        float x, w;
    };
    mutable ct::Vector<SegmentRect> segRects_;

    int hitTestSegment(float localX, float localY) const;
    mutable HintMemo hint_;
};

// ═════════════════════════════════════════════════════════════════════════════
//  SearchBar — text input with search icon and clear button
//
//  Usage:
//      auto* sb = parent->createChild<SearchBar>();
//      sb->setPlaceholder("Search...");
//      sb->onSearch.connect([](const String& q) { /* filter */ });
// ═════════════════════════════════════════════════════════════════════════════

class SearchBar : public Widget, public LineClipTarget
{
public:
    IG_WIDGET_CLASS(SearchBar, Widget);

    SearchBar();

    /// @brief Set the placeholder text.
    void setPlaceholder(const String& p)
    {
        placeholder_ = p;
        markDirty();
    }
    /// @brief Get the placeholder text.
    const String& placeholder() const
    {
        return placeholder_;
    }
    /// @brief Set the current query text.
    void setText(const String& t);
    /// @brief Get the current query text.
    const String& text() const
    {
        return text_;
    }
    /// @brief Clear the search text.
    void clear();

    /// @brief Emitted when the text changes.
    Signal<const String&> onTextChanged;
    /// @brief Emitted when Enter is pressed.
    Signal<const String&> onSearch;

    Vec2f sizeHint() const override;
    void paint(PaintContext& ctx) override;
    void onMousePress(MouseEvent& e) override;
    void onKeyPress(KeyEvent& e) override;
    void onTextInput(KeyEvent& e) override;
    bool wantsTextInput() const override { return true; }

    // The clipboard and the right click menu (TextClip.hpp): the field has no selection, so Copy, Cut and Delete work on the whole text.
    bool ownsContextMenu() const override
    {
        return true;
    }
    Widget* clipWidget() override
    {
        return this;
    }
    bool clipEditable() const override
    {
        return true;
    }
    void clipPlaceCursor(const MouseEvent& e) override;

protected:
    const String& clipLine() const override
    {
        return text_;
    }
    String& clipLineRef() override
    {
        return text_;
    }
    int clipCursor() const override
    {
        return cursorPos_;
    }
    void clipSetCursor(int offset) override
    {
        cursorPos_ = offset;
    }
    void clipChanged() override;

private:
    String text_;
    String placeholder_ = "Search...";
    int cursorPos_ = 0;
    float blinkTimer_ = 0;
    double blinkClock_ = -1.0; // (see TextInput)
    float scrollX_ = 0;

    float iconW() const;     // search icon area width
    float clearBtnW() const; // clear button area width
    float textAreaX() const; // start of text area
    float textAreaW() const; // width of text area
};

// ═════════════════════════════════════════════════════════════════════════════
//  SplitButton — button with a dropdown arrow for secondary actions
//
//  Usage:
//      auto* sb = parent->createChild<SplitButton>("Save");
//      sb->addAction("Save As...", [](){ ... });
//      sb->addAction("Save All",  [](){ ... });
//      sb->clicked.connect([](){ /* primary save */ });
// ═════════════════════════════════════════════════════════════════════════════

class SplitButton : public Widget
{
public:
    IG_WIDGET_CLASS(SplitButton, Widget);

    explicit SplitButton(const String& text = "Action");
    ~SplitButton() override;

    /// @brief Set the primary button text.
    void setText(const String& t)
    {
        if (text_ == t) return;
        text_ = t;
        markDirty();
        invalidateLayoutIfHintChanged(hint_);
    }
    /// @brief Get the primary button text.
    const String& text() const
    {
        return text_;
    }

    /// @brief Add a dropdown action with text and callback.
    void addAction(const String& text, ct::Function<void()> cb);
    /// @brief Add a separator to the dropdown.
    void addSeparator();

    Vec2f sizeHint() const override;
    void paint(PaintContext& ctx) override;
    void onMousePress(MouseEvent& e) override;
    void onMouseMove(MouseEvent& e) override;
    void onMouseLeave() override;

private:
    String text_;
    Menu* dropMenu_ = nullptr;
    bool hoverMain_ = false;
    bool hoverDrop_ = false;
    ElideMemo textMemo_; // what paint worked out for a text wider than the main button (cut to its room)

    float dropArrowW() const; // width of the arrow area
    mutable HintMemo hint_;
};

// ═════════════════════════════════════════════════════════════════════════════
//  ContextMenuBuilder — declarative right-click menu builder
//
//  Usage:
//      ContextMenuBuilder::build(widget, {
//          {"Cut",   [](){ ... }, "Ctrl+X"},
//          {"Copy",  [](){ ... }, "Ctrl+C"},
//          {"-"},  // separator
//          {"Paste", [](){ ... }, "Ctrl+V"},
//      });
// ═════════════════════════════════════════════════════════════════════════════

struct ContextMenuItem
{
    String text; // empty or "-" = separator
    ct::Function<void()> callback;
    String shortcut;
    bool enabled = true;
    bool checkable = false;
    bool checked = false;
};

class ContextMenuBuilder
{
public:
    /// @brief Build and attach a context menu to a widget.
    static Menu* build(Widget* target, const ct::Vector<ContextMenuItem>& items);
};

// ═════════════════════════════════════════════════════════════════════════════
//  Outliner — scene tree widget (extends TreeView with visibility/lock toggles)
//
//  Usage:
//      auto* ol = parent->createChild<Outliner>();
//      auto* root = ol->addRoot("Scene");
//      auto* cam  = root->addChild("Camera");
//      auto* mesh = root->addChild("Cube");
//      ol->setNodeVisible(mesh, false);
//      ol->visibilityChanged.connect([](TreeNode* n, bool visible) { ... });
// ═════════════════════════════════════════════════════════════════════════════

class TreeNode;
class TreeView;

class Outliner : public Widget
{
public:
    IG_WIDGET_CLASS(Outliner, Widget);

    Outliner();
    ~Outliner() override;

    /// @brief Add a root node.
    TreeNode* addRoot(const String& text);
    /// @brief Clear all nodes.
    void clear();

    /// @brief Set node visibility toggle state.
    void setNodeVisible(TreeNode* node, bool vis);
    /// @brief Check if a node is visible.
    bool isNodeVisible(TreeNode* node) const;
    /// @brief Set node lock state.
    void setNodeLocked(TreeNode* node, bool locked);
    /// @brief Check if a node is locked.
    bool isNodeLocked(TreeNode* node) const;

    /// @brief Get the selected node.
    TreeNode* selectedNode() const;
    /// @brief Select one node, or none with null. No signal.
    void setSelectedNode(TreeNode* node);
    /// @brief Open the parents of the node and scroll to its row.
    void revealNode(TreeNode* node);

    /// @brief Let Ctrl and Shift clicks, Shift with the keys and Ctrl+A select several nodes; Escape selects none (off by default).
    void setMultiSelect(bool on);
    bool multiSelect() const
    {
        return multiSelect_;
    }
    /// @brief Whether the node is the selected one or one of those added to it.
    bool isNodeSelected(const TreeNode* node) const;
    /// @brief The selected node first, then the others in the order of the tree.
    void selectedNodes(ct::Vector<TreeNode*>& out) const;
    /// @brief Select these nodes (only the first without multi selection). No signal.
    void setSelectedNodes(const ct::Vector<TreeNode*>& nodes);
    /// @brief Emitted when the nodes selected besides selectedNode() change by the mouse or the keys.
    Signal<> selectionSetChanged;

    /// @brief Show only the nodes whose text holds this (any case), with their parents. Empty shows all.
    void setFilter(const String& text);
    const String& filter() const
    {
        return filter_;
    }
    /// @brief How many nodes the filter found.
    int filterMatchCount();

    /// @brief Let F2 name a node in its row (off by default).
    void setRenameEnabled(bool on)
    {
        renameEnabled_ = on;
    }
    bool renameEnabled() const
    {
        return renameEnabled_;
    }
    /// @brief Open the name field of a node that has a row. False when it cannot.
    bool beginRename(TreeNode* node);
    void cancelRename();
    bool isRenaming() const
    {
        return renaming_ != nullptr;
    }
    TreeNode* renamingNode() const
    {
        return renaming_;
    }
    /// @brief Emitted after a node was renamed in place, with the text it had.
    Signal<TreeNode*, const String&> nodeRenamed;

    /// @brief Emitted on a right press, after selecting the node it hit (null over empty space), with window coordinates.
    Signal<TreeNode*, float, float> nodeContextMenu;

    /// @brief Emitted when selection changes.
    Signal<TreeNode*> selectionChanged;
    /// @brief Emitted when visibility is toggled.
    Signal<TreeNode*, bool> visibilityChanged;
    /// @brief Emitted when lock is toggled.
    Signal<TreeNode*, bool> lockChanged;
    /// @brief Emitted when a row is double-clicked.
    Signal<TreeNode*> nodeActivated;

    /// @brief Where a dragged node lands relative to the row under the pointer.
    enum class DropZone
    {
        Before,
        Inside,
        After
    };

    /// @brief Let rows be dragged onto other rows (off by default).
    void setDragEnabled(bool enabled)
    {
        dragEnabled_ = enabled;
    }
    bool dragEnabled() const
    {
        return dragEnabled_;
    }
    /// @brief Which nodes may be picked up. Unset allows all of them.
    void setDragFilter(ct::Function<bool(TreeNode*)> filter)
    {
        dragFilter_ = std::move(filter);
    }
    /// @brief Where a node may be dropped: dragged, target, zone. The target is null over the
    ///        empty area below the last row. Unset allows every spot.
    void setDropFilter(ct::Function<bool(TreeNode*, TreeNode*, DropZone)> filter)
    {
        dropFilter_ = std::move(filter);
    }
    /// @brief Emitted when a dragged node is released on a spot the drop filter allows.
    Signal<TreeNode*, TreeNode*, DropZone> nodeDropped;

    void layout() override;
    void paint(PaintContext& ctx) override;
    void onMousePress(MouseEvent& e) override;
    void onMouseScroll(MouseEvent& e) override;
    void onMouseMove(MouseEvent& e) override;
    void onMouseLeave() override;
    void onMouseRelease(MouseEvent& e) override;
    void onKeyPress(KeyEvent& e) override;

    bool isDragSource() const override;
    DragPayload onDragBegin() override;
    void onDragEnd(bool accepted) override;
    bool acceptsDrop(const DragPayload& p) override;
    void onDropReceive(const DragPayload& p) override;

private:
    friend class TreeNode;
    struct FlatRow
    {
        TreeNode* node;
        int depth;
        bool open; // its children are shown
    };
    struct DropSpot
    {
        int row = -1;
        DropZone zone = DropZone::Inside;
        TreeNode* target = nullptr;
        bool valid = false;
    };

    DropSpot dropSpotAt(float localY);

    void rebuildFlat();
    void flattenNode(TreeNode* n, int depth);
    bool flattenMatches(TreeNode* n, int depth);
    float maxScroll() const;
    int rowOf(const TreeNode* n) const;
    void scrollToRow(int row);
    void forgetNode(TreeNode* n);
    void reportLostSelection();
    void nodeTextChanged();
    bool selectRows(int from, int to);
    void pressSelect(MouseEvent& e, int row, TreeNode* pressed);
    void moveSelection(TreeNode* node);
    bool emitSelection(TreeNode* was, bool setChanged); // true when the outliner was taken out of the tree

    class RenameInput;
    void finishRename(bool keep, bool refocus);
    void placeRename();
    void refocusAfterRename();
    int hitTestRow(float localY) const;

    ct::Vector<TreeNode*> roots_;
    ct::Vector<FlatRow> flatRows_;
    TreeNode* selected_ = nullptr;
    ct::HashMap<TreeNode*, bool> extra_; // selected besides selected_
    bool multiSelect_ = false;
    bool selectionLost_ = false;
    bool tearingDown_ = false; // the outliner itself is deleting the nodes
    TreeNode* lead_ = nullptr; // the end of the rows taken with Shift that moves
    bool reducePending_ = false; // a press on a selected row: the release selects only it, unless it was a drag
    float pressX_ = 0, pressY_ = 0;
    String filter_;
    int matches_ = 0;
    bool renameEnabled_ = false;
    TreeNode* renaming_ = nullptr;
    RenameInput* renameInput_ = nullptr;
    unsigned int revisionSeen_ = 0;
    float scrollOffset_ = 0;
    float rowHeight_ = 22.0f;
    float indent_ = 16.0f;
    bool flatDirty_ = true;
    int hoveredRow_ = -1;
    float hoverX_ = 0;

    bool dragEnabled_ = false;
    ct::Function<bool(TreeNode*)> dragFilter_;
    ct::Function<bool(TreeNode*, TreeNode*, DropZone)> dropFilter_;
    TreeNode* dragCandidate_ = nullptr;
    TreeNode* dragNode_ = nullptr;
    DropSpot dropSpot_;

    // Per-node states (keyed by pointer)
    ct::HashMap<TreeNode*, bool> visMap_;
    ct::HashMap<TreeNode*, bool> lockMap_;

    // Icon column positions
    float eyeColX() const;
    float lockColX() const;
    float textColX(int depth) const;
};

// ═════════════════════════════════════════════════════════════════════════════
//  RichText — simple markdown-subset renderer (read-only)
//
//  Supports: **bold**, *italic*, `code`, # headings, - lists, [links](url)
//
//  Usage:
//      auto* rt = parent->createChild<RichText>();
//      rt->setMarkdown("# Title\n\nSome **bold** text.");
// ═════════════════════════════════════════════════════════════════════════════

class RichText : public Widget, public TextClipTarget
{
public:
    IG_WIDGET_CLASS(RichText, Widget);

    RichText();

    /// @brief Set content from a markdown string.
    void setMarkdown(const String& md);
    /// @brief Get the raw markdown string.
    const String& markdown() const
    {
        return rawMd_;
    }

    /// @brief On (the default): the widget scrolls its own content when it is shorter than it. Off: it never scrolls, the wheel goes to
    ///        the parent, and sizeHint() is the height of the whole content at the width the widget has, so it grows with its text inside
    ///        a card of a ScrollView.
    void setScrollable(bool on);
    bool scrollable() const
    {
        return scrollable_;
    }
    /// @brief On (the default): a drag selects text, a double click a word, Ctrl+C and the right button copy it.
    void setSelectable(bool on);

    /// @brief Some text is selected.
    bool hasSelection() const;
    /// @brief The selection as markdown, the way it was written (the marks of bold, italic, code and links inside it stay).
    String selectedText() const;
    void selectAll();
    void clearSelection();

    /// @brief Emitted when a link is clicked.
    Signal<const String&> linkClicked;

    Vec2f sizeHint() const override;
    void paint(PaintContext& ctx) override;
    void onMousePress(MouseEvent& e) override;
    void onMouseMove(MouseEvent& e) override;
    void onMouseRelease(MouseEvent& e) override;
    void onMouseLeave() override;
    void onMouseScroll(MouseEvent& e) override;
    void onKeyPress(KeyEvent& e) override;

    // TextClipTarget: read only, the selection can be copied
    Widget* clipWidget() override
    {
        return this;
    }
    bool clipHasSelection() const override
    {
        return hasSelection();
    }
    bool clipHasText() const override
    {
        return !blocks_.empty();
    }
    bool clipEditable() const override
    {
        return false;
    }
    bool clipOneLine() const override
    {
        return false;
    }
    String clipSelection() const override
    {
        return selectedText();
    }
    void clipReplaceSelection(const String&) override
    {
    }
    void clipSelectAll() override
    {
        selectAll();
    }
    void clipPlaceCursor(const MouseEvent& e) override;
    bool clipPointInSelection(const MouseEvent& e) const override;

private:
    enum class SpanStyle
    {
        Normal,
        Bold,
        Italic,
        Code,
        Link
    };
    struct Span
    {
        String text;
        SpanStyle style = SpanStyle::Normal;
        String url;  // for Link spans
        size_t src = 0; // where this text starts in rawMd_
    };

    enum class BlockType
    {
        Paragraph,
        Heading1,
        Heading2,
        Heading3,
        ListItem,
        CodeBlock
    };
    struct Block
    {
        BlockType type = BlockType::Paragraph;
        ct::Vector<Span> spans;
        size_t srcBegin = 0, srcEnd = 0; // the lines of the block in rawMd_ (a code block: from fence to fence)
    };

    // A place in the text: the character `ch` (a byte offset) of span `span` of block `block`.
    struct Pos
    {
        int block = 0, span = 0, ch = 0;
        bool operator==(const Pos& o) const
        {
            return block == o.block && span == o.span && ch == o.ch;
        }
        bool operator<(const Pos& o) const
        {
            if (block != o.block) return block < o.block;
            if (span != o.span) return span < o.span;
            return ch < o.ch;
        }
    };

    // The layout at one width: lines of pieces, each piece a run of one span on one line.
    struct Piece
    {
        int block, span, c0, c1;
        float x, w; // from the left of the content
    };
    struct Line
    {
        float y, h; // from the top of the content
        int block;
        float indent;
        ct::Vector<Piece> pieces;
    };
    struct BlockLay
    {
        float y = 0, h = 0, contentW = 0, scrollX = 0;
        int firstLine = 0, lastLine = 0; // [first, last)
    };

    void parse();
    void fixSources(Block& b, size_t from);
    void ensureLayout(float width) const;
    float contentHeight() const;
    float lineHeightOf(const Block& b) const;
    float scaleOf(const Block& b) const;
    float textW(const String& s, size_t c0, size_t c1, float scale) const;
    Pos posAt(float lx, float ly) const;
    void selectionRange(Pos& lo, Pos& hi) const;
    float xOf(const Line& ln, int pieceIndex, int ch) const;
    size_t srcOf(Pos p, bool end) const;
    void selectWordAt(Pos p);
    float viewWidth() const;
    float maxScrollY() const;

    String rawMd_;
    ct::Vector<Block> blocks_;
    float scrollY_ = 0;
    int hoveredLink_ = -1;
    bool scrollable_ = true;
    bool selectable_ = true;
    bool dragging_ = false;
    Pos anchor_, caret_;
    bool hasSel_ = false;

    mutable ct::Vector<Line> lines_;
    mutable ct::Vector<BlockLay> blockLay_;
    mutable float layoutW_ = -1.0f, layoutFont_ = -1.0f;
    mutable bool layoutDirty_ = true;
    mutable float contentH_ = 0;
    mutable HintMemo hint_;

    // Link hit rects (rebuilt on paint)
    struct LinkRect
    {
        float x, y, w, h;
        int block, span;
    };
    mutable ct::Vector<LinkRect> linkRects_;
    mutable String part_;
    mutable String measure_;
};

// ═════════════════════════════════════════════════════════════════════════════
//  Viewport3D — renders a TextureHandle (FBO color attachment) as a widget
//
//  The user renders their 3D scene to an FBO externally, then passes the
//  resulting color-attachment TextureHandle to this widget for display.
//  The widget handles mouse orbit/pan/zoom and emits camera change signals.
//
//  Usage:
//      auto* vp = parent->createChild<Viewport3D>();
//      vp->setTexture(fboColorTex, fboW, fboH);
//      vp->onOrbit.connect([](float yaw, float pitch) { ... });
//      vp->onPan.connect([](float dx, float dy) { ... });
//      vp->onZoom.connect([](float delta) { ... });
// ═════════════════════════════════════════════════════════════════════════════

class Viewport3D : public Widget
{
public:
    IG_WIDGET_CLASS(Viewport3D, Widget);

    Viewport3D();

    /// @brief Set the texture to display (FBO color attachment).
    void setTexture(ig::retained::TextureHandle tex, int w, int h);
    /// @brief Get the current texture handle.
    ig::retained::TextureHandle texture() const
    {
        return tex_;
    }

    /// @brief Show the texture upside down (for render targets whose first row is the bottom one).
    void setFlipY(bool flip)
    {
        flipY_ = flip;
    }
    /// @brief Whether the texture is shown upside down.
    bool flipY() const
    {
        return flipY_;
    }

    /// @brief Set orbit speed (degrees per pixel).
    void setOrbitSpeed(float s)
    {
        orbitSpeed_ = s;
    }
    /// @brief Set pan speed (units per pixel).
    void setPanSpeed(float s)
    {
        panSpeed_ = s;
    }
    /// @brief Set zoom speed (units per scroll tick).
    void setZoomSpeed(float s)
    {
        zoomSpeed_ = s;
    }

    /// @brief Get the current yaw angle (degrees).
    float yaw() const
    {
        return yaw_;
    }
    /// @brief Get the current pitch angle (degrees).
    float pitch() const
    {
        return pitch_;
    }

    /// @brief Set the camera angles programmatically.
    void setOrbit(float yaw, float pitch);

    /// @brief Emitted when orbit changes (yaw, pitch in degrees).
    Signal<float, float> onOrbit;
    /// @brief Emitted when pan changes (dx, dy in screen pixels).
    Signal<float, float> onPan;
    /// @brief Emitted when zoom changes (delta).
    Signal<float> onZoom;
    /// @brief Emitted when widget is resized (for FBO recreation).
    Signal<int, int> onResize;

    Vec2f sizeHint() const override;
    void paint(PaintContext& ctx) override;
    void onMousePress(MouseEvent& e) override;
    void onMouseRelease(MouseEvent& e) override;
    void onMouseMove(MouseEvent& e) override;
    void onMouseScroll(MouseEvent& e) override;

private:
    ig::retained::TextureHandle tex_ = {};
    int texW_ = 0, texH_ = 0;
    bool flipY_ = false;

    float orbitSpeed_ = 0.3f;
    float panSpeed_ = 1.0f;
    float zoomSpeed_ = 1.0f;

    float yaw_ = 0, pitch_ = 0;

    // Drag state
    enum class DragMode
    {
        None,
        Orbit,
        Pan
    };
    DragMode dragMode_ = DragMode::None;
    float dragStartX_ = 0, dragStartY_ = 0;
    float dragYaw_ = 0, dragPitch_ = 0;

    int lastW_ = 0, lastH_ = 0; // for resize detection
};

} // namespace retained
} // namespace ig
