#include "ZenDriver.hpp"

#if defined(__linux__)
#include "AllocCounter.hpp"
#endif

#include <igui/widgets/LayoutWidgets.hpp>
#include <igui/widgets/DockPanel.hpp>
#include <igui/widgets/MenuWidgets.hpp>
#include <igui/widgets/TextInputWidgets.hpp>
#include <igui/widgets/ToolBar.hpp>

#ifdef IGUI_ZEN_IMMEDIATE_INPUT
#include "InteractionHarness.hpp"
#endif

using namespace ig::retained;
using igui_test::ZenDriver;

namespace ig::zen
{

struct AppTestAccess
{
    static void event(App& app, const ::Event& event, ig::retained::IO& io)
    {
        app.handleEvent(app.window(), event, io);
    }
};

} // namespace ig::zen

namespace
{

class EventProbe : public Widget
{
public:
    void onMousePress(MouseEvent& e) override
    {
        ++presses;
        if (e.clickCount == 2) ++doubles;
        Widget::onMousePress(e);
    }

    void onMouseScroll(MouseEvent& e) override
    {
        ++scrolls;
        wheel += e.scrollY;
        e.consumed = true;
    }

    int presses = 0;
    int doubles = 0;
    int scrolls = 0;
    float wheel = 0.0f;
};

void preEdit(ZenDriver& driver, const char* text)
{
    ::Event event{};
    event.type = EVENT_TEXT_EDIT;
    const int length = snprintf(event.data.edit.text, sizeof event.data.edit.text, "%s", text);
    assert(length >= 0 && static_cast<size_t>(length) < sizeof event.data.edit.text);
    event.data.edit.cursor = length;
    driver.app.setInputHook([&](int, IO& io) { ig::zen::AppTestAccess::event(driver.app, event, io); });
    driver.frames();
    driver.app.setInputHook(nullptr);
}

template<typename Field>
void history(ZenDriver& driver, Field& field)
{
    driver.click(driver.find(field));
    driver.frames();
    assert(driver.app.widgets().focused() == &field);
    driver.type("xé");
    driver.frames();
    assert(field.text() == "xé");
    driver.key(KEY_LEFT);
    driver.key(KEY_DELETE);
    driver.frames();
    assert(field.text() == "x");
    driver.key(KEY_Z, KEYMOD_CTRL);
    driver.frames();
    assert(field.text() == "xé");
    driver.key(KEY_Z, KEYMOD_CTRL | KEYMOD_SHIFT);
    driver.frames();
    assert(field.text() == "x");
    driver.key(KEY_Z, KEYMOD_CTRL);
    driver.frames();
    assert(field.text() == "xé");
    driver.key(KEY_Y, KEYMOD_CTRL);
    driver.frames();
    assert(field.text() == "x");
    driver.type("👍🏽");
    driver.frames();
    driver.key(KEY_LEFT);
    driver.key(KEY_RIGHT);
    driver.key(KEY_BACKSPACE);
    driver.frames();
    assert(field.text() == "x");
}

void composition(ZenDriver& driver, TextInput& single, TextEdit& multi)
{
    auto& widgets = driver.app.widgets();
    multi.setWordWrap(true);
    String lines;
    for (int i = 0; i < 36; ++i) lines += "First line\n";
    for (int i = 0; i < 90; ++i) lines += "word ";
    for (int i = 0; i < 20; ++i) lines += "\nLast line";
    multi.setText(lines);
    multi.setCursorPos(36, 414);
    driver.key(KEY_RIGHT);
    driver.frames();
    assert(multi.firstVisibleLine() > 0);
    const ig::Rect caret = multi.textInputRect();
    assert(caret.h > 0.0f);

    preEdit(driver, "ação");
    assert(multi.text() == lines && multi.textInputRect().x > caret.x);
    preEdit(driver, "");
    assert(multi.text() == lines && multi.textInputRect().x == caret.x);
    preEdit(driver, "東京");
    driver.type("é");
    driver.frames();
    const String committed = multi.text();
    assert(committed.size() == lines.size() + 2 && committed.substr(36 * 11 + 415, 2) == "é");
    const ig::Rect afterCommit = multi.textInputRect();
    preEdit(driver, "pending");
    driver.click(driver.find(single));
    driver.frames();
    assert(widgets.focused() == &single && window_text_input_active(driver.app.window()));
    widgets.setFocused(&multi);
    driver.frames();
    assert(multi.text() == committed && multi.textInputRect().x == afterCommit.x);
    multi.scrollToRow(multi.firstVisibleLine() + 2);
    driver.frames();
    assert(multi.textInputRect().y != afterCommit.y);
}

void splitters(ZenDriver& driver)
{
    auto& widgets = driver.app.widgets();
    auto* root = widgets.addStage("splitters");
    auto* body = root->createChild<BoxLayout>(LayoutDir::Vertical);
    body->setStretch(1);
    auto* before = body->createChild<Button>("Before");
    auto* splitter = body->createChild<Splitter>();
    splitter->setStretch(1);
    auto* pane = splitter->createChild<Panel>();
    splitter->createChild<Panel>();
    splitter->setCollapsible(0, true);
    auto* after = body->createChild<Button>("After");
    auto* dock = body->createChild<DockPanel>();
    dock->setStretch(1);
    dock->addPanel<Panel>("Tools");
    dock->addPanel<Panel>("Canvas");
    auto* timeline = dock->addPanel<Panel>("Timeline");
    dock->splitOff("Tools", DockSide::Left, 0.25f);
    dock->splitOff("Timeline", DockSide::Bottom, 0.35f);
    dock->setCollapsible("Tools", true);
    dock->setCollapsible("Timeline", true);
    Theme::instance().layout.splitAnimationSeconds = 0.0f;
    widgets.setStage("splitters");
    driver.frames();

    auto press = [&](int key) {
        driver.key(key);
        driver.frames();
    };
    const float paneWidth = pane->rect().w;
    press(KEY_TAB);
    assert(widgets.focused() == before);
    press(KEY_TAB);
    auto* handle = widgets.focused();
    assert(handle && handle != before && handle != after);
    press(KEY_ENTER);
    assert(splitter->isCollapsed(0));
    press(KEY_SPACE);
    assert(!splitter->isCollapsed(0));
    press(KEY_RIGHT);
    assert(pane->rect().w > paneWidth);

    assert(widgets.setTabOrder(before, after) && widgets.setTabOrder(after, handle));
    widgets.setFocused(before);
    press(KEY_TAB);
    assert(widgets.focused() == after);
    press(KEY_TAB);
    assert(widgets.focused() == handle);

    press(KEY_TAB);
    auto* leftDivider = widgets.focused();
    assert(leftDivider && leftDivider->parent() == dock);
    const float timelineHeight = timeline->rect().h;
    press(KEY_TAB);
    auto* bottomDivider = widgets.focused();
    assert(bottomDivider && bottomDivider->parent() == dock && bottomDivider != leftDivider);
    press(KEY_UP);
    const float enlarged = timeline->rect().h;
    assert(enlarged > timelineHeight);
    press(KEY_DOWN);
    assert(timeline->rect().h < enlarged);
    driver.key(KEY_TAB, KEYMOD_SHIFT);
    driver.frames();
    assert(widgets.focused() == leftDivider);
    press(KEY_ENTER);
    assert(dock->isCollapsed("Tools"));
    press(KEY_SPACE);
    assert(!dock->isCollapsed("Tools"));

    dock->hidePanel("Timeline");
    driver.frames();
    const String saved = dock->saveLayout();
    dock->showPanel("Timeline");
    driver.frames();
    assert(timeline->isVisible());
    assert(dock->restoreLayout(saved));
    driver.frames();
    assert(dock->isPanelHidden("Timeline") && !timeline->isVisible() && dock->saveLayout() == saved);
}

void dockDrops(ZenDriver& driver)
{
    auto& widgets = driver.app.widgets();
    auto* stage = widgets.addStage("dock");
    auto* dock = stage->createChild<DockPanel>();
    dock->setStretch(1);
    auto* target = dock->addPanel<Panel>("Target");
    auto* source = dock->addPanel<Panel>("Source");
    dock->splitOff("Source", DockSide::Left, 0.3f);
    widgets.setStage("dock");
    driver.frames();
    const String initial = dock->saveLayout();
    const ig::Vec2 zones[] = {{0.05f, 0.5f}, {0.95f, 0.5f}, {0.5f, 0.05f}, {0.5f, 0.95f}, {0.5f, 0.5f}};
    for (int i = 0; i < 5; ++i)
    {
        assert(dock->restoreLayout(initial));
        driver.frames();
        const auto src = source->absoluteRect();
        const auto dst = target->absoluteRect();
        const float tabHeight = dock->tabBarHeight();
        driver.drag({src.x + 15.0f, src.y - tabHeight * 0.5f},
                {dst.x + zones[i].x * dst.w, dst.y - tabHeight + zones[i].y * (dst.h + tabHeight)});
        const auto moved = source->absoluteRect();
        const auto remaining = target->absoluteRect();
        assert(source->isVisible());
        if (i == 0) assert(moved.right() <= remaining.x);
        if (i == 1) assert(remaining.right() <= moved.x);
        if (i == 2) assert(moved.bottom() <= remaining.y);
        if (i == 3) assert(remaining.bottom() <= moved.y);
        if (i == 4) assert(!target->isVisible());
        const String saved = dock->saveLayout();
        assert(saved != initial && dock->restoreLayout(initial) && dock->restoreLayout(saved));
        driver.frames();
        assert(dock->saveLayout() == saved);
        if (i == 4)
        {
            driver.click({moved.x + 15.0f, moved.y - tabHeight * 0.5f});
            driver.frames();
            assert(target->isVisible() && !source->isVisible());
        }
    }
}

void typingBurst(ZenDriver& driver, TextInput& input)
{
    const int frames = 64;
    String initial;
    for (int i = 0; i < 512; ++i) initial += "rápido ";
    input.setText(initial);
    input.setCursorPos(static_cast<int>(initial.size()));
    driver.click(driver.find(input));
    driver.frames();
    driver.key(KEY_END);
    driver.frames();
    double total = 0.0;
    double worst = 0.0;
    for (int i = 0; i < frames; ++i)
    {
        const auto count = input.text().size();
        const int painted = driver.app.paintedFrames();
        const double start = time_seconds();
        driver.type("é");
        driver.frames();
        const double ms = (time_seconds() - start) * 1000.0;
        total += ms;
        if (ms > worst) worst = ms;
        assert(input.text().size() == count + 2 && driver.app.paintedFrames() == painted + 1);
    }
    assert(input.text().size() == initial.size() + frames * 2);
    printf("TextInput, %zu bytes, %d typing frames: %.2f ms mean, %.2f ms max\n",
            input.text().size(), frames, total / frames, worst);
}

#ifdef IGUI_ZEN_IMMEDIATE_INPUT
void immediate(ZenDriver& driver)
{
    auto& widgets = driver.app.widgets();
    widgets.addStage("immediate");
    widgets.setStage("immediate");
    ig::TestBackend backend;
    ig::Context context(backend);
    ig::String single;
    ig::String multi = "First\nSecond\nThird\nFourth";
    bool collapsed = false;
    float position = 110.0f;
    size_t vertices = 0;
    context.theme().windowPadding = 0.0f;
    context.theme().splitAnimationSeconds = 0.0f;
    driver.app.bindImmediateInput(&context);
    driver.app.setFrameCallback([&](float dt) {
        context.beginFrame(ig::FrameInfo(640, 480, 1, dt));
        context.beginMainWindow("Input");
        context.splitter("grip", position, collapsed, 40, 260, ig::SplitterAxis::Vertical, {10, 0, 400, 56}, 6);
        context.inputText("Single", single, {10, 60, 300, 30});
        context.inputTextMultiline("Multi", multi, {10, 100, 300, 55});
        context.endWindow();
        vertices = context.endFrame().vertices.size();
    });
    auto press = [&](int key, int mods = 0) {
        driver.key(key, mods);
        driver.frames();
    };
    driver.frames();
    press(KEY_TAB);
    press(KEY_ENTER);
    assert(collapsed);
    press(KEY_SPACE);
    assert(!collapsed);
    press(KEY_RIGHT);
    assert(position > 110.0f);
    press(KEY_TAB);
    driver.frames();
    assert(window_text_input_active(driver.app.window()));
    driver.type("xé");
    driver.frames();
    press(KEY_LEFT);
    press(KEY_DELETE);
    assert(single == "x");
    press(KEY_Z, KEYMOD_CTRL);
    assert(single == "xé");
    press(KEY_Z, KEYMOD_CTRL | KEYMOD_SHIFT);
    assert(single == "x");
    press(KEY_Z, KEYMOD_CTRL);
    press(KEY_Y, KEYMOD_CTRL);
    assert(single == "x");
    driver.type("👍🏽");
    driver.frames();
    press(KEY_LEFT);
    press(KEY_RIGHT);
    press(KEY_BACKSPACE);
    assert(single == "x");

    press(KEY_TAB);
    driver.frames();
    const ig::Rect caret = context.textInputRect();
    const size_t plain = vertices;
    const ig::String original = multi;
    preEdit(driver, "cccc");
    assert(multi == original && vertices > plain && context.textInputRect().x > caret.x);
    preEdit(driver, "");
    assert(multi == original && context.textInputRect().x == caret.x);
    preEdit(driver, "pending");
    driver.type("é");
    driver.frames();
    assert(multi == "First\nSecond\nThird\nFourthé");
    preEdit(driver, "pending");
    press(KEY_TAB, KEYMOD_SHIFT);
    driver.frames();
    assert(context.textInputRect().y < caret.y && single == "x");
    press(KEY_TAB);
    driver.frames();
    const float committedX = context.textInputRect().x;
    preEdit(driver, "pending");
    assert(context.textInputRect().x > committedX);
    press(KEY_ESCAPE);
    assert(!window_text_input_active(driver.app.window()));
    driver.app.setFrameCallback(nullptr);
    driver.app.bindImmediateInput(nullptr);
}
#endif

} // namespace

