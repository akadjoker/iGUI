#include "RasterScreen.hpp"
#include "RetainedHarness.hpp"

#include <igui/widgets/GizmoWidgets.hpp>
#include <igui/widgets/LayoutWidgets.hpp>

using namespace rh;

namespace
{

struct Fixture
{
    Screen screen;
    ViewCube* cube = nullptr;
    Rect rect;
    int changes = 0;
    float lastYaw = 0, lastPitch = 0;

    Fixture() : screen(200.0f, 200.0f)
    {
        cube = screen.h.root()->createChild<ViewCube>();
        cube->setSize(120, 120);
        cube->setPosition(40, 40);
        cube->viewChanged.connect([this](float y, float p)
                {
                    ++changes;
                    lastYaw = y;
                    lastPitch = p;
                });
        screen.h.io().deltaTime = 0.0f;
        screen.h.relayout();
        screen.h.frames(1);
        rect = cube->absoluteRect();
    }
    float cx() const
    {
        return rect.x + rect.w * 0.5f;
    }
    float cy() const
    {
        return rect.y + rect.h * 0.5f;
    }
};

bool near(float a, float b, float tol = 0.01f)
{
    return a - b <= tol && b - a <= tol;
}

bool found(Fixture& f, int x, int y, int z)
{
    for (float py = f.rect.y; py < f.rect.y + f.rect.h; py += 1.0f)
        for (float px = f.rect.x; px < f.rect.x + f.rect.w; px += 1.0f)
        {
            int d[3];
            if (f.cube->directionAt(px, py, d[0], d[1], d[2]) && d[0] == x && d[1] == y && d[2] == z) return true;
        }
    return false;
}

void testRegions()
{
    printf("the faces, edges, corners and axis balls in sight are each a place to click\n");
    Fixture f;
    f.cube->setView(0.0f, 0.0f);
    int d[3];
    check(f.cube->directionAt(f.cx(), f.cy(), d[0], d[1], d[2]) && d[0] == 1 && d[1] == 0 && d[2] == 0,
            "seen from +X the middle is the +X face");
    f.cube->setView(40.0f, 30.0f);
    check(found(f, 1, 0, 0) && found(f, 0, 1, 0) && found(f, 0, 0, 1), "three faces in sight from a corner");
    check(found(f, 1, 1, 0) && found(f, 1, 0, 1) && found(f, 0, 1, 1), "and the three edges between them");
    check(found(f, 1, 1, 1), "and the corner nearest the eye");
    check(!found(f, -1, -1, -1), "the far corner is hidden");
    check(found(f, 0, 0, -1), "the -Z ball behind shows round the cube");
    f.cube->setAxesVisible(false);
    check(!found(f, 0, 0, -1), "without the balls it is gone");
    check(!f.cube->directionAt(f.rect.x + 1.0f, f.rect.y + 1.0f, d[0], d[1], d[2]), "a corner of the widget is nothing");
}

void testClickTurns()
{
    printf("a click looks from where it was, and again from the opposite side\n");
    Fixture f;
    f.cube->setAnimationMs(0.0f);
    f.cube->setView(40.0f, 30.0f);
    float tx = 0, ty = 0;
    bool got = false;
    for (float py = f.rect.y; py < f.rect.y + f.rect.h && !got; py += 1.0f)
        for (float px = f.rect.x; px < f.rect.x + f.rect.w && !got; px += 1.0f)
        {
            int d[3];
            if (f.cube->directionAt(px, py, d[0], d[1], d[2]) && d[0] == 0 && d[1] == 0 && d[2] == 1)
            {
                tx = px + 2.0f;
                ty = py + 2.0f;
                got = f.cube->directionAt(tx, ty, d[0], d[1], d[2]) && d[2] == 1 && d[0] == 0 && d[1] == 0;
            }
        }
    check(got, "the top is found");
    f.screen.h.click(tx, ty);
    check(near(f.cube->pitch(), 90.0f) && near(f.cube->yaw(), 40.0f), "the top looks down and keeps the yaw");
    check(f.changes >= 1 && near(f.lastPitch, 90.0f), "viewChanged carried it");
    f.cube->setView(0.0f, 0.0f);
    f.screen.h.click(f.cx(), f.cy());
    check(near(f.cube->yaw(), 180.0f) && near(f.cube->pitch(), 0.0f), "clicking the face already in front turns to the back");
}

void testAnimation()
{
    printf("a turn takes the time set, through the views between\n");
    Fixture f;
    f.cube->setAnimationMs(200.0f);
    f.cube->setView(0.0f, 0.0f);
    f.cube->lookFrom(0.0f, 1.0f, 0.0f);
    check(f.cube->animating(), "it turns");
    check(f.screen.h.app.nextFrameInMs() >= 0 && f.screen.h.app.nextFrameInMs() <= 20, "and asks for frames");
    f.screen.h.io().deltaTime = 0.1f;
    f.screen.h.frames(1);
    check(f.cube->yaw() > 1.0f && f.cube->yaw() < 89.0f, "half way it is between");
    f.screen.h.frames(3);
    check(!f.cube->animating() && near(f.cube->yaw(), 90.0f), "then it is there");
    f.cube->setView(170.0f, 0.0f);
    f.cube->animateTo(-170.0f, 0.0f);
    f.screen.h.frames(1);
    check(f.cube->yaw() > 170.0f || f.cube->yaw() < -170.0f, "the short way round, across 180");
}

void testDragOrbits()
{
    printf("dragging orbits and is not a click\n");
    Fixture f;
    f.cube->setView(0.0f, 0.0f);
    f.changes = 0;
    f.screen.h.moveTo(f.cx(), f.cy());
    f.screen.h.down();
    f.screen.h.moveTo(f.cx() + 10.0f, f.cy());
    f.screen.h.moveTo(f.cx() + 30.0f, f.cy() + 20.0f);
    f.screen.h.up();
    check(f.changes >= 2, "every move is a view");
    check(near(f.cube->yaw(), -15.0f, 0.6f) && near(f.cube->pitch(), 10.0f, 0.6f), "half a degree a pixel");
}

void testPaint()
{
    printf("the balls have the axis colours and the theme draws the faces\n");
    Fixture f;
    f.cube->setView(0.0f, 0.0f);
    f.screen.h.frames(1);
    Shot s = f.screen.take();
    auto at = [&s](float x, float y) { return s.px[static_cast<size_t>(y) * static_cast<size_t>(s.w) + static_cast<size_t>(x)]; };
    const float scale = f.rect.w * 0.5f / 1.2f;
    const uint32_t yBall = at(f.cx() + scale - 4.0f, f.cy() - 4.0f);
    const uint32_t zBall = at(f.cx() + 4.0f, f.cy() - scale + 5.0f);
    check(((yBall >> 8) & 0xff) > ((yBall >> 16) & 0xff) + 40, "+Y is to the right and green");
    check((zBall & 0xff) > ((zBall >> 16) & 0xff) + 60, "+Z is up and blue");
    const uint32_t face = at(f.cx() + 10.0f, f.cy() + 10.0f);
    const uint32_t outside = at(f.rect.x + 2.0f, f.rect.y + 2.0f);
    check(face != outside, "the face is painted");
}

} // namespace

int main()
{
    testRegions();
    testClickTurns();
    testAnimation();
    testDragOrbits();
    testPaint();
    if (failures()) printf("%d failure(s)\n", failures());
    else
        printf("all passed\n");
    return failures() ? 1 : 0;
}
