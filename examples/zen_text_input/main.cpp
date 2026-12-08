#include <igui_zen/ZenApp.hpp>
#include <igui/widgets/AppWidgets.hpp>
#include <igui/widgets/CodeEditor.hpp>
#include <igui/widgets/Widgets.hpp>

#ifdef IGUI_ZEN_IMMEDIATE_INPUT
#include <igui/Gui.hpp>
#endif

#include <stdio.h>
#include <string.h>

namespace
{

namespace rt = ig::retained;
using rt::BoxLayout;
using rt::Button;
using rt::Label;
using rt::LayoutDir;
using rt::String;

const char* shortText = "ação | é | 👍🏽 | 🇵🇹 | 日本語 | العربية";

String longText()
{
    String result;
    for (int i = 0; i < 128; ++i)
    {
        result += shortText;
        result += "     ";
    }
    return result;
}

String document()
{
    String result;
    for (int i = 1; i <= 80; ++i)
    {
        result += "Line " + String::number(i) + "\t";
        result += shortText;
        result += " — a longer line for checking wrapping and scrolling.\n";
    }
    return result;
}

template<typename T, typename... Args>
T* field(BoxLayout& parent, const char* label, Args&&... args)
{
    auto* row = parent.createChild<BoxLayout>(LayoutDir::Horizontal);
    row->setSpacing(10);
    row->createChild<Label>(label)->setSize(150, 0);
    auto* input = row->createChild<T>(static_cast<Args&&>(args)...);
    input->setStretch(1);
    return input;
}

BoxLayout& page(rt::TabLayout& tabs, const char* title)
{
    auto* box = tabs.addTab<BoxLayout>(title, LayoutDir::Vertical);
    box->setPadding(16.0f);
    box->setSpacing(10.0f);
    return *box;
}

void addFields(rt::TabLayout& tabs)
{
    auto& box = page(tabs, "Fields");
    field<rt::TextInput>(box, "TextInput", shortText);
    auto* longField = field<rt::TextInput>(box, "Long TextInput");
    longField->setPlaceholder("Paste a long line or load the sample below");
    auto* sample = box.createChild<Button>("Load long sample");
    sample->clicked.connect([longField] {
        longField->setText(longText());
        longField->setCursorPos(10000);
        rt::WidgetApp::instance().setFocused(longField);
    });
    field<rt::TextInput>(box, "Password", "", rt::TextInput::Mode::Password);
    field<rt::TextInput>(box, "Numeric TextInput", "123.45", rt::TextInput::Mode::NumberOnly);
    field<rt::TextInput>(box, "Read-only", shortText, rt::TextInput::Mode::ReadOnly);
    field<rt::SearchBar>(box, "SearchBar");
    field<rt::SpinBox>(box, "SpinBox", -1000.0f, 1000.0f, 12.5f, 0.1f)->setDecimals(2);
    field<rt::SpinSlider>(box, "SpinSlider");
}

void addEditors(rt::TabLayout& tabs)
{
    auto& box = page(tabs, "Editors");
    auto* wrap = box.createChild<rt::CheckBox>("Wrap TextEdit");
    auto* edit = box.createChild<rt::TextEdit>(document());
    edit->setStretch(1);
    wrap->toggled.connect([edit](bool enabled) { edit->setWordWrap(enabled); });
    wrap->setChecked(true);
    edit->setWordWrap(true);
    box.createChild<Label>("CodeEditor · Ctrl+F to open Find");
    auto* code = box.createChild<rt::CodeEditor>();
    code->setStretch(1);
    code->setText("const char* sample = \"ação\";\n\nint main()\n{\n    return 0;\n}\n");
    code->setHighlighterForFile("sample.cpp");
}

void addCells(rt::TabLayout& tabs)
{
    auto& box = page(tabs, "Cell editors");
    box.createChild<Label>("DataGrid · Double-click a value");
    auto* grid = box.createChild<rt::DataGrid>();
    grid->setStretch(1);
    grid->addColumn("Name", 140.0f);
    grid->addColumn("Value", 280.0f);
    grid->setStretchLastColumn(true);
    grid->addRow({"Unicode", shortText});
    grid->addRow({"Long value", longText()});

    box.createChild<Label>("TreeGrid · Double-click a value");
    auto* tree = box.createChild<rt::TreeGrid>();
    tree->setStretch(1);
    tree->addColumn("Node", 140.0f);
    tree->addColumn("Value", 280.0f);
    tree->setStretchLastColumn(true);
    tree->addRoot({"Root", "Editable"})->addChild({"Child", shortText});

    box.createChild<Label>("PropertyGrid · Click a value");
    auto* properties = box.createChild<rt::PropertyGrid>();
    properties->setStretch(1);
    properties->addString("Unicode", shortText);
    properties->addString("Long value", longText());
    properties->addInt("Integer", 42, -10000, 10000);
    properties->addFloat("Decimal", 3.14f, -1000.0f, 1000.0f);
}

void addDialogs(rt::TabLayout& tabs, rt::WidgetApp& app)
{
    auto& box = page(tabs, "Console and dialogs");
    auto* bar = box.createChild<BoxLayout>(LayoutDir::Horizontal);
    bar->setSpacing(10);
    auto* input = bar->createChild<Button>("InputBox");
    auto* open = bar->createChild<Button>("FileDialog · Open");
    auto* save = bar->createChild<Button>("FileDialog · Save");
    auto* console = box.createChild<rt::ConsoleWidget>();
    console->setStretch(1);
    console->log(rt::LogLevel::Info, shortText);
    console->onCommand.connect([console](const String& value) { console->log(rt::LogLevel::Info, value); });
    input->clicked.connect([&app, console] {
        auto* dialog = app.addFloat<rt::InputBox>("InputBox", "Type or paste text");
        dialog->accepted.connect([console](const String& value) { console->log(rt::LogLevel::Info, value); });
    });
    auto dialog = [&app, console](rt::FileDialog::Mode mode) {
        auto* file = app.addFloat<rt::FileDialog>();
        file->setMode(mode);
        file->accepted.connect([console](const String& value) { console->log(rt::LogLevel::Info, value); });
    };
    open->clicked.connect([dialog] { dialog(rt::FileDialog::Mode::Open); });
    save->clicked.connect([dialog] { dialog(rt::FileDialog::Mode::Save); });
}

struct TypingTiming
{
    Label* status = nullptr;
    rt::Widget* immediateView = nullptr;
    char text[128] = "Type in an editable field to measure a text frame.";
    double start = 0.0;
    double worst = 0.0;
    unsigned edits = 0;
    bool pending = false;

