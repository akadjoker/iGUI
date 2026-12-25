// VideoCanvas turned by quarters and mirrored: the mapping between the screen and the recorded frame and back, what is drawn (each pixel of a
// small frame against imageToScreen), the pixel grid, the box and its handles, the pointer, the wheel, and the view kept in a file.
#include "RasterScreen.hpp"

#include <igui/widgets/ViewWidgets.hpp>
#include <igui/widgets/WidgetSerializer.hpp>

#include <math.h>
#include <stdio.h>

using namespace rh;

namespace
{

constexpr int kW = 6, kH = 4;

bool near(float a, float b, float within = 0.01f)
{
    return fabsf(a - b) <= within;
}

// a colour of its own for each pixel of the frame
uint32_t colourAt(int x, int y)
{
    return (static_cast<uint32_t>(40 + x * 40) << 16) | (static_cast<uint32_t>(40 + y * 60) << 8) | static_cast<uint32_t>((x + y) % 2 ? 200 : 20);
}

struct Stage
{
    Screen s;
    VideoCanvas* v = nullptr;
    TextureHandle tex;
    Stage(int w, int hh)
            : s(500.0f, 400.0f)
    {
        s.useDynamicPage();
        v = s.h.root()->createChild<VideoCanvas>();
        s.h.frames(2);
        v->setRect({ 20, 10, 440, 360 });
        unsigned char px[kW * kH * 4];
        for (int y = 0; y < kH; ++y)
            for (int x = 0; x < kW; ++x)
            {
                const uint32_t c = colourAt(x, y);
                unsigned char* p = px + (y * kW + x) * 4;
                p[0] = static_cast<unsigned char>(c >> 16);
                p[1] = static_cast<unsigned char>(c >> 8);
                p[2] = static_cast<unsigned char>(c);
                p[3] = 255;
            }
        tex = s.h.app.uploadTexture(px, kW, kH);
        v->setTexture(tex, w, hh);
        s.h.frames(2);
    }
    ~Stage()
    {
        s.h.app.destroyTexture(tex);
    }
};

void name(char* out, size_t size, const char* what, int turns, bool fx, bool fy)
{
    snprintf(out, size, "%d turns%s%s: %s", turns, fx ? ", flip x" : "", fy ? ", flip y" : "", what);
}

template <class F>
void eachOrientation(F f)
{
    for (int turns = 0; turns < 4; ++turns)
        for (int flips = 0; flips < 4; ++flips) f(turns, (flips & 1) != 0, (flips & 2) != 0);
}

void testMapping()
{
    printf("-- the mapping\n");
    Stage st(1920, 1080);
    VideoCanvas* v = st.v;
    eachOrientation(
            [&](int turns, bool fx, bool fy)
            {
                char text[160];
                bool back = true, size = true;
                for (int k = 0; k < 4; ++k)
                {
                    v->setPixelAspect(k & 1 ? 1.5f : 1.0f);
                    v->setFit(k & 2 ? VideoCanvas::Fit::Cover : VideoCanvas::Fit::Contain);
                    v->setOrientation(turns, fx, fy);
                    const Rect r = v->imageRect();
                    const float w = 1920.0f * (k & 1 ? 1.5f : 1.0f), h = 1080.0f;
                    const float sw = turns & 1 ? h : w, sh = turns & 1 ? w : h;
                    const float sx = 440.0f / sw, sy = 360.0f / sh;
                    const float s = k & 2 ? (sx > sy ? sx : sy) : (sx < sy ? sx : sy);
                    size = size && near(r.w, sw * s, 0.05f) && near(r.h, sh * s, 0.05f);
                    v->setViewTransform(3.0f, 41.0f, -17.0f);
                    for (int i = 0; i < 25; ++i)
                    {
                        const float x = 1920.0f * static_cast<float>(i % 5) / 4.0f, y = 1080.0f * static_cast<float>(i / 5) / 4.0f;
                        const auto at = v->imageToScreen(x, y);
                        const auto p = v->screenToImage(at.x, at.y);
                        back = back && near(p.x, x, 0.02f) && near(p.y, y, 0.02f);
                    }
                }
                name(text, sizeof text, "the shown size is fitted, and the two mappings undo each other", turns, fx, fy);
                check(size && back, text);
            });
    v->setPixelAspect(1.0f);
    v->resetView();
    v->setOrientation(1, false, false);
    Rect r = v->imageRect();
    auto p = v->imageToScreen(0.0f, 0.0f);
    check(near(p.x, r.x + r.w) && near(p.y, r.y), "a turn is clockwise: the top-left corner goes to the top right");
    v->setOrientation(1, true, false);
    r = v->imageRect();
    p = v->imageToScreen(0.0f, 0.0f);
    check(near(p.x, r.x + r.w) && near(p.y, r.y + r.h), "the flip comes first, then the turn");
    v->setOrientation(-1, false, false);
    check(v->quarterTurns() == 3 && !v->flipX() && !v->flipY() && v->frameWidth() == 1920, "turns wrap; the frame keeps its size");
}

void testPixels()
{
    printf("-- the pixels\n");
    Stage st(kW, kH);
    VideoCanvas* v = st.v;
    eachOrientation(
            [&](int turns, bool fx, bool fy)
            {
                char text[160];
                for (int zoomed = 0; zoomed < 2; ++zoomed)
                {
                    v->resetView();
                    v->setOrientation(turns, fx, fy);
                    if (zoomed) v->setViewTransform(2.5f, 60.0f, -45.0f); // (the picture is cut by the widget)
                    st.s.h.frames(2);
                    const Shot shot = st.s.take();
                    int wrong = 0, seen = 0;
                    for (int y = 0; y < kH; ++y)
                        for (int x = 0; x < kW; ++x)
                        {
                            const auto at = v->imageToScreen(static_cast<float>(x) + 0.5f, static_cast<float>(y) + 0.5f);
                            if (at.x < 22.0f || at.y < 12.0f || at.x > 458.0f || at.y > 368.0f) continue;
                            ++seen;
                            const uint32_t got = shot.px[static_cast<size_t>(static_cast<int>(at.y) * shot.w + static_cast<int>(at.x))] & 0xffffffu;
                            const uint32_t want = colourAt(x, y);
                            for (int c = 0; c < 24; c += 8)
                                if (abs(static_cast<int>((got >> c) & 255) - static_cast<int>((want >> c) & 255)) > 6)
                                {
                                    ++wrong;
                                    break;
                                }
                        }
                    name(text, sizeof text, zoomed ? "zoomed in, each pixel is where imageToScreen says" : "each pixel is where imageToScreen says", turns, fx, fy);
                    check(wrong == 0 && seen >= (zoomed ? 2 : kW * kH), text);
                }
            });
    // the grid: with pixels twice as wide as high, a line at each edge of a pixel and none inside
    v->setPixelAspect(2.0f);
    for (int turns = 0; turns < 2; ++turns)
    {
        v->resetView();
        v->setOrientation(turns, false, false);
        v->setShowGrid(false);
        st.s.h.frames(2);
        const Shot off = st.s.take();
        v->setShowGrid(true);
        st.s.h.frames(2);
        const Shot on = st.s.take();
        const Rect r = v->imageRect();
        int columns = 0, rows = 0;
        bool last = false;
        const int my = static_cast<int>(r.y + r.h * 0.5f / static_cast<float>(turns ? kW : kH)), mx = static_cast<int>(r.x + r.w * 0.5f / static_cast<float>(turns ? kH : kW));
        for (int x = static_cast<int>(r.x) + 4; x < static_cast<int>(r.x + r.w) - 4; ++x)
        {
            const size_t i = static_cast<size_t>(my * on.w + x);
            const bool line = on.px[i] != off.px[i];
            if (line && !last) ++columns;
            last = line;
        }
        last = false;
        for (int y = static_cast<int>(r.y) + 4; y < static_cast<int>(r.y + r.h) - 4; ++y)
        {
            const size_t i = static_cast<size_t>(y * on.w + mx);
            const bool line = on.px[i] != off.px[i];
            if (line && !last) ++rows;
            last = line;
        }
        char text[120];
        snprintf(text, sizeof text, "%d turns: the grid has a line between pixels (%d columns, %d rows)", turns, columns, rows);
        check(columns == (turns ? kH : kW) - 1 && rows == (turns ? kW : kH) - 1, text);
    }
}

void testPointer()
{
    printf("-- the pointer, the box, the wheel\n");
    Stage st(1920, 1080);
    VideoCanvas* v = st.v;
    Harness& h = st.s.h;
    int px = -5, py = -5, handle = -1;
    float dx = 0.0f, dy = 0.0f;
    v->hoveredPixel.connect([&](int x, int y) { px = x; py = y; });
    v->boxGrabbed.connect([&](int k) { handle = k; });
    v->boxDragged.connect([&](int, float x, float y) { dx = x; dy = y; });
    eachOrientation(
            [&](int turns, bool fx, bool fy)
            {
                char text[160];
                v->setBox(false, 0, 0, 1, 1);
                v->resetView();
                v->setOrientation(turns, fx, fy);
                h.frame();
                auto at = v->imageToScreen(300.5f, 200.5f);
                h.moveTo(at.x, at.y);
                name(text, sizeof text, "hoveredPixel is a pixel of the recorded frame", turns, fx, fy);
                check(abs(px - 300) <= 1 && abs(py - 200) <= 1, text);
                // the handles are those of the recorded sides; the movement is in its fractions
                v->setBox(true, 0.2f, 0.3f, 0.7f, 0.9f);
                const float hx[9] = { 0.45f, 0.2f, 0.45f, 0.7f, 0.45f, 0.2f, 0.7f, 0.7f, 0.2f }, hy[9] = { 0.6f, 0.6f, 0.3f, 0.6f, 0.9f, 0.3f, 0.3f, 0.9f, 0.9f };
                bool handles = true, moved = true;
                for (int k = 0; k < 9; ++k)
                {
                    at = v->imageToScreen(hx[k] * 1920.0f, hy[k] * 1080.0f);
                    const auto to = v->imageToScreen((hx[k] + 0.1f) * 1920.0f, (hy[k] - 0.05f) * 1080.0f);
                    handle = -1;
                    h.moveTo(at.x, at.y);
                    h.down();
                    h.moveTo(to.x, to.y);
                    h.up();
                    handles = handles && handle == k;
                    moved = moved && near(dx, 0.1f, 0.002f) && near(dy, -0.05f, 0.002f);
                    h.app.update(GetIO());
                }
                name(text, sizeof text, "the box: its handles and its movement are in the recorded frame", turns, fx, fy);
                check(handles && moved, text);
            });
    v->setBox(false, 0, 0, 1, 1);
    // the point under the pointer stays there, and viewChanged sees the view it reports
    v->resetView();
    v->setOrientation(1, false, true);
    h.frame();
    const auto before = v->screenToImage(200.0f, 150.0f);
    float seenX = 0.0f, seenY = 0.0f;
    v->viewChanged.connect(
            [&]()
            {
                const auto p = v->screenToImage(200.0f, 150.0f);
                seenX = p.x;
                seenY = p.y;
            });
    h.moveTo(200.0f, 150.0f);
    h.wheel(1.0f);
    h.wheel(1.0f);
    const auto after = v->screenToImage(200.0f, 150.0f);
    check(v->zoom() > 1.15f && near(after.x, before.x, 0.5f) && near(after.y, before.y, 0.5f), "the wheel keeps the point under the pointer");
    check(near(seenX, before.x, 0.5f) && near(seenY, before.y, 0.5f), "... and viewChanged is emitted with the new zoom and pan in place");
    // turning keeps what is in the middle
    const auto middle = v->screenToImage(240.0f, 190.0f);
    v->setOrientation(2, true, false);
    const auto still = v->screenToImage(240.0f, 190.0f);
    check(near(middle.x, still.x, 0.5f) && near(middle.y, still.y, 0.5f), "a new orientation keeps the point in the middle of the widget");
}

void testFile()
{
    WidgetSerializer::registerBuiltinTypes();
    Harness h(400.0f, 300.0f);
    auto* holder = h.root()->createChild<Widget>();
    auto* target = h.root()->createChild<Widget>();
    holder->createChild<VideoCanvas>()->setOrientation(3, false, true);
    Widget* back = WidgetSerializer::load(WidgetSerializer::save(holder), target);
    VideoCanvas* v = back && !back->children().empty() ? static_cast<VideoCanvas*>(back->children()[0]) : nullptr;
    check(v && v->quarterTurns() == 3 && !v->flipX() && v->flipY(), "the orientation is kept in a file");
}

} // namespace

int main()
{
    testMapping();
    testPixels();
    testPointer();
    testFile();
    shutdown();
    if (failures()) printf("%d failure(s)\n", failures());
    else printf("video canvas: all checks passed\n");
    return failures() ? 1 : 0;
}
