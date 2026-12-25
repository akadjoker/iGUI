#include "ChartWidgets.hpp"
#include "FitClip.hpp"
#include "GridSteps.hpp"
#include "Theme.hpp"
#include "WidgetApp.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <numeric>

namespace
{
// Font setup helper — call before any ctx.font.Print sequence
// Returns the ascender (offset from top to baseline)
inline float setupFont(PaintContext& ctx, const Color& color)
{
    auto& t = Theme::instance();
    ctx.font.SetFontSize(t.fontSize);
    ctx.font.SetBatch(&ctx.text);
    ctx.font.SetColor(color);
    return ctx.font.GetAscender();
}
// A title in the middle of the top of a chart, cut with dots when it is wider than the chart.
inline void paintTitle(PaintContext& ctx, const Rect& b, const String& title, const Color& color)
{
    const float asc = setupFont(ctx, color);
    const float room = Math::max2(0.0f, b.w - 8.0f);
    const float w = Math::min2(room, ctx.font.GetTextWidth(title.c_str()));
    ctx.printElided({ b.x + (b.w - w) * 0.5f, b.y, w + 0.5f, b.h }, title, b.y + 4 + asc, asc);
}
// Of the grid lines `px` pixels apart, every how many has a number, for numbers to be `room` pixels apart.
inline int labelEvery(float px, float room)
{
    int every = 1;
    for (const int next: { 2, 5, 10, 20, 50, 100 })
        if (px * static_cast<float>(every) < room) every = next;
    return every;
}
inline bool hasLabel(float value, float step, int every)
{
    return fabsf(remainderf(value, step * static_cast<float>(every))) < step * 0.5f;
}
inline float setupFont(PaintContext& ctx, const Color& color, float size)
{
    ctx.font.SetFontSize(size);
    ctx.font.SetBatch(&ctx.text);
    ctx.font.SetColor(color);
    return ctx.font.GetAscender();
}
} // namespace

// ═════════════════════════════════════════════════════════════════════════════
//  GradientEditor
// ═════════════════════════════════════════════════════════════════════════════

namespace
{
inline uint8_t lerpU8(uint8_t a, uint8_t b, float t)
{
    float r = a + (float(b) - float(a)) * t + 0.5f;
    return static_cast<uint8_t>(r < 0.f ? 0 : r > 255.f ? 255 : r);
}

static constexpr float kHandleH = 10.0f;
static constexpr float kHandleW = 8.0f;
static constexpr int kMinStops = 2;
} // namespace

GradientEditor::GradientEditor()
{
    stops_.push_back({ 0.0f, Color(0, 0, 0, 255) });
    stops_.push_back({ 1.0f, Color(255, 255, 255, 255) });
}

void GradientEditor::addStop(float pos, const Color& color)
{
    insertStop(pos, color);
    markDirty();
    emit();
}

int GradientEditor::insertStop(float pos, const Color& color)
{
    stops_.push_back({ pos > 0.0f ? Math::min2(pos, 1.0f) : 0.0f, color }); // (NaN is the start)
    return placeStop(static_cast<int>(stops_.size()) - 1);
}

void GradientEditor::removeStop(int idx)
{
    if ((int) stops_.size() <= kMinStops) return;
    if (idx < 0 || idx >= (int) stops_.size()) return;
    stops_.erase(stops_.begin() + idx);
    if (selected_ > idx || selected_ >= (int) stops_.size()) --selected_;
    if (dragging_ == idx) dragging_ = -1;
    else if (dragging_ > idx)
        --dragging_;
    markDirty();
    emit();
}

void GradientEditor::setStopColor(int idx, const Color& color)
{
    if (idx < 0 || idx >= (int) stops_.size()) return;
    stops_[idx].color = color;
    markDirty();
    emit();
}

void GradientEditor::setStopPos(int idx, float pos)
{
    if (idx < 0 || idx >= (int) stops_.size()) return;
    stops_[idx].pos = pos > 0.0f ? Math::min2(pos, 1.0f) : 0.0f;
    placeStop(idx);
    markDirty();
    emit();
}

void GradientEditor::clearStops()
{
    stops_.clear();
    selected_ = -1;
    dragging_ = -1;
    markDirty();
}

Color GradientEditor::sample(float t) const
{
    if (stops_.empty()) return Color(0, 0, 0, 255);
    if (stops_.size() == 1) return stops_[0].color;
    t = std::clamp(t, 0.0f, 1.0f);

    if (t <= stops_.front().pos) return stops_.front().color;
    if (t >= stops_.back().pos) return stops_.back().color;

    for (int i = 0; i < (int) stops_.size() - 1; ++i)
    {
        const auto& a = stops_[i];
        const auto& b = stops_[i + 1];
        if (t <= b.pos)
        {
            float span = b.pos - a.pos;
            float f = (span < 1e-6f) ? 0.0f : (t - a.pos) / span;
            f = std::clamp(f, 0.0f, 1.0f);
            return Color(lerpU8(a.color.r, b.color.r, f), lerpU8(a.color.g, b.color.g, f),
                    lerpU8(a.color.b, b.color.b, f), lerpU8(a.color.a, b.color.a, f));
        }
    }
    return stops_.back().color;
}

Rect GradientEditor::barRect() const
{
    const Rect b = absoluteRect();
    return { b.x + kHandleW, b.y + 2, b.w - kHandleW * 2, barHeight_ };
}

Rect GradientEditor::handleRect(int idx) const
{
    const Rect bar = barRect();
    float px = bar.x + stops_[idx].pos * bar.w;
    return { px - kHandleW, bar.y + bar.h + 2, kHandleW * 2, kHandleH };
}

int GradientEditor::hitStop(float mx, float my) const
{
    // the selected one first: of two at the same place it is the one that was put there
    if (selected_ >= 0 && selected_ < (int) stops_.size())
    {
        const Rect hr = handleRect(selected_);
        if (mx >= hr.x && mx <= hr.x + hr.w && my >= hr.y && my <= hr.y + hr.h) return selected_;
    }
    for (int i = 0; i < (int) stops_.size(); ++i)
    {
        const Rect hr = handleRect(i);
        if (mx >= hr.x - 4 && mx <= hr.x + hr.w + 4 && my >= hr.y - 4 && my <= hr.y + hr.h + 4)
            return i;
    }
    return -1;
}

// Takes a stop whose position changed to its place in the order, with the selection and the drag that are on it or on
// the ones it passes. Stops at the same position keep their order, so one dragged onto another is still itself.
int GradientEditor::placeStop(int idx)
{
    const auto swapWith = [this](int a, int b)
    {
        const auto held = stops_[a];
        stops_[a] = stops_[b];
        stops_[b] = held;
        for (int* index: { &selected_, &dragging_ })
            if (*index == a) *index = b;
            else if (*index == b)
                *index = a;
    };
    for (; idx > 0 && stops_[idx].pos < stops_[idx - 1].pos; --idx) swapWith(idx, idx - 1);
    for (; idx + 1 < (int) stops_.size() && stops_[idx].pos > stops_[idx + 1].pos; ++idx) swapWith(idx, idx + 1);
    return idx;
}

void GradientEditor::emit()
{
    onChanged.emit(stops_);
}

void GradientEditor::paint(PaintContext& ctx)
{
    if (!visible_) return;
    const Rect b = absoluteRect();
    const Rect br = barRect();

    ctx.pushClip(b);

    // Widget background
    ctx.fill.SetColor(32, 32, 36, 255);
    ctx.fillRect(b.x, b.y, b.w, b.h);

    // Checkerboard (alpha preview) behind bar
    if (showAlpha_)
    {
        int csize = 6;
        int bx = (int) br.x, by = (int) br.y;
        int bw = (int) br.w, bh = (int) br.h;
        int cols = bw / csize + 1;
        int rows = bh / csize + 1;
        for (int row = 0; row < rows; ++row)
        {
            for (int col = 0; col < cols; ++col)
            {
                uint8_t v = ((row + col) % 2 == 0) ? 200 : 140;
                ctx.fill.SetColor(v, v, v, 255);
                float cx = bx + col * csize;
                float cy = by + row * csize;
                float cw = std::min((float) csize, (float) bx + bw - cx);
                float ch = std::min((float) csize, (float) by + bh - cy);
                if (cw > 0 && ch > 0) ctx.fillRect(cx, cy, cw, ch);
            }
        }
    }

    // Gradient bar
    if (stops_.size() >= 2)
    {
        for (int i = 0; i < (int) stops_.size() - 1; ++i)
        {
            const Color& ca = stops_[i].color;
            const Color& cb = stops_[i + 1].color;
            float x0 = br.x + stops_[i].pos * br.w;
            float x1 = br.x + stops_[i + 1].pos * br.w;
            float span = x1 - x0;
            if (span < 0.5f) continue;

            int segs = std::max(1, (int) (span / 2));
            for (int s = 0; s < segs; ++s)
            {
                float f0 = std::clamp((float) s / segs, 0.0f, 1.0f);
                float f1 = std::clamp((float) (s + 1) / segs, 0.0f, 1.0f);
                float fc = (f0 + f1) * 0.5f;
                Color c(lerpU8(ca.r, cb.r, fc), lerpU8(ca.g, cb.g, fc), lerpU8(ca.b, cb.b, fc),
                        lerpU8(ca.a, cb.a, fc));
                ctx.fill.SetColor(c.r, c.g, c.b, c.a);
                ctx.fillRect(x0 + f0 * span, br.y, f1 * span - f0 * span + 1.0f, br.h);
            }
        }
    }
    else if (!stops_.empty())
    {
        const Color& c = stops_[0].color;
        ctx.fill.SetColor(c.r, c.g, c.b, c.a);
        ctx.fillRect(br.x, br.y, br.w, br.h);
    }

    // Bar border
    ctx.fill.SetColor(80, 80, 80, 255);
    ctx.fillRect(br.x, br.y, br.w, 1);
    ctx.fillRect(br.x, br.y + br.h - 1, br.w, 1);
    ctx.fillRect(br.x, br.y, 1, br.h);
    ctx.fillRect(br.x + br.w - 1, br.y, 1, br.h);

    // Stop handles (triangles)
    for (int i = 0; i < (int) stops_.size(); ++i)
    {
        const Rect hr = handleRect(i);
        float cx = hr.x + hr.w * 0.5f;
        float tipY = hr.y;
        float baseY = hr.y + hr.h;
        bool sel = (i == selected_);

        Color border = sel ? Color(255, 255, 255, 255) : Color(60, 60, 60, 255);
        ctx.fill.SetColor(border.r, border.g, border.b, 255);
        ctx.fillTriangle(cx, tipY - 1, cx - kHandleW - 1, baseY + 1, cx + kHandleW + 1, baseY + 1);

        const Color& sc = stops_[i].color;
        ctx.fill.SetColor(sc.r, sc.g, sc.b, 255);
        ctx.fillTriangle(cx, tipY, cx - kHandleW, baseY, cx + kHandleW, baseY);
    }

    // Selected stop info
    if (selected_ >= 0 && selected_ < (int) stops_.size())
    {
        const auto& s = stops_[selected_];
        char buf[32];
        numtext::cformat(buf, sizeof(buf), "%.2f  #%02X%02X%02X", s.pos, s.color.r, s.color.g, s.color.b);
        float asc = setupFont(ctx, Color(180, 180, 180, 255));
        ctx.font.Print(buf, b.x + kHandleW, b.y + 2.0f + barHeight_ + 2.0f + kHandleH + 4.0f + asc);
    }

    ctx.popClip();
}

