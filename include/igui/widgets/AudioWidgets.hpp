#pragma once

#include "Signal.hpp"
#include "Widget.hpp"
#include <cmath>
#include <ct/vector.hpp>
#include <igui/widgets/String.hpp>

namespace ig
{
namespace retained
{
// ═════════════════════════════════════════════════════════════════════════════
//  Knob — Rotary knob control (270° arc style)
//
//  Interaction: drag up/down, double-click reset, scroll to nudge
// ═════════════════════════════════════════════════════════════════════════════

class Knob : public Widget
{
public:
    IG_WIDGET_CLASS(Knob, Widget);

    Knob();

    /// @brief Set the knob value.
    void setValue(float v);
    /// @brief Get the current value.
    float value() const
    {
        return value_;
    }
    /// @brief Get the value normalised to 0..1.
    float normalised() const
    {
        return (max_ - min_ > 0) ? (value_ - min_) / (max_ - min_) : 0.f;
    }

    /// @brief Set the min/max range.
    void setRange(float mn, float mx)
    {
        min_ = mx < mn ? mx : mn;
        max_ = mx < mn ? mn : mx;
        setValue(value_);
    }
    /// @brief Set the default value for double-click reset.
    void setDefault(float v)
    {
        default_ = v;
    }
    /// @brief Get the minimum value.
    float minimum() const
    {
        return min_;
    }
    /// @brief Get the maximum value.
    float maximum() const
    {
        return max_;
    }

    /// @brief Set the display label.
    void setLabel(const String& l)
    {
        label_ = l;
        markDirty();
    }
    /// @brief Get the current label.
    const String& label() const
    {
        return label_;
    }

    /// @brief Text shown under the dial. Empty prints the raw value; set it (from
    /// onChanged, say) to read "90%", "C" or "440 Hz" the way the immediate-mode
    /// knob's displayText reads.
    void setValueText(const String& t)
    {
        valueText_ = t;
        markDirty();
    }
    /// @brief Get the text shown under the dial.
    const String& valueText() const
    {
        return valueText_;
    }

    /// @brief Set the arc color. Until one is set the knob follows the theme
    /// accent, so no colour is fixed here: the voice picks it.
    void setArcColor(const Color& c)
    {
        arcColor_ = c;
        hasArcColor_ = true;
        markDirty();
    }
    /// @brief Forget the colour set with setArcColor and follow the theme again.
    void clearArcColor()
    {
        hasArcColor_ = false;
        markDirty();
    }
    /// @brief Set the track background color.
    void setTrackColor(const Color& c)
    {
        trackColor_ = c;
        markDirty();
    }
    /// @brief Set the background color. The cap is shaded from this colour up to
    /// a lighter top, so one colour is enough for a domed body.
    void setBgColor(const Color& c)
    {
        setBodyColors(lighten(c, 0.45f), c);
    }
    /// @brief Set the cap colours: the bright top and the dark bottom.
    void setBodyColors(const Color& top, const Color& bottom)
    {
        bodyTopColor_ = top;
        bgColor_ = bottom;
        markDirty();
    }
    /// @brief Set the thin ring drawn around the cap.
    void setRimColor(const Color& c)
    {
        rimColor_ = c;
        markDirty();
    }
    /// @brief Set the colour of the needle and its tip dot.
    void setIndicatorColor(const Color& c)
    {
        indicatorColor_ = c;
        markDirty();
    }
    /// @brief Set whether to show the numeric value.
    void setShowValue(bool s)
    {
        showValue_ = s;
        markDirty();
    }
    /// @brief Set the drag sensitivity.
    void setSensitivity(float s)
    {
        sensitivity_ = s;
    }

    /// @brief Emitted when the value changes.
    Signal<float> onChanged;

    Vec2f sizeHint() const override
    {
        return { 56, 72 };
    }
    void paint(PaintContext& ctx) override;
    void onMousePress(MouseEvent& e) override;
    void onMouseMove(MouseEvent& e) override;
    void onMouseRelease(MouseEvent& e) override;
    void onMouseScroll(MouseEvent& e) override;

private:
    float value_ = 0.5f, min_ = 0.f, max_ = 1.f, default_ = 0.5f;
    float sensitivity_ = 120.f;
    String label_;
    String valueText_;
    bool showValue_ = true;
    Color arcColor_ = Color(96, 212, 255, 255);
    bool hasArcColor_ = false;
    Color trackColor_ = Color(52, 58, 82, 255);
    Color bgColor_ = Color(34, 36, 44, 255);
    Color bodyTopColor_ = Color(58, 62, 74, 255);
    Color rimColor_ = Color(78, 84, 100, 255);
    Color indicatorColor_ = Color(240, 243, 250, 255);
    bool dragging_ = false;
    float dragStartY_ = 0.f, dragStartV_ = 0.f;

    /// @brief Mix a colour toward white, for the lit top of the cap.
    static Color lighten(const Color& c, float amount)
    {
        return Color(static_cast<uint8_t>(c.r + (255 - c.r) * amount),
                static_cast<uint8_t>(c.g + (255 - c.g) * amount),
                static_cast<uint8_t>(c.b + (255 - c.b) * amount), 255);
    }

