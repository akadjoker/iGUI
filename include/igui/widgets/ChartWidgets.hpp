#pragma once

#include "Signal.hpp"
#include "Widget.hpp"
#include <ct/function.hpp>
#include <ct/vector.hpp>
#include <igui/widgets/String.hpp>

namespace ig
{
namespace retained
{
// ═════════════════════════════════════════════════════════════════════════════
//  GradientEditor - horizontal color gradient with draggable stops
// ═════════════════════════════════════════════════════════════════════════════

struct GradientStop
{
    float pos; // 0..1
    Color color;
};

class GradientEditor : public Widget
{
public:
    IG_WIDGET_CLASS(GradientEditor, Widget);

    GradientEditor();

    /// @brief Add a color stop at the given position.
    void addStop(float pos, const Color& color);
    /// @brief Remove a stop by index.
    void removeStop(int idx);
    /// @brief Set the color of a stop.
    void setStopColor(int idx, const Color& color);
    /// @brief Set the position of a stop (0..1).
    void setStopPos(int idx, float pos);
    /// @brief Remove all stops.
    void clearStops();

    /// @brief Get the list of gradient stops.
    const ct::Vector<GradientStop>& stops() const
    {
        return stops_;
    }
    /// @brief Get the number of stops.
    int stopCount() const
    {
        return static_cast<int>(stops_.size());
    }
    /// @brief Get the currently selected stop index.
    int selectedStop() const
    {
        return selected_;
    }

    /// @brief Sample the gradient color at position t (0..1).
    Color sample(float t) const;

    /// @brief Set the gradient bar height in pixels.
    void setBarHeight(float h)
    {
        barHeight_ = h;
        markDirty();
    }
    /// @brief Get the gradient bar height.
    float barHeight() const
    {
        return barHeight_;
    }
    /// @brief Set whether to show the alpha checkerboard.
    void setShowAlpha(bool s)
    {
        showAlpha_ = s;
        markDirty();
    }
    /// @brief Get whether alpha display is enabled.
    bool showAlpha() const
    {
        return showAlpha_;
    }

    /// @brief Emitted when any stop changes.
    Signal<const ct::Vector<GradientStop>&> onChanged;
    /// @brief Emitted when a stop is double-clicked for editing.
    Signal<int, Color> onEditStop;

    Vec2f sizeHint() const override
    {
        return { 200, 58 };
    }
    void paint(PaintContext& ctx) override;
    void onMousePress(MouseEvent& e) override;
    void onMouseRelease(MouseEvent& e) override;
    void onMouseMove(MouseEvent& e) override;

private:
    ct::Vector<GradientStop> stops_;
    int selected_ = -1;
    int dragging_ = -1;
    float dragOffX_ = 0;
    float barHeight_ = 24.0f;
    bool showAlpha_ = true;

    Rect barRect() const;
    Rect handleRect(int idx) const;
    int hitStop(float mx, float my) const;
    int insertStop(float pos, const Color& color); // its index
    int placeStop(int idx);                        // in order again; its index now
    void emit();
};

// ═════════════════════════════════════════════════════════════════════════════
//  HistogramWidget - Value distribution display
// ═════════════════════════════════════════════════════════════════════════════

class HistogramWidget : public Widget
{
public:
    IG_WIDGET_CLASS(HistogramWidget, Widget);

    HistogramWidget();

    /// @brief Set the raw data values and recompute bins.
    void setData(const ct::Vector<float>& values);
    /// @brief Set pre-computed bin values and range.
    void setBins(const ct::Vector<float>& bins, float rangeMin, float rangeMax);
    /// @brief Clear all data and bins.
    void clearData();
    /// @brief Set the number of bins.
    void setBinCount(int n);
    /// @brief Get the number of bins.
    int binCount() const
    {
        return binCount_;
    }

    /// @brief Set the value range.
    void setRange(float lo, float hi)
    {
        if (!(lo >= -3.0e38f && hi <= 3.0e38f)) return; // (not a number, or infinite: the range stays)
        rangeMin_ = lo;
        rangeMax_ = hi;
        recomputeBins();
        markDirty();
    }
    /// @brief Get the range minimum.
    float rangeMin() const
    {
        return rangeMin_;
    }
    /// @brief Get the range maximum.
    float rangeMax() const
    {
        return rangeMax_;
    }
    /// @brief Enable or disable automatic range detection.
    void setAutoRange(bool a)
    {
        autoRange_ = a;
    }