void GradientEditor::onMousePress(MouseEvent& e)
{
    if (e.button != 0)
    {
        int hit = hitStop(e.x, e.y);
        if (hit >= 0) removeStop(hit);
        return;
    }

    int hit = hitStop(e.x, e.y);
    if (hit >= 0)
    {
        selected_ = hit;
        dragging_ = hit;
        dragOffX_ = e.x - handleRect(hit).x - kHandleW;
        markDirty();
        return;
    }

    const Rect br = barRect();
    if (e.x >= br.x && e.x <= br.x + br.w && e.y >= br.y && e.y <= br.y + br.h)
    {
        float t = (e.x - br.x) / br.w;
        Color c = sample(t);
        selected_ = insertStop(t, c);
        markDirty();
        emit(); // (last: a handler may take the editor out of the tree, see WidgetApp::hasGone)
    }
}

void GradientEditor::onMouseRelease(MouseEvent& e)
{
    (void) e;
    dragging_ = -1;
}

void GradientEditor::onMouseMove(MouseEvent& e)
{
    if (dragging_ < 0 || dragging_ >= (int) stops_.size()) return;
    const Rect br = barRect();
    float t = (e.x - dragOffX_ - br.x) / br.w;
    t = std::clamp(t, 0.0f, 1.0f);

    stops_[dragging_].pos = t;
    placeStop(dragging_);
    selected_ = dragging_;
    markDirty();
    emit();
}

// ═════════════════════════════════════════════════════════════════════════════
//  HistogramWidget
// ═════════════════════════════════════════════════════════════════════════════

HistogramWidget::HistogramWidget()
{
    bins_.resize(binCount_, 0.0f);
}

void HistogramWidget::setData(const ct::Vector<float>& values)
{
    rawData_.clear(); // (a value that is not a number or not finite is not a sample)
    for (float v: values)
        if (std::isfinite(v)) rawData_.push_back(v);
    if (autoRange_ && !rawData_.empty())
    {
        rangeMin_ = *std::min_element(rawData_.begin(), rawData_.end());
        rangeMax_ = *std::max_element(rawData_.begin(), rawData_.end());
        if (rangeMax_ <= rangeMin_) rangeMax_ = rangeMin_ + 1.0f;
    }
    computeStats();
    recomputeBins();
    markDirty();
}

void HistogramWidget::setBins(const ct::Vector<float>& bins, float rangeMin, float rangeMax)
{
    bins_ = bins;
    if (std::isfinite(rangeMin) && std::isfinite(rangeMax))
    {
        rangeMin_ = rangeMin;
        rangeMax_ = rangeMax;
    }
    rawData_.clear();
    markDirty();
}

void HistogramWidget::clearData()
{
    rawData_.clear();
    bins_.assign(binCount_, 0.0f);
    markDirty();
}

void HistogramWidget::setBinCount(int n)
{
    binCount_ = std::clamp(n, 1, 65536);
    recomputeBins();
    markDirty();
}

void HistogramWidget::computeStats()
{
    if (rawData_.empty())
    {
        mean_ = 0;
        stddev_ = 0;
        return;
    }
    double sum = std::accumulate(rawData_.begin(), rawData_.end(), 0.0);
    mean_ = static_cast<float>(sum / rawData_.size());
    double sq = 0;
    for (float v: rawData_) sq += (v - mean_) * (v - mean_);
    stddev_ = static_cast<float>(std::sqrt(sq / rawData_.size()));
}

void HistogramWidget::recomputeBins()
{
    bins_.assign(binCount_, 0.0f);
    if (rawData_.empty() || binCount_ <= 0) return;
    const double span = static_cast<double>(rangeMax_) - static_cast<double>(rangeMin_);
    if (!(span >= 1e-9)) return;
    for (float v: rawData_)
    {
        const double t = (static_cast<double>(v) - static_cast<double>(rangeMin_)) / span * binCount_;
        const int idx = !(t >= 0.0) ? 0 : (t >= binCount_ - 1 ? binCount_ - 1 : static_cast<int>(t));
        bins_[idx] += 1.0f;
    }
}

void HistogramWidget::paint(PaintContext& ctx)
{
    if (!visible_) return;
    const Rect b = absoluteRect();
    FitClip fit(ctx, b, 300.0f, 80.0f);

    // Background
    ctx.fill.SetColor(28, 28, 32, 255);
    ctx.fillRect(b.x, b.y, b.w, b.h);

    // Plot area
    Rect pa = { b.x + kPadL, b.y + kPadT, b.w - kPadL - kPadR, b.h - kPadT - kPadB };
    ctx.fill.SetColor(20, 20, 24, 255);
    ctx.fillRect(pa.x, pa.y, pa.w, pa.h);

    // Title
    if (!title_.empty())
    {
        paintTitle(ctx, b, title_, Color(200, 200, 200, 255));
    }

    if (bins_.empty()) return;

    float maxBin = *std::max_element(bins_.begin(), bins_.end());
    if (maxBin < 1.0f) maxBin = 1.0f;

    ctx.pushClip(pa);

    float barW = pa.w / (float) bins_.size();
    for (int i = 0; i < (int) bins_.size(); ++i)
    {
        float val = bins_[i];
        float norm;
        if (logScale_)
        {
            norm = (val > 0) ? std::log1p(val) / std::log1p(maxBin) : 0.0f;
        }
        else
        {
            norm = val / maxBin;
        }
        float bh = norm * pa.h;
        float bx = pa.x + i * barW;
        float by = pa.y + pa.h - bh;

        ctx.fill.SetColor(barColor_.r, barColor_.g, barColor_.b, barColor_.a);
        ctx.fillRect(bx + 0.5f, by, barW - 1.0f, bh);

        if (showValues_ && val > 0)
        {
            char buf[32];
            numtext::cformat(buf, sizeof(buf), "%g", val);
            float asc = setupFont(ctx, Color(220, 220, 220, 200));
            ctx.font.Print(buf, bx + 1, by - 12 + asc);
        }
    }

    // Mean line
    if (showMean_ && !rawData_.empty())
    {
        float span = rangeMax_ - rangeMin_;
        if (span > 1e-9f)
        {
            float mx = pa.x + (mean_ - rangeMin_) / span * pa.w;
            ctx.fill.SetColor(255, 200, 80, 220);
            ctx.fillRect(mx, pa.y, 1, pa.h);
        }
    }

    ctx.popClip();

    // Border
    ctx.fill.SetColor(70, 70, 75, 255);
    ctx.fillRect(pa.x, pa.y, pa.w, 1);
    ctx.fillRect(pa.x, pa.y + pa.h - 1, pa.w, 1);
    ctx.fillRect(pa.x, pa.y, 1, pa.h);
    ctx.fillRect(pa.x + pa.w - 1, pa.y, 1, pa.h);

    // X axis labels
    float ascX = setupFont(ctx, Color(130, 130, 130, 255));
    char bufMin[16], bufMax[16];
    numtext::cformat(bufMin, sizeof(bufMin), "%.4g", rangeMin_);
    numtext::cformat(bufMax, sizeof(bufMax), "%.4g", rangeMax_);
    float maxW = ctx.font.GetTextWidth(bufMax);
    ctx.font.Print(bufMin, pa.x, pa.y + pa.h + 4 + ascX);
    ctx.font.Print(bufMax, pa.x + pa.w - maxW, pa.y + pa.h + 4 + ascX);

    if (!rawData_.empty())
    {
        char statBuf[48];
        numtext::cformat(statBuf, sizeof(statBuf), "u=%.3g  s=%.3g", mean_, stddev_);
        float ascS = setupFont(ctx, Color(180, 180, 120, 255));
        ctx.font.Print(statBuf, pa.x + pa.w * 0.3f, pa.y + pa.h + 4 + ascS);
    }
}

// ═════════════════════════════════════════════════════════════════════════════
//  PlotWidget
// ═════════════════════════════════════════════════════════════════════════════

namespace
{
static constexpr float kPlotPadL = 46.0f;
static constexpr float kPlotPadR = 10.0f;
static constexpr float kPlotPadT = 24.0f;
static constexpr float kPlotPadB = 28.0f;
} // namespace

PlotWidget::PlotWidget()
{
    viewXMin_ = 0;
    viewXMax_ = 10;
    viewYMin_ = 0;
    viewYMax_ = 1;
}

int PlotWidget::addSeries(const String& name, const Color& color, PlotType type)
{
    PlotSeries s;
    s.name = name;
    s.color = color;
    s.type = type;
    series_.push_back(std::move(s));
    dataRangeKnown_ = false;
    markDirty();
    return static_cast<int>(series_.size()) - 1;
}

void PlotWidget::removeSeries(int idx)
{
    if (idx >= 0 && idx < (int) series_.size())
    {
        series_.erase(series_.begin() + idx);
        dataRangeKnown_ = false;
        markDirty();
    }
}

