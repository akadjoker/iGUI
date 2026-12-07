#include "DockPanel.hpp"
#include "WidgetSerializer.hpp"
#include "BasicWidgets.hpp"
#include "InputWidgets.hpp"
#include "LayoutWidgets.hpp"
#include "ToolBar.hpp"
#include "Widgets.hpp"
#include "pch.hpp"

// ═════════════════════════════════════════════════════════════════════════════
//  Registry
// ═════════════════════════════════════════════════════════════════════════════

ct::HashMap<String, WidgetSerializer::WidgetFactory>& WidgetSerializer::factories()
{
    static ct::HashMap<String, WidgetFactory> map;
    return map;
}

void WidgetSerializer::registerType(const String& typeName, WidgetFactory factory)
{
    factories()[typeName] = std::move(factory);
}

// ═════════════════════════════════════════════════════════════════════════════
//  Type name from widget (serializable types only, most derived first)
// ═════════════════════════════════════════════════════════════════════════════

namespace
{

struct SerializableType
{
    void* classPtr;
    const char* name;
};

template<typename T>
SerializableType serializableType()
{
    return { T::classPtrStatic(), T::typeNameStatic() };
}

} // namespace

String WidgetSerializer::typeName(const Widget* w)
{
    static const SerializableType types[] = {
        serializableType<ImageView>(),
        serializableType<ScrollView>(),
        serializableType<ScrollBar>(),
        serializableType<Canvas>(),
        serializableType<ProgressBar>(),
        serializableType<Slider>(),
        serializableType<ComboBox>(),
        serializableType<ListWidget>(),
        serializableType<ListBox>(),
        serializableType<RadioButton>(),
        serializableType<Switch>(),
        serializableType<CheckBox>(),
        serializableType<Button>(),
        serializableType<Line>(),
        serializableType<Spacer>(),
        serializableType<Label>(),
        serializableType<Panel>(),
        serializableType<StatusBar>(),
        serializableType<Collapsible>(),
        serializableType<StackLayout>(),
        serializableType<FormLayout>(),
        serializableType<FlowLayout>(),
        serializableType<Overlay>(),
        serializableType<Splitter>(),
        serializableType<GridLayout>(),
        serializableType<BorderLayout>(),
        serializableType<BoxLayout>(),
        serializableType<TabLayout>(),
        serializableType<AnchorLayout>(),
        serializableType<SideTabBar>(),
        serializableType<ToolBar>(),
    };
    if (!w) return "Widget";
    for (const auto& type: types)
        if (w->isClassPtr(type.classPtr)) return type.name;
    return "Widget";
}

// ═════════════════════════════════════════════════════════════════════════════
//  JSON helpers for Color, Rect, Edges, Align, etc.
// ═════════════════════════════════════════════════════════════════════════════

template<typename T>
static T jsonValue(const json& value);

template<>
bool jsonValue<bool>(const json& value)
{
    return value.as_bool();
}

template<>
int jsonValue<int>(const json& value)
{
    return static_cast<int>(value.as_int());
}

template<>
uint8_t jsonValue<uint8_t>(const json& value)
{
    return static_cast<uint8_t>(value.as_uint());
}

template<>
float jsonValue<float>(const json& value)
{
    return static_cast<float>(value.as_double());
}

template<>
String jsonValue<String>(const json& value)
{
    return value.is_string() ? String(value.str()) : String();
}

template<typename T>
static T jsonValue(const json& value, T fallback)
{
    return value.is_null() ? fallback : jsonValue<T>(value);
}

template<typename... Values>
static json jsonArray(const Values&... values)
{
    json result = json::array();
    (result.push_back(json(values)), ...);
    return result;
}

static json colorToJson(const Color& c)
{
    return jsonArray(c.r, c.g, c.b, c.a);
}

static Color colorFromJson(const json& j)
{
    return Color(jsonValue<uint8_t>(j[0]), jsonValue<uint8_t>(j[1]), jsonValue<uint8_t>(j[2]),
            jsonValue<uint8_t>(j[3]));
}

static json edgesToJson(const Edges& e)
{
    return jsonArray(e.top, e.right, e.bottom, e.left);
}

static Edges edgesFromJson(const json& j)
{
    return Edges(jsonValue<float>(j[0]), jsonValue<float>(j[1]), jsonValue<float>(j[2]),
            jsonValue<float>(j[3]));
}

static const char* alignToStr(Align a)
{
    switch (a)
    {
        case Align::Start:
            return "Start";
        case Align::Center:
            return "Center";
        case Align::End:
            return "End";
        case Align::Fill:
            return "Fill";
    }
    return "Fill";
}

static Align alignFromStr(const String& s)
{
    if (s == "Start") return Align::Start;
    if (s == "Center") return Align::Center;
    if (s == "End") return Align::End;
    return Align::Fill;
}

static const char* mainAlignToStr(MainAlign a)
{
    switch (a)
    {
        case MainAlign::Start:
            return "Start";
        case MainAlign::Center:
            return "Center";
        case MainAlign::End:
            return "End";
        case MainAlign::SpaceBetween:
            return "SpaceBetween";
        case MainAlign::SpaceEvenly:
            return "SpaceEvenly";
    }
    return "Start";
}

static MainAlign mainAlignFromStr(const String& s)
{
    if (s == "Center") return MainAlign::Center;
    if (s == "End") return MainAlign::End;
    if (s == "SpaceBetween") return MainAlign::SpaceBetween;
    if (s == "SpaceEvenly") return MainAlign::SpaceEvenly;
    return MainAlign::Start;
}

