// O demo do ImGui reescrito com o iGUI.
//
// Cada secção corresponde à do ShowDemoWindow (ver Gallery.hpp): os mesmos
// títulos, na mesma ordem, e dentro de cada uma as mesmas widgets que o iGUI
// sabe exprimir. O que ele não tem fica registado com gallery::reportGap(), que é
// o que a aplicação escreve no relatório - é assim que uma falta aparece em vez
// de passar despercebida.
//
// As contagens de itens por secção estão nos comentários; servem para se ver que
// o espelho acompanha o demo, secção a secção.

#include "Gallery.hpp"
#include "IguiGallery.hpp"

#include <igui/ConsoleView.hpp>
#include <igui/FontInspector.hpp>
#include <igui/Gui.hpp>

#include <stdio.h>
#include <stdlib.h>

namespace igui_gallery
{
namespace
{

const ig::StringView kItems5[] = { ig::StringView("AAAA"), ig::StringView("BBBB"),
    ig::StringView("CCCC"), ig::StringView("DDDD"), ig::StringView("EEEE") };

const char* const kItems5Text[] = { "AAAA", "BBBB", "CCCC", "DDDD", "EEEE" };

const ig::StringView kPlotFunctions[] = { ig::StringView("Sin"), ig::StringView("Saw") };

// O mesmo que o ImGuiTextFilter do demo: uma linha de texto, e um item passa se
// a linha for um pedaço dele, sem olhar a maiúsculas.
bool passesFilter(ig::StringView item, const ig::String& filter)
{
    if (filter.empty()) return true;
    const char lower = 'a' - 'A';
    for (ig::StringView::size_type i = 0u; i + filter.size() <= item.size(); ++i)
    {
        ig::StringView::size_type j = 0u;
        while (j < filter.size())
        {
            char a = item[i + j];
            char b = filter[j];
            if (a >= 'A' && a <= 'Z') a = static_cast<char>(a + lower);
            if (b >= 'A' && b <= 'Z') b = static_cast<char>(b + lower);
            if (a != b) break;
            ++j;
        }
        if (j == filter.size()) return true;
    }
    return false;
}

struct Panel
{
    gallery::State shared;
    ig::String name;
    ig::String multiline;
    ig::String hint;
    ig::String queryText;
    // O filtro do "combo 2 (w/ filter)" do demo.
    ig::String comboFilter;
    // Que colunas da tabela "Hideable" estao visiveis (o menu de contexto do
    // cabecalho troca-as, como no demo).
    bool tableColumns[3];
    bool dialogOpen;
    bool modalOpen;
    // A messageBox do iGUI em separado do popup modal: são duas widgets diferentes
    // (o demo do ImGui já não tem a caixa de OK/Cancelar, esta é do iGUI) e um clique
    // num botão não pode deixar o outro por abrir.
    bool messageBoxOpen;
    // Os flags da barra de tabs que o demo expõe em checkboxes.
    bool tabFlagReorderable;
    bool tabFlagAutoSelect;
    bool tabFlagListPopup;
    bool tabFlagNoCloseMiddle;
    bool tabFlagOverline;
    bool tabFlagFitting;
    // As tabs "Opened:" do demo, que se abrem e fecham pelos checkboxes.
    bool openedTabs[4];
    // Os toggles do popup "Toggle.." do demo (são os do popup, à parte dos do menu).
    bool popupToggles[5];
    // As tabs numeradas do "TabItemButton & Leading/Trailing": quem as cria é o "+".
    int activeTabs[8];
    int activeTabCount;
    int nextTabId;
    bool showLeadingTabButton;
    bool showTrailingTabButton;
    // As janelas do menu Tools (são janelas como as do demo: o Tools abre-as por
    // fora da janela do demo).
    bool showMetrics;
    bool showDebugLog;
    bool showIdStack = false;
    bool showFontInspector = false;
    bool showConsole = false;
    bool showStyleEditor;
    bool showAbout;
    // O tema do painel quando o Style Editor o começou a editar, para haver um
    // "Revert" (é o ref do ShowStyleEditor do ImGui).
    ig::Theme styleBackup;
    bool styleBackupTaken;
    // A cor que está a ser escolhida no Style Editor (-1 = nenhuma): o selector
    // abate-se por baixo da linha dela.
    int styleColorEdit;
    bool selectAppearance;
    // Um estado de expansao proprio para o header com botao de fecho: o demo do
    // ImGui guarda a expansao dentro da widget e so o "open" e que vem de fora.
    bool headerCloseExpanded;
    bool headerBulletOpen;
    int selection;
    int sortColumn;
    bool sortAscending;
    int widgets;
    // Delta do frame, para as secções animadas (barras de progresso).
    float deltaSeconds;
    // Um estado por secção: um bool partilhado por todos os headers abria-os e
    // fechava-os todos ao mesmo tempo. O demo abre o "Help" e deixa o resto
    // fechado, por isso é esse o estado inicial.
    bool topOpen[static_cast<int>(gallery::Section::Count)];
    bool subOpen[static_cast<int>(gallery::Section::Count)];