void PlotWidget::clearSeries()
{
    series_.clear();
    dataRangeKnown_ = false;
    markDirty();
}

void PlotWidget::addPoint(int idx, float y)
{
    if (idx < 0 || idx >= (int) series_.size()) return;
    series_[idx].values.push_back(y);
    if (!dataAny_ || !Math::isFinite(y)) dataRangeKnown_ = false;
    else if (series_[idx].visible)
    {
        if (y < dataMin_) dataMin_ = y;
        if (y > dataMax_) dataMax_ = y;
    }
    if (maxPoints_ > 0 && (int) series_[idx].values.size() > maxPoints_)
    {
        // (the range is looked for again only when the point that goes was at one of its ends)
        const float gone = series_[idx].values[0];
        if (!(gone > dataMin_ && gone < dataMax_)) dataRangeKnown_ = false;
        series_[idx].values.erase(series_[idx].values.begin());
    }
    markDirty();
}

void PlotWidget::setPoints(int idx, const ct::Vector<float>& ys)
{
    if (idx < 0 || idx >= (int) series_.size()) return;
    series_[idx].values = ys;
    dataRangeKnown_ = false;
    markDirty();
}

void PlotWidget::clearPoints(int idx)
{
    if (idx < 0 || idx >= (int) series_.size()) return;
    series_[idx].values.clear();
    dataRangeKnown_ = false;
    markDirty();
}

void PlotWidget::setYRange(float yMin, float yMax)
{
    autoY_ = false;
    userY_ = false;
    fixedY_ = Math::isFinite(yMin) && Math::isFinite(yMax) && yMin != yMax;
    if (fixedY_)
    {
        yMin_ = viewYMin_ = Math::min2(yMin, yMax);
        yMax_ = viewYMax_ = Math::max2(yMin, yMax);
    }
    markDirty();
}

void PlotWidget::computeAutoRange()
{
    if (!autoY_) return;
    if (!dataRangeKnown_)
    {
        bool first = true;
        float lo = 0, hi = 1;
        for (auto& s: series_)
        {
            if (!s.visible) continue;
            for (float v: s.values)
            {
                if (!Math::isFinite(v)) continue;
                if (first)
                {
                    lo = hi = v;
                    first = false;
                }
                else
                {
                    if (v < lo) lo = v;
                    if (v > hi) hi = v;
                }
            }
        }
        dataAny_ = !first;
        dataMin_ = lo;
        dataMax_ = hi;
        dataRangeKnown_ = true;
    }
    const float lo = dataAny_ ? dataMin_ : 0.0f, hi = dataAny_ ? dataMax_ : 1.0f;
    float span = hi - lo;
    if (span < 1e-6f) span = 1.0f;
    viewYMin_ = lo - span * 0.05f;
    viewYMax_ = hi + span * 0.05f;
}

Rect PlotWidget::plotArea(const Rect& b) const
{
    return { b.x + kPlotPadL, b.y + kPlotPadT, Math::max2(0.0f, b.w - kPlotPadL - kPlotPadR),
        Math::max2(0.0f, b.h - kPlotPadT - kPlotPadB) };
}

float PlotWidget::dataToScreenX(float x, const Rect& pa) const
{
    float span = viewXMax_ - viewXMin_;
    if (span < 1e-6f) return pa.x;
    return pa.x + (x - viewXMin_) / span * pa.w;
}

float PlotWidget::dataToScreenY(float y, const Rect& pa) const
{
    float span = viewYMax_ - viewYMin_;
    if (span < 1e-6f) return pa.y + pa.h;
    return pa.y + pa.h - (y - viewYMin_) / span * pa.h;
}

float PlotWidget::screenToDataX(float sx, const Rect& pa) const
{
    return viewXMin_ + (sx - pa.x) / pa.w * (viewXMax_ - viewXMin_);
}

float PlotWidget::screenToDataY(float sy, const Rect& pa) const
{
    return viewYMin_ + (pa.y + pa.h - sy) / pa.h * (viewYMax_ - viewYMin_);
}

void PlotWidget::resetView()
{
    int maxN = 10;
    for (auto& s: series_) maxN = std::max(maxN, (int) s.values.size());
    viewXMin_ = 0;
    viewXMax_ = (float) maxN;
    if (fixedY_)
    {
        viewYMin_ = yMin_;
        viewYMax_ = yMax_;
    }
    else if (userY_)
        autoY_ = true;
    userY_ = false;
    computeAutoRange();
    markDirty();
}

void PlotWidget::paintGrid(PaintContext& ctx, const Rect& pa)
{
    if (pa.w < 1.0f || pa.h < 1.0f || !(viewXMax_ > viewXMin_) || !(viewYMax_ > viewYMin_)) return;
    // Y grid lines
    float ySpan = viewYMax_ - viewYMin_;
    float yStep = std::pow(10.0f, std::floor(std::log10(ySpan / 5.0f)));
    float yFirst = std::ceil(viewYMin_ / yStep) * yStep;

    // (counted: a step under what the float can tell apart, large values close together, never gets to the end)
    const int yEvery = labelEvery(yStep / ySpan * pa.h, Theme::instance().fontSize + 4.0f);
    int yLeft = stepLimit(yFirst, viewYMax_ + yStep * 0.01f, yStep, pixelCap(pa.h));
    for (float y = yFirst; yLeft > 0 && y <= viewYMax_ + yStep * 0.01f; y += yStep, --yLeft)
    {
        float sy = dataToScreenY(y, pa);
        if (sy < pa.y || sy > pa.y + pa.h) continue;

        ctx.fill.SetColor(55, 55, 60, 255);
        ctx.fillRect(pa.x, sy, pa.w, 1);
        if (!hasLabel(y, yStep, yEvery)) continue;

        char buf[16];
        if (fabsf(y) < 1e4f && fabsf(y) >= 0.01f) numtext::cformat(buf, sizeof(buf), "%.4g", y);
        else
            numtext::cformat(buf, sizeof(buf), "%.2e", y);
        float ascY = setupFont(ctx, Color(140, 140, 140, 255));
        ctx.font.Print(buf, pa.x - kPlotPadL + 2, sy - 6 + ascY);
    }

    // X grid lines
    float xSpan = viewXMax_ - viewXMin_;
    float xStep = std::pow(10.0f, std::floor(std::log10(xSpan / 5.0f)));
    float xFirst = std::ceil(viewXMin_ / xStep) * xStep;

    const int xEvery = labelEvery(xStep / xSpan * pa.w, 44.0f);
    int xLeft = stepLimit(xFirst, viewXMax_ + xStep * 0.01f, xStep, pixelCap(pa.w));
    for (float x = xFirst; xLeft > 0 && x <= viewXMax_ + xStep * 0.01f; x += xStep, --xLeft)
    {
        float sx = dataToScreenX(x, pa);
        if (sx < pa.x || sx > pa.x + pa.w) continue;

        ctx.fill.SetColor(55, 55, 60, 255);
        ctx.fillRect(sx, pa.y, 1, pa.h);
        if (!hasLabel(x, xStep, xEvery)) continue;

        char buf[16];
        numtext::cformat(buf, sizeof(buf), "%.4g", x);
        float ascXl = setupFont(ctx, Color(140, 140, 140, 255));
        ctx.font.Print(buf, sx - 10, pa.y + pa.h + 4 + ascXl);
    }
}

void PlotWidget::paintSeries(PaintContext& ctx, const Rect& pa)
{
    for (auto& s: series_)
    {
        if (!s.visible || s.values.empty()) continue;
        int n = (int) s.values.size();

        // Point i is at x = i: the loops go over the ones in the view, a few more at each side (all of them when the view has no width,
        // where every point is at the left edge)
        int from = 0, to = n;
        if (viewXMax_ - viewXMin_ >= 1e-6f)
        {
            from = Math::toInt(viewXMin_, 4, 4, n) - 4;
            to = Math::toInt(viewXMax_, n, -5, n) + 5;
            to = Math::max2(from, Math::min2(to, n));
        }

        if (s.type == PlotType::Bar)
        {
            float barW = std::max(1.0f, pa.w / (float) n - 1.0f);
            for (int i = from; i < to; ++i)
            {
                float xi = (float) i;
                float sx = dataToScreenX(xi, pa);
                float sy = dataToScreenY(s.values[i], pa);
                float sy0 = dataToScreenY(0.0f, pa);
                sy0 = std::clamp(sy0, pa.y, pa.y + pa.h);
                float top = std::min(sy, sy0);
                float h = std::fabs(sy0 - sy);
                if (sx < pa.x || sx > pa.x + pa.w || !Math::isFinite(sy)) continue;
                ctx.fill.SetColor(s.color.r, s.color.g, s.color.b, 180);
                ctx.fillRect(sx - barW * 0.5f, top, barW, h);
            }
        }
        else if (s.type == PlotType::Scatter)
        {
            for (int i = from; i < to; ++i)
            {
                float sx = dataToScreenX((float) i, pa);
                float sy = dataToScreenY(s.values[i], pa);
                if (sx < pa.x || sx > pa.x + pa.w || !Math::isFinite(sy)) continue;
                ctx.fill.SetColor(s.color.r, s.color.g, s.color.b, 220);
                ctx.fillCircle(sx, sy, 3);
            }
        }
        else
        {
            // Line
            for (int i = from; i < to && i < n - 1; ++i)
            {
                float sx0 = dataToScreenX((float) i, pa);
                float sy0 = dataToScreenY(s.values[i], pa);
                float sx1 = dataToScreenX((float) (i + 1), pa);
                float sy1 = dataToScreenY(s.values[i + 1], pa);

                if (sx1 < pa.x || sx0 > pa.x + pa.w) continue;

                float dx = sx1 - sx0, dy = sy1 - sy0;
                float len = std::sqrt(dx * dx + dy * dy);
                if (len < 0.5f || !Math::isFinite(len)) continue;
                float nx = -dy / len * 1.5f;
                float ny = dx / len * 1.5f;

                ctx.fill.SetColor(s.color.r, s.color.g, s.color.b, s.color.a);
                ctx.fillTriangle(sx0 + nx, sy0 + ny, sx0 - nx, sy0 - ny, sx1 + nx, sy1 + ny);
                ctx.fillTriangle(sx0 - nx, sy0 - ny, sx1 - nx, sy1 - ny, sx1 + nx, sy1 + ny);
            }
        }
    }
}

