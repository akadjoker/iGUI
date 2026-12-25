#pragma once

#include "Signal.hpp"
#include "Widget.hpp"
#include <ct/vector.hpp>
#include <igui/widgets/String.hpp>

namespace ig
{
namespace retained
{
// ═════════════════════════════════════════════════════════════════════════════
//  StepSequencer — a grid of steps, a row for each sound and a column for each
//  step of the bar (a drum machine)
//
//  Interaction: a click turns a step on or off, dragging carries that over the
//  steps passed, the right button erases, the wheel over a step that is on
//  changes how hard it hits; arrows move, Space turns on or off, Delete erases
// ═════════════════════════════════════════════════════════════════════════════

class StepSequencer : public Widget
{
public:
    IG_WIDGET_CLASS(StepSequencer, Widget);

    StepSequencer(int rows = 4, int steps = 16);

    /// @brief Set how many rows and steps there are (up to 1024 each); what fits of the old pattern stays.
    void setSize(int rows, int steps);
    int rowCount() const
    {
        return static_cast<int>(rows_.size());
    }
    int stepCount() const
    {
        return steps_;
    }
    void setRowName(int row, const String& name);
    const String& rowName(int row) const;
    void setRowColor(int row, const Color& color);

    /// @brief Set how hard a step hits (0..1); 0 is off. It emits nothing: only what the user does is a signal.
    void setStep(int row, int step, float velocity);
    /// @brief How hard a step hits; 0 when it is off or there is no such step.
    float step(int row, int step) const;
    /// @brief Turn every step off.
    void clear();

    /// @brief How many steps make a beat (4): the beats are told apart by their shade.
    void setStepsPerBeat(int steps);
    int stepsPerBeat() const
    {
        return stepsPerBeat_;
    }
    /// @brief The step being heard, drawn lit; -1 for none.
    void setPlayStep(int step);
    int playStep() const
    {
        return playStep_;
    }
    /// @brief How hard a step turned on by a click hits (0.8).
    void setDefaultVelocity(float velocity);
    float defaultVelocity() const
    {
        return defaultVelocity_;
    }
    /// @brief The width of the names on the left; 0 hides them.
    void setNameWidth(float width);
    float nameWidth() const
    {
        return nameWidth_;
    }

    /// @brief The user changed a step: row, step, how hard it hits now (0: off).
    Signal<int, int, float> onStepChanged;
    /// @brief The user clicked the name of a row.
    Signal<int> onRowClicked;

    Vec2f sizeHint() const override;
    void paint(PaintContext& ctx) override;
    void onMousePress(MouseEvent& e) override;
    void onMouseMove(MouseEvent& e) override;
    void onMouseRelease(MouseEvent& e) override;
    void onMouseScroll(MouseEvent& e) override;
    void onKeyPress(KeyEvent& e) override;

private:
    struct Row
    {
        String name;
        Color color;
        bool hasColor = false;
        ElideMemo memo;
    };
    float names() const;
    bool cellAt(float x, float y, int& row, int& step) const;
    void change(int row, int step, float velocity);

    ct::Vector<Row> rows_;
    ct::Vector<float> velocities_; // row by row
    int steps_ = 0;
    int stepsPerBeat_ = 4;
    int playStep_ = -1;
    int cursorRow_ = 0, cursorStep_ = 0;
    int lastRow_ = -1, lastStep_ = -1; // the step the drag was over
    int paintButton_ = -1;             // the button that is dragging
    float paintValue_ = 0.0f;
    float defaultVelocity_ = 0.8f;
    float nameWidth_ = 72.0f;
};

// ═════════════════════════════════════════════════════════════════════════════
//  EqualizerCurve — the bands of an equalizer over a logarithmic frequency axis,
//  with the curve they make together
//
//  Interaction: drag a band to change its frequency and gain, the wheel over it
//  changes its width (Q), a double click on it puts its gain back to 0, a double
//  click elsewhere asks for a new band, Delete asks for the selected one to go
// ═════════════════════════════════════════════════════════════════════════════

struct EqBand
{
    enum class Type
    {
        Peak,
        LowShelf,
        HighShelf,
        LowCut, // lets the high ones through: no gain
        HighCut // lets the low ones through: no gain
    };
    Type type = Type::Peak;
    float frequency = 1000.0f; // Hz
    float gain = 0.0f;         // dB
    float q = 0.707f;
    bool enabled = true;
};

class EqualizerCurve : public Widget
{
public:
    IG_WIDGET_CLASS(EqualizerCurve, Widget);