    // Open at the bottom, like every hardware pot: 270 degrees from the lower
    // left, which is also where the immediate-mode knob starts.
    static constexpr float kStartAngle = 135.0f * (3.14159265f / 180.0f);
    static constexpr float kSweep = 270.0f * (3.14159265f / 180.0f);
};

// ═════════════════════════════════════════════════════════════════════════════
//  Fader — mixer fader: a recessed groove with a cap that is pushed along it
//
//  Interaction: press anywhere (a finger never lands on the cap) and the cap
//  follows; a press on the cap keeps the gap it landed with, so it does not
//  jump under the hand. A vertical fader reads upwards.
// ═════════════════════════════════════════════════════════════════════════════

class Fader : public Widget
{
public:
    IG_WIDGET_CLASS(Fader, Widget);

    Fader();

    /// @brief Set the fader value (clamped to the range).
    void setValue(float v);
    /// @brief Get the current value.
    float value() const
    {
        return value_;
    }
    /// @brief Get the value normalised to 0..1.
    float normalised() const
    {
        return (max_ - min_ > 0) ? (value_ - min_) / (max_ - min_) : 0.f;
    }
    /// @brief Get the minimum value.
    float minimum() const
    {
        return min_;
    }
    /// @brief Get the maximum value.
    float maximum() const
    {
        return max_;
    }

    /// @brief Set the min/max range.
    void setRange(float mn, float mx)
    {
        min_ = mx < mn ? mx : mn;
        max_ = mx < mn ? mn : mx;
        setValue(value_);
    }
    /// @brief Set vertical (reads upwards) or horizontal (reads left to right).
    void setOrientation(LayoutDir dir)
    {
        if (orientation_ == dir) return;
        orientation_ = dir;
        markDirty();
        invalidateLayout();
    }
    /// @brief Get the orientation.
    LayoutDir orientation() const
    {
        return orientation_;
    }

    /// @brief Set the display label, drawn under the control.
    void setLabel(const String& l)
    {
        label_ = l;
        markDirty();
    }
    /// @brief Get the current label.
    const String& label() const
    {
        return label_;
    }

    /// @brief Text shown under the control. Empty prints the raw value; set it
    /// (from onChanged, say) to read "-6 dB" or "L50" the way the application
    /// wants it.
    void setValueText(const String& t)
    {
        valueText_ = t;
        markDirty();
    }
    /// @brief Get the text shown under the control.
    const String& valueText() const
    {
        return valueText_;
    }

    /// @brief Set the accent of the filled part and of the line across the cap.
    /// Until one is set the fader follows the theme accent, so no colour is
    /// fixed here: the application picks it.
    void setFillColor(const Color& c)
    {
        fillColor_ = c;
        hasFillColor_ = true;
        markDirty();
    }
    /// @brief Forget the colour set with setFillColor and follow the theme again.
    void clearFillColor()
    {
        hasFillColor_ = false;
        markDirty();
    }
    /// @brief Set the colour of the recessed groove.
    void setTrackColor(const Color& c)
    {
        trackColor_ = c;
        markDirty();
    }
    /// @brief Set the colour of the cap, which is shaded from it.
    void setCapColor(const Color& c)
    {
        capColor_ = c;
        markDirty();
    }
    /// @brief Set whether to show the numeric value under the control.
    void setShowValue(bool s)
    {
        showValue_ = s;
        markDirty();
    }
    /// @brief Set whether to draw the marks down the side of the groove.
    void setShowTicks(bool s)
    {
        showTicks_ = s;
        markDirty();
    }

    /// @brief Emitted when the value changes.
    Signal<float> onChanged;

    Vec2f sizeHint() const override;
    void paint(PaintContext& ctx) override;
    void onMousePress(MouseEvent& e) override;
    void onMouseMove(MouseEvent& e) override;
    void onMouseRelease(MouseEvent& e) override;
    void onMouseScroll(MouseEvent& e) override;

private:
    // The part of the widget the control itself occupies, without the rows the
    // value and the label take underneath, measured from the given origin. The
    // painter passes the absolute rect; the pointer arrives in the widget's own
    // coordinates, so the interaction passes a rect at the origin.
    Rect bodyRect(const Rect& origin) const;
    Rect localBody() const;
    // Where the middle of the cap is, for a normalised value.
    float capCentre(const Rect& body, float norm) const;
    // Everything a press or a drag needs: the geometry of the body.
    float trackThickness(const Rect& body) const;
    float travel(const Rect& body) const;
    // Moves the value to wherever the pointer is, keeping the grab offset.
    void updateFromPointer(float localX, float localY);

    float min_ = 0.f, max_ = 1.f, value_ = 0.5f;
    LayoutDir orientation_ = LayoutDir::Vertical;
    String label_;
    String valueText_;
    bool showValue_ = true;
    bool showTicks_ = true;
    Color fillColor_ = Color(96, 212, 255, 255);
    bool hasFillColor_ = false;
    Color trackColor_ = Color(55, 55, 58, 255);
    Color capColor_ = Color(60, 60, 65, 255);
    bool dragging_ = false;
    // Gap between the pointer and the middle of the cap when the press landed
    // on the cap; zero for a press anywhere else, which jumps the cap there.
    float grabOffset_ = 0.f;
};

// ═════════════════════════════════════════════════════════════════════════════
//  LinearKnob — Horizontal/vertical slider with thumb
// ═════════════════════════════════════════════════════════════════════════════

class LinearKnob : public Widget
{
public:
    IG_WIDGET_CLASS(LinearKnob, Widget);