static const char* textAlignToStr(TextAlign a)
{
    switch (a)
    {
        case TextAlign::LEFT:
            return "Left";
        case TextAlign::CENTER:
            return "Center";
        case TextAlign::RIGHT:
            return "Right";
        case TextAlign::JUSTIFY:
            return "Justify";
    }
    return "Left";
}

static TextAlign textAlignFromStr(const String& s)
{
    if (s == "Center") return TextAlign::CENTER;
    if (s == "Right") return TextAlign::RIGHT;
    return TextAlign::LEFT;
}

// ═════════════════════════════════════════════════════════════════════════════
//  Base properties (common to all widgets)
// ═════════════════════════════════════════════════════════════════════════════

json WidgetSerializer::serializeBase(const Widget* w)
{
    json j;
    j["type"] = typeName(w);

    if (!w->id().empty()) j["id"] = w->id();

    const auto& r = w->rect();
    if (r.x != 0 || r.y != 0 || r.w != 0 || r.h != 0) j["rect"] = jsonArray(r.x, r.y, r.w, r.h);

    if (!w->isVisible()) j["visible"] = false;

    if (!w->isEnabled()) j["enabled"] = false;

    const auto& m = w->margins();
    if (m.top != 0 || m.right != 0 || m.bottom != 0 || m.left != 0) j["margins"] = edgesToJson(m);

    if (w->layoutAlign() != Align::Fill) j["align"] = alignToStr(w->layoutAlign());

    if (w->stretch() != 0.0f) j["stretch"] = w->stretch();

    if (!w->tags().empty())
    {
        json tagArr = json::array();
        for (const auto& t: w->tags()) tagArr.push_back(t);
        j["tags"] = tagArr;
    }

    return j;
}

void WidgetSerializer::deserializeBase(const json& j, Widget* w)
{
    if (j.contains("id")) w->setId(jsonValue<String>(j["id"]));

    if (j.contains("rect") && j["rect"].is_array() && j["rect"].size() >= 4u)
    {
        const auto& r = j["rect"];
        w->setRect({ jsonValue<float>(r[0]), jsonValue<float>(r[1]), jsonValue<float>(r[2]),
            jsonValue<float>(r[3]) });
    }

    if (j.contains("visible")) w->setVisible(jsonValue<bool>(j["visible"]));

    if (j.contains("enabled")) w->setEnabled(jsonValue<bool>(j["enabled"]));

    if (j.contains("margins")) w->setMargins(edgesFromJson(j["margins"]));

    if (j.contains("align")) w->setLayoutAlign(alignFromStr(jsonValue<String>(j["align"])));

    if (j.contains("stretch")) w->setStretch(jsonValue<float>(j["stretch"]));

    if (j.contains("tags") && j["tags"].is_array())
        for (const auto& t: j["tags"].items()) w->addTag(jsonValue<String>(t));
}

// ═════════════════════════════════════════════════════════════════════════════
//  Children
// ═════════════════════════════════════════════════════════════════════════════

json WidgetSerializer::serializeChildren(const Widget* w)
{
    json arr = json::array();
    const auto* dock = widget_cast<DockPanel>(w);
    for (const auto* child : w->children())
        if (!dock || !dock->isSplitterFocus(child)) arr.push_back(save(child));
    return arr;
}

void WidgetSerializer::deserializeChildren(const json& j, Widget* w)
{
    if (!j.contains("children")) return;
    if (!j["children"].is_array()) return;
    for (const auto& cj: j["children"].items()) load(cj, w);
}

// ═════════════════════════════════════════════════════════════════════════════
//  Save (widget → JSON)
// ═════════════════════════════════════════════════════════════════════════════

