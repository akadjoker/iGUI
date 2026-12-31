#pragma once

#include "Signal.hpp"
#include "Widget.hpp"

// ═════════════════════════════════════════════════════════════════════════════
//  ImageWorkspace — a picture with zoom and pan that something is done on: the
//  wheel zooms at the pointer, the middle button drags the picture. The base of
//  TilePalette and SpriteSheetEditor, whose coordinates are the picture's pixels.
// ═════════════════════════════════════════════════════════════════════════════

namespace ig
{
namespace retained
{

/// A rectangle of whole pixels of a picture.
struct PixelRect
{
    int x = 0, y = 0, w = 0, h = 0;
    bool operator==(const PixelRect& o) const
    {
        return x == o.x && y == o.y && w == o.w && h == o.h;
    }
    bool contains(int px, int py) const
    {
        return px >= x && py >= y && px < x + w && py < y + h;
    }
};

class ImageWorkspace : public Widget
{
public:
    IG_WIDGET_CLASS(ImageWorkspace, Widget);

    ImageWorkspace();

    /// @brief The picture and its size in pixels; it is shown whole.
    void setTexture(TextureHandle texture, int width, int height);
    TextureHandle texture() const
    {
        return texture_;
    }
    int imageWidth() const
    {
        return imageW_;
    }
    int imageHeight() const
    {
        return imageH_;
    }

    /// @brief Screen units for each pixel of the picture (1/16 to 64).
    void setZoom(float zoom);
    float zoom() const
    {
        return zoom_;
    }
    /// @brief The same, with the pixel under a point of the window staying where it is.
    void zoomAt(float x, float y, float zoom);
    /// @brief Show the whole picture, as big as it goes, in the middle; again at each new size until the person moves it.
    void fitView();

    /// @brief Where a pixel of the picture is in the window, and which one is at a point of it.
    Vec2 toWindow(float px, float py) const;
    Vec2 toImage(float x, float y) const;

    Vec2f sizeHint() const override;
    void layout() override;
    void paint(PaintContext& ctx) override;
    void onMousePress(MouseEvent& e) override;
    void onMouseRelease(MouseEvent& e) override;
    void onMouseMove(MouseEvent& e) override;
    void onMouseScroll(MouseEvent& e) override;

protected:
    /// @brief What is drawn over the picture, clipped to the widget.
    virtual void paintOver(PaintContext&)
    {
    }
    virtual void pictureChanged()
    {
    }

private:
    void fit();
    void keepInSight();

    TextureHandle texture_;
    int imageW_ = 0, imageH_ = 0;
    float zoom_ = 1.0f;
    float panX_ = 0.0f, panY_ = 0.0f; // the corner of the picture, from that of the widget
    bool fitted_ = true;
    bool panning_ = false;
    float fitW_ = -1.0f, fitH_ = -1.0f; // the size fit() last worked for
};

// ═════════════════════════════════════════════════════════════════════════════
//  TilePalette — a tile set to paint a map with: a click takes a tile, a drag a
//  block of them
//
//      palette->setTexture(tex, 512, 512);
//      palette->setTileSize(32, 32);
//      palette->selectionChanged.connect([=] { map.setBrush(palette->selection()); });
//
//  Tiles are numbered by rows from 0. The arrows move the selection, with Shift
//  they stretch it.
// ═════════════════════════════════════════════════════════════════════════════

class TilePalette : public ImageWorkspace
{
public:
    IG_WIDGET_CLASS(TilePalette, ImageWorkspace);

    /// @brief The size of a tile, what is left between two of them and round them all, in pixels.
    void setTileSize(int w, int h, int spacing = 0, int margin = 0);
    int tileWidth() const
    {
        return tileW_;
    }
    int tileHeight() const
    {
        return tileH_;
    }
    int columns() const;
    int rows() const;
    int tileCount() const
    {
        return columns() * rows();
    }

    /// @brief The block taken, in tiles; w and h are 0 when none is.
    const PixelRect& selection() const
    {
        return selection_;
    }
    /// @brief Take a block (cut to the tiles there are); no signal.
    void setSelection(const PixelRect& tiles);
    void selectTile(int index);
    /// @brief The tile at a place of the block taken; -1 outside it.
    int tileInSelection(int column, int row) const;
    /// @brief The first tile taken, -1 when none is.
    int currentTile() const
    {
        return tileInSelection(0, 0);
    }

    /// @brief The tile at a point of the window, -1 when there is none.
    int tileAt(float x, float y) const;
    /// @brief The pixels of a tile in the picture; empty for a bad index.
    PixelRect tileRect(int index) const;

    void setShowGrid(bool on);
    bool showGrid() const
    {
        return showGrid_;
    }