    /// @brief Set the bar color.
    void setBarColor(const Color& c)
    {
        barColor_ = c;
        markDirty();
    }
    /// @brief Get the current bar color.
    Color barColor() const
    {
        return barColor_;
    }

    /// @brief Set the chart title.
    void setTitle(const String& t)
    {
        title_ = t;
        markDirty();
    }
    /// @brief Set whether to show value labels on bars.
    void setShowValues(bool s)
    {
        showValues_ = s;
        markDirty();
    }
    /// @brief Set whether to show the mean line.
    void setShowMean(bool s)
    {
        showMean_ = s;
        markDirty();
    }
    /// @brief Enable logarithmic y-axis scale.
    void setLogScale(bool s)
    {
        logScale_ = s;
        markDirty();
    }

    /// @brief Get the computed mean of the data.
    float mean() const
    {
        return mean_;
    }
    /// @brief Get the computed standard deviation.
    float stddev() const
    {
        return stddev_;
    }

    Vec2f sizeHint() const override
    {
        return { 200, 120 };
    }
    void paint(PaintContext& ctx) override;

private:
    ct::Vector<float> rawData_;
    ct::Vector<float> bins_;

    int binCount_ = 32;
    float rangeMin_ = 0, rangeMax_ = 1;
    bool autoRange_ = true;
    bool logScale_ = false;
    bool showValues_ = false;
    bool showMean_ = true;
    float mean_ = 0;
    float stddev_ = 0;

    Color barColor_ = Color(100, 160, 230, 200);
    String title_;

    static constexpr float kPadL = 8.0f;
    static constexpr float kPadR = 8.0f;
    static constexpr float kPadT = 20.0f;
    static constexpr float kPadB = 20.0f;

    void recomputeBins();
    void computeStats();
};

// ═════════════════════════════════════════════════════════════════════════════
//  PlotWidget - Line / Bar / Scatter charts with pan + zoom
// ═════════════════════════════════════════════════════════════════════════════

enum class PlotType
{
    Line,
    Bar,
    Scatter
};

struct PlotSeries
{
    String name;
    Color color;
    PlotType type = PlotType::Line;
    bool visible = true;
    float lineWidth = 2.0f;
    ct::Vector<float> values;
};

class PlotWidget : public Widget
{
public:
    IG_WIDGET_CLASS(PlotWidget, Widget);

    PlotWidget();

    /// @brief Add a named data series and return its index.
    int addSeries(const String& name, const Color& color, PlotType type = PlotType::Line);
    /// @brief Remove a series by index.
    void removeSeries(int idx);
    /// @brief Remove all series.
    void clearSeries();

    /// @brief Append a data point to a series.
    void addPoint(int seriesIdx, float y);
    /// @brief Replace all points in a series.
    void setPoints(int seriesIdx, const ct::Vector<float>& ys);
    /// @brief Clear all points from a series.
    void clearPoints(int seriesIdx);

    /// @brief Get the number of series.
    int seriesCount() const
    {
        return static_cast<int>(series_.size());
    }
    /// @brief Get a series by index.
    const PlotSeries& series(int idx) const
    {
        return series_[idx];
    }
    /// @brief Set the visibility of a series.
    void setSeriesVisible(int idx, bool v)
    {
        series_[idx].visible = v;
        dataRangeKnown_ = false;
        markDirty();
    }

    /// @brief Set the chart title.
    void setTitle(const String& t)
    {
        title_ = t;
        markDirty();
    }
    /// @brief Set the x-axis label.
    void setXLabel(const String& l)
    {
        xLabel_ = l;
        markDirty();
    }
    /// @brief Set the y-axis label.
    void setYLabel(const String& l)
    {
        yLabel_ = l;
        markDirty();
    }

    /// @brief Set the y-axis range and disable auto range.
    void setYRange(float yMin, float yMax);
    /// @brief Enable or disable automatic y-axis range.
    void setAutoYRange(bool a)
    {
        autoY_ = a;
        userY_ = false;
        if (a) fixedY_ = false;
        markDirty();
    }
    /// @brief Set the maximum number of points per series.
    void setMaxPoints(int n)
    {
        maxPoints_ = n;
    }

