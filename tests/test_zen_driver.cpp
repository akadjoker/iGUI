#include "ZenDriver.hpp"

#if defined(__linux__)
#include "AllocCounter.hpp"
#endif

#include <igui/widgets/LayoutWidgets.hpp>
#include <igui/widgets/CodeEditor.hpp>
#include <igui/widgets/TreePropertyColorWidgets.hpp>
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

    static ig::Rect caret(App& app) { return app.main_->textInputRect_; }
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

class HostEditor : public Widget
{
public:
    HostEditor() { acceptsFocus_ = true; }
    void onTextInput(KeyEvent& e) override { value += e.text; }
    String value;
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

bool underlineTriangle(const ig::Rect& base, float end, ig::Vec2 a, ig::Vec2 b, ig::Vec2 c)
{
    const float left = min2(a.x, min2(b.x, c.x));
    const float right = max2(a.x, max2(b.x, c.x));
    const float top = min2(a.y, min2(b.y, c.y));
    const float bottom = max2(a.y, max2(b.y, c.y));
    return left >= base.x - 3.0f && left <= base.x + 3.0f && right >= end - 3.0f &&
            right <= end + 3.0f && top > base.y + base.h * 0.6f && bottom < base.y + base.h + 5.0f &&
            bottom - top > 0.1f && bottom - top <= 3.0f;
}

bool retainedUnderline(const ig::Rect& base, float end)
{
    for (const auto& pass : GetDrawData()->passes)
    {
        const auto& vertices = pass.list->vertices();
        const auto& indices = pass.list->indices();
        for (size_t i = 0; i + 2 < indices.size(); i += 3)
        {
            const auto& a = vertices[indices[i]];
            const auto& b = vertices[indices[i + 1]];
            const auto& c = vertices[indices[i + 2]];
            if (underlineTriangle(base, end, {a.x, a.y}, {b.x, b.y}, {c.x, c.y})) return true;
        }
    }
    return false;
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
    assert(retainedUnderline(caret, multi.textInputRect().x));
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

    driver.click(driver.find(single));
    driver.frames();
    const auto singleCaret = single.textInputRect();
    preEdit(driver, "WWWW");
    assert(retainedUnderline(singleCaret, single.textInputRect().x));
    preEdit(driver, "");
}

void focusBatch(ZenDriver& driver)
{
    auto& widgets = driver.app.widgets();
    auto* stage = widgets.addStage("focus batch");
    auto* body = stage->createChild<BoxLayout>(LayoutDir::Vertical);
    body->setStretch(1);
    auto* first = body->createChild<TextInput>("");
    auto* second = body->createChild<TextInput>("");
    widgets.setStage("focus batch");
    widgets.setFocused(first);
    driver.frames();
    driver.key(KEY_TAB);
    driver.type("abc");
    driver.frames();
    assert(widgets.focused() == second && second->text() == "abc" && first->text().empty());
    driver.click(driver.find(*first));
    driver.type("xyz");
    driver.frames();
    assert(widgets.focused() == first && first->text() == "xyz" && second->text() == "abc");
    driver.key(KEY_TAB, KEYMOD_SHIFT);
    driver.type("é");
    driver.frames();
    assert(widgets.focused() == second && second->text() == "abcé" && first->text() == "xyz");
}

void hostInput(ZenDriver& driver)
{
    auto& widgets = driver.app.widgets();
    auto* stage = widgets.addStage("host input");
    auto* body = stage->createChild<BoxLayout>(LayoutDir::Vertical);
    body->setStretch(1);
    auto* menu = body->createChild<MenuBar>()->addMenu("Shortcuts");
    auto* action = menu->addAction("Letter A");
    action->setShortcut("A");
    int shortcuts = 0;
    action->triggered.connect([&] { ++shortcuts; });
    auto* custom = body->createChild<HostEditor>();
    custom->setStretch(1);
    auto* code = body->createChild<CodeEditor>();
    code->setStretch(1);
    code->setText("abc in the document");
    code->setReadOnly(true);
    widgets.setStage("host input");
    widgets.setFocused(nullptr);
    driver.frames();

    String hookText;
    String ioText;
    driver.app.setEventHook([&](const ::Event& e) {
        if (e.type == EVENT_CHAR) hookText += static_cast<char>(e.data.codepoint);
    });
    driver.app.setInputHook([&](int, IO& io) {
        for (auto c : io.inputChars) ioText += static_cast<char>(c);
    });
    driver.type("raw");
    driver.frames();
    assert(hookText == "raw" && custom->value.empty());
    driver.click(driver.find(*custom));
    driver.type("abc");
    driver.frames();
    assert(hookText == "rawabc" && ioText == hookText && custom->value == "abc");
    driver.app.setEventHook(nullptr);
    driver.app.setInputHook(nullptr);

    driver.click(driver.find(*code));
    driver.key(KEY_F, KEYMOD_CTRL);
    driver.key(KEY_A);
    driver.type("a");
    driver.type("bc");
    driver.frames();
    assert(code->isSearchBarVisible() && code->text() == "abc in the document");
    assert(code->wantsTextInput() && shortcuts == 0);
    auto caret = code->textInputRect();
    assert(caret.h > 0 && caret.x > code->absoluteRect().x + code->absoluteRect().w * 0.25f);
    preEdit(driver, "WW");
    assert(code->textInputRect().x > caret.x);
    driver.key(KEY_ESCAPE);
    driver.frames();
    assert(code->isSearchBarVisible() && code->textInputRect().x == caret.x);
    preEdit(driver, "stale");
    assert(code->textInputRect().x == caret.x);
    preEdit(driver, "");
    preEdit(driver, "new");
    assert(code->textInputRect().x > caret.x);
    preEdit(driver, "");
}

// G7: completion, a snippet and F8 from the keyboard of a real window.
void completionKeys(ZenDriver& driver)
{
    auto& widgets = driver.app.widgets();
    auto* stage = widgets.addStage("completion keys");
    auto* code = stage->createChild<CodeEditor>();
    code->setStretch(1);
    code->setHighlighterForFile("keys.cs");
    code->setAutoClosingPairs(false);
    code->setText("int counter = 0;\n\n");
    widgets.setStage("completion keys");
    driver.frames();
    driver.click(driver.find(*code));
    driver.frames();
    code->setCursorPos(1, 0);
    driver.type("co");
    driver.frames();
    assert(code->completionVisible());
    driver.key(KEY_SPACE, KEYMOD_CTRL);
    driver.frames();
    int at = -1;
    for (int i = 0; i < static_cast<int>(code->completionItems().size()); ++i)
        if (code->completionItems()[static_cast<size_t>(i)].text == "counter") at = i;
    assert(at >= 0);
    code->selectCompletion(at);
    driver.key(KEY_TAB);
    driver.frames();
    assert(code->lineAt(1) == "counter");
    // A snippet: Tab goes through its fields, typing fills them.
    driver.key(KEY_ENTER);
    driver.frames();
    code->insertSnippet("for (int ${1:i} = 0; $1 < ${2:n}; $1++) {$0}");
    driver.type("k");
    driver.key(KEY_TAB);
    driver.type("9");
    driver.key(KEY_TAB);
    driver.frames();
    assert(code->lineAt(2) == "for (int k = 0; k < 9; k++) {}" && !code->snippetActive());
    // F8 goes to the diagnostic.
    ct::Vector<ig::syntax::Diagnostic> list;
    ig::syntax::Diagnostic d;
    d.range = { 0, 4, 0, 11 };
    d.message = "unused";
    list.push_back(d);
    code->setDiagnostics(list);
    driver.key(KEY_F8);
    driver.frames();
    assert(code->cursorPos().line == 0 && code->cursorPos().col == 4 && code->hoverVisible());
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
bool immediateUnderline(const ig::DrawData& draw, const ig::Rect& base, float end)
{
    for (const auto& command : draw.commands)
    {
        if (command.type != ig::DrawCommandType::Geometry) continue;
        const auto& geom = command.payload.geometry;
        for (uint32_t i = geom.firstIndex; i + 2 < geom.firstIndex + geom.indexCount; i += 3)
        {
            const auto& a = draw.vertices[geom.vertexOffset + draw.indices[i]];
            const auto& b = draw.vertices[geom.vertexOffset + draw.indices[i + 1]];
            const auto& c = draw.vertices[geom.vertexOffset + draw.indices[i + 2]];
            if (underlineTriangle(base, end, a.position, b.position, c.position)) return true;
        }
    }
    return false;
}

class DialogProvider : public ig::FileDialogProvider
{
public:
    bool listDirectory(ig::StringView, ct::Vector<ig::FileDialogEntry>&, bool) override { return true; }
    ig::String homeDirectory() override { return "/tmp"; }
    ig::String parentDirectory(ig::StringView) override { return "/"; }
};

void immediateEditorAndDialog(ZenDriver& driver)
{
    auto& widgets = driver.app.widgets();
    widgets.addStage("immediate editor");
    widgets.setStage("immediate editor");
    ig::TestBackend backend;
    ig::Context context(backend);
    ig::CodeEditorState code;
    code.setText("abc");
    const ig::DrawData* data = nullptr;
    DialogProvider provider;
    ig::FileDialogState dialog;
    ig::FileDialogOptions options;
    options.mode = ig::FileDialogMode::SaveFile;
    options.initialFileName = "draft";
    bool open = false;
    driver.app.bindImmediateInput(&context);
    driver.app.setFrameCallback([&](float dt) {
        context.beginFrame({640, 480, 1, dt});
        context.beginMainWindow("Main");
        context.codeEditor("editor", code, {10, 10, 560, 300});
        if (open) context.fileDialog("Save", open, dialog, options, provider);
        context.endWindow();
        data = &context.endFrame();
    });
    driver.frames();
    driver.click({130, 45});
    driver.frames();
    const auto editorCaret = context.textInputRect();
    assert(editorCaret.h > 0);
    preEdit(driver, "WWWW");
    assert(immediateUnderline(*data, editorCaret, context.textInputRect().x));
    assert(code.lineAt(0) == "abc");
    preEdit(driver, "");

    open = true;
    driver.frames();
    const auto dialogCaret = context.textInputRect();
    assert(dialogCaret.h > 0 && dialogCaret.y > editorCaret.y);
    preEdit(driver, "WWWW");
    assert(immediateUnderline(*data, dialogCaret, context.textInputRect().x));
    assert(dialog.fileName == "draft");
    driver.type("é");
    driver.frames();
    assert(dialog.fileName == "drafté");

    options.mode = ig::FileDialogMode::OpenFile;
    dialog.searchFocused = true;
    driver.frames();
    const auto searchCaret = context.textInputRect();
    assert(searchCaret.h > 0);
    preEdit(driver, "WWWW");
    assert(immediateUnderline(*data, searchCaret, context.textInputRect().x));
    driver.type("query");
    driver.frames();
    assert(dialog.searchQuery == "query");

    dialog.creatingFolder = true;
    driver.frames();
    const auto folderCaret = context.textInputRect();
    assert(folderCaret.h > 0 && folderCaret.x > searchCaret.x);
    preEdit(driver, "WWWW");
    assert(immediateUnderline(*data, folderCaret, context.textInputRect().x));
    driver.type("folder");
    driver.frames();
    assert(dialog.newFolderName == "folder" && dialog.searchQuery == "query");
    driver.app.setFrameCallback(nullptr);
    driver.app.bindImmediateInput(nullptr);
}

class ClipboardProbe : public ig::TestBackend
{
public:
    ig::String value;
    ig::String clipboardText() override { return value; }
    bool setClipboardText(ig::StringView text) override
    {
        value.assign(text.data(), text.size());
        return true;
    }
};

void mixedInput(ZenDriver& driver)
{
    auto& widgets = driver.app.widgets();
    auto* stage = widgets.addStage("mixed input");
    auto* body = stage->createChild<Widget>();
    body->setStretch(1);
    auto* retained = body->createChild<TextInput>("");
    retained->setRect({16, 40, 260, 28});
    widgets.setStage("mixed input");
    widgets.setFocused(nullptr);

    ClipboardProbe backend;
    ig::Context context(backend);
    const ig::Rect region{310, 80, 320, 320};
    ig::String text;
    ig::String other;
    driver.app.bindImmediateInput(&context, region);
    driver.app.setFrameCallback([&](float dt) {
        context.beginFrame({region.w, region.h, 1, dt});
        context.beginMainWindow("Mixed");
        context.inputText("input", text, {13, 30, 238, 32});
        context.inputText("second", other, {13, 85, 238, 32});
        context.endWindow();
        context.endFrame();
    });
    driver.frames();
    driver.click(driver.find(*retained));
    driver.type("left");
    driver.frames();
    assert(retained->text() == "left" && text.empty());
    driver.click({region.x + 55, region.y + 55});
    driver.type("right");
    driver.frames();
    assert(text == "right" && retained->text() == "left" && !widgets.focused());
    const auto rect = ig::zen::AppTestAccess::caret(driver.app);
    assert(abs(static_cast<int>(rect.x - context.textInputRect().x - region.x)) <= 1);
    assert(abs(static_cast<int>(rect.y - context.textInputRect().y - region.y)) <= 1);
    const ig::Rect movedRegion{region.x - 12, region.y - 7, region.w, region.h};
    driver.app.bindImmediateInput(&context, movedRegion);
    driver.frames();
    const auto movedCaret = ig::zen::AppTestAccess::caret(driver.app);
    assert(movedCaret.x == rect.x - 12 && movedCaret.y == rect.y - 7);
    driver.key(KEY_INSERT, KEYMOD_CTRL);
    driver.frames();
    assert(backend.value == "right");
    driver.key(KEY_INSERT, KEYMOD_SHIFT);
    driver.frames();
    assert(text == "rightright" && retained->text() == "left");
    driver.click({movedRegion.x + 55, movedRegion.y + 104});
    driver.type("next");
    driver.frames();
    assert(other == "next" && text == "rightright");
    driver.click(driver.find(*retained));
    driver.type("!");
    driver.frames();
    assert(retained->text().size() == 5 && text == "rightright");
    driver.app.bindImmediateInput(nullptr);
    widgets.setFocused(nullptr);
    driver.app.setEventHook([&](const ::Event& event) {
        if (event.type == EVENT_CHAR)
        {
            const char ch = static_cast<char>(event.data.codepoint);
            context.pushEvent(ig::Event::textInput(ig::StringView(&ch, 1)));
        }
    });
    context.pushEvent(ig::Event::pointerDown(ig::PointerButton::Left, 53, 55));
    context.pushEvent(ig::Event::pointerUp(ig::PointerButton::Left, 53, 55));
    driver.type("host");
    driver.frames();
    assert(text == "rightrighthost");
    driver.app.setEventHook(nullptr);
    driver.app.setFrameCallback(nullptr);
}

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
    const ig::DrawData* data = nullptr;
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
        data = &context.endFrame();
        vertices = data->vertices.size();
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
    driver.key(KEY_TAB);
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
    const auto singleCaret = context.textInputRect();
    preEdit(driver, "WWWW");
    assert(immediateUnderline(*data, singleCaret, context.textInputRect().x));
    preEdit(driver, "");

    press(KEY_TAB);
    driver.frames();
    const ig::Rect caret = context.textInputRect();
    const size_t plain = vertices;
    const ig::String original = multi;
    preEdit(driver, "cccc");
    assert(multi == original && vertices > plain && context.textInputRect().x > caret.x);
    assert(immediateUnderline(*data, caret, context.textInputRect().x));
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
    assert(context.wantsTextInput() && context.textInputRect().x == committedX);
    preEdit(driver, "stale");
    assert(context.textInputRect().x == committedX);
    preEdit(driver, "");
    press(KEY_ESCAPE);
    assert(!context.wantsTextInput() && window_text_input_active(driver.app.window()));
    driver.app.setFrameCallback(nullptr);
    driver.app.bindImmediateInput(nullptr);
}
#endif

} // namespace