    LinearKnob();

    /// @brief Set the slider value.
    void setValue(float v);
    /// @brief Get the current value.
    float value() const
    {
        return value_;
    }
    /// @brief Get the value normalised to 0..1.
    float normalised() const
    {
        return (max_ - min_ > 0) ? (value_ - min_) / (max_ - min_) : 0.f;
    }

    /// @brief Set the min/max range.
    void setRange(float mn, float mx)
    {
        min_ = mx < mn ? mx : mn;
        max_ = mx < mn ? mn : mx;
        setValue(value_);
    }
    /// @brief Set the default value for double-click reset.
    void setDefault(float v)
    {
        default_ = v;
    }
    /// @brief Set the display label.
    void setLabel(const String& l)
    {
        label_ = l;
        markDirty();
    }
    /// @brief Set vertical or horizontal orientation.
    void setOrientation(bool vertical)
    {
        if (vertical_ == vertical) return;
        vertical_ = vertical;
        markDirty();
        invalidateLayout();
    }
    /// @brief Set the fill color.
    void setFillColor(const Color& c)
    {
        fillColor_ = c;
        markDirty();
    }
    /// @brief Set the track background color.
    void setTrackColor(const Color& c)
    {
        trackColor_ = c;
        markDirty();
    }
    /// @brief Set the thumb color.
    void setThumbColor(const Color& c)
    {
        thumbColor_ = c;
        markDirty();
    }
    /// @brief Set whether to show the numeric value.
    void setShowValue(bool s)
    {
        showValue_ = s;
        markDirty();
    }

    /// @brief Emitted when the value changes.
    Signal<float> onChanged;

    Vec2f sizeHint() const override;
    void paint(PaintContext& ctx) override;
    void onMousePress(MouseEvent& e) override;
    void onMouseMove(MouseEvent& e) override;
    void onMouseRelease(MouseEvent& e) override;
    void onMouseScroll(MouseEvent& e) override;

private:
    float value_ = 0.5f, min_ = 0.f, max_ = 1.f, default_ = 0.5f;
    bool vertical_ = false;
    String label_;
    bool showValue_ = true;
    Color fillColor_ = Color(100, 180, 240, 255);
    Color trackColor_ = Color(40, 44, 52, 255);
    Color thumbColor_ = Color(220, 222, 228, 255);
    bool dragging_ = false;
    float dragStart_ = 0.f, dragStartV_ = 0.f;
    Rect trackRect() const;
};

// ═════════════════════════════════════════════════════════════════════════════
//  ADSRWidget — Attack / Decay / Sustain / Release envelope editor
// ═════════════════════════════════════════════════════════════════════════════

class ADSRWidget : public Widget
{
public:
    IG_WIDGET_CLASS(ADSRWidget, Widget);

    ADSRWidget();

    /// @brief Set the attack time in seconds.
    void setAttack(float s)
    {
        a_ = max2(0.001f, s);
        markDirty();
    }
    /// @brief Set the decay time in seconds.
    void setDecay(float s)
    {
        d_ = max2(0.001f, s);
        markDirty();
    }
    /// @brief Set the sustain level (0..1).
    void setSustain(float v)
    {
        s_ = clamp(v, 0.0f, 1.0f);
        markDirty();
    }
    /// @brief Set the release time in seconds.
    void setRelease(float s)
    {
        r_ = max2(0.001f, s);
        markDirty();
    }
    /// @brief Set all ADSR envelope parameters at once.
    void setADSR(float a, float d, float s, float r);

    /// @brief Get the attack time.
    float attack() const
    {
        return a_;
    }
    /// @brief Get the decay time.
    float decay() const
    {
        return d_;
    }
    /// @brief Get the sustain level.
    float sustain() const
    {
        return s_;
    }
    /// @brief Get the release time.
    float release() const
    {
        return r_;
    }

    /// @brief Set the envelope line color.
    void setLineColor(const Color& c)
    {
        lineColor_ = c;
        markDirty();
    }
    /// @brief Set the envelope fill color.
    void setFillColor(const Color& c)
    {
        fillColor_ = c;
        markDirty();
    }
    /// @brief Set the background color.
    void setBgColor(const Color& c)
    {
        bgColor_ = c;
        markDirty();
    }
    /// @brief Set the drag handle color.
    void setHandleColor(const Color& c)
    {
        handleColor_ = c;
        markDirty();
    }
    /// @brief Set whether to show ADSR labels.
    void setShowLabels(bool s)
    {
        showLabels_ = s;
        markDirty();
    }

    /// @brief Emitted when any envelope parameter changes.
    Signal<float, float, float, float> onChanged;

    Vec2f sizeHint() const override
    {
        return { 260, 120 };
    }
    void paint(PaintContext& ctx) override;
    void onMousePress(MouseEvent& e) override;
    void onMouseMove(MouseEvent& e) override;
    void onMouseRelease(MouseEvent& e) override;

private:
    struct Points
    {
        float x0, y0, x1, y1, x2, y2, x3, y3, x4, y4;
    };
    Points computePoints(const Rect& area) const;
    int hitHandle(float mx, float my) const;

