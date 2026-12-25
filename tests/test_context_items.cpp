// Input switches, the drawn cursor, begin/end checks, item flags and the two halves of
// window navigation.

#include "InteractionHarness.hpp"

#include <math.h>
#include <stdio.h>
#include <string.h>

namespace
{

int gFailures = 0;

void check(bool condition, const char* what)
{
    if (!condition)
    {
        ++gFailures;
        printf("FAIL %s\n", what);
    }
}

class CursorBackend : public ig::TestBackend
{
public:
    ig::PointerCursor shape = ig::PointerCursor::Arrow;
    void setPointerCursor(ig::PointerCursor cursor) override { shape = cursor; }
    unsigned capabilities() const override { return ig::BackendFlags::PointerCursors; }
};

struct Scene
{
    CursorBackend backend;
    ig::Context context;
    ig::Harness harness;

    Scene()
            : backend(),
              context(backend),
              harness(context)
    {
    }
};

const ig::Rect kBounds(10.0f, 10.0f, 400.0f, 400.0f);

ig::Vec2 middle(const ig::Rect& r)
{
    return ig::Vec2(r.x + r.width * 0.5f, r.y + r.height * 0.5f);
}

void testInputSwitches()
{
    Scene s;
    int clicks = 0;
    ig::Rect button;
    ig::String text("a");
    ig::Rect field;
    const auto build = [&](ig::Context& ui)
    {
        if (ui.beginWindow("w", kBounds))
        {
            if (ui.button("go")) ++clicks;
            button = ui.itemRect();
            ui.inputText("name", text);
            field = ui.itemRect();
            ui.endWindow();
        }
    };
    s.harness.frame(build);
    const ig::Vec2 b = middle(button);
    s.harness.click(b.x, b.y, build);
    check(clicks == 1, "a click works with the mouse on");

    ig::ContextConfig config = s.context.config();
    check(config.mouseInput && config.keyboardInput && !config.drawMouseCursor && !config.errorChecks,
            "the defaults change nothing");
    config.mouseInput = false;
    s.context.setConfig(config);
    s.harness.click(b.x, b.y, build);
    check(clicks == 1, "no click with the mouse off");
    config.mouseInput = true;
    s.context.setConfig(config);
    s.harness.click(b.x, b.y, build);
    check(clicks == 2, "the mouse is back");

    // Turned off half way through a press: nothing stays held.
    s.context.pushEvent(ig::Event::pointerDown(ig::PointerButton::Left, b.x, b.y));
    s.harness.frame(build);
    config.mouseInput = false;
    s.context.setConfig(config);
    s.harness.frame(build);
    config.mouseInput = true;
    s.context.setConfig(config);
    s.context.pushEvent(ig::Event::pointerUp(ig::PointerButton::Left, b.x, b.y));
    s.harness.frame(build);
    check(clicks == 2, "a press cut short is no click");

    const ig::Vec2 f = middle(field);
    s.harness.click(f.x, f.y, build);
    s.context.pushEvent(ig::Event::textInput("b"));
    s.harness.frame(build);
    check(text.size() == 2u, "typing works with the keyboard on");
    config.keyboardInput = false;
    s.context.setConfig(config);
    s.context.pushEvent(ig::Event::textInput("c"));
    s.harness.frame(build);
    config.keyboardInput = true;
    s.context.setConfig(config);
    s.context.pushEvent(ig::Event::textInput("d"));
    s.harness.frame(build);
    check(text.size() == 2u, "keyboard off drops the text and the focus");
}

void testDrawnCursor()
{
    Scene s;
    const auto nothing = [](ig::Context&) {};
    s.context.pushEvent(ig::Event::pointerMove(700.0f, 500.0f));
    s.harness.frame(nothing);
    const size_t before = s.harness.frame(nothing).vertices.size();
    ig::ContextConfig config = s.context.config();
    config.drawMouseCursor = true;
    s.context.setConfig(config);
    check(s.harness.frame(nothing).vertices.size() > before, "the cursor is drawn");
    check(s.backend.shape == ig::PointerCursor::None, "and the system one is hidden");
    s.context.pushEvent(ig::Event::pointerMove(-50.0f, 500.0f));
    s.harness.frame(nothing);
    check(s.harness.frame(nothing).vertices.size() == before, "not outside the display");
    config.drawMouseCursor = false;
    s.context.setConfig(config);
    s.harness.frame(nothing);
    check(s.backend.shape == ig::PointerCursor::Arrow, "the system cursor comes back");
    check(s.context.backendFlags() == ig::BackendFlags::PointerCursors, "backend flags");
    ig::TestBackend plain;
    ig::Context other(plain);
    check(other.backendFlags() == ig::BackendFlags::None, "none unless it says so");
}

struct Told
{
    int count = 0;
    ig::ContextError last;
};

void tell(const ig::ContextError& error, void* user)
{
    Told& told = *static_cast<Told*>(user);
    ++told.count;
    told.last = error;
}

struct Checked : Scene
{
    Told told;
    Checked()
    {
        ig::ContextConfig config = context.config();
        config.errorChecks = true;
        context.setConfig(config);
        context.setErrorHandler(tell, &told);
    }
    template<typename Build>
    void one(Build build, int errors, ig::DebugEvent kind, const char* scope, const char* what)
    {
        const int before = told.count;
        harness.frame(build);
        const bool right = told.count - before == errors &&
                           (errors == 0 || (told.last.kind == kind && strcmp(told.last.scope, scope) == 0));
        if (!right) printf("  %d errors, last '%s'\n", told.count - before, told.last.scope);
        check(right, what);
        check(context.errorCount() == told.count, "errorCount agrees");
        harness.frame([](ig::Context&) {}); // forget it
    }
};

void testErrors()
{
    using Kind = ig::DebugEvent;
    Checked s;
    ig::Rect after;
    const auto good = [&](ig::Context& ui)
    {
        ui.beginDisabled();
        if (ui.beginWindow("w", kBounds))
        {
            ui.pushId("row");
            if (ui.beginChild("c", 80.0f, true))
            {
                ui.pushStyleColor(&ig::Theme::labelText, ig::Color(255u, 0u, 0u, 255u));
                ui.label("x");
                ui.popStyleColor();
                ui.endChild();
            }
            ui.popId();
            if (ui.beginTable("t", 2, 200.0f))
            {
                ui.tableNextColumn();
                ui.endTable();
            }
            ui.beginGroup();
            ui.label("g");
            ui.endGroup();
            if (ui.beginTabBar("tabs"))
            {
                if (ui.beginTabItem("one")) ui.endTabItem();
                ui.endTabBar();
            }
            ui.label("end");
            after = ui.itemRect();
            ui.endWindow();
        }
        ui.endDisabled();
    };
    s.one(good, 0, Kind::None, "", "a right frame says nothing");
    s.one(good, 0, Kind::None, "", "nor the next");
    const ig::Rect wanted = after;

    s.one([](ig::Context& ui)
            {
                if (ui.beginWindow("w", kBounds))
                {
                    if (ui.beginChild("left open", 80.0f, true)) ui.label("x");
                    ui.endWindow();
                }
            },
            1, Kind::Unclosed, "child", "a child without its end");
    check(strcmp(s.told.last.label, "left open") == 0, "with its name");
    s.one([](ig::Context& ui)
            {
                if (ui.beginWindow("w", kBounds)) ui.endWindow();
                ui.endGroup();
            },
            1, Kind::Unopened, "group", "an end without its begin");
    s.one([](ig::Context& ui)
            {
                if (ui.beginWindow("w", kBounds))
                {
                    ui.endTable();
                    ui.label("goes on");
                    ui.endWindow();
                }
            },
            1, Kind::Unopened, "table", "a table end without its begin");
    s.one([](ig::Context& ui)
            {
                if (ui.beginWindow("w", kBounds))
                {
                    ui.pushId("a");
                    ui.beginDisabled();
                    ui.beginGroup();
                    ui.endWindow();
                }
            },
            3, Kind::Unclosed, "id", "three in one window, inside out");
    s.one([](ig::Context& ui) { ui.beginWindow("w", kBounds); }, 1, Kind::Unclosed, "window",
            "a window left open to the end of the frame");
    s.one([](ig::Context& ui)
            {
                ui.beginWindow("w", kBounds);
                if (ui.beginWindow("v", ig::Rect(500.0f, 10.0f, 200.0f, 200.0f))) ui.endWindow();
            },
            1, Kind::Unclosed, "window", "or to the next window");
    s.one([](ig::Context& ui)
            {
                if (ui.beginWindow("w", kBounds))
                {
                    ui.pushStyleColor(&ig::Theme::labelText, ig::Color(255u, 0u, 0u, 255u));
                    ui.endWindow();
                }
            },
            1, Kind::Unclosed, "style colour", "a style colour left pushed");
    s.one([](ig::Context& ui) { ui.popStyleVar(1); }, 1, Kind::Unopened, "style var",
            "a pop with nothing pushed");
    s.one([](ig::Context& ui) { ui.pushItemFlag(ig::ItemFlags::NoNav); }, 1, Kind::Unclosed,
            "item flag", "an item flag left pushed");
    s.one([](ig::Context& ui)
            {
                ui.popItemFlag();
                ui.popId();
            },
            2, Kind::Unopened, "id", "two pops with nothing pushed");
    s.one(good, 0, Kind::None, "", "all is well after the errors");
    check(fabsf(after.x - wanted.x) < 0.01f && fabsf(after.y - wanted.y) < 0.01f,
            "and the layout is the one from before");

    // One that lasts is told once.
    const int before = s.told.count;
    const auto lasting = [](ig::Context& ui)
    {
        if (ui.beginWindow("w", kBounds))
        {
            ui.beginDisabled();
            ui.endWindow();
        }
    };
    for (int i = 0; i < 5; ++i) s.harness.frame(lasting);
    check(s.told.count == before + 1, "five frames, one message");
    check(s.context.lastError().kind == Kind::Unclosed, "lastError");

    // Off again: nothing is told and the state is let go.
    ig::ContextConfig config = s.context.config();
    config.errorChecks = false;
    s.context.setConfig(config);
    s.harness.frame([](ig::Context&) {});
    s.harness.frame([](ig::Context& ui) { ui.popItemFlag(); });
    check(s.told.count == before + 1 && s.context.errorCount() == 0, "off is off");
}

void testErrorsInLog()
{
    Checked s;
    s.context.setDebugLog(true);
    s.harness.frame([](ig::Context&) {});
    s.harness.frame([](ig::Context& ui)
            {
                if (ui.beginWindow("w", kBounds))
                {
                    ui.beginChild("list", 80.0f, true);
                    ui.endWindow();
                }
            });
    bool found = false;
    for (int i = 0; i < s.context.debugLogCount(); ++i)
    {
        const ig::DebugEntry entry = s.context.debugLogEntry(i);
        found = found || (entry.kind == ig::DebugEvent::Unclosed && strcmp(entry.label, "child 'list'") == 0);
    }
    check(found, "the debug log has it");
}

void testItemFlags()
{
    Scene s;
    s.context.setDebugLog(true);
    int clicks = 0;
    ig::Rect disabled;
    unsigned seen[4] = {};
    const auto build = [&](ig::Context& ui)
    {
        using ig::ItemFlags;
        if (!ui.beginWindow("w", kBounds)) return;
        ui.button("plain");
        seen[0] = ui.itemFlags();
        ui.pushItemFlag(ItemFlags::Disabled | ItemFlags::NoTabStop);
        if (ui.button("off")) ++clicks;
        disabled = ui.itemRect();
        seen[1] = ui.itemFlags();
        ui.pushItemFlag(ItemFlags::NoTabStop, false);
        ui.pushItemFlag(ItemFlags::ButtonRepeat);
        ui.button("mixed");
        seen[2] = ui.itemFlags();
        ui.popItemFlag();
        ui.popItemFlag();
        ui.popItemFlag();
        ui.button("again");
        seen[3] = ui.itemFlags();
        ui.pushItemFlag(ItemFlags::AllowDuplicateId);
        ui.button("twin");
        ui.button("twin");
        ui.popItemFlag();
        ui.popItemFlag(); // one too many: harmless
        ui.endWindow();
    };
    s.harness.frame(build);
    using ig::ItemFlags;
    check(seen[0] == ItemFlags::None, "no flags by default");
    check(seen[1] == (ItemFlags::Disabled | ItemFlags::NoTabStop), "two at once");
    check(seen[2] == (ItemFlags::Disabled | ItemFlags::ButtonRepeat), "one off, another on, inside");
    check(seen[3] == ItemFlags::None, "all popped");
    const ig::Vec2 at = middle(disabled);
    s.harness.click(at.x, at.y, build);
    check(clicks == 0, "disabled by flag takes no click");
    bool clash = false;
    for (int i = 0; i < s.context.debugLogCount(); ++i)
        clash = clash || s.context.debugLogEntry(i).kind == ig::DebugEvent::IdClash;
    check(!clash, "twins that are meant are no clash");
}

void testKeepMenuOpen()
{
    Scene s;
    int picked = 0;
    bool keep = true;
    bool open = false;
    ig::Rect item;
    const auto build = [&](ig::Context& ui)
    {
        open = false;
        if (!ui.beginMainMenuBar()) return;
        if (ui.beginMenu("File"))
        {
            open = true;
            ui.pushItemFlag(ig::ItemFlags::KeepMenuOpen, keep);
            if (ui.menuItem("Pick")) ++picked;
            item = ui.itemRect();
            ui.popItemFlag();
            ui.endMenu();
        }
        ui.endMainMenuBar();
    };
    s.harness.frame(build);
    s.harness.click(20.0f, 10.0f, build);
    s.harness.frame(build);
    check(open, "the menu opens");
    const ig::Vec2 at = middle(item);
    s.harness.click(at.x, at.y, build);
    s.harness.frame(build);
    check(picked == 1 && open, "picked and still open");
    keep = false;
    s.harness.click(at.x, at.y, build);
    s.harness.frame(build);
    check(picked == 2 && !open, "without the flag it closes");
}

void testNoNav()
{
    Scene s;
    int focused = -1;
    const auto build = [&](ig::Context& ui)
    {
        focused = -1;
        if (!ui.beginWindow("w", kBounds)) return;
        for (int i = 0; i < 3; ++i)
        {
            ui.pushItemFlag(ig::ItemFlags::NoNav, i == 1);
            const char* const names[] = {"a", "b", "c"};
            ui.button(names[i]);
            if (ui.isItemFocused()) focused = i;
            ui.popItemFlag();
        }
        ui.endWindow();
    };
    const auto tab = [&]()
    {
        s.context.pushEvent(ig::Event::keyDown(ig::KeyCode::Tab));
        s.harness.frame(build);
        s.context.pushEvent(ig::Event::keyUp(ig::KeyCode::Tab));
        s.harness.frame(build);
    };
    s.harness.frame(build);
    s.harness.frame(build);
    tab();
    check(focused == 0, "Tab reaches the first");
    tab();
    check(focused == 2, "and jumps the one out of navigation");
}

void testNavigationHalves()
{
    Scene s;
    int focused = -1;
    bool inputs = false;
    const auto build = [&](ig::Context& ui)
    {
        focused = -1;
        ig::Context::WindowOptions options;
        options.navigationInputs = inputs;
        if (!ui.beginWindow("w", kBounds, options)) return;
        ui.button("a");
        if (ui.isItemFocused()) focused = 0;
        ui.endWindow();
    };
    const auto tab = [&]()
    {
        s.context.pushEvent(ig::Event::keyDown(ig::KeyCode::Tab));
        s.harness.frame(build);
        s.context.pushEvent(ig::Event::keyUp(ig::KeyCode::Tab));
        s.harness.frame(build);
    };
    s.harness.frame(build);
    tab();
    check(focused == -1, "no inputs: Tab finds nothing");
    inputs = true;
    s.harness.frame(build);
    tab();
    check(focused == 0, "inputs: Tab finds the button");
}

} // namespace

int main()
{
    testInputSwitches();
    testDrawnCursor();
    testErrors();
    testErrorsInLog();
    testItemFlags();
    testKeepMenuOpen();
    testNoNav();
    testNavigationHalves();
    if (gFailures == 0) printf("context items: all passed\n");
    return gFailures == 0 ? 0 : 1;
}
