#include "ScratchDir.hpp"
#include "ZenDriver.hpp"

#if defined(__linux__)
#include "AllocCounter.hpp"
#endif

#include <igui/widgets/BasicWidgets.hpp>
#include <igui/widgets/FileDialog.hpp>
#include <igui/widgets/InputWidgets.hpp>
#include <igui/widgets/TextInputWidgets.hpp>
#include <igui/widgets/TreePropertyColorWidgets.hpp>

using namespace ig::retained;
using igui_test::ZenDriver;

namespace
{

Button* buttonNamed(Widget& widget, const char* text)
{
    auto* button = widget_cast<Button>(&widget);
    if (button && button->text() == text) return button;
    for (auto* child : widget.children())
        if (auto* found = buttonNamed(*child, text)) return found;
    return nullptr;
}

void clickButton(ZenDriver& driver, Widget& parent, const char* text)
{
    auto* button = buttonNamed(parent, text);
    assert(button && button->isVisible());
    driver.click(driver.find(*button));
    driver.frames();
}

void fileDialogs(ZenDriver& driver, const char* path)
{
    const String folder = String(path) + "/Pasta ação";
    assert(mkdir(folder.c_str(), 0700) == 0);
    const char* existing = "ação 1.txt";
    const String file = String(path) + "/" + existing;
    FILE* out = fopen(file.c_str(), "wb");
    assert(out);
    assert(fclose(out) == 0);

    auto& widgets = driver.app.widgets();
    int accepts = 0;
    int cancels = 0;
    String acceptedPath;
    auto open = [&](FileDialog::Mode mode, const char* initialPath) {
        auto* dialog = widgets.addFloat<FileDialog>();
        dialog->setFloatPos(12, 12);
        dialog->setFloatSize(610, 445);
        dialog->setMode(mode);
        dialog->setPath(initialPath);
        dialog->accepted.connect([&](const String& picked) { ++accepts; acceptedPath = picked; });
        dialog->cancelled.connect([&] { ++cancels; });
        driver.frames();
        return dialog;
    };

    auto* dialog = open(FileDialog::Mode::Open, path);
    assert(widget_cast<TextInput>(widgets.focused()));
    driver.type(existing);
    driver.frames();
    clickButton(driver, *dialog, "Open");
    assert(accepts == 1 && acceptedPath == file && widgets.floats().empty());

    dialog = open(FileDialog::Mode::Save, path);
    dialog->setDefaultExtension("txt");
    driver.type("nome novo ç");
    driver.frames();
#if defined(__linux__)
    driver.frames(8);
    const auto allocs = gAllocs;
    driver.frames(32);
    assert(gAllocs == allocs);
#endif
    driver.key(KEY_ENTER);
    driver.frames();
    assert(accepts == 2 && acceptedPath == String(path) + "/nome novo ç.txt" && widgets.floats().empty());

    dialog = open(FileDialog::Mode::Save, path);
    driver.type(existing);
    driver.frames();
    clickButton(driver, *dialog, "Save");
    assert(accepts == 2 && widgets.floats().size() == 1);
    clickButton(driver, *dialog, "Replace");
    assert(accepts == 3 && acceptedPath == file && widgets.floats().empty());

    dialog = open(FileDialog::Mode::SelectFolder, folder.c_str());
    clickButton(driver, *dialog, "Select");
    assert(accepts == 4 && acceptedPath == folder && widgets.floats().empty());

    // A highlighted folder is the one that Select takes.
    const String inner = folder + "/inner";
    assert(mkdir(inner.c_str(), 0700) == 0);
    dialog = open(FileDialog::Mode::SelectFolder, folder.c_str());
    driver.key(KEY_DOWN);
    driver.frames();
    clickButton(driver, *dialog, "Select");
    assert(accepts == 5 && acceptedPath == inner && widgets.floats().empty());

    // The arrows and the pages walk the list while the name is being typed.
    const String many = String(path) + "/many";
    assert(mkdir(many.c_str(), 0700) == 0);
    for (int i = 0; i < 60; ++i) {
        char name[24];
        snprintf(name, sizeof(name), "/item%02d", i);
        FILE* written = fopen((many + name).c_str(), "wb");
        assert(written);
        assert(fclose(written) == 0);
    }
    dialog = open(FileDialog::Mode::Open, many.c_str());
    auto* typing = widget_cast<TextInput>(widgets.focused());
    assert(typing);
    driver.key(KEY_DOWN);
    driver.key(KEY_DOWN);
    driver.frames();
    assert(widgets.focused() == typing && typing->text() == String("item01"));
    driver.key(KEY_PAGE_DOWN);
    driver.frames();
    const String paged = typing->text();
    assert(!(paged == String("item01")) && !(paged == String("item59")));
    driver.key(KEY_PAGE_UP);
    driver.frames();
    assert(typing->text() == String("item01"));
    driver.key(KEY_UP);
    driver.frames();
    assert(typing->text() == String("item00"));
    for (int i = 0; i < 12; ++i) driver.key(KEY_PAGE_DOWN);
    driver.frames();
    assert(typing->text() == String("item59"));
    clickButton(driver, *dialog, "Cancel");
    assert(cancels == 1 && widgets.floats().empty());

    // A filter with two dots lists the files that end so.
    const String atlas = inner + "/small.atlas.json";
    for (const String& name : { inner + "/a.json", atlas }) {
        FILE* written = fopen(name.c_str(), "wb");
        assert(written);
        assert(fclose(written) == 0);
    }
    dialog = open(FileDialog::Mode::Open, inner.c_str());
    dialog->setFilter("*.atlas.json");
    driver.key(KEY_DOWN);
    driver.frames();
    clickButton(driver, *dialog, "Open");
    assert(accepts == 6 && acceptedPath == atlas && widgets.floats().empty());

    dialog = open(FileDialog::Mode::Open, path);
    clickButton(driver, *dialog, "Cancel");
    assert(cancels == 2 && accepts == 6 && widgets.floats().empty());

    dialog = open(FileDialog::Mode::Open, path);
    driver.key(KEY_ESCAPE);
    driver.frames();
    assert(cancels == 3 && accepts == 6 && widgets.floats().empty());

    dialog = open(FileDialog::Mode::Open, path);
    int closed = 0;
    dialog->closed.connect([&] {
        ++closed;
        widgets.removeFloat(dialog);
    });
    const auto rect = dialog->absoluteRect();
    driver.click({rect.right() - 10.0f, rect.y + 10.0f});
    driver.frames();
    assert(closed == 1 && accepts == 6 && widgets.floats().empty());
}

void popups(ZenDriver& driver)
{
    auto& widgets = driver.app.widgets();
    int item = 0;
    int colorChanges = 0;
    auto* stage = widgets.addStage("popups");
    auto* canvas = stage->createChild<Widget>();
    canvas->setStretch(1);
    auto* date = canvas->createChild<DatePicker>();
    date->setRect({20, 20, 230, 32});
    date->setDate(2024, 1, 15);
    auto* grid = canvas->createChild<PropertyGrid>();
    grid->setRect({20, 80, 260, 100});
    ct::Vector<String> choices;
    for (int i = 0; i < 30; ++i) choices.push_back(String::number(i));
    grid->addCombo("Choice", choices, 0, [&](int value) { item = value; });
    grid->addColor("Tint", Color(255, 0, 0, 255), [&](const Color&) { ++colorChanges; });
    widgets.setStage("popups");
    driver.frames();

    auto click = [&](float x, float y) {
        driver.click({x, y});
        driver.frames();
    };
    auto press = [&](int key) {
        driver.key(key);
        driver.frames();
    };
    auto popupRect = [&]() {
        auto* popup = widgets.popup();
        assert(popup);
        return popup->absoluteRect();
    };

    auto dateRect = date->absoluteRect();
    auto calendar = [&]() { click(dateRect.right() - 10, dateRect.y + 16); };
    calendar();
    auto popup = popupRect();
    click(popup.x + popup.w * 0.5f, popup.y + 20);
    press(KEY_ESCAPE);
    assert(widgets.popup());
    press(KEY_ESCAPE);
    assert(!widgets.popup());
    calendar();
    popup = popupRect();
    driver.move({popup.x + popup.w * 0.5f, popup.y + 60});
    driver.wheel(0.0f, -1.0f);
    driver.frames();
    const float cell = (popup.w - 16.0f) / 7.0f;
    click(popup.x + 8.0f + 4.5f * cell, popup.y + 75.0f);
    assert((date->date() == Date{2024, 2, 1}) && !widgets.popup());
    calendar();
    press(KEY_LEFT);
    press(KEY_ENTER);
    assert((date->date() == Date{2024, 1, 31}) && !widgets.popup());
    calendar();
    click(600, 450);
    assert(!widgets.popup());

    const auto gridRect = grid->absoluteRect();
    auto combo = [&]() { click(gridRect.right() - 20, gridRect.y + 11); };
    combo();
    popup = popupRect();
    driver.move({popup.x + 10, popup.y + 11});
    driver.wheel(0.0f, -1.0f);
    driver.frames();
    click(popup.x + 10, popup.y + 11);
    assert(item == 3 && !widgets.popup());
    combo();
    press(KEY_DOWN);
    press(KEY_ENTER);
    assert(item == 4 && !widgets.popup());
    combo();
    press(KEY_ESCAPE);
    assert(item == 4 && !widgets.popup());
    combo();
    click(600, 450);
    assert(!widgets.popup());

    auto color = [&]() { click(gridRect.right() - 20, gridRect.y + 33); };
    color();
    popup = popupRect();
    click(popup.x + 70, popup.y + 60);
    assert(colorChanges == 1);
    driver.wheel(0.0f, -1.0f);
    driver.frames();
    assert(colorChanges == 2);
    press(KEY_RIGHT);
    assert(colorChanges == 3);
    press(KEY_ESCAPE);
    assert(!widgets.popup());
    color();
    (void)popupRect();
    click(600, 450);
    assert(!widgets.popup());
}

} // namespace

int main()
{
    ScratchDir scratch;
    assert(scratch.path()[0] != '\0');
    ZenDriver driver;
    if (!driver.open("test_zen_dialogs")) return 77;

    auto& widgets = driver.app.widgets();
    widgets.addStage("dialogs");
    widgets.setTransition(TransitionType::None, 0.0f);
    widgets.setStage("dialogs");
    driver.frames();
    fileDialogs(driver, scratch.path());
    popups(driver);
}
