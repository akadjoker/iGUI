// The ConsoleWidget's messages of several lines: a row as tall as the lines it shows, rows that never
// overlap, a long log that costs only the rows in sight, and the details below the list.
// CONSOLE_SHOT=<file.ppm> writes the picture of the first case.
#include "RasterScreen.hpp"

#include <igui/widgets/ConsoleWidget.hpp>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

using namespace ig::retained;
using namespace rh;

namespace
{

constexpr float kLine = 18.0f;
constexpr const char* kTrace = "NullReferenceException: Object reference not set\n"
                               "  at Player.Move in /project/Assets/Player.cs:line 42\n"
                               "  at Player.Update in /project/Assets/Player.cs:line 12\n";

ConsoleWidget* makeConsole(Harness& h, float height)
{
    ConsoleWidget* con = h.root()->createChild<ConsoleWidget>();
    con->setRect({ 0.0f, 0.0f, 600.0f, height });
    con->setShowInput(false);
    con->setShowToolbar(false);
    con->setCollapseDuplicates(false);
    h.relayout();
    return con;
}

bool near(float a, float b)
{
    return a - b < 0.51f && b - a < 0.51f;
}

size_t vertices()
{
    return GetDrawList().vertices().size();
}

// Two presses close enough in time for a double click.
void doubleClick(Harness& h, float x, float y)
{
    h.click(x, y);
    h.click(x, y);
}

void savePicture(const Shot& shot)
{
    const char* path = getenv("CONSOLE_SHOT");
    FILE* f = path ? fopen(path, "wb") : nullptr;
    if (!f) return;
    fprintf(f, "P6\n%d %d\n255\n", shot.w, shot.h);
    for (uint32_t p: shot.px)
    {
        const unsigned char rgb[3] = { static_cast<unsigned char>(p >> 16), static_cast<unsigned char>(p >> 8),
            static_cast<unsigned char>(p) };
        fwrite(rgb, 1, 3, f);
    }
    fclose(f);
}

void testRows()
{
    Screen s(600.0f, 300.0f);
    Harness& h = s.h;
    ConsoleWidget* con = makeConsole(h, 300.0f);
    con->log(LogLevel::Info, "one");
    con->log(LogLevel::Error, kTrace);
    con->log(LogLevel::Info, "three");
    con->log(LogLevel::Warn, "four\r\n");
    h.frames(2);

    const LogEntry* at[6];
    for (int i = 0; i < 6; ++i)
    {
        h.click(100.0f, (static_cast<float>(i) + 0.5f) * kLine);
        at[i] = con->selectedEntry();
    }
    check(at[0] && at[0]->message == "one", "the first row is one line tall");
    check(at[1] && at[1]->message == kTrace && at[2] == at[1], "a message of three lines takes two lines of the list");
    check(at[3] && at[3]->message == "three", "the next message begins below it");
    check(at[4] && at[4]->lines == 1, "a line end at the end of a message is not one more line");
    check(!at[5], "below the last row there is no message");

    // The pixels of the row after the trace are the same as with a message of two lines before it.
    con->clear();
    con->log(LogLevel::Info, "a\nb\nc\nd\ne");
    con->log(LogLevel::Info, "next");
    h.frames(2);
    const Shot many = s.take();
    con->clear();
    con->log(LogLevel::Info, "a\nb");
    con->log(LogLevel::Info, "next");
    h.frames(2);
    const Shot two = s.take();
    check(differing(many, two, 0, 36, 600, 300) == 0, "no line of a message is drawn over the rows after it");
    check(differing(many, two, 0, 0, 600, 36) > 0, "and a message with more lines than its row says so");

    con->clear();
    con->setRowLines(1);
    con->log(LogLevel::Info, "a\nb");
    con->log(LogLevel::Info, "next");
    h.frames(2);
    h.click(100.0f, 1.5f * kLine);
    check(con->selectedEntry() && con->selectedEntry()->message == "next", "setRowLines(1): every row is one line");
}

void testLongLog()
{
    Harness h(600.0f, 300.0f);
    ConsoleWidget* con = makeConsole(h, 300.0f);
    con->setMaxLines(50000);
    for (int i = 0; i < 20; ++i) con->log(LogLevel::Info, i % 2 ? "a\nb\nc" : "single");
    h.frames(2);
    const size_t few = vertices();
    for (int i = 0; i < 60000; ++i) con->log(LogLevel::Info, i % 2 ? "a\nb\nc" : "single");
    h.frames(2);
    const size_t lots = vertices();
    check(lots < few + few / 4, "sixty thousand messages draw what twenty do");
    check(con->messageCount(LogLevel::Info) == 50000, "and the oldest are dropped");

    h.click(100.0f, 295.0f);
    check(con->selectedEntry() && con->selectedEntry()->message == "a\nb\nc", "the list is at its end");
    h.wheel(4.0f);
    h.click(100.0f, 10.0f);
    const LogEntry* entry = con->selectedEntry();
    const String picked = entry ? entry->message : String();
    for (int i = 0; i < 501; ++i) con->log(LogLevel::Info, "single");
    h.frames(2);
    h.click(100.0f, 10.0f);
    check(con->selectedEntry() == entry && entry->message == picked, "scrolled up, dropping old messages moves nothing");
    con->clear();
    h.frames(2);
    check(!con->selectedEntry(), "Clear takes the selection");
}

void testSelection()
{
    Harness h(600.0f, 90.0f);
    ConsoleWidget* con = makeConsole(h, 90.0f);
    con->setMaxLines(30);
    for (int i = 0; i < 30; ++i) con->log(i % 3 ? LogLevel::Info : LogLevel::Warn, String("m") + String::number(i));
    h.frames(2);
    h.click(100.0f, 85.0f);
    check(con->selectedEntry() && con->selectedEntry()->message == "m29", "the last message is picked");
    for (int i = 0; i < 9; ++i) h.key(Key::Up);
    check(con->selectedEntry()->message == "m20", "Up goes back");
    h.click(100.0f, 9.0f);
    check(con->selectedEntry()->message == "m20", "and the list follows it");
    con->log(LogLevel::Info, "new");
    check(con->selectedEntry()->message == "m20", "the selection stays on its message when the oldest goes");
    con->setFilter(LogLevel::Info, false);
    check(!con->selectedEntry(), "a message that is filtered out is not selected");
    con->setFilter(LogLevel::Info, true);
    check(con->selectedEntry() && con->selectedEntry()->message == "m20", "and it is again when the filter goes");

    int opened = 0;
    con->entryOpened.connect([&](const LogEntry&) { ++opened; });
    h.key(Key::Return);
    check(opened == 1, "Return opens the selected message");
    h.frames(60);
    doubleClick(h, 100.0f, 30.0f);
    check(opened == 2, "and so does a double click");
}

void testDetails()
{
    Screen s(600.0f, 300.0f);
    Harness& h = s.h;
    ConsoleWidget* con = makeConsole(h, 300.0f);
    con->setShowDetails(true);
    con->setDetailsHeight(100.0f);
    con->log(LogLevel::Info, "one");
    con->log(LogLevel::Error, kTrace);
    h.relayout();
    h.frames(2);
    TextEdit* details = con->detailsView();
    check(details && details->text().empty(), "nothing selected, nothing in the details");
    if (!details) return;
    check(near(details->rect().y, 200.0f) && near(details->rect().h, 100.0f), "they are at the bottom, as tall as asked");

    h.click(100.0f, 30.0f);
    h.frames(2);
    check(details->text() == kTrace, "the details show the whole text of the selected message");
    savePicture(s.take());

    String line;
    con->detailActivated.connect([&](const String& text) { line = text; });
    h.frames(60);
    const float rowH = 100.0f / 7.0f; // near enough: any height inside the second line
    doubleClick(h, 60.0f, details->absoluteRect().y + rowH * 1.6f);
    check(line == "  at Player.Move in /project/Assets/Player.cs:line 42", "a double click hands over the line");
    line.clear();
    h.key(Key::Return);
    check(line == "  at Player.Move in /project/Assets/Player.cs:line 42", "and Return in the details too");
    h.key(Key::A, false, true);
    h.key(Key::C, false, true);
    check(clipboardText() == kTrace, "the details are selected and copied");
    h.type("x");
    check(details->text() == kTrace, "and cannot be written on");

    // The handle: up makes the details taller; both keep a minimum.
    h.moveTo(300.0f, 197.0f);
    check(con->cursor() == CursorType::SizeV, "the handle shows it can be dragged");
    h.down();
    h.moveTo(300.0f, 147.0f);
    h.up();
    h.frames(2);
    check(near(details->rect().h, 150.0f), "dragging the handle resizes the details");
    h.down();
    h.moveTo(300.0f, -400.0f);
    h.up();
    h.frames(2);
    check(details->rect().h < 270.0f, "the list keeps a minimum");
    h.moveTo(100.0f, 9.0f);
    h.wheel(4.0f);
    h.click(100.0f, 9.0f);
    h.frames(2);
    check(details->text() == "one", "the next selection replaces the text");

    con->setFilter(LogLevel::Info, false);
    check(details->text().empty(), "a message filtered out leaves the details");
    con->setFilter(LogLevel::Info, true);
    con->clear();
    check(details->text().empty(), "and so does Clear");
    con->setShowDetails(false);
    h.frames(2);
    check(!details->isVisible(), "the details can be hidden");
    for (float size: { 60.0f, 10.0f, 1.0f, 0.0f })
    {
        con->setShowDetails(true);
        con->setRect({ 0.0f, 0.0f, size, size });
        h.relayout();
        h.frames(1);
        check(details->rect().h >= 0.0f, "a console of almost no size");
    }
}

} // namespace

int main()
{
    testRows();
    testLongLog();
    testSelection();
    testDetails();
    shutdown();
    if (failures()) printf("%d failure(s)\n", failures());
    else
        printf("console: all checks passed\n");
    return failures() == 0 ? 0 : 1;
}