void checks(ZenDriver& driver)
{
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
    assert(window_text_input_active(driver.app.window()));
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
    driver.type("abc");
    driver.frames();
    assert(single->text() == "abc");
    single->setText("");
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
#if defined(__linux__)
    driver.frames(8);
    const auto focusedAllocs = gAllocs;
    driver.frames(32);
    assert(gAllocs == focusedAllocs);
#endif
    focusBatch(driver);
    hostInput(driver);
    completionKeys(driver);
    splitters(driver);
    dockDrops(driver);
    widgets.setFocused(nullptr);
    driver.frames(8);
    assert(window_text_input_active(driver.app.window()));
#if defined(__linux__)
    const auto allocs = gAllocs;
    driver.frames(32);
    assert(gAllocs == allocs);
#endif
#ifdef IGUI_ZEN_IMMEDIATE_INPUT
    immediate(driver);
    mixedInput(driver);
    immediateEditorAndDialog(driver);
#endif
}

int main()
{
    auto* picker = new ColorPicker();
    {
        ZenDriver driver;
        if (!driver.open("test_zen_driver"))
        {
            delete picker;
            return 77;
        }
        checks(driver);
        picker->setRect({5, 5, 185, 210});
        driver.app.widgets().setOverlayCallback([&](PaintContext& ctx) { picker->paint(ctx); });
        driver.app.widgets().requestFrame();
        driver.frames();
        driver.app.widgets().setOverlayCallback(nullptr);
    }
    delete picker;

    ZenDriver driver;
    auto cfg = ZenDriver::config();
    cfg.preferOpenGL = true;
    const bool opened = driver.open("test_zen_driver", cfg);
    assert(opened);
    if (driver.app.supportsWindows())
    {
        auto& widgets = driver.app.widgets();
        auto* stage = widgets.addStage("modal parent");
        auto* input = stage->createChild<TextInput>("");
        widgets.setStage("modal parent");
        widgets.setFocused(input);
        driver.frames();
        ig::zen::App::WindowDesc desc;
        desc.dialog = desc.modal = true;
        auto* modal = driver.app.openWindow(desc);
        assert(modal);
        driver.type("blocked");
        const bool blocked = driver.app.pump(true);
        assert(blocked);
        assert(!window_text_input_active(driver.app.window()));
        driver.app.closeWindow(modal);
        const bool resumed = driver.app.pump(true);
        assert(resumed);
        assert(window_text_input_active(driver.app.window()));
        driver.type("visible");
        driver.frames();
        assert(input->text() == "visible");
    }
}