    float a_ = 0.05f, d_ = 0.10f, s_ = 0.70f, r_ = 0.20f;
    Color lineColor_ = Color(100, 200, 240, 255);
    Color fillColor_ = Color(100, 200, 240, 50);
    Color bgColor_ = Color(20, 24, 30, 255);
    Color handleColor_ = Color(255, 255, 255, 220);
    bool showLabels_ = true;
    int dragging_ = -1;
    static constexpr float kHandleR = 5.0f;
};

// ═════════════════════════════════════════════════════════════════════════════
//  VUMeter — Multi-channel volume meter with peak hold
// ═════════════════════════════════════════════════════════════════════════════

class VUMeter : public Widget
{
public:
    IG_WIDGET_CLASS(VUMeter, Widget);

    enum class Orientation
    {
        Vertical,
        Horizontal
    };

    VUMeter();

    /// @brief Set the number of meter channels.
    void setChannelCount(int n);
    /// @brief Get the number of channels.
    int channelCount() const
    {
        return static_cast<int>(levels_.size());
    }
    /// @brief Set the level for a channel (0..1).
    void setLevel(int ch, float level);
    /// @brief Get the level for a channel.
    float level(int ch) const;
    /// @brief Update peak hold and decay animations.
    void update(float dt);

    /// @brief Set vertical or horizontal orientation.
    void setOrientation(Orientation o)
    {
        if (orient_ == o) return;
        orient_ = o;
        markDirty();
        invalidateLayout();
    }
    /// @brief Get the current orientation.
    Orientation orientation() const
    {
        return orient_;
    }
    /// @brief Set whether to show the dB scale.
    void setShowScale(bool s)
    {
        if (showScale_ == s) return;
        showScale_ = s;
        markDirty();
        invalidateLayout();
    }
    /// @brief Enable or disable peak hold indicators.
    void setPeakHold(bool p)
    {
        peakHold_ = p;
        markDirty();
    }
    /// @brief Set the peak decay rate.
    void setPeakDecayRate(float r)
    {
        peakDecay_ = r;
    }
    /// @brief Set the spacing between channel bars.
    void setBarSpacing(int s)
    {
        if (barSpacing_ == s) return;
        barSpacing_ = s;
        markDirty();
        invalidateLayout();
    }

    Vec2f sizeHint() const override;
    void paint(PaintContext& ctx) override;

private:
    struct Channel
    {
        float level = 0.f, peak = 0.f, peakTimer = 0.f;
    };
    ct::Vector<Channel> levels_;
    Orientation orient_ = Orientation::Vertical;
    bool showScale_ = true;
    bool peakHold_ = true;
    float peakDecay_ = 0.5f;
    int barSpacing_ = 4;

    void paintChannel(PaintContext& ctx, const Rect& bar, const Channel& ch) const;
};

// ═════════════════════════════════════════════════════════════════════════════
//  SpectrumAnalyzer — Frequency spectrum bar display
// ═════════════════════════════════════════════════════════════════════════════

class SpectrumAnalyzer : public Widget
{
public:
    IG_WIDGET_CLASS(SpectrumAnalyzer, Widget);

    SpectrumAnalyzer();

    /// @brief Set the number of frequency bins.
    void setBinCount(int n);
    /// @brief Get the number of frequency bins.
    int binCount() const
    {
        return static_cast<int>(bins_.size());
    }
    /// @brief Set bin magnitudes from raw data.
    void setMagnitudes(const float* magnitudes, int count);
    /// @brief Update peak hold and smoothing.
    void update(float dt);

    /// @brief Set custom frequency labels for the x-axis.
    void setFreqLabels(const float* freqs, int count);
    /// @brief Set the sample rate for frequency display.
    void setSampleRate(float sr)
    {
        sampleRate_ = sr;
        markDirty();
    }

    /// @brief Enable logarithmic frequency scale.
    void setLogFrequency(bool l)
    {
        logFreq_ = l;
        markDirty();
    }
    /// @brief Set whether to show frequency labels.
    void setShowLabels(bool s)
    {
        showLabels_ = s;
        markDirty();
    }
    /// @brief Enable or disable peak hold.
    void setPeakHold(bool p)
    {
        peakHold_ = p;
        markDirty();
    }
    /// @brief Set the peak decay rate.
    void setPeakDecay(float r)
    {
        peakDecay_ = r;
    }
    /// @brief Set the magnitude smoothing factor.
    void setSmoothing(float s)
    {
        smoothing_ = s;
    }
    /// @brief Set the low and high gradient bar colors.
    void setBarColor(const Color& lo, const Color& hi)
    {
        colorLow_ = lo;
        colorHigh_ = hi;
        markDirty();
    }
    /// @brief Set the background color.
    void setBgColor(const Color& c)
    {
        bgColor_ = c;
        markDirty();
    }
    /// @brief Set the spacing between bars.
    void setBarSpacing(int s)
    {
        barSpacing_ = s;
        markDirty();
    }