    EqualizerCurve();

    /// @brief Add a band and return its index.
    int addBand(const EqBand& band);
    void removeBand(int index);
    void clearBands();
    int bandCount() const
    {
        return static_cast<int>(bands_.size());
    }
    /// @brief Change a band. It emits nothing: only what the user does is a signal.
    void setBand(int index, const EqBand& band);
    /// @brief A band; a default one when there is no such index.
    EqBand band(int index) const;
    void setSelectedBand(int index);
    int selectedBand() const
    {
        return selected_;
    }

    /// @brief The sample rate of the filters (48000).
    void setSampleRate(float rate);
    float sampleRate() const
    {
        return sampleRate_;
    }
    /// @brief The gain at the top and at the bottom of the view (18 dB).
    void setGainRange(float db);
    float gainRange() const
    {
        return range_;
    }
    void setCurveColor(const Color& color);

    /// @brief The gain in dB of all the enabled bands together at a frequency, as the filters of the RBJ cookbook give it.
    float responseAt(float frequency) const;

    /// @brief The user changed a band.
    Signal<int> onBandChanged;
    Signal<int> onBandSelected;
    /// @brief The user asks for a band at a frequency and a gain: the application adds it.
    Signal<float, float> onAddRequested;
    /// @brief The user asks for a band to go: the application removes it.
    Signal<int> onRemoveRequested;

    Vec2f sizeHint() const override
    {
        return { 420, 180 };
    }
    void paint(PaintContext& ctx) override;
    void onMousePress(MouseEvent& e) override;
    void onMouseMove(MouseEvent& e) override;
    void onMouseRelease(MouseEvent& e) override;
    void onMouseScroll(MouseEvent& e) override;
    void onMouseLeave() override;
    void onKeyPress(KeyEvent& e) override;

private:
    struct Filter // a biquad, its first coefficient 1
    {
        double b0, b1, b2, a1, a2;
    };
    Filter filterOf(const EqBand& band) const;
    static double powerOf(const Filter& f, double cosine);
    static bool hasGain(const EqBand& band);
    static EqBand sound(EqBand band, const EqBand& keep);
    float xOf(const Rect& b, float frequency) const;
    float frequencyAt(const Rect& b, float x) const;
    float yOf(const Rect& b, float db) const;
    float gainAt(const Rect& b, float y) const;
    int bandAt(float x, float y) const;
    void rebuild(float width);
    void changed();

    ct::Vector<EqBand> bands_;
    ct::Vector<Filter> filters_;
    ct::Vector<float> curve_; // dB, one for each two pixels
    ct::Vector<Vec2> points_; // scratch of paint
    float curveWidth_ = -1.0f;
    float sampleRate_ = 48000.0f;
    float range_ = 18.0f;
    Color curveColor_;
    bool hasCurveColor_ = false;
    int selected_ = -1, hovered_ = -1, dragging_ = -1;
    float grabX_ = 0.0f, grabY_ = 0.0f;
};

// ═════════════════════════════════════════════════════════════════════════════
//  Spectrogram — the spectrum over time, the newest on the right: each column is
//  a spectrum, its colour how strong each frequency is
//
//  The picture is one texture used as a ring: a new column writes its own pixels,
//  whatever the length of the history. It needs the texture functions of the
//  WidgetApp; without them only the background is drawn.
// ═════════════════════════════════════════════════════════════════════════════

class Spectrogram : public Widget
{
public:
    IG_WIDGET_CLASS(Spectrogram, Widget);

    enum class Palette
    {
        Heat, // black, purple, red, orange, white
        Ice,  // black, blue, cyan, white
        Gray
    };

    Spectrogram();
    ~Spectrogram() override;