int main()
{
    ZenDriver driver;
    if (!driver.open("test_zen_driver")) return 77;

    int clicks = 0;
    int drops = 0;
    int windowActions = 0;
    int focusActions = 0;
    int letterActions = 0;
    auto& widgets = driver.app.widgets();
    auto* root = widgets.addStage("driver");
    auto* column = root->createChild<BoxLayout>(LayoutDir::Vertical);
    column->setStretch(1);
    auto* menuBar = column->createChild<MenuBar>();
    auto* menu = menuBar->addMenu("File");
    auto* toolbar = column->createChild<ToolBar>();
    auto* probe = column->createChild<EventProbe>();
    probe->setStretch(1);
    auto* single = column->createChild<TextInput>("");
    auto* multi = column->createChild<TextEdit>("");
    multi->setStretch(1);

    auto* save = menu->addAction("Save");
    save->setShortcut("Ctrl+S");
    save->setCheckable(true);
    const int saveItem = toolbar->addAction(save);
    save->triggered.connect([&] { ++windowActions; });
    auto* localSave = menu->addAction("Save field");
    localSave->setShortcut("Ctrl+S");
    localSave->setShortcutContext(Action::ShortcutContext::WidgetFocus, single);
    localSave->triggered.connect([&] { ++focusActions; });
    auto* letter = menu->addAction("Letter");
    letter->setShortcut("A");
    letter->triggered.connect([&] { ++letterActions; });

    const char* const files[] = {"/tmp/ação nova.txt", "/tmp/東京 02.txt", "/tmp/third.txt"};
    probe->clicked.connect([&] { ++clicks; });
    probe->fileDrop.connect([&](const ct::Vector<String>& paths) {
        ++drops;
        assert(paths.size() == 3);
        for (size_t i = 0; i < paths.size(); ++i)
            assert(paths[i] == files[i]);
    });

    widgets.setTransition(TransitionType::None, 0.0f);
    widgets.setStage("driver");
    driver.frames();
    assert(!window_text_input_active(driver.app.window()));
    const auto center = driver.find(*probe);
    driver.click({center.x - 20.0f, center.y});
    assert(clicks == 0);
    driver.frames();
    assert(clicks == 1 && probe->presses == 1 && probe->doubles == 0);
    driver.frames(2);
    assert(clicks == 1 && probe->presses == 1);
    driver.doubleClick(center);
    driver.frames();
    assert(clicks == 3 && probe->presses == 3 && probe->doubles == 1);
    driver.wheel(0.0f, -1.0f);
    driver.drop(files, 3);
    assert(probe->scrolls == 0 && drops == 0);
    driver.frames();
    assert(probe->scrolls == 1 && probe->wheel == -1.0f && drops == 1);
    driver.key(KEY_S, KEYMOD_CTRL);
    driver.key(KEY_A);
    driver.frames();
    assert(windowActions == 1 && focusActions == 0 && toolbar->isItemChecked(saveItem));
    assert(letterActions == 1);

    driver.click(driver.find(*single));
    driver.frames();
    assert(window_text_input_active(driver.app.window()));
    driver.key(KEY_LEFT_CONTROL, true, KEYMOD_CTRL);
    driver.key(KEY_S, KEYMOD_CTRL);
    driver.key(KEY_LEFT_CONTROL, false, 0);
    driver.frames();
    assert(windowActions == 1 && focusActions == 1 && single->text().empty());
    driver.key(KEY_A);
    driver.type("aç");
    driver.key(KEY_LEFT);
    driver.type("ã");
    assert(single->text().empty());
    driver.frames();
    assert(single->text() == "aãç" && letterActions == 1);
    driver.frames(2);
    assert(single->text() == "aãç");
    assert(probe->scrolls == 1 && drops == 1);

    typingBurst(driver, *single);
    single->setText("");
    history(driver, *single);
    history(driver, *multi);
    composition(driver, *single, *multi);
    splitters(driver);
    dockDrops(driver);
    widgets.setFocused(nullptr);
    driver.frames(8);
    assert(!window_text_input_active(driver.app.window()));
#if defined(__linux__)
    const auto allocs = gAllocs;
    driver.frames(32);
    assert(gAllocs == allocs);
#endif
#ifdef IGUI_ZEN_IMMEDIATE_INPUT
    immediate(driver);
#endif
}