    Vec2f sizeHint() const override
    {
        return { 300, 140 };
    }
    void paint(PaintContext& ctx) override;

private:
    struct Bin
    {
        float value = 0.f, peak = 0.f, peakTimer = 0.f;
    };
    ct::Vector<Bin> bins_;
    ct::Vector<float> freqLabels_;
    float sampleRate_ = 44100.f;
    bool logFreq_ = false;
    bool showLabels_ = true;
    bool peakHold_ = true;
    float peakDecay_ = 1.2f;
    float smoothing_ = 0.7f;
    int barSpacing_ = 2;
    Color colorLow_ = Color(80, 200, 100, 255);
    Color colorHigh_ = Color(220, 60, 50, 255);
    Color bgColor_ = Color(18, 20, 26, 255);
};

// ═════════════════════════════════════════════════════════════════════════════
//  WaveformView — Audio waveform display with zoom/pan/scrub
// ═════════════════════════════════════════════════════════════════════════════

class WaveformView : public Widget
{
public:
    IG_WIDGET_CLASS(WaveformView, Widget);

    WaveformView();

    /// @brief Load audio sample data for display.
    void setSamples(const float* data, int count, int channels = 1, float sampleRate = 44100.f);
    /// @brief Clear all loaded sample data.
    void clearSamples();
    /// @brief Get the total number of samples.
    int sampleCount() const
    {
        return sampleCount_;
    }
    /// @brief Get the number of audio channels.
    int channels() const
    {
        return channels_;
    }
    /// @brief Get the sample rate in Hz.
    float sampleRate() const
    {
        return sampleRate_;
    }

    /// @brief Set the playhead position (0..1).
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

    /// @brief Set the loop region boundaries (0..1).
    void setLoopRegion(float start, float end);
    /// @brief Clear the loop region.
    void clearLoop()
    {
        hasLoop_ = false;
        markDirty();
    }

    /// @brief Set the visible time range (0..1).
    void setViewRange(float start, float end);
    /// @brief Get the view range start.
    float viewStart() const
    {
        return viewStart_;
    }
    /// @brief Get the view range end.
    float viewEnd() const
    {
        return viewEnd_;
    }
    /// @brief Reset view to show the full waveform.
    void resetView()
    {
        viewStart_ = 0.f;
        viewEnd_ = 1.f;
        markDirty();
    }

    /// @brief Set the waveform color.
    void setWaveColor(const Color& c)
    {
        waveColor_ = c;
        markDirty();
    }
    /// @brief Set the background color.
    void setBgColor(const Color& c)
    {
        bgColor_ = c;
        markDirty();
    }
    /// @brief Set the playhead line color.
    void setPlayheadColor(const Color& c)
    {
        playheadColor_ = c;
        markDirty();
    }
    /// @brief Set whether to show the centre line.
    void setShowCentreLine(bool s)
    {
        showCentre_ = s;
        markDirty();
    }

    /// @brief Emitted when the user scrubs the playhead.
    Signal<float> onScrub;

    Vec2f sizeHint() const override
    {
        return { 300, 100 };
    }
    void paint(PaintContext& ctx) override;
    void onMousePress(MouseEvent& e) override;
    void onMouseMove(MouseEvent& e) override;
    void onMouseRelease(MouseEvent& e) override;
    void onMouseScroll(MouseEvent& e) override;

protected:
    struct EnvPair
    {
        float mn, mx;
    };
    void buildEnvelope(ct::Vector<EnvPair>& env, int ch, float vs, float ve, int pw) const;

private:
    EnvPair peakBetween(int ch, int s0, int s1) const;
    ct::Vector<EnvPair> env_;
    // The peaks of each block of samples, and of each block of those blocks: channel by channel, one after another
    static constexpr int kPeakBlock = 64;
    ct::Vector<EnvPair> peaks_[3];

    ct::Vector<float> samples_;
    int sampleCount_ = 0, channels_ = 1;
    float sampleRate_ = 44100.f;
    float playhead_ = 0.f;
    bool hasLoop_ = false;
    float loopStart_ = 0.f, loopEnd_ = 1.f;
    float viewStart_ = 0.f, viewEnd_ = 1.f;
    Color waveColor_ = Color(100, 200, 120, 255);
    Color bgColor_ = Color(20, 24, 28, 255);
    Color playheadColor_ = Color(255, 200, 80, 255);
    bool showCentre_ = true;
    bool dragging_ = false, panning_ = false;
    float panStartX_ = 0.f, panVS_ = 0.f, panVE_ = 0.f;
};

// ═════════════════════════════════════════════════════════════════════════════
//  PianoRoll — Piano keyboard + note grid editor
// ═════════════════════════════════════════════════════════════════════════════

struct PianoNote
{
    int pitch;
    float start;
    float length;
    float velocity = 0.8f; ///< 0 to 1, how hard the note is played; the notes added without one have 0.8
};

/// A piano roll. How many notes it draws: only the notes whose row and time reach into the visible part, one by one (six
/// rectangles each), while the roll has no more notes than half the cells it shows (a cell is a pixel column of a pitch row,
/// the columns counted up to 4096). With more notes than that it draws what they cover: the notes that start in the same cell
/// are one (from the first start to the last end, at the loudest velocity), the cells of a row that touch are one run, and a run
/// is drawn as a note; and the velocity lane draws a bar for each pixel column (the tallest) when it has more than two notes for
/// each column. So a frame is bounded by the pixels on screen, whatever the number of notes. A note being dragged is always
/// drawn as a note, on top. A run that holds a selected note is drawn as a selected one.
class PianoRoll : public Widget
{
public:
    IG_WIDGET_CLASS(PianoRoll, Widget);