    /// @brief Add a spectrum: how strong each frequency is in dB, evenly spaced from 0 to half the sample rate.
    void pushColumn(const float* decibels, int count);
    void clear();
    /// @brief How many columns are kept (16 to 2048, 512); changing it clears.
    void setHistory(int columns);
    int history() const
    {
        return columns_;
    }
    /// @brief How many columns there are now.
    int columnCount() const
    {
        return filled_;
    }
    /// @brief The dB drawn darkest and brightest (-90, 0).
    void setRange(float low, float high);
    float rangeLow() const
    {
        return low_;
    }
    float rangeHigh() const
    {
        return high_;
    }
    void setSampleRate(float rate);
    float sampleRate() const
    {
        return sampleRate_;
    }
    /// @brief Space the frequencies as they are heard (true) or evenly. It takes effect on the columns that come after.
    void setLogFrequency(bool on);
    bool logFrequency() const
    {
        return log_;
    }
    void setPalette(Palette palette);
    Palette palette() const
    {
        return palette_;
    }
    void setShowLabels(bool on);
    bool showLabels() const
    {
        return labels_;
    }
    /// @brief The frequency drawn at a height of the widget (0 the top, 1 the bottom).
    float frequencyAt(float ratio) const;
    /// @brief The colour a strength is drawn with.
    Color colorOf(float decibels) const;

    Vec2f sizeHint() const override
    {
        return { 420, 160 };
    }
    void paint(PaintContext& ctx) override;

private:
    static constexpr int kRows = 256;
    void makeColors();
    void release();

    ct::Vector<unsigned char> pixels_; // RGBA, columns_ x kRows; empty until the first column
    uint32_t colors_[256];
    TextureHandle texture_{ 0 };
    bool stale_ = false; // the texture is older than the pixels
    int columns_ = 512;
    int next_ = 0, filled_ = 0;
    float low_ = -90.0f, high_ = 0.0f;
    float sampleRate_ = 48000.0f;
    bool log_ = true;
    bool labels_ = true;
    Palette palette_ = Palette::Heat;
};

// ═════════════════════════════════════════════════════════════════════════════
//  BalanceWheel — a colour balance wheel with a level under it: the lift, the
//  gamma or the gain of a colour grade (three of them side by side)
//
//  Interaction: drag in the wheel to push the balance (Shift: ten times finer),
//  drag the bar for the level, a double click puts either back
// ═════════════════════════════════════════════════════════════════════════════

class BalanceWheel : public Widget
{
public:
    IG_WIDGET_CLASS(BalanceWheel, Widget);

    explicit BalanceWheel(const String& label = "");

    struct Rgb
    {
        float r = 0.0f, g = 0.0f, b = 0.0f;
    };

    void setLabel(const String& label);
    const String& label() const
    {
        return label_;
    }
    /// @brief Set where the balance is: x and y inside the unit circle, red on the right. It emits nothing.
    void setBalance(float x, float y);
    float balanceX() const
    {
        return x_;
    }
    float balanceY() const
    {
        return y_;
    }
    /// @brief The balance as what each channel gets more or less of (-1..1): they add up to 0.
    Rgb balance() const;
    /// @brief Set the balance from the three channels; what they have in common is left out.
    void setBalance(const Rgb& rgb);

    /// @brief The range of the level and where a double click puts it (-1, 1, 0).
    void setLevelRange(float low, float high, float neutral);
    void setLevel(float level);
    float level() const
    {
        return level_;
    }
    /// @brief Put the balance and the level back. It emits nothing.
    void reset();

    /// @brief The user changed the balance or the level.
    Signal<> onChanged;
    /// @brief A drag ended, or a double click put something back: one step of an undo.
    Signal<> onCommitted;

    Vec2f sizeHint() const override
    {
        return { 140, 180 };
    }
    void paint(PaintContext& ctx) override;
    void onMousePress(MouseEvent& e) override;
    void onMouseMove(MouseEvent& e) override;
    void onMouseRelease(MouseEvent& e) override;

private:
    enum class Part
    {
        None,
        Wheel,
        Level
    };
    void place(const Rect& b, float& cx, float& cy, float& radius, Rect& bar) const;
    Part partAt(float x, float y) const;
    bool moveTo(float x, float y);
    void setLevelAt(float x);

    String label_;
    float x_ = 0.0f, y_ = 0.0f;
    float low_ = -1.0f, high_ = 1.0f, neutral_ = 0.0f, level_ = 0.0f;
    Part dragging_ = Part::None;
    bool moved_ = false; // the drag changed something
    float lastX_ = 0.0f, lastY_ = 0.0f;
};

} // namespace retained
} // namespace ig
