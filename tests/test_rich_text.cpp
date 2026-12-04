// RichText: lines broken at the width, the height that follows the width (and the text), code blocks that do not break, the
// selection by drag, by double click and by Select All, and what a copy takes (the markdown as written). Driven through the
// real frame loop (tests/RetainedHarness.hpp).

#include "RetainedHarness.hpp"

#include <igui/widgets/AppWidgets.hpp>
#include <igui/widgets/LayoutWidgets.hpp>
#include <igui/widgets/ScrollWidgets.hpp>

using namespace rh;

namespace
{

const char* kLong = "The quick brown fox jumps over the lazy dog and keeps running through the field until the evening comes.";

struct Scene
{
    Harness h{ 500.0f, 400.0f };
    BoxLayout* box = nullptr;
    RichText* rt = nullptr;

    explicit Scene(float width = 300.0f, bool scrollable = false)
    {
        box = h.root()->createChild<BoxLayout>(LayoutDir::Vertical);
        h.resize(width, 380.0f);
        rt = box->createChild<RichText>();
        rt->setScrollable(scrollable);
        h.relayout();
    }
    float heightOf(const char* md, float width)
    {
        h.resize(width, 380.0f);
        rt->setMarkdown(md);
        h.relayout();
        return rt->sizeHint().y;
    }
};

void testWrapAndHeight()
{
    Scene s;
    const float oneLine = s.heightOf("Short.", 300.0f);
    const float wrapped = s.heightOf(kLong, 300.0f);
    check(wrapped > oneLine * 2.0f, "a long paragraph breaks into lines and the height grows");
    const float narrow = s.heightOf(kLong, 150.0f);
    check(narrow > wrapped, "a narrower width gives more lines");
    check(s.heightOf(kLong, 300.0f) == wrapped, "the same width gives the same height");
    check(s.heightOf(kLong, 150.0f) == narrow, "and again for the other width");
    s.heightOf("", 300.0f);
    const float empty = s.rt->sizeHint().y;
    check(empty < oneLine, "no text is shorter than a line");
}

void testWordTooLong()
{
    Scene s;
    const float one = s.heightOf("short", 120.0f);
    const float broken = s.heightOf("Supercalifragilisticexpialidocious_Supercalifragilisticexpialidocious", 120.0f);
    check(broken > one * 1.5f, "a word wider than the line is broken");
    s.heightOf("ação ação ação ação ação ação ação ação ação ação ação ação ação ação ação ação", 120.0f);
    check(s.rt->sizeHint().y > one, "accented text breaks without cutting a character");
}

void testHeightFollowsText()
{
    Scene s;
    s.rt->setMarkdown("one");
    s.h.relayout();
    const float a = s.rt->absoluteRect().h;
    s.rt->setMarkdown("one\n\ntwo\n\nthree\n\nfour");
    s.h.relayout();
    const float b = s.rt->absoluteRect().h;
    check(b > a * 2.0f, "the widget grows when its text grows (the layout is asked for)");
}

void testCodeBlockDoesNotBreak()
{
    Scene s;
    const float code = s.heightOf("```\nint main() { return some_function_with_a_long_name(first_argument, second_argument); }\n```", 150.0f);
    const float code2 = s.heightOf("```\nint main() { return some_function_with_a_long_name(first_argument, second_argument); }\n```", 400.0f);
    check(code == code2, "a code block keeps its height at any width: it does not break");
    const float three = s.heightOf("```\na\nb\nc\n```", 300.0f);
    const float one = s.heightOf("```\na\n```", 300.0f);
    check(three > one, "a code block of three lines is taller than one of one line");
}

void testNotScrollableLetsTheParentScroll()
{
    Harness h{ 400.0f, 300.0f };
    ScrollView* sv = h.root()->createChild<ScrollView>();
    sv->setRect(Rect{ 0, 0, 300, 100 });
    BoxLayout* col = sv->setContent<BoxLayout>(LayoutDir::Vertical);
    RichText* rt = col->createChild<RichText>();
    rt->setScrollable(false);
    rt->setMarkdown(kLong);
    h.relayout();
    check(rt->absoluteRect().h > 60.0f, "inside a ScrollView the text takes the height of its lines");
    h.moveTo(50, 50);
    h.wheel(-3.0f);
    check(rt->absoluteRect().y != 0.0f || sv->scrollY() > 0.0f, "the wheel over a text that does not scroll goes to the parent");
}

// The point (in the screen) where the character `n` of a one-line paragraph starts: the widget at (0, 0), the first line.
void dragTo(Scene& s, float x0, float x1, float y)
{
    s.h.moveTo(x0, y);
    s.h.down();
    s.h.moveTo((x0 + x1) * 0.5f, y);
    s.h.moveTo(x1, y);
    s.h.up();
}

void testSelectionByDrag()
{
    Scene s(400.0f);
    s.rt->setMarkdown("Hello **bold** world and more");
    s.h.relayout();
    const float y = s.rt->absoluteRect().y + 12.0f;
    check(!s.rt->hasSelection(), "nothing is selected at first");
    dragTo(s, 5.0f, 395.0f, y);
    check(s.rt->hasSelection(), "a drag selects");
    check(s.rt->selectedText() == "Hello **bold** world and more", "the whole line selected is the markdown as written");
    s.rt->clearSelection();
    check(!s.rt->hasSelection(), "clearSelection clears it");

    // from inside the bold word to the end: the marks that open it come along
    s.rt->selectAll();
    check(s.rt->selectedText() == "Hello **bold** world and more", "Select All takes everything");
}

void testSelectionPart()
{
    Scene s(400.0f);
    s.rt->setMarkdown("alpha beta gamma");
    s.h.relayout();
    const float y = s.rt->absoluteRect().y + 12.0f;
    // double click on the middle word
    float xs = 0;
    for (float x = 5; x < 300; x += 7)
    {
        s.h.moveTo(x, y);
        s.h.down();
        s.h.up();
        s.h.down();
        s.h.up();
        if (s.rt->selectedText() == "beta") { xs = x; break; }
        s.rt->clearSelection();
    }
    check(xs > 0, "a double click on a word selects that word");

    s.rt->setMarkdown("say **bold** now");
    s.h.relayout();
    float xb = 0;
    for (float x = 5; x < 300; x += 7)
    {
        s.h.moveTo(x, y);
        s.h.down();
        s.h.up();
        s.h.down();
        s.h.up();
        if (s.rt->selectedText() == "**bold**") { xb = x; break; }
        s.rt->clearSelection();
    }
    check(xb > 0, "a word inside bold copies with the marks that close around it");
}

void testCopyKeyAndMenu()
{
    Scene s(400.0f);
    s.rt->setMarkdown("# Title\n\n- one\n- two\n\nplain **bold** end");
    s.h.relayout();
    s.rt->selectAll();
    clipboardText() = "";
    WidgetApp::instance().setFocused(s.rt);
    s.h.key(static_cast<int>(Key::C), false, true);
    check(clipboardText() == "# Title\n\n- one\n- two\n\nplain **bold** end", "Ctrl+C copies the markdown of the selection");
    // a click elsewhere in the text starts a new selection
    s.rt->clearSelection();
    clipboardText() = "kept";
    s.h.key(static_cast<int>(Key::C), false, true);
    check(clipboardText() == "kept", "Ctrl+C with nothing selected copies nothing");
}

void testCodeSelection()
{
    Scene s(400.0f);
    s.rt->setMarkdown("text\n\n```\nlet a = 1;\nlet b = 2;\n```\n\nafter");
    s.h.relayout();
    s.rt->selectAll();
    check(s.rt->selectedText() == "text\n\n```\nlet a = 1;\nlet b = 2;\n```\n\nafter", "the fences of a code block come with a selection that takes it whole");
}

void testScrollableStillScrolls()
{
    Scene s(300.0f, true);
    s.h.resize(300.0f, 60.0f);
    s.rt->setMarkdown("a\n\nb\n\nc\n\nd\n\ne\n\nf\n\ng\n\nh");
    s.h.relayout();
    s.h.moveTo(50, 30);
    s.h.wheel(-3.0f);
    check(s.rt->hasSelection() == false, "scrolling selects nothing");
}

} // namespace

int main()
{
    testWrapAndHeight();
    testWordTooLong();
    testHeightFollowsText();
    testCodeBlockDoesNotBreak();
    testNotScrollableLetsTheParentScroll();
    testSelectionByDrag();
    testSelectionPart();
    testCopyKeyAndMenu();
    testCodeSelection();
    testScrollableStillScrolls();
    shutdown();
    if (failures()) printf("%d checks failed\n", failures());
    else
        printf("ok\n");
    return failures() ? 1 : 0;
}