    PianoRoll();

    /// @brief Add a note to the roll (velocity 0.8).
    void addNote(int pitch, float start, float length);
    /// @brief Add a note with a velocity (0 to 1; NaN gives the default 0.8).
    void addNote(int pitch, float start, float length, float velocity);
    /// @brief Set the velocity of a note, 0 to 1 (NaN and bad indices do nothing).
    void setNoteVelocity(int idx, float velocity);
    /// @brief Draw the notes more or less opaque by their velocity (a note of velocity 1 as it is drawn
    ///        now, one of 0 at about a third of its opacity). Default false: all the notes alike.
    void setShowVelocity(bool on)
    {
        showVelocity_ = on;
        markDirty();
    }
    bool showVelocity() const
    {
        return showVelocity_;
    }
    /// @brief Show a velocity lane: a strip along the bottom of the roll, under the notes, with one bar at the
    ///        start of each note (in view in time, whatever its pitch) as high as the note's velocity. The
    ///        mouse sets velocities in it: pressing or dragging sets the velocity of the notes whose bar is under
    ///        the pointer, the height of the pointer in the lane being the value (the top is 1, the bottom 0),
    ///        and a drag across several bars paints them, each with the height the pointer had at its place
    ///        (the pointer's path between two mouse events is followed, so a fast drag skips none). While the
    ///        button is down the velocities in notes() are already the new ones and the roll shows them, and
    ///        nothing is emitted; when the button goes up onNoteVelocityChanged says each note that ended with
    ///        another velocity, once. With multiSelect the bars of the selected notes are in the colour of the
    ///        selected notes, and with several selected a press on the bar of one of them moves the velocities of
    ///        all of them by the same amount (that bar going to the pointer's height), each kept within 0 to 1,
    ///        and no other note is touched. Default false: the roll is drawn and answers exactly as without it.
    void setShowVelocityLane(bool on)
    {
        showLane_ = on;
        markDirty();
    }
    bool showVelocityLane() const
    {
        return showLane_;
    }
    /// @brief The height of the velocity lane in pixels (10 to 10000, 60 by default; NaN keeps the old one).
    ///        It is never more than half the height of the roll (and none at all when that is under 10 pixels).
    void setVelocityLaneHeight(float h)
    {
        laneH_ = Math::sane(h, laneH_, 10.0f, 10000.0f);
        markDirty();
    }
    float velocityLaneHeight() const
    {
        return laneH_;
    }
    /// @brief Select several notes and edit them together, as in the piano roll of a DAW. Default false: the roll is
    ///        drawn and answers as without it, and takes no keys. Switching it off forgets the selection.
    ///        With it on: a press on a note that is not selected selects it alone, on a selected one keeps the set so
    ///        that all of them are dragged (a click that moves nothing leaves only that one); Ctrl toggles a note, Shift
    ///        adds it; Ctrl or Shift and a left drag from an empty place draws a box that adds the notes it touches (and
    ///        such a click without a drag does nothing). A plain press on an empty place puts a note, as before, and it
    ///        becomes the selection. Dragging a selected note moves (or, by its right end, resizes) all of them by the
    ///        same amounts. The roll takes the focus and these keys: Delete or Backspace removes the selection, Ctrl+A
    ///        selects all, Ctrl+D repeats the selection right after itself, the arrows move it by a quarter of a beat or
    ///        a semitone (Shift+Up or Down: an octave), Escape puts a drag back, or else clears the selection.
    void setMultiSelect(bool on);
    bool multiSelect() const
    {
        return multi_;
    }
    /// @brief The indices of the selected notes, ascending (out is emptied first).
    void selectedNotes(ct::Vector<int>& out) const;
    /// @brief Select these notes and no others (bad indices are ignored; no signal; nothing without multiSelect).
    void setSelectedNotes(const ct::Vector<int>& indices);
    bool isNoteSelected(int idx) const
    {
        return idx >= 0 && static_cast<size_t>(idx) < sel_.size() && sel_[static_cast<size_t>(idx)] != 0;
    }
    int selectedNoteCount() const
    {
        return selCount_;
    }
    /// @brief Select every note (no signal; nothing without multiSelect).
    void selectAllNotes();
    /// @brief Select nothing (no signal).
    void clearNoteSelection();

    /// @brief Remove a note by index.
    void removeNote(int idx);
    /// @brief Remove all notes.
    void clearNotes();
    /// @brief Get the list of notes.
    const ct::Vector<PianoNote>& notes() const
    {
        return notes_;
    }

    /// @brief Set the visible pitch range (MIDI note numbers).
    void setPitchRange(int lo, int hi);
    /// @brief Set the visible time range in beats.
    void setTimeRange(float startBeat, float endBeat);
    /// @brief Set beats per bar for grid lines (at least 1).
    void setBeatsPerBar(int bpb)
    {
        bpb_ = bpb < 1 ? 1 : bpb;
        markDirty();
    }
    /// @brief Get the lowest visible pitch.
    int pitchLo() const
    {
        return pitchLo_;
    }
    /// @brief Get the highest visible pitch.
    int pitchHi() const
    {
        return pitchHi_;
    }

    /// @brief Set the playhead position in beats (NaN keeps the old one, the infinities and the enormous are clamped).
    void setPlayhead(float beat);
    /// @brief Get the current playhead position.
    float playhead() const
    {
        return playhead_;
    }

