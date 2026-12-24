// TitleBar: where a press drags the window and where it does not, the window buttons, the three rows in a wide and in a
// narrow window, the title between them. No standard library: ct and C only.

#include "RetainedHarness.hpp"

#include <igui/widgets/BasicWidgets.hpp>
#include <igui/widgets/MenuWidgets.hpp>
#include <igui/widgets/TitleBar.hpp>
#include <igui/widgets/ViewWidgets.hpp>

using namespace rh;

namespace
{

class Holder : public Widget
{
public:
    void layout() override
    {
        for (Widget* c: children()) c->layout();
    }
};

struct Scene
{
    explicit Scene(float width = 600.0f) : h(640.0f, 480.0f)
    {
        holder = h.root()->createChild<Holder>();
        bar = holder->createChild<TitleBar>("capture.mcap");
        bar->minimizeClicked.connect([this] { ++minimized; });
        bar->maximizeClicked.connect([this] { ++maximized; });
        bar->closeClicked.connect([this] { ++closed; });
        resize(width);
    }
    void resize(float width)
    {
        bar->setRect(Rect(0.0f, 0.0f, width, 38.0f));
        h.relayout();
    }
    void click(float x, float y)
    {
        h.moveTo(x, y);
        h.down();
        h.up();
    }
    Rect of(TitleBar::Button b) const
    {
        Rect r;
        check(bar->buttonRect(b, r), "the button is shown");
        return r;
    }
    Harness h;
    Widget* holder;
    TitleBar* bar;
    int minimized = 0, maximized = 0, closed = 0;
};

float midX(const Rect& r) { return r.x + r.w * 0.5f; }
float midY(const Rect& r) { return r.y + r.h * 0.5f; }

const TitleBar::Button kAll[] = { TitleBar::Button::Minimize, TitleBar::Button::Maximize, TitleBar::Button::Close };

void testButtons()
{
    printf("the window buttons\n");
    for (TitleBar::ButtonStyle style: { TitleBar::ButtonStyle::Round, TitleBar::ButtonStyle::Flat })
    {
        Scene s;
        s.bar->setButtonStyle(style);
        s.h.relayout();
        float x = 0.0f;
        for (TitleBar::Button b: kAll)
        {
            const Rect r = s.of(b);
            check(r.x >= x && r.right() <= 600.0f && r.y >= 0.0f && r.bottom() <= 38.0f, "in order, inside the bar");
            x = r.right();
            check(s.bar->buttonAt(midX(r), midY(r)) == b, "it is found by its middle");
            check(!s.bar->isDragArea(midX(r), midY(r)), "a button does not drag the window");
            s.click(midX(r), midY(r));
        }
        check(s.minimized == 1 && s.maximized == 1 && s.closed == 1, "a click on each tells once");

        const Rect close = s.of(TitleBar::Button::Close);
        s.h.moveTo(midX(close), midY(close));
        s.h.down();
        s.h.moveTo(200.0f, 200.0f);
        s.h.up();
        check(s.closed == 1, "a press that is let go elsewhere is not a click");
        s.h.moveTo(midX(close), midY(close));
        s.h.down();
        s.bar->setEnabled(false);
        s.h.up();
        check(s.closed == 1, "nor is one on a bar disabled meanwhile");
        s.bar->setEnabled(true);

        s.bar->setButtonVisible(TitleBar::Button::Maximize, false);
        s.h.relayout();
        Rect gone;
        check(!s.bar->buttonRect(TitleBar::Button::Maximize, gone), "a button left out has no place");
        check(s.of(TitleBar::Button::Minimize).right() <= s.of(TitleBar::Button::Close).x, "the others close up");
        for (TitleBar::Button b: kAll) s.bar->setButtonVisible(b, false);
        s.h.relayout();
        check(s.bar->buttonAt(midX(close), midY(close)) == TitleBar::Button::None && s.bar->isDragArea(midX(close), midY(close)),
                "with none, all of the bar drags");
    }
}

void testDragArea()
{
    printf("what drags the window\n");
    Scene s;
    Button* file = s.bar->leading()->createChild<Button>("File");
    Label* name = s.bar->leading()->createChild<Label>("project");
    Button* run = s.bar->center()->createChild<Button>("Run");
    Button* off = s.bar->trailing()->createChild<Button>("Off");
    off->setEnabled(false);
    s.h.relayout();
    for (Widget* w: { static_cast<Widget*>(file), static_cast<Widget*>(run), static_cast<Widget*>(off) })
    {
        const Rect r = w->absoluteRect();
        check(r.w > 0.0f && !s.bar->isDragArea(midX(r), midY(r)), "a widget keeps its presses");
    }
    const Rect label = name->absoluteRect();
    check(s.bar->isDragArea(midX(label), midY(label)), "a label drags");
    const Rect middle = run->absoluteRect();
    check(s.bar->isDragArea(middle.x - 30.0f, 19.0f) && s.bar->isDragArea(middle.right() + 30.0f, 19.0f), "the empty bar drags");
    check(!s.bar->isDragArea(300.0f, 60.0f), "the window under the bar does not");
    check(!s.bar->isDragArea(-5.0f, 10.0f) && !s.bar->isDragArea(300.0f, -1.0f), "nor what is outside");
    check(fabsf(midX(middle) - 300.0f) < 2.0f, "the middle row is in the middle of the bar");

    int clicks = 0;
    file->clicked.connect([&clicks] { ++clicks; });
    s.click(midX(file->absoluteRect()), midY(file->absoluteRect()));
    check(clicks == 1, "and a click reaches the widget");

    s.bar->setVisible(false);
    check(!s.bar->isDragArea(middle.right() + 30.0f, 19.0f), "a hidden bar drags nothing");
    s.bar->setVisible(true);

    Menu* menu = new Menu();
    menu->addAction("one");
    menu->addAction("two");
    menu->execOwned(200.0f, 5.0f, nullptr);
    s.h.frames(2);
    check(!s.bar->isDragArea(210.0f, 15.0f), "a menu open over the bar takes the press");
}

void testNarrow()
{
    printf("a window too narrow for its bar\n");
    Scene s;
    Button* left = s.bar->leading()->createChild<Button>("a long button on the left side");
    Button* right = s.bar->trailing()->createChild<Button>("another on the right");
    s.bar->center()->createChild<Button>("middle");
    const float widths[] = { 600.0f, 420.0f, 300.0f, 200.0f, 150.0f, 108.0f, 60.0f, 10.0f, 0.0f };
    for (float w: widths)
    {
        s.resize(w);
        const Rect a = s.bar->leading()->rect(), b = s.bar->center()->rect(), c = s.bar->trailing()->rect();
        check(a.w >= 0.0f && b.w >= 0.0f && c.w >= 0.0f, "no row has a negative width");
        check(a.right() <= b.x + 0.01f && b.right() <= c.x + 0.01f, "the rows do not run over each other");
        if (w >= 108.0f)
            for (TitleBar::Button btn: kAll)
            {
                const Rect r = s.of(btn);
                const int before = s.minimized + s.maximized + s.closed;
                s.click(midX(r), midY(r));
                check(s.minimized + s.maximized + s.closed == before + 1, "the window buttons are still there to click");
            }
        s.h.frames(1);
    }
    (void)left;
    (void)right;
}

void testCloseDeletesTheBar()
{
    printf("a handler that deletes the bar\n");
    Scene s;
    s.bar->closeClicked.connect([&s] { s.holder->removeChild(s.bar); });
    const Rect r = s.of(TitleBar::Button::Close);
    s.click(midX(r), midY(r));
    s.h.frames(2);
    check(s.closed == 1 && s.holder->children().size() == 0u, "it is gone and nothing touched it after");
}

void testState()
{
    printf("setters ask for a frame only when something changes\n");
    Scene s;
    s.h.frames(2);
    s.bar->clearDirty();
    s.bar->setMaximized(false);
    s.bar->setActive(true);
    s.bar->setTitle("capture.mcap");
    s.bar->setBarHeight(38.0f);
    s.bar->setButtonVisible(TitleBar::Button::Close, true);
    check(!s.bar->isDirty(), "the same values change nothing");
    s.bar->setMaximized(true);
    check(s.bar->isDirty() && s.bar->isMaximized(), "a new one does");
    s.bar->setBarHeight(NAN);
    check(s.bar->barHeight() == 38.0f, "a height that is no number is refused");
    s.bar->setBarHeight(-5.0f);
    check(s.bar->barHeight() == 16.0f && s.bar->sizeHint().y == 16.0f, "and one too small is the least");
}

} // namespace

int main(int argc, char** argv)
{
    const char* only = argc > 1 ? argv[1] : nullptr;
    setvbuf(stdout, nullptr, _IOLBF, 0);
#define RUN(fn) \
    if (!only || strcmp(only, #fn) == 0) fn()
    RUN(testButtons);
    RUN(testDragArea);
    RUN(testNarrow);
    RUN(testCloseDeletesTheBar);
    RUN(testState);
    shutdown();
    if (failures()) printf("%d checks failed\n", failures());
    else
        printf("ok\n");
    return failures() ? 1 : 0;
}