    /// @brief Set whether to show grid lines.
    void setShowGrid(bool s)
    {
        showGrid_ = s;
        markDirty();
    }
    /// @brief Set whether to show the legend.
    void setShowLegend(bool s)
    {
        showLegend_ = s;
        markDirty();
    }

    /// @brief Reset the view to default pan/zoom.
    void resetView();

    Vec2f sizeHint() const override
    {
        return { 300, 180 };
    }
    void paint(PaintContext& ctx) override;
    void onMousePress(MouseEvent& e) override;
    void onMouseRelease(MouseEvent& e) override;
    void onMouseMove(MouseEvent& e) override;
    void onMouseScroll(MouseEvent& e) override;

private:
    ct::Vector<PlotSeries> series_;

    String title_;
    String xLabel_;
    String yLabel_;

    float yMin_ = 0, yMax_ = 1;
    bool fixedY_ = false; // setYRange: what resetView() goes back to
    bool userY_ = false;  // the automatic range is off because the view was panned or zoomed
    bool autoY_ = true;
    int maxPoints_ = 0;
    // The least and the greatest value of the visible series, kept until the data changes (computeAutoRange runs in every paint)
    bool dataRangeKnown_ = false;
    bool dataAny_ = false;
    float dataMin_ = 0, dataMax_ = 1;

    bool showGrid_ = true;
    bool showLegend_ = true;

    float viewXMin_ = 0, viewXMax_ = 100;
    float viewYMin_ = 0, viewYMax_ = 1;
    bool panning_ = false;
    float panStartX_ = 0, panStartY_ = 0;
    float panViewX0_ = 0, panViewY0_ = 0;

    Rect plotArea_ = {};

    void computeAutoRange();
    Rect plotArea(const Rect& b) const;
    float dataToScreenX(float x, const Rect& pa) const;
    float dataToScreenY(float y, const Rect& pa) const;
    float screenToDataX(float sx, const Rect& pa) const;
    float screenToDataY(float sy, const Rect& pa) const;
    void paintGrid(PaintContext& ctx, const Rect& pa);
    void paintSeries(PaintContext& ctx, const Rect& pa);
    void paintLegend(PaintContext& ctx, const Rect& b);
    void paintAxes(PaintContext& ctx, const Rect& b, const Rect& pa);
};

// ═════════════════════════════════════════════════════════════════════════════
//  CurveEditor - Bezier/Hermite animation curve editing
// ═════════════════════════════════════════════════════════════════════════════

enum class TangentMode
{
    Free,
    Aligned,
    Auto
};

struct CurveKey
{
    double time = 0; // double: the curves of a Timeline clip hold the media's own time
    float value = 0;
    float tanInX = -0.1f, tanInY = 0;
    float tanOutX = 0.1f, tanOutY = 0;
    TangentMode tangentMode = TangentMode::Auto;
    bool selected = false;
};

struct CurveData
{
    String name;
    Color color;
    ct::Vector<CurveKey> keys;
    bool visible = true;
};

/// @brief A key of a CurveEditor: the curve and the index of the key in it.
struct CurveKeyRef
{
    int curve;
    int key;
};

class CurveEditor : public Widget
{
public:
    IG_WIDGET_CLASS(CurveEditor, Widget);

    CurveEditor();

    /// @brief Add a named curve and return its id.
    int addCurve(const String& name, const Color& color);
    /// @brief Remove a curve by id.
    void removeCurve(int curveId);
    /// @brief Remove all curves.
    void clearCurves();

    /// @brief Get the number of curves.
    int curveCount() const
    {
        return static_cast<int>(curves_.size());
    }
    /// @brief Get a mutable reference to a curve.
    CurveData& curve(int id)
    {
        return curves_[id];
    }
    /// @brief Get a const reference to a curve.
    const CurveData& curve(int id) const
    {
        return curves_[id];
    }

    /// @brief Set the visibility of a curve.
    void setCurveVisible(int curveId, bool v)
    {
        curves_[curveId].visible = v;
        markDirty();
    }

    /// @brief Add a keyframe to a curve and return its index.
    int addKey(int curveId, float time, float value);
    /// @brief Remove a keyframe from a curve.
    void removeKey(int curveId, int keyIdx);
    /// @brief Set the time and value of a keyframe.
    void setKey(int curveId, int keyIdx, float time, float value);