    void reset()
    {
        edits = 0;
        worst = 0.0;
        strcpy(text, "Type in an editable field to measure a text frame.");
        if (status) status->setText(text);
    }

    void frame(int phase)
    {
        if (phase == 0) start = time_seconds();
        if (phase != 3 || !pending) return;
        pending = false;
        const double ms = (time_seconds() - start) * 1000.0;
        if (ms > worst) worst = ms;
        snprintf(text, sizeof text, "Text frames %u    Last %.1f ms    Worst %.1f ms", ++edits, ms, worst);
        if (status) status->setText(text);
        if (immediateView) immediateView->markDirty();
    }
};

void attachTiming(ig::zen::App& zen, TypingTiming& timing)
{
    zen.setEventHook([&timing](const ::Event& event) {
        if (event.type == EVENT_CHAR || event.type == EVENT_TEXT_EDIT)
            timing.pending = true;
    });
    zen.setFrameProbe([](int phase, void* user) { static_cast<TypingTiming*>(user)->frame(phase); }, &timing);
}

#ifdef IGUI_ZEN_IMMEDIATE_INPUT
class ImmediateView : public rt::Widget, private ig::Backend
{
public:
    explicit ImmediateView(TypingTiming& timing) : context_(static_cast<ig::Backend&>(*this)), timing_(timing)
    {
        code_.setText("const char* sample = \"ação\";\n\nint main()\n{\n    return 0;\n}\n");
        code_.setHighlighterForFile("sample.cpp");
    }

    ig::Context& context() { return context_; }

    void paint(rt::PaintContext& ctx) override
    {
        font_ = ctx.buFont;
        draw_ = &ctx.drawList;
        const auto rect = absoluteRect();
        context_.beginFrame({rect.w, rect.h, 1.0f, rt::GetIO().deltaTime});
        context_.beginMainWindow("Immediate text inputs");
        const float width = ig::clamp(rect.w - 48.0f, 1.0f, rect.w);
        const float left = width * 0.6f - 12.0f;
        const float right = left + 24.0f;
        context_.label("inputText", {0, 0});
        context_.inputTextWithHint("single", "Type or paste", single_, {0, 23, left, 32});
        context_.label("Read-only", {right, 0});
        context_.inputText("read-only", readOnly_, {right, 23, width - right, 32}, ig::Context::InputTextFlags::ReadOnly);
        context_.label("Password", {0, 62});
        context_.inputText("password", password_, {0, 85, left, 32}, ig::Context::InputTextFlags::Password);
        context_.label("Decimal", {right, 62});
        context_.inputText("numeric", decimal_, {right, 85, width - right, 32}, ig::Context::InputTextFlags::CharsDecimal);
        context_.label("inputTextMultiline", {0, 124});
        context_.inputTextMultiline("multi", multi_, {0, 148, width, 164});
        context_.label("CodeEditor", {0, 320});
        context_.codeEditor("code", code_, {0, 344, width, ig::clamp(rect.h - 401.0f, 80.0f, 900.0f)});
        const float footer = rect.h - 42.0f;
        if (context_.button("Reset timings", {width - 145.0f, footer, 145.0f, 28.0f}))
            timing_.reset();
        context_.label(timing_.text, {0, footer + 4.0f});
        context_.endWindow();
        render(context_.endFrame());
        draw_ = nullptr;
    }

private:
    ig::Context context_;
    TypingTiming& timing_;
    ig::String single_ = shortText;
    ig::String readOnly_ = shortText;
    ig::String password_;
    ig::String decimal_ = "123.45";
    ig::String multi_ = document();
    ig::CodeEditorState code_;
    const rt::Font* font_ = nullptr;
    rt::DrawList* draw_ = nullptr;
    rt::Mesh mesh_;
    String scratch_;