    /// @brief The person took other tiles (told as the drag goes).
    Signal<> selectionChanged;
    /// @brief A double click on a tile.
    Signal<int> tileActivated;

    void onMousePress(MouseEvent& e) override;
    void onMouseRelease(MouseEvent& e) override;
    void onMouseMove(MouseEvent& e) override;
    void onMouseLeave() override;
    void onKeyPress(KeyEvent& e) override;

protected:
    void paintOver(PaintContext& ctx) override;
    void pictureChanged() override;

private:
    PixelRect cut(PixelRect tiles) const;
    void take(const PixelRect& tiles); // (emits)
    void takeTo(int column, int row);  // from the anchor (emits)
    void nearestTile(float x, float y, int& column, int& row) const;

    int tileW_ = 16, tileH_ = 16, spacing_ = 0, margin_ = 0;
    PixelRect selection_;
    int anchorX_ = 0, anchorY_ = 0, headX_ = 0, headY_ = 0;
    int hover_ = -1;
    bool dragging_ = false;
    bool showGrid_ = true;
};

// ═════════════════════════════════════════════════════════════════════════════
//  SpriteSheetEditor — the frames of a sprite sheet: cut it in a grid, or draw,
//  move and resize each frame; each has a pivot
//
//      sheet->setTexture(tex, 1024, 256);
//      sheet->sliceGrid(64, 64);
//      sheet->framesChanged.connect([=] { sprite.setFrames(sheet->frames()); });
//
//  A drag on the empty picture draws a frame, on a frame moves it, on an edge or
//  a corner of the frame taken resizes it, on its pivot moves the pivot. The
//  arrows move the frame by a pixel (ten with Shift), Delete takes it out,
//  Escape gives up what is being dragged. Frames never leave the picture.
// ═════════════════════════════════════════════════════════════════════════════

class SpriteSheetEditor : public ImageWorkspace
{
public:
    IG_WIDGET_CLASS(SpriteSheetEditor, ImageWorkspace);

    struct Frame
    {
        String name;
        PixelRect rect;
        float pivotX = 0.5f; // of the frame: 0 its left side, 1 its right
        float pivotY = 0.5f;
    };

    /// @brief Add a frame (cut to the picture); -1 when nothing of it is inside.
    int addFrame(const PixelRect& r, const String& name = "");
    void removeFrame(int index);
    void clearFrames();
    int frameCount() const
    {
        return static_cast<int>(frames_.size());
    }
    const ct::Vector<Frame>& frames() const
    {
        return frames_;
    }
    /// @brief A frame; an empty one for a bad index.
    const Frame& frame(int index) const;
    void setFrameRect(int index, const PixelRect& r);
    void setFramePivot(int index, float x, float y);
    void setFrameName(int index, const String& name);

    /// @brief Replace the frames by those of a grid, by rows; returns how many. Only whole cells are frames.
    int sliceGrid(int w, int h, int spacing = 0, int margin = 0);

    /// @brief The frame taken, -1 for none.
    void setCurrentFrame(int index);
    int currentFrame() const
    {
        return current_;
    }
    /// @brief The frame at a point of the window (the one taken first, then the last added), -1 for none.
    int frameAt(float x, float y) const;

    /// @brief What is dragged stops at multiples of this many pixels (1, the default: at any).
    void setSnap(int pixels);
    int snap() const
    {
        return snap_;
    }
    bool isDragging() const
    {
        return drag_ != Drag::None;
    }

    /// @brief The person changed the frames: once, at the end of a drag, or for a key.
    Signal<> framesChanged;
    /// @brief The person took another frame (-1: none).
    Signal<int> currentChanged;

    void onMousePress(MouseEvent& e) override;
    void onMouseRelease(MouseEvent& e) override;
    void onMouseMove(MouseEvent& e) override;
    void onKeyPress(KeyEvent& e) override;
    void onFocusLost() override;

protected:
    void paintOver(PaintContext& ctx) override;
    void pictureChanged() override;

private:
    enum class Drag
    {
        None,
        New,
        Move,
        Size,
        Pivot
    };
    PixelRect cut(PixelRect r) const;
    int snapped(float v) const;
    bool pivotAt(float x, float y) const;
    unsigned edgesAt(float x, float y) const; // of the frame taken: 1 left, 2 right, 4 top, 8 bottom
    void giveUp();

    ct::Vector<Frame> frames_;
    int current_ = -1;
    int snap_ = 1;
    Drag drag_ = Drag::None;
    unsigned edges_ = 0;
    Vec2 from_;    // the pixel the drag began at
    Frame before_; // the frame as it was then
    PixelRect made_; // the one being drawn
};

} // namespace retained
} // namespace ig