    /// @brief Select several keys and edit them together. Default false: one key at most is selected, and no keys of the
    ///        keyboard are taken. Switching it off forgets the selection. With it on: a press on a key that is not
    ///        selected selects it alone, on a selected one keeps the set so that all of them are dragged (a click that
    ///        moves nothing leaves only that one); Ctrl toggles a key, Shift adds it. A left drag from an empty place
    ///        draws a box and selects the keys inside it (with Ctrl or Shift it adds them; such a click without a drag
    ///        does nothing). Dragging a selected key moves all of them by the same time and value (snap applies to the
    ///        pressed one); they stop together before an unselected neighbour and at the key limits. The editor takes
    ///        the focus and these keys: Delete or Backspace removes the selected keys, Ctrl+A selects all, the arrows
    ///        move them by the snap (1% of the view when it is 0), F fits the view, Escape puts a drag back, or else
    ///        clears the selection. Keys of hidden curves are never edited by the mouse or the keyboard.
    void setMultiSelect(bool on);
    bool multiSelect() const
    {
        return multi_;
    }
    /// @brief The selected keys, by curve then index (out is emptied first; empty without multiSelect).
    void selectedKeys(ct::Vector<CurveKeyRef>& out) const;
    /// @brief Select these keys and no others (bad refs are ignored; no signal; nothing without multiSelect).
    void setSelectedKeys(const ct::Vector<CurveKeyRef>& keys);
    /// @brief Select every key of the visible curves (no signal; nothing without multiSelect).
    void selectAllKeys();
    /// @brief Select nothing (no signal; nothing without multiSelect).
    void clearKeySelection();

    /// @brief Set the visible time and value range.
    void setViewRange(float minT, float maxT, float minV, float maxV);
    /// @brief Auto-fit the view to encompass all keys.
    void fitView();

    /// @brief Get the minimum visible time.
    float viewMinT() const
    {
        return viewMinT_;
    }
    /// @brief Get the maximum visible time.
    float viewMaxT() const
    {
        return viewMaxT_;
    }
    /// @brief Get the minimum visible value.
    float viewMinV() const
    {
        return viewMinV_;
    }
    /// @brief Get the maximum visible value.
    float viewMaxV() const
    {
        return viewMaxV_;
    }

    /// @brief Set the time snap grid interval (0 = off).
    void setSnapTime(float s)
    {
        snapTime_ = s;
    }
    /// @brief Set the value snap grid interval (0 = off).
    void setSnapValue(float s)
    {
        snapValue_ = s;
    }

    /// @brief Set the playhead position in time.
    void setPlayhead(float t)
    {
        playhead_ = t;
        markDirty();
    }
    /// @brief Get the current playhead position.
    float playhead() const
    {
        return playhead_;
    }
    /// @brief Set whether to show the playhead line.
    void setShowPlayhead(bool b)
    {
        showPlayhead_ = b;
    }

    /// @brief Evaluate a curve at the given time.
    float evaluate(int curveId, float time) const;
    /// @brief Evaluate a list of keys (sorted by time) without an editor: the same Hermite/Bezier
    /// curve.
    static float evaluateKeys(const ct::Vector<CurveKey>& keys, double time);
    /// @brief The tangents of a key from its neighbours (what the Auto mode does while editing).
    /// With monotone, the curve never goes beyond its points (no overshoot between them).
    static void autoTangentsAt(ct::Vector<CurveKey>& keys, int keyIdx, bool monotone = false);
    /// Use monotone tangents for the keys that are added or moved in this editor.
    void setMonotoneTangents(bool on)
    {
        monotone_ = on;
    }

    /// @brief Keep keys inside a time and value range while they are dragged or added (off by
    /// default).
    void setKeyLimits(float minT, float maxT, float minV, float maxV);
    /// @brief Double-click on empty space adds a key to the first curve, double-click on a key
    /// removes it.
    void setDoubleClickEdit(bool on)
    {
        doubleClickEdit_ = on;
    }

    /// @brief Set the background color.
    void setBgColor(const Color& c)
    {
        bgColor_ = c;
    }

    /// @brief Emitted when a key is moved (curve, key, time, value).
    Signal<int, int, float, float> onKeyChanged;
    /// @brief Emitted when a key is added (curve, key index).
    Signal<int, int> onKeyAdded;
    /// @brief Emitted when a key is removed (curve, key index).
    Signal<int, int> onKeyRemoved;
    /// @brief The mouse or the keys changed which keys are selected (multiSelect): once for a gesture, when it ends.
    ///        Not emitted by setSelectedKeys, selectAllKeys, clearKeySelection, removeKey or removeCurve.
    Signal<> keySelectionChanged;

