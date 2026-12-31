// The windows of the demo's "Examples" menu.
#include "GalleryApps.hpp"

#include <igui/ConsoleView.hpp>
#include <igui/Gui.hpp>

#include <math.h>
#include <stdio.h>
#include <string.h>

namespace igui_gallery
{
void assetsExample(ig::Context& ui);

namespace
{

using Options = ig::Context::WindowOptions;

Options plain()
{
    Options options;
    options.saveSettings = false;
    return options;
}

void mainMenuBar(ig::Context& ui, bool* open)
{
    if (!ui.beginMainMenuBar()) return;
    if (ui.beginMenu("File"))
    {
        ui.menuItem("New");
        ui.menuItem("Open", "Ctrl+O");
        ui.menuSeparator();
        if (ui.menuItem("Close this bar")) *open = false;
        ui.endMenu();
    }
    if (ui.beginMenu("Edit"))
    {
        ui.menuItem("Undo", "Ctrl+Z");
        ui.menuItem("Redo", "Ctrl+Y", false);
        ui.endMenu();
    }
    ui.endMainMenuBar();
}

void assets(ig::Context& ui, bool* open)
{
    if (!ui.beginWindow("Example: Assets Browser", ig::Rect(20.0f, 140.0f, 500.0f, 420.0f), plain(),
                open))
        return;
    assetsExample(ui);
    ui.endWindow();
}

void consoleCommand(ig::ConsoleView& console, ig::StringView command, void*)
{
    if (command == ig::StringView("CLEAR")) console.clear();
    else if (command == ig::StringView("HELP"))
        console.add("Commands: HELP, CLEAR, CLASSIFY");
    else
        console.add("Unknown command", ig::ConsoleView::Level::Error);
}

void console(ig::Context& ui, bool* open)
{
    static ig::ConsoleView view;
    static bool started = false;
    if (!started)
    {
        const ig::StringView words[] = { "HELP", "CLEAR", "CLASSIFY" };
        view.setCompletions(ig::Span<const ig::StringView>(words, 3u));
        view.setCommandHandler(consoleCommand);
        view.add("Welcome to Dear iGUI!");
        view.add("Enter 'HELP' for help, Tab completes.");
        view.add("a warning", ig::ConsoleView::Level::Warning);
        view.add("[error] something went wrong", ig::ConsoleView::Level::Error);
        started = true;
    }
    if (!ui.beginWindow("Example: Console", ig::Rect(40.0f, 140.0f, 500.0f, 420.0f), plain(), open))
        return;
    view.draw(ui, "console", ui.availableHeight());
    ui.endWindow();
}

void customRendering(ig::Context& ui, bool* open)
{
    static float size = 36.0f;
    static float thickness = 3.0f;
    static ig::Color color(255u, 255u, 102u, 255u);
    static ig::Vec2 lines[64];
    static int count = 0;
    static bool drawing = false;
    if (!ui.beginWindow("Example: Custom rendering", ig::Rect(30.0f, 130.0f, 500.0f, 520.0f),
                plain(), open))
        return;
    if (ui.beginTabBar("tabs"))
    {
        if (ui.beginTabItem("Primitives"))
        {
            ui.dragFloat("Size", size, 8.0f, 60.0f, 0.2f);
            ui.dragFloat("Thickness", thickness, 1.0f, 8.0f, 0.05f);
            ui.dummy(ui.availableWidth(), size * 3.0f + 24.0f);
            const ig::Rect box = ui.itemRect();
            ig::DrawList& draw = ui.windowDrawList();
            const float half = size * 0.5f;
            const float step = size + 12.0f;
            for (int row = 0; row < 2; ++row)
            {
                float x = box.x + 6.0f;
                const float y = box.y + 6.0f + static_cast<float>(row) * step;
                const ig::Rect square(x, y, size, size);
                if (row == 0) draw.addRect(square, color, box, thickness);
                else draw.addRectFilled(square, color, box);
                x += step;
                const ig::Rect round(x, y, size, size);
                if (row == 0) draw.addRectRounded(round, 10.0f, color, box, thickness);
                else draw.addRectFilledRounded(round, 10.0f, color, box);
                x += step;
                const ig::Vec2 centre(x + half, y + half);
                if (row == 0) draw.addArc(centre, half, 0.0f, 6.2831853f, color, box, thickness);
                else draw.addCircleFilled(centre, half, color, box);
                x += step;
                ig::Vec2 curve[24];
                for (int i = 0; i < 24; ++i)
                {
                    const float t = static_cast<float>(i) / 23.0f;
                    curve[i] = ig::Vec2(x + t * size * 2.0f,
                            y + half - sinf(t * 6.2831853f) * half * 0.9f);
                }
                if (row == 0)
                    draw.addPolyline(ig::Span<const ig::Vec2>(curve, 24u), color, box, thickness);
                else
                    draw.addTriangleGradient(ig::Vec2(x, y + size), ig::Vec2(x + half, y),
                            ig::Vec2(x + size, y + size), ig::Color(255u, 60u, 60u, 255u),
                            ig::Color(60u, 255u, 60u, 255u), ig::Color(60u, 60u, 255u, 255u), box);
            }
            const ig::Rect wide(box.x + 6.0f, box.y + 6.0f + step * 2.0f, step * 5.0f, half);
            const ig::Color black(0u, 0u, 0u, 255u), white(255u, 255u, 255u, 255u);
            draw.addRectGradient(wide, black, white, white, black, box);
            ui.endTabItem();
        }
        if (ui.beginTabItem("Canvas"))
        {
            ui.label("Drag with the left button to add lines, right click for the menu.");
            const ig::Vec2 at = ui.cursor();
            const float width = ui.availableWidth();
            const float height = ui.availableHeight();
            ui.invisibleButton("canvas", ig::Rect(at.x, at.y, width, height));
            const ig::Rect box = ui.itemRect();
            const bool hovered = ui.isItemHovered();
            const ig::Vec2 pointer = ui.pointerPosition();
            const ig::Vec2 local(pointer.x - box.x, pointer.y - box.y);
            if (hovered && ui.isPointerClicked() && count + 2 <= 64)
            {
                lines[count] = lines[count + 1] = local;
                count += 2;
                drawing = true;
            }
            if (drawing) lines[count - 1] = local;
            if (ui.isPointerReleased()) drawing = false;
            if (ui.beginContextMenu("canvas menu", ig::Rect(at.x, at.y, width, height)))
            {
                if (ui.menuItem("Remove one", count > 0)) count -= 2;
                if (ui.menuItem("Remove all", count > 0)) count = 0;
                ui.endContextMenu();
            }
            ig::DrawList& draw = ui.windowDrawList();
            draw.addRectFilled(box, ig::Color(50u, 50u, 50u, 255u), box);
            const ig::Color grid(200u, 200u, 200u, 40u);
            for (float x = 64.0f; x < box.width; x += 64.0f)
                draw.addLine(ig::Vec2(box.x + x, box.y), ig::Vec2(box.x + x, box.y + box.height),
                        grid, box);
            for (float y = 64.0f; y < box.height; y += 64.0f)
                draw.addLine(ig::Vec2(box.x, box.y + y), ig::Vec2(box.x + box.width, box.y + y),
                        grid, box);
            for (int i = 0; i + 1 < count; i += 2)
                draw.addLine(ig::Vec2(box.x + lines[i].x, box.y + lines[i].y),
                        ig::Vec2(box.x + lines[i + 1].x, box.y + lines[i + 1].y), color, box, 2.0f);
            const ig::Rect frame(box.x + 0.5f, box.y + 0.5f, box.width - 1.0f, box.height - 1.0f);
            draw.addRect(frame, ig::Color(255u, 255u, 255u, 255u), box);
            ui.dummy(width, height);
            ui.endTabItem();
        }
        ui.endTabBar();
    }
    ui.endWindow();
}

struct Document
{
    const char* name;
    bool open;
    bool dirty;
};

void documents(ig::Context& ui, bool* open)
{
    static Document docs[] = { { "Lettuce", true, false }, { "Eggplant", true, true },
        { "Carrot", true, false }, { "Tomato", false, false },
        { "A Rather Long Title", false, false } };
    // The one whose x was pressed with changes in it.
    static int asking = -1;
    static ig::String text[5];
    if (!ui.beginWindow("Example: Documents", ig::Rect(30.0f, 140.0f, 500.0f, 360.0f), plain(),
                open))
        return;
    if (ui.beginMenuBar(ig::Rect(0.0f, 0.0f, ui.availableWidth(), 24.0f)))
    {
        if (ui.beginMenu("File"))
        {
            for (Document& doc: docs)
                if (ui.menuItem(doc.name, !doc.open)) doc.open = true;
            ui.menuSeparator();
            if (ui.menuItem("Close all"))
                for (Document& doc: docs) doc.open = doc.dirty;
            ui.endMenu();
        }
        ui.endMenuBar();
    }
    if (ui.beginTabBar("documents", ig::Context::TabBarFlags::Reorderable |
                                            ig::Context::TabBarFlags::AutoSelectNewTabs))
    {
        for (int i = 0; i < 5; ++i)
        {
            Document& doc = docs[i];
            if (!doc.open) continue;
            bool keep = true;
            const unsigned flags =
                    doc.dirty ? unsigned(ig::Context::TabItemFlags::UnsavedDocument) : 0u;
            if (ui.beginTabItem(doc.name, &keep, flags))
            {
                ui.pushId(static_cast<uint64_t>(i));
                if (ui.button("Save")) doc.dirty = false;
                ui.sameLine();
                if (ui.button("Close")) keep = false;
                if (ui.inputTextMultiline("##text", text[i], 0.0f, 180.0f)) doc.dirty = true;
                ui.popId();
                ui.endTabItem();
            }
            if (keep) continue;
            if (doc.dirty) asking = i;
            else doc.open = false;
        }
        ui.endTabBar();
    }
    if (asking >= 0) ui.openPopup("Save?");
    if (ui.beginPopupModal("Save?"))
    {
        ui.label("Save the changes to this document?");
        const bool yes = ui.button("Yes");
        ui.sameLine();
        const bool no = ui.button("No");
        ui.sameLine();
        if ((yes || no) && asking >= 0) docs[asking].open = docs[asking].dirty = false;
        if (ui.button("Cancel") || yes || no)
        {
            asking = -1;
            ui.closeCurrentPopup();
        }
        ui.endPopup();
    }
    ui.endWindow();
}

void log(ig::Context& ui, bool* open)
{
    static ig::ConsoleView view;
    static int lines = 0;
    if (!ui.beginWindow("Example: Log", ig::Rect(40.0f, 160.0f, 480.0f, 360.0f), plain(), open))
        return;
    if (ui.button("Add 5 entries") || lines == 0)
    {
        static const char* const kWords[] = { "Bumfuzzled", "Cattywampus", "Snickersnee",
            "Abibliophobia", "Absquatulate" };
        for (int i = 0; i < 5; ++i, ++lines)
        {
            char line[96];
            snprintf(line, sizeof(line), "[%05d] [%s] Hello, here is a word: '%s'", lines,
                    i == 3 ? "warn" : "info", kWords[lines % 5]);
            view.add(line, i == 3 ? ig::ConsoleView::Level::Warning
                                  : ig::ConsoleView::Level::Info);
        }
    }
    view.draw(ui, "log", ui.availableHeight());
    ui.endWindow();
}

void propertyEditor(ig::Context& ui, bool* open)
{
    static float left = 160.0f;
    static ig::TextFilter filter;
    static int selected = 0;
    static bool expanded[4] = { true, false, false, false };
    static ig::String names[4];
    static float position[4][3];
    static int integer[4];
    static bool enabled[4];
    static ig::Color colors[4];
    static bool made = false;
    for (int i = 0; !made && i < 4; ++i)
    {
        char name[24];
        snprintf(name, sizeof(name), "Object %d", i);
        names[i] = name;
        integer[i] = 100 + i;
        enabled[i] = true;
        colors[i] = ig::Color::FromHSV(static_cast<float>(i) * 90.0f, 0.6f, 0.9f);
    }
    made = true;
    if (!ui.beginWindow("Example: Property editor", ig::Rect(20.0f, 140.0f, 520.0f, 360.0f),
                plain(), open))
        return;
    const float height = ui.availableHeight();
    if (ui.beginChild("tree", height, true, left))
    {
        ui.inputTextFilter("##filter", filter);
        for (int i = 0; i < 4; ++i)
        {
            if (!filter.passes(names[i])) continue;
            ui.pushId(static_cast<uint64_t>(i));
            ig::TreeStyle style;
            style.selected = selected == i;
            ui.treeNode(names[i], expanded[i], style);
            if (ui.isItemClicked()) selected = i;
            if (expanded[i])
            {
                ui.indent();
                ui.label("Child A");
                ui.label("Child B");
                ui.unindent();
            }
            ui.popId();
        }
        ui.endChild();
    }
    ui.sameLine();
    if (ui.beginChild("properties", height))
    {
        ui.pushId(static_cast<uint64_t>(selected));
        ui.separatorText(names[selected]);
        if (ui.beginPropertyRow("Name", 90.0f))
        {
            ui.inputText("##name", names[selected]);
            ui.endPropertyRow();
        }
        if (ui.beginPropertyRow("Enabled", 90.0f))
        {
            ui.checkbox("##enabled", enabled[selected]);
            ui.endPropertyRow();
        }
        if (ui.beginPropertyRow("Count", 90.0f))
        {
            ui.dragInt("##count", integer[selected], 0, 1000);
            ui.endPropertyRow();
        }
        if (ui.beginPropertyRow("Position", 90.0f))
        {
            ui.dragFloat3("##position", position[selected][0], position[selected][1],
                    position[selected][2], -100.0f, 100.0f, 0.1f);
            ui.endPropertyRow();
        }
        if (ui.beginPropertyRow("Color", 90.0f))
        {
            ui.colorButton("##color", colors[selected], 60.0f, 19.0f);
            ui.endPropertyRow();
        }
        ui.popId();
        ui.endChild();
    }
    ui.endWindow();
}

void simpleLayout(ig::Context& ui, bool* open)
{
    static int selected = 0;
    if (!ui.beginWindow("Example: Simple layout", ig::Rect(40.0f, 140.0f, 480.0f, 340.0f), plain(),
                open))
        return;
    ig::Context::ChildOptions list;
    list.width = 150.0f;
    list.resizeX = true;
    if (ui.beginChild("left", list))
    {
        for (int i = 0; i < 100; ++i)
        {
            char line[24];
            snprintf(line, sizeof(line), "MyObject %d", i);
            if (ui.selectable(line, selected == i)) selected = i;
        }
        ui.endChild();
    }
    ui.sameLine();
    ui.beginGroup();
    const float buttons = ui.theme().widgetHeight + ui.theme().itemSpacing;
    if (ui.beginChild("view", ui.availableHeight() - buttons, false))
    {
        char line[24];
        snprintf(line, sizeof(line), "MyObject: %d", selected);
        ui.separatorText(line);
        if (ui.beginTabBar("tabs"))
        {
            if (ui.beginTabItem("Description"))
            {
                ui.textWrapped("Lorem ipsum dolor sit amet, consectetur adipiscing elit, sed do "
                               "eiusmod tempor incididunt ut labore et dolore magna aliqua.");
                ui.endTabItem();
            }
            if (ui.beginTabItem("Details"))
            {
                ui.label("ID: 0123456789");
                ui.endTabItem();
            }
            ui.endTabBar();
        }
        ui.endChild();
    }
    ui.button("Revert");
    ui.sameLine();
    ui.button("Save");
    ui.endGroup();
    ui.endWindow();
}

void overlay(ig::Context& ui, bool* open)
{
    static int corner = 1;
    Options options = plain();
    options.titleBar = options.move = options.resize = false;
    options.fixedBounds = options.autoResize = true;
    options.focusOnAppearing = false;
    options.navigation = false;
    options.backgroundAlpha = 0.45f;
    options.pivot = ig::Vec2(corner & 1 ? 1.0f : 0.0f, corner & 2 ? 1.0f : 0.0f);
    const ig::Vec2 screen = ui.displaySize();
    const float top = 100.0f;
    const ig::Rect at(corner & 1 ? screen.x - 10.0f : 10.0f, corner & 2 ? screen.y - 10.0f : top,
            0.0f, 0.0f);
    if (!ui.beginWindow("Example: Simple overlay", at, options)) return;
    ui.label("Simple overlay");
    ui.label("(right click to change the corner)");
    char line[64];
    const ig::Vec2 pointer = ui.pointerPosition();
    snprintf(line, sizeof(line), "Pointer: %.0f, %.0f", static_cast<double>(pointer.x),
            static_cast<double>(pointer.y));
    ui.label(line);
    if (ui.beginWindowContextMenu())
    {
        static const char* const kNames[] = { "Top left", "Top right", "Bottom left",
            "Bottom right" };
        for (int i = 0; i < 4; ++i)
            if (ui.menuItem(kNames[i], "", true, corner == i)) corner = i;
        if (ui.menuItem("Close")) *open = false;
        ui.endContextMenu();
    }
    ui.endWindow();
}

void autoResize(ig::Context& ui, bool* open)
{
    static int lines = 10;
    Options options = plain();
    options.autoResize = true;
    if (!ui.beginWindow("Example: Auto-resizing window", ig::Rect(60.0f, 160.0f, 0.0f, 0.0f),
                options, open))
        return;
    ui.label("The window is as large as what is in it.");
    ui.sliderInt("Lines", lines, 1, 20, 260.0f);
    for (int i = 0; i < lines; ++i)
    {
        char line[64];
        snprintf(line, sizeof(line), "%*sThis is line %d", i * 4, "", i);
        ui.label(line);
    }
    ui.endWindow();
}

void constrained(ig::Context& ui, bool* open)
{
    static int kind = 0;
    static const ig::StringView kKinds[] = { "Between 100x100 and 500x500", "Only the height",
        "Only the width" };
    Options options = plain();
    options.minimumSize = ig::Vec2(100.0f, 100.0f);
    options.maximumSize = ig::Vec2(500.0f, 500.0f);
    if (kind == 1) options.minimumSize.x = options.maximumSize.x = 320.0f;
    if (kind == 2) options.minimumSize.y = options.maximumSize.y = 180.0f;
    if (!ui.beginWindow("Example: Constrained resize", ig::Rect(60.0f, 180.0f, 360.0f, 180.0f),
                options, open))
        return;
    ui.comboBox("##limits", kind, ig::Span<const ig::StringView>(kKinds, 3u));
    const ig::Rect bounds = ui.windowBounds("Example: Constrained resize");
    char line[48];
    snprintf(line, sizeof(line), "%.0f x %.0f", static_cast<double>(bounds.width),
            static_cast<double>(bounds.height));
    ui.label(line);
    ui.endWindow();
}

void fullscreen(ig::Context& ui, bool* open)
{
    if (!ui.beginMainWindow("Example: Fullscreen window", open)) return;
    ui.label("This window follows the size of the display.");
    if (ui.button("Close")) *open = false;
    ui.endWindow();
}

void longText(ig::Context& ui, bool* open)
{
    static int lines = 1000;
    if (!ui.beginWindow("Example: Long text display", ig::Rect(40.0f, 140.0f, 480.0f, 400.0f),
                plain(), open))
        return;
    char line[96];
    snprintf(line, sizeof(line), "%d lines, only the ones in view are submitted", lines);
    ui.label(line);
    if (ui.button("Clear")) lines = 0;
    ui.sameLine();
    if (ui.button("Add 1000 lines")) lines += 1000;
    const float height = ui.theme().fontSize + 2.0f;
    int first = 0;
    int last = 0;
    if (ui.beginVirtualList("log", lines, height, ui.availableHeight(), first, last))
    {
        for (int i = first; i < last; ++i)
        {
            const ig::Rect row = ui.virtualListItemRect(i);
            snprintf(line, sizeof(line), "%d The quick brown fox jumps over the lazy dog", i);
            ui.label(line, ig::Vec2(row.x, row.y));
        }
        ui.endVirtualList();
    }
    ui.endWindow();
}

void windowTitles(ig::Context& ui, bool* open)
{
    if (ui.beginWindow("Same title as another window##1", ig::Rect(40.0f, 140.0f, 330.0f, 80.0f),
                plain(), open))
    {
        ui.label("This is window 1.");
        ui.endWindow();
    }
    if (ui.beginWindow("Same title as another window##2", ig::Rect(40.0f, 235.0f, 330.0f, 80.0f),
                plain(), open))
    {
        ui.label("This is window 2.");
        ui.endWindow();
    }
    const double seconds = ui.time();
    char title[64];
    snprintf(title, sizeof(title), "Animated title %c %d###AnimatedTitle",
            "|/-\\"[static_cast<int>(seconds * 4.0) & 3], static_cast<int>(seconds));
    if (ui.beginWindow(title, ig::Rect(40.0f, 330.0f, 330.0f, 80.0f), plain(), open))
    {
        ui.label("The title changes, the window stays the same.");
        ui.endWindow();
    }
}

struct App
{
    const char* name;
    void (*draw)(ig::Context&, bool*);
    bool open;
};

App gApps[] = { { "Main menu bar", mainMenuBar, false }, { "Assets Browser", assets, false },
    { "Console", console, false }, { "Custom rendering", customRendering, false },
    { "Documents", documents, false }, { "Log", log, false },
    { "Property editor", propertyEditor, false }, { "Simple layout", simpleLayout, false },
    { "Simple overlay", overlay, false }, { "Auto-resizing window", autoResize, false },
    { "Constrained-resizing window", constrained, false },
    { "Fullscreen window", fullscreen, false }, { "Long text display", longText, false },
    { "Manipulating window titles", windowTitles, false } };

} // namespace

void appsMenu(ig::Context& ui)
{
    for (App& app: gApps) ui.menuCheckbox(app.name, app.open);
}

void drawApps(ig::Context& ui)
{
    for (App& app: gApps)
        if (app.open) app.draw(ui, &app.open);
}

bool openApp(const char* name)
{
    bool found = false;
    for (App& app: gApps)
        if (strcmp(app.name, name) == 0 || strcmp(name, "all") == 0) found = app.open = true;
    return found;
}

} // namespace igui_gallery