void PlotWidget::paintLegend(PaintContext& ctx, const Rect& b)
{
    float lx = b.x + kPlotPadL + 6;
    float ly = b.y + kPlotPadT + 6;

    for (auto& s: series_)
    {
        if (s.name.empty()) continue;
        ctx.fill.SetColor(s.color.r, s.color.g, s.color.b, 200);
        ctx.fillRect(lx, ly + 3, 12, 3);
        float ascL = setupFont(ctx, Color(200, 200, 200, 255));
        ctx.font.Print(s.name.c_str(), lx + 16, ly + ascL);
        ly += 14;
    }
}

void PlotWidget::paintAxes(PaintContext& ctx, const Rect& b, const Rect& pa)
{
    // Border around plot area
    ctx.fill.SetColor(70, 70, 75, 255);
    ctx.fillRect(pa.x, pa.y, pa.w, 1);
    ctx.fillRect(pa.x, pa.y + pa.h - 1, pa.w, 1);
    ctx.fillRect(pa.x, pa.y, 1, pa.h);
    ctx.fillRect(pa.x + pa.w - 1, pa.y, 1, pa.h);

    // Title
    if (!title_.empty())
    {
        paintTitle(ctx, b, title_, Color(210, 210, 210, 255));
    }

    // X label
    if (!xLabel_.empty())
    {
        float ascXL = setupFont(ctx, Color(160, 160, 160, 255));
        float xlW = ctx.font.GetTextWidth(xLabel_.c_str());
        ctx.font.Print(xLabel_.c_str(), pa.x + (pa.w - xlW) * 0.5f, b.y + b.h - 14 + ascXL);
    }
}

void PlotWidget::paint(PaintContext& ctx)
{
    if (!visible_) return;
    const Rect b = absoluteRect();
    FitClip fit(ctx, b, 200.0f, 100.0f);
    const Rect pa = plotArea(b);
    plotArea_ = pa;

    computeAutoRange();

    // Background
    ctx.fill.SetColor(28, 28, 32, 255);
    ctx.fillRect(b.x, b.y, b.w, b.h);

    // Plot area background
    ctx.fill.SetColor(20, 20, 24, 255);
    ctx.fillRect(pa.x, pa.y, pa.w, pa.h);

    // (the numbers of the grid are outside the plot area, which would clip them away)
    ctx.pushClip(b);
    if (showGrid_) paintGrid(ctx, pa);
    ctx.popClip();
    ctx.pushClip(pa);
    paintSeries(ctx, pa);
    ctx.popClip();

    paintAxes(ctx, b, pa);
    if (showLegend_) paintLegend(ctx, b);
}

void PlotWidget::onMousePress(MouseEvent& e)
{
    if (e.button == 1)
    {
        panning_ = true;
        panStartX_ = e.x;
        panStartY_ = e.y;
        panViewX0_ = viewXMin_;
        panViewY0_ = viewYMin_;
    }
}

void PlotWidget::onMouseRelease(MouseEvent& e)
{
    (void) e;
    panning_ = false;
}

void PlotWidget::onMouseMove(MouseEvent& e)
{
    if (!panning_) return;
    const Rect pa = plotArea_;
    if (pa.w < 1 || pa.h < 1) return;

    float dxData = -(e.x - panStartX_) / pa.w * (viewXMax_ - viewXMin_);
    float dyData = (e.y - panStartY_) / pa.h * (viewYMax_ - viewYMin_);

    float spanX = viewXMax_ - viewXMin_;
    float spanY = viewYMax_ - viewYMin_;
    viewXMin_ = panViewX0_ + dxData;
    viewXMax_ = viewXMin_ + spanX;
    viewYMin_ = panViewY0_ + dyData;
    viewYMax_ = viewYMin_ + spanY;
    userY_ = userY_ || autoY_;
    autoY_ = false;
    markDirty();
}

void PlotWidget::onMouseScroll(MouseEvent& e)
{
    const Rect pa = plotArea_;
    if (pa.w < 1 || pa.h < 1) return;

    if (e.scrollY == 0.0f) return;
    float factor = (e.scrollY > 0) ? 0.85f : 1.0f / 0.85f;

    float mx = screenToDataX(e.x, pa);
    float my = screenToDataY(e.y, pa);

    // (a view narrower than what a float tells apart, or without end, has nothing to show: that side stays)
    const auto zoomSide = [factor](float& lo, float& hi, float at) {
        const float a = at + (lo - at) * factor, b = at + (hi - at) * factor;
        const float least = Math::max2(1e-5f, Math::max2(fabsf(a), fabsf(b)) * 1e-5f);
        if (!Math::isFinite(a) || !Math::isFinite(b) || (factor < 1.0f && b - a < least) || b - a > 1e30f) return;
        lo = a;
        hi = b;
    };
    zoomSide(viewXMin_, viewXMax_, mx);
    zoomSide(viewYMin_, viewYMax_, my);
    userY_ = userY_ || autoY_;
    autoY_ = false;
    markDirty();
}

// ═════════════════════════════════════════════════════════════════════════════
//  CurveEditor
// ═════════════════════════════════════════════════════════════════════════════

CurveEditor::CurveEditor()
{
}

int CurveEditor::addCurve(const String& name, const Color& color)
{
    curves_.push_back({ name, color, {}, true });
    markDirty();
    return static_cast<int>(curves_.size()) - 1;
}

void CurveEditor::removeCurve(int curveId)
{
    if (curveId >= 0 && curveId < (int) curves_.size())
    {
        curves_.erase(curves_.begin() + curveId);
        eachRef([curveId](CurveKeyRef& r)
                {
                    if (r.curve == curveId) return false;
                    if (r.curve > curveId) --r.curve;
                    return true;
                });
        if (dragCurve_ == curveId) endKeyDrag();
        else if (dragCurve_ > curveId)
            --dragCurve_;
        markDirty();
    }
}

void CurveEditor::clearCurves()
{
    curves_.clear();
    drag_.clear();
    undo_.clear();
    selBefore_.clear();
    endKeyDrag();
    markDirty();
}

int CurveEditor::addKey(int curveId, float time, float value)
{
    if (curveId < 0 || curveId >= (int) curves_.size()) return -1;

    auto& keys = curves_[curveId].keys;
    CurveKey k;
    k.time = time;
    k.value = value;

    auto it = std::lower_bound(keys.begin(), keys.end(), k,
            [](const CurveKey& a, const CurveKey& b) { return a.time < b.time; });
    int idx = static_cast<int>(it - keys.begin());
    keys.insert(it, k);
    eachRef([curveId, idx](CurveKeyRef& r)
            {
                if (r.curve == curveId && r.key >= idx) ++r.key;
                return true;
            });
    if (dragCurve_ == curveId && dragKey_ >= idx) ++dragKey_;

    autoTangents(curves_[curveId], idx);
    if (idx > 0) autoTangents(curves_[curveId], idx - 1);
    if (idx + 1 < (int) keys.size()) autoTangents(curves_[curveId], idx + 1);

    markDirty();
    onKeyAdded.emit(curveId, idx);
    return idx;
}

void CurveEditor::removeKey(int curveId, int keyIdx)
{
    if (curveId < 0 || curveId >= (int) curves_.size()) return;
    auto& keys = curves_[curveId].keys;
    if (keyIdx < 0 || keyIdx >= (int) keys.size()) return;
    keys.erase(keys.begin() + keyIdx);
    eachRef([curveId, keyIdx](CurveKeyRef& r)
            {
                if (r.curve != curveId) return true;
                if (r.key == keyIdx) return false;
                if (r.key > keyIdx) --r.key;
                return true;
            });
    if (dragCurve_ == curveId)
    {
        if (dragKey_ == keyIdx) endKeyDrag();
        else if (dragKey_ > keyIdx)
            --dragKey_;
    }
    // the two that are neighbours now
    autoTangents(curves_[curveId], keyIdx - 1);
    autoTangents(curves_[curveId], keyIdx);
    markDirty();
    onKeyRemoved.emit(curveId, keyIdx);
}

void CurveEditor::setKey(int curveId, int keyIdx, float time, float value)
{
    if (curveId < 0 || curveId >= (int) curves_.size()) return;
    auto& keys = curves_[curveId].keys;
    if (keyIdx < 0 || keyIdx >= (int) keys.size()) return;
    keys[keyIdx].time = time;
    keys[keyIdx].value = value;
    // Keys are in time order, the curve is evaluated between neighbours: the key goes to its place, the drag with it.
    const int from = keyIdx;
    const auto pass = [&](int to)
    {
        const auto held = keys[keyIdx];
        keys[keyIdx] = keys[to];
        keys[to] = held;
        eachRef([curveId, keyIdx, to](CurveKeyRef& r)
                {
                    if (r.curve == curveId && r.key == keyIdx) r.key = to;
                    else if (r.curve == curveId && r.key == to)
                        r.key = keyIdx;
                    return true;
                });
        if (dragCurve_ == curveId)
        {
            if (dragKey_ == keyIdx) dragKey_ = to;
            else if (dragKey_ == to)
                dragKey_ = keyIdx;
        }
        keyIdx = to;
    };
    while (keyIdx > 0 && keys[keyIdx].time < keys[keyIdx - 1].time) pass(keyIdx - 1);
    while (keyIdx + 1 < (int) keys.size() && keys[keyIdx].time > keys[keyIdx + 1].time) pass(keyIdx + 1);
    for (int i = (from < keyIdx ? from : keyIdx) - 1; i <= (from < keyIdx ? keyIdx : from) + 1; ++i) autoTangents(curves_[curveId], i);
    markDirty();
    onKeyChanged.emit(curveId, keyIdx, time, value);
}

void CurveEditor::endKeyDrag()
{
    dragging_ = false;
    dragCurve_ = -1;
    dragKey_ = -1;
    drag_.clear();
    undo_.clear();
}

void CurveEditor::setViewRange(float minT, float maxT, float minV, float maxV)
{
    viewMinT_ = minT;
    viewMaxT_ = maxT;
    viewMinV_ = minV;
    viewMaxV_ = maxV;
    markDirty();
}