    /// @brief Set the piano key column width in pixels (0 to 10000; NaN keeps the old one).
    void setKeyWidth(float w)
    {
        keyW_ = Math::sane(w, keyW_, 0.0f, 10000.0f);
        markDirty();
    }
    /// @brief Set the note row height in pixels (1 to 10000; NaN keeps the old one).
    void setRowHeight(float h)
    {
        rowH_ = Math::sane(h, rowH_, 1.0f, 10000.0f);
        markDirty();
    }
    /// @brief Set the note rectangle color.
    void setNoteColor(const Color& c)
    {
        noteColor_ = c;
        markDirty();
    }
    /// @brief Set whether to show octave labels on keys.
    void setShowOctaveLabels(bool s)
    {
        showOctave_ = s;
        markDirty();
    }

    /// A handler of any of these signals may take the roll out of its parent (removeChild; see WidgetApp::hasGone): the roll
    /// emits nothing more and touches nothing of itself after it (onNoteCreated does not follow an onNoteAdded that removed it,
    /// onNoteDeleted does not follow an onNoteRemoved that did, the velocity lane's signals stop at the first), whether the frame
    /// phase is running or not.
    ///
    /// @brief Emitted when the button goes up after a note was put or picked up and dragged (pitch, start,
    ///        length): also after a click on a note that did not move it, after a move and after a resize;
    ///        it does not say which note. The signals below do.
    Signal<int, float, float> onNoteAdded;
    /// @brief Emitted when a note is removed by the right button, just BEFORE it goes (the index it has, the
    ///        note is still in notes()).
    Signal<int> onNoteRemoved;
    /// @brief Emitted when a note is clicked.
    Signal<int> onNoteClicked;
    /// @brief A note was put with the left button on an empty place and the button went up: its index in
    ///        notes() (the last), and the note, as it ended up, can be read there (onNoteAdded is emitted
    ///        just before this one).
    Signal<int> onNoteCreated;
    /// @brief A note was dragged to another pitch or start and the button went up: its index in notes().
    ///        Not emitted for a click that left it where it was.
    Signal<int> onNoteMoved;
    /// @brief The velocity of a note was set with the mouse in the velocity lane and the button went up: its
    ///        index in notes(), once for each note that ended the gesture with another velocity than it
    ///        started it with, from the highest index to the lowest (so a handler that removes the note it is
    ///        told about leaves the indices still to come right). The new velocity is in notes() already, and
    ///        has been since the pointer set it: nothing is emitted while the button is down.
    Signal<int> onNoteVelocityChanged;
    /// @brief A note's length was changed with the mouse (the last few pixels of its right end dragged, the
    ///        pointer turns into the horizontal resize cursor there) and the button went up: its index in
    ///        notes(). Not emitted when the length ended as it was, nor for a note that was just put (that
    ///        one is onNoteCreated, with the length the drag gave it). The end snaps to the nearest quarter
    ///        of a beat, the length is never under that quarter. onNoteAdded is emitted just before.
    Signal<int> onNoteResized;
    /// @brief A note was removed by the right button: the index it had, and the note (copied: it is
    ///        gone from notes() by now). onNoteRemoved was emitted just before.
    Signal<int, const PianoNote&> onNoteDeleted;
    /// @brief Emitted when the user scrubs the playhead.
    Signal<float> onScrub;
    /// @brief The mouse or the keys changed which notes are selected (multiSelect): once for a gesture, when it ends.
    ///        Not emitted by setSelectedNotes, selectAllNotes, clearNoteSelection, removeNote or clearNotes.
    Signal<> noteSelectionChanged;

    Vec2f sizeHint() const override
    {
        return { 400, 200 };
    }
    void layout() override;
    void paint(PaintContext& ctx) override;
    void onMousePress(MouseEvent& e) override;
    void onMouseMove(MouseEvent& e) override;
    void onMouseRelease(MouseEvent& e) override;
    void onMouseScroll(MouseEvent& e) override;
    void onMouseLeave() override;
    void onKeyPress(KeyEvent& e) override;

private:
    Rect gridArea() const;
    Rect keyArea() const;
    float pitchToY(int pitch) const;
    float pitchToY(int pitch, const Rect& ga) const; // the same, with gridArea() given (the paint functions have it)
    int yToPitch(float y) const;
    float beatToX(float beat) const;
    float beatToX(float beat, const Rect& ga) const;
    float xToBeat(float x) const;
    float xToBeat(float x, const Rect& ga) const;
    Rect noteRect(const PianoNote& n) const;
    Rect noteRect(const PianoNote& n, const Rect& ga) const;
    bool isBlackKey(int pitch) const;
    void updateEdgeCursor(float x, float y);
    int noteUnder(const Rect& ga, float x, float y, int below) const;
    float laneHeight(const Rect& ga) const; // 0 when the lane is off or the roll too short for it
    void paintVelocityLane(PaintContext& ctx, const Rect& ga, float laneH) const;
    void paintLaneKeys(PaintContext& ctx, const Rect& ka, float laneH) const;
    void startLaneGroup(const Rect& ga, float x);
    void sweepLane(float x0, float y0, float x1, float y1);
    bool endLaneGesture(); // true when a handler of what it emitted deleted the roll
    void markSelected(size_t idx, bool on);
    bool selectionDiffers() const; // from what it was when the gesture began
    void startGroupDrag();
    void dragGroup(MouseEvent& e);
    void endSelectGesture(MouseEvent& e);
    void cancelGesture();
    void deleteSelected();
    void duplicateSelected();
    void nudgeSelected(float beats, int pitches);
    void paintSelectionBox(PaintContext& ctx, const Rect& ga) const;
    void paintKeys(PaintContext& ctx, const Rect& ka) const;
    void paintGrid(PaintContext& ctx, const Rect& ga) const;
    void paintNotes(PaintContext& ctx, const Rect& ga) const;
    bool notePitchesToDraw(PaintContext& ctx, const Rect& ga, int& from, int& to) const;
    void paintDenseNotes(PaintContext& ctx, const Rect& ga) const; // paintNotes for a roll with more notes than it has cells for
    void paintPlayhead(PaintContext& ctx, const Rect& ga) const;