    void paint(PaintContext& ctx) override;
    void onMousePress(MouseEvent& e) override;
    void onMouseRelease(MouseEvent& e) override;
    void onMouseMove(MouseEvent& e) override;
    void onMouseScroll(MouseEvent& e) override;
    void onKeyPress(KeyEvent& e) override;

private:
    ct::Vector<CurveData> curves_;
    ct::Vector<unsigned char> taken_; // scratch of paintKeys
    Color bgColor_ = Color(28, 30, 34, 255);

    float viewMinT_ = 0, viewMaxT_ = 2;
    float viewMinV_ = -1, viewMaxV_ = 2;

    bool dragging_ = false;
    bool panning_ = false;
    int dragCurve_ = -1;
    int dragKey_ = -1;
    bool dragTangent_ = false;
    bool dragTanIn_ = false;
    float dragStartX_ = 0, dragStartY_ = 0;
    float panStartMinT_ = 0, panStartMaxT_ = 0;
    float panStartMinV_ = 0, panStartMaxV_ = 0;

    float snapTime_ = 0;
    float snapValue_ = 0;
    bool limited_ = false;
    float limMinT_ = 0, limMaxT_ = 0, limMinV_ = 0, limMaxV_ = 0;
    bool doubleClickEdit_ = false;
    bool monotone_ = false;

    float playhead_ = 0;
    bool showPlayhead_ = true;

    // A key as it was; the list of the selection before a gesture uses the ref alone.
    struct KeyState
    {
        CurveKeyRef ref;
        CurveKey was;
    };
    bool multi_ = false;
    ct::Vector<KeyState> drag_;      // the keys a gesture or an arrow moves, by curve then index
    ct::Vector<KeyState> undo_;      // those and their neighbours, whose auto tangents change with them
    ct::Vector<KeyState> selBefore_; // the selected keys when the gesture began
    bool selGesture_ = false;        // the left button is down, with multiSelect
    bool reduce_ = false;            // a release without a move leaves only the pressed key selected
    bool boxPress_ = false;          // the left button went down on an empty place
    bool boxing_ = false;            // and the pointer has gone far enough for a box
    float pressX_ = 0, pressY_ = 0, boxX_ = 0, boxY_ = 0;

    bool keyExists(const CurveKeyRef& r) const;
    void listSelected(ct::Vector<KeyState>& out, bool visibleOnly) const;
    bool selectOnly(const ct::Vector<KeyState>& keys); // true when that changed the selection
    bool selectionDiffers() const;
    void collectMoved();
    bool moveGroup(double dt, float dv); // true when a handler deleted the editor
    void endSelectGesture();
    void cancelGesture();
    void deleteSelected();
    void paintSelectionBox(PaintContext& ctx, const Rect& b) const;
    // Calls f for the refs kept across changes of the keys; a false drops the entry.
    template<typename F>
    void eachRef(F f)
    {
        ct::Vector<KeyState>* lists[] = { &drag_, &undo_, &selBefore_ };
        for (ct::Vector<KeyState>* list: lists)
            for (size_t i = 0; i < list->size();)
                if (f((*list)[i].ref)) ++i;
                else
                    list->erase(list->begin() + i);
    }

    float timeToX(float t) const;
    float valueToY(float v) const;
    float xToTime(float x) const;
    float yToValue(float y) const;

    float snap(float val, float grid) const;
    void autoTangents(CurveData& c, int keyIdx);
    void endKeyDrag();
    float evalSegment(const CurveKey& k0, const CurveKey& k1, double t) const;

    struct HitResult
    {
        int curve = -1;
        int key = -1;
        bool tangent = false;
        bool tanIn = false;
    };
    HitResult hitTest(float mx, float my) const;
    void pressMulti(MouseEvent& e, const HitResult& hit);

    void paintGrid(PaintContext& ctx, const Rect& b);
    void paintCurves(PaintContext& ctx, const Rect& b);
    void paintKeys(PaintContext& ctx, const Rect& b);
    void paintPlayhead(PaintContext& ctx, const Rect& b);
};

} // namespace retained
} // namespace ig
