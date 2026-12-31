#include "StudioWidgets.hpp"
#include "Theme.hpp"
#include "WidgetApp.hpp"

namespace ig
{
namespace retained
{
namespace
{
Color faded(Color c, float k)
{
    c.a = static_cast<uint8_t>(static_cast<float>(c.a) * Math::clamp(k, 0.0f, 1.0f));
    return c;
}
Color mixed(const Color& a, const Color& b, float t)
{
    const auto channel = [t](uint8_t x, uint8_t y) { return static_cast<uint8_t>(static_cast<float>(x) + (static_cast<float>(y) - static_cast<float>(x)) * t); };
    return Color(channel(a.r, b.r), channel(a.g, b.g), channel(a.b, b.b), channel(a.a, b.a));
}
// The text ready to print at a size: its ascender
float useFont(PaintContext& ctx, const Color& color, float size)
{
    ctx.font.SetFontSize(size);
    ctx.font.SetBatch(&ctx.text);
    ctx.font.SetColor(color);
    return ctx.font.GetAscender();
}
String hertz(float f)
{
    char s[24];
    if (f >= 1000.0f) snprintf(s, sizeof s, "%gk", static_cast<double>(f / 1000.0f));
    else snprintf(s, sizeof s, "%g", static_cast<double>(f));
    return String(s);
}
constexpr float kLowest = 20.0f; // Hz: where a logarithmic axis starts
const float kMarks[] = { 50.0f, 100.0f, 200.0f, 500.0f, 1000.0f, 2000.0f, 5000.0f, 10000.0f, 20000.0f };
} // namespace

// ═════════════════════════════════════════════════════════════════════════════
//  StepSequencer
// ═════════════════════════════════════════════════════════════════════════════

StepSequencer::StepSequencer(int rows, int steps)
{
    acceptsFocus_ = true;
    setSize(rows, steps);
}

void StepSequencer::setSize(int rows, int steps)
{
    rows = Math::clamp(rows, 1, 1024);
    steps = Math::clamp(steps, 1, 1024);
    if (rows == rowCount() && steps == steps_) return;
    ct::Vector<float> to;
    to.resize(static_cast<size_t>(rows) * static_cast<size_t>(steps), 0.0f);
    for (int r = 0; r < Math::min2(rows, rowCount()); ++r)
        for (int s = 0; s < Math::min2(steps, steps_); ++s)
            to[static_cast<size_t>(r) * static_cast<size_t>(steps) + static_cast<size_t>(s)] = step(r, s);
    velocities_.swap(to);
    rows_.resize(static_cast<size_t>(rows));
    steps_ = steps;
    cursorRow_ = Math::min2(cursorRow_, rows - 1);
    cursorStep_ = Math::min2(cursorStep_, steps - 1);
    if (playStep_ >= steps) playStep_ = -1;
    paintButton_ = -1;
    markDirty();
    invalidateLayout();
}

void StepSequencer::setRowName(int row, const String& name)
{
    if (row < 0 || row >= rowCount()) return;
    rows_[static_cast<size_t>(row)].name = name;
    rows_[static_cast<size_t>(row)].memo = ElideMemo();
    markDirty();
}

const String& StepSequencer::rowName(int row) const
{
    static const String none;
    return row < 0 || row >= rowCount() ? none : rows_[static_cast<size_t>(row)].name;
}

void StepSequencer::setRowColor(int row, const Color& color)
{
    if (row < 0 || row >= rowCount()) return;
    rows_[static_cast<size_t>(row)].color = color;
    rows_[static_cast<size_t>(row)].hasColor = true;
    markDirty();
}

void StepSequencer::setStep(int row, int step, float velocity)
{
    if (row < 0 || row >= rowCount() || step < 0 || step >= steps_) return;
    float& v = velocities_[static_cast<size_t>(row) * static_cast<size_t>(steps_) + static_cast<size_t>(step)];
    velocity = Math::sane(velocity, v, 0.0f, 1.0f);
    if (velocity == v) return;
    v = velocity;
    markDirty();
}

float StepSequencer::step(int row, int step) const
{
    if (row < 0 || row >= rowCount() || step < 0 || step >= steps_) return 0.0f;
    return velocities_[static_cast<size_t>(row) * static_cast<size_t>(steps_) + static_cast<size_t>(step)];
}

void StepSequencer::clear()
{
    for (float& v: velocities_) v = 0.0f;
    markDirty();
}

void StepSequencer::setStepsPerBeat(int steps)
{
    stepsPerBeat_ = Math::clamp(steps, 1, 1024);
    markDirty();
}

void StepSequencer::setPlayStep(int step)
{
    if (step < 0 || step >= steps_) step = -1;
    if (step == playStep_) return;
    playStep_ = step;
    markDirty();
}

void StepSequencer::setDefaultVelocity(float velocity)
{
    defaultVelocity_ = Math::sane(velocity, defaultVelocity_, 0.05f, 1.0f);
}

void StepSequencer::setNameWidth(float width)
{
    width = Math::sane(width, nameWidth_, 0.0f, 4096.0f);
    if (nameWidth_ == width) return;
    nameWidth_ = width;
    markDirty();
    invalidateLayout();
}

Widget::Vec2f StepSequencer::sizeHint() const
{
    return { nameWidth_ + static_cast<float>(steps_) * 26.0f, static_cast<float>(rowCount()) * 28.0f };
}

// (the names never take more than half of the widget)
float StepSequencer::names() const
{
    return Math::max2(0.0f, Math::min2(nameWidth_, rect_.w * 0.5f));
}

bool StepSequencer::cellAt(float x, float y, int& row, int& step) const
{
    const Rect b = absoluteRect();
    const float left = names(), w = (b.w - left) / static_cast<float>(steps_), h = b.h / static_cast<float>(rowCount());
    if (!(w > 0.0f) || !(h > 0.0f)) return false;
    const float col = floorf((x - b.x - left) / w), line = floorf((y - b.y) / h);
    if (!(col >= 0.0f && col < static_cast<float>(steps_) && line >= 0.0f && line < static_cast<float>(rowCount()))) return false;
    row = static_cast<int>(line);
    step = static_cast<int>(col);
    return true;
}

void StepSequencer::change(int row, int step, float velocity)
{
    const float before = this->step(row, step);
    setStep(row, step, velocity);
    const float now = this->step(row, step);
    if (now != before) onStepChanged.emit(row, step, now); // (last: a handler may take the widget out of the tree)
}

void StepSequencer::paint(PaintContext& ctx)
{
    if (!visible_) return;
    const Rect b = absoluteRect();
    if (ctx.isClipped(b) || !(b.w > 0.0f) || !(b.h > 0.0f)) return;
    const Theme& t = Theme::instance();
    const bool enabled = isEnabledInTree();
    ctx.pushClip(b);
    ctx.fill.SetColor(t.inputBg);
    ctx.fillRect(b.x, b.y, b.w, b.h);

    const float left = names(), w = (b.w - left) / static_cast<float>(steps_), h = b.h / static_cast<float>(rowCount());
    const Rect clip = ctx.clipRect();
    const int firstRow = Math::clamp(Math::toInt((clip.y - b.y) / h), 0, rowCount() - 1), lastRow = Math::clamp(Math::toInt((clip.y + clip.h - b.y) / h), 0, rowCount() - 1);
    const int firstStep = Math::clamp(Math::toInt((clip.x - b.x - left) / w), 0, steps_ - 1), lastStep = Math::clamp(Math::toInt((clip.x + clip.w - b.x - left) / w), 0, steps_ - 1);
    const float gapX = w > 6.0f ? 1.5f : w > 3.0f ? 0.5f : 0.0f, gapY = h > 6.0f ? 1.5f : h > 3.0f ? 0.5f : 0.0f;
    const float round = Math::min2(3.0f, Math::min2(w, h) * 0.2f);
    const Color off[2] = { mixed(t.inputBg, t.textColor, 0.13f), mixed(t.inputBg, t.textColor, 0.06f) };
    const auto cell = [&](float x, float y, float cw, float ch, const Color& c)
    {
        ctx.fill.SetColor(c);
        if (round >= 1.5f) ctx.fillRoundedRect(x, y, cw, ch, round);
        else ctx.fillRect(x, y, cw, ch);
    };

    for (int r = firstRow; r <= lastRow; ++r)
    {
        Row& row = rows_[static_cast<size_t>(r)];
        const float y = b.y + static_cast<float>(r) * h;
        const Color on = faded(row.hasColor ? row.color : t.focusColor, enabled ? 1.0f : 0.4f);
        for (int s = firstStep; s <= lastStep; ++s)
        {
            const float x = b.x + left + static_cast<float>(s) * w, cw = w - gapX * 2.0f, ch = h - gapY * 2.0f;
            cell(x + gapX, y + gapY, cw, ch, off[(s / stepsPerBeat_) % 2]);
            const float v = step(r, s);
            if (v <= 0.0f) continue;
            // the height is how hard it hits
            const float tall = Math::max2(Math::min2(3.0f, ch), ch * v);
            cell(x + gapX, y + gapY + ch - tall, cw, tall, s == playStep_ ? mixed(on, Color(255, 255, 255, on.a), 0.5f) : faded(on, 0.45f + 0.55f * v));
        }
    }
    if (playStep_ >= firstStep && playStep_ <= lastStep)
    {
        ctx.fill.SetColor(faded(t.textColor, 0.12f));
        ctx.fillRect(b.x + left + static_cast<float>(playStep_) * w, b.y, w, b.h);
    }
    if (left > 8.0f && h >= 8.0f)
    {
        const float asc = useFont(ctx, enabled ? t.textColor : t.textDisabled, Math::min2(t.fontSize, h - 2.0f)), high = ctx.font.GetFontSize();
        for (int r = firstRow; r <= lastRow; ++r)
        {
            Row& row = rows_[static_cast<size_t>(r)];
            if (row.name.empty()) continue;
            const float y = b.y + static_cast<float>(r) * h;
            ctx.printElided(Rect(b.x + 6.0f, y, left - 10.0f, h), row.name, y + (h - high) * 0.5f + asc, asc, row.memo);
        }
    }
    if (focused_)
    {
        ctx.line.SetColor(t.textColor);
        ctx.lineRect(b.x + left + static_cast<float>(cursorStep_) * w, b.y + static_cast<float>(cursorRow_) * h, w, h);
    }
    ctx.popClip();
}

void StepSequencer::onMousePress(MouseEvent& e)
{
    if ((e.button != 0 && e.button != 1) || paintButton_ >= 0) return;
    const Rect b = absoluteRect();
    int row, s;
    if (!cellAt(e.x, e.y, row, s))
    {
        const float line = floorf((e.y - b.y) / (b.h / static_cast<float>(rowCount())));
        if (e.button != 0 || !(e.x >= b.x && e.x < b.x + names() && line >= 0.0f && line < static_cast<float>(rowCount()))) return;
        e.consumed = true;
        onRowClicked.emit(static_cast<int>(line)); // (last)
        return;
    }
    e.consumed = true;
    paintButton_ = e.button;
    paintValue_ = e.button == 1 || step(row, s) > 0.0f ? 0.0f : defaultVelocity_;
    cursorRow_ = lastRow_ = row;
    cursorStep_ = lastStep_ = s;
    markDirty();
    change(row, s, paintValue_); // (last)
}

void StepSequencer::onMouseMove(MouseEvent& e)
{
    if (paintButton_ < 0) return;
    e.consumed = true;
    int row, s;
    if (!cellAt(e.x, e.y, row, s) || (row == lastRow_ && s == lastStep_)) return;
    // A fast move skips steps: every one on the way is painted
    const int fromRow = lastRow_, fromStep = lastStep_, count = Math::max2(abs(row - fromRow), abs(s - fromStep));
    cursorRow_ = lastRow_ = row;
    cursorStep_ = lastStep_ = s;
    markDirty();
    WidgetApp& app = WidgetApp::instance();
    const uint32_t seen = app.deletions();
    for (int k = 1; k <= count; ++k)
    {
        const float t = static_cast<float>(k) / static_cast<float>(count);
        change(fromRow + static_cast<int>(roundf(static_cast<float>(row - fromRow) * t)), fromStep + static_cast<int>(roundf(static_cast<float>(s - fromStep) * t)), paintValue_);
        if (app.hasGone(this, seen)) return;
    }
}

void StepSequencer::onMouseRelease(MouseEvent& e)
{
    if (e.button == paintButton_) paintButton_ = -1;
}

void StepSequencer::onMouseScroll(MouseEvent& e)
{
    int row, s;
    if (e.scrollY == 0.0f || !cellAt(e.x, e.y, row, s) || step(row, s) <= 0.0f) return; // (over the others the wheel is of the ScrollView)
    e.consumed = true;
    change(row, s, Math::clamp(step(row, s) + e.scrollY * 0.05f, 0.05f, 1.0f)); // (last)
}

void StepSequencer::onKeyPress(KeyEvent& e)
{
    if (!focused_ || !isEnabledInTree()) return;
    int row = cursorRow_, s = cursorStep_;
    if (e.key == Key::Left) --s;
    else if (e.key == Key::Right) ++s;
    else if (e.key == Key::Up) --row;
    else if (e.key == Key::Down) ++row;
    else if (e.key == Key::Home) s = 0;
    else if (e.key == Key::End) s = steps_ - 1;
    else if (e.key == Key::Space || e.key == Key::Return || e.key == Key::KPEnter)
    {
        e.consumed = true;
        change(row, s, step(row, s) > 0.0f ? 0.0f : defaultVelocity_); // (last)
        return;
    }
    else if (e.key == Key::Delete || e.key == Key::Backspace)
    {
        e.consumed = true;
        change(row, s, 0.0f); // (last)
        return;
    }
    else
        return;
    e.consumed = true;
    cursorRow_ = Math::clamp(row, 0, rowCount() - 1);
    cursorStep_ = Math::clamp(s, 0, steps_ - 1);
    markDirty();
}

// ═════════════════════════════════════════════════════════════════════════════
//  EqualizerCurve
// ═════════════════════════════════════════════════════════════════════════════

EqualizerCurve::EqualizerCurve()
{
    acceptsFocus_ = true;
}

bool EqualizerCurve::hasGain(const EqBand& band)
{
    return band.type != EqBand::Type::LowCut && band.type != EqBand::Type::HighCut;
}

EqBand EqualizerCurve::sound(EqBand band, const EqBand& keep)
{
    band.frequency = Math::sane(band.frequency, keep.frequency, 10.0f, 100000.0f);
    band.gain = Math::sane(band.gain, keep.gain, -60.0f, 60.0f);
    band.q = Math::sane(band.q, keep.q, 0.1f, 40.0f);
    return band;
}

void EqualizerCurve::changed()
{
    curveWidth_ = -1.0f;
    markDirty();
}

int EqualizerCurve::addBand(const EqBand& band)
{
    bands_.push_back(sound(band, EqBand()));
    changed();
    return bandCount() - 1;
}

void EqualizerCurve::removeBand(int index)
{
    if (index < 0 || index >= bandCount()) return;
    bands_.erase(bands_.begin() + index);
    if (selected_ == index) selected_ = -1;
    else if (selected_ > index) --selected_;
    dragging_ = hovered_ = -1;
    changed();
}

void EqualizerCurve::clearBands()
{
    bands_.clear();
    selected_ = dragging_ = hovered_ = -1;
    changed();
}

void EqualizerCurve::setBand(int index, const EqBand& band)
{
    if (index < 0 || index >= bandCount()) return;
    EqBand& to = bands_[static_cast<size_t>(index)];
    to = sound(band, to);
    changed();
}

EqBand EqualizerCurve::band(int index) const
{
    return index < 0 || index >= bandCount() ? EqBand() : bands_[static_cast<size_t>(index)];
}

void EqualizerCurve::setSelectedBand(int index)
{
    if (index < 0 || index >= bandCount()) index = -1;
    if (index == selected_) return;
    selected_ = index;
    markDirty();
}

void EqualizerCurve::setSampleRate(float rate)
{
    sampleRate_ = Math::sane(rate, sampleRate_, 1000.0f, 1000000.0f);
    changed();
}

void EqualizerCurve::setGainRange(float db)
{
    range_ = Math::sane(db, range_, 1.0f, 100.0f);
    markDirty();
}

void EqualizerCurve::setCurveColor(const Color& color)
{
    curveColor_ = color;
    hasCurveColor_ = true;
    markDirty();
}

EqualizerCurve::Filter EqualizerCurve::filterOf(const EqBand& band) const
{
    // (a filter stops short of half the sample rate, where it would fold)
    const double w = 2.0 * 3.14159265358979323846 * Math::min2(band.frequency, sampleRate_ * 0.49f) / sampleRate_;
    const double c = cos(w), alpha = sin(w) / (2.0 * band.q), a = pow(10.0, band.gain / 40.0), root = 2.0 * sqrt(a) * alpha;
    double b0 = 1.0, b1 = 0.0, b2 = 0.0, a0 = 1.0, a1 = 0.0, a2 = 0.0;
    switch (band.type)
    {
    case EqBand::Type::Peak:
        b0 = 1.0 + alpha * a;
        b1 = a1 = -2.0 * c;
        b2 = 1.0 - alpha * a;
        a0 = 1.0 + alpha / a;
        a2 = 1.0 - alpha / a;
        break;
    case EqBand::Type::LowShelf:
        b0 = a * ((a + 1.0) - (a - 1.0) * c + root);
        b1 = 2.0 * a * ((a - 1.0) - (a + 1.0) * c);
        b2 = a * ((a + 1.0) - (a - 1.0) * c - root);
        a0 = (a + 1.0) + (a - 1.0) * c + root;
        a1 = -2.0 * ((a - 1.0) + (a + 1.0) * c);
        a2 = (a + 1.0) + (a - 1.0) * c - root;
        break;
    case EqBand::Type::HighShelf:
        b0 = a * ((a + 1.0) + (a - 1.0) * c + root);
        b1 = -2.0 * a * ((a - 1.0) + (a + 1.0) * c);
        b2 = a * ((a + 1.0) + (a - 1.0) * c - root);
        a0 = (a + 1.0) - (a - 1.0) * c + root;
        a1 = 2.0 * ((a - 1.0) - (a + 1.0) * c);
        a2 = (a + 1.0) - (a - 1.0) * c - root;
        break;
    case EqBand::Type::LowCut:
        b0 = b2 = (1.0 + c) * 0.5;
        b1 = -(1.0 + c);
        a0 = 1.0 + alpha;
        a1 = -2.0 * c;
        a2 = 1.0 - alpha;
        break;
    case EqBand::Type::HighCut:
        b0 = b2 = (1.0 - c) * 0.5;
        b1 = 1.0 - c;
        a0 = 1.0 + alpha;
        a1 = -2.0 * c;
        a2 = 1.0 - alpha;
        break;
    }
    return { b0 / a0, b1 / a0, b2 / a0, a1 / a0, a2 / a0 };
}

// |H|^2 at the angle that has this cosine
double EqualizerCurve::powerOf(const Filter& f, double cosine)
{
    const double twice = 2.0 * cosine * cosine - 1.0;
    const double top = f.b0 * f.b0 + f.b1 * f.b1 + f.b2 * f.b2 + 2.0 * (f.b0 * f.b1 + f.b1 * f.b2) * cosine + 2.0 * f.b0 * f.b2 * twice;
    const double bottom = 1.0 + f.a1 * f.a1 + f.a2 * f.a2 + 2.0 * (f.a1 + f.a1 * f.a2) * cosine + 2.0 * f.a2 * twice;
    const double power = bottom > 1e-30 ? top / bottom : 1.0;
    return power > 1e-20 ? power : 1e-20; // (-200 dB: a cut lets nothing through at its end)
}

float EqualizerCurve::responseAt(float frequency) const
{
    const float f = Math::sane(frequency, 1000.0f, 0.0f, sampleRate_ * 0.5f);
    const double cosine = cos(2.0 * 3.14159265358979323846 * f / sampleRate_);
    double db = 0.0;
    for (const EqBand& band: bands_)
        if (band.enabled) db += 10.0 * log10(powerOf(filterOf(band), cosine));
    return static_cast<float>(db);
}

float EqualizerCurve::xOf(const Rect& b, float frequency) const
{
    return b.x + b.w * logf(Math::max2(frequency, 1.0f) / kLowest) / logf(sampleRate_ * 0.5f / kLowest);
}

float EqualizerCurve::frequencyAt(const Rect& b, float x) const
{
    const float ratio = b.w > 0.0f ? Math::sane((x - b.x) / b.w, 0.0f, 0.0f, 1.0f) : 0.0f;
    return kLowest * powf(sampleRate_ * 0.5f / kLowest, ratio);
}

float EqualizerCurve::yOf(const Rect& b, float db) const
{
    return b.y + b.h * 0.5f * (1.0f - Math::clamp(db, -range_ * 1.5f, range_ * 1.5f) / range_);
}

float EqualizerCurve::gainAt(const Rect& b, float y) const
{
    return b.h > 0.0f ? Math::sane((1.0f - (y - b.y) / (b.h * 0.5f)) * range_, 0.0f, -range_, range_) : 0.0f;
}

int EqualizerCurve::bandAt(float x, float y) const
{
    const Rect b = absoluteRect();
    int found = -1;
    float nearest = 10.0f * 10.0f;
    for (int i = 0; i < bandCount(); ++i)
    {
        const EqBand& band = bands_[static_cast<size_t>(i)];
        const float dx = x - xOf(b, band.frequency), dy = y - yOf(b, hasGain(band) ? band.gain : 0.0f), d = dx * dx + dy * dy;
        if (d <= nearest)
        {
            nearest = d;
            found = i;
        }
    }
    return found;
}

void EqualizerCurve::rebuild(float width)
{
    if (curveWidth_ == width) return;
    curveWidth_ = width;
    filters_.clear();
    for (const EqBand& band: bands_)
        if (band.enabled) filters_.push_back(filterOf(band));
    const int count = Math::clamp(Math::toInt(width * 0.5f), 2, 4096) + 1;
    curve_.clear();
    const Rect b(0.0f, 0.0f, width, 1.0f);
    for (int i = 0; i < count; ++i)
    {
        const double cosine = cos(2.0 * 3.14159265358979323846 * frequencyAt(b, width * static_cast<float>(i) / static_cast<float>(count - 1)) / sampleRate_);
        double db = 0.0;
        for (const Filter& f: filters_) db += 10.0 * log10(powerOf(f, cosine));
        curve_.push_back(static_cast<float>(db));
    }
}

void EqualizerCurve::paint(PaintContext& ctx)
{
    if (!visible_) return;
    const Rect b = absoluteRect();
    if (ctx.isClipped(b) || !(b.w > 0.0f) || !(b.h > 0.0f)) return;
    const Theme& t = Theme::instance();
    const float strength = isEnabledInTree() ? 1.0f : 0.4f;
    ctx.pushClip(b);
    ctx.fill.SetColor(t.inputBg);
    ctx.fillRect(b.x, b.y, b.w, b.h);

    const Color grid = faded(t.textColor, 0.10f);
    const float small = t.fontSize * 0.8f;
    const float asc = useFont(ctx, faded(t.textColor, 0.45f), small);
    ctx.fill.SetColor(grid);
    float free = b.x;
    for (const float f: kMarks)
    {
        const float x = xOf(b, f);
        if (!(x > b.x && x < b.x + b.w)) continue;
        ctx.fillRect(x, b.y, 1.0f, b.h);
        const String name = hertz(f);
        const float w = ctx.font.GetTextWidth(name.c_str());
        if (b.h < small * 3.0f || x + 3.0f < free || x + 3.0f + w > b.x + b.w) continue;
        ctx.font.Print(name.c_str(), x + 3.0f, b.y + b.h - small - 2.0f + asc);
        free = x + w + 9.0f;
    }
    const float apart = range_ > 30.0f ? 12.0f : range_ > 8.0f ? 6.0f : range_ > 3.0f ? 2.0f : 0.5f;
    for (float db = -floorf(range_ / apart) * apart; db <= range_; db += apart)
    {
        const float y = yOf(b, db);
        ctx.fill.SetColor(db == 0.0f ? faded(t.textColor, 0.25f) : grid);
        ctx.fillRect(b.x, y, b.w, 1.0f);
        if (b.w < 80.0f || y - small < b.y || y > b.y + b.h - small * 1.5f) continue;
        char s[16];
        snprintf(s, sizeof s, db > 0.0f ? "+%g" : "%g", static_cast<double>(db));
        ctx.font.Print(s, b.x + 3.0f, y - small - 1.0f + asc);
    }

    rebuild(b.w);
    const Color color = faded(hasCurveColor_ ? curveColor_ : Color(110, 190, 240, 255), strength);
    const float zero = yOf(b, 0.0f), apartX = b.w / static_cast<float>(curve_.size() - 1);
    points_.clear();
    ctx.fill.SetColor(faded(color, 0.18f));
    for (size_t i = 0; i < curve_.size(); ++i)
    {
        points_.push_back(Vec2(b.x + static_cast<float>(i) * apartX, yOf(b, curve_[i])));
        if (i == 0) continue;
        const float y = (points_[i - 1].y + points_[i].y) * 0.5f, top = Math::min2(y, zero);
        ctx.fillRect(points_[i - 1].x, top, apartX, Math::abs2(y - zero));
    }
    ctx.line.SetColor(color);
    ctx.drawPolyline(points_, 2.0f);

    for (int i = 0; i < bandCount(); ++i)
    {
        const EqBand& band = bands_[static_cast<size_t>(i)];
        const float x = xOf(b, band.frequency), y = yOf(b, hasGain(band) ? band.gain : 0.0f), r = i == hovered_ || i == dragging_ ? 7.0f : 6.0f;
        ctx.fill.SetColor(faded(t.inputBg, 0.9f));
        ctx.fillCircle(x, y, r);
        ctx.fill.SetColor(faded(color, band.enabled ? (i == selected_ ? 1.0f : 0.55f) : 0.2f));
        ctx.fillCircle(x, y, r - 1.5f);
        ctx.line.SetColor(i == selected_ ? faded(t.textColor, strength) : color);
        ctx.lineCircle(x, y, r);
    }
    if (focused_)
    {
        ctx.line.SetColor(t.focusColor);
        ctx.lineRect(b.x, b.y, b.w, b.h);
    }
    ctx.popClip();
}

void EqualizerCurve::onMousePress(MouseEvent& e)
{
    if (e.button != 0) return;
    const Rect b = absoluteRect();
    const int at = bandAt(e.x, e.y);
    e.consumed = true;
    if (e.clickCount == 2)
    {
        dragging_ = -1;
        if (at < 0)
        {
            onAddRequested.emit(frequencyAt(b, e.x), gainAt(b, e.y)); // (last)
            return;
        }
        EqBand& band = bands_[static_cast<size_t>(at)];
        if (!hasGain(band) || band.gain == 0.0f) return;
        band.gain = 0.0f;
        changed();
        onBandChanged.emit(at); // (last)
        return;
    }
    dragging_ = at;
    if (at >= 0)
    {
        const EqBand& band = bands_[static_cast<size_t>(at)];
        grabX_ = e.x - xOf(b, band.frequency);
        grabY_ = e.y - yOf(b, band.gain);
    }
    markDirty();
    if (at == selected_) return;
    selected_ = at;
    onBandSelected.emit(at); // (last)
}

void EqualizerCurve::onMouseMove(MouseEvent& e)
{
    if (dragging_ < 0 || dragging_ >= bandCount())
    {
        const int at = bandAt(e.x, e.y);
        if (at == hovered_) return;
        hovered_ = at;
        markDirty();
        return;
    }
    e.consumed = true;
    const Rect b = absoluteRect();
    EqBand& band = bands_[static_cast<size_t>(dragging_)];
    const float frequency = frequencyAt(b, e.x - grabX_), gain = hasGain(band) ? gainAt(b, e.y - grabY_) : band.gain;
    if (frequency == band.frequency && gain == band.gain) return;
    band.frequency = frequency;
    band.gain = gain;
    changed();
    onBandChanged.emit(dragging_); // (last)
}

void EqualizerCurve::onMouseRelease(MouseEvent& e)
{
    if (e.button != 0 || dragging_ < 0) return;
    dragging_ = -1;
    markDirty();
}

void EqualizerCurve::onMouseLeave()
{
    if (hovered_ >= 0) markDirty();
    hovered_ = -1;
    Widget::onMouseLeave();
}

void EqualizerCurve::onMouseScroll(MouseEvent& e)
{
    const int at = bandAt(e.x, e.y);
    if (at < 0 || e.scrollY == 0.0f) return;
    e.consumed = true;
    EqBand& band = bands_[static_cast<size_t>(at)];
    const float q = Math::sane(band.q * powf(1.15f, e.scrollY), band.q, 0.1f, 40.0f);
    if (q == band.q) return;
    band.q = q;
    changed();
    onBandChanged.emit(at); // (last)
}

void EqualizerCurve::onKeyPress(KeyEvent& e)
{
    if (!focused_ || !isEnabledInTree() || selected_ < 0) return;
    if (e.key == Key::Delete || e.key == Key::Backspace)
    {
        e.consumed = true;
        onRemoveRequested.emit(selected_); // (last)
        return;
    }
    EqBand& band = bands_[static_cast<size_t>(selected_)];
    const EqBand before = band;
    const float size = e.shift ? 0.1f : 1.0f;
    if (e.key == Key::Up && hasGain(band)) band.gain = Math::min2(band.gain + 0.5f * size, range_);
    else if (e.key == Key::Down && hasGain(band)) band.gain = Math::max2(band.gain - 0.5f * size, -range_);
    else if (e.key == Key::Left) band.frequency = Math::max2(band.frequency / powf(2.0f, size / 12.0f), kLowest);
    else if (e.key == Key::Right) band.frequency = Math::min2(band.frequency * powf(2.0f, size / 12.0f), sampleRate_ * 0.5f);
    else return;
    e.consumed = true;
    if (band.gain == before.gain && band.frequency == before.frequency) return;
    changed();
    onBandChanged.emit(selected_); // (last)
}

// ═════════════════════════════════════════════════════════════════════════════
//  Spectrogram
// ═════════════════════════════════════════════════════════════════════════════

Spectrogram::Spectrogram()
{
    makeColors();
}

Spectrogram::~Spectrogram()
{
    release();
}

void Spectrogram::release()
{
    if (texture_) WidgetApp::instance().destroyTexture(texture_);
    texture_ = TextureHandle{ 0 };
}

void Spectrogram::clear()
{
    pixels_.clear();
    next_ = filled_ = 0;
    release();
    markDirty();
}

void Spectrogram::setHistory(int columns)
{
    columns_ = Math::clamp(columns, 16, 2048);
    clear();
}

void Spectrogram::setRange(float low, float high)
{
    low_ = Math::sane(low, low_, -1000.0f, 1000.0f);
    high_ = Math::max2(Math::sane(high, high_, -1000.0f, 1001.0f), low_ + 1.0f);
}

void Spectrogram::setSampleRate(float rate)
{
    sampleRate_ = Math::sane(rate, sampleRate_, 1000.0f, 1000000.0f);
    markDirty();
}

void Spectrogram::setLogFrequency(bool on)
{
    log_ = on;
    markDirty();
}

void Spectrogram::setPalette(Palette palette)
{
    palette_ = palette;
    makeColors();
}

void Spectrogram::setShowLabels(bool on)
{
    labels_ = on;
    markDirty();
}

void Spectrogram::makeColors()
{
    static const Color heat[] = { Color(6, 6, 14, 255), Color(66, 18, 104, 255), Color(170, 38, 96, 255), Color(240, 110, 32, 255), Color(252, 250, 200, 255) };
    static const Color ice[] = { Color(6, 8, 16, 255), Color(18, 44, 112, 255), Color(20, 110, 180, 255), Color(70, 200, 214, 255), Color(240, 255, 255, 255) };
    static const Color gray[] = { Color(8, 8, 8, 255), Color(70, 70, 70, 255), Color(132, 132, 132, 255), Color(194, 194, 194, 255), Color(255, 255, 255, 255) };
    const Color* stops = palette_ == Palette::Heat ? heat : palette_ == Palette::Ice ? ice : gray;
    for (int i = 0; i < 256; ++i)
    {
        const float at = static_cast<float>(i) / 255.0f * 4.0f;
        const int k = Math::min2(static_cast<int>(at), 3);
        const Color c = mixed(stops[k], stops[k + 1], at - static_cast<float>(k));
        const unsigned char rgba[4] = { c.r, c.g, c.b, 255 };
        __builtin_memcpy(&colors_[i], rgba, 4);
    }
}

Color Spectrogram::colorOf(float decibels) const
{
    const float ratio = (Math::sane(decibels, low_, low_, high_) - low_) / (high_ - low_);
    unsigned char rgba[4];
    __builtin_memcpy(rgba, &colors_[Math::clamp(Math::toInt(ratio * 255.0f), 0, 255)], 4);
    return Color(rgba[0], rgba[1], rgba[2], 255);
}

float Spectrogram::frequencyAt(float ratio) const
{
    const float up = 1.0f - Math::sane(ratio, 1.0f, 0.0f, 1.0f), top = sampleRate_ * 0.5f;
    return log_ ? kLowest * powf(top / kLowest, up) : top * up;
}

void Spectrogram::pushColumn(const float* decibels, int count)
{
    if (!decibels || count <= 0) return;
    if (pixels_.empty())
    {
        pixels_.resize(static_cast<size_t>(columns_) * kRows * 4);
        for (size_t i = 0; i < pixels_.size(); i += 4) __builtin_memcpy(&pixels_[i], &colors_[0], 4);
    }
    // Each pixel is the strongest of the frequencies it covers; where a frequency covers many pixels, what is between two of them
    const float top = sampleRate_ * 0.5f, scale = static_cast<float>(count - 1) / top, toIndex = 255.0f / (high_ - low_);
    float lower = frequencyAt(1.0f) * scale;
    const float factor = log_ ? powf(top / kLowest, 1.0f / kRows) : 1.0f, step = log_ ? 0.0f : static_cast<float>(count - 1) / kRows;
    for (int row = kRows - 1; row >= 0; --row)
    {
        const float upper = lower * factor + step;
        const int first = Math::clamp(Math::toInt(ceilf(lower)), 0, count - 1), last = Math::clamp(Math::toInt(upper), 0, count - 1);
        float v = low_;
        if (first <= last && upper - lower >= 1.0f)
            for (int i = first; i <= last; ++i) v = decibels[i] > v ? decibels[i] : v;
        else
        {
            const float at = (lower + upper) * 0.5f;
            const int i = Math::clamp(Math::toInt(at), 0, count - 1), j = Math::min2(i + 1, count - 1);
            const float a = Math::sane(decibels[i], low_, low_, high_), b = Math::sane(decibels[j], low_, low_, high_);
            v = a + (b - a) * Math::clamp(at - static_cast<float>(i), 0.0f, 1.0f);
        }
        const int index = Math::clamp(Math::toInt((Math::sane(v, low_, low_, high_) - low_) * toIndex), 0, 255);
        __builtin_memcpy(&pixels_[(static_cast<size_t>(row) * static_cast<size_t>(columns_) + static_cast<size_t>(next_)) * 4], &colors_[index], 4);
        lower = upper;
    }
    next_ = (next_ + 1) % columns_;
    if (filled_ < columns_) ++filled_;
    stale_ = true;
    markDirty();
}

void Spectrogram::paint(PaintContext& ctx)
{
    if (!visible_) return;
    const Rect b = absoluteRect();
    if (ctx.isClipped(b) || !(b.w > 0.0f) || !(b.h > 0.0f)) return;
    const Theme& t = Theme::instance();
    ctx.pushClip(b);
    ctx.fill.SetColor(colorOf(low_));
    ctx.fillRect(b.x, b.y, b.w, b.h);
    if (filled_ > 0)
    {
        WidgetApp& app = WidgetApp::instance();
        if (!texture_) texture_ = app.uploadTexture(pixels_.data(), columns_, kRows);
        else if (stale_ && !app.updateTexture(texture_, pixels_.data(), columns_, kRows))
        {
            release(); // (no function to replace the pixels: a new texture)
            texture_ = app.uploadTexture(pixels_.data(), columns_, kRows);
        }
        stale_ = false;
        // The oldest column is at next_ when the ring is full: from there to the end of the picture, then from its start.
        // The half column at each end is drawn flat, for the oldest and the newest not to run into each other.
        const float wide = b.w / static_cast<float>(columns_), half = 0.5f / static_cast<float>(columns_);
        const int older = filled_ == columns_ ? columns_ - next_ : 0, newer = filled_ == columns_ ? next_ : filled_;
        const float split = b.x + b.w - static_cast<float>(newer) * wide;
        const auto part = [&](int from, int count, float x)
        {
            if (count <= 0) return;
            const float u0 = static_cast<float>(from) / static_cast<float>(columns_) + half, u1 = static_cast<float>(from + count) / static_cast<float>(columns_) - half;
            const float end = wide * 0.5f, inside = static_cast<float>(count - 1) * wide;
            ctx.drawImage(texture_, Rect(x, b.y, end, b.h), Rect(u0, 0.0f, 0.0f, 1.0f));
            if (count > 1) ctx.drawImage(texture_, Rect(x + end, b.y, inside, b.h), Rect(u0, 0.0f, u1 - u0, 1.0f));
            ctx.drawImage(texture_, Rect(x + end + inside, b.y, end, b.h), Rect(u1, 0.0f, 0.0f, 1.0f));
        };
        if (texture_)
        {
            part(next_, older, b.x);
            part(0, newer, split);
        }
    }
    const float size = t.fontSize * 0.8f;
    if (labels_ && b.h > size * 4.0f && b.w > 60.0f)
    {
        const float asc = useFont(ctx, Color(255, 255, 255, 170), size), top = sampleRate_ * 0.5f;
        float free = b.y + b.h;
        for (const float f: kMarks)
        {
            const float up = log_ ? logf(f / kLowest) / logf(top / kLowest) : f / top, y = b.y + b.h * (1.0f - up);
            if (y - size < b.y || y > free) continue;
            ctx.fill.SetColor(Color(255, 255, 255, 40));
            ctx.fillRect(b.x, y, b.w, 1.0f);
            ctx.font.Print(hertz(f).c_str(), b.x + 3.0f, y - size - 1.0f + asc);
            free = y - size - 4.0f;
        }
    }
    ctx.popClip();
}

// ═════════════════════════════════════════════════════════════════════════════
//  BalanceWheel
// ═════════════════════════════════════════════════════════════════════════════

BalanceWheel::BalanceWheel(const String& label)
        : label_(label)
{
}

void BalanceWheel::setLabel(const String& label)
{
    label_ = label;
    markDirty();
}

bool BalanceWheel::moveTo(float x, float y)
{
    x = Math::sane(x, x_, -1.0e6f, 1.0e6f);
    y = Math::sane(y, y_, -1.0e6f, 1.0e6f);
    const float d = sqrtf(x * x + y * y);
    if (d > 1.0f)
    {
        x /= d;
        y /= d;
    }
    if (x == x_ && y == y_) return false;
    x_ = x;
    y_ = y;
    markDirty();
    return true;
}

void BalanceWheel::setBalance(float x, float y)
{
    moveTo(x, y);
}

// The channels are a third of a turn apart: red on the right, green and blue after it, going up
BalanceWheel::Rgb BalanceWheel::balance() const
{
    const float side = 0.8660254f * y_;
    return { x_, -0.5f * x_ + side, -0.5f * x_ - side };
}

void BalanceWheel::setBalance(const Rgb& rgb)
{
    moveTo((2.0f * rgb.r - rgb.g - rgb.b) / 3.0f, (rgb.g - rgb.b) * 0.57735027f);
}

void BalanceWheel::setLevelRange(float low, float high, float neutral)
{
    low_ = Math::sane(low, low_, -1.0e6f, 1.0e6f);
    high_ = Math::max2(Math::sane(high, high_, -1.0e6f, 1.0e6f), low_);
    neutral_ = Math::sane(neutral, neutral_, low_, high_);
    level_ = Math::clamp(level_, low_, high_);
    markDirty();
}

void BalanceWheel::setLevel(float level)
{
    level = Math::sane(level, level_, low_, high_);
    if (level == level_) return;
    level_ = level;
    markDirty();
}

void BalanceWheel::reset()
{
    x_ = y_ = 0.0f;
    level_ = neutral_;
    markDirty();
}

void BalanceWheel::place(const Rect& b, float& cx, float& cy, float& radius, Rect& bar) const
{
    const float text = label_.empty() ? 0.0f : Theme::instance().fontSize + 6.0f, high = 16.0f;
    radius = Math::max2(0.0f, Math::min2(b.w, b.h - text - high - 4.0f) * 0.5f - 3.0f);
    cx = b.x + b.w * 0.5f;
    cy = b.y + text + 3.0f + radius;
    const float half = Math::max2(0.0f, Math::min2(b.w * 0.5f - 6.0f, Math::max2(radius, 30.0f)));
    bar = Rect(cx - half, Math::max2(b.y, b.y + b.h - high), half * 2.0f, high);
}

BalanceWheel::Part BalanceWheel::partAt(float x, float y) const
{
    float cx, cy, radius;
    Rect bar;
    place(absoluteRect(), cx, cy, radius, bar);
    if (radius > 2.0f && (x - cx) * (x - cx) + (y - cy) * (y - cy) <= radius * radius) return Part::Wheel;
    if (bar.w > 2.0f && x >= bar.x - 6.0f && x <= bar.x + bar.w + 6.0f && y >= bar.y && y <= bar.y + bar.h) return Part::Level;
    return Part::None;
}

void BalanceWheel::setLevelAt(float x)
{
    float cx, cy, radius;
    Rect bar;
    place(absoluteRect(), cx, cy, radius, bar);
    if (bar.w > 0.0f) setLevel(low_ + (high_ - low_) * Math::clamp((x - bar.x) / bar.w, 0.0f, 1.0f));
}

void BalanceWheel::paint(PaintContext& ctx)
{
    if (!visible_) return;
    const Rect b = absoluteRect();
    if (ctx.isClipped(b) || !(b.w > 0.0f) || !(b.h > 0.0f)) return;
    const Theme& t = Theme::instance();
    const bool enabled = isEnabledInTree();
    ctx.pushClip(b);
    float cx, cy, radius;
    Rect bar;
    place(b, cx, cy, radius, bar);
    if (!label_.empty())
    {
        const float asc = useFont(ctx, enabled ? t.textColor : t.textDisabled, t.fontSize), room = Math::max2(b.w - 4.0f, 0.0f);
        const float w = Math::min2(ctx.font.GetTextWidth(label_.c_str()), room);
        ctx.printElided(Rect(b.x + (b.w - w) * 0.5f, b.y, w + 0.5f, b.h), label_, b.y + 2.0f + asc, asc);
    }

    if (radius > 2.0f)
    {
        // Wedges from the dark middle to the colours of the rim, with no soft edges between them; the ring over the rim is soft
        constexpr int kWedges = 48;
        const Color middle = mixed(t.inputBg, Color(0, 0, 0, 255), 0.15f);
        const float strong = enabled ? 0.75f : 0.25f;
        const auto rim = [&](int i)
        {
            const float a = static_cast<float>(i % kWedges) / kWedges * 2.0f * Math::Pi, x = cosf(a), side = 0.8660254f * sinf(a);
            const auto channel = [](float v) { return static_cast<uint8_t>(Math::clamp(0.5f + v * 0.75f, 0.0f, 1.0f) * 255.0f); };
            return mixed(middle, Color(channel(x), channel(-0.5f * x + side), channel(-0.5f * x - side), 255), strong);
        };
        const auto point = [&](int i)
        {
            const float a = static_cast<float>(i % kWedges) / kWedges * 2.0f * Math::Pi;
            return Vec2(cx + cosf(a) * radius, cy - sinf(a) * radius);
        };
        const bool soft = ctx.drawList.antiAliasing();
        ctx.drawList.setAntiAliasing(false);
        Vec2 from = point(0);
        Color fromColor = rim(0);
        for (int i = 1; i <= kWedges; ++i)
        {
            const Vec2 to = point(i);
            const Color toColor = rim(i);
            const Vec2 points[3] = { Vec2(cx, cy), to, from };
            const Color colors[3] = { middle, toColor, fromColor };
            ctx.drawList.addConvexPolyFilledMultiColor(points, colors, 3);
            from = to;
            fromColor = toColor;
        }
        ctx.drawList.setAntiAliasing(soft);
        ctx.drawList.addCircle(Vec2(cx, cy), radius, t.borderColor, 2.0f, 64);
        ctx.fill.SetColor(faded(t.textColor, 0.2f));
        ctx.fillRect(cx - radius, cy, radius * 2.0f, 1.0f);
        ctx.fillRect(cx, cy - radius, 1.0f, radius * 2.0f);

        const float px = cx + x_ * radius, py = cy - y_ * radius;
        ctx.drawList.addLine(Vec2(cx, cy), Vec2(px, py), faded(t.textColor, 0.5f), 1.0f);
        ctx.drawList.addCircle(Vec2(px, py), 6.0f, Color(0, 0, 0, 200), 1.5f);
        ctx.drawList.addCircle(Vec2(px, py), 5.0f, enabled ? Color(255, 255, 255, 255) : t.textDisabled, dragging_ == Part::Wheel ? 2.5f : 1.5f);
    }

    if (bar.w > 2.0f)
    {
        const auto at = [&](float v) { return bar.x + (high_ > low_ ? (v - low_) / (high_ - low_) : 0.5f) * bar.w; };
        const float y = bar.y + bar.h * 0.5f, zero = at(neutral_), x = at(level_);
        ctx.fill.SetColor(t.inputBg);
        ctx.fillRoundedRect(bar.x, y - 2.0f, bar.w, 4.0f, 2.0f);
        ctx.fill.SetColor(enabled ? t.focusColor : t.textDisabled);
        ctx.fillRect(Math::min2(zero, x), y - 2.0f, Math::abs2(x - zero), 4.0f);
        ctx.fill.SetColor(faded(t.textColor, 0.4f));
        ctx.fillRect(zero - 0.5f, y - 5.0f, 1.0f, 10.0f);
        ctx.fill.SetColor(enabled ? t.textColor : t.textDisabled);
        ctx.fillCircle(x, y, dragging_ == Part::Level ? 6.0f : 5.0f);
    }
    ctx.popClip();
}

void BalanceWheel::onMousePress(MouseEvent& e)
{
    if (e.button != 0) return;
    const Part part = partAt(e.x, e.y);
    if (part == Part::None) return;
    e.consumed = true;
    if (e.clickCount == 2)
    {
        dragging_ = Part::None;
        const bool moved = part == Part::Wheel ? x_ != 0.0f || y_ != 0.0f : level_ != neutral_;
        if (!moved) return;
        if (part == Part::Wheel) x_ = y_ = 0.0f;
        else level_ = neutral_;
        markDirty();
        if (WidgetApp::instance().emitGone(this, onChanged)) return;
        onCommitted.emit(); // (last)
        return;
    }
    dragging_ = part;
    moved_ = false;
    lastX_ = e.x;
    lastY_ = e.y;
    markDirty();
    // In the wheel the balance moves by as much as the pointer does: a press alone does not spoil a grade
    if (part == Part::Wheel) return;
    const float before = level_;
    setLevelAt(e.x);
    if (level_ == before) return;
    moved_ = true;
    onChanged.emit(); // (last)
}

void BalanceWheel::onMouseMove(MouseEvent& e)
{
    if (dragging_ == Part::None) return;
    e.consumed = true;
    if (dragging_ == Part::Level)
    {
        const float before = level_;
        setLevelAt(e.x);
        if (level_ == before) return;
        moved_ = true;
        onChanged.emit(); // (last)
        return;
    }
    float cx, cy, radius;
    Rect bar;
    place(absoluteRect(), cx, cy, radius, bar);
    const float fine = (e.shift ? 0.1f : 1.0f) / Math::max2(radius, 1.0f), dx = (e.x - lastX_) * fine, dy = (lastY_ - e.y) * fine;
    lastX_ = e.x;
    lastY_ = e.y;
    if (!moveTo(x_ + dx, y_ + dy)) return;
    moved_ = true;
    onChanged.emit(); // (last)
}

void BalanceWheel::onMouseRelease(MouseEvent& e)
{
    if (e.button != 0 || dragging_ == Part::None) return;
    dragging_ = Part::None;
    markDirty();
    if (moved_) onCommitted.emit(); // (last)
}

} // namespace retained
} // namespace ig