    Panel()
            : shared(),
              name("texto editavel"),
              multiline("linha um\nlinha dois"),
              hint(),
              queryText("texto"),
              comboFilter(),
              dialogOpen(false),
              modalOpen(false),
              messageBoxOpen(false),
              tabFlagReorderable(true),
              tabFlagAutoSelect(false),
              tabFlagListPopup(false),
              tabFlagNoCloseMiddle(false),
              tabFlagOverline(false),
              tabFlagFitting(false),
              openedTabs(),
              popupToggles(),
              activeTabs(),
              activeTabCount(0),
              nextTabId(0),
              showLeadingTabButton(true),
              showTrailingTabButton(true),
              showMetrics(false),
              showDebugLog(false),
              showStyleEditor(false),
              showAbout(false),
              styleBackup(),
              styleBackupTaken(false),
              styleColorEdit(-1),
              selectAppearance(false),
              headerCloseExpanded(true),
              headerBulletOpen(false),
              selection(0),
              sortColumn(0),
              sortAscending(true),
              widgets(0),
              deltaSeconds(0.0f),
              topOpen(),
              subOpen()
    {
        // As quatro tabs do "Opened:" do demo nascem abertas, e as numeradas começam
        // com três (é o que o demo faz na primeira vez).
        for (int i = 0; i < 4; ++i) openedTabs[i] = true;
        // O primeiro toggle do "Toggle.." nasce ligado, como no demo.
        for (int i = 0; i < 5; ++i) popupToggles[i] = i == 0;
        for (int i = 0; i < 3; ++i) activeTabs[i] = nextTabId++;
        activeTabCount = 3;
        // Tudo fechado, como o demo do ImGui abre por omissão: enquanto o
        // espelho abria o "Help" e o demo não, os dois painéis desenhavam textos
        // diferentes e a contagem de vértices comparava o "Help" (onze bullets)
        // com nada. Quem quiser as duas versões com tudo aberto usa o --open-all.
    }
    bool collapsible = true;
    bool collapseNext = false;
    float fontScale = 1.0f;
    int routed[2] = { 0, 0 };
};

Panel g_panel;

// O FontSizeBase do demo (ver a secção "Fonts"): o tamanho pedido para o texto,
// à parte do tema.
float g_fontSize = gallery::kFontSize;
// O tamanho do atlas, só para a secção "Fonts" o dizer.
unsigned g_atlasWidth = 0u;
unsigned g_atlasHeight = 0u;
ig::FontAtlas* g_atlas = nullptr;

void item()
{
    ++g_panel.widgets;
}

// Uma widget do demo que o iGUI não tem: nota no sítio dela e lacuna no relatório.
// Continua a contar como item, porque no demo ela está lá.
void gap(ig::Context& ui, gallery::Section section, const char* missing)
{
    gallery::reportGap(gallery::sectionName(section), missing);
    ui.label("[iGUI: nao existe]");
    item();
}

// ── Help ─────────────────────────────────────────────────────────────────────
// O texto é o do demo, palavra por palavra: é a secção que fica aberta por
// omissão, é a que se lê nos dois painéis ao mesmo tempo, e enquanto tinha prosa
// em português a contagem de vértices deste lado comparava dois textos
// diferentes em vez de duas bibliotecas.
void sectionHelp(ig::Context& ui, gallery::State& s)
{
    (void) s;
    ui.separatorText("ABOUT THIS DEMO:");
    item();
    ui.bulletText("Sections below are demonstrating many aspects of the library.");
    item();
    ui.bulletText("The \"Examples\" menu above leads to more demo contents.");
    item();
    ui.bulletText("The \"Tools\" menu above gives access to: About Box, Style Editor,\n"
                  "and Metrics/Debugger (general purpose Dear ImGui debugging tool).");
    item();
    ui.separatorText("PROGRAMMER GUIDE:");
    item();
    ui.bulletText("See the ShowDemoWindow() code in imgui_demo.cpp. <- you are here!");
    item();
    ui.bulletText("See comments in imgui.cpp.");
    item();
    ui.bulletText("See example applications in the examples/ folder.");
    item();
    ui.bulletText("Read the FAQ at ");
    ui.sameLine(0.0f);
    // Quem abre o endereço é a aplicação (setOpenUrlHandler).
    ui.textLinkOpenUrl("https://www.dearimgui.com/faq/");
    item();
    ui.bulletText("Set 'io.ConfigFlags |= NavEnableKeyboard' for keyboard controls.");
    item();
    ui.bulletText("Set 'io.ConfigFlags |= NavEnableGamepad' for gamepad controls.");
    item();
    ui.separatorText("USER GUIDE:");
    item();
    ui.userGuide();
    item();
}

// The Console of the Examples menu.
void consoleCommand(ig::ConsoleView& console, ig::StringView command, void*)
{
    if (command == ig::StringView("CLEAR")) console.clear();
    else if (command == ig::StringView("HELP"))
        console.add("Commands: HELP, HISTORY, CLEAR, CLASSIFY");
    else
        console.add("Unknown command", ig::ConsoleView::Level::Error);
}

void consoleWindow(ig::Context& ui)
{
    static ig::ConsoleView console;
    static bool started = false;
    if (!started)
    {
        const ig::StringView words[] = { "HELP", "HISTORY", "CLEAR", "CLASSIFY" };
        console.setCompletions(ig::Span<const ig::StringView>(words, 4u));
        console.setCommandHandler(consoleCommand);
        console.add("Welcome to Dear iGUI!");
        console.add("Enter 'HELP' for help, Tab completes.");
        console.add("a warning", ig::ConsoleView::Level::Warning);
        console.add("[error] something went wrong", ig::ConsoleView::Level::Error);
        started = true;
    }
    ig::Context::WindowOptions options;
    options.saveSettings = false;
    if (ui.beginWindow("Example: Console", ig::Rect(40.0f, 140.0f, 520.0f, 420.0f), options,
                &g_panel.showConsole))
    {
        console.draw(ui, "console", ui.availableHeight());
        ui.endWindow();
    }
}

// ── Configuration ────────────────────────────────────────────────────────────
void sectionConfiguration(ig::Context& ui, gallery::State& s)
{
    ig::ContextConfig config = ui.config();
    bool changed = ui.checkbox("keyboardNavigation", config.keyboardNavigation);
    item();
    changed = ui.checkbox("clickEffect", config.clickEffect) || changed;
    item();
    changed = ui.checkbox("disabledTooltips", config.disabledTooltips) || changed;
    item();
    changed = ui.checkbox("debugLog", config.debugLog) || changed;
    item();
    changed = ui.dragFloat("doubleClickTime", config.doubleClickTime, 0.1f, 1.0f, 0.01f) || changed;
    item();
    changed = ui.dragFloat("dragThreshold", config.dragThreshold, 1.0f, 20.0f, 0.1f) || changed;
    item();
    changed = ui.dragFloat("buttonRepeatDelay", config.buttonRepeatDelay, 0.05f, 1.0f, 0.01f) ||
              changed;
    item();
    changed = ui.dragFloat("buttonRepeatInterval", config.buttonRepeatInterval, 0.01f, 0.5f,
                      0.01f) ||
              changed;
    item();
    changed = ui.dragFloat("hoverDelay", config.hoverDelay, 0.0f, 2.0f, 0.01f) || changed;
    item();
    changed = ui.dragFloat("tooltipDelay", config.tooltipDelay, 0.0f, 2.0f, 0.01f) || changed;
    item();
    // Turned off here it comes back by the keyboard, and the other way round.
    changed = ui.checkbox("mouseInput", config.mouseInput) || changed;
    ui.sameLine();
    changed = ui.checkbox("keyboardInput", config.keyboardInput) || changed;
    ui.sameLine();
    changed = ui.checkbox("drawMouseCursor", config.drawMouseCursor) || changed;
    item();
    changed = ui.checkbox("errorChecks", config.errorChecks) || changed;
    ui.sameLine();
    char errors[64];
    snprintf(errors, sizeof(errors), "%d errors, last: %s", ui.errorCount(),
            ui.lastError().scope);
    ui.label(errors);
    item();
    if (!config.mouseInput && !config.keyboardInput) config.mouseInput = true;
    if (changed) ui.setConfig(config);
    unsigned backend = ui.backendFlags();
    ui.beginDisabled();
    ui.checkboxFlags("PointerCursors", backend, ig::BackendFlags::PointerCursors);
    ui.sameLine();
    ui.checkboxFlags("Clipboard", backend, ig::BackendFlags::Clipboard);
    ui.sameLine();
    ui.checkboxFlags("TextureUpdates", backend, ig::BackendFlags::TextureUpdates);
    ui.endDisabled();
    item();
    ui.separatorText("General");
    ui.checkbox("O teu primeiro checkbox", s.flag[0]);
    item();
    ui.checkbox("O teu segundo checkbox", s.flag[1]);
    item();
    ui.sliderFloat("Um slider", s.f1, 0.0f, 1.0f);
    item();
    ui.checkbox("ID Stack Tool", g_panel.showIdStack);
    item();
    ui.separatorText("Capture/Logging");
    static ig::String captured;
    // Both logs run to the end of the frame: endFrame() closes them.
    static ig::Context::LogOptions log;
    ui.checkbox("Decorations", log.decorations);
    ui.sameLine();
    bool openNodes = log.autoOpenDepth > 0;
    if (ui.checkbox("Open the closed nodes", openNodes)) log.autoOpenDepth = openNodes ? 2 : 0;
    item();
    if (ui.button("Log To Clipboard")) ui.logToClipboard(log);
    item();
    ui.sameLine();
    if (ui.button("Log To Buffer"))
    {
        captured.clear();
        ui.logToString(captured, log);
    }
    ui.sameLine();
    if (ui.button("Log To Console")) ui.logToConsole(log);
    item();
    if (!ui.isLogging() && !captured.empty()) ui.textWrapped(captured);
}

// ── Window options ───────────────────────────────────────────────────────────
void sectionWindowOptions(ig::Context& ui, gallery::State& s)
{
    // A seta da barra de título recolhe a janela do demo.
    ui.checkbox("Collapsible", g_panel.collapsible);
    item();
    if (ui.button("setNextWindowCollapsed(true)")) g_panel.collapseNext = true;
    item();
    float scale = ui.fontScale();
    if (ui.dragFloat("Font scale", scale, 0.5f, 3.0f, 0.01f)) g_panel.fontScale = scale;
    item();
    ui.checkbox("Flag da janela 1", s.flag[2]);
    item();
    ui.checkbox("Flag da janela 2", s.flag[3]);
    item();
    ui.label("(o demo usa aqui dezenas de checkboxes de style/IO flags)");
    item();
}

// ── Widgets: Basic ───────────────────────────────────────────────────────────
void sectionWidgetsBasic(ig::Context& ui, gallery::State& s)
{
    ui.separatorText("General");
    ui.label("This is a text");
    item();
    ui.textColored(ig::StringView("This is a colored text"), ig::Color(120u, 200u, 255u));
    item();
    ui.textDisabled(ig::StringView("This is a disabled text"));
    item();
    ui.textWrapped(ig::StringView(
            "The ImGui::TextWrapped() function is used to write long text that wraps around the "
            "window. The text wraps at the right edge of the content area, without a newline in "
            "the source."));
    item();
    ui.label("LabelText:");
    ui.sameLine();
    ui.label("valor");
    item();
    ui.bulletText(ig::StringView("BulletText"));
    item();
    if (ui.button("Button")) s.f1 = 1.0f;
    item();
    if (ui.smallButton("SmallButton")) s.f1 = 0.0f;
    item();
    {
        const ig::Vec2 cursor = ui.cursor();
        ui.invisibleButton("InvisibleButton", ig::Rect(cursor.x, cursor.y, 80.0f, 22.0f));
        ui.drawRect(ig::Rect(cursor.x, cursor.y, 80.0f, 22.0f), ig::Color(120u, 120u, 140u));
        ui.dummy(80.0f, 22.0f);
    }
    item();
    // O "Hold to repeat:" do demo: o texto alinhado com a moldura dos botões, os
    // dois arrowButton e o contador. Os CheckboxFlags do demo estão nas secções
    // dos flags que eles trocam (io.ConfigFlags, ColorEdit, Combo, Slider), que
    // continuam com a lacuna delas.
    ui.alignTextToFramePadding();
    ui.label("Hold to repeat:");
    ui.sameLine();
    if (ui.arrowButton("##left", ig::ArrowDirection::Left)) --s.steps;
    item();
    ui.sameLine();
    if (ui.arrowButton("##right", ig::ArrowDirection::Right)) ++s.steps;
    item();
    ui.sameLine();
    {
        char counter[16];
        snprintf(counter, sizeof(counter), "%d", s.steps);
        ui.label(ig::StringView(counter, strlen(counter)));
    }
    item();
    ui.checkbox("Checkbox", s.flag[0]);
    item();
    if (ui.radioButton("RadioButton a", s.radio == 0)) s.radio = 0;
    item();
    if (ui.radioButton("RadioButton b", s.radio == 1)) s.radio = 1;
    item();
    ui.progressBar(s.progress, 1.0f);
    item();

    ui.separatorText("Inputs");
    ui.inputFloat("InputFloat", s.f1, 0.0f, 6);
    item();
    ui.inputFloat3("InputFloat3", s.vec3[0], s.vec3[1], s.vec3[2], 0.0f, 3);
    item();
    ui.inputInt("InputInt", s.i1, 0.0f);
    item();
    ui.inputDouble("InputDouble", s.scalarF64);
    item();
    ui.inputText("InputText", g_panel.name);
    item();

    ui.separatorText("Drags");
    ui.dragFloat("DragFloat", s.f1, 0.0f, 1.0f, 0.01f);
    item();
    ui.dragFloat4("DragFloat4", s.vec4[0], s.vec4[1], s.vec4[2], s.vec4[3], 0.0f, 1.0f, 0.01f);
    item();
    ui.dragInt("DragInt", s.i1, 0, 100, 1);
    item();
    ui.dragScalar("DragScalar", ig::Context::ScalarType::S32, &s.scalarS32, 0.5f);
    item();

    ui.separatorText("Sliders");
    ui.sliderFloat("SliderFloat", s.f1, 0.0f, 1.0f);
    item();
    ui.sliderInt("SliderInt", s.i2, 0, 10);
    item();
    {
        const ig::Vec2 cursor = ui.cursor();
        ui.fader("Fader", s.vSlider, 0.0f, 1.0f, ig::Rect(cursor.x, cursor.y, 40.0f, 100.0f));
        ui.dummy(40.0f, 100.0f);
    }
    item();
    {
        // VSliderFloat/VSliderInt: a faixa estreita do demo (18 px de largura, o
        // valor escrito por cima do grab), em fila e com o rótulo escondido por
        // "##v"/"##int" - como lá. O pushId é o que dá um id a cada uma.
        const ig::Vec2 cursor = ui.cursor();
        const float width = 18.0f;
        const float height = 120.0f;
        const float stride = 40.0f;
        ui.pushId("set1");
        ui.vSliderInt("##int", s.i2, 0, 10, ig::Rect(cursor.x, cursor.y, width, height));
        ui.pushId(0);
        ui.vSliderFloat("##v", s.vSliders[0], 0.0f, 1.0f,
                ig::Rect(cursor.x + stride, cursor.y, width, height));
        ui.popId();
        ui.pushId(1);
        ui.vSliderFloat("##v", s.vSliders[1], 0.0f, 1.0f,
                ig::Rect(cursor.x + stride * 2.0f, cursor.y, width, height));
        ui.popId();
        ui.pushId(2);
        ui.vSliderFloat("##v", s.vSliders[2], 0.0f, 1.0f,
                ig::Rect(cursor.x + stride * 3.0f, cursor.y, width, height));
        ui.popId();
        ui.popId();
        // Os quatro sliders de cima são de bounds: sem este dummy o sameLine()
        // seguinte ainda apontava para o fader, e as colunas saíam por cima.
        ui.dummy(stride * 3.0f + width, height);

        // set2 do demo: quatro colunas de três faixas baixas, cada coluna um
        // grupo - é o que o BeginGroup/EndGroup existe para fazer. Uma coluna
        // começa onde o grupo anterior acabou, não onde acabou a última faixa.
        const float smallHeight = (120.0f - 2.0f * 4.0f) / 3.0f;
        ui.sameLine();
        ui.pushId("set2");
        for (int nx = 0; nx < 4; ++nx)
        {
            if (nx > 0) ui.sameLine();
            ui.beginGroup();
            for (int ny = 0; ny < 3; ++ny)
            {
                ui.pushId(nx * 3 + ny);
                ui.vSliderFloat("##v", s.vSliders[nx % 3], 0.0f, 1.0f,
                        ig::Rect(ui.cursor().x, ui.cursor().y, width, smallHeight));
                item();
                ui.dummy(width, smallHeight);
                ui.popId();
            }
            ui.endGroup();
        }
        ui.popId();
    }
    item();
    ui.sliderAngle("SliderAngle", s.angle);
    item();

    ui.separatorText("Selectors/Pickers");
    ig::Color color = ig::Color::FromFloat(s.col4[0], s.col4[1], s.col4[2], s.col4[3]);
    ui.colorEdit("ColorEdit", color, 0.0f, 24.0f);
    s.col4[0] = static_cast<float>(color.r) / 255.0f;
    s.col4[1] = static_cast<float>(color.g) / 255.0f;
    s.col4[2] = static_cast<float>(color.b) / 255.0f;
    s.col4[3] = static_cast<float>(color.a) / 255.0f;
    item();
    ui.label("Color button:");
    item();
    ui.colorButton("MyColor 1", color);
    item();
    if (ui.colorButton("MyColor 2", color, 90.0f, 40.0f)) s.f1 = 0.5f;
    item();
    ui.comboBox("Combo", s.combo, ig::Span<const ig::StringView>(kItems5, 5));
    item();
}

// ── Widgets: Bullets ─────────────────────────────────────────────────────────
void sectionWidgetsBullets(ig::Context& ui, gallery::State& s)
{
    (void) s;
    ui.bulletText(ig::StringView("Bullet point 1"));
    item();
    ui.bulletText(ig::StringView("Bullet point 2"));
    item();
    ui.bulletText(ig::StringView("Bullet point 3 (two lines) with a bullet that wraps around "
                                 "the content area so the second line lines up under the first"));
    item();
    // O TreeNode de bullet do demo: a marca é o ponto, e a linha abre e fecha na
    // mesma (o TreeStyle::bullet).
    ig::TreeStyle bulletStyle;
    bulletStyle.bullet = true;
    static bool bullet1Open = false;
    static bool bullet2Open = false;
    if (ui.collapsingHeader("Bullet 2", bullet1Open, bulletStyle, 200.0f))
    {
        ui.bulletText(ig::StringView("conteudo do bullet 2"));
        item();
    }
    if (ui.treeNode("Bullet 2.1", bullet2Open, bulletStyle, 200.0f))
    {
        ui.bulletText(ig::StringView("conteudo do bullet 2.1"));
        item();
    }
}

// ── Widgets: Collapsing Headers ──────────────────────────────────────────────
void sectionWidgetsCollapsingHeaders(ig::Context& ui, gallery::State& s)
{
    if (ui.collapsingHeader("Header", s.headerOpen)) ui.label("conteudo do header");
    item();
    if (ui.collapsingHeader("Header with a close button", g_panel.headerCloseExpanded,
                s.headerWithClose))
    {
        ui.label("fecha pelo x ao lado");
        item();
    }
    item();
    // O "Header with a bullet" do demo, com o TreeStyle.
    ig::TreeStyle bulletHeader;
    bulletHeader.bullet = true;
    if (ui.collapsingHeader("Header with a bullet", g_panel.headerBulletOpen, bulletHeader, 200.0f))
    {
        ui.label("conteudo do header com bullet");
        item();
    }
}

// ── Widgets: Color/Picker ────────────────────────────────────────────────────
void sectionWidgetsColorAndPickers(ig::Context& ui, gallery::State& s)
{
    ui.separatorText("Options");
    // The flags go to colorEdit4 below, as in the demo.
    typedef ig::Context::ColorEditFlags ColorFlags;
    ui.checkboxFlags("NoInputs", s.colorFlags, ColorFlags::NoInputs);
    ui.sameLine();
    ui.checkboxFlags("NoLabel", s.colorFlags, ColorFlags::NoLabel);
    ui.sameLine();
    ui.checkboxFlags("Float", s.colorFlags, ColorFlags::Float);
    item();
    ui.checkboxFlags("AlphaPreview", s.colorFlags, ColorFlags::AlphaPreview);
    ui.sameLine();
    ui.checkboxFlags("AlphaPreviewHalf", s.colorFlags, ColorFlags::AlphaPreviewHalf);
    item();
    ui.checkboxFlags("DisplayHSV", s.colorFlags, ColorFlags::DisplayHsv);
    ui.sameLine();
    ui.checkboxFlags("DisplayHex", s.colorFlags, ColorFlags::DisplayHex);
    ui.sameLine();
    ui.checkboxFlags("PickerHueWheel", s.colorFlags, ColorFlags::PickerHueWheel);
    ui.checkboxFlags("NoAlphaBar", s.colorFlags, ColorFlags::NoAlphaBar);
    ui.sameLine();
    ui.checkboxFlags("InputHSV", s.colorFlags, ColorFlags::InputHsv);
    ui.sameLine();
    ui.checkboxFlags("OptionsMenu", s.colorFlags, ColorFlags::OptionsMenu);
    item();
    ui.checkboxFlags("DragDrop", s.colorFlags, ColorFlags::DragDrop);
    item();
    ui.separatorText("Inline color editor");
    ig::Color c3 = ig::Color::FromFloat(s.col3[0], s.col3[1], s.col3[2]);
    ui.colorEdit("ColorEdit3/4", c3, 0.0f, 24.0f);
    s.col3[0] = static_cast<float>(c3.r) / 255.0f;
    s.col3[1] = static_cast<float>(c3.g) / 255.0f;
    s.col3[2] = static_cast<float>(c3.b) / 255.0f;
    item();
    ui.colorEdit4("ColorEdit4 RGB", s.col4, 380.0f, s.colorFlags);
    item();
    ui.colorEdit4("ColorEdit4 HSV", s.col4, 380.0f,
            s.colorFlags | ColorFlags::DisplayHsv | ColorFlags::PickerHueWheel |
                    ColorFlags::AlphaPreview);
    item();
    ui.colorEdit4("ColorEdit4 Hex", s.col4, 380.0f,
            (s.colorFlags & ~unsigned(ColorFlags::DisplayHsv)) | ColorFlags::DisplayHex |
                    ColorFlags::AlphaPreviewHalf);
    item();
    ui.separatorText("Color picker");
    ui.colorEdit("ColorPicker", c3, 0.0f, 140.0f);
    item();
    ui.colorEdit("ColorPicker (wheel)", c3, 0.0f, 160.0f, ColorFlags::PickerHueWheel);
    item();
    // The reference colour and the three field rows together; right click for the menu.
    static const ig::Color reference(80u, 140u, 220u, 255u);
    ui.colorEdit("ColorPicker (reference)", c3, 0.0f, 160.0f,
            ColorFlags::DisplayRgb | ColorFlags::DisplayHsv | ColorFlags::DisplayHex |
                    ColorFlags::OptionsMenu,
            &reference);
    item();
    ui.label("Color button:");
    item();
    if (ui.colorButton("color button", ig::Color(80u, 140u, 220u, 255u), 120.0f, 30.0f))
        s.f1 = 0.25f;
    item();
    ui.separatorText("Palette");
    // Click takes a colour, right click stores one, and they can be dragged.
    static ig::Color palette[24];
    static bool paletteMade = false;
    if (!paletteMade)
        for (int i = 0; i < 24; ++i)
            palette[i] = ig::Color::FromHSV(static_cast<float>(i) / 24.0f, 0.7f, 0.85f);
    paletteMade = true;
    ig::Color picked = ig::Color::FromFloat(s.col4[0], s.col4[1], s.col4[2]);
    if (ui.colorPaletteEdit("palette", ig::Span<ig::Color>(palette, 24u), picked))
    {
        s.col4[0] = static_cast<float>(picked.r) / 255.0f;
        s.col4[1] = static_cast<float>(picked.g) / 255.0f;
        s.col4[2] = static_cast<float>(picked.b) / 255.0f;
    }
    item();
}

// ── Widgets: Combo ───────────────────────────────────────────────────────────
void sectionWidgetsCombo(ig::Context& ui, gallery::State& s)
{
    typedef ig::Context::ComboFlags ComboFlags;
    ui.checkboxFlags("PopupAlignLeft", s.comboFlags, ComboFlags::PopupAlignLeft);
    item();
    ui.checkboxFlags("NoArrowButton", s.comboFlags, ComboFlags::NoArrowButton);
    item();
    ui.checkboxFlags("NoPreview", s.comboFlags, ComboFlags::NoPreview);
    item();
    ui.checkboxFlags("WidthFitPreview", s.comboFlags, ComboFlags::WidthFitPreview);
    item();
    // Os 14 itens do demo, e o mesmo desenho: o cabeçalho é o beginCombo, o popup é
    // do chamador, que submete um selectable por item.
    static const ig::StringView kComboItems[] = { ig::StringView("AAAA"), ig::StringView("BBBB"),
        ig::StringView("CCCC"), ig::StringView("DDDD"), ig::StringView("EEEE"),
        ig::StringView("FFFF"), ig::StringView("GGGG"), ig::StringView("HHHH"),
        ig::StringView("IIII"), ig::StringView("JJJJ"), ig::StringView("KKKK"),
        ig::StringView("LLLLLLL"), ig::StringView("MMMM"), ig::StringView("OOOOOOO") };
    const int comboCount = static_cast<int>(sizeof(kComboItems) / sizeof(kComboItems[0]));
    if (s.comboItem < 0 || s.comboItem >= comboCount) s.comboItem = 0;
    // O HeightRegular do ImGui, que é o que vem por omissão: 8 linhas, e a lista
    // rola por dentro.
    if (ui.beginCombo("combo 1", kComboItems[s.comboItem], 240.0f, 8, s.comboFlags))
    {
        for (int n = 0; n < comboCount; ++n)
        {
            if (ui.selectable(kComboItems[n], s.comboItem == n)) s.comboItem = n;
            item();
            // Como no demo: o item escolhido é o que a lista mostra ao abrir.
            if (s.comboItem == n) ui.setItemDefaultFocus();
        }
        ui.endCombo();
    }
    item();
    // O "combo 2 (w/ filter)" do demo: um campo de texto lá dentro a filtrar os
    // itens. É conteúdo livre - nada disto é do combo, é da aplicação.
    if (ui.beginCombo("combo 2 (w/ filter)", kComboItems[s.comboItem], 240.0f))
    {
        ui.inputText("##Filter", g_panel.comboFilter, 240.0f - 12.0f);
        item();
        for (int n = 0; n < comboCount; ++n)
        {
            if (!passesFilter(kComboItems[n], g_panel.comboFilter)) continue;
            if (ui.selectable(kComboItems[n], s.comboItem == n)) s.comboItem = n;
            item();
        }
        ui.endCombo();
    }
    item();
    ui.spacing(6.0f);
    ui.separatorText("One-liner variants");
    item();
    ui.comboBox("combo 3 (one-liner)", s.combo, ig::Span<const ig::StringView>(kItems5, 5));
    item();
    ui.comboBox("combo 4 (array)", s.combo, ig::Span<const ig::StringView>(kItems5, 5));
    item();
    ui.comboBox("combo 5 (function)", s.combo, ig::Span<const ig::StringView>(kItems5, 5));
    item();
    ui.separatorText("Flags");
    ui.comboBox("##no arrow", s.combo, ig::Span<const ig::StringView>(kItems5, 5), 120.0f,
            ComboFlags::NoArrowButton);
    ui.sameLine();
    ui.comboBox("##fit", s.combo, ig::Span<const ig::StringView>(kItems5, 5), 0.0f,
            ComboFlags::WidthFitPreview);
    ui.sameLine();
    ui.comboBox("##no preview", s.combo, ig::Span<const ig::StringView>(kItems5, 5), 120.0f,
            ComboFlags::NoPreview);
    item();
}

// ── Widgets: Data Types ──────────────────────────────────────────────────────
void sectionWidgetsDataTypes(ig::Context& ui, gallery::State& s)
{
    ui.separatorText("Drags");
    ui.dragInt("int", s.i1, 0, 10, 1);
    item();
    ui.dragFloat("float", s.f1, 0.0f, 1.0f, 0.01f);
    item();
    ui.dragFloat2("vec2", s.vec2[0], s.vec2[1], 0.0f, 1.0f, 0.01f);
    item();
    ui.dragFloat3("vec3", s.vec3[0], s.vec3[1], s.vec3[2], 0.0f, 1.0f, 0.01f);
    item();
    ui.dragFloat4("vec4", s.vec4[0], s.vec4[1], s.vec4[2], s.vec4[3], 0.0f, 1.0f, 0.01f);
    item();
    ui.separatorText("Sliders");
    ui.sliderInt("slider int", s.i1, 0, 10);
    item();
    ui.sliderFloat("slider float", s.f1, 0.0f, 1.0f);
    item();
    ui.separatorText("Inputs");
    ui.inputInt("input int", s.i1, 0.0f);
    item();
    ui.inputFloat("input float", s.f1, 0.0f, 3);
    item();
    ui.inputFloat2("input vec2", s.vec2[0], s.vec2[1], 0.0f, 3);
    item();
    ui.inputFloat3("input vec3", s.vec3[0], s.vec3[1], s.vec3[2], 0.0f, 3);
    item();
    ui.inputFloat4("input vec4", s.vec4[0], s.vec4[1], s.vec4[2], s.vec4[3], 0.0f, 3);
    item();
    // O que falta aqui nao sao os vetores (ha dragInt2/3/4, inputInt2/3/4,
    // sliderInt2/3/4): e o DragScalar/SliderScalar/InputScalar do demo, que e um
    // caminho so para os tipos todos (s8..u64, float, double) com o formato escrito
    // a mao, mais os sliders ao contrario e o SliderAngle.
    // Os *Scalar do demo: o mesmo caminho para os tipos que nao sao float nem int,
    // com o valor por ponteiro e o formato escrito a mao (o "%04X", o
    // "%.10f grams"). Os s8..u64 todos, como no demo.
    ui.separatorText("Scalar (os tipos do ImGuiDataType)");
    const int8_t s8Min = -128;
    const int8_t s8Max = 127;
    const uint8_t u8Min = 0u;
    const uint8_t u8Max = 255u;
    const int16_t s16Min = -32768;
    const int16_t s16Max = 32767;
    const uint16_t u16Min = 0u;
    const uint16_t u16Max = 65535u;
    const int32_t s32Min = -2147483648;
    const int32_t s32Max = 2147483647;
    const int32_t s32Zero = 0;
    const int32_t s32Fifty = 50;
    const uint32_t u32Min = 0u;
    const uint32_t u32Max = 4294967295u;
    const int64_t s64Min = -9223372036854775807ll;
    const int64_t s64Max = 9223372036854775807ll;
    const uint64_t u64Min = 0ull;
    const uint64_t u64Max = 18446744073709551615ull;
    const double f64Zero = 0.0;
    const double f64One = 1.0;
    // O "Clamp integers to 0..50" do demo: o mesmo valor com dois intervalos.
    ui.dragScalar("drag s8", ig::Context::ScalarType::S8, &s.scalarS8, 1.0f, &s8Min, &s8Max);
    item();
    ui.dragScalar("drag u8", ig::Context::ScalarType::U8, &s.scalarU8, 1.0f, &u8Min, &u8Max);
    item();
    ui.dragScalar("drag s16", ig::Context::ScalarType::S16, &s.scalarS16, 1.0f, &s16Min, &s16Max);
    item();
    ui.dragScalar("drag u16", ig::Context::ScalarType::U16, &s.scalarU16, 1.0f, &u16Min, &u16Max);
    item();
    ui.dragScalar("drag s32", ig::Context::ScalarType::S32, &s.scalarS32, 1.0f, &s32Min, &s32Max);
    item();
    ui.dragScalar("drag s32 hex", ig::Context::ScalarType::S32, &s.scalarS32, 1.0f, &s32Zero,
            &s32Fifty, "%04X");
    item();
    ui.dragScalar("drag u32", ig::Context::ScalarType::U32, &s.scalarU32, 1.0f, &u32Min, &u32Max);
    item();
    ui.dragScalar("drag s64", ig::Context::ScalarType::S64, &s.scalarS64, 1.0f, &s64Min, &s64Max);
    item();
    ui.dragScalar("drag u64", ig::Context::ScalarType::U64, &s.scalarU64, 1.0f, &u64Min, &u64Max);
    item();
    ui.dragScalar("drag double", ig::Context::ScalarType::Double, &s.scalarF64, 0.0005f, &f64Zero,
            nullptr, "%.10f grams");
    item();
    ui.separatorText("Sliders (scalar)");
    ui.sliderScalar("slider s32 low", ig::Context::ScalarType::S32, &s.scalarS32, &s32Zero,
            &s32Fifty, "%d");
    item();
    ui.sliderScalar("slider s32 hex", ig::Context::ScalarType::S32, &s.scalarS32, &s32Zero,
            &s32Fifty, "0x%04X");
    item();
    ui.sliderScalar("slider u8 full", ig::Context::ScalarType::U8, &s.scalarU8, &u8Min, &u8Max,
            "%u");
    item();
    ui.sliderScalar("slider u64 full", ig::Context::ScalarType::U64, &s.scalarU64, &u64Min, &u64Max,
            "%llu ms");
    item();
    ui.sliderScalar("slider double low", ig::Context::ScalarType::Double, &s.scalarF64, &f64Zero,
            &f64One, "%.10f");
    item();
    // O slider invertido (min>max) do demo: a pista anda ao contrario.
    ui.sliderScalar("slider s32 reverse", ig::Context::ScalarType::S32, &s.scalarS32, &s32Fifty,
            &s32Zero, "%d");
    item();
    // E o angulo, que e o unico widget que o iGUI tem a mais nesta seccao (o
    // SliderAngle do demo).
    ui.sliderAngle("slider angle", s.f1, -360.0f, 360.0f);
    item();
    ui.separatorText("Inputs (scalar)");
    ui.inputScalar("input s32 hex", ig::Context::ScalarType::S32, &s.scalarS32, "%04X");
    item();
    ui.inputScalar("input u64", ig::Context::ScalarType::U64, &s.scalarU64, "%llu");
    item();
    ui.inputScalar("input double", ig::Context::ScalarType::Double, &s.scalarF64, "%.10f grams");
    item();
    {
        const int32_t step = 1, fastStep = 100;
        ui.inputScalar("input s32 +/-", ig::Context::ScalarType::S32, &s.scalarS32, nullptr, 0.0f,
                ig::Context::InputTextFlags::None, &step, &fastStep);
    }
    item();
}

// ── Widgets: Disable Blocks ──────────────────────────────────────────────────
void sectionWidgetsDisableBlocks(ig::Context& ui, gallery::State& s)
{
    ui.beginDisabled();
    ui.checkbox("Checkbox inside a disable block", s.flag[0]);
    item();
    if (ui.button("Button inside a disable block")) s.f1 = 0.0f;
    item();
    ui.dragFloat("DragFloat inside a disable block", s.f1, 0.0f, 1.0f, 0.01f);
    item();
    // Um bloco dentro do outro: o interior so sai quando o de fora sai todo.
    ui.beginDisabled();
    ui.textDisabled(ig::StringView("TextDisabled inside the inner block"));
    item();
    ui.endDisabled();
    ui.textDisabled(ig::StringView("TextDisabled inside the outer block"));
    item();
    ui.endDisabled();
    ui.textDisabled(ig::StringView("TextDisabled after the block (volta ao normal)"));
    item();
}

// ── Widgets: Drag and Drop ───────────────────────────────────────────────────
void sectionWidgetsDragAndDrop(ig::Context& ui, gallery::State& s)
{
    (void) s;
    using Flags = ig::Context::DragDropFlags;
    static int names[6] = { 0, 1, 2, 3, 4, 5 };
    static int order[5] = { 0, 1, 2, 3, 4 };
    static const char* const kNames[6] = { "Bobby", "Beatrice", "Betty", "Brianna", "Barry", "Bernard" };
    static const char* const kRows[5] = { "Item One", "Item Two", "Item Three", "Item Four", "Item Five" };

    ui.separatorText("Drag and drop to copy/swap items");
    item();
    static bool swap = false;
    ui.checkbox("Swap", swap);
    item();
    {
        const ig::Vec2 at = ui.cursor();
        for (int i = 0; i < 6; ++i)
        {
            const ig::Rect cell(at.x + static_cast<float>(i % 3) * 98.0f, at.y + static_cast<float>(i / 3) * 28.0f, 92.0f, 24.0f);
            ui.drawRectFilled(cell, ig::Color(70u, 90u, 130u));
            ui.label(kNames[names[i]], ig::Vec2(cell.x + 6.0f, cell.y + 3.0f));
            if (ui.beginDragSource(static_cast<ig::WidgetId>(i + 1), 2u, static_cast<uint64_t>(i), ig::StringView(), cell) &&
                    ui.beginDragPreview())
            {
                ui.label(swap ? "Swap" : "Copy");
                ui.textColored(kNames[names[i]], ig::Color(150u, 190u, 255u));
                ui.endDragPreview();
            }
            ig::DragDropPayload payload;
            if (ui.acceptDragDropTarget(2u, cell, payload))
            {
                const int from = static_cast<int>(payload.data), was = names[i];
                names[i] = names[from];
                if (swap) names[from] = was;
            }
        }
        ui.dummy(3.0f * 98.0f, 2.0f * 28.0f);
    }
    item();

    ui.separatorText("Drag to reorder items (simple)");
    item();
    int from = -1, to = -1;
    {
        const ig::Vec2 at = ui.cursor();
        for (int row = 0; row < 5; ++row)
        {
            const ig::Rect rect(at.x, at.y + static_cast<float>(row) * 24.0f, 200.0f, 24.0f);
            ui.selectable(kRows[order[row]], false, rect);
            ui.beginDragSource(static_cast<ig::WidgetId>(order[row] + 11), 3u, static_cast<uint64_t>(order[row]),
                    ig::StringView(), rect, Flags::NoPreview);
            ig::DragDropPayload payload;
            if (ui.acceptDragDropTarget(3u, rect, payload, Flags::AcceptBeforeDelivery | Flags::NoHighlight) &&
                    static_cast<int>(payload.data) != order[row])
            {
                for (int i = 0; i < 5; ++i)
                    if (order[i] == static_cast<int>(payload.data)) from = i;
                to = row;
            }
        }
        ui.dummy(200.0f, 5.0f * 24.0f);
    }
    if (from >= 0)
    {
        const int moved = order[from];
        for (int i = from; i < to; ++i) order[i] = order[i + 1];
        for (int i = from; i > to; --i) order[i] = order[i - 1];
        order[to] = moved;
    }
    item();
}

// ── Widgets: Drag/Slider Flags ───────────────────────────────────────────────
void sectionWidgetsDragAndSliderFlags(ig::Context& ui, gallery::State& s)
{
    static unsigned tweaks = ig::Context::SliderFlags::SpeedTweaks;
    ui.checkboxFlags("SpeedTweaks (Alt lento, Shift rapido)", tweaks,
            ig::Context::SliderFlags::SpeedTweaks);
    item();
    // Os drags/sliders do demo, com os flags que o iGUI tem. No demo os flags sao
    // os mesmos para todos (estao nos checkboxes de cima); aqui cada linha mostra
    // um deles, que é o que se vê de qualquer maneira.
    ui.label("Underlying float value: 0.500");
    item();
    ui.dragFloat("DragFloat (0 -> 1)", s.f1, 0.0f, 1.0f, 0.005f, 0.0f, tweaks);
    item();
    ui.dragFloat("DragFloat (0 -> 1) WrapAround", s.f1, 0.0f, 1.0f, 0.005f, 0.0f,
            ig::Context::SliderFlags::WrapAround);
    item();
    ui.dragInt("DragInt (0 -> 100)", s.i2, 0, 100, 1);
    item();
    ui.sliderFloat("SliderFloat (0 -> 1)", s.f1, 0.0f, 1.0f, 0.0f, tweaks);
    item();
    ui.sliderFloat("SliderFloat (0.001 -> 100) Logarithmic", s.f1, 0.001f, 100.0f, 0.0f,
            ig::Context::SliderFlags::Logarithmic);
    item();
    ui.sliderFloat("SliderFloat (0 -> 1) NoInput", s.f1, 0.0f, 1.0f, 0.0f,
            ig::Context::SliderFlags::NoInput);
    item();
    ui.sliderInt("SliderInt (0 -> 100)", s.i2, 0, 100);
    item();
}

// ── Widgets: Fonts ───────────────────────────────────────────────────────────
void sectionWidgetsFonts(ig::Context& ui, gallery::State& s)
{
    (void) s;
    ui.checkbox("Font atlas inspector", g_panel.showFontInspector);
    item();

    // O ShowFontSelector: escolhe a face de que o painel inteiro é desenhado (o
    // io.FontDefault do ImGui), a partir do frame seguinte.
    int selected = 0;
    for (int i = 0; i < gDemoFontCount; ++i)
        if (gDemoFonts[i].id == gFontDefault) selected = i;
    ig::StringView names[kMaxDemoFonts];
    for (int i = 0; i < gDemoFontCount; ++i) names[i] = ig::StringView(gDemoFonts[i].name);
    if (gDemoFontCount > 0 &&
            ui.comboBox("Font", selected, ig::Span<const ig::StringView>(names, gDemoFontCount)))
    {
        gFontDefault = gDemoFonts[selected].id;
    }
    item();

    // The library's own selector: faces by number and baked size.
    if (ui.fontSelector("fontSelector"))
    {
        // It set the base face, under the one the panel pushed.
        const bool pushed = gFontDefault != ui.theme().font;
        if (pushed) ui.popFont();
        gFontDefault = ui.theme().font;
        if (pushed) ui.pushFont(gFontDefault);
    }
    item();

    // O FontSizeBase do demo: um tamanho para o texto todo, sem tocar no tema.
    // Aqui é o pushStyleVar do fontSize, que o atlas desenha escalado.
    float size = g_fontSize;
    if (ui.dragFloat("Font size", size, 5.0f, 100.0f, 0.2f)) g_fontSize = size;
    ui.sameLine();
    {
        char out[32];
        snprintf(out, sizeof(out), " (out %.0f px)", size);
        ui.label(out);
    }
    item();
    ui.bulletText("a escala e da face, nao do atlas: um tamanho grande sai maior e mais "
                  "desfocado do que a mesma face cozida nesse tamanho");
    item();

    // A Face do painel num tamanho pedido (é o que a escala do fontSize faz).
    ui.pushStyleVar(&ig::Theme::fontSize, size);
    ui.label("Typography sample at the requested size");
    item();
    ui.popStyleVar();
    ui.pushStyleVar(&ig::Theme::fontSize, gallery::kFontSize);
    ui.label("Typography sample at the panel size");
    item();
    ui.popStyleVar();

    ui.separatorText("Font List");
    for (int i = 0; i < gDemoFontCount; ++i)
    {
        const DemoFont& face = gDemoFonts[i];
        char line[96];
        snprintf(line, sizeof(line), "%s - size %.0f px", face.name, face.size);
        ui.label(line);
        item();
        // A amostra sai na face e no tamanho em que ela foi cozida (o pushFont leva
        // o tamanho de fabrico da face): a 1:1, sem reescalonamento.
        ui.pushFont(face.id);
        ui.label("The quick brown fox jumps over the lazy dog 0123456789");
        item();
        const float lineHeight = face.size > 0.0f ? face.size : gallery::kFontSize;
        const float extra = lineHeight - ui.theme().widgetHeight;
        if (extra > 0.0f)
        {
            // O item do layout é da altura do tema, não da fonte em vigor: o que a
            // face tiver a mais tem de ser pedido, senão a linha seguinte passa-lhe
            // por cima.
            ui.dummy(0.0f, extra);
        }
        ui.popFont();
    }
    if (gDemoFontCount > 0)
    {
        char line[64];
        snprintf(line, sizeof(line), "atlas %ux%u, %d face(s)", g_atlasWidth, g_atlasHeight,
                gDemoFontCount);
        ui.label(line);
        item();
    }
}

// ── Widgets: Images ──────────────────────────────────────────────────────────
void sectionWidgetsImages(ig::Context& ui, gallery::State& s)
{
    (void) s;
    // A textura é a do atlas de fontes, como no demo.
    if (gAtlasTexture.value != 0u)
    {
        const ig::Vec2 zero(0.0f, 0.0f);
        const ig::Vec2 corner(0.12f, 0.12f);
        const ig::Color white(255u, 255u, 255u);
        ui.image(gAtlasTexture, 240.0f, 120.0f, zero, corner);
        item();
        ui.image(gAtlasTexture, 240.0f, 120.0f, zero, corner, ig::Color(255u, 200u, 90u),
                ig::Color(40u, 60u, 90u));
        item();
        ui.imageButton("##atlas", gAtlasTexture, 64.0f, 32.0f, zero, corner, white);
        item();
    }
    {
        const ig::Vec2 cursor = ui.cursor();
        ui.drawRectFilled(ig::Rect(cursor.x, cursor.y, 100.0f, 100.0f), ig::Color(60u, 64u, 72u));
        ui.drawRect(ig::Rect(cursor.x, cursor.y, 100.0f, 100.0f), ig::Color(120u, 120u, 140u));
        ui.dummy(100.0f, 100.0f);
    }
    item();
}

// ── Widgets: List Boxes ──────────────────────────────────────────────────────
void sectionWidgetsListBoxes(ig::Context& ui, gallery::State& s)
{
    ui.listBox("ListBox", s.listBox, ig::Span<const ig::StringView>(kItems5, 5), 0.0f, 4);
    item();
    ui.listBox("ListBox multi", ig::Span<bool>(s.multiSelected, 5),
            ig::Span<const ig::StringView>(kItems5, 5), 0.0f, 4);
    item();
}

// ── Widgets: Multi-component ─────────────────────────────────────────────────
void sectionWidgetsMultiComponents(ig::Context& ui, gallery::State& s)
{
    ui.separatorText("2-wide");
    ui.sliderFloat("float2", s.vec2[0], 0.0f, 1.0f);
    ui.sameLine();
    ui.sliderFloat("float2b", s.vec2[1], 0.0f, 1.0f); // o iGUI desenha sempre o rotulo
    item();
    ui.dragFloat2("drag float2", s.vec2[0], s.vec2[1], 0.0f, 1.0f, 0.01f);
    item();
    ui.inputFloat2("input float2", s.vec2[0], s.vec2[1], 0.0f, 3);
    item();
    ui.separatorText("3-wide");
    ui.sliderFloat("float3 x", s.vec3[0], 0.0f, 1.0f);
    item();
    ui.dragFloat3("drag float3", s.vec3[0], s.vec3[1], s.vec3[2], 0.0f, 1.0f, 0.01f);
    item();
    ui.inputFloat3("input float3", s.vec3[0], s.vec3[1], s.vec3[2], 0.0f, 3);
    item();
    ui.separatorText("4-wide");
    ui.dragFloat4("drag float4", s.vec4[0], s.vec4[1], s.vec4[2], s.vec4[3], 0.0f, 1.0f, 0.01f);
    item();
    ui.inputFloat4("input float4", s.vec4[0], s.vec4[1], s.vec4[2], s.vec4[3], 0.0f, 3);
    item();
    ui.separatorText("Ranges");
    ui.dragFloatRange2("range float", s.rangeMin, s.rangeMax, 0.0f, 1.0f);
    item();
    ui.dragIntRange2("range int", s.rangeInt[0], s.rangeInt[1], 0, 1000, 5);
    item();
}

// ── Widgets: Plotting ────────────────────────────────────────────────────────
void sectionWidgetsPlotting(ig::Context& ui, gallery::State& s)
{
    ui.checkbox("Animate", s.plotAnimate);
    item();

    // As duas primeiras series do demo: 7 amostras fixas, uma com escala
    // automatica e outra com escala 0..1.
    ui.plotLines("Frame Times", s.plotFrames, 7);
    item();
    ui.plotHistogram("Histogram", s.plotFrames, 7, 0.0f, 80.0f, 0, ig::StringView(), 0.0f, 1.0f);
    item();

    // Serie continua num anel de 32 amostras: o offset diz qual e a mais antiga,
    // e a legenda mostra a media como no demo.
    if (s.plotAnimate)
    {
        s.plotLines[s.plotOffset] = cosf(s.plotPhase);
        s.plotOffset = (s.plotOffset + 1) % 32;
        s.plotPhase += 0.10f * static_cast<float>(s.plotOffset);
    }
    {
        float average = 0.0f;
        for (int i = 0; i < 32; ++i) average += s.plotLines[i];
        char overlay[32];
        snprintf(overlay, sizeof(overlay), "avg %f", static_cast<double>(average / 32.0f));
        ui.plotLines("Lines", s.plotLines, 32, 0.0f, 80.0f, s.plotOffset, ig::StringView(overlay),
                -1.0f, 1.0f);
        item();
    }

    ui.separatorText("Functions");
    ui.comboBox("func", s.plotFunc, ig::Span<const ig::StringView>(kPlotFunctions, 2));
    item();
    ui.sliderInt("Sample count", s.plotCount, 1, 400);
    item();
    // Sin e Saw gerados por indice, como as duas funcoes do demo.
    {
        const int count = s.plotCount < 1 ? 1 : (s.plotCount > 400 ? 400 : s.plotCount);
        for (int i = 0; i < count; ++i)
            s.plotFuncValues[i] = s.plotFunc == 0
                                          ? static_cast<float>(sinf(static_cast<float>(i) * 0.1f))
                                          : ((i & 1) ? 1.0f : -1.0f);
        ui.plotLines("Sin/Saw lines", s.plotFuncValues, count, 0.0f, 80.0f, 0, ig::StringView(),
                -1.0f, 1.0f);
        item();
        ui.plotHistogram("Sin/Saw histogram", s.plotFuncValues, count, 0.0f, 80.0f, 0,
                ig::StringView(), -1.0f, 1.0f);
        item();
    }
}

// ── Widgets: Progress Bars ───────────────────────────────────────────────────
void sectionWidgetsProgressBars(ig::Context& ui, gallery::State& s)
{
    // O demo anima a barra entre -0.1 e 1.1 para mostrar o clamp das pontas.
    s.progress += s.progressDirection * 0.4f * g_panel.deltaSeconds;
    if (s.progress >= 1.1f)
    {
        s.progress = 1.1f;
        s.progressDirection = -1.0f;
    }
    if (s.progress <= -0.1f)
    {
        s.progress = -0.1f;
        s.progressDirection = 1.0f;
    }

    ui.progressBar(s.progress, 1.0f);
    item();
    {
        const float saturated = s.progress < 0.0f ? 0.0f : (s.progress > 1.0f ? 1.0f : s.progress);
        char buffer[32];
        snprintf(buffer, sizeof(buffer), "%d/1753", static_cast<int>(saturated * 1753.0f));
        ui.progressBar(s.progress, 1.0f, 0.0f, ig::StringView(buffer));
        item();
    }
    // value < 0 e a barra indeterminada: a faixa anda com o tempo do contexto.
    ui.progressBar(-1.0f, 1.0f, 0.0f, ig::StringView("Searching.."));
    item();
    ui.sliderFloat("progress", s.progress, -0.1f, 1.1f);
    item();
}

// ── Widgets: Querying statuses ───────────────────────────────────────────────
// A secção do demo que responde a "o que se passou com o último item": submete
// um item do tipo escolhido e pergunta-lhe logo a seguir pelo estado. O demo
// faz isto com um BulletText só, para não submeter nada entre as consultas e o
// texto; aqui é a mesma ordem (tirar tudo para variáveis e só depois escrever).
void sectionWidgetsQueryingStatuses(ig::Context& ui, gallery::State& s)
{
    static const ig::StringView kItemNames[] = { ig::StringView("Text"), ig::StringView("Button"),
        ig::StringView("Checkbox"), ig::StringView("SliderFloat"), ig::StringView("InputText"),
        ig::StringView("InputTextMultiline"), ig::StringView("Selectable"),
        ig::StringView("TreeNode"), ig::StringView("Combo"), ig::StringView("ListBox") };
    static const ig::StringView kComboItems[] = { ig::StringView("Apple"), ig::StringView("Banana"),
        ig::StringView("Cherry"), ig::StringView("Kiwi") };
    ui.comboBox("Item Type", s.queryType, ig::Span<const ig::StringView>(kItemNames, 10), 240.0f);
    item();
    ui.sameLine();
    ui.checkbox("Item Disabled", s.queryDisabled);
    item();

    // Submete o item escolhido.
    bool ret = false;
    if (s.queryDisabled) ui.beginDisabled();
    switch (s.queryType)
    {
        case 0:
            ui.label("ITEM: Text");
            break;
        case 1:
            ret = ui.button("ITEM: Button");
            break;
        case 2:
            ret = ui.checkbox("ITEM: Checkbox", s.queryBool);
            break;
        case 3:
            ret = ui.sliderFloat("ITEM: SliderFloat", s.queryFloat, 0.0f, 1.0f, 240.0f);
            break;
        case 4:
            ret = ui.inputText("ITEM: InputText", g_panel.queryText);
            break;
        case 5:
            ret = ui.inputTextMultiline("ITEM: InputTextMultiline", g_panel.queryText, 0.0f, 60.0f);
            break;
        case 6:
            ret = ui.selectable("ITEM: Selectable", s.queryBool, 240.0f);
            break;
        case 7:
            ret = ui.treeNode("ITEM: TreeNode", s.queryTreeOpen, 240.0f);
            if (ret) ui.label("child");
            break;
        case 8:
            ret = ui.comboBox("ITEM: Combo", s.queryCombo,
                    ig::Span<const ig::StringView>(kComboItems, 4), 240.0f);
            break;
        default:
            ret = ui.listBox("ITEM: ListBox", s.queryCombo,
                    ig::Span<const ig::StringView>(kComboItems, 4), 240.0f, 4);
            break;
    }
    if (s.queryDisabled) ui.endDisabled();
    item();

    const bool itemHovered = ui.isItemHovered();
    const bool itemActive = ui.isItemActive();
    const bool itemClicked = ui.isItemClicked();
    const bool itemEdited = ui.isItemEdited();
    const bool itemFocused = ui.isItemFocused();
    const bool itemDisabledNow = ui.isItemDisabled();
    const bool itemVisible = ui.isItemVisible();
    const bool itemActivated = ui.isItemActivated();
    const bool itemDeactivated = ui.isItemDeactivated();
    const bool itemAfterEdit = ui.isItemDeactivatedAfterEdit();
    const bool itemToggled = ui.isItemToggledOpen();
    const ig::Rect itemRect = ui.itemRect();
    char report[512];
    snprintf(report, sizeof(report),
            "Return value = %d\nIsItemHovered() = %d\nIsItemActive() = %d\n"
            "IsItemEdited() = %d\nIsItemClicked() = %d\nIsItemFocused() = %d\n"
            "IsItemDisabled() = %d\nGetItemRectMin() = (%.1f, %.1f)\n"
            "GetItemRectSize() = (%.1f, %.1f)\nIsItemVisible() = %d\nIsItemActivated() = %d\n"
            "IsItemDeactivated() = %d\nIsItemDeactivatedAfterEdit() = %d\n"
            "IsItemToggledOpen() = %d",
            ret ? 1 : 0, itemHovered ? 1 : 0, itemActive ? 1 : 0, itemEdited ? 1 : 0,
            itemClicked ? 1 : 0, itemFocused ? 1 : 0, itemDisabledNow ? 1 : 0,
            static_cast<double>(itemRect.x), static_cast<double>(itemRect.y),
            static_cast<double>(itemRect.width), static_cast<double>(itemRect.height),
            itemVisible ? 1 : 0, itemActivated ? 1 : 0, itemDeactivated ? 1 : 0,
            itemAfterEdit ? 1 : 0, itemToggled ? 1 : 0);
    ui.bulletText(ig::StringView(report));
    item();

    // O estado da janela (o demo mostra-os na linha de baixo): as consultas são as
    // do iGUI, e respondem pela janela que está a ser submetida - esta.
    snprintf(report, sizeof(report),
            "Window focused = %d\nWindow hovered = %d\nWindow appearing = %d\n"
            "Window collapsed = %d",
            ui.isWindowFocused() ? 1 : 0, ui.isWindowHovered() ? 1 : 0,
            ui.isWindowAppearing() ? 1 : 0, ui.isWindowCollapsed() ? 1 : 0);
    ui.bulletText(ig::StringView(report));
    item();
}

// ── Widgets: Selectables ─────────────────────────────────────────────────────
void sectionWidgetsSelectables(ig::Context& ui, gallery::State& s)
{
    for (int i = 0; i < 3; ++i)
    {
        if (ui.selectable(kItems5[i], s.combo == i, 180.0f)) s.combo = i;
        item();
    }
    // O duplo clique num item (é o AllowDoubleClick do demo): a linha cai num
    // editor de texto, que é o que um duplo clique numa lista faz.
    ui.separatorText("Duplo clique para mudar o nome");
    static ig::String renameText("item");
    static bool renaming = false;
    if (renaming)
    {
        if (ui.inputText("##rename", renameText)) item();
        if (ui.isItemDeactivatedAfterEdit() || ui.isKeyPressed(ig::KeyCode::Enter))
            renaming = false;
        item();
    }
    else
    {
        if (ui.selectable(renameText, false, 180.0f)) item();
        if (ui.isItemDoubleClicked()) renaming = true;
    }
    ui.label("Selection state:");
    ui.sameLine();
    if (s.combo == 0) ui.label("AAAA");
    else if (s.combo == 1)
        ui.label("BBBB");
    else
        ui.label("CCCC");
    item();
}

// ── Widgets: Selection & Multi-Select ────────────────────────────────────────
void objectName(char (&out)[32], int id)
{
    snprintf(out, sizeof(out), "Object %03d", id);
}

// Delete removes the selected items and puts the focus on the one that takes their place.
void deletionList(ig::Context& ui, ct::Vector<int>& items, ig::SelectionStorage& selection,
        unsigned flags, float tileWidth)
{
    const int count = static_cast<int>(items.size());
    const auto idAt = [&](int index) { return items[static_cast<size_t>(index)]; };
    static int focused = -1;
    static int focusId = -1;
    ui.beginMultiSelect("items", count, flags);
    const float spacing = ui.theme().itemSpacing;
    int columns = tileWidth > 0.0f
            ? static_cast<int>((ui.availableWidth() + spacing) / (tileWidth + spacing))
            : 1;
    if (columns < 1) columns = 1;
    for (int i = 0; i < count; ++i)
    {
        const int id = idAt(i);
        char name[32];
        objectName(name, id);
        if (i % columns != 0) ui.sameLine();
        ui.pushId(static_cast<uint64_t>(id));
        if (id == focusId)
        {
            ui.setKeyboardFocusHere();
            focusId = -1;
        }
        ui.selectable(name, selection.contains(static_cast<uint64_t>(id)), tileWidth);
        if (ui.isItemFocused()) focused = i;
        ui.popId();
    }
    ui.endMultiSelect();
    selection.apply(ui.multiSelectRequests(), count, idAt);

    if (selection.empty() || !ui.shortcut(ig::KeyCode::Delete, false)) return;
    const int next = selection.focusAfterDeletion(count, focused, idAt);
    const bool wasSelected = focused >= 0 && focused < count &&
            selection.contains(static_cast<uint64_t>(idAt(focused)));
    focusId = next >= 0 ? idAt(next) : -1;
    size_t kept = 0u;
    for (int i = 0; i < count; ++i)
        if (!selection.contains(static_cast<uint64_t>(idAt(i))))
            items[kept++] = items[static_cast<size_t>(i)];
    items.resize(kept);
    selection.clear();
    if (wasSelected && focusId >= 0) selection.set(static_cast<uint64_t>(focusId), true);
}

void deletionExample(ig::Context& ui)
{
    static ct::Vector<int> items;
    static ig::SelectionStorage selection;
    static int nextId = 0;
    if (nextId == 0)
        while (nextId < 20) items.push_back(nextId++);
    if (ui.button("Add 5 items"))
        for (int i = 0; i < 5; ++i) items.push_back(nextId++);
    ui.label("Delete apaga os escolhidos.");
    if (ui.beginChild("basket", 180.0f))
        deletionList(ui, items, selection,
                ig::Context::MultiSelectFlags::ClearOnEscape |
                        ig::Context::MultiSelectFlags::BoxSelect,
                0.0f);
    ui.endChild();
}

// The ids still sorted, one insertion at a time.
void insertSorted(ct::Vector<int>& items, int id)
{
    items.push_back(id);
    for (size_t i = items.size() - 1u; i > 0u && items[i - 1u] > items[i]; --i)
    {
        const int other = items[i - 1u];
        items[i - 1u] = items[i];
        items[i] = other;
    }
}

const ig::WidgetId kDualDrag = 0x4455414cu;
const ig::WidgetId kAssetDrag = 0x41535345u;

void dualListExample(ig::Context& ui)
{
    static ct::Vector<int> lists[2];
    static ig::SelectionStorage selections[2];
    static bool filled = false;
    if (!filled)
        for (int i = 0; i < 10; ++i) lists[0].push_back(i);
    filled = true;

    // The selected ones, all, or one that is not selected.
    const auto move = [&](int from, bool all, int single)
    {
        ct::Vector<int>& source = lists[from];
        size_t kept = 0u;
        for (size_t i = 0u; i < source.size(); ++i)
        {
            const int id = source[i];
            const bool goes = single >= 0 ? id == single
                                          : all || selections[from].contains(
                                                           static_cast<uint64_t>(id));
            if (goes) insertSorted(lists[1 - from], id);
            else
                source[kept++] = id;
        }
        source.resize(kept);
        if (single < 0) selections[from].clear();
        else
            selections[from].set(static_cast<uint64_t>(single), false);
    };

    int moveFrom = -1;
    int moveOne = -1;
    ui.label("Duplo clique ou arrastar passa de uma lista para a outra.");
    const float width = (ui.availableWidth() - ui.theme().itemSpacing) * 0.5f;
    for (int side = 0; side < 2; ++side)
    {
        if (side == 1) ui.sameLine();
        ct::Vector<int>& items = lists[side];
        const ig::Vec2 at = ui.cursor();
        if (ui.beginChild(side == 0 ? "available" : "basket", 180.0f, true, width))
        {
            const int count = static_cast<int>(items.size());
            const auto idAt = [&](int index) { return items[static_cast<size_t>(index)]; };
            ui.beginMultiSelect("items", count);
            for (int i = 0; i < count; ++i)
            {
                char name[32];
                objectName(name, idAt(i));
                const bool chosen = selections[side].contains(static_cast<uint64_t>(idAt(i)));
                const ig::Vec2 row = ui.cursor();
                const ig::Rect rect(row.x, row.y, ui.availableWidth(), ui.theme().widgetHeight);
                ui.selectable(name, chosen);
                if (ui.isItemDoubleClicked())
                {
                    moveFrom = side;
                    moveOne = idAt(i);
                }
                ui.beginDragSource(static_cast<ig::WidgetId>(idAt(i) + 1), kDualDrag,
                        static_cast<uint64_t>(side * 1000 + idAt(i)),
                        chosen && selections[side].size() > 1u ? "Selection" : name, rect);
            }
            ui.endMultiSelect();
            selections[side].apply(ui.multiSelectRequests(), count, idAt);
        }
        ui.endChild();
        const ig::DragDropPayload* dragged = ui.dragDropPayload();
        ig::DragDropPayload payload;
        if (dragged && dragged->type == kDualDrag && static_cast<int>(dragged->data) / 1000 != side &&
                ui.acceptDragDropTarget(kDualDrag, ig::Rect(at.x, at.y, width, 180.0f), payload))
        {
            moveFrom = 1 - side;
            const int id = static_cast<int>(payload.data) % 1000;
            moveOne = selections[moveFrom].contains(static_cast<uint64_t>(id)) ? -1 : id;
        }
    }
    if (moveFrom >= 0) move(moveFrom, false, moveOne);

    if (ui.button(">>")) move(0, true, -1);
    ui.sameLine();
    if (ui.button(">")) move(0, false, -1);
    ui.sameLine();
    if (ui.button("<")) move(1, false, -1);
    ui.sameLine();
    if (ui.button("<<")) move(1, true, -1);
}

void clipperExample(ig::Context& ui)
{
    static ig::SelectionStorage selection;
    const int count = 10000;
    char line[48];
    snprintf(line, sizeof(line), "Selection: %d/%d", static_cast<int>(selection.size()), count);
    ui.label(line);
    int first = 0;
    int last = 0;
    if (!ui.beginVirtualList("clipped", count, ui.theme().widgetHeight, 180.0f, first, last)) return;
    ui.beginMultiSelect("items", count,
            ig::Context::MultiSelectFlags::ClearOnEscape | ig::Context::MultiSelectFlags::BoxSelect);
    for (int i = first; i < last; ++i)
    {
        snprintf(line, sizeof(line), "Object %05d", i);
        ig::Rect rect = ui.virtualListItemRect(i);
        // The rest of the row is where a box starts.
        rect.width *= 0.6f;
        ui.selectable(line, selection.contains(static_cast<uint64_t>(i)), rect);
    }
    ui.endMultiSelect();
    ui.endVirtualList();
    selection.apply(ui.multiSelectRequests(), count);
}

void tableExample(ig::Context& ui)
{
    static ig::SelectionStorage selection;
    static const char* const kinds[] = {"mesh", "texture", "sound"};
    const int count = 8;
    ui.beginMultiSelect("rows", count, ig::Context::MultiSelectFlags::ClearOnEscape);
    ig::TableStyle style;
    style.borders = true;
    if (ui.beginTable("table", 3, style))
    {
        ui.tableNextColumn();
        ui.tableHeader("Object");
        ui.tableNextColumn();
        ui.tableHeader("Kind");
        ui.tableNextColumn();
        ui.tableHeader("Size");
        for (int i = 0; i < count; ++i)
        {
            char text[32];
            objectName(text, i);
            ui.tableNextColumn();
            ui.selectable(text, selection.contains(static_cast<uint64_t>(i)),
                    ig::Context::SelectableFlags::SpanColumns, 0.0f);
            ui.tableNextColumn();
            ui.alignTextToFramePadding();
            ui.label(kinds[i % 3]);
            ui.tableNextColumn();
            snprintf(text, sizeof(text), "%d KB", 12 + i * 37);
            ui.alignTextToFramePadding();
            ui.label(text);
        }
        ui.endTable();
    }
    ui.endMultiSelect();
    selection.apply(ui.multiSelectRequests(), count);
}

void checkboxesExample(ig::Context& ui)
{
    static bool checked[12] = {};
    ui.label("O Shift marca o alcance e o arrastar marca em caixa.");
    if (ui.beginChild("checks", 200.0f))
    {
        ui.beginMultiSelect(ig::Span<bool>(checked, 12),
                ig::Context::MultiSelectFlags::ClearOnEscape |
                        ig::Context::MultiSelectFlags::BoxSelect |
                        ig::Context::MultiSelectFlags::NoAutoSelect);
        for (int i = 0; i < 12; ++i)
        {
            char name[32];
            snprintf(name, sizeof(name), "          Object %03d", i);
            const ig::Vec2 at = ui.cursor();
            ui.pushId(static_cast<uint64_t>(i));
            ui.selectable(name, checked[i], ig::Context::SelectableFlags::AllowOverlap, 200.0f);
            const float side = ui.theme().widgetHeight;
            ui.checkbox("##check", checked[i], ig::Rect(at.x + 4.0f, at.y, side, side));
            ui.popId();
        }
        ui.endMultiSelect();
    }
    ui.endChild();
}

// Three groups of four leaves. The index of a row in the whole tree is its id, so a
// closed group keeps its indices and a range over it takes the rows it hides.
void treesExample(ig::Context& ui)
{
    static ig::SelectionStorage selection;
    static bool expanded[3] = {true, true, false};
    const int count = 15;
    ui.beginMultiSelect("tree", count, ig::Context::MultiSelectFlags::ClearOnEscape);
    for (int group = 0; group < 3; ++group)
    {
        const int parent = group * 5;
        char name[32];
        ui.pushId(static_cast<uint64_t>(group));
        if (ui.arrowButton("##open",
                    expanded[group] ? ig::ArrowDirection::Down : ig::ArrowDirection::Right))
            expanded[group] = !expanded[group];
        ui.sameLine();
        snprintf(name, sizeof(name), "Group %d", group);
        ui.setNextSelectionIndex(parent);
        ui.selectable(name, selection.contains(static_cast<uint64_t>(parent)), 200.0f);
        if (expanded[group])
        {
            ui.indent(40.0f);
            for (int leaf = 1; leaf < 5; ++leaf)
            {
                snprintf(name, sizeof(name), "Leaf %d.%d", group, leaf);
                ui.setNextSelectionIndex(parent + leaf);
                ui.selectable(name, selection.contains(static_cast<uint64_t>(parent + leaf)),
                        200.0f);
            }
            ui.unindent(40.0f);
        }
        ui.popId();
    }
    ui.endMultiSelect();
    selection.apply(ui.multiSelectRequests(), count);
}

void advancedExample(ig::Context& ui)
{
    typedef ig::Context::MultiSelectFlags Flags;
    static const struct
    {
        const char* name;
        unsigned flag;
    } kFlags[] = {{"SingleSelect", Flags::SingleSelect}, {"NoSelectAll", Flags::NoSelectAll},
            {"NoRangeSelect", Flags::NoRangeSelect}, {"ClearOnEscape", Flags::ClearOnEscape},
            {"BoxSelect", Flags::BoxSelect}, {"NoAutoSelect", Flags::NoAutoSelect}};
    static unsigned flags = Flags::ClearOnEscape | Flags::BoxSelect;
    static ct::Vector<int> items;
    static ig::SelectionStorage selection;
    static bool filled = false;
    if (!filled)
        for (int i = 0; i < 40; ++i) items.push_back(i);
    filled = true;
    for (int i = 0; i < 6; ++i)
    {
        if (i % 3 != 0) ui.sameLine();
        ui.checkboxFlags(kFlags[i].name, flags, kFlags[i].flag);
    }
    char line[48];
    snprintf(line, sizeof(line), "Selection: %d/%d", static_cast<int>(selection.size()),
            static_cast<int>(items.size()));
    ui.label(line);
    if (ui.beginChild("advanced", 180.0f)) deletionList(ui, items, selection, flags, 150.0f);
    ui.endChild();
}

void scopesExample(ig::Context& ui)
{
    static ig::SelectionStorage selections[3];
    for (int scope = 0; scope < 3; ++scope)
    {
        ui.pushId(static_cast<uint64_t>(scope));
        ui.separatorText("Selection scope");
        ui.beginMultiSelect("items", 4, ig::Context::MultiSelectFlags::ClearOnEscape);
        for (int i = 0; i < 4; ++i)
        {
            char name[32];
            objectName(name, i);
            ui.selectable(name, selections[scope].contains(static_cast<uint64_t>(i)));
        }
        ui.endMultiSelect();
        selections[scope].apply(ui.multiSelectRequests(), 4);
        ui.popId();
    }
}

struct Asset
{
    int id;
    int kind;
};

int g_assetSort = 0;
int compareAssets(const void* a, const void* b)
{
    const Asset& x = *static_cast<const Asset*>(a);
    const Asset& y = *static_cast<const Asset*>(b);
    if (g_assetSort == 1 && x.kind != y.kind) return x.kind - y.kind;
    return g_assetSort == 2 ? y.id - x.id : x.id - y.id;
}

void assetsExample(ig::Context& ui)
{
    static const ig::StringView kSorts[] = {"By id", "By kind", "Newest first"};
    static const char* const kKinds[] = {"mesh", "image", "sound"};
    static const ig::Color kColors[] = {ig::Color(90u, 140u, 210u), ig::Color(110u, 180u, 110u),
            ig::Color(210u, 150u, 80u)};
    static ct::Vector<Asset> assets;
    static ig::SelectionStorage selection;
    static float size = 72.0f;
    static bool filled = false;
    if (!filled)
        for (int i = 0; i < 1000; ++i)
        {
            Asset asset;
            asset.id = i;
            asset.kind = (i * 7 + i / 5) % 3;
            assets.push_back(asset);
        }
    filled = true;

    ui.sliderFloat("Icon size", size, 40.0f, 140.0f);
    if (ui.comboBox("Sort", g_assetSort, ig::Span<const ig::StringView>(kSorts, 3), 220.0f) &&
            !assets.empty())
        qsort(assets.data(), assets.size(), sizeof(Asset), compareAssets);
    char line[64];
    snprintf(line, sizeof(line), "%d de %d escolhidos; o Delete apaga",
            static_cast<int>(selection.size()), static_cast<int>(assets.size()));
    ui.label(line);

    const int count = static_cast<int>(assets.size());
    const float gapSize = 8.0f;
    int columns = static_cast<int>((ui.availableWidth() - 24.0f) / (size + gapSize));
    if (columns < 1) columns = 1;
    const auto idAt = [&](int index) { return assets[static_cast<size_t>(index)].id; };
    int first = 0;
    int last = 0;
    if (ui.beginVirtualList("assets", (count + columns - 1) / columns, size + gapSize, 260.0f, first,
                last))
    {
        ui.beginMultiSelect("items", count,
                ig::Context::MultiSelectFlags::ClearOnEscape |
                        ig::Context::MultiSelectFlags::BoxSelect);
        for (int index = first * columns; index < last * columns && index < count; ++index)
        {
            const Asset& asset = assets[static_cast<size_t>(index)];
            const ig::Rect row = ui.virtualListItemRect(index / columns);
            const ig::Rect tile(row.x + gapSize + static_cast<float>(index % columns) * (size + gapSize),
                    row.y + gapSize * 0.5f, size, size);
            const bool chosen = selection.contains(static_cast<uint64_t>(asset.id));
            ui.pushId(static_cast<uint64_t>(asset.id));
            ui.setNextSelectionIndex(index);
            ui.selectable("##asset", chosen, tile);
            char name[32];
            snprintf(name, sizeof(name), "%s %d", kKinds[asset.kind], asset.id);
            const bool several = chosen && selection.size() > 1u;
            snprintf(line, sizeof(line), "%d assets", static_cast<int>(selection.size()));
            ui.beginDragSource(static_cast<ig::WidgetId>(asset.id + 1), kAssetDrag,
                    static_cast<uint64_t>(asset.id), several ? line : name, tile);
            const float icon = size - 34.0f;
            ui.drawRectFilledRounded(ig::Rect(tile.x + 17.0f, tile.y + 6.0f, icon, icon), 4.0f,
                    kColors[asset.kind]);
            if (size >= 64.0f)
                ui.drawText(name, ig::Vec2(tile.x + (size - ui.textWidth(name)) * 0.5f,
                                          tile.y + size - 22.0f),
                        ui.theme().labelText);
            ui.popId();
        }
        ui.endMultiSelect();
        ui.endVirtualList();
        selection.apply(ui.multiSelectRequests(), count, idAt);
    }

    static int dropped = 0;
    const ig::Vec2 at = ui.cursor();
    const ig::Rect zone(at.x, at.y, 260.0f, 32.0f);
    ui.drawRect(zone, ui.theme().focusColor);
    snprintf(line, sizeof(line), "Largar aqui (%d recebidos)", dropped);
    ui.drawText(line, ig::Vec2(zone.x + 8.0f, zone.y + 8.0f), ui.theme().labelText);
    ig::DragDropPayload payload;
    if (ui.acceptDragDropTarget(kAssetDrag, zone, payload))
        dropped += selection.contains(payload.data) ? static_cast<int>(selection.size()) : 1;
    ui.dummy(zone.width, zone.height);

    if (selection.empty() || !ui.shortcut(ig::KeyCode::Delete, false)) return;
    size_t kept = 0u;
    for (int i = 0; i < count; ++i)
        if (!selection.contains(static_cast<uint64_t>(idAt(i))))
            assets[kept++] = assets[static_cast<size_t>(i)];
    assets.resize(kept);
    selection.clear();
}

void selectionExamples(ig::Context& ui)
{
    static const struct
    {
        const char* title;
        void (*draw)(ig::Context&);
    } kExamples[] = {{"Multi-Select (with clipper)", clipperExample},
            {"Multi-Select (with deletion)", deletionExample},
            {"Multi-Select (dual list box)", dualListExample},
            {"Multi-Select (in a table)", tableExample},
            {"Multi-Select (checkboxes)", checkboxesExample},
            {"Multi-Select (multiple scopes)", scopesExample},
            {"Multi-Select (tiled assets browser)", assetsExample},
            {"Multi-Select (trees)", treesExample},
            {"Multi-Select (advanced)", advancedExample}};
    static bool open[9] = {};
    for (int i = 0; i < 9; ++i)
    {
        ui.treeNode(kExamples[i].title, open[i]);
        item();
        if (!open[i]) continue;
        ui.pushId(static_cast<uint64_t>(i));
        ui.indent();
        kExamples[i].draw(ui);
        ui.unindent();
        ui.popId();
    }
}

void sectionWidgetsSelectionAndMultiSelect(ig::Context& ui, gallery::State& s)
{
    ui.label("Uma lista com escolha multipla (Ctrl liga/desliga, Shift alcance):");
    item();
    // A seleção é do espelho (um bool por item) e o bloco do iGUI só lhe aplica o
    // que o rato e as teclas pediram, como o BeginMultiSelect do demo.
    const unsigned multiFlags = ig::Context::MultiSelectFlags::ClearOnEscape |
                                ig::Context::MultiSelectFlags::BoxSelect;
    if (ui.beginMultiSelect(ig::Span<bool>(s.multiSelected, 5), multiFlags))
    {
        for (int i = 0; i < 5; ++i)
        {
            ui.selectable(kItems5[i], s.multiSelected[i], 200.0f);
            item();
        }
        ui.endMultiSelect();
    }
    ui.label("Uma lista de um item de cada vez:");
    item();
    ui.pushId("single");
    if (ui.beginMultiSelect(ig::Span<bool>(s.multiSelected, 5),
                ig::Context::MultiSelectFlags::SingleSelect))
    {
        for (int i = 0; i < 5; ++i)
        {
            ui.selectable(kItems5[i], s.multiSelected[i], 200.0f);
            item();
        }
        ui.endMultiSelect();
    }
    ui.popId();
    selectionExamples(ui);
    (void) s;
}

// ── Widgets: Tabs ────────────────────────────────────────────────────────────
void sectionWidgetsTabs(ig::Context& ui, gallery::State& s)
{
    ui.tabBar("Tabs", s.tab, ig::Span<const ig::StringView>(kItems5, 3));
    item();
    if (s.tab == 0) ui.label("tab A: conteudo");
    else if (s.tab == 1)
        ui.label("tab B: conteudo");
    else
        ui.label("tab C: conteudo");
    item();
    // As tabs a sério do demo: a barra é um contentor e cada tab abre o conteúdo
    // dela (só a escolhida). A barra diz o que está escolhido por ela (o id), o x
    // fecha a tab (o p_open do chamador) e o ponto assinala o documento por gravar.
    static bool documentOpen = true;
    if (ui.beginTabBar("##Tabs", ig::Context::TabBarFlags::Reorderable |
                                         ig::Context::TabBarFlags::AutoSelectNewTabs))
    {
        if (ui.beginTabItem("Skeleton"))
        {
            ui.label("This is the Skeleton tab.");
            item();
            ui.endTabItem();
        }
        if (ui.beginTabItem("Appearance"))
        {
            ui.label("This is the Appearance tab.");
            item();
            ui.endTabItem();
        }
        if (ui.beginTabItem("Tab com um x", &documentOpen))
        {
            ui.label("Esta tab fecha-se pelo x (abre outra vez com o botao abaixo).");
            item();
            ui.endTabItem();
        }
        if (ui.beginTabItem("Unsaved", nullptr, ig::Context::TabItemFlags::UnsavedDocument))
        {
            ui.label("O ponto diz que o documento nao esta gravado.");
            item();
            ui.endTabItem();
        }
        ui.endTabBar();
    }
    item();
    if (!documentOpen)
    {
        if (ui.button("Abrir outra vez a tab fechada")) documentOpen = true;
        item();
    }
    // O segundo nó do "Tabs" do demo ("Advanced & Close Button"): os flags da barra
    // em checkboxes - é a barra que os leva, por isso mudam logo -, as quatro tabs do
    // "Opened:" e a barra delas, em que o x de uma tab a fecha pelo p_open.
    {
        bool reorderable = g_panel.tabFlagReorderable;
        bool autoSelect = g_panel.tabFlagAutoSelect;
        bool listPopup = g_panel.tabFlagListPopup;
        bool noCloseMiddle = g_panel.tabFlagNoCloseMiddle;
        bool overline = g_panel.tabFlagOverline;
        bool fitting = g_panel.tabFlagFitting;
        ui.checkbox("TabBarFlags_Reorderable", reorderable);
        item();
        ui.checkbox("TabBarFlags_AutoSelectNewTabs", autoSelect);
        item();
        ui.checkbox("TabBarFlags_TabListPopupButton", listPopup);
        item();
        ui.checkbox("TabBarFlags_NoCloseWithMiddleMouseButton", noCloseMiddle);
        item();
        ui.checkbox("TabBarFlags_DrawSelectedOverline", overline);
        item();
        ui.checkbox("TabBarFlags_FittingPolicyResizeDown (o Fitting)", fitting);
        item();
        g_panel.tabFlagReorderable = reorderable;
        g_panel.tabFlagAutoSelect = autoSelect;
        g_panel.tabFlagListPopup = listPopup;
        g_panel.tabFlagNoCloseMiddle = noCloseMiddle;
        g_panel.tabFlagOverline = overline;
        g_panel.tabFlagFitting = fitting;

        unsigned barFlags = ig::Context::TabBarFlags::None;
        if (reorderable) barFlags |= ig::Context::TabBarFlags::Reorderable;
        if (autoSelect) barFlags |= ig::Context::TabBarFlags::AutoSelectNewTabs;
        if (listPopup) barFlags |= ig::Context::TabBarFlags::TabListPopupButton;
        if (noCloseMiddle) barFlags |= ig::Context::TabBarFlags::NoCloseWithMiddleMouseButton;
        if (overline) barFlags |= ig::Context::TabBarFlags::DrawSelectedOverline;
        if (fitting) barFlags |= ig::Context::TabBarFlags::Fitting;

        static const char* const kOpenedNames[4] = { "Artichoke", "Beetroot", "Celery", "Daikon" };
        ui.label("Opened:");
        for (int i = 0; i < 4; ++i)
        {
            ui.sameLine();
            ui.checkbox(kOpenedNames[i], g_panel.openedTabs[i]);
        }
        item();
        if (ui.beginTabBar("MyTabBar", barFlags))
        {
            for (int i = 0; i < 4; ++i)
            {
                if (!g_panel.openedTabs[i]) continue;
                bool open = true;
                if (ui.beginTabItem(kOpenedNames[i], &open))
                {
                    char line[64];
                    snprintf(line, sizeof(line), "This is the %s tab!", kOpenedNames[i]);
                    ui.label(line);
                    item();
                    if ((i & 1) != 0)
                    {
                        ui.label("I am an odd tab.");
                        item();
                    }
                    ui.endTabItem();
                }
                if (!open) g_panel.openedTabs[i] = false;
            }
            ui.endTabBar();
        }
        item();
    }

    // O terceiro nó do demo ("TabItemButton & Leading/Trailing flags"): o "?" é um
    // botão Leading que abre um menu, o "+" um botão Trailing que cria uma tab, e as
    // tabs numeradas fecham-se pelo x (é a lista que o chamador tem de manter).
    {
        ui.checkbox("Show Leading TabItemButton()", g_panel.showLeadingTabButton);
        item();
        ui.checkbox("Show Trailing TabItemButton()", g_panel.showTrailingTabButton);
        item();
        if (ui.beginTabBar("MyTabBar2", ig::Context::TabBarFlags::AutoSelectNewTabs |
                                                ig::Context::TabBarFlags::Reorderable |
                                                ig::Context::TabBarFlags::Fitting))
        {
            if (g_panel.showLeadingTabButton &&
                    ui.tabItemButton("?", ig::Context::TabItemFlags::Leading))
                ui.openPopup("MyHelpMenu");
            item();
            if (ui.beginPopup("MyHelpMenu"))
            {
                ui.selectable("Hello!", false);
                item();
                ui.endPopup();
            }
            // O "+" acrescenta uma tab: o estado é do chamador, como no demo.
            if (g_panel.showTrailingTabButton &&
                    ui.tabItemButton("+", ig::Context::TabItemFlags::Trailing) &&
                    g_panel.activeTabCount < 8)
                g_panel.activeTabs[g_panel.activeTabCount++] = g_panel.nextTabId++;
            item();
            for (int i = 0; i < g_panel.activeTabCount;)
            {
                bool open = true;
                char name[16];
                snprintf(name, sizeof(name), "%04d", g_panel.activeTabs[i]);
                if (ui.beginTabItem(name, &open))
                {
                    char line[64];
                    snprintf(line, sizeof(line), "This is the %s tab!", name);
                    ui.label(line);
                    item();
                    ui.endTabItem();
                }
                if (!open)
                {
                    for (int move = i; move + 1 < g_panel.activeTabCount; ++move)
                        g_panel.activeTabs[move] = g_panel.activeTabs[move + 1];
                    --g_panel.activeTabCount;
                }
                else
                    ++i;
            }
            ui.endTabBar();
        }
        item();
    }

    // O "SetSelected" do demo: um botao que escolhe uma tab da barra.
    if (ui.button("Escolher a tab 'Appearance'")) g_panel.selectAppearance = true;
    item();
    if (ui.beginTabBar("##tabs_forced", ig::Context::TabBarFlags::Fitting))
    {
        const unsigned forced = g_panel.selectAppearance ? ig::Context::TabItemFlags::SetSelected
                                                         : ig::Context::TabItemFlags::None;
        if (ui.beginTabItem("Skeleton", nullptr, forced))
        {
            ui.label("escolhida pelo botao, nao pelo clique");
            item();
            ui.endTabItem();
        }
        if (ui.beginTabItem("Appearance", nullptr, forced))
        {
            ui.label("tab da aparencia");
            item();
            ui.endTabItem();
        }
        ui.endTabBar();
        g_panel.selectAppearance = false;
    }
    item();
}

// ── Widgets: Text Input ──────────────────────────────────────────────────────
void sectionWidgetsTextInput(ig::Context& ui, gallery::State& s)
{
    ui.inputText("InputText", g_panel.name);
    item();
    ui.inputTextWithHint("InputTextWithHint", ig::StringView("type here to search"), g_panel.hint);
    item();
    ui.inputTextMultiline("InputTextMultiline", g_panel.multiline, 0.0f, 60.0f);
    item();
    ui.setNextInputTextFilter([](uint32_t c, void*) -> bool { return c != 'a' && c != 'e'; });
    ui.inputText("sem 'a' nem 'e' (filtro)", g_panel.hint);
    item();
    (void) s;
}

// ── Widgets: Trees ───────────────────────────────────────────────────────────
void sectionWidgetsTrees(ig::Context& ui, gallery::State& s)
{
    if (ui.treeNode("Basic tree node", s.treeOpen))
    {
        ui.label("child um");
        ui.label("child dois");
    }
    item();
    {
        ig::TreeItemStyle style;
        style.leaf = true;
        bool expanded = false;
        ui.treeItem("Tree leaf", expanded, style);
    }
    item();
    {
        ig::TreeItemStyle style;
        style.selected = true;
        bool expanded = true;
        ui.treeItem("Tree with selection", expanded, style);
    }
    item();
    ig::TreeStyle framed;
    framed.framed = true;
    framed.navLeftJumpsToParent = true;
    if (ui.treeNode("Framed", s.treeFramedOpen, framed))
    {
        ig::TreeStyle full;
        full.spanFullWidth = true;
        full.selected = true;
        full.navLeftJumpsToParent = true;
        ui.indent();
        ui.treeNode("SpanFullWidth, Selected", s.treeFullOpen, full);
        ui.unindent();
    }
    item();
}

// ── Widgets: Tooltips ────────────────────────────────────────────────────────
void sectionWidgetsTooltips(ig::Context& ui, gallery::State& s)
{
    (void) s;
    if (ui.button("Hover me"))
    {
    }
    ui.tooltip("Tooltip simples");
    item();
    if (ui.button("Hover me (com widgets dentro)"))
    {
    }
    // O tooltip rico do demo: uma caixa com widgets dentro, medida pelo conteudo.
    if (ui.beginTooltip())
    {
        ui.label("Um tooltip com widgets dentro:");
        ui.separator();
        ui.label("um rotulo, um separador");
        ui.sliderFloat("valor", s.f1, 0.0f, 1.0f);
        ui.endTooltip();
    }
    item();
    if (ui.button("Hover me (dois)"))
    {
    }
    ui.tooltip("Tooltip so com texto");
    item();
    static bool follow = false;
    ui.checkbox("Tooltip que segue o ponteiro", follow);
    item();
    if (follow && ui.beginTooltipAtPointer())
    {
        ui.label("sem item nenhum por baixo");
        ui.endTooltip();
    }
}

// ── Layout & Scrolling ───────────────────────────────────────────────────────
void sectionLayoutAndScrolling(ig::Context& ui, gallery::State& s)
{
    ui.label("SameLine:");
    ui.sameLine();
    ui.label("a");
    ui.sameLine();
    ui.label("b");
    ui.sameLine();
    ui.label("c");
    item();
    ig::Context::ChildOptions childOptions;
    childOptions.width = 220.0f;
    childOptions.height = 80.0f;
    childOptions.resizeX = true;
    childOptions.resizeY = true;
    if (ui.beginChild("child region", childOptions))
    {
        ui.label("Child region");
        ui.indent();
        ui.label("com indent");
        ui.unindent();
        ui.endChild();
    }
    item();
    ui.beginGroup();
    ui.button("AAA");
    ui.sameLine();
    ui.button("BBB");
    ui.sliderFloat("valor", s.f1, 0.0f, 1.0f);
    ui.endGroup();
    item();
    ui.separatorText("colunas");
    if (ui.beginColumns("columns", 3))
    {
        char cell[32];
        for (int i = 0; i < 9; ++i)
        {
            snprintf(cell, sizeof(cell), "coluna %d, linha %d", ui.columnIndex(), i / 3);
            ui.label(cell);
            ui.nextColumn();
        }
        ui.endColumns();
    }
    item();
    // "Widgets Width" do demo: a largura fixa por item. Os rótulos vão
    // escondidos com "##" como lá, senão o texto muda a largura que se mede.
    ui.separatorText("largura do item");
    ui.setNextItemWidth(100.0f);
    ui.dragFloat("##width1", s.f1, 0.0f, 1.0f, 0.01f);
    item();
    ui.pushItemWidth(100.0f);
    ui.dragFloat("##width2", s.f1, 0.0f, 1.0f, 0.01f);
    item();
    ui.indent();
    ui.dragFloat("##width3", s.f1, 0.0f, 1.0f, 0.01f);
    item();
    ui.unindent();
    ui.popItemWidth();
    ui.newLine();
    ui.label("largura que sobra:");
    ui.sameLine();
    ui.dragFloat("##width4", s.f2, 0.0f, 1.0f, 0.01f);
    item();
    if (ui.beginChild("scroll region", 120.0f))
    {
        char label[32];
        for (int i = 0; i < 40; ++i)
        {
            snprintf(label, sizeof(label), "linha %d", i);
            ui.label(label);
        }
        ui.endChild();
    }
    item();
    {
        int firstVisible = 0;
        int lastVisible = 0;
        if (ui.beginVirtualList("clipper demo", 1000, 20.0f, 120.0f, firstVisible, lastVisible))
        {
            char label[32];
            for (int i = firstVisible; i < lastVisible; ++i)
            {
                const ig::Rect bounds = ui.virtualListItemRect(i);
                snprintf(label, sizeof(label), "item %d", i);
                ui.label(label, ig::Vec2(bounds.x, bounds.y));
            }
            ui.endVirtualList();
        }
    }
    item();
    ig::Context::ChildOptions wide;
    wide.height = 70.0f;
    wide.scrollX = true;
    if (ui.beginChild("scroll horizontal", wide))
    {
        char label[16];
        for (int i = 0; i < 20; ++i)
        {
            if (i > 0) ui.sameLine();
            snprintf(label, sizeof(label), "botao %d", i);
            ui.button(label);
        }
        ui.endChild();
    }
    item();
}

// ── Popups & Modal Windows ───────────────────────────────────────────────────
void sectionPopupsAndModalWindows(ig::Context& ui, gallery::State& s)
{
    (void) s;
    // Uma caixa com conteudo livre: o beginDialog do iGUI. É um modal (tem um véu
    // por trás), por isso tem o nome do que é - um popup é o "Select.." e os "Popup
    // 1/2" aqui em baixo, que não escurecem nada.
    if (ui.button("Open dialog")) g_panel.dialogOpen = true;
    item();
    if (g_panel.dialogOpen)
    {
        if (ui.beginDialog("Popup do iGUI", g_panel.dialogOpen, ig::Vec2(240.0f, 110.0f)))
        {
            ui.label("conteudo do popup");
            if (ui.button("Close")) g_panel.dialogOpen = false;
            ui.endDialog();
        }
    }
    // O modal do demo, agora com o beginPopupModal: título próprio, centrado, por
    // cima de tudo e com um X (o p_open) e o Escape a fecharem-no - o clique fora
    // não fecha, que é o que o distingue de um popup. A messageBox continua a ser a
    // caixa de OK/Cancelar.
    if (ui.button("Open modal"))
    {
        g_panel.modalOpen = true;
        // O id do popup é o do título com que o beginPopupModal o submete (é a
        // mesma regra do ImGui).
        ui.openPopup("Modal Window");
    }
    item();
    ui.sameLine();
    // A caixa de OK/Cancelar do iGUI (o demo do ImGui já não tem uma): um clique e
    // ela aparece enquanto o open for verdadeiro.
    if (ui.button("Open message box")) g_panel.messageBoxOpen = true;
    item();
    if (g_panel.modalOpen && ui.beginPopupModal("Modal Window", &g_panel.modalOpen))
    {
        ui.label("Show a modal window with its own title bar, and the ability to close it");
        item();
        ui.label("with the X and by pressing Esc.");
        item();
        ui.separator();
        if (ui.button("Button")) ui.closeCurrentPopup();
        if (!g_panel.modalOpen) ui.closeCurrentPopup();
        ui.endPopup();
    }
    if (g_panel.messageBoxOpen)
    {
        if (ui.messageBox("Modal", "Continuar?", g_panel.messageBoxOpen) !=
                ig::MessageBoxResult::None)
            g_panel.messageBoxOpen = false;
    }
    // O "Select.." do demo, com o popup de escolha dele: abre no ponteiro, o corpo é
    // conteúdo livre (um separador e os itens) e escolher fecha-o.
    if (ui.button("Select..")) ui.openPopup("my_select_popup");
    item();
    ui.sameLine();
    {
        static const ig::StringView kFish[] = { ig::StringView("Bream"), ig::StringView("Haddock"),
            ig::StringView("Mackerel"), ig::StringView("Pollock"), ig::StringView("Tilefish") };
        ui.label(s.comboItem < 0 ? ig::StringView("<None>") : kFish[s.comboItem]);
    }
    item();
    if (ui.beginPopup("my_select_popup"))
    {
        ui.separatorText("Aquarium");
        for (int i = 0; i < 5; ++i)
        {
            static const ig::StringView kFish[] = { ig::StringView("Bream"),
                ig::StringView("Haddock"), ig::StringView("Mackerel"), ig::StringView("Pollock"),
                ig::StringView("Tilefish") };
            if (ui.selectable(kFish[i], s.comboItem == i))
            {
                s.comboItem = i;
                ui.closeCurrentPopup();
            }
            item();
        }
        ui.endPopup();
    }
    // O "Toggle.." do demo: itens que ligam e desligam, um submenu, um separador e um
    // botão que abre OUTRO popup de dentro deste - é a pilha de popups, e é o que faz
    // o popup do filho ficar por cima do pai sem o fechar.
    if (ui.button("Toggle..")) ui.openPopup("my_toggle_popup");
    item();
    if (ui.beginPopup("my_toggle_popup"))
    {
        static const ig::StringView kFishNames[] = { ig::StringView("Bream"),
            ig::StringView("Haddock"), ig::StringView("Mackerel"), ig::StringView("Pollock"),
            ig::StringView("Tilefish") };
        for (int i = 0; i < 5; ++i) ui.menuCheckbox(kFishNames[i], g_panel.popupToggles[i]);
        if (ui.beginSubMenu("Sub-menu"))
        {
            ui.menuItem("Click me");
            ui.endSubMenu();
        }
        ui.separator();
        ui.label("Tooltip here");
        if (ui.button("Stacked Popup")) ui.openPopup("another popup");
        if (ui.beginPopup("another popup"))
        {
            for (int i = 0; i < 5; ++i) ui.menuCheckbox(kFishNames[i], g_panel.popupToggles[i]);
            if (ui.beginSubMenu("Sub-menu"))
            {
                ui.menuItem("Click me");
                if (ui.button("Stacked Popup")) ui.openPopup("another popup");
                if (ui.beginPopup("another popup"))
                {
                    ui.label("I am the last one here.");
                    ui.endPopup();
                }
                ui.endSubMenu();
            }
            ui.endPopup();
        }
        ui.endPopup();
    }
    item();
    // O "With a menu.." do demo: um popup com uma barra de menus dentro.
    if (ui.button("With a menu..")) ui.openPopup("my_file_popup");
    item();
    if (ui.beginPopup("my_file_popup"))
    {
        // A barra de menus do demo dentro do popup (a altura é a mesma da barra de
        // cima do painel, para os dois lados ficarem iguais).
        const ig::Rect bar(0.0f, 0.0f, ui.availableWidth(), 26.0f);
        if (ui.beginMenuBar(bar))
        {
            if (ui.beginMenu("File"))
            {
                ui.menuItem("New");
                ui.menuItem("Open", ig::StringView("Ctrl+O"));
                ui.menuItem("Save", ig::StringView("Ctrl+S"));
                ui.endMenu();
            }
            if (ui.beginMenu("Edit"))
            {
                ui.menuItem("Dummy");
                ui.endMenu();
            }
            ui.endMenuBar();
        }
        ui.label("Hello from popup!");
        ui.button("This is a dummy button..");
        ui.endPopup();
    }
    item();

    // O "Popup Stack" do demo: cada botão abre o seu popup e o popup aberto sabe
    // quem é (o isPopupOpen com o AnyPopupId é o que uma aplicação usa para saber
    // que há um popup pendente).
    if (ui.button("Open Popup 1"))
        ui.openPopup("popup 1", ig::Context::PopupFlags::NoOpenOverExistingPopup);
    item();
    ui.sameLine();
    if (ui.button("Open Popup 2"))
        ui.openPopup("popup 2", ig::Context::PopupFlags::NoOpenOverExistingPopup);
    item();
    if (ui.beginPopup("popup 1"))
    {
        ui.label("Current stack: 'Window/1'");
        item();
        if (ui.button("Close")) ui.closeCurrentPopup();
        ui.endPopup();
    }
    if (ui.beginPopup("popup 2"))
    {
        ui.label("Current stack: 'Window/2'");
        item();
        if (ui.button("Close")) ui.closeCurrentPopup();
        ui.endPopup();
    }
    // Um popup por documento (o ShowExampleAppDocuments) faz-se com um id por
    // documento - o "##" é o que deixa dois popups partilharem o rótulo.
    {
        const ig::Vec2 cursor = ui.cursor();
        ui.label("Right-click this line for a context menu");
        const ig::Rect bounds(cursor.x, cursor.y, 260.0f, 20.0f);
        if (ui.beginContextMenu("demo ctx", bounds))
        {
            if (ui.menuItem("Copy")) gallery::readout();
            ui.menuSeparator();
            ui.menuItem("Paste", false);
            ui.endContextMenu();
        }
        ui.dummy(260.0f, 20.0f);
    }
    item();
}

// ── Tables & Columns ─────────────────────────────────────────────────────────
void sectionTablesAndColumns(ig::Context& ui, gallery::State& s)
{
    // A tabela do demo ("Hideable"): o cabeçalho tem um menu de contexto com um
    // checkbox por coluna, e a coluna escondida não ocupa largura (as seguintes
    // fecham o espaço dela). O menu é do chamador, com o openPopup.
    static const ig::StringView kColumnNames[] = { ig::StringView("Name"), ig::StringView("Value"),
        ig::StringView("Notes") };
    const float weights[3] = { 2.0f, 1.0f, 2.0f };
    const ig::Rect tableBounds(0.0f, 0.0f, ui.availableWidth(), 0.0f);
    ig::TableStyle style;
    style.alternateRows = true;
    style.borders = true;
    // Reorderable: arrastar um cabeçalho muda a coluna do modelo de sítio (o
    // tableColumnIndex diz qual desenhar em cada posição, e é com ele que as
    // células têm de escolher o dado).
    style.reorderable = true;
    // Flags por coluna do modelo: "Name" não se esconde, "Value" começa a ordenar ao
    // contrário. O menu das colunas também abre no corpo da tabela.
    static const unsigned kColumnFlags[3] = { ig::TableColumnFlags::NoHide,
        ig::TableColumnFlags::PreferSortDescending, ig::TableColumnFlags::None };
    style.columnFlags = ig::Span<const unsigned>(kColumnFlags, 3);
    style.contextMenuInBody = true;
    if (ui.beginTable("table", ig::Span<const float>(weights, 3),
                ig::Span<const bool>(g_panel.tableColumns, 3), style, tableBounds.width))
    {
        item();
        for (int column = 0; column < 3; ++column)
        {
            // A coluna escondida devolve false: a célula dela não é submetida.
            if (!ui.tableNextColumn()) continue;
            const int model = ui.tableColumnIndex();
            ui.tableHeader(kColumnNames[model], g_panel.sortColumn, g_panel.sortAscending);
        }
        item();
        for (int row = 0; row < 4; ++row)
        {
            char label[24];
            for (int column = 0; column < 3; ++column)
            {
                if (!ui.tableNextColumn()) continue;
                // O dado segue a coluna do modelo, não a posição no écra.
                const int model = ui.tableColumnIndex();
                if (model == 1) snprintf(label, sizeof(label), "%d", row * 7);
                else if (model == 0)
                    snprintf(label, sizeof(label), "row %d", row);
                else
                    snprintf(label, sizeof(label), "nota");
                ui.label(ig::StringView(label, strlen(label)));
                // Uma tabela dentro de uma célula: a linha de fora cresce para a conter.
                if (row == 0 && model == 2 && ui.beginTable("inner", 2))
                {
                    for (int cell = 0; cell < 4; ++cell)
                    {
                        if (!ui.tableNextColumn()) continue;
                        ui.label(cell % 2 == 0 ? "chave" : "valor");
                    }
                    ui.endTable();
                }
            }
            item();
        }
        // Com o botão direito sobre a tabela abre o menu das colunas. No corpo, o
        // tableHoveredColumn só responde depois da última célula.
        if (ui.tableHoveredColumn() >= 0 && ui.isPointerButtonDown(ig::PointerButton::Right))
            ui.openPopup("table columns");
        ui.endTable();
    }
    if (ui.beginPopup("table columns"))
    {
        ui.separatorText("Colunas");
        // A primeira coluna tem NoHide: não vale a pena oferecê-la.
        for (int column = 1; column < 3; ++column)
        {
            bool shown = g_panel.tableColumns[column];
            if (ui.menuCheckbox(kColumnNames[column], shown)) g_panel.tableColumns[column] = shown;
            item();
        }
        ui.endPopup();
    }
    // A tabela de muitas colunas do demo, com as duas primeiras presas (é o
    // TableSetupScrollFreeze(2, 1) dele): as colunas têm a largura que o chamador
    // pede (innerWidth) e o que não couber rola dentro da tabela.
    ui.label("Tabela larga com as duas primeiras colunas presas (rola com a roda horizontal):");
    item();
    const float wideWeights[8] = { 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f };
    ig::TableStyle wideStyle;
    wideStyle.alternateRows = true;
    wideStyle.borders = true;
    wideStyle.scrollX = true;
    wideStyle.innerWidth = 920.0f; // 8 colunas de 115 px numa tabela de ~530
    wideStyle.freezeCols = 2;
    if (ui.beginTable("wide table", ig::Span<const float>(wideWeights, 8), wideStyle,
                ui.availableWidth()))
    {
        item();
        for (int column = 0; column < 8; ++column)
        {
            if (!ui.tableNextColumn()) continue;
            char label[16];
            snprintf(label, sizeof(label), "Col %d", ui.tableColumnIndex());
            ui.tableHeader(ig::StringView(label, strlen(label)));
        }
        item();
        for (int row = 0; row < 3; ++row)
        {
            char label[16];
            for (int column = 0; column < 8; ++column)
            {
                if (!ui.tableNextColumn()) continue;
                snprintf(label, sizeof(label), "%d,%d", row, ui.tableColumnIndex());
                ui.label(ig::StringView(label, strlen(label)));
            }
            item();
        }
        ui.endTable();
    }
    // A tabela que rola sozinha do demo ("Scrolling" com TableSetupScrollFreeze):
    // altura fixa, as linhas rolam dentro dela (roda e barra) e a linha presa fica
    // no topo. Sem scrollY o que rola é a janela, e o cabeçalho vai com ela.
    ui.label("Tabela com rolagem propria (3 linhas presas):");
    item();
    const float scrollWeights[2] = { 1.0f, 1.0f };
    ig::TableStyle scrollStyle;
    scrollStyle.alternateRows = true;
    scrollStyle.borders = true;
    scrollStyle.scrollY = true;
    scrollStyle.height = 150.0f;
    scrollStyle.freezeRows = 4; // a linha 0 é o cabecalho, 1 a 3 ficam presas
    if (ui.beginTable("scroll table", ig::Span<const float>(scrollWeights, 2), scrollStyle,
                ui.availableWidth()))
    {
        item();
        for (int column = 0; column < 2; ++column)
        {
            if (!ui.tableNextColumn()) continue;
            ui.tableHeader(column == 0 ? "Nome" : "Valor");
        }
        item();
        for (int row = 0; row < 12; ++row)
        {
            char label[32];
            for (int column = 0; column < 2; ++column)
            {
                if (!ui.tableNextColumn()) continue;
                if (column == 0) snprintf(label, sizeof(label), "linha %d", row);
                else
                    snprintf(label, sizeof(label), "%d", row * 3);
                ui.label(ig::StringView(label, strlen(label)));
            }
            item();
        }
        ui.endTable();
    }
    // O no "Resizable, fixed" do demo: as colunas ficam com a largura do conteudo
    // delas (o SizingFixedFit) em vez de dividirem a largura da tabela. O que falta
    // deste no e o redimensionamento pelo grip (o grip mexe nos pesos, e com o
    // FixedFit nao ha pesos a mexer) - esta no relatorio.
    {
        const float fitWeights[3] = { 1.0f, 1.0f, 1.0f };
        ig::TableStyle fitStyle;
        fitStyle.sizingFixedFit = true;
        fitStyle.borders = true;
        if (ui.beginTable("fixed fit", ig::Span<const float>(fitWeights, 3), fitStyle, 0.0f))
        {
            item();
            for (int row = 0; row < 4; ++row)
            {
                char label[32];
                for (int column = 0; column < 3; ++column)
                {
                    if (!ui.tableNextColumn()) continue;
                    snprintf(label, sizeof(label), "Hello %d,%d", column, row);
                    ui.label(ig::StringView(label, strlen(label)));
                }
                item();
            }
            ui.endTable();
        }
    }
    (void) s;
}

// ── Inputs, Navigation & Focus ───────────────────────────────────────────────
void sectionInputsNavigationAndFocus(ig::Context& ui, gallery::State& s)
{
    (void) s;
    if (ui.shortcut(ig::KeyCode::R, ig::ShortcutRoute::Focused)) ++g_panel.routed[0];
    if (ui.shortcut(ig::KeyCode::R, ig::ShortcutRoute::Global)) ++g_panel.routed[1];
    char routed[64];
    snprintf(routed, sizeof(routed), "Ctrl+R: Focused %d, Global %d", g_panel.routed[0],
            g_panel.routed[1]);
    ui.label(routed);
    item();
    ui.button("Dono das setas (ponteiro em cima)");
    ui.setItemKeyOwner(ig::KeyCode::Left);
    ui.setItemKeyOwner(ig::KeyCode::Right);
    item();
    if (ui.button("Pedir o teclado por um frame")) ui.setNextFrameWantCaptureKeyboard(true);
    ui.sameLine();
    if (ui.button("Pedir o rato por um frame")) ui.setNextFrameWantCaptureMouse(true);
    item();
    ui.label("Aqui o demo mostra as teclas e o rato em tempo real:");
    item();
    ui.label(ui.isKeyPressed(ig::KeyCode::Enter) ? "Enter: premido" : "Enter: (carrega nele)");
    item();
    if (ui.button("Foco no campo")) ui.setKeyboardFocusHere();
    item();
    ui.inputText("keyboard input", g_panel.name);
    item();
}

void section(ig::Context& ui, gallery::Section section, gallery::State& s)
{
    switch (section)
    {
        case gallery::Section::Help:
            sectionHelp(ui, s);
            break;
        case gallery::Section::Configuration:
            sectionConfiguration(ui, s);
            break;
        case gallery::Section::WindowOptions:
            sectionWindowOptions(ui, s);
            break;
        case gallery::Section::WidgetsBasic:
            sectionWidgetsBasic(ui, s);
            break;
        case gallery::Section::WidgetsBullets:
            sectionWidgetsBullets(ui, s);
            break;
        case gallery::Section::WidgetsCollapsingHeaders:
            sectionWidgetsCollapsingHeaders(ui, s);
            break;
        case gallery::Section::WidgetsColorAndPickers:
            sectionWidgetsColorAndPickers(ui, s);
            break;
        case gallery::Section::WidgetsCombo:
            sectionWidgetsCombo(ui, s);
            break;
        case gallery::Section::WidgetsDataTypes:
            sectionWidgetsDataTypes(ui, s);
            break;
        case gallery::Section::WidgetsDisableBlocks:
            sectionWidgetsDisableBlocks(ui, s);
            break;
        case gallery::Section::WidgetsDragAndDrop:
            sectionWidgetsDragAndDrop(ui, s);
            break;
        case gallery::Section::WidgetsDragAndSliderFlags:
            sectionWidgetsDragAndSliderFlags(ui, s);
            break;
        case gallery::Section::WidgetsFonts:
            sectionWidgetsFonts(ui, s);
            break;
        case gallery::Section::WidgetsImages:
            sectionWidgetsImages(ui, s);
            break;
        case gallery::Section::WidgetsListBoxes:
            sectionWidgetsListBoxes(ui, s);
            break;
        case gallery::Section::WidgetsMultiComponents:
            sectionWidgetsMultiComponents(ui, s);
            break;
        case gallery::Section::WidgetsPlotting:
            sectionWidgetsPlotting(ui, s);
            break;
        case gallery::Section::WidgetsProgressBars:
            sectionWidgetsProgressBars(ui, s);
            break;
        case gallery::Section::WidgetsQueryingStatuses:
            sectionWidgetsQueryingStatuses(ui, s);
            break;
        case gallery::Section::WidgetsSelectables:
            sectionWidgetsSelectables(ui, s);
            break;
        case gallery::Section::WidgetsSelectionAndMultiSelect:
            sectionWidgetsSelectionAndMultiSelect(ui, s);
            break;
        case gallery::Section::WidgetsTabs:
            sectionWidgetsTabs(ui, s);
            break;
        case gallery::Section::WidgetsTextInput:
            sectionWidgetsTextInput(ui, s);
            break;
        case gallery::Section::WidgetsTrees:
            sectionWidgetsTrees(ui, s);
            break;
        case gallery::Section::WidgetsTooltips:
            sectionWidgetsTooltips(ui, s);
            break;
        case gallery::Section::LayoutAndScrolling:
            sectionLayoutAndScrolling(ui, s);
            break;
        case gallery::Section::PopupsAndModalWindows:
            sectionPopupsAndModalWindows(ui, s);
            break;
        case gallery::Section::TablesAndColumns:
            sectionTablesAndColumns(ui, s);
            break;
        case gallery::Section::InputsNavigationAndFocus:
            sectionInputsNavigationAndFocus(ui, s);
            break;
        case gallery::Section::Count:
            break;
    }
}

} // namespace

DemoFont gDemoFonts[kMaxDemoFonts];
int gDemoFontCount = 0;
ig::FontId gFontDefault;
ig::TextureId gAtlasTexture;

void setTools(bool styleEditor, bool metrics, bool about, bool idStack, bool fonts,
        bool console)
{
    g_panel.showConsole = console;
    g_panel.showIdStack = idStack;
    g_panel.showFontInspector = fonts;
    g_panel.showStyleEditor = styleEditor;
    g_panel.showMetrics = metrics;
    g_panel.showAbout = about;
}

void reset()
{
    g_panel = Panel();
    gallery::clearGaps();
}

// A faixa de números, na sua própria janela sem barra de título e sem
// redimensionamento: é a mesma coisa que o lado do ImGui faz com uma janela
// NoTitleBar, e é o que deixa a janela do demo por baixo dela a começar à mesma
// altura nos dois painéis.
void readout(ig::Context& ui)
{
    ig::Context::WindowOptions options;
    options.titleBar = false;
    options.move = false;
    options.resize = false;
    options.saveSettings = false;
    options.fixedBounds = true;
    const ig::Vec2 display = ui.displaySize();
    if (!ui.beginWindow("##numeros", ig::Rect(0.0f, 0.0f, display.x, gallery::kReadoutHeight),
                options))
        return;
    const gallery::Readout& info = gallery::readout();
    char line[192];
    snprintf(line, sizeof(line),
            "iGUI   submit %.2f ms   render %.2f ms   gpu %.2f ms   %d itens   %d vtx   "
            "%d draw calls   %d lacunas",
            static_cast<double>(info.submitMs), static_cast<double>(info.renderMs),
            static_cast<double>(info.gpuMs), info.items, info.vertices, info.drawCalls, info.gaps);
    ui.separatorText(line);
    const ig::Vec2 origin = ui.cursor();
    const float width = ui.availableWidth();
    const float height = 56.0f;
    const float maxMs = 4.0f;
    ui.drawRect(ig::Rect(origin.x, origin.y, width, height), ig::Color(60u, 64u, 72u));
    if (info.history && info.historyCount > 1)
    {
        const int count = info.historyCount > 200 ? 200 : info.historyCount;
        const float step = width / static_cast<float>(count - 1);
        ig::Vec2 previous(origin.x, origin.y + height);
        for (int i = 0; i < count; ++i)
        {
            float clamped = info.history[info.historyCount - count + i] / maxMs;
            if (clamped > 1.0f) clamped = 1.0f;
            if (clamped < 0.0f) clamped = 0.0f;
            const ig::Vec2 point(origin.x + step * static_cast<float>(i),
                    origin.y + height - clamped * height);
            ui.drawLine(previous, point, ig::Color(120u, 200u, 255u));
            previous = point;
        }
    }
    ui.dummy(width, height + 6.0f);
    ui.endWindow();
}

void setFontScale(float scale)
{
    g_panel.fontScale = scale;
}

void applyDemoStyle(ig::Context& ui)
{
    // O estilo por omissão do ImGui, campo a campo: fonte 13, item 19 (fonte +
    // FramePadding.y*2), espaçamento 4 (ItemSpacing.y), FramePadding.x 4, e as
    // alturas todas no mesmo valor, que é o que ele usa para botões, caixas,
    // campos e sliders. Os cantos ficam direitos como os dele, para as linhas
    // caírem no mesmo pixel nos dois painéis.
    ig::Theme theme = ui.theme();
    theme.fontSize = gallery::kFontSize;
    const float frameHeight = gallery::kFontSize + 3.0f * 2.0f;
    theme.widgetHeight = frameHeight;
    theme.buttonHeight = frameHeight;
    theme.inputHeight = frameHeight;
    theme.sliderHeight = frameHeight;
    theme.titleBarHeight = frameHeight;
    theme.menuBarHeight = frameHeight;
    theme.menuItemHeight = frameHeight;
    theme.itemSpacing = 4.0f;
    theme.padding = 4.0f;
    theme.textEditPadding = 3.0f;
    theme.lineSpacing = 0.0f;
    theme.borderRadius = 0.0f;
    theme.scrollbarWidth = 14.0f;
    theme.scrollbarMinThumb = 20.0f;
    // A cor dos headers das secções é a do ImGui (ImGuiCol_Header), que é o que
    // dá ao demo o aspeto às riscas azuis.
    theme.collapsibleHeaderBg = ig::Color(41u, 74u, 122u, 255u);
    // O texto do demo é branco puro (ImGuiCol_Text por omissão); o tema do iGUI
    // usa um cinzento claro.
    theme.textColor = ig::Color(255u, 255u, 255u, 255u);
    theme.labelText = theme.textColor;
    theme.menuItemPadX = 8.0f;
    theme.tooltipPadX = 8.0f;
    theme.tooltipPadY = 8.0f;
    ui.setTheme(theme);
}

// Só uma secção, no topo: é o que deixa pôr uma secção do demo lado a lado sem
// andar à roda do rato (ver o --only do runner).
static int g_onlySection = -1;

void openAllSections()
{
    for (int i = 0; i < static_cast<int>(gallery::Section::Count); ++i)
    {
        g_panel.topOpen[i] = true;
        g_panel.subOpen[i] = true;
    }
}

// Abre uma secção e só ela, pelo nome (o mesmo de gallery::sectionName): é o que
// deixa pôr lado a lado uma secção do demo de cada vez. Nas sub-secções de
// "Widgets" o header de cima segue a mesma entrada de topOpen (ver draw), por
// isso o "Widgets" abre com ela.
bool setOnlySection(const char* name)
{
    for (int i = 0; i < static_cast<int>(gallery::Section::Count); ++i)
    {
        const gallery::Section section = static_cast<gallery::Section>(i);
        if (strcmp(gallery::sectionName(section), name) != 0) continue;
        g_onlySection = i;
        g_panel.topOpen[i] = true;
        g_panel.subOpen[i] = true;
        return true;
    }
    return false;
}

namespace
{

// Lê um ficheiro inteiro para um buffer, ou devolve falso. Não abrir não é uma
// face em falta: quem chama segue sem ela.
bool readFile(const char* path, ct::Vector<uint8_t>& out)
{
    std::FILE* file = std::fopen(path, "rb");
    if (!file) return false;
    std::fseek(file, 0L, SEEK_END);
    const long size = std::ftell(file);
    std::fseek(file, 0L, SEEK_SET);
    bool ok = size > 0;
    if (ok)
    {
        out.resize(static_cast<ct::Vector<uint8_t>::size_type>(size));
        ok = std::fread(out.data(), 1u, static_cast<size_t>(size), file) ==
             static_cast<size_t>(size);
    }
    std::fclose(file);
    return ok;
}

// O nome da face é o do ficheiro sem o caminho nem a extensão, mais o tamanho
// (".../misc/fonts/Cousine-Regular.ttf" a 13 -> "Cousine-Regular 13px"), que é
// como se lê o combo do demo.
void faceName(const char* file, float size, char* out, int outSize)
{
    const char* base = file;
    for (const char* p = file; *p; ++p)
        if (*p == '/' || *p == '\\') base = p + 1;
    int length = 0;
    while (base[length] && base[length] != '.' && length < outSize - 12) ++length;
    int written = 0;
    for (int i = 0; i < length; ++i) out[written++] = base[i];
    snprintf(out + written, static_cast<size_t>(outSize - written), " %.0fpx",
            static_cast<double>(size));
}

} // namespace

void loadDemoFonts(ig::FontAtlas& atlas, const char* directory)
{
    g_atlasWidth = atlas.width();
    g_atlasHeight = atlas.height();
    g_atlas = &atlas;
    gDemoFontCount = 0;
    // A face 0 é a do painel: a que o atlas já tem, e a que o combo mostra como
    // "default".
    gFontDefault = atlas.defaultFont();
    DemoFont& base = gDemoFonts[gDemoFontCount++];
    base.id = atlas.defaultFont();
    base.size = gallery::kFontSize;
    snprintf(base.name, sizeof(base.name), "default %.0fpx",
            static_cast<double>(gallery::kFontSize));
    if (!directory || !*directory) return;

    int fileCount = 0;
    const gallery::DemoFontFile* files = gallery::demoFontFiles(fileCount);
    ct::Vector<uint8_t> bytes;
    char path[512];
    for (int i = 0; i < fileCount && gDemoFontCount < kMaxDemoFonts; ++i)
    {
        snprintf(path, sizeof(path), "%s/%s", directory, files[i].file);
        if (!readFile(path, bytes))
        {
            fprintf(stderr, "fonte do demo em falta: %s\n", path);
            continue;
        }
        const ig::FontId id =
                atlas.loadFont(ig::Span<const uint8_t>(bytes.data(), bytes.size()), files[i].size);
        if (id.value == 0u)
        {
            fprintf(stderr, "nao consegui cozer a fonte do demo: %s\n", path);
            continue;
        }
        DemoFont& face = gDemoFonts[gDemoFontCount++];
        face.id = id;
        face.size = files[i].size;
        faceName(files[i].file, files[i].size, face.name, static_cast<int>(sizeof(face.name)));
    }
    // Cozer faces reconstrói o atlas inteiro, por isso o tamanho que a secção
    // "Fonts" mostra é o que ficou no fim.
    g_atlasWidth = atlas.width();
    g_atlasHeight = atlas.height();
}

namespace
{

// ── As janelas do menu Tools (o Style Editor, o Metrics e o About do demo) ───
// São janelas do iGUI como quaisquer outras: no demo elas abrem ao lado da janela do
// demo, por fora dela, e é isso que a galeria faz.

// As duas tabelas são as listas do editor de estilo: cada linha traz o campo do tema
// que edita, e é por isso que uma cor nova no tema aparece aqui com uma linha a mais.
struct ThemeSizeRow
{
    const char* name;
    float ig::Theme::*member;
    float minimum;
    float maximum;
};

struct ThemeColorRow
{
    const char* name;
    ig::Color ig::Theme::*member;
};

const ThemeSizeRow kThemeSizes[] = {
    { "fontSize", &ig::Theme::fontSize, 5.0f, 40.0f },
    { "widgetHeight", &ig::Theme::widgetHeight, 8.0f, 60.0f },
    { "buttonHeight", &ig::Theme::buttonHeight, 8.0f, 60.0f },
    { "sliderHeight", &ig::Theme::sliderHeight, 8.0f, 60.0f },
    { "inputHeight", &ig::Theme::inputHeight, 8.0f, 60.0f },
    { "titleBarHeight", &ig::Theme::titleBarHeight, 8.0f, 60.0f },
    { "itemSpacing", &ig::Theme::itemSpacing, 0.0f, 30.0f },
    { "windowPadding", &ig::Theme::windowPadding, 0.0f, 30.0f },
    { "padding", &ig::Theme::padding, 0.0f, 20.0f },
    { "borderRadius", &ig::Theme::borderRadius, 0.0f, 20.0f },
    { "scrollbarWidth", &ig::Theme::scrollbarWidth, 4.0f, 40.0f },
    { "menuBarHeight", &ig::Theme::menuBarHeight, 8.0f, 60.0f },
    { "menuItemHeight", &ig::Theme::menuItemHeight, 8.0f, 60.0f },
    { "menuItemPadX", &ig::Theme::menuItemPadX, 0.0f, 40.0f },
    { "menuMinWidth", &ig::Theme::menuMinWidth, 40.0f, 400.0f },
};

const ThemeColorRow kThemeColors[] = {
    { "windowBackground", &ig::Theme::windowBackground },
    { "panelColor", &ig::Theme::panelColor },
    { "borderColor", &ig::Theme::borderColor },
    { "textColor", &ig::Theme::textColor },
    { "labelText", &ig::Theme::labelText },
    { "titleBarBackground", &ig::Theme::titleBarBackground },
    { "buttonBackground", &ig::Theme::buttonBackground },
    { "buttonHovered", &ig::Theme::buttonHovered },
    { "buttonPressed", &ig::Theme::buttonPressed },
    { "buttonText", &ig::Theme::buttonText },
    { "checkboxBackground", &ig::Theme::checkboxBackground },
    { "checkboxChecked", &ig::Theme::checkboxChecked },
    { "sliderBackground", &ig::Theme::sliderBackground },
    { "sliderFilled", &ig::Theme::sliderFilled },
    { "sliderHandle", &ig::Theme::sliderHandle },
    { "menuBg", &ig::Theme::menuBg },
    { "menuBorder", &ig::Theme::menuBorder },
    { "menuItemHover", &ig::Theme::menuItemHover },
    { "collapsibleHeaderBg", &ig::Theme::collapsibleHeaderBg },
    { "tooltipBg", &ig::Theme::tooltipBg },
};

// O estilo por omissão da galeria, o mesmo dos dois painéis: é ele que dá o "Revert"
// do demo (voltar ao que estava) e voltar ao ponto de partida depois de se brincar.
void styleEditorWindow(ig::Context& ui)
{
    ig::Context::WindowOptions options;
    options.saveSettings = false;
    // Só o "x" (o minimize/maximize de uma janela de ferramentas não faz sentido);
    // com o p_open em baixo, fechá-la desliga o item do menu Tools.
    ui.setWindowButtons("Style Editor###style-editor", false, false);
    const ig::Rect bounds(16.0f, 130.0f, 300.0f, 520.0f);
    if (!ui.beginWindow("Style Editor###style-editor", bounds, options, &g_panel.showStyleEditor))
        return;
    ig::Theme& theme = ui.theme();
    // O "Ref" do ImGui: o tema como estava quando o editor se abriu pela primeira vez.
    if (!g_panel.styleBackupTaken)
    {
        g_panel.styleBackup = theme;
        g_panel.styleBackupTaken = true;
    }
    ui.styleSelector("Style");
    item();
    if (ui.button("Revert")) ui.setTheme(g_panel.styleBackup);
    item();
    ui.sameLine();
    if (ui.button("Estilo do demo"))
    {
        // O estilo com que a galeria arranca: é o que faz os dois painéis serem o
        // mesmo ecrã, e é o que se quer de volta depois de mexer nos sliders.
        applyDemoStyle(ui);
        g_panel.styleBackup = ui.theme();
    }
    item();
    ui.separatorText("Tamanhos");
    const int sizeCount = static_cast<int>(sizeof(kThemeSizes) / sizeof(kThemeSizes[0]));
    for (int i = 0; i < sizeCount; ++i)
    {
        const ThemeSizeRow& row = kThemeSizes[i];
        ui.sliderFloat(row.name, theme.*(row.member), row.minimum, row.maximum);
        item();
    }
    ui.separatorText("Cores");
    const int colorCount = static_cast<int>(sizeof(kThemeColors) / sizeof(kThemeColors[0]));
    for (int i = 0; i < colorCount; ++i)
    {
        const ThemeColorRow& row = kThemeColors[i];
        if (ui.colorButton(row.name, theme.*(row.member), 32.0f, 18.0f))
            g_panel.styleColorEdit = g_panel.styleColorEdit == i ? -1 : i;
        item();
        // O selector abate-se logo por baixo da cor que se clicou: é o sítio onde o
        // olho está, e não é preciso guardar rect nenhum de um frame para o outro.
        if (g_panel.styleColorEdit == i)
        {
            ui.colorEdit(row.name, theme.*(row.member), 0.0f, 140.0f);
            item();
        }
    }
    ui.separatorText("Vista previa");
    ui.label("As widgets usam o tema em vigor neste instante:");
    item();
    if (ui.button("Um botao"))
    {
    }
    item();
    ui.sameLine();
    bool checked = true;
    ui.checkbox("Uma caixa", checked);
    item();
    float value = 0.5f;
    ui.sliderFloat("Um slider", value, 0.0f, 1.0f);
    item();
    ui.endWindow();
}

// O Metrics/Debugger do demo. O que se mostra é o que o iGUI já mede (os tempos e os
// vertices do frame, que estão na faixa de cima) e, em vez de uma lista de janelas que
// ele não sabe fazer, o relatório das lacunas face ao demo.
void metricsWindow(ig::Context& ui)
{
    ig::Context::WindowOptions options;
    options.saveSettings = false;
    // Só o "x" (o minimize/maximize de uma janela de ferramentas não faz sentido);
    // com o p_open em baixo, fechá-la desliga o item do menu Tools.
    ui.setWindowButtons("Metrics/Debugger###metrics", false, false);
    const ig::Rect bounds(326.0f, 130.0f, 306.0f, 430.0f);
    if (!ui.beginWindow("Metrics/Debugger###metrics", bounds, options, &g_panel.showMetrics))
        return;
    const gallery::Readout& info = gallery::readout();
    char line[256];
    snprintf(line, sizeof(line), "submit %.2f ms   render %.2f ms   gpu %.2f ms",
            static_cast<double>(info.submitMs), static_cast<double>(info.renderMs),
            static_cast<double>(info.gpuMs));
    ui.label(line);
    item();
    snprintf(line, sizeof(line), "%d itens   %d vertices   %d draw calls   %d lacunas", info.items,
            info.vertices, info.drawCalls, info.gaps);
    ui.label(line);
    item();
    ui.separatorText("O QUE O DEMO MOSTRA AQUI E O iGUI NAO EXPOE");
    ui.bulletText("a lista das janelas com o que cada uma desenhou, as draw lists do frame\n"
                  "e o item picker: o iGUI conta os vertices e as draw calls do frame todo\n"
                  "(e o que a faixa de cima mostra), nao por janela");
    item();
    ui.bulletText("os caminhos e os numeros do layout (o retangulo de cada widget, o que o\n"
                  "rato apanhou): existem por dentro, mas nao ha API que os contem");
    item();
    ui.separatorText("LACUNAS FACE AO DEMO NESTE FRAME");
    const int gaps = gallery::gapCount();
    if (gaps == 0)
    {
        ui.label("(nenhuma: so as seccoes desenhadas neste frame contam, e");
        item();
        ui.label("estao todas fechadas - abre-as no menu para as ver)");
        item();
    }
    for (int i = 0; i < gaps; ++i)
    {
        const gallery::Gap& entry = gallery::gap(i);
        snprintf(line, sizeof(line), "%s: %s", entry.section, entry.widget);
        ui.bulletText(line);
        item();
    }
    ui.endWindow();
}

void aboutWindow(ig::Context& ui)
{
    ig::Context::WindowOptions options;
    options.saveSettings = false;
    // Só o "x" (o minimize/maximize de uma janela de ferramentas não faz sentido);
    // com o p_open em baixo, fechá-la desliga o item do menu Tools.
    ui.setWindowButtons("About Dear iGUI###about", false, false);
    const ig::Rect bounds(326.0f, 570.0f, 306.0f, 190.0f);
    if (!ui.beginWindow("About Dear iGUI###about", bounds, options, &g_panel.showAbout)) return;
    ui.label("iGUI, interface em modo imediato");
    item();
    ui.separator();
    ui.label("A janela do lado e o demo do ImGui");
    item();
    ui.label("(1.92.5) a serio; esta e a mesma");
    item();
    ui.label("coisa reescrita com o iGUI. A");
    item();
    ui.label("comparacao e o relatorio das");
    item();
    ui.label("lacunas estao em");
    item();
    ui.label("examples/compare_gallery, no GAPS.md.");
    item();
    ui.endWindow();
}

} // namespace

bool openSection(const char* name)
{
    for (int i = 0; i < static_cast<int>(gallery::Section::Count); ++i)
    {
        const gallery::Section section = static_cast<gallery::Section>(i);
        if (strcmp(gallery::sectionName(section), name) != 0) continue;
        g_panel.topOpen[i] = true;
        g_panel.subOpen[i] = true;
        // O CollapsingHeader("Widgets") é o de WidgetsBasic que diz se está aberto
        // (ver draw), por isso uma sub-secção dele tem de o abrir também.
        if (gallery::insideWidgets(section))
        {
            const int widgets = static_cast<int>(gallery::Section::WidgetsBasic);
            g_panel.topOpen[widgets] = true;
        }
        return true;
    }
    return false;
}

gallery::FrameStats draw(ig::Context& ui, float deltaSeconds)
{
    gallery::FrameStats stats;
    g_panel.widgets = 0;
    g_panel.deltaSeconds = deltaSeconds;
    ui.setFontScale(g_panel.fontScale);

    // Duas janelas, como no lado do ImGui: a faixa de números em cima, sem barra
    // de título, e a janela do demo por baixo dela. O Context não desenha nada
    // fora de uma janela, e assim os números saem no mesmo frame que se mede.
    readout(ui);

    const ig::Vec2 display = ui.displaySize();
    const ig::Rect demo(0.0f, gallery::kReadoutHeight, display.x,
            display.y - gallery::kReadoutHeight);
    ig::Context::WindowOptions options;
    options.collapsible = g_panel.collapsible;
    if (g_panel.collapseNext) ui.setNextWindowCollapsed(true);
    g_panel.collapseNext = false;
    if (!ui.beginWindow("Dear iGUI Demo", demo, options)) return stats;

    // A face escolhida no combo da secção "Fonts" (o io.FontDefault do ImGui) vale
    // para o painel todo. O combo escreve a escolha e este push lê-a no início do
    // frame com o valor que ela tinha quando o frame começou - como no ImGui, a
    // escolha entra no frame seguinte. O tamanho fica o do painel: a face muda, a
    // escala continua a ser a do tema (é o FontSizeBase que manda).
    const bool pushedFace = gFontDefault.value != 0u && gFontDefault != ui.theme().font;
    if (pushedFace)
    {
        ui.pushFont(gFontDefault);
        ui.pushStyleVar(&ig::Theme::fontSize, gallery::kFontSize);
    }

    // O menu do demo (File/Edit/View/Tools/Help: os menus sao "Menu", "Examples",
    // "Tools", "Help" e abrem apps de exemplo que o iGUI nao tem).
    const ig::Rect bar(0.0f, 0.0f, ui.availableWidth(), 26.0f);
    if (ui.beginMenuBar(bar))
    {
        if (ui.beginMenu("Menu"))
        {
            ui.menuItem("(demo)");
            ui.menuSeparator();
            ui.menuItem("New");
            // Os mesmos atalhos do demo, agora desenhados pelo menuItem.
            ui.menuItem("Open", ig::StringView("Ctrl+O"));
            // O "Open Recent" do demo, com os nomes dos ficheiros.
            if (ui.beginSubMenu("Open Recent"))
            {
                ui.menuItem("fish_hat.c");
                ui.menuItem("fish_hat.inl");
                ui.menuItem("fish_hat.h");
                ui.endSubMenu();
            }
            ui.menuItem("Save", ig::StringView("Ctrl+S"));
            ui.menuItem("Save As..");
            ui.menuSeparator();
            // O "Options" do demo: um menu com widgets lá dentro (um child a rolar,
            // um checkbox, um slider, um input, um combo). Antes isto não cabia no
            // iGUI - o popup de um menu não era um contentor de layout.
            if (ui.beginSubMenu("Options"))
            {
                gallery::State& shared = g_panel.shared;
                bool enabled = shared.flag[0];
                if (ui.menuCheckbox("Enabled", enabled)) shared.flag[0] = enabled;
                if (ui.beginChild("child", 60.0f))
                {
                    char scrolling[32];
                    for (int i = 0; i < 10; ++i)
                    {
                        snprintf(scrolling, sizeof(scrolling), "Scrolling Text %d", i);
                        ui.label(ig::StringView(scrolling, strlen(scrolling)));
                        item();
                    }
                    ui.endChild();
                }
                item();
                ui.sliderFloat("Value", shared.f1, 0.0f, 1.0f);
                item();
                ui.inputFloat("Input", shared.f1);
                item();
                ui.comboBox("Combo", shared.combo, ig::Span<const ig::StringView>(kItems5, 5));
                item();
                ui.endSubMenu();
            }
            ui.menuItem("Quit", ig::StringView("Alt+F4"));
            ui.endMenu();
        }
        if (ui.beginMenu("Examples"))
        {
            gallery::reportGap("Menu", "os ~20 apps de exemplo do demo (Main menu bar, "
                                       "Assets Browser, Documents, Log, Property "
                                       "editor, Simple layout, Auto-resizing window, ...)");
            ui.menuItem("Main menu bar");
            if (ui.menuItem("Console")) g_panel.showConsole = true;
            ui.menuItem("Documents");
            ui.menuItem("Property editor");
            ui.endMenu();
        }
        if (ui.beginMenu("Tools"))
        {
            // As janelas do demo: abrem-se por fora da janela do demo, como lá (o
            // menu diz "Metrics/Debugger", "Style Editor" e "About").
            // Abrir é isto; fechar é o "x" da própria janela (como no demo, em que
            // o p_open é que manda): por isso um item não é um interruptor.
            if (ui.menuItem("Metrics/Debugger")) g_panel.showMetrics = true;
            if (ui.menuItem("Debug Log")) g_panel.showDebugLog = true;
            if (ui.menuItem("ID Stack Tool")) g_panel.showIdStack = true;
            if (ui.menuItem("Font Atlas")) g_panel.showFontInspector = true;
            if (ui.menuItem("Style Editor")) g_panel.showStyleEditor = true;
            if (ui.menuItem("About Dear iGUI")) g_panel.showAbout = true;
            item();
            gallery::reportGap("Menu", "o Item Picker e as debug options do Tools");
            ui.endMenu();
        }
        ui.beginMenu("Help");
        ui.endMenu();
        ui.endMenuBar();
    }

    if (ui.beginChild("demo", ui.availableHeight(), false))
    {
        gallery::State& s = g_panel.shared;
        const gallery::Section* list = gallery::sections();
        // Com o --only desenha-se só a secção pedida, e sem o header dela: é uma
        // secção sozinha no topo, para comparar com o lado do ImGui.
        if (g_onlySection >= 0)
        {
            for (int i = 0; i < gallery::sectionCount(); ++i)
            {
                if (static_cast<int>(list[i]) == g_onlySection)
                {
                    section(ui, list[i], s);
                    break;
                }
            }
            ui.endChild();
            ui.endWindow();
            stats.items = g_panel.widgets;
            stats.gaps = gallery::gapCount();
            return stats;
        }
        // A primeira linha do ShowDemoWindow, fora das secções (é o Text com a
        // versão do ImGui que está a ser espelhada).
        ui.label(ig::StringView(gallery::gHelloLine));
        item();
        bool widgetsOpen = false;
        for (int i = 0; i < gallery::sectionCount(); ++i)
        {
            const gallery::Section current = list[i];
            const int index = static_cast<int>(current);
            if (gallery::insideWidgets(current))
            {
                if (current == gallery::Section::WidgetsBasic)
                {
                    // Uma vez por frame, como o CollapsingHeader("Widgets") do
                    // demo, que tambem e desenhado antes das suas sub-seccoes.
                    widgetsOpen = ui.collapsingHeader("Widgets", g_panel.topOpen[index]);
                    item();
                    if (widgetsOpen) ui.indent();
                }
                if (!widgetsOpen) continue;
                if (ui.treeNode(gallery::sectionName(current), g_panel.subOpen[index]))
                    section(ui, current, s);
                else
                    item();
                continue;
            }

            if (ui.collapsingHeader(gallery::sectionName(current), g_panel.topOpen[index]))
                section(ui, current, s);
            else
                item();
        }
        if (widgetsOpen) ui.unindent();
        ui.endChild();
    }
    if (pushedFace)
    {
        ui.popStyleVar();
        ui.popFont();
    }
    ui.endWindow();

    // As janelas do Tools sao submetidas depois da janela do demo (e por isso ficam
    // por cima dela, como no demo), e so por isso: quem as abriu foi o menu Tools.
    // Levam um frame a pegar no tema, tal como no demo, porque o que o Style Editor
    // escreve so vale para o que for submetido a seguir.
    if (g_panel.showStyleEditor) styleEditorWindow(ui);
    if (g_panel.showMetrics) metricsWindow(ui);
    if (g_panel.showDebugLog) ui.debugLogWindow(&g_panel.showDebugLog);
    ui.idStackWindow(&g_panel.showIdStack);
    if (g_panel.showFontInspector && g_atlas)
    {
        static ig::FontInspector inspector;
        ig::Context::WindowOptions options;
        options.saveSettings = false;
        options.scroll = true;
        if (ui.beginWindow("Font Atlas", ig::Rect(30.0f, 110.0f, 510.0f, 680.0f), options,
                    &g_panel.showFontInspector))
        {
            inspector.drawEditable(ui, *g_atlas);
            ui.endWindow();
        }
    }
    if (g_panel.showConsole) consoleWindow(ui);
    if (g_panel.showAbout) aboutWindow(ui);

    stats.items = g_panel.widgets;
    stats.gaps = gallery::gapCount();
    return stats;
}

} // namespace igui_gallery
