#pragma once

#include "DirCache.hpp"
#include "IconAtlas.hpp"
#include "Signal.hpp"
#include "ViewWidgets.hpp"

namespace ig
{
namespace retained
{
class BoxLayout;
class ScrollView;
class Label;
class TextInput;
class Button;
class InputBox;

// ═════════════════════════════════════════════════════════════════════════════
//  FileDialog — cross-platform file/folder picker as a FloatWindow popup
//
//    auto* fd = app.addFloat<FileDialog>("Open File");
//    fd->setMode(FileDialog::Mode::Open);
//    fd->setFilter("*.cpp;*.hpp");
//    fd->accepted.connect([](const String& path) { ... });
//
//  Features:
//    - Open / Save / SelectFolder / OpenImage modes
//    - Breadcrumb navigation
//    - Sort by name / size / date
//    - Hidden files toggle
//    - Extension filter
//    - Bookmarks sidebar
//    - Detail / List / Icon views
//    - Image preview (via WidgetApp texture service)
//    - DirCache backend for fast browsing
// ═════════════════════════════════════════════════════════════════════════════

class FileDialog : public FloatWindow
{
public:
    IG_WIDGET_CLASS(FileDialog, FloatWindow);

    enum class Mode
    {
        Open,
        Save,
        SelectFolder,
        OpenImage
    };
    enum class ViewMode
    {
        Detail,
        List,
        Icon
    };

    explicit FileDialog(const String& title = "Open File");
    ~FileDialog() override;

    /// @brief Set the dialog mode (Open, Save, SelectFolder, OpenImage).
    void setMode(Mode m);
    /// @brief Get the dialog mode.
    Mode mode() const
    {
        return mode_;
    }

    /// @brief Set the file listing view mode.
    void setViewMode(ViewMode vm);
    /// @brief Get the view mode.
    ViewMode viewMode() const
    {
        return viewMode_;
    }

    /// @brief Navigate to a directory path.
    void setPath(const String& path);
    /// @brief Get the current directory path.
    const String& path() const
    {
        return currentPath_;
    }

    /// @brief Prefill the file name field (what Save proposes).
    void setFileName(const String& name);

    /// @brief Save mode: a name typed with no extension gets one when it is accepted: setDefaultExtension's, or else the first of the
    ///        filter's ("*.png;*.jpg" gives ".png"). On by default; a name that has an extension is left as it is. The overwrite
    ///        question is asked about the name with the extension.
    void setAppendExtension(bool on)
    {
        appendExtension_ = on;
    }
    bool appendExtension() const
    {
        return appendExtension_;
    }
    /// @brief The extension a Save appends to a name that has none (".png" or "png"); empty: the first of the filter's.
    void setDefaultExtension(const String& ext);

    /// @brief Opt in to remembering the folder: with an id the dialog starts in the folder that a dialog of the same id was last
    ///        accepted in (when it still exists), and remembers the one it is accepted in (the file's folder, or the folder
    ///        chosen in SelectFolder mode). The memory is the process's: lastFolder / setLastFolder let the application keep it in
    ///        its own settings. An empty id turns it off.
    void setRememberFolder(const String& id);
    const String& rememberFolderId() const
    {
        return rememberId_;
    }
    static String lastFolder(const String& id);
    static void setLastFolder(const String& id, const String& path);

    /// @brief Set extension filter (e.g. "*.cpp;*.hpp").
    void setFilter(const String& filter);
    /// @brief Get the extension filter.
    const String& filter() const
    {
        return filter_;
    }

    /// @brief Show or hide hidden files.
    void setShowHidden(bool show);
    /// @brief Check if hidden files are shown.
    bool showHidden() const
    {
        return showHidden_;
    }

    /// @brief Enable multi-file selection.
    void setMultiSelect(bool ms)
    {
        multiSelect_ = ms;
    }
    /// @brief Check if multi-select is enabled.
    bool multiSelect() const
    {
        return multiSelect_;
    }
    /// @brief Every highlighted file, for a handler of `accepted` with multi-select on; the
    ///        accepted path alone when nothing else is highlighted.
    ct::Vector<String> selectedPaths() const;

    /// @brief Add a sidebar bookmark entry.
    void addBookmark(const String& name, const String& path);

    /// @brief A row of the application's own widgets just above the file name (the options of a
    ///        Save: a check box, a number). Made on the first call and empty; put children in it
    ///        and read them back when `accepted` is emitted. The dialog gives it room: a window
    ///        that is not resized by the application grows by the height of the row.
    BoxLayout* extraRow();

    /// @brief Get the selected file/folder path.
    const String& selectedPath() const
    {
        return selectedPath_;
    }

    /// @brief Emitted when a file is accepted.
    Signal<String> accepted;
    /// @brief Emitted when the dialog is cancelled.
    Signal<> cancelled;

