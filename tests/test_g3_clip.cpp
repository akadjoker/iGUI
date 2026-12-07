// G3, section 3, themes: every widget class drawn in every theme inside a clipping parent (a ScrollView of 200x120), both bigger than
// its parent and small, with the software rasteriser (tests/RasterScreen.hpp): nothing it draws reaches a pixel outside the clip. The window
// is drawn with the widget and without it, and the pixels around the parent (a margin of one pixel, for the edge of a clip that is not on a
// whole pixel) must be the same in both. Popups, dialogs and float windows draw over the window by design and are not part of this.
// No standard library: ct and C only.
//
//   igui_g3_clip_tests [--only=TEXT] [--list]

#include "G3Specs.hpp"
#include "RasterScreen.hpp"

#include <stdlib.h>

using namespace rh;
using namespace g3;

namespace
{

const int kMargin = 1;

int outsideDifference(const Shot& a, const Shot& b, int x, int y, int w, int h)
{
    const int x0 = x - kMargin, y0 = y - kMargin, x1 = x + w + kMargin, y1 = y + h + kMargin;
    int n = 0;
    n += differing(a, b, 0, 0, a.w, y0);
    n += differing(a, b, 0, y1, a.w, a.h);
    n += differing(a, b, 0, y0, x0, y1);
    n += differing(a, b, x1, y0, a.w, y1);
    return n;
}

void runCase(const Spec& s, int theme, float w, float h, const char* sizeName)
{
    Screen screen(480.0f, 320.0f);
    Harness& hr = screen.h;
    hr.app.setThemePreset(Theme::presetName(theme));
    Widget* holder = hr.root()->createChild<Widget>();
    holder->setRect(Rect(0.0f, 0.0f, 480.0f, 320.0f));
    ScrollView* parent = holder->createChild<ScrollView>();
    parent->setRect(Rect(140.0f, 100.0f, 200.0f, 120.0f));
    Widget* widget = s.make(parent);
    widget->setRect(Rect(0.0f, 0.0f, w, h));
    if (s.fill) s.fill(widget);
    hr.relayout();
    hr.frames(2);
    const Shot with = screen.take(true);
    widget->setVisible(false);
    hr.relayout();
    hr.frames(2);
    const Shot without = screen.take(true);
    const int moved = outsideDifference(with, without, 140, 100, 200, 120);
    String label = String(s.name) + " in the " + Theme::presetName(theme) + " theme, " + sizeName + ": nothing drawn outside the clip";
    check(moved == 0, label.c_str());
    if (moved) printf("    %d pixels outside\n", moved);
}

} // namespace

int main(int argc, char** argv)
{
    setvbuf(stdout, nullptr, _IONBF, 0);
    const char* only = nullptr;
    for (int i = 1; i < argc; ++i)
    {
        if (strncmp(argv[i], "--only=", 7) == 0) only = argv[i] + 7;
        else if (strcmp(argv[i], "--list") == 0)
        {
            for (int k = 0; k < kSpecCount; ++k) printf("%s\n", kSpecs[k].name);
            return 0;
        }
    }
    int cases = 0;
    for (int i = 0; i < kSpecCount; ++i)
    {
        const Spec& s = kSpecs[i];
        if (s.kind != InHolder || (only && !strstr(s.name, only))) continue;
        printf("%s\n", s.name);
        for (int theme = 0; theme < Theme::kPresetCount; ++theme)
        {
            runCase(s, theme, 420.0f, 300.0f, "420x300");
            runCase(s, theme, 60.0f, 30.0f, "60x30");
            cases += 2;
        }
    }
    shutdown();
    if (failures())
    {
        printf("%d FAILED of %d cases\n", failures(), cases);
        return 1;
    }
    printf("clip: %d cases, nothing drawn outside the rectangle of its widget\n", cases);
    return 0;
}