void CurveEditor::fitView()
{
    if (curves_.empty()) return;
    float tMin = 1e9f, tMax = -1e9f, vMin = 1e9f, vMax = -1e9f;
    for (auto& c: curves_)
    {
        for (auto& k: c.keys)
        {
            const float time = static_cast<float>(k.time);
            tMin = Math::min2(tMin, time);
            tMax = Math::max2(tMax, time);
            vMin = std::min(vMin, k.value);
            vMax = std::max(vMax, k.value);
        }
    }
    if (tMax < tMin) return; // no keys to fit
    float tPad = std::max(0.1f, (tMax - tMin) * 0.1f);
    float vPad = std::max(0.1f, (vMax - vMin) * 0.1f);
    setViewRange(tMin - tPad, tMax + tPad, vMin - vPad, vMax + vPad);
}

float CurveEditor::timeToX(float t) const
{
    Rect b = absoluteRect();
    float margin = 40;
    const float span = viewMaxT_ - viewMinT_;
    return b.x + margin + (span != 0.0f ? (t - viewMinT_) / span : 0.0f) * (b.w - margin * 2);
}

float CurveEditor::valueToY(float v) const
{
    Rect b = absoluteRect();
    float margin = 24;
    const float span = viewMaxV_ - viewMinV_;
    return b.y + b.h - margin - (span != 0.0f ? (v - viewMinV_) / span : 0.0f) * (b.h - margin * 2);
}

float CurveEditor::xToTime(float x) const
{
    Rect b = absoluteRect();
    float margin = 40;
    return viewMinT_ + (x - b.x - margin) / Math::max2(1.0f, b.w - margin * 2) * (viewMaxT_ - viewMinT_);
}

float CurveEditor::yToValue(float y) const
{
    Rect b = absoluteRect();
    float margin = 24;
    return viewMinV_ + (b.y + b.h - margin - y) / Math::max2(1.0f, b.h - margin * 2) * (viewMaxV_ - viewMinV_);
}

float CurveEditor::snap(float val, float grid) const
{
    if (grid <= 0) return val;
    return std::round(val / grid) * grid;
}

void CurveEditor::autoTangents(CurveData& c, int idx)
{
    autoTangentsAt(c.keys, idx, monotone_);
}

void CurveEditor::setKeyLimits(float minT, float maxT, float minV, float maxV)
{
    limited_ = true;
    limMinT_ = minT;
    limMaxT_ = maxT;
    limMinV_ = minV;
    limMaxV_ = maxV;
}

void CurveEditor::autoTangentsAt(ct::Vector<CurveKey>& keys, int idx, bool monotone)
{
    if (idx < 0 || idx >= (int) keys.size()) return;
    auto& k = keys[idx];
    if (k.tangentMode != TangentMode::Auto) return;

    if (keys.size() <= 1)
    {
        k.tanInX = -0.1f;
        k.tanInY = 0;
        k.tanOutX = 0.1f;
        k.tanOutY = 0;
        return;
    }

    float dtPrev = 0, dvPrev = 0, dtNext = 0, dvNext = 0;
    if (idx > 0)
    {
        dtPrev = k.time - keys[idx - 1].time;
        dvPrev = k.value - keys[idx - 1].value;
    }
    if (idx + 1 < (int) keys.size())
    {
        dtNext = keys[idx + 1].time - k.time;
        dvNext = keys[idx + 1].value - k.value;
    }

    float slope = 0;
    if (idx > 0 && idx + 1 < (int) keys.size())
    {
        float dt = keys[idx + 1].time - keys[idx - 1].time;
        float dv = keys[idx + 1].value - keys[idx - 1].value;
        if (std::fabs(dt) > 1e-6f) slope = dv / dt;
    }
    else if (idx > 0)
    {
        if (std::fabs(dtPrev) > 1e-6f) slope = dvPrev / dtPrev;
    }
    else if (idx + 1 < (int) keys.size())
    {
        if (std::fabs(dtNext) > 1e-6f) slope = dvNext / dtNext;
    }

    if (monotone)
    {
        // Fritsch-Carlson: flat at a peak or a valley, otherwise a weighted mean of the two
        // slopes, so the curve stays between its points.
        slope = 0;
        if (idx > 0 && idx + 1 < (int) keys.size() && dtPrev > 1e-6f && dtNext > 1e-6f)
        {
            const float sPrev = dvPrev / dtPrev, sNext = dvNext / dtNext;
            if (sPrev * sNext > 0)
            {
                const float w1 = 2 * dtNext + dtPrev, w2 = dtNext + 2 * dtPrev;
                slope = (w1 + w2) / (w1 / sPrev + w2 / sNext);
            }
        }
    }

    float tanLen = 0.33f;
    k.tanInX = -(dtPrev > 0 ? dtPrev : 0.1f) * tanLen;
    k.tanInY = k.tanInX * slope;
    k.tanOutX = (dtNext > 0 ? dtNext : 0.1f) * tanLen;
    k.tanOutY = k.tanOutX * slope;
}

static float evalSegmentKeys(const CurveKey& k0, const CurveKey& k1, double t)
{
    const double dt = k1.time - k0.time;
    if (fabs(dt) < 1e-8) return k0.value;

    const float u = Math::max2(0.0f, Math::min2(1.0f, static_cast<float>((t - k0.time) / dt)));

    float p0 = k0.value;
    float p1 = k0.value + k0.tanOutY;
    float p2 = k1.value + k1.tanInY;
    float p3 = k1.value;

    float iu = 1.0f - u;
    return iu * iu * iu * p0 + 3 * iu * iu * u * p1 + 3 * iu * u * u * p2 + u * u * u * p3;
}

float CurveEditor::evalSegment(const CurveKey& k0, const CurveKey& k1, double t) const
{
    return evalSegmentKeys(k0, k1, t);
}

float CurveEditor::evaluate(int curveId, float time) const
{
    if (curveId < 0 || curveId >= (int) curves_.size()) return 0;
    return evaluateKeys(curves_[curveId].keys, time);
}

float CurveEditor::evaluateKeys(const ct::Vector<CurveKey>& keys, double time)
{
    if (keys.empty()) return 0;
    if (keys.size() == 1) return keys[0].value;

    if (time <= keys.front().time) return keys.front().value;
    if (time >= keys.back().time) return keys.back().value;

    // Keys are in time order: the first one at or past the time ends its segment
    size_t low = 1, high = keys.size() - 1;
    while (low < high)
    {
        const size_t middle = (low + high) / 2;
        if (keys[middle].time < time) low = middle + 1;
        else high = middle;
    }
    if (time >= keys[low - 1].time && time <= keys[low].time) return evalSegmentKeys(keys[low - 1], keys[low], time);

    for (int i = 0; i + 1 < (int) keys.size(); ++i) // (they are not, or the time is not a number)
    {
        if (time >= keys[i].time && time <= keys[i + 1].time)
            return evalSegmentKeys(keys[i], keys[i + 1], time);
    }
    return keys.back().value;
}

CurveEditor::HitResult CurveEditor::hitTest(float mx, float my) const
{
    float hitR = 8.0f;
    float tanHitR = 6.0f;

    for (int ci = 0; ci < (int) curves_.size(); ++ci)
    {
        auto& c = curves_[ci];
        if (!c.visible) continue;
        for (int ki = 0; ki < (int) c.keys.size(); ++ki)
        {
            auto& k = c.keys[ki];
            float kx = timeToX(k.time);
            float ky = valueToY(k.value);

            if (k.selected)
            {
                // (multiSelect: the handle of an end key lies on the key, and the key is what is dragged)
                if (multi_ && fabsf(mx - kx) + fabsf(my - ky) < 3.0f) return { ci, ki, false, false };

                float tix = timeToX(k.time + k.tanInX);
                float tiy = valueToY(k.value + k.tanInY);
                if ((mx - tix) * (mx - tix) + (my - tiy) * (my - tiy) < tanHitR * tanHitR)
                    return { ci, ki, true, true };

                float tox = timeToX(k.time + k.tanOutX);
                float toy = valueToY(k.value + k.tanOutY);
                if ((mx - tox) * (mx - tox) + (my - toy) * (my - toy) < tanHitR * tanHitR)
                    return { ci, ki, true, false };
            }

            if (std::fabs(mx - kx) + std::fabs(my - ky) < hitR) return { ci, ki, false, false };
        }
    }
    return {};
}

void CurveEditor::onMousePress(MouseEvent& e)
{
    if (e.button == 1)
    {
        panning_ = true;
        dragStartX_ = e.x;
        dragStartY_ = e.y;
        panStartMinT_ = viewMinT_;
        panStartMaxT_ = viewMaxT_;
        panStartMinV_ = viewMinV_;
        panStartMaxV_ = viewMaxV_;
        e.consumed = true;
        return;
    }

    if (e.button != 0) return;

    auto hit = hitTest(e.x, e.y);

    // (with multiSelect a quick second Ctrl or Shift click is a selection, not an edit)
    if (doubleClickEdit_ && e.clickCount >= 2 && !curves_.empty() && !(multi_ && (e.ctrl || e.shift)))
    {
        if (hit.curve >= 0 && !hit.tangent)
        {
            const bool wasSelected = multi_ && curves_[hit.curve].keys[hit.key].selected;
            WidgetApp& app = WidgetApp::instance();
            const uint32_t seen = app.deletions();
            e.consumed = true;
            removeKey(hit.curve, hit.key);
            if (wasSelected && !app.hasGone(this, seen)) keySelectionChanged.emit();
            return;
        }
        else if (hit.curve < 0)
        {
            float t = xToTime(e.x), v = yToValue(e.y);
            if (limited_)
            {
                t = std::max(limMinT_, std::min(limMaxT_, t));
                v = std::max(limMinV_, std::min(limMaxV_, v));
            }
            addKey(0, t, v);
        }
        e.consumed = true;
        return;
    }

    if (multi_)
    {
        pressMulti(e, hit);
        return;
    }

    if (hit.curve >= 0)
    {
        auto& keys = curves_[hit.curve].keys;
        for (auto& c: curves_)
            for (auto& k: c.keys) k.selected = false;
        keys[hit.key].selected = true;

        if (hit.tangent)
        {
            dragTangent_ = true;
            dragTanIn_ = hit.tanIn;
        }
        else
        {
            dragTangent_ = false;
        }

        dragging_ = true;
        dragCurve_ = hit.curve;
        dragKey_ = hit.key;
        dragStartX_ = e.x;
        dragStartY_ = e.y;
        e.consumed = true;
    }
    else
    {
        for (auto& c: curves_)
            for (auto& k: c.keys) k.selected = false;
        markDirty();
    }
}