    // What each run of kChunk notes spans: a pass over the notes steps over the runs that are out of its way.
    struct NoteChunk
    {
        float start, end; // the first start, the last end
        int low, high;
        bool known = false;
    };
    static constexpr size_t kChunk = 256;
    // What the notes in view cover, kept while neither they nor the view change (a playhead that moves asks for a frame each time).
    struct NoteRun
    {
        float x0, x1;
        int row;
        unsigned char vel;
        bool selected;
    };
    struct LaneCol
    {
        float x = 0.0f;
        float vel = -1.0f; // less than 0: no bar starts here
        bool touched = false;
    };
    struct NotePicture
    {
        float key[15] = {};
        unsigned version = 0; // 0: none
        unsigned selection = 0; // the runs hold what was selected; notes drawn one by one ask when they are drawn
        bool oneByOne = false;
        ct::Vector<int> notes; // when they are so few
        ct::Vector<NoteRun> runs;
        ct::Vector<LaneCol> lane;
        bool match(const float (&now)[15], unsigned notesVersion, unsigned selectionVersion = 0);
    };
    void notesChanged(size_t from, size_t to); // the notes [from, to) are not what they were
    // Whether none of the notes of a chunk reaches x0..x1 in a pitch low..high.
    bool skipChunk(size_t chunk, const Rect& ga, float x0, float x1, int low, int high) const;

    ct::Vector<PianoNote> notes_;
    mutable ct::Vector<NoteChunk> chunks_;
    mutable NotePicture picture_, lanePicture_;
    unsigned notesVersion_ = 1;
    int pitchLo_ = 48, pitchHi_ = 72;
    int bpb_ = 4;
    float viewStart_ = 0.f, viewEnd_ = 8.f;
    float playhead_ = 0.f;
    float keyW_ = 36.f, rowH_ = 12.f;
    Color noteColor_ = Color(100, 160, 240, 220);
    Color noteSelColor_ = Color(240, 200, 60, 255);
    bool showOctave_ = true;
    int draggingNote_ = -1;
    float dragOffBeat_ = 0.f;
    int dragOffPitch_ = 0;
    bool panning_ = false;
    float panStartX_ = 0.f, panVS_ = 0.f, panVE_ = 0.f;
    int newNotePitch_ = -1;
    float newNoteStart_ = 0.f;
    int dragStartPitch_ = 0;     // where a picked up note was when the button went down, to tell a move from a click
    float dragStartBeat_ = 0.f;
    float dragStartLen_ = 0.f;   // and its length, to tell a resize from a click
    bool showVelocity_ = false;
    bool resizing_ = false;      // draggingNote_ is having its right end dragged (a note just put is too)
    bool showLane_ = false;
    bool laneDrag_ = false;      // the button went down in the velocity lane and has not gone up
    bool laneGroup_ = false; // the gesture moves the selected velocities together
    float laneBase_ = 0.0f;  // the velocity the bar that was taken had
    float laneH_ = 60.f;
    float laneLastX_ = 0.f, laneLastY_ = 0.f; // where the pointer was at the last mouse event of the gesture
    ct::Vector<float> laneOrig_; // by note index: the velocity it had before the gesture touched it, -1 for the untouched

    struct NoteDrag
    {
        int index;
        PianoNote was;
    };
    bool multi_ = false;
    ct::Vector<unsigned char> sel_; // by note index; it may be shorter than notes_, the rest is not selected
    ct::Vector<unsigned char> selBefore_; // as it was when the gesture began
    int selCount_ = 0;
    unsigned selVersion_ = 1;
    ct::Vector<NoteDrag> drag_; // the notes a gesture moves, by ascending index, as they were
    float dragMinStart_ = 0.f, dragMaxStart_ = 0.f;
    int dragMinPitch_ = 0, dragMaxPitch_ = 0;
    bool selGesture_ = false; // the left button is down on the notes, with multiSelect
    bool reduce_ = false;     // a release without a move leaves only the pressed note selected
    bool boxPress_ = false;   // Ctrl or Shift went down on an empty place
    bool boxing_ = false;     // and the pointer has gone far enough for a box
    float pressX_ = 0.f, pressY_ = 0.f, boxX_ = 0.f, boxY_ = 0.f;
};

} // namespace retained
} // namespace ig
