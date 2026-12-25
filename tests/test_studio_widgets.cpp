// StepSequencer, EqualizerCurve, Spectrogram and BalanceWheel: what the mouse and the keyboard do to them, the numbers they give
// and what they draw. With an argument it writes there a picture of the four (PPM).
#include "RasterScreen.hpp"

#include <igui/widgets/StudioWidgets.hpp>

#include <math.h>
#include <stdio.h>

using namespace rh;

namespace
{

bool near(float a, float b, float within = 0.01f)
{
    return fabsf(a - b) <= within;
}

template<typename T>
T* put(Harness& h, const Rect& r)
{
    T* w = h.root()->createChild<T>();
    w->setRect(r);
    h.frames(2);
    w->setRect(r);
    h.frame();
    return w;
}

// ── StepSequencer ────────────────────────────────────────────────────────────

void testSteps()
{
    Harness h(600, 400);
    StepSequencer* w = put<StepSequencer>(h, Rect(10, 10, 392, 112)); // 4 rows of 28, 16 steps of 20 after 72 of names
    int emitted = 0, clicked = -1;
    w->onStepChanged.connect([&](int, int, float) { ++emitted; });
    w->onRowClicked.connect([&](int row) { clicked = row; });
    const auto x = [](int step) { return 10.0f + 72.0f + 20.0f * static_cast<float>(step) + 10.0f; };
    const auto y = [](int row) { return 10.0f + 28.0f * static_cast<float>(row) + 14.0f; };

    h.click(x(3), y(1));
    check(near(w->step(1, 3), 0.8f) && emitted == 1, "a click turns a step on");
    h.click(x(3), y(1));
    check(w->step(1, 3) == 0.0f && emitted == 2, "a click turns it off");

    h.moveTo(x(2), y(0));
    h.down();
    h.moveTo(x(12), y(0));
    h.up();
    bool all = true;
    for (int s = 0; s < 16; ++s) all = all && (w->step(0, s) > 0.0f) == (s >= 2 && s <= 12);
    check(all && emitted == 13, "a fast drag leaves no step out");
    h.moveTo(x(14), y(0));
    check(w->step(0, 14) == 0.0f, "nothing is painted after the button is up");

    h.moveTo(x(4), y(0));
    h.wheel(-2.0f);
    check(near(w->step(0, 4), 0.7f), "the wheel changes how hard a step hits");
    for (int i = 0; i < 40; ++i) h.wheel(-1.0f);
    check(near(w->step(0, 4), 0.05f), "the wheel does not turn a step off");

    h.moveTo(x(2), y(0));
    h.down(1);
    h.moveTo(x(12), y(0));
    h.up(1);
    all = true;
    for (int s = 0; s < 16; ++s) all = all && w->step(0, s) == 0.0f;
    check(all, "the right button erases");

    h.click(20.0f, y(2));
    check(clicked == 2, "the name of a row can be clicked");

    h.click(x(0), y(0));
    h.key(Key::Right);
    h.key(Key::Down);
    h.key(Key::Space);
    check(w->step(1, 1) > 0.0f, "the arrows and Space reach a step");
    h.key(Key::Delete);
    check(w->step(1, 1) == 0.0f, "Delete turns it off");

    w->setStep(3, 15, 0.5f);
    w->setStep(2, 2, 2.0f);
    w->setStep(2, 3, nanf(""));
    w->setStep(9, 9, 1.0f);
    check(w->step(2, 2) == 1.0f && w->step(2, 3) == 0.0f && w->step(9, 9) == 0.0f, "a value out of range is brought into it");
    w->setSize(5, 32);
    check(near(w->step(3, 15), 0.5f) && w->step(2, 2) == 1.0f && w->step(4, 31) == 0.0f, "a larger pattern keeps the steps");
    w->setSize(3, 8);
    check(w->step(2, 2) == 1.0f && w->rowCount() == 3 && w->stepCount() == 8, "a smaller one keeps the ones that fit");
    w->setSize(0, -5);
    h.frames(2);
    check(w->rowCount() == 1 && w->stepCount() == 1, "there is always a step");

    StepSequencer* gone = put<StepSequencer>(h, Rect(10, 200, 392, 112));
    int calls = 0;
    gone->onStepChanged.connect([&](int, int, float) { if (++calls == 3) h.root()->removeChild(gone); });
    h.moveTo(x(1), 214.0f);
    h.down();
    h.moveTo(x(14), 214.0f);
    h.up();
    check(calls == 3, "a handler may take the widget away in the middle of a drag");
}

// ── EqualizerCurve ───────────────────────────────────────────────────────────

EqBand bandOf(EqBand::Type type, float frequency, float gain, float q)
{
    EqBand b;
    b.type = type;
    b.frequency = frequency;
    b.gain = gain;
    b.q = q;
    return b;
}

void testEqualizer()
{
    Harness h(600, 400);
    EqualizerCurve* w = put<EqualizerCurve>(h, Rect(20, 20, 500, 200));
    check(w->responseAt(1000.0f) == 0.0f, "with no band nothing changes");
    w->addBand(bandOf(EqBand::Type::Peak, 1000.0f, 6.0f, 1.0f));
    check(near(w->responseAt(1000.0f), 6.0f) && near(w->responseAt(20.0f), 0.0f, 0.05f), "a peak has its gain at its frequency");
    w->clearBands();
    w->addBand(bandOf(EqBand::Type::LowShelf, 200.0f, -9.0f, 0.707f));
    check(near(w->responseAt(0.0f), -9.0f) && near(w->responseAt(200.0f), -4.5f) && near(w->responseAt(15000.0f), 0.0f, 0.05f), "a low shelf");
    w->clearBands();
    w->addBand(bandOf(EqBand::Type::HighShelf, 5000.0f, 4.0f, 0.707f));
    check(near(w->responseAt(24000.0f), 4.0f) && near(w->responseAt(5000.0f), 2.0f) && near(w->responseAt(50.0f), 0.0f, 0.05f), "a high shelf");
    w->clearBands();
    w->addBand(bandOf(EqBand::Type::LowCut, 100.0f, 0.0f, 0.70710678f));
    w->addBand(bandOf(EqBand::Type::HighCut, 8000.0f, 0.0f, 0.70710678f));
    check(near(w->responseAt(100.0f), -3.0103f) && near(w->responseAt(8000.0f), -3.0103f), "a cut is 3 dB down at its frequency");
    check(near(w->responseAt(50.0f), -12.3f, 0.1f), "a cut falls 12 dB in each octave");
    EqBand off = w->band(0);
    off.enabled = false;
    w->setBand(0, off);
    check(near(w->responseAt(100.0f), 0.0f, 0.05f), "a band that is off does nothing");
    w->clearBands();
    w->addBand(bandOf(EqBand::Type::Peak, nanf(""), nanf(""), 0.0f));
    check(w->band(0).frequency == 1000.0f && w->band(0).gain == 0.0f && w->band(0).q > 0.0f, "a band of numbers that are not numbers is a sound one");
    w->clearBands();

    // The axis: 20 Hz to 24 kHz over 500 pixels, 18 dB each way over 200
    const auto x = [](float f) { return 20.0f + 500.0f * logf(f / 20.0f) / logf(24000.0f / 20.0f); };
    const auto y = [](float db) { return 20.0f + 100.0f * (1.0f - db / 18.0f); };
    int changes = 0, selected = -5, removeAsked = -1;
    float addF = 0.0f, addG = 0.0f;
    w->onBandChanged.connect([&](int) { ++changes; });
    w->onBandSelected.connect([&](int i) { selected = i; });
    w->onAddRequested.connect([&](float f, float g) { addF = f; addG = g; w->addBand(bandOf(EqBand::Type::Peak, f, g, 1.0f)); });
    w->onRemoveRequested.connect([&](int i) { removeAsked = i; w->removeBand(i); });
    h.click(x(500.0f), y(6.0f));
    h.click(x(500.0f), y(6.0f));
    check(w->bandCount() == 1 && near(addF, 500.0f, 5.0f) && near(addG, 6.0f, 0.1f), "a double click asks for a band there");
    h.moveTo(x(500.0f), y(6.0f));
    h.io().deltaTime = 1.0f;
    h.frames(3); // (the next press is not a third click)
    h.io().deltaTime = 1.0f / 60.0f;
    h.down();
    h.moveTo(x(2000.0f), y(-3.0f));
    h.up();
    check(selected == 0 && changes > 0 && near(w->band(0).frequency, 2000.0f, 30.0f) && near(w->band(0).gain, -3.0f, 0.2f), "a band is dragged");
    const float q = w->band(0).q;
    h.wheel(1.0f);
    check(near(w->band(0).q, q * 1.15f), "the wheel changes its width");
    const float gain = w->band(0).gain;
    h.key(Key::Up);
    check(near(w->band(0).gain, gain + 0.5f), "the arrows move it");
    h.key(Key::Delete);
    check(removeAsked == 0 && w->bandCount() == 0 && w->selectedBand() == -1, "Delete asks for it to go");

    // The curve drawn is the response: the picture changes with the band and comes back with it
    w->addBand(bandOf(EqBand::Type::Peak, 700.0f, 9.0f, 2.0f));
    h.moveTo(590, 390);
    h.frames(2);
    const size_t before = GetDrawList().vertices().size();
    ct::Vector<DrawVertex> was(GetDrawList().vertices().begin(), GetDrawList().vertices().end());
    w->setBand(0, bandOf(EqBand::Type::Peak, 700.0f, -9.0f, 2.0f));
    h.frames(2);
    const auto same = [&]()
    {
        bool s = GetDrawList().vertices().size() == before;
        for (size_t i = 0; s && i < before; ++i) s = GetDrawList().vertices()[i].y == was[i].y;
        return s;
    };
    const bool moved = !same();
    w->setBand(0, bandOf(EqBand::Type::Peak, 700.0f, 9.0f, 2.0f));
    h.frames(2);
    check(moved && same(), "the curve follows its bands");
}

// ── Spectrogram ──────────────────────────────────────────────────────────────

ct::Vector<float> spectrum(Rng& rng, int count)
{
    ct::Vector<float> v;
    for (int i = 0; i < count; ++i) v.push_back(rng.range(-100.0f, 5.0f));
    return v;
}

void testSpectrogram()
{
    Screen s(600, 300);
    s.useDynamicPage(); // (the texture functions)
    Rng rng(4);
    ct::Vector<ct::Vector<float>> columns;
    for (int i = 0; i < 150; ++i) columns.push_back(spectrum(rng, 257));
    bool same = true;
    for (const int count: { 1, 20, 63, 64, 65, 100, 150 })
    {
        Spectrogram* kept = put<Spectrogram>(s.h, Rect(10, 10, 512, 256));
        kept->setHistory(64);
        for (int i = 0; i < count; ++i)
        {
            kept->pushColumn(columns[static_cast<size_t>(i)].data(), 257);
            if (i % 7 == 0) s.h.frame(); // (the texture goes up in parts of the history)
        }
        s.h.frames(2);
        const Shot a = s.take();
        s.h.root()->removeChild(kept);
        Spectrogram* anew = put<Spectrogram>(s.h, Rect(10, 10, 512, 256));
        anew->setHistory(64);
        for (int i = Math::max2(0, count - 64); i < count; ++i) anew->pushColumn(columns[static_cast<size_t>(i)].data(), 257);
        s.h.frames(2);
        const Shot b = s.take();
        s.h.root()->removeChild(anew);
        // (the seam of the ring is half a texel each side: 4 pixels of a column of 8)
        int different = 0;
        for (size_t i = 0; i < a.px.size(); ++i) different += a.px[i] != b.px[i];
        if (different > 0) printf("count %d: %d\n", count, different);
        same = same && different <= 16 * 256;
    }
    check(same, "a full history draws what the last columns alone do");

    Spectrogram* w = put<Spectrogram>(s.h, Rect(10, 10, 512, 256));
    w->setHistory(16);
    w->setShowLabels(false);
    // One loud frequency: the row it is drawn on is the one frequencyAt() says
    bool found = true;
    for (int on = 0; on < 2; ++on)
    {
        w->setLogFrequency(on == 1);
        ct::Vector<float> tone;
        for (int i = 0; i < 1025; ++i) tone.push_back(i == 171 ? 0.0f : -90.0f); // 171 / 1024 of 24 kHz: 4008 Hz
        for (int i = 0; i < 16; ++i) w->pushColumn(tone.data(), 1025);
        s.h.frames(2);
        const Shot shot = s.take();
        int brightest = -1, best = 0;
        for (int y = 0; y < 256; ++y)
        {
            const uint32_t p = shot.px[static_cast<size_t>(y + 10) * static_cast<size_t>(shot.w) + 200];
            const int light = static_cast<int>((p >> 16) & 255) + static_cast<int>((p >> 8) & 255) + static_cast<int>(p & 255);
            if (light > best)
            {
                best = light;
                brightest = y;
            }
        }
        found = found && near(w->frequencyAt((static_cast<float>(brightest) + 0.5f) / 256.0f), 4008.0f, 150.0f);
    }
    check(found, "a tone is drawn at its frequency");
    check(w->colorOf(-90.0f).r < 20 && w->colorOf(0.0f).r > 240 && w->colorOf(nanf("")).r < 20, "the colours go from dark to bright");
    w->pushColumn(nullptr, 10);
    const float bad[3] = { nanf(""), INFINITY, -INFINITY };
    w->pushColumn(bad, 3);
    w->pushColumn(bad, 1);
    s.h.frames(2);
    w->clear();
    s.h.frames(2);
    check(w->columnCount() == 0, "clear");
    s.h.root()->removeChild(w);
    s.h.frame();
}

// ── BalanceWheel ─────────────────────────────────────────────────────────────

void testBalance()
{
    Harness h(400, 400);
    BalanceWheel* w = put<BalanceWheel>(h, Rect(20, 20, 150, 200));
    int changes = 0, commits = 0;
    w->onChanged.connect([&]() { ++changes; });
    w->onCommitted.connect([&]() { ++commits; });
    w->setBalance(1.0f, 0.0f);
    BalanceWheel::Rgb c = w->balance();
    check(near(c.r, 1.0f) && near(c.g, -0.5f) && near(c.b, -0.5f), "red is on the right");
    Rng rng(9);
    bool same = true;
    for (int i = 0; i < 200; ++i)
    {
        w->setBalance(rng.range(-0.7f, 0.7f), rng.range(-0.7f, 0.7f));
        const float x = w->balanceX(), y = w->balanceY();
        c = w->balance();
        same = same && near(c.r + c.g + c.b, 0.0f, 0.0001f);
        c.r += 0.3f;
        c.g += 0.3f;
        c.b += 0.3f;
        w->setBalance(0.0f, 0.0f);
        w->setBalance(c);
        same = same && near(w->balanceX(), x, 0.0001f) && near(w->balanceY(), y, 0.0001f);
    }
    check(same, "the balance and its channels are the same thing");
    w->setBalance(30.0f, 40.0f);
    check(near(w->balanceX(), 0.6f) && near(w->balanceY(), 0.8f), "the balance stays in the circle");
    w->setBalance(nanf(""), 0.0f);
    check(near(w->balanceX(), 0.6f) && changes == 0, "what the program sets is no signal");

    w->reset();
    h.frames(2);
    // 150 wide: a radius of 72, the middle at 95,95
    h.click(110.0f, 95.0f);
    check(w->balanceX() == 0.0f && changes == 0 && commits == 0, "a press alone changes nothing");
    h.io().deltaTime = 1.0f;
    h.frames(3);
    h.io().deltaTime = 1.0f / 60.0f;
    h.down();
    h.moveTo(146.0f, 95.0f);
    h.up();
    check(near(w->balanceX(), 0.5f) && w->balanceY() == 0.0f && changes == 1 && commits == 1, "a drag moves the balance by as much as the pointer");
    h.io().deltaTime = 1.0f;
    h.frames(3);
    h.io().deltaTime = 1.0f / 60.0f;
    h.click(95.0f, 80.0f);
    h.click(95.0f, 80.0f);
    check(w->balanceX() == 0.0f && commits == 2, "a double click puts it back");

    w->setLevelRange(0.0f, 2.0f, 1.0f);
    w->setLevel(5.0f);
    check(w->level() == 2.0f, "the level stays in its range");
    h.click(95.0f, 212.0f);
    check(near(w->level(), 1.0f, 0.02f) && commits == 3, "the bar sets the level");

    BalanceWheel* gone = put<BalanceWheel>(h, Rect(200, 20, 150, 200));
    gone->setBalance(0.5f, 0.5f);
    gone->onChanged.connect([&]() { h.root()->removeChild(gone); });
    int after = 0;
    gone->onCommitted.connect([&]() { ++after; });
    h.io().deltaTime = 1.0f;
    h.frames(3);
    h.io().deltaTime = 1.0f / 60.0f;
    h.click(275.0f, 95.0f);
    h.click(275.0f, 95.0f);
    check(after == 0, "a handler may take the wheel away");
}

void picture(const char* file)
{
    Screen s(960, 560, true);
    s.useDynamicPage();
    s.setSamples(2);
    const char* names[] = { "Kick", "Snare", "Closed hat", "A long name of a sound", "Clap" };
    const Color colors[] = { Color(240, 110, 90, 255), Color(240, 190, 80, 255), Color(110, 210, 140, 255), Color(100, 170, 240, 255), Color(190, 130, 240, 255) };
    StepSequencer* steps = put<StepSequencer>(s.h, Rect(20, 20, 520, 150));
    steps->setSize(5, 16);
    Rng rng(2);
    for (int r = 0; r < 5; ++r)
    {
        steps->setRowName(r, names[r]);
        steps->setRowColor(r, colors[r]);
        for (int i = 0; i < 16; ++i)
            if (i % (r + 2) == 0) steps->setStep(r, i, rng.range(0.3f, 1.0f));
    }
    steps->setPlayStep(6);
    EqualizerCurve* eq = put<EqualizerCurve>(s.h, Rect(20, 190, 520, 170));
    eq->addBand(bandOf(EqBand::Type::LowCut, 40.0f, 0.0f, 0.9f));
    eq->addBand(bandOf(EqBand::Type::LowShelf, 150.0f, 4.0f, 0.7f));
    eq->addBand(bandOf(EqBand::Type::Peak, 900.0f, -8.0f, 1.6f));
    eq->addBand(bandOf(EqBand::Type::Peak, 3000.0f, 7.0f, 3.0f));
    eq->addBand(bandOf(EqBand::Type::HighCut, 14000.0f, 0.0f, 0.7f));
    eq->setSelectedBand(3);
    Spectrogram* gram = put<Spectrogram>(s.h, Rect(20, 380, 520, 160));
    for (int i = 0; i < 400; ++i)
    {
        ct::Vector<float> v;
        const float tone = 60.0f + 50.0f * sinf(static_cast<float>(i) * 0.03f);
        for (int k = 0; k < 1025; ++k)
        {
            float db = -85.0f + rng.range(0.0f, 14.0f);
            for (int harmonic = 1; harmonic < 7; ++harmonic) db = Math::max2(db, -8.0f * static_cast<float>(harmonic) - fabsf(static_cast<float>(k) - tone * static_cast<float>(harmonic) * 0.5f) * 6.0f);
            v.push_back(db);
        }
        gram->pushColumn(v.data(), 1025);
    }
    const char* wheels[] = { "Lift", "Gamma", "Gain" };
    for (int i = 0; i < 3; ++i)
    {
        BalanceWheel* w = put<BalanceWheel>(s.h, Rect(560.0f + 130.0f * static_cast<float>(i), 20, 120, 170));
        w->setLabel(wheels[i]);
        w->setBalance(0.3f * static_cast<float>(i - 1), 0.25f);
        w->setLevel(0.3f * static_cast<float>(i - 1));
    }
    BalanceWheel* big = put<BalanceWheel>(s.h, Rect(580, 230, 340, 310));
    big->setLabel("Offset");
    big->setBalance(-0.4f, -0.3f);
    s.h.frames(4);
    const Shot shot = s.take();
    FILE* o = fopen(file, "wb");
    if (!o) return;
    fprintf(o, "P6 %d %d 255\n", shot.w, shot.h);
    for (const uint32_t p: shot.px)
    {
        const unsigned char c[3] = { static_cast<unsigned char>(p >> 16), static_cast<unsigned char>(p >> 8), static_cast<unsigned char>(p) };
        fwrite(c, 1, 3, o);
    }
    fclose(o);
    s.h.root()->removeChild(gram);
    s.h.frame();
}

} // namespace

int main(int count, char** arguments)
{
    if (count > 1) picture(arguments[1]);
    testSteps();
    testEqualizer();
    testSpectrogram();
    testBalance();
    shutdown();
    if (failures()) printf("%d failure(s)\n", failures());
    else printf("studio widgets: all checks passed\n");
    return failures() ? 1 : 0;
}