void CurveEditor::onMouseRelease(MouseEvent& e)
{
    // (the release of any button ends the capture, so it ends the gesture too; the one of a pan does not)
    if (selGesture_ && !(panning_ && e.button == 1))
    {
        e.consumed = true;
        endSelectGesture();
        return;
    }
    if (panning_)
    {
        panning_ = false;
        e.consumed = true;
        return;
    }
    if (dragging_)
    {
        dragging_ = false;
        dragCurve_ = -1;
        dragKey_ = -1;
        e.consumed = true;
    }
}

void CurveEditor::onMouseMove(MouseEvent& e)
{
    if (panning_)
    {
        float dx = e.x - dragStartX_;
        float dy = e.y - dragStartY_;

        Rect b = absoluteRect();
        float margin = 40;
        float tPerPx = (panStartMaxT_ - panStartMinT_) / Math::max2(1.0f, b.w - margin * 2);
        float vPerPx = (panStartMaxV_ - panStartMinV_) / Math::max2(1.0f, b.h - 48);

        viewMinT_ = panStartMinT_ - dx * tPerPx;
        viewMaxT_ = panStartMaxT_ - dx * tPerPx;
        viewMinV_ = panStartMinV_ + dy * vPerPx;
        viewMaxV_ = panStartMaxV_ + dy * vPerPx;
        markDirty();
        e.consumed = true;
        return;
    }

    if (selGesture_ && (e.x - pressX_) * (e.x - pressX_) + (e.y - pressY_) * (e.y - pressY_) >= 9.0f) reduce_ = false;
    if (boxPress_)
    {
        boxX_ = e.x;
        boxY_ = e.y;
        boxing_ = boxing_ || (e.x - pressX_) * (e.x - pressX_) + (e.y - pressY_) * (e.y - pressY_) >= 9.0f;
        if (boxing_) markDirty();
        e.consumed = true;
        return;
    }

    if (!dragging_) return;
    e.consumed = true;
    if (dragCurve_ < 0 || dragCurve_ >= (int) curves_.size() || dragKey_ < 0 ||
            dragKey_ >= (int) curves_[dragCurve_].keys.size())
    {
        endKeyDrag(); // (the application changed the keys itself, through curve())
        return;
    }

    float t = xToTime(e.x);
    float v = yToValue(e.y);

    if (snapTime_ > 0) t = snap(t, snapTime_);
    if (snapValue_ > 0) v = snap(v, snapValue_);

    if (multi_ && !dragTangent_)
    {
        // (a pointer that trembles on a selected key is a click)
        if (reduce_ || !Math::isFinite(t) || !Math::isFinite(v)) return;
        for (const KeyState& d: drag_)
            if (d.ref.curve == dragCurve_ && d.ref.key == dragKey_)
            {
                moveGroup(static_cast<double>(t) - d.was.time, v - d.was.value);
                return;
            }
        return;
    }

    auto& k = curves_[dragCurve_].keys[dragKey_];

    if (dragTangent_)
    {
        float dt = t - k.time;
        float dv = v - k.value;
        if (dragTanIn_)
        {
            k.tanInX = dt;
            k.tanInY = dv;
            if (k.tangentMode == TangentMode::Aligned)
            {
                float len = std::sqrt(k.tanOutX * k.tanOutX + k.tanOutY * k.tanOutY);
                float inLen = std::sqrt(dt * dt + dv * dv);
                if (inLen > 1e-6f)
                {
                    k.tanOutX = -dt / inLen * len;
                    k.tanOutY = -dv / inLen * len;
                }
            }
        }
        else
        {
            k.tanOutX = dt;
            k.tanOutY = dv;
            if (k.tangentMode == TangentMode::Aligned)
            {
                float len = std::sqrt(k.tanInX * k.tanInX + k.tanInY * k.tanInY);
                float outLen = std::sqrt(dt * dt + dv * dv);
                if (outLen > 1e-6f)
                {
                    k.tanInX = -dt / outLen * len;
                    k.tanInY = -dv / outLen * len;
                }
            }
        }
        k.tangentMode = (k.tangentMode == TangentMode::Auto) ? TangentMode::Free : k.tangentMode;
    }
    else
    {
        auto& all = curves_[dragCurve_].keys;
        if (limited_)
        {
            t = std::max(limMinT_, std::min(limMaxT_, t));
            v = std::max(limMinV_, std::min(limMaxV_, v));
        }
        // Keys stay in time order, the curve is evaluated between neighbours.
        if (dragKey_ > 0) t = Math::max2(t, static_cast<float>(all[dragKey_ - 1].time) + 0.001f);
        if (dragKey_ + 1 < (int) all.size()) t = Math::min2(t, static_cast<float>(all[dragKey_ + 1].time) - 0.001f);
        k.time = t;
        k.value = v;
        autoTangents(curves_[dragCurve_], dragKey_);
        if (dragKey_ > 0) autoTangents(curves_[dragCurve_], dragKey_ - 1);
        if (dragKey_ + 1 < (int) all.size()) autoTangents(curves_[dragCurve_], dragKey_ + 1);
    }

    markDirty();
    onKeyChanged.emit(dragCurve_, dragKey_, k.time, k.value);
}

// ---- selection (multiSelect) ----

void CurveEditor::setMultiSelect(bool on)
{
    acceptsFocus_ = on;
    if (multi_ == on) return;
    if (!on) clearKeySelection();
    multi_ = on;
    endKeyDrag();
    selBefore_.clear();
    selGesture_ = reduce_ = boxPress_ = boxing_ = false;
    markDirty();
}

bool CurveEditor::keyExists(const CurveKeyRef& r) const
{
    return r.curve >= 0 && r.curve < static_cast<int>(curves_.size()) && r.key >= 0 &&
            r.key < static_cast<int>(curves_[r.curve].keys.size());
}

void CurveEditor::listSelected(ct::Vector<KeyState>& out, bool visibleOnly) const
{
    out.clear();
    for (int c = 0; c < static_cast<int>(curves_.size()); ++c)
    {
        if (visibleOnly && !curves_[c].visible) continue;
        const auto& keys = curves_[c].keys;
        for (int k = 0; k < static_cast<int>(keys.size()); ++k)
            if (keys[k].selected) out.push_back({ { c, k }, keys[k] });
    }
}

void CurveEditor::selectedKeys(ct::Vector<CurveKeyRef>& out) const
{
    out.clear();
    if (!multi_) return;
    for (int c = 0; c < static_cast<int>(curves_.size()); ++c)
        for (int k = 0; k < static_cast<int>(curves_[c].keys.size()); ++k)
            if (curves_[c].keys[k].selected) out.push_back({ c, k });
}

bool CurveEditor::selectOnly(const ct::Vector<KeyState>& keys)
{
    ct::Vector<KeyState> before, after;
    listSelected(before, false);
    for (auto& c: curves_)
        for (auto& k: c.keys) k.selected = false;
    for (const KeyState& s: keys)
        if (keyExists(s.ref)) curves_[s.ref.curve].keys[s.ref.key].selected = true;
    listSelected(after, false);
    bool same = before.size() == after.size();
    for (size_t i = 0; same && i < before.size(); ++i)
        same = before[i].ref.curve == after[i].ref.curve && before[i].ref.key == after[i].ref.key;
    if (!same) markDirty();
    return !same;
}

void CurveEditor::setSelectedKeys(const ct::Vector<CurveKeyRef>& refs)
{
    if (!multi_) return;
    ct::Vector<KeyState> keys;
    for (const CurveKeyRef& r: refs) keys.push_back({ r, {} });
    selectOnly(keys);
    if (selGesture_) listSelected(selBefore_, false); // (not the gesture's doing)
}

void CurveEditor::selectAllKeys()
{
    if (!multi_) return;
    ct::Vector<KeyState> keys;
    for (int c = 0; c < static_cast<int>(curves_.size()); ++c)
        if (curves_[c].visible)
            for (int k = 0; k < static_cast<int>(curves_[c].keys.size()); ++k) keys.push_back({ { c, k }, {} });
    selectOnly(keys);
    if (selGesture_) listSelected(selBefore_, false);
}

void CurveEditor::clearKeySelection()
{
    if (!multi_) return;
    selectOnly({});
}

bool CurveEditor::selectionDiffers() const
{
    ct::Vector<KeyState> now;
    listSelected(now, false);
    if (now.size() != selBefore_.size()) return true;
    for (size_t i = 0; i < now.size(); ++i)
        if (now[i].ref.curve != selBefore_[i].ref.curve || now[i].ref.key != selBefore_[i].ref.key) return true;
    return false;
}

// What a move of the selection starts from.
void CurveEditor::collectMoved()
{
    listSelected(drag_, true);
    undo_.clear();
    for (const KeyState& d: drag_)
        for (int k = d.ref.key - 1; k <= d.ref.key + 1; ++k)
            if (keyExists({ d.ref.curve, k })) undo_.push_back({ { d.ref.curve, k }, curves_[d.ref.curve].keys[k] });
}

void CurveEditor::pressMulti(MouseEvent& e, const HitResult& hit)
{
    // (a gesture whose release never came leaves nothing behind)
    drag_.clear();
    undo_.clear();
    listSelected(selBefore_, false);
    dragging_ = reduce_ = boxPress_ = boxing_ = false;
    selGesture_ = true;
    pressX_ = boxX_ = e.x;
    pressY_ = boxY_ = e.y;
    e.consumed = true;

    if (hit.curve < 0)
    {
        boxPress_ = true;
        if (!e.ctrl && !e.shift) selectOnly({});
        return;
    }
    CurveKey& key = curves_[hit.curve].keys[hit.key];
    dragTangent_ = hit.tangent;
    dragTanIn_ = hit.tanIn;
    if (hit.tangent)
        undo_.push_back({ { hit.curve, hit.key }, key });
    else
    {
        if (e.ctrl) key.selected = !key.selected;
        else if (e.shift)
            key.selected = true;
        else if (!key.selected)
        {
            selectOnly({});
            key.selected = true;
        }
        else
        {
            ct::Vector<KeyState> now;
            listSelected(now, false);
            reduce_ = now.size() > 1;
        }
        markDirty();
        if (!key.selected) return; // (toggled off: nothing to drag)
        collectMoved();
    }
    dragging_ = true;
    dragCurve_ = hit.curve;
    dragKey_ = hit.key;
    dragStartX_ = e.x;
    dragStartY_ = e.y;
}