json WidgetSerializer::save(const Widget* root)
{
    json j = serializeBase(root);
    const String type = typeName(root);

    if (type == "Label")
    {
        auto* w = static_cast<const Label*>(root);
        j["text"] = w->text();
        if (w->align() != TextAlign::LEFT) j["textAlign"] = textAlignToStr(w->align());
    }
    else if (type == "Spacer")
    {
        auto* w = static_cast<const Spacer*>(root);
        auto hint = w->sizeHint();
        if (hint.x > 0) j["size"] = hint.x;
    }
    else if (type == "Line")
    {
        auto* w = static_cast<const Line*>(root);
        if (w->thickness() != 1.0f) j["thickness"] = w->thickness();
        const auto& defC = Theme::instance().borderColor;
        if (w->color().r != defC.r || w->color().g != defC.g || w->color().b != defC.b ||
                w->color().a != defC.a)
            j["color"] = colorToJson(w->color());
    }
    else if (type == "Button")
    {
        auto* w = static_cast<const Button*>(root);
        j["text"] = w->text();
        if (w->align() != TextAlign::CENTER) j["textAlign"] = textAlignToStr(w->align());
    }
    else if (type == "Panel")
    {
        auto* w = static_cast<const Panel*>(root);
        const auto& bg = w->bgColor();
        const auto& def = Theme::instance().panelColor;
        if (bg.r != def.r || bg.g != def.g || bg.b != def.b || bg.a != def.a)
            j["bgColor"] = colorToJson(bg);
    }
    else if (type == "CheckBox")
    {
        auto* w = static_cast<const CheckBox*>(root);
        j["text"] = w->text();
        if (w->isChecked()) j["checked"] = true;
    }
    else if (type == "RadioButton")
    {
        auto* w = static_cast<const RadioButton*>(root);
        j["text"] = w->text();
        if (w->isSelected()) j["selected"] = true;
    }
    else if (type == "Switch")
    {
        auto* w = static_cast<const Switch*>(root);
        j["text"] = w->text();
        if (w->isOn()) j["on"] = true;
    }
    else if (type == "ListBox")
    {
        auto* w = static_cast<const ListBox*>(root);
        json arr = json::array();
        for (int i = 0; i < w->itemCount(); ++i) arr.push_back(w->itemText(i));
        j["items"] = arr;
        if (w->selectedIndex() >= 0) j["selected"] = w->selectedIndex();
    }
    else if (type == "ComboBox")
    {
        auto* w = static_cast<const ComboBox*>(root);
        json arr = json::array();
        for (int i = 0; i < w->itemCount(); ++i) arr.push_back(w->itemText(i));
        j["items"] = arr;
        if (w->selectedIndex() >= 0) j["selected"] = w->selectedIndex();
    }
    else if (type == "ListWidget")
    {
        auto* w = static_cast<const ListWidget*>(root);
        if (w->selectedIndex() >= 0) j["selected"] = w->selectedIndex();
    }
    else if (type == "Slider")
    {
        auto* w = static_cast<const Slider*>(root);
        j["min"] = w->minValue();
        j["max"] = w->maxValue();
        j["value"] = w->value();
        if (w->orientation() == LayoutDir::Vertical) j["orientation"] = "Vertical";
    }
    else if (type == "ProgressBar")
    {
        auto* w = static_cast<const ProgressBar*>(root);
        j["min"] = w->minValue();
        j["max"] = w->maxValue();
        j["value"] = w->value();
        if (w->orientation() == LayoutDir::Vertical) j["orientation"] = "Vertical";
        if (!w->text().empty()) j["text"] = w->text();
        if (w->textAlign() != TextAlign::CENTER) j["textAlign"] = textAlignToStr(w->textAlign());
        const Color defBar(140, 140, 145, 255);
        if (w->barColor().r != defBar.r || w->barColor().g != defBar.g ||
                w->barColor().b != defBar.b || w->barColor().a != defBar.a)
            j["barColor"] = colorToJson(w->barColor());
    }
    else if (type == "ScrollBar")
    {
        // ScrollBar: orientation stored, value serialized
        // contentSize/viewSize are typically set by ScrollView, not serialized
        auto* w = static_cast<const ScrollBar*>(root);
        j["value"] = w->value();
        if (w->maxValue() > 0) j["maxValue"] = w->maxValue();
    }
    else if (type == "ScrollView")
    {
        auto* w = static_cast<const ScrollView*>(root);
        if (w->scrollX() != 0) j["scrollX"] = w->scrollX();
        if (w->scrollY() != 0) j["scrollY"] = w->scrollY();
    }
    else if (type == "Canvas")
    {
        auto* w = static_cast<const Canvas*>(root);
        const auto& bg = w->bgColor();
        const auto& def = Theme::instance().panelColor;
        if (bg.r != def.r || bg.g != def.g || bg.b != def.b || bg.a != def.a)
            j["bgColor"] = colorToJson(bg);
    }
    else if (type == "ImageView")
    {
        auto* w = static_cast<const ImageView*>(root);
        if (w->offsetX() != 0 || w->offsetY() != 0)
            j["offset"] = jsonArray(w->offsetX(), w->offsetY());
    }
    else if (type == "GridLayout")
    {
        auto* w = static_cast<const GridLayout*>(root);
        j["cols"] = w->cols();
        j["spacingH"] = w->spacingH();
        j["spacingV"] = w->spacingV();
        const auto& p = w->padding();
        if (p.top != 0 || p.right != 0 || p.bottom != 0 || p.left != 0)
            j["padding"] = edgesToJson(p);
    }
    else if (type == "StatusBar")
    {
        auto* w = static_cast<const StatusBar*>(root);
        j["bgColor"] = colorToJson(w->bgColor());
        j["spacing"] = w->spacing();
        if (!w->text().empty()) j["text"] = w->text();
    }
    else if (type == "Collapsible")
    {
        auto* w = static_cast<const Collapsible*>(root);
        j["title"] = w->title();
        j["expanded"] = w->isExpanded();
        j["headerHeight"] = w->headerHeight();
        j["contentPadding"] = w->contentPadding();
        j["contentSpacing"] = w->contentSpacing();
        if (w->headerColor().a > 0) j["headerColor"] = colorToJson(w->headerColor());
    }
    else if (type == "StackLayout")
    {
        auto* w = static_cast<const StackLayout*>(root);
        j["currentIndex"] = w->currentIndex();
    }
    else if (type == "FormLayout")
    {
        auto* w = static_cast<const FormLayout*>(root);
        j["labelWidth"] = w->labelWidth();
        j["spacingH"] = w->spacingH();
        j["spacingV"] = w->spacingV();
        const auto& p = w->padding();
        if (p.top != 0 || p.right != 0 || p.bottom != 0 || p.left != 0)
            j["padding"] = edgesToJson(p);
    }
    else if (type == "FlowLayout")
    {
        auto* w = static_cast<const FlowLayout*>(root);
        j["spacingH"] = w->spacingH();
        j["spacingV"] = w->spacingV();
        const auto& p = w->padding();
        if (p.top != 0 || p.right != 0 || p.bottom != 0 || p.left != 0)
            j["padding"] = edgesToJson(p);
    }
    else if (type == "Splitter")
    {
        auto* w = static_cast<const Splitter*>(root);
        j["dir"] = (w->dir() == LayoutDir::Horizontal) ? "Horizontal" : "Vertical";
        j["ratio"] = w->ratio();
        j["handleSize"] = w->handleSize();
        j["minSize"] = w->minSize();
        if (w->isCollapsible(0)) j["firstCollapsible"] = true;
        if (w->isCollapsible(1)) j["secondCollapsible"] = true;
        if (w->isCollapsed(0) || w->isCollapsed(1))
        {
            j["collapsed"] = w->isCollapsed(0) ? 0 : 1;
            if (w->restoreSize_ >= 0.0f) j["restoreSize"] = w->restoreSize_;
        }
    }
    else if (type == "BorderLayout")
    {
        auto* w = static_cast<const BorderLayout*>(root);
        j["spacing"] = w->spacing();
        const auto& p = w->padding();
        if (p.top != 0 || p.right != 0 || p.bottom != 0 || p.left != 0)
            j["padding"] = edgesToJson(p);
        const char* regionNames[] = { "topSize", "bottomSize", "leftSize", "rightSize",
            "centerSize" };
        for (int i = 0; i < 5; ++i)
        {
            float s = w->regionSize(static_cast<BorderRegion>(i));
            if (s != 0) j[regionNames[i]] = s;
        }
    }
    else if (type == "BoxLayout")
    {
        auto* w = static_cast<const BoxLayout*>(root);
        j["dir"] = (w->dir() == LayoutDir::Horizontal) ? "Horizontal" : "Vertical";
        j["spacing"] = w->spacing();
        const auto& p = w->padding();
        if (p.top != 0 || p.right != 0 || p.bottom != 0 || p.left != 0)
            j["padding"] = edgesToJson(p);
        if (w->mainAlign() != MainAlign::Start) j["mainAlign"] = mainAlignToStr(w->mainAlign());
    }
    else if (type == "TabLayout")
    {
        auto* w = static_cast<const TabLayout*>(root);
        if (w->tabPosition() == TabPosition::Bottom) j["tabPosition"] = "Bottom";
        else if (w->tabPosition() == TabPosition::Left)
            j["tabPosition"] = "Left";
        else if (w->tabPosition() == TabPosition::Right)
            j["tabPosition"] = "Right";
        if (w->tabsClosable()) j["closable"] = true;
        j["tabBarSize"] = w->tabBarSize();
    }
    else if (type == "AnchorLayout")
    {
        auto* w = static_cast<const AnchorLayout*>(root);
        const auto& p = w->padding();
        if (p.top != 0 || p.right != 0 || p.bottom != 0 || p.left != 0)
            j["padding"] = edgesToJson(p);
    }
    else if (type == "SideTabBar")
    {
        auto* w = static_cast<const SideTabBar*>(root);
        if (w->side() == SideTabBar::Side::Right) j["side"] = "Right";
        if (!w->collapsible()) j["collapsible"] = false;
        if (!w->showLabels()) j["showLabels"] = false;
        if (w->coloredIcons()) j["coloredIcons"] = true;
        if (w->railWidth() > 0.0f) j["railWidth"] = w->railWidth();
        j["buttonHeight"] = w->buttonHeight();
        j["iconSize"] = w->iconSize();
        j["pageWidth"] = w->pageWidth();
        j["currentIndex"] = w->currentIndex();
        // The children are the pages' contents, saved with their page so the
        // icon, label and state come back attached to the right widget.
        json pages = json::array();
        for (int i = 0; i < w->pageCount(); ++i)
        {
            json pj = json::object();
            pj["icon"] = static_cast<int>(w->pageIcon(i));
            pj["label"] = w->pageLabel(i);
            if (!w->pageTooltip(i).empty()) pj["tooltip"] = w->pageTooltip(i);
            if (!w->isPageEnabled(i)) pj["enabled"] = false;
            if (!w->isPageVisible(i)) pj["visible"] = false;
            if (w->pageBadge(i)) pj["badge"] = true;
            if (const Widget* content = w->pageWidget(i)) pj["content"] = save(content);
            pages.push_back(pj);
        }
        j["pages"] = pages;
        return j;
    }

    else if (type == "ToolBar")
    {
        auto* w = static_cast<const ToolBar*>(root);
        if (w->coloredIcons()) j["coloredIcons"] = true;
        if (!w->bottomBorder()) j["bottomBorder"] = false;
        if (!w->isDraggable()) j["draggable"] = false;
        j["buttonSize"] = w->buttonSize();
        j["iconPadding"] = w->iconPadding();
        j["spacing"] = w->spacing();
        // The items, in the order they are drawn (a drag may have moved them). What is left out is what a file cannot
        // hold: the sprite sheet (image or texture, and its cell size), the images registered at run time (only the
        // built-in icons survive, as in the SideTabBar) and the connections to buttonClicked and toggleChanged. The id of
        // every item is saved (a bar that had items removed or dragged has ids that are not 1, 2, 3 in this order): a file
        // without them (saved before round 6) is loaded with the ids given again, from 1, in the order of the list.
        json items = json::array();
        for (int i = 0; i < w->itemCount(); ++i)
        {
            const int id = w->itemIdAt(i);
            json ij = json::object();
            ij["id"] = id;
            const ToolBar::ItemType kind = w->itemType(id);
            ij["type"] = kind == ToolBar::ItemType::Toggle ? "Toggle"
                    : kind == ToolBar::ItemType::Separator ? "Separator"
                    : kind == ToolBar::ItemType::Spacer    ? "Spacer"
                                                           : "Button";
            if (kind == ToolBar::ItemType::Button || kind == ToolBar::ItemType::Toggle)
            {
                if (w->itemCell(id) >= 0) ij["cell"] = w->itemCell(id);
                else
                    ij["icon"] = static_cast<int>(w->itemIcon(id));
                if (!w->itemTooltip(id).empty()) ij["tooltip"] = w->itemTooltip(id);
                if (!w->isItemEnabled(id)) ij["enabled"] = false;
                if (kind == ToolBar::ItemType::Toggle && w->isItemChecked(id)) ij["checked"] = true;
            }
            if (!w->isItemVisible(id)) ij["visible"] = false;
            if (!w->isItemDraggable(id)) ij["draggable"] = false;
            items.push_back(ij);
        }
        j["items"] = items;
        return j;
    }

    if (!root->children().empty()) j["children"] = serializeChildren(root);

    return j;
}