    // ── Widget overrides ─────────────────────────────────────────────────
    void layout() override;
    void paint(PaintContext& ctx) override;
    void onMousePress(MouseEvent& e) override;
    void onMouseMove(MouseEvent& e) override;
    void onMouseRelease(MouseEvent& e) override;
    void onMouseScroll(MouseEvent& e) override;
    void onKeyPress(KeyEvent& e) override;
    Widget* focusOnOpen() override;

private:
    Mode mode_ = Mode::Open;
    ViewMode viewMode_ = ViewMode::Detail;

    String currentPath_;
    String selectedPath_;
    String overwritePath_; // Save mode: the existing file the user was asked about
    bool appendExtension_ = true;
    String defaultExt_;
    String rememberId_;
    void rememberFolder();
    void forgetOverwriteQuestion();
    String filter_;
    bool showHidden_ = false;
    bool multiSelect_ = false;

    // Bookmarks
    struct Bookmark
    {
        String name;
        String path;
    };
    ct::Vector<Bookmark> bookmarks_;

    // Sort
    enum class SortField
    {
        Name,
        Size,
        Date
    };
    SortField sortField_ = SortField::Name;
    bool sortAscending_ = true;

    // Filter
    ct::Vector<String> filterExts_;
    void parseFilter();
    bool matchesFilter(const String& name) const;
    static bool isImageExt(const String& ext);

    // Directory listing (flat, sorted, filtered)
    struct FileEntry
    {
        String name;
        String path;
        uint64_t size = 0;
        time_t mtime = 0;
        IconId icon = IconId::None;
        bool isDir = false;
    };
    ct::Vector<FileEntry> entries_;
    DirCache dirCache_;

    void refreshDir();
    void sortEntries();
    void navigateTo(const String& path);

    // Selection
    int selectedIndex_ = -1;
    int hoveredIndex_ = -1;
    ct::Vector<bool> multiSel_; // parallel to entries_
    int lastClickIdx_ = -1;

    // Preview (image mode)
    ig::retained::TextureHandle previewTex_ = { 0 };
    int previewW_ = 0;
    int previewH_ = 0;
    String previewPath_;
    void loadPreview(const String& path);
    void clearPreview();

    // ── UI child widgets (not owned — children_ owns them) ──────────────
    BoxLayout* mainLayout_ = nullptr;
    BoxLayout* toolBar_ = nullptr;
    BoxLayout* breadcrumbBar_ = nullptr;
    BoxLayout* bodyLayout_ = nullptr;
    ScrollView* sidebarScroll_ = nullptr;
    BoxLayout* sidebarLayout_ = nullptr;
    BoxLayout* fileListLayout_ = nullptr;
    Widget* previewPanel_ = nullptr;
    BoxLayout* bottomBar_ = nullptr;
    BoxLayout* extraRow_ = nullptr;
    TextInput* fileNameInput_ = nullptr;
    Label* statusLabel_ = nullptr;
    // The "new folder" prompt, when one is open: it holds an accepted handler
    // that comes back into this dialog, so it is closed with it.
    InputBox* newFolderBox_ = nullptr;
    Button* okButton_ = nullptr;
    Button* cancelButton_ = nullptr;

    // Toolbar buttons render IconId through the active font.
    Button* btnViewDetail_ = nullptr;
    Button* btnViewList_ = nullptr;
    Button* btnViewGrid_ = nullptr;
    Button* btnHidden_ = nullptr;
    Button* btnNewFolder_ = nullptr;
    Button* btnUp_ = nullptr;
    void updateViewModeButtons();
    /// Asks for a name and creates that folder in the current one, then enters it.
    void newFolderPrompt();

    // File list state
    float scrollY_ = 0.f;
    float rowHeight_ = 22.f;
    float iconCellSize_ = 80.f;
    int resizingColumn_ = -1;
    float resizeStartX_ = 0.f;
    float resizeStartWidth_ = 0.f;

    // Deferred nav
    String pendingNav_;

    // Column widths (detail view)
    struct Column
    {
        const char* name;
        float width;
        SortField field;
    };
    static constexpr int kColCount = 3;
    Column columns_[kColCount] = {
        { "Name", 300, SortField::Name },
        { "Size", 90, SortField::Size },
        { "Date", 150, SortField::Date },
    };

    // Build
    void buildUI();
    void buildBreadcrumbs();
    void buildSidebar();

    // Paint helpers
    void paintFileArea(PaintContext& ctx, const Rect& area);
    void paintHeader(PaintContext& ctx, const Rect& area);
    void paintDetail(PaintContext& ctx, const Rect& area);
    void paintCompact(PaintContext& ctx, const Rect& area);
    void paintIcons(PaintContext& ctx, const Rect& area);
    void paintPreview(PaintContext& ctx, const Rect& area);

    // Hit test
    int hitIndex(float mx, float my, const Rect& area) const;

    // The selected entry into view, after a key
    void revealSelected();

    // Actions
    void onOk();
    void onCancel();

    // Icon mapping
    static IconId iconForExt(const String& ext);
};

} // namespace retained
} // namespace ig