// The keys of drag_ to where they were plus (dt, dv), as far as all of them can go: no further than an unselected
// neighbour (so the keys stay in time order) and the limits.
bool CurveEditor::moveGroup(double dt, float dv)
{
    double lowT = -1.0e30, highT = 1.0e30;
    float lowV = -1.0e30f, highV = 1.0e30f;
    for (const KeyState& d: drag_)
    {
        if (!keyExists(d.ref))
        {
            endKeyDrag(); // (the application changed the keys itself, through curve())
            return false;
        }
        const auto& keys = curves_[d.ref.curve].keys;
        const int k = d.ref.key;
        if (k > 0 && !keys[k - 1].selected) lowT = fmax(lowT, keys[k - 1].time + 0.001 - d.was.time);
        if (k + 1 < static_cast<int>(keys.size()) && !keys[k + 1].selected) highT = fmin(highT, keys[k + 1].time - 0.001 - d.was.time);
        if (limited_)
        {
            lowT = fmax(lowT, limMinT_ - d.was.time);
            highT = fmin(highT, limMaxT_ - d.was.time);
            lowV = fmaxf(lowV, limMinV_ - d.was.value);
            highV = fminf(highV, limMaxV_ - d.was.value);
        }
    }
    // (a key already past a neighbour or a limit is not pushed, it just goes no further)
    dt = fmax(fmin(dt, fmax(highT, 0.0)), fmin(lowT, 0.0));
    dv = fmaxf(fminf(dv, fmaxf(highV, 0.0f)), fminf(lowV, 0.0f));
    bool changed = false;
    for (const KeyState& d: drag_)
    {
        CurveKey& k = curves_[d.ref.curve].keys[d.ref.key];
        const double time = d.was.time + dt;
        const float value = d.was.value + dv;
        changed = changed || k.time != time || k.value != value;
        k.time = time;
        k.value = value;
    }
    if (!changed) return false;
    for (const KeyState& d: drag_)
        for (int k = d.ref.key - 1; k <= d.ref.key + 1; ++k) autoTangents(curves_[d.ref.curve], k);
    markDirty();
    WidgetApp& app = WidgetApp::instance();
    for (size_t i = drag_.size(); i > 0; --i)
    {
        if (i > drag_.size() || !keyExists(drag_[i - 1].ref)) continue; // (a handler removed keys)
        const CurveKeyRef r = drag_[i - 1].ref;
        const CurveKey& k = curves_[r.curve].keys[r.key];
        if (app.emitGone(this, onKeyChanged, r.curve, r.key, static_cast<float>(k.time), k.value)) return true;
    }
    return false;
}

void CurveEditor::endSelectGesture()
{
    if (boxing_)
    {
        const float x0 = Math::min2(pressX_, boxX_), x1 = Math::max2(pressX_, boxX_);
        const float y0 = Math::min2(pressY_, boxY_), y1 = Math::max2(pressY_, boxY_);
        for (auto& c: curves_)
        {
            if (!c.visible) continue;
            for (auto& k: c.keys)
            {
                const float x = timeToX(k.time), y = valueToY(k.value);
                if (x >= x0 && x <= x1 && y >= y0 && y <= y1) k.selected = true;
            }
        }
    }
    if (reduce_ && keyExists({ dragCurve_, dragKey_ }))
    {
        ct::Vector<KeyState> one;
        one.push_back({ { dragCurve_, dragKey_ }, {} });
        selectOnly(one);
    }
    const bool changed = selectionDiffers();
    endKeyDrag();
    selBefore_.clear();
    selGesture_ = reduce_ = boxPress_ = boxing_ = false;
    markDirty();
    if (changed) keySelectionChanged.emit();
}

// Escape during a drag: the keys and the selection as they were when the button went down. The keys that had moved
// are told again, as they were told on the way.
void CurveEditor::cancelGesture()
{
    ct::Vector<KeyState> back;
    for (const KeyState& u: undo_)
    {
        if (!keyExists(u.ref)) continue;
        CurveKey& k = curves_[u.ref.curve].keys[u.ref.key];
        const bool differs = k.time != u.was.time || k.value != u.was.value || k.tanInX != u.was.tanInX || k.tanInY != u.was.tanInY ||
                k.tanOutX != u.was.tanOutX || k.tanOutY != u.was.tanOutY;
        const bool moved = dragTangent_ ? differs : k.time != u.was.time || k.value != u.was.value;
        k = u.was;
        if (moved) back.push_back(u);
    }
    selectOnly(selBefore_);
    endKeyDrag();
    selBefore_.clear();
    selGesture_ = reduce_ = boxPress_ = boxing_ = false;
    markDirty();
    WidgetApp& app = WidgetApp::instance();
    for (size_t i = back.size(); i > 0; --i)
    {
        const CurveKeyRef r = back[i - 1].ref;
        if (!keyExists(r)) continue;
        const CurveKey& k = curves_[r.curve].keys[r.key];
        if (app.emitGone(this, onKeyChanged, r.curve, r.key, static_cast<float>(k.time), k.value)) return;
    }
}

void CurveEditor::deleteSelected()
{
    ct::Vector<KeyState> picked;
    listSelected(picked, true);
    if (onKeyRemoved.empty())
    {
        // nobody to tell key by key: one pass for each curve
        for (auto& c: curves_)
        {
            if (!c.visible) continue;
            ct::Vector<int> gaps;
            size_t to = 0;
            for (size_t i = 0; i < c.keys.size(); ++i)
            {
                if (!c.keys[i].selected) c.keys[to++] = c.keys[i];
                else if (gaps.empty() || gaps.back() != static_cast<int>(to))
                    gaps.push_back(static_cast<int>(to));
            }
            while (c.keys.size() > to) c.keys.pop_back();
            for (int g: gaps)
            {
                autoTangents(c, g - 1);
                autoTangents(c, g);
            }
        }
        markDirty();
    }
    else
    {
        WidgetApp& app = WidgetApp::instance();
        for (size_t i = picked.size(); i > 0; --i)
        {
            const CurveKeyRef r = picked[i - 1].ref;
            if (!keyExists(r) || !curves_[r.curve].keys[r.key].selected) continue; // (a handler changed them)
            const uint32_t seen = app.deletions();
            removeKey(r.curve, r.key);
            if (app.hasGone(this, seen)) return;
        }
    }
    keySelectionChanged.emit();
}

void CurveEditor::onKeyPress(KeyEvent& e)
{
    if (!multi_ || !focused_ || !isEnabledInTree() || e.alt) return;
    if (e.key == ig::retained::Key::Escape)
    {
        if (selGesture_)
        {
            e.consumed = true;
            cancelGesture();
            return;
        }
        ct::Vector<KeyState> now;
        listSelected(now, false);
        if (now.empty()) return;
        e.consumed = true;
        selectOnly({});
        keySelectionChanged.emit();
        return;
    }
    const bool all = e.ctrl && e.key == ig::retained::Key::A;
    const bool fit = !e.ctrl && e.key == ig::retained::Key::F;
    const bool remove = !e.ctrl && (e.key == ig::retained::Key::Delete || e.key == ig::retained::Key::Backspace);
    int across = 0, up = 0;
    if (!e.ctrl)
    {
        if (e.key == ig::retained::Key::Left) across = -1;
        else if (e.key == ig::retained::Key::Right)
            across = 1;
        else if (e.key == ig::retained::Key::Up)
            up = 1;
        else if (e.key == ig::retained::Key::Down)
            up = -1;
    }
    if (!all && !fit && !remove && !across && !up) return;
    ct::Vector<KeyState> picked;
    listSelected(picked, true);
    if (!all && !fit && picked.empty()) return;
    e.consumed = true;
    if (selGesture_) return; // (not under the pointer's feet)
    if (fit) fitView();
    else if (all)
    {
        listSelected(selBefore_, false);
        selectAllKeys();
        const bool changed = selectionDiffers();
        selBefore_.clear();
        if (changed) keySelectionChanged.emit();
    }
    else if (remove)
        deleteSelected();
    else
    {
        const float stepT = snapTime_ > 0 ? snapTime_ : fabsf(viewMaxT_ - viewMinT_) * 0.01f;
        const float stepV = snapValue_ > 0 ? snapValue_ : fabsf(viewMaxV_ - viewMinV_) * 0.01f;
        if (!Math::isFinite(stepT) || !Math::isFinite(stepV)) return;
        collectMoved();
        if (moveGroup(static_cast<double>(stepT) * across, stepV * static_cast<float>(up))) return;
        drag_.clear();
        undo_.clear();
    }
}

void CurveEditor::paintSelectionBox(PaintContext& ctx, const Rect& b) const
{
    const float x0 = Math::max2(Math::min2(pressX_, boxX_), b.x), x1 = Math::min2(Math::max2(pressX_, boxX_), b.x + b.w);
    const float y0 = Math::max2(Math::min2(pressY_, boxY_), b.y), y1 = Math::min2(Math::max2(pressY_, boxY_), b.y + b.h);
    if (!(x1 > x0 && y1 > y0)) return;
    const Color c = Theme::instance().selectionColor;
    ctx.fill.SetColor(c.r, c.g, c.b, static_cast<uint8_t>(c.a / 2));
    ctx.fillRect(x0, y0, x1 - x0, y1 - y0);
    ctx.fill.SetColor(c.r, c.g, c.b, 230);
    ctx.fillRect(x0, y0, x1 - x0, 1);
    ctx.fillRect(x0, y1 - 1, x1 - x0, 1);
    ctx.fillRect(x0, y0, 1, y1 - y0);
    ctx.fillRect(x1 - 1, y0, 1, y1 - y0);
}