// ═════════════════════════════════════════════════════════════════════════════
//  File I/O — uses IO callbacks (no SDL dependency)
// ═════════════════════════════════════════════════════════════════════════════

bool WidgetSerializer::saveToFile(const Widget* root, const String& path)
{
    auto& io = ig::retained::GetIO();
    if (!io.writeFile)
    {
        fprintf(stderr, "WidgetSerializer: writeFile callback not set\n");
        return false;
    }
    json j = save(root);
    return io.writeFile(path, j.dump(2));
}

// ═════════════════════════════════════════════════════════════════════════════
//  Load (JSON → widget)
// ═════════════════════════════════════════════════════════════════════════════

Widget* WidgetSerializer::load(const json& j, Widget* parent)
{
    if (!j.contains("type")) return nullptr;

    String type = jsonValue<String>(j["type"]);
    auto& fmap = factories();
    WidgetFactory* factory = fmap.find(type);
    if (!factory)
    {
        fprintf(stderr, "WidgetSerializer: unknown type '%s'\n", type.c_str());
        return nullptr;
    }

    Widget* w = (*factory)(j, parent);
    if (!w) return nullptr;

    deserializeBase(j, w);
    deserializeChildren(j, w);
    return w;
}

Widget* WidgetSerializer::loadFromFile(const String& path, Widget* parent)
{
    auto& io = ig::retained::GetIO();
    if (!io.readFile)
    {
        fprintf(stderr, "WidgetSerializer: readFile callback not set\n");
        return nullptr;
    }

    String data = io.readFile(path);
    if (data.empty())
    {
        fprintf(stderr, "WidgetSerializer: cannot read '%s'\n", path.c_str());
        return nullptr;
    }

    json::Error error;
    json j = json::parse(data, &error);
    if (error)
    {
        fprintf(stderr, "WidgetSerializer: parse error in '%s' at %zu:%zu: %s\n", path.c_str(),
                error.line, error.column, error.message);
        return nullptr;
    }

    return load(j, parent);
}

