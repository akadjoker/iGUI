#pragma once

#include "IconAtlas.hpp"
#include "Widget.hpp"

namespace ig
{
namespace retained
{
// ═════════════════════════════════════════════════════════════════════════════
//  AssetBrowser — thumbnail grid (or list) file/asset browser
//
//  No real filesystem I/O — items are added programmatically.
//  Thumbnails are colored rectangles + icon; real texture thumbnails
//  can be extended via TextureHandle.
//
//  Usage:
//    auto* ab = parent->createChild<AssetBrowser>();
//    ab->setPath("Assets/Textures");
//    ab->addItem({"sky.png",    AssetType::Image,  Color(80,140,200,255)});
//    ab->addItem({"models",     AssetType::Folder, Color(200,160,60,255)});
//    ab->onOpen.connect([](const AssetItem& it){ ... });
// ═════════════════════════════════════════════════════════════════════════════

enum class AssetType
{
    Folder,
    Image,
    Audio,
    Mesh,
    Script,
    Material,
    Scene,
    Generic
};

struct AssetItem
{
    String name;
    AssetType type = AssetType::Generic;
    Color thumbColor = Color(60, 64, 72, 255);
    bool selected = false;
};

class AssetBrowser : public Widget
{
public:
    IG_WIDGET_CLASS(AssetBrowser, Widget);

    AssetBrowser();

    /// @brief Add an asset item.
    void addItem(const AssetItem& item);
    /// @brief Remove all items.
    void clearItems();
    /// @brief Get the number of items.
    int itemCount() const
    {
        return static_cast<int>(items_.size());
    }

    /// @brief Set the displayed path.
    void setPath(const String& path)
    {
        path_ = path;
        markDirty();
    }
    /// @brief Get the current path.
    const String& path() const
    {
        return path_;
    }

    enum class ViewMode
    {
        Grid,
        List
    };
    /// @brief Set the view mode (Grid or List).
    void setViewMode(ViewMode m)
    {
        viewMode_ = m;
        markDirty();
    }
    /// @brief Get the current view mode.
    ViewMode viewMode() const
    {
        return viewMode_;
    }

    /// @brief Set the thumbnail cell size.
    void setThumbSize(float s)
    {
        thumbSize_ = max2(24.f, s);
        markDirty();
    }
    /// @brief Get the thumbnail cell size.
    float thumbSize() const
    {
        return thumbSize_;
    }

    /// @brief Emitted when an item is selected.
    Signal<AssetItem> onSelect;
    /// @brief Emitted when an item is opened (double-click).
    Signal<AssetItem> onOpen;

    void paint(PaintContext& ctx) override;
    void onMousePress(MouseEvent& e) override;
    void onMouseScroll(MouseEvent& e) override;

private:
    ct::Vector<AssetItem> items_;
    String path_ = "/";
    ViewMode viewMode_ = ViewMode::Grid;
    float thumbSize_ = 64.f;
    float scrollY_ = 0.f;
    ElideMemo pathMemo_; // what paint worked out for the path (cut before the view buttons)
    int selected_ = -1;
    int lastClick_ = -1;
    float lastClickT_ = 0.f;
    float timeAcc_ = 0.f;

    IconId typeToIcon(AssetType t) const;
    Color typeToColor(AssetType t) const;
    int hitItem(float mx, float my) const;
    void itemsInSight(float top, float pitch, int cols, const Rect& view, int& first, int& end) const;

    struct GridLayout
    {
        int cols = 1;
        float cellW = 64, cellH = 80;
        float startX = 0, startY = 0;
        float totalH = 0;
    };
    GridLayout computeGrid(const Rect& b) const;
};

} // namespace retained
} // namespace ig