    ig::TextMetrics measureText(ig::FontId, ig::StringView text, float size, float) override
    {
        ig::TextMetrics metrics;
        const auto* font = font_ ? font_->atHeight(size) : nullptr;
        if (!font) return metrics;
        scratch_.assign(text.data(), text.size());
        const auto measured = draw_->calcTextSize(*font, scratch_.c_str());
        metrics.width = measured.x;
        metrics.height = measured.y;
        metrics.ascent = font->ascender();
        metrics.descent = font->lineHeight() - metrics.ascent;
        return metrics;
    }

    bool render(const ig::DrawData& data) override
    {
        for (const auto& command : data.commands)
        {
            if (command.type == ig::DrawCommandType::Text)
            {
                const auto& text = command.payload.text;
                const auto* font = font_ ? font_->atHeight(text.logicalSize) : nullptr;
                if (!font) continue;
                scratch_.assign(data.textBytes.data() + text.textOffset, text.textSize);
                draw_->pushClip(text.clip);
                draw_->addText(*font, {text.position.x, text.position.y + font->ascender()}, text.color, scratch_.c_str());
                draw_->popClip();
                continue;
            }
            const auto& geom = command.payload.geometry;
            if (!geom.indexCount) continue;
            mesh_.vertices.clear();
            mesh_.indices.clear();
            mesh_.texture = draw_->solidTexture();
            const auto uv = draw_->solidUV();
            for (uint32_t i = 0; i < geom.indexCount; ++i)
            {
                const auto& v = data.vertices[geom.vertexOffset + data.indices[geom.firstIndex + i]];
                mesh_.vertices.push_back({v.position.x, v.position.y, uv.x, uv.y, v.color});
                mesh_.indices.push_back(i);
            }
            draw_->pushClip(geom.clip);
            const float identity[] = {1, 0, 0, 1, 0, 0};
            draw_->pushTransform(identity);
            draw_->addMesh(mesh_, 0, 0);
            draw_->popTransform();
            draw_->popClip();
        }
        return true;
    }

    ig::String clipboardText() override { return clipboard_get(); }
    bool setClipboardText(ig::StringView text) override
    {
        scratch_.assign(text.data(), text.size());
        clipboard_set(scratch_.c_str());
        return true;
    }
};
#endif

} // namespace

int main(int argc, char** argv)
{
    ig::zen::App::Config config;
    config.title = "iGUI Text Input Lab";
    config.width = 1000;
    config.height = 760;
    config.showStats = false;
    bool immediate = false;
    for (int i = 1; i < argc; ++i)
    {
        if (!strcmp(argv[i], "--software")) config.preferOpenGL = false;
        else if (!strcmp(argv[i], "--immediate")) immediate = true;
        else
        {
            fprintf(stderr, "Usage: %s [--software] [--immediate]\n", argv[0]);
            return 2;
        }
    }

    TypingTiming timing;
    ig::zen::App zen;
    if (!zen.create(config)) return 1;
    auto& app = zen.widgets();
    auto* stage = app.addStage("text-input");
    app.setTransition(rt::TransitionType::None, 0.0f);
    app.setStage("text-input");
    attachTiming(zen, timing);
    if (immediate)
    {
#ifdef IGUI_ZEN_IMMEDIATE_INPUT
        auto* view = stage->createChild<ImmediateView>(timing);
        view->setStretch(1);
        timing.immediateView = view;
        zen.bindImmediateInput(&view->context());
        zen.run();
        zen.bindImmediateInput(nullptr);
        return 0;
#else
        fprintf(stderr, "The immediate-mode API is disabled in this build.\n");
        return 2;
#endif
    }

    auto* body = stage->createChild<BoxLayout>(LayoutDir::Vertical);
    body->setStretch(1);
    auto* tabs = body->createChild<rt::TabLayout>();
    tabs->setStretch(1);
    addFields(*tabs);
    addEditors(*tabs);
    addCells(*tabs);
    addDialogs(*tabs, app);
    auto* footer = body->createChild<BoxLayout>(LayoutDir::Horizontal);
    footer->setPadding(10.0f);
    footer->setSpacing(10.0f);
    timing.status = footer->createChild<Label>(timing.text);
    timing.status->setStretch(1);
    auto* reset = footer->createChild<Button>("Reset timings");
    reset->clicked.connect([&timing] { timing.reset(); });
    zen.run();
    return 0;
}