// ═════════════════════════════════════════════════════════════════════════════
//  Built-in type factories
// ═════════════════════════════════════════════════════════════════════════════

void WidgetSerializer::registerBuiltinTypes()
{
    registerType("Widget",
            [](const json&, Widget* parent) -> Widget* { return parent->createChild<Widget>(); });

    registerType("Label",
            [](const json& j, Widget* parent) -> Widget*
            {
                String text = jsonValue<String>(j["text"], "");
                auto* w = parent->createChild<Label>(text);
                if (j.contains("textAlign"))
                    w->setAlign(textAlignFromStr(jsonValue<String>(j["textAlign"])));
                return w;
            });

    registerType("Spacer",
            [](const json& j, Widget* parent) -> Widget*
            {
                float size = jsonValue<float>(j["size"], 0.0f);
                return parent->createChild<Spacer>(size);
            });

    registerType("Line",
            [](const json& j, Widget* parent) -> Widget*
            {
                float thickness = jsonValue<float>(j["thickness"], 1.0f);
                auto* w = parent->createChild<Line>(thickness);
                if (j.contains("color")) w->setColor(colorFromJson(j["color"]));
                return w;
            });

    registerType("Button",
            [](const json& j, Widget* parent) -> Widget*
            {
                String text = jsonValue<String>(j["text"], "");
                auto* w = parent->createChild<Button>(text);
                if (j.contains("textAlign"))
                    w->setAlign(textAlignFromStr(jsonValue<String>(j["textAlign"])));
                return w;
            });

    registerType("Panel",
            [](const json& j, Widget* parent) -> Widget*
            {
                auto* w = parent->createChild<Panel>();
                if (j.contains("bgColor")) w->setBgColor(colorFromJson(j["bgColor"]));
                return w;
            });

    registerType("CheckBox",
            [](const json& j, Widget* parent) -> Widget*
            {
                String text = jsonValue<String>(j["text"], "");
                auto* w = parent->createChild<CheckBox>(text);
                if (j.contains("checked")) w->setChecked(jsonValue<bool>(j["checked"]));
                return w;
            });

    registerType("RadioButton",
            [](const json& j, Widget* parent) -> Widget*
            {
                String text = jsonValue<String>(j["text"], "");
                auto* w = parent->createChild<RadioButton>(text);
                if (j.contains("selected") && jsonValue<bool>(j["selected"])) w->setSelected(true);
                return w;
            });

    registerType("Switch",
            [](const json& j, Widget* parent) -> Widget*
            {
                String text = jsonValue<String>(j["text"], "");
                auto* w = parent->createChild<Switch>(text);
                if (j.contains("on")) w->setOn(jsonValue<bool>(j["on"]));
                return w;
            });

    registerType("ListBox",
            [](const json& j, Widget* parent) -> Widget*
            {
                auto* w = parent->createChild<ListBox>();
                if (j.contains("items") && j["items"].is_array())
                    for (const auto& item: j["items"].items()) w->addItem(jsonValue<String>(item));
                if (j.contains("selected")) w->setSelectedIndex(jsonValue<int>(j["selected"]));
                return w;
            });

    registerType("ComboBox",
            [](const json& j, Widget* parent) -> Widget*
            {
                auto* w = parent->createChild<ComboBox>();
                if (j.contains("items") && j["items"].is_array())
                    for (const auto& item: j["items"].items()) w->addItem(jsonValue<String>(item));
                if (j.contains("selected")) w->setSelectedIndex(jsonValue<int>(j["selected"]));
                return w;
            });

    registerType("ListWidget",
            [](const json& j, Widget* parent) -> Widget*
            {
                auto* w = parent->createChild<ListWidget>();
                if (j.contains("selected")) w->setSelectedIndex(jsonValue<int>(j["selected"]));
                return w;
            });

    registerType("Slider",
            [](const json& j, Widget* parent) -> Widget*
            {
                float minV = jsonValue<float>(j["min"], 0.0f);
                float maxV = jsonValue<float>(j["max"], 1.0f);
                float val = jsonValue<float>(j["value"], 0.5f);
                auto* w = parent->createChild<Slider>(minV, maxV, val);
                if (j.contains("orientation") && jsonValue<String>(j["orientation"]) == "Vertical")
                    w->setOrientation(LayoutDir::Vertical);
                return w;
            });

    registerType("ProgressBar",
            [](const json& j, Widget* parent) -> Widget*
            {
                float minV = jsonValue<float>(j["min"], 0.0f);
                float maxV = jsonValue<float>(j["max"], 1.0f);
                float val = jsonValue<float>(j["value"], 0.0f);
                auto* w = parent->createChild<ProgressBar>(minV, maxV, val);
                if (j.contains("orientation") && jsonValue<String>(j["orientation"]) == "Vertical")
                    w->setOrientation(LayoutDir::Vertical);
                if (j.contains("text")) w->setText(jsonValue<String>(j["text"]));
                if (j.contains("textAlign"))
                    w->setTextAlign(textAlignFromStr(jsonValue<String>(j["textAlign"])));
                if (j.contains("barColor")) w->setBarColor(colorFromJson(j["barColor"]));
                return w;
            });

    registerType("ScrollBar",
            [](const json& j, Widget* parent) -> Widget*
            {
                ScrollBarOrientation dir = ScrollBarOrientation::Vertical;
                if (j.contains("orientation") &&
                        jsonValue<String>(j["orientation"]) == "Horizontal")
                    dir = ScrollBarOrientation::Horizontal;
                auto* w = parent->createChild<ScrollBar>(dir);
                if (j.contains("value")) w->setValue(jsonValue<float>(j["value"]));
                return w;
            });

    registerType("ScrollView",
            [](const json& j, Widget* parent) -> Widget*
            {
                auto* w = parent->createChild<ScrollView>();
                if (j.contains("scrollX")) w->setScrollX(jsonValue<float>(j["scrollX"]));
                if (j.contains("scrollY")) w->setScrollY(jsonValue<float>(j["scrollY"]));
                return w;
            });

    registerType("Canvas",
            [](const json& j, Widget* parent) -> Widget*
            {
                auto* w = parent->createChild<Canvas>();
                if (j.contains("bgColor")) w->setBgColor(colorFromJson(j["bgColor"]));
                return w;
            });

    registerType("ImageView",
            [](const json& j, Widget* parent) -> Widget*
            {
                auto* w = parent->createChild<ImageView>();
                if (j.contains("offset"))
                {
                    const auto& o = j["offset"];
                    w->setOffset(jsonValue<float>(o[0]), jsonValue<float>(o[1]));
                }
                return w;
            });

    registerType("StatusBar",
            [](const json& j, Widget* parent) -> Widget*
            {
                auto* w = parent->createChild<StatusBar>();
                if (j.contains("bgColor")) w->setBgColor(colorFromJson(j["bgColor"]));
                if (j.contains("spacing")) w->setSpacing(jsonValue<float>(j["spacing"]));
                if (j.contains("text")) w->setText(jsonValue<String>(j["text"]));
                return w;
            });

    registerType("Collapsible",
            [](const json& j, Widget* parent) -> Widget*
            {
                String title = jsonValue<String>(j["title"], "");
                bool expanded = jsonValue<bool>(j["expanded"], true);
                auto* w = parent->createChild<Collapsible>(title, expanded);
                if (j.contains("headerHeight"))
                    w->setHeaderHeight(jsonValue<float>(j["headerHeight"]));
                if (j.contains("contentPadding"))
                    w->setContentPadding(jsonValue<float>(j["contentPadding"]));
                if (j.contains("contentSpacing"))
                    w->setContentSpacing(jsonValue<float>(j["contentSpacing"]));
                if (j.contains("headerColor")) w->setHeaderColor(colorFromJson(j["headerColor"]));
                return w;
            });

    registerType("BorderLayout",
            [](const json& j, Widget* parent) -> Widget*
            {
                auto* w = parent->createChild<BorderLayout>();
                if (j.contains("spacing")) w->setSpacing(jsonValue<float>(j["spacing"]));
                if (j.contains("padding")) w->setPadding(edgesFromJson(j["padding"]));
                const char* regionNames[] = { "topSize", "bottomSize", "leftSize", "rightSize",
                    "centerSize" };
                for (int i = 0; i < 5; ++i)
                {
                    if (j.contains(regionNames[i]))
                        w->setRegionSize(static_cast<BorderRegion>(i),
                                jsonValue<float>(j[regionNames[i]]));
                }
                return w;
            });

    registerType("GridLayout",
            [](const json& j, Widget* parent) -> Widget*
            {
                int cols = jsonValue<int>(j["cols"], 2);
                auto* w = parent->createChild<GridLayout>(cols);
                if (j.contains("spacingH") && j.contains("spacingV"))
                    w->setSpacing(jsonValue<float>(j["spacingH"]), jsonValue<float>(j["spacingV"]));
                else if (j.contains("spacing"))
                    w->setSpacing(jsonValue<float>(j["spacing"]));
                if (j.contains("padding")) w->setPadding(edgesFromJson(j["padding"]));
                return w;
            });

    registerType("StackLayout",
            [](const json& j, Widget* parent) -> Widget*
            {
                auto* w = parent->createChild<StackLayout>();
                if (j.contains("currentIndex"))
                    w->setCurrentIndex(jsonValue<int>(j["currentIndex"]));
                return w;
            });

    registerType("FormLayout",
            [](const json& j, Widget* parent) -> Widget*
            {
                auto* w = parent->createChild<FormLayout>();
                if (j.contains("labelWidth")) w->setLabelWidth(jsonValue<float>(j["labelWidth"]));
                if (j.contains("spacingH") && j.contains("spacingV"))
                    w->setSpacing(jsonValue<float>(j["spacingH"]), jsonValue<float>(j["spacingV"]));
                if (j.contains("padding")) w->setPadding(edgesFromJson(j["padding"]));
                return w;
            });

    registerType("FlowLayout",
            [](const json& j, Widget* parent) -> Widget*
            {
                auto* w = parent->createChild<FlowLayout>();
                if (j.contains("spacingH") && j.contains("spacingV"))
                    w->setSpacing(jsonValue<float>(j["spacingH"]), jsonValue<float>(j["spacingV"]));
                if (j.contains("padding")) w->setPadding(edgesFromJson(j["padding"]));
                return w;
            });

    registerType("Overlay",
            [](const json& j, Widget* parent) -> Widget*
            {
                (void) j;
                return parent->createChild<Overlay>();
            });

    registerType("Splitter",
            [](const json& j, Widget* parent) -> Widget*
            {
                LayoutDir dir = LayoutDir::Horizontal;
                if (j.contains("dir") && jsonValue<String>(j["dir"]) == "Vertical")
                    dir = LayoutDir::Vertical;
                auto* w = parent->createChild<Splitter>(dir);
                if (j.contains("ratio")) w->setRatio(jsonValue<float>(j["ratio"]));
                if (j.contains("handleSize")) w->setHandleSize(jsonValue<float>(j["handleSize"]));
                if (j.contains("minSize")) w->setMinSize(jsonValue<float>(j["minSize"]));
                if (j.contains("firstCollapsible"))
                    w->setCollapsible(0, jsonValue<bool>(j["firstCollapsible"]));
                if (j.contains("secondCollapsible"))
                    w->setCollapsible(1, jsonValue<bool>(j["secondCollapsible"]));
                if (j.contains("collapsed"))
                {
                    w->setCollapsed(jsonValue<int>(j["collapsed"]), true);
                    if (j.contains("restoreSize")) w->restoreSize_ = jsonValue<float>(j["restoreSize"]);
                }
                return w;
            });

    registerType("BoxLayout",
            [](const json& j, Widget* parent) -> Widget*
            {
                LayoutDir dir = LayoutDir::Vertical;
                if (j.contains("dir"))
                {
                    String d = jsonValue<String>(j["dir"]);
                    if (d == "Horizontal") dir = LayoutDir::Horizontal;
                }
                auto* w = parent->createChild<BoxLayout>(dir);
                if (j.contains("spacing")) w->setSpacing(jsonValue<float>(j["spacing"]));
                if (j.contains("padding")) w->setPadding(edgesFromJson(j["padding"]));
                if (j.contains("mainAlign"))
                    w->setMainAlign(mainAlignFromStr(jsonValue<String>(j["mainAlign"])));
                return w;
            });

    registerType("TabLayout",
            [](const json& j, Widget* parent) -> Widget*
            {
                auto* w = parent->createChild<TabLayout>();
                if (j.contains("tabPosition"))
                {
                    String p = jsonValue<String>(j["tabPosition"]);
                    if (p == "Bottom") w->setTabPosition(TabPosition::Bottom);
                    else if (p == "Left")
                        w->setTabPosition(TabPosition::Left);
                    else if (p == "Right")
                        w->setTabPosition(TabPosition::Right);
                }
                if (j.contains("closable")) w->setTabsClosable(jsonValue<bool>(j["closable"]));
                if (j.contains("tabBarSize")) w->setTabBarSize(jsonValue<float>(j["tabBarSize"]));
                return w;
            });

    registerType("SideTabBar",
            [](const json& j, Widget* parent) -> Widget*
            {
                auto* w = parent->createChild<SideTabBar>();
                if (j.contains("side") && jsonValue<String>(j["side"]) == "Right")
                    w->setSide(SideTabBar::Side::Right);
                if (j.contains("collapsible")) w->setCollapsible(jsonValue<bool>(j["collapsible"]));
                if (j.contains("showLabels")) w->setShowLabels(jsonValue<bool>(j["showLabels"]));
                if (j.contains("coloredIcons")) w->setColoredIcons(jsonValue<bool>(j["coloredIcons"]));
                if (j.contains("railWidth")) w->setRailWidth(jsonValue<float>(j["railWidth"]));
                if (j.contains("buttonHeight"))
                    w->setButtonHeight(jsonValue<float>(j["buttonHeight"]));
                if (j.contains("iconSize")) w->setIconSize(jsonValue<float>(j["iconSize"]));
                if (j.contains("pageWidth")) w->setPageWidth(jsonValue<float>(j["pageWidth"]));
                if (j.contains("pages") && j["pages"].is_array())
                {
                    for (const auto& pj: j["pages"].items())
                    {
                        // The content is loaded under the bar first; addPageWidget
                        // then adopts it instead of adding it a second time.
                        Widget* content = pj.contains("content") ? load(pj["content"], w) : nullptr;
                        IconId icon = IconId::None;
                        if (pj.contains("icon"))
                        {
                            // Only the built-in icons survive a save: image icons
                            // are textures registered at run time.
                            const int raw = jsonValue<int>(pj["icon"]);
                            if (raw > 0 && raw < static_cast<int>(IconId::COUNT))
                                icon = static_cast<IconId>(raw);
                        }
                        String label;
                        if (pj.contains("label")) label = jsonValue<String>(pj["label"]);
                        const int index = w->addPageWidget(icon, label, content);
                        if (pj.contains("tooltip"))
                            w->setPageTooltip(index, jsonValue<String>(pj["tooltip"]));
                        if (pj.contains("enabled"))
                            w->setPageEnabled(index, jsonValue<bool>(pj["enabled"]));
                        if (pj.contains("visible"))
                            w->setPageVisible(index, jsonValue<bool>(pj["visible"]));
                        if (pj.contains("badge"))
                            w->setPageBadge(index, jsonValue<bool>(pj["badge"]));
                    }
                }
                if (j.contains("currentIndex"))
                    w->setCurrentIndex(jsonValue<int>(j["currentIndex"]));
                return w;
            });

    registerType("ToolBar",
            [](const json& j, Widget* parent) -> Widget*
            {
                auto* w = parent->createChild<ToolBar>();
                if (j.contains("coloredIcons")) w->setColoredIcons(jsonValue<bool>(j["coloredIcons"]));
                if (j.contains("bottomBorder")) w->setBottomBorder(jsonValue<bool>(j["bottomBorder"]));
                if (j.contains("draggable")) w->setDraggable(jsonValue<bool>(j["draggable"]));
                // (a file can hold any number: the sizes are kept to what a bar can use)
                if (j.contains("buttonSize")) w->setButtonSize(Math::sane(jsonValue<float>(j["buttonSize"]), w->buttonSize(), 1.0f, 1000.0f));
                if (j.contains("iconPadding")) w->setIconPadding(Math::sane(jsonValue<float>(j["iconPadding"]), w->iconPadding(), 0.0f, 1000.0f));
                if (j.contains("spacing")) w->setSpacing(Math::sane(jsonValue<float>(j["spacing"]), w->spacing(), 0.0f, 1000.0f));
                if (j.contains("items") && j["items"].is_array())
                {
                    for (const auto& ij: j["items"].items())
                    {
                        const String kind = ij.contains("type") ? jsonValue<String>(ij["type"]) : String("Button");
                        const String tooltip = ij.contains("tooltip") ? jsonValue<String>(ij["tooltip"]) : String();
                        const bool toggle = kind == "Toggle";
                        const bool checked = toggle && ij.contains("checked") && jsonValue<bool>(ij["checked"]);
                        // the id the item was saved with (none, or one that cannot be: the next one)
                        int wantedId = -1;
                        if (ij.contains("id"))
                        {
                            const long long raw = static_cast<long long>(ij["id"].as_int(-1));
                            wantedId = raw >= 1 && raw < (1ll << 30) ? static_cast<int>(raw) : -1;
                        }
                        int id = -1;
                        if (kind == "Separator") id = w->addItemWithId(wantedId, ToolBar::ItemType::Separator);
                        else if (kind == "Spacer")
                            id = w->addItemWithId(wantedId, ToolBar::ItemType::Spacer);
                        else
                        {
                            const ToolBar::ItemType itemType = toggle ? ToolBar::ItemType::Toggle : ToolBar::ItemType::Button;
                            if (ij.contains("cell"))
                                id = w->addItemWithId(wantedId, itemType, jsonValue<int>(ij["cell"]), IconId::None, tooltip, checked);
                            else
                            {
                                // Only the built-in icons survive a save: image icons are textures registered at run time.
                                IconId icon = IconId::None;
                                if (ij.contains("icon"))
                                {
                                    const int raw = jsonValue<int>(ij["icon"]);
                                    if (raw > 0 && raw < static_cast<int>(IconId::COUNT)) icon = static_cast<IconId>(raw);
                                }
                                id = w->addItemWithId(wantedId, itemType, -1, icon, tooltip, checked);
                            }
                        }
                        if (ij.contains("enabled")) w->setItemEnabled(id, jsonValue<bool>(ij["enabled"]));
                        if (ij.contains("visible")) w->setItemVisible(id, jsonValue<bool>(ij["visible"]));
                        if (ij.contains("draggable")) w->setItemDraggable(id, jsonValue<bool>(ij["draggable"]));
                    }
                }
                return w;
            });

    registerType("AnchorLayout",
            [](const json& j, Widget* parent) -> Widget*
            {
                auto* w = parent->createChild<AnchorLayout>();
                if (j.contains("padding")) w->setPadding(edgesFromJson(j["padding"]));
                return w;
            });
}