void CurveEditor::onMouseScroll(MouseEvent& e)
{
    float mx = e.x, my = e.y;
    float tAtMouse = xToTime(mx);
    float vAtMouse = yToValue(my);

    if (e.scrollY == 0.0f) return;
    float zoomFactor = (e.scrollY > 0) ? 0.9f : 1.1f;

    // Each axis stops where the float it is told in runs out, or where there is nothing more to see.
    const auto zoom = [zoomFactor](float& lo, float& hi, float at)
    {
        const float newLo = at + (lo - at) * zoomFactor, newHi = at + (hi - at) * zoomFactor;
        const float span = newHi - newLo;
        const float least = Math::max2(1e-6f, Math::max2(fabsf(newLo), fabsf(newHi)) * 1e-5f);
        if (zoomFactor < 1.0f ? !(span > least) : !(span < 1e12f)) return;
        lo = newLo;
        hi = newHi;
    };
    zoom(viewMinT_, viewMaxT_, tAtMouse);
    zoom(viewMinV_, viewMaxV_, vAtMouse);

    markDirty();
    e.consumed = true;
}

void CurveEditor::paint(PaintContext& ctx)
{
    if (!visible_) return;
    Rect b = absoluteRect();

    ctx.pushClip(b);

    // Background
    ctx.fill.SetColor(bgColor_.r, bgColor_.g, bgColor_.b, bgColor_.a);
    ctx.fillRect(b.x, b.y, b.w, b.h);

    paintGrid(ctx, b);
    paintCurves(ctx, b);
    paintKeys(ctx, b);
    if (showPlayhead_) paintPlayhead(ctx, b);
    if (boxing_) paintSelectionBox(ctx, b);

    // Border
    ctx.fill.SetColor(50, 52, 58, 255);
    ctx.fillRect(b.x, b.y, b.w, 1);
    ctx.fillRect(b.x, b.y + b.h - 1, b.w, 1);
    ctx.fillRect(b.x, b.y, 1, b.h);
    ctx.fillRect(b.x + b.w - 1, b.y, 1, b.h);

    ctx.popClip();

    Widget::paint(ctx);
}

void CurveEditor::paintGrid(PaintContext& ctx, const Rect& b)
{
    auto niceStep = [](float range, int maxLines) -> float
    {
        float rough = range / maxLines;
        float mag = std::pow(10.0f, std::floor(std::log10(rough)));
        float norm = rough / mag;
        if (norm < 1.5f) return mag;
        if (norm < 3.5f) return 2 * mag;
        if (norm < 7.5f) return 5 * mag;
        return 10 * mag;
    };

    float tStep = niceStep(viewMaxT_ - viewMinT_, 10);
    float vStep = niceStep(viewMaxV_ - viewMinV_, 8);

    // Time grid (vertical lines)
    float tStart = std::floor(viewMinT_ / tStep) * tStep;
    int tLeft = stepLimit(tStart, viewMaxT_, tStep, pixelCap(b.w));
    for (float t = tStart; tLeft > 0 && t <= viewMaxT_; t += tStep, --tLeft)
    {
        float x = timeToX(t);
        if (x < b.x + 40 || x > b.x + b.w - 40) continue;

        bool isZero = std::fabs(t) < tStep * 0.01f;
        ctx.fill.SetColor(isZero ? 80 : 45, isZero ? 80 : 47, isZero ? 80 : 52, 255);
        ctx.fillRect(x, b.y, 1, b.h - 24);

        char buf[16];
        numtext::cformat(buf, sizeof(buf), "%.2g", t);
        float ascG = setupFont(ctx, Color(120, 122, 128, 200), 10.0f);
        ctx.font.Print(buf, x - 8, b.y + b.h - 4);
    }

    // Value grid (horizontal lines)
    float vStart = std::floor(viewMinV_ / vStep) * vStep;
    int vLeft = stepLimit(vStart, viewMaxV_, vStep, pixelCap(b.h));
    for (float v = vStart; vLeft > 0 && v <= viewMaxV_; v += vStep, --vLeft)
    {
        float y = valueToY(v);
        if (y < b.y || y > b.y + b.h - 24) continue;

        bool isZero = std::fabs(v) < vStep * 0.01f;
        ctx.fill.SetColor(isZero ? 80 : 45, isZero ? 80 : 47, isZero ? 80 : 52, 255);
        ctx.fillRect(b.x + 40, y, b.w - 80, 1);

        char buf[16];
        numtext::cformat(buf, sizeof(buf), "%.2g", v);
        float ascV = setupFont(ctx, Color(120, 122, 128, 200), 10.0f);
        ctx.font.Print(buf, b.x + 4, y - 5 + ascV);
    }
}

void CurveEditor::paintCurves(PaintContext& ctx, const Rect& b)
{
    int segments = std::max(60, static_cast<int>(b.w / 3));

    for (int ci = 0; ci < (int) curves_.size(); ++ci)
    {
        auto& c = curves_[ci];
        if (!c.visible || c.keys.size() < 2) continue;

        Color col = c.color;
        float prevX = 0, prevY = 0;
        bool first = true;

        for (int s = 0; s <= segments; ++s)
        {
            float t = viewMinT_ + (viewMaxT_ - viewMinT_) * (float(s) / segments);
            float v = evaluate(ci, t);
            float x = timeToX(t);
            float y = valueToY(v);

            if (!first)
            {
                float dx = x - prevX, dy = y - prevY;
                float len = std::sqrt(dx * dx + dy * dy);
                if (len > 0.5f)
                {
                    float thick = 1.5f;
                    float nx = -dy / len * thick * 0.5f;
                    float ny = dx / len * thick * 0.5f;
                    ctx.fill.SetColor(col.r, col.g, col.b, col.a);
                    ctx.fillTriangle(prevX + nx, prevY + ny, prevX - nx, prevY - ny, x - nx,
                            y - ny);
                    ctx.fillTriangle(prevX + nx, prevY + ny, x - nx, y - ny, x + nx, y + ny);
                }
            }
            prevX = x;
            prevY = y;
            first = false;
        }
    }
}

void CurveEditor::paintKeys(PaintContext& ctx, const Rect& b)
{
    for (int ci = 0; ci < (int) curves_.size(); ++ci)
    {
        auto& c = curves_[ci];
        if (!c.visible) continue;

        // More keys than pixels across cannot be told apart: one diamond for each 3 pixels each way then
        const int cols = static_cast<int>(Math::sane(b.w / 3.0f, 1.0f, 1.0f, 4096.0f)) + 1, rows = static_cast<int>(Math::sane(b.h / 3.0f, 1.0f, 1.0f, 4096.0f)) + 1;
        const bool crowded = static_cast<float>(c.keys.size()) > b.w;
        taken_.clear();
        if (crowded) taken_.resize(static_cast<size_t>(cols) * static_cast<size_t>(rows), 0);

        for (int ki = 0; ki < (int) c.keys.size(); ++ki)
        {
            auto& k = c.keys[ki];
            float kx = timeToX(k.time);
            if (!k.selected && (kx < b.x - 8.0f || kx > b.x + b.w + 8.0f)) continue;
            float ky = valueToY(k.value);
            if (crowded && !k.selected)
            {
                const int col = static_cast<int>(Math::sane((kx - b.x) / 3.0f, 0.0f, 0.0f, static_cast<float>(cols - 1)));
                const int row = static_cast<int>(Math::sane((ky - b.y) / 3.0f, 0.0f, 0.0f, static_cast<float>(rows - 1)));
                unsigned char& cell = taken_[static_cast<size_t>(row) * static_cast<size_t>(cols) + static_cast<size_t>(col)];
                if (cell) continue;
                cell = 1;
            }

            // Tangent handles (only for selected keys)
            if (k.selected)
            {
                float tix = timeToX(k.time + k.tanInX);
                float tiy = valueToY(k.value + k.tanInY);
                float tox = timeToX(k.time + k.tanOutX);
                float toy = valueToY(k.value + k.tanOutY);

                ctx.fill.SetColor(c.color.r, c.color.g, c.color.b, 120);
                ctx.fillTriangle(tix - 0.5f, tiy, tix + 0.5f, tiy, kx + 0.5f, ky);
                ctx.fillTriangle(tix - 0.5f, tiy, kx - 0.5f, ky, kx + 0.5f, ky);
                ctx.fillTriangle(kx - 0.5f, ky, kx + 0.5f, ky, tox + 0.5f, toy);
                ctx.fillTriangle(kx - 0.5f, ky, tox - 0.5f, toy, tox + 0.5f, toy);

                ctx.fill.SetColor(c.color.r, c.color.g, c.color.b, 200);
                ctx.fillCircle(tix, tiy, 3);
                ctx.fillCircle(tox, toy, 3);
            }

            // Key diamond
            float ds = k.selected ? 6.0f : 5.0f;
            float ods = ds + 1.0f;
            Color oc(255, 255, 255, k.selected ? 255 : 80);
            ctx.fill.SetColor(oc.r, oc.g, oc.b, oc.a);
            ctx.fillTriangle(kx, ky - ods, kx + ods, ky, kx, ky + ods);
            ctx.fillTriangle(kx, ky - ods, kx, ky + ods, kx - ods, ky);

            Color kc = k.selected ? Color(255, 200, 60, 255) : c.color;
            ctx.fill.SetColor(kc.r, kc.g, kc.b, kc.a);
            ctx.fillTriangle(kx, ky - ds, kx + ds, ky, kx, ky + ds);
            ctx.fillTriangle(kx, ky - ds, kx, ky + ds, kx - ds, ky);
        }
    }
}

void CurveEditor::paintPlayhead(PaintContext& ctx, const Rect& b)
{
    float x = timeToX(playhead_);
    if (x < b.x + 40 || x > b.x + b.w - 40) return;

    ctx.fill.SetColor(255, 80, 80, 200);
    ctx.fillRect(x, b.y, 1, b.h - 24);
    ctx.fill.SetColor(255, 80, 80, 220);
    ctx.fillTriangle(x - 5, b.y, x + 5, b.y, x, b.y + 8);
}
