
#include "WidgetSerializer.hpp"
#include "AppWidgets.hpp"
#include "AssetBrowser.hpp"
#include "AudioWidgets.hpp"
#include "AutomotiveWidgets.hpp"
#include "BasicWidgets.hpp"
#include "BusyIndicator.hpp"
#include "ChartWidget.hpp"
#include "ChartWidgets.hpp"
#include "CodeEditor.hpp"
#include "ComboBox.hpp"
#include "ConsoleWidget.hpp"
#include "DataWidgets.hpp"
#include "DockPanel.hpp"
#include "GizmoWidgets.hpp"
#include "ImageWorkspace.hpp"
#include "InputWidgets.hpp"
#include "LayoutWidgets.hpp"
#include "MenuWidgets.hpp"
#include "NodeEditor.hpp"
#include "PlotChart.hpp"
#include "RangeSlider.hpp"
#include "ScrollWidgets.hpp"
#include "ShortcutEdit.hpp"
#include "SideTabBar.hpp"
#include "SpinSlider.hpp"
#include "StateMachineEditor.hpp"
#include "StudioWidgets.hpp"
#include "TextInputWidgets.hpp"
#include "ThumbnailGrid.hpp"
#include "Timeline.hpp"
#include "TitleBar.hpp"
#include "ToolBar.hpp"
#include "TreePropertyColorWidgets.hpp"
#include "ViewWidgets.hpp"
#include "Widgets.hpp"
#include "pch.hpp"

ct::HashMap<String, WidgetSerializer::WidgetFactory>& WidgetSerializer::factories()
{
    static ct::HashMap<String, WidgetFactory> map;
    return map;
}

ct::HashMap<String, WidgetSerializer::WidgetSaver>& WidgetSerializer::savers()
{
    static ct::HashMap<String, WidgetSaver> map;
    return map;
}

void WidgetSerializer::registerType(const String& typeName, WidgetFactory factory)
{
    factories()[typeName] = ct::detail::move(factory);
}

void WidgetSerializer::registerType(const String& typeName, WidgetFactory factory, WidgetSaver saver)
{
    factories()[typeName] = ct::detail::move(factory);
    savers()[typeName] = ct::detail::move(saver);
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
    return Math::sane(static_cast<float>(value.as_double()), 0.0f, -1e9f, 1e9f); // (a file can hold any number)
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

// ═════════════════════════════════════════════════════════════════════════════
//  One value to and from JSON. What a file holds that is not such a value leaves the widget as it was.
// ═════════════════════════════════════════════════════════════════════════════

namespace ig
{
namespace retained
{
namespace
{

const char* const kDirs[] = { "Vertical", "Horizontal" };
const char* const kBarDirs[] = { "Horizontal", "Vertical" };
const char* const kAligns[] = { "Start", "Center", "End", "Fill" };
const char* const kMainAligns[] = { "Start", "Center", "End", "SpaceBetween", "SpaceEvenly" };
const char* const kTextAligns[] = { "Left", "Center", "Right", "Justify" };
const char* const kSides[] = { "Left", "Right" };
const char* const kTabSides[] = { "Top", "Bottom", "Left", "Right" };
const char* const kRegions[] = { "Top", "Bottom", "Left", "Right", "Center" };
const char* const kRegionSizes[] = { "topSize", "bottomSize", "leftSize", "rightSize", "centerSize" };
const char* const kLooks[] = { "Normal", "Primary", "Flat" };
const char* const kSigns[] = { "Hamburger", "Close", "ArrowLeft", "ArrowRight", "ArrowUp", "ArrowDown", "Plus", "Minus", "Check", "Chevron" };
const char* const kInputModes[] = { "Normal", "Password", "NumberOnly", "ReadOnly" };
const char* const kControls[] = { "Default", "PreferSlider", "Hide" };
const char* const kFits[] = { "Contain", "Cover", "Actual" };
const char* const kBands[] = { "Peak", "LowShelf", "HighShelf", "LowCut", "HighCut" };
const char* const kPalettes[] = { "Heat", "Ice", "Gray" };
const char* const kViews[] = { "Grid", "List" };
const char* const kButtonStyles[] = { "Round", "Flat" };
const char* const kTangents[] = { "Free", "Aligned", "Auto" };
const char* const kCharts[] = { "Pie", "Donut", "Bars", "Line", "Scatter", "Histogram" };
const char* const kLegends[] = { "Auto", "Right", "Bottom", "Hidden" };
const char* const kPlots[] = { "Line", "Bar", "Scatter" };
const char* const kModes[] = { "Translate", "Rotate", "Scale" };
const char* const kCursors[] = { "Arrow", "Hand", "IBeam", "Crosshair", "SizeH", "SizeV", "SizeAll", "No" };
const char* const kEases[] = { "Linear", "InQuad", "OutQuad", "InOutQuad", "InCubic", "OutCubic", "InOutCubic", "InExpo", "OutExpo", "InOutExpo", "InBack", "OutBack", "InOutBack", "InBounce", "OutBounce", "InOutBounce", "InElastic", "OutElastic", "InOutElastic" };

json toJson(bool v) { return json(v); }
json toJson(int v) { return json(v); }
json toJson(float v) { return json(v); }
json toJson(double v) { return json(v); }
json toJson(const String& v) { return json(v); }
json toJson(const Color& v) { return colorToJson(v); }
json toJson(const Edges& v) { return edgesToJson(v); }
json toJson(IconId v) { return json(static_cast<int>(v)); }
template<typename T>
json toJson(const ct::Vector<T>& v)
{
    json arr = json::array();
    arr.reserve(v.size());
    for (const T& item: v) arr.push_back(toJson(item));
    return arr;
}

double bound(double v, double low, double high) { return v < low ? low : (v > high ? high : v); }

void fromJson(const json& j, bool& v)
{
    if (j.is_bool()) v = j.as_bool();
}
void fromJson(const json& j, int& v)
{
    if (!j.is_number()) return;
    const double d = j.as_double();
    if (d == d) v = static_cast<int>(bound(d, -1e9, 1e9));
}
void fromJson(const json& j, float& v)
{
    if (j.is_number()) v = Math::sane(static_cast<float>(j.as_double()), v, -1e9f, 1e9f);
}
void fromJson(const json& j, double& v)
{
    if (!j.is_number()) return;
    const double d = j.as_double();
    if (d == d) v = bound(d, -1e15, 1e15);
}
void fromJson(const json& j, String& v)
{
    if (j.is_string()) v = j.str();
}
void fromJson(const json& j, Color& v)
{
    if (j.is_array() && j.size() >= 4u) v = colorFromJson(j);
}
void fromJson(const json& j, Edges& v)
{
    if (!j.is_array() || j.size() < 4u) return;
    fromJson(j[0], v.top);
    fromJson(j[1], v.right);
    fromJson(j[2], v.bottom);
    fromJson(j[3], v.left);
}
// (only the built-in icons survive a save: the others are textures registered at run time)
void fromJson(const json& j, IconId& v)
{
    int raw = 0;
    fromJson(j, raw);
    v = raw > 0 && raw < static_cast<int>(IconId::COUNT) ? static_cast<IconId>(raw) : IconId::None;
}
template<typename T>
void fromJson(const json& j, ct::Vector<T>& v)
{
    if (!j.is_array()) return;
    v.clear();
    v.reserve(j.size());
    for (const json& item: j.items())
    {
        T one{};
        fromJson(item, one);
        v.push_back(ct::detail::move(one));
    }
}

template<typename E, size_t N>
json nameOf(E v, const char* const (&names)[N])
{
    const size_t at = static_cast<size_t>(v);
    return json(names[at < N ? at : 0]);
}
template<typename E, size_t N>
void fromName(const json& j, E& v, const char* const (&names)[N])
{
    if (!j.is_string()) return;
    for (size_t i = 0; i < N; ++i)
        if (j.str() == names[i]) v = static_cast<E>(i);
}

const json& listOf(const json& j, const char* key)
{
    const json* found = j.find(key);
    static const json none = json::array();
    return found && found->is_array() ? *found : none;
}

// What fields() is given to save: the fields that differ from those of a widget just made.
template<typename T>
struct Saving
{
    const T& w;
    const T& plain;
    json& j;

    template<typename C, typename V>
    void value(const char* key, V C::*member)
    {
        json now = toJson(w.*member);
        if (now != toJson(plain.*member)) j[key] = ct::detail::move(now);
    }
    template<typename C, typename V>
    void value(const char* key, V C::*member, V, V)
    {
        value(key, member);
    }
    template<typename C, typename E, size_t N>
    void name(const char* key, E C::*member, const char* const (&names)[N])
    {
        if (w.*member != plain.*member) j[key] = nameOf(w.*member, names);
    }
};

// And to load: the fields the file has.
template<typename T>
struct Loading
{
    T& w;
    const json& j;

    template<typename C, typename V>
    void value(const char* key, V C::*member)
    {
        if (const json* found = j.find(key)) fromJson(*found, w.*member);
    }
    template<typename C, typename V>
    void value(const char* key, V C::*member, V low, V high)
    {
        value(key, member);
        w.*member = w.*member < low ? low : (w.*member > high ? high : w.*member);
    }
    template<typename C, typename E, size_t N>
    void name(const char* key, E C::*member, const char* const (&names)[N])
    {
        if (const json* found = j.find(key)) fromName(*found, w.*member, names);
    }
};

// A list of structs: save writes an object for each, load makes them again from the fields.
template<typename S, typename F>
json listToJson(const ct::Vector<S>& items, F fields)
{
    const S plain{};
    json arr = json::array();
    for (const S& item: items)
    {
        json one = json::object();
        Saving<S> io{ item, plain, one };
        fields(io);
        arr.push_back(ct::detail::move(one));
    }
    return arr;
}
template<typename S, typename F, typename Add>
void listFromJson(const json& arr, F fields, Add add)
{
    for (const json& one: arr.items())
    {
        S item{};
        Loading<S> io{ item, one };
        fields(io);
        add(item);
    }
}

} // namespace

// ═════════════════════════════════════════════════════════════════════════════
//  The fields of every type, once for both ways (a friend of every widget class, see IG_WIDGET_CLASS)
//
//  fields(io, T*)        what a file holds of a T, by key
//  saved(w, j)           what is not a plain field: lists, items
//  loaded(w, j)          the same, after the fields and before the children
//  finished(w, j)        what needs the children: the current page, the scroll
//  childSaved, childLoaded  what a container keeps of a child (its tab, its region, its anchors)
//
//  What an application feeds and owns is not in a file: images, the rows of grids and trees, the clips of a
//  Timeline, the nodes of an editor, samples, logs, and every connection.
// ═════════════════════════════════════════════════════════════════════════════

struct WidgetFields
{
    // ── Basic ─────────────────────────────────────────────────────────────
    template<typename Io>
    static void fields(Io&, Widget*)
    {
    }
    template<typename Io>
    static void fields(Io& io, Label*)
    {
        io.value("text", &Label::text_);
        io.name("textAlign", &Label::align_, kTextAligns);
        io.value("color", &Label::color_);
        io.value("elide", &Label::elide_);
        io.value("textSize", &Label::textSize_, 0.0f, 1000.0f);
        io.value("lines", &Label::lines_, 1, 1000);
    }
    template<typename Io>
    static void fields(Io& io, LinkLabel*)
    {
        io.value("text", &LinkLabel::text_);
        io.value("url", &LinkLabel::url_);
    }
    template<typename Io>
    static void fields(Io& io, Spacer*)
    {
        io.value("size", &Spacer::size_);
    }
    template<typename Io>
    static void fields(Io& io, Line*)
    {
        io.value("thickness", &Line::thickness_);
        io.value("color", &Line::color_);
    }
    template<typename Io>
    static void fields(Io& io, Button*)
    {
        io.value("text", &Button::text_);
        io.name("textAlign", &Button::align_, kTextAligns);
        io.value("bgColor", &Button::bgColor_);
        io.value("icon", &Button::iconId_);
        io.value("iconSize", &Button::iconSize_, 0.0f, 1000.0f);
        io.name("look", &Button::look_, kLooks);
        io.value("checkable", &Button::checkable_);
        io.value("checked", &Button::checked_);
    }
    template<typename Io>
    static void fields(Io& io, ImageButton*)
    {
        io.value("iconPadding", &ImageButton::iconPad_);
        io.value("tint", &ImageButton::tint_);
        io.value("bgColor", &ImageButton::bgColor_);
    }
    static void saved(const ImageButton& w, json& j)
    {
        const FloatRect& r = w.srcRect_;
        if (r.x != 0 || r.y != 0 || r.width != 0 || r.height != 0) j["source"] = jsonArray(r.x, r.y, r.width, r.height);
    }
    static void loaded(ImageButton& w, const json& j)
    {
        const json& r = listOf(j, "source");
        if (r.size() < 4u) return;
        fromJson(r[0], w.srcRect_.x);
        fromJson(r[1], w.srcRect_.y);
        fromJson(r[2], w.srcRect_.width);
        fromJson(r[3], w.srcRect_.height);
    }
    template<typename Io>
    static void fields(Io& io, IconButton*)
    {
        io.name("icon", &IconButton::icon_, kSigns);
        io.value("animated", &IconButton::animated_);
        io.value("iconColor", &IconButton::iconColor_);
        io.value("lineWidth", &IconButton::lineWidth_, 0.0f, 100.0f);
    }
    static void loaded(IconButton& w, const json&)
    {
        w.targetIcon_ = w.icon_;
    }
    template<typename Io>
    static void fields(Io& io, Panel*)
    {
        io.value("bgColor", &Panel::bgColor_);
        io.value("borderColor", &Panel::borderColor_);
    }
    template<typename Io>
    static void fields(Io& io, CheckBox*)
    {
        io.value("text", &CheckBox::text_);
        io.value("checked", &CheckBox::checked_);
    }
    template<typename Io>
    static void fields(Io& io, RadioButton*)
    {
        io.value("text", &RadioButton::text_);
        io.value("selected", &RadioButton::selected_);
    }
    template<typename Io>
    static void fields(Io& io, Switch*)
    {
        io.value("text", &Switch::text_);
        io.value("on", &Switch::on_);
        io.value("onColor", &Switch::onColor_);
        io.value("offColor", &Switch::offColor_);
    }
    template<typename Io>
    static void fields(Io& io, Toolbar*)
    {
        io.value("height", &Toolbar::height_);
        io.value("spacing", &Toolbar::spacing_);
        io.value("bgColor", &Toolbar::bgColor_);
    }
    template<typename Io>
    static void fields(Io& io, BusyIndicator*)
    {
        io.value("size", &BusyIndicator::size_, 0.0f, 10000.0f);
        io.value("running", &BusyIndicator::running_);
    }

    // ── Values ────────────────────────────────────────────────────────────
    template<typename Io>
    static void fields(Io& io, Slider*)
    {
        io.value("min", &Slider::min_);
        io.value("max", &Slider::max_);
        io.value("value", &Slider::value_);
        io.name("orientation", &Slider::orientation_, kDirs);
        io.value("showValue", &Slider::showValue_);
        io.value("decimals", &Slider::valueDecimals_, -1, 9);
        io.value("suffix", &Slider::valueSuffix_);
    }
    template<typename Io>
    static void fields(Io& io, ProgressBar*)
    {
        io.value("min", &ProgressBar::min_);
        io.value("max", &ProgressBar::max_);
        io.value("value", &ProgressBar::value_);
        io.name("orientation", &ProgressBar::orientation_, kDirs);
        io.value("text", &ProgressBar::text_);
        io.name("textAlign", &ProgressBar::textAlign_, kTextAligns);
        io.value("barColor", &ProgressBar::barColor_);
        io.value("textColor", &ProgressBar::textColor_);
    }
    template<typename Io>
    static void fields(Io& io, SpinBox*)
    {
        io.value("min", &SpinBox::min_);
        io.value("max", &SpinBox::max_);
        io.value("value", &SpinBox::value_);
        io.value("step", &SpinBox::step_);
        io.value("decimals", &SpinBox::decimals_, 0, 9);
        io.value("prefix", &SpinBox::prefix_);
        io.value("suffix", &SpinBox::suffix_);
        io.value("dragSensitivity", &SpinBox::dragSens_);
    }
    template<typename Io>
    static void fields(Io& io, SpinSlider*)
    {
        io.value("min", &SpinSlider::min_);
        io.value("max", &SpinSlider::max_);
        io.value("value", &SpinSlider::value_);
        io.value("step", &SpinSlider::step_, 0.0, 1e15);
        io.value("page", &SpinSlider::page_, 0.0, 1e15);
        io.value("exponential", &SpinSlider::expRatio_);
        io.value("allowGreater", &SpinSlider::allowGreater_);
        io.value("allowLesser", &SpinSlider::allowLesser_);
        io.value("rounded", &SpinSlider::rounded_);
        io.value("label", &SpinSlider::label_);
        io.value("suffix", &SpinSlider::suffix_);
        io.name("control", &SpinSlider::controlState_, kControls);
        io.value("integer", &SpinSlider::editingInteger_);
        io.value("readOnly", &SpinSlider::readOnly_);
        io.value("flat", &SpinSlider::flat_);
        io.value("deferredDrag", &SpinSlider::deferredDragMode_);
    }
    template<typename Io>
    static void fields(Io& io, RangeSlider*)
    {
        io.value("min", &RangeSlider::min_);
        io.value("max", &RangeSlider::max_);
        io.value("low", &RangeSlider::low_);
        io.value("high", &RangeSlider::high_);
        io.value("step", &RangeSlider::step_, 0.0, 1e15);
        io.value("minSpan", &RangeSlider::minSpan_, 0.0, 1e15);
    }
    template<typename Io>
    static void markFields(Io& io)
    {
        io.value("start", &RangeSlider::Mark::start);
        io.value("end", &RangeSlider::Mark::end);
        io.value("color", &RangeSlider::Mark::color);
    }
    static void saved(const RangeSlider& w, json& j)
    {
        if (!w.marks_.empty()) j["marks"] = listToJson(w.marks_, [](auto& io) { markFields(io); });
    }
    static void loaded(RangeSlider& w, const json& j)
    {
        const double low = w.low_, high = w.high_;
        w.setRange(w.min_, w.max_);
        w.setValues(low, high);
        listFromJson<RangeSlider::Mark>(listOf(j, "marks"), [](auto& io) { markFields(io); }, [&w](const RangeSlider::Mark& m) { w.marks_.push_back(m); });
    }
    template<typename Io>
    static void fields(Io& io, DatePicker*)
    {
        (void) io;
    }
    static void saved(const DatePicker& w, json& j)
    {
        j["date"] = jsonArray(w.date_.year, w.date_.month, w.date_.day);
    }
    static void loaded(DatePicker& w, const json& j)
    {
        Date d = w.date_;
        const json& a = listOf(j, "date");
        if (a.size() < 3u) return;
        fromJson(a[0], d.year);
        fromJson(a[1], d.month);
        fromJson(a[2], d.day);
        w.setDate(d.year, d.month, d.day);
    }
    template<typename Io>
    static void fields(Io& io, TimePicker*)
    {
        io.value("showSeconds", &TimePicker::showSeconds_);
    }
    static void saved(const TimePicker& w, json& j)
    {
        j["time"] = jsonArray(w.time_.hour, w.time_.minute, w.time_.second);
    }
    static void loaded(TimePicker& w, const json& j)
    {
        Time t = w.time_;
        const json& a = listOf(j, "time");
        if (a.size() < 3u) return;
        fromJson(a[0], t.hour);
        fromJson(a[1], t.minute);
        fromJson(a[2], t.second);
        w.setTime(t.hour, t.minute, t.second);
    }
    template<typename Io>
    static void fields(Io& io, ColorPicker*)
    {
        io.value("hue", &ColorPicker::hue_, 0.0f, 360.0f);
        io.value("saturation", &ColorPicker::sat_, 0.0f, 1.0f);
        io.value("brightness", &ColorPicker::val_, 0.0f, 1.0f);
        io.value("alpha", &ColorPicker::alpha_, 0.0f, 1.0f);
        io.value("showAlpha", &ColorPicker::showAlpha_);
    }
    template<typename Io>
    static void fields(Io& io, ColorButton*)
    {
        io.value("color", &ColorButton::color_);
        io.value("showAlpha", &ColorButton::showAlpha_);
    }

    // ── Text ──────────────────────────────────────────────────────────────
    template<typename Io>
    static void fields(Io& io, TextInput*)
    {
        io.value("placeholder", &TextInput::placeholder_);
        io.value("placeholderStays", &TextInput::placeholderStays_);
        io.value("icon", &TextInput::icon_);
        io.name("mode", &TextInput::mode_, kInputModes);
    }
    static void saved(const TextInput& w, json& j)
    {
        if (!w.text_.empty()) j["text"] = w.text_;
    }
    static void loaded(TextInput& w, const json& j)
    {
        String text;
        if (j.contains("text")) fromJson(j["text"], text);
        w.setText(text);
        w.clearHistory();
    }
    template<typename Io>
    static void fields(Io& io, TextEdit*)
    {
        io.value("readOnly", &TextEdit::readOnly_);
        io.value("lineNumbers", &TextEdit::showLineNumbers_);
        io.value("wordWrap", &TextEdit::wordWrap_);
        io.value("tabSize", &TextEdit::tabSize_, 1, 64);
        io.value("fontScale", &TextEdit::fontScale_, 0.5f, 3.0f);
    }
    static void saved(const TextEdit& w, json& j)
    {
        String text = w.text();
        if (!text.empty()) j["text"] = ct::detail::move(text);
    }
    static void loaded(TextEdit& w, const json& j)
    {
        String text;
        if (j.contains("text")) fromJson(j["text"], text);
        w.setText(text);
    }
    template<typename Io>
    static void fields(Io& io, CodeEditor*)
    {
        fields(io, static_cast<TextEdit*>(nullptr));
        io.value("folding", &CodeEditor::showFolding_);
        io.value("breakpoints", &CodeEditor::showBreakpoints_);
        io.value("autoIndent", &CodeEditor::autoIndent_);
        io.value("bracketMatch", &CodeEditor::showBracketMatch_);
        io.value("currentLine", &CodeEditor::highlightCurrentLine_);
        io.value("indentGuides", &CodeEditor::showIndentGuides_);
        io.value("whitespace", &CodeEditor::showWhitespace_);
        io.value("scopeLines", &CodeEditor::showScopeLines_);
        io.value("minimap", &CodeEditor::showMinimap_);
        io.value("minimapWidth", &CodeEditor::minimapWidth_);
        io.value("occurrences", &CodeEditor::highlightOccurrences_);
        io.value("stickyScroll", &CodeEditor::stickyScroll_);
        io.value("bracketColors", &CodeEditor::bracketColors_);
    }
    static void saved(const CodeEditor& w, json& j)
    {
        saved(static_cast<const TextEdit&>(w), j);
    }
    static void loaded(CodeEditor& w, const json& j)
    {
        String text;
        if (j.contains("text")) fromJson(j["text"], text);
        w.setText(text);
    }
    template<typename Io>
    static void fields(Io& io, RichText*)
    {
        io.value("scrollable", &RichText::scrollable_);
        io.value("selectable", &RichText::selectable_);
    }
    static void saved(const RichText& w, json& j)
    {
        if (!w.rawMd_.empty()) j["markdown"] = w.rawMd_;
    }
    static void loaded(RichText& w, const json& j)
    {
        String text;
        if (j.contains("markdown")) fromJson(j["markdown"], text);
        w.setMarkdown(text);
    }
    template<typename Io>
    static void fields(Io& io, SearchBar*)
    {
        io.value("placeholder", &SearchBar::placeholder_);
        io.value("text", &SearchBar::text_);
    }
    static void loaded(SearchBar& w, const json&)
    {
        w.cursorPos_ = static_cast<int>(w.text_.size());
    }
    template<typename Io>
    static void fields(Io& io, ShortcutEdit*)
    {
        io.value("shortcut", &ShortcutEdit::shortcut_);
    }
    template<typename Io>
    static void fields(Io& io, Breadcrumbs*)
    {
        io.value("path", &Breadcrumbs::segments_);
        io.value("separator", &Breadcrumbs::separator_);
    }

    // ── Lists ─────────────────────────────────────────────────────────────
    template<typename Io>
    static void fields(Io& io, ComboBox*)
    {
        io.value("maxVisible", &ComboBox::maxVisible_, 1, 1000);
        io.value("searchable", &ComboBox::searchable_);
        io.value("placeholder", &ComboBox::placeholder_);
        io.value("searchPlaceholder", &ComboBox::searchPlaceholder_);
        io.value("items", &ComboBox::items_);
        io.value("selected", &ComboBox::selectedIndex_);
    }
    static void loaded(ComboBox& w, const json&)
    {
        w.selectedIndex_ = clamp(w.selectedIndex_, -1, w.itemCount() - 1);
    }
    template<typename Io>
    static void fields(Io& io, ListBox*)
    {
        io.value("items", &ListBox::items_);
        io.value("selected", &ListBox::selectedIdx_);
    }
    static void loaded(ListBox& w, const json&)
    {
        w.selectedIdx_ = clamp(w.selectedIdx_, -1, w.itemCount() - 1);
        w.syncScrollBar();
    }
    template<typename Io>
    static void fields(Io& io, ListWidget*)
    {
        io.value("selected", &ListWidget::selectedIdx_);
    }
    static void childLoaded(ListWidget& w, Widget* child, const json&)
    {
        w.rows_.push_back(child);
        child->setScrollable(true);
        w.connectRowPress(child, child);
    }
    static void finished(ListWidget& w, const json&)
    {
        w.selectedIdx_ = clamp(w.selectedIdx_, -1, w.rowCount() - 1);
        w.syncScrollBar();
    }

    // ── Containers ────────────────────────────────────────────────────────
    template<typename Io>
    static void fields(Io& io, BoxLayout*)
    {
        io.name("dir", &BoxLayout::dir_, kDirs);
        io.value("spacing", &BoxLayout::spacing_);
        io.value("padding", &BoxLayout::padding_);
        io.name("mainAlign", &BoxLayout::mainAlign_, kMainAligns);
    }
    template<typename Io>
    static void fields(Io& io, GridLayout*)
    {
        io.value("cols", &GridLayout::cols_, 1, 100000);
        io.value("spacing", &GridLayout::spacingH_); // (one number for both: files made by hand)
        io.value("spacingH", &GridLayout::spacingH_);
        io.value("spacingV", &GridLayout::spacingV_);
        io.value("padding", &GridLayout::padding_);
    }
    template<typename Io>
    static void fields(Io& io, FormLayout*)
    {
        io.value("labelWidth", &FormLayout::labelWidth_);
        io.value("spacingH", &FormLayout::spacingH_);
        io.value("spacingV", &FormLayout::spacingV_);
        io.value("padding", &FormLayout::padding_);
    }
    template<typename Io>
    static void fields(Io& io, FlowLayout*)
    {
        io.value("spacingH", &FlowLayout::spacingH_);
        io.value("spacingV", &FlowLayout::spacingV_);
        io.value("padding", &FlowLayout::padding_);
    }
    template<typename Io>
    static void fields(Io& io, AnchorLayout*)
    {
        io.value("padding", &AnchorLayout::padding_);
    }
    static void childSaved(const AnchorLayout&, const Widget* child, json& j)
    {
        if (!AnchorLayout::hasAnchors(child)) return;
        const AnchorRule a = AnchorLayout::anchors(child);
        j["anchors"] = jsonArray(a.left, a.right, a.top, a.bottom, a.leftOff, a.rightOff, a.topOff, a.bottomOff);
    }
    static void childLoaded(AnchorLayout&, Widget* child, const json& j)
    {
        const json& n = listOf(j, "anchors");
        if (n.size() < 8u) return;
        AnchorRule a;
        float* const to[] = { &a.left, &a.right, &a.top, &a.bottom, &a.leftOff, &a.rightOff, &a.topOff, &a.bottomOff };
        for (size_t i = 0; i < 8; ++i) fromJson(n[i], *to[i]);
        AnchorLayout::setAnchors(child, a);
    }
    template<typename Io>
    static void fields(Io& io, BorderLayout*)
    {
        io.value("spacing", &BorderLayout::spacing_);
        io.value("padding", &BorderLayout::padding_);
    }
    static void saved(const BorderLayout& w, json& j)
    {
        for (int i = 0; i < 5; ++i)
            if (w.regionSizes_[i] != 0) j[kRegionSizes[i]] = w.regionSizes_[i];
    }
    static void loaded(BorderLayout& w, const json& j)
    {
        for (int i = 0; i < 5; ++i)
            if (const json* size = j.find(kRegionSizes[i])) fromJson(*size, w.regionSizes_[i]);
    }
    static void childSaved(const BorderLayout& w, const Widget* child, json& j)
    {
        for (int i = 0; i < 5; ++i)
            if (w.regions_[i] == child) j["region"] = kRegions[i];
    }
    static void childLoaded(BorderLayout& w, Widget* child, const json& j)
    {
        if (!j.contains("region")) return;
        int region = -1;
        fromName(j["region"], region, kRegions);
        if (region >= 0 && !w.regions_[region]) w.regions_[region] = child;
    }
    template<typename Io>
    static void fields(Io& io, Collapsible*)
    {
        io.value("title", &Collapsible::title_);
        io.value("expanded", &Collapsible::expanded_);
        io.value("checkable", &Collapsible::checkable_);
        io.value("checked", &Collapsible::checked_);
        io.value("headerHeight", &Collapsible::headerH_);
        io.value("contentPadding", &Collapsible::contentPad_);
        io.value("contentSpacing", &Collapsible::contentSpacing_);
        io.value("headerColor", &Collapsible::headerColor_);
    }
    template<typename Io>
    static void fields(Io& io, StatusBar*)
    {
        io.value("bgColor", &StatusBar::bgColor_);
        io.value("spacing", &StatusBar::spacing_);
        io.value("text", &StatusBar::text_);
    }
    template<typename Io>
    static void fields(Io& io, StackLayout*)
    {
        io.value("currentIndex", &StackLayout::currentIndex_);
        io.value("animated", &StackLayout::animated_);
        io.value("animDuration", &StackLayout::animDuration_, 0.0f, 3600.0f);
        io.name("ease", &StackLayout::easeType_, kEases);
    }
    template<typename Io>
    static void fields(Io& io, Splitter*)
    {
        io.name("dir", &Splitter::dir_, kDirs);
        io.value("minRatio", &Splitter::minRatio_, 0.0f, 1.0f);
        io.value("maxRatio", &Splitter::maxRatio_, 0.0f, 1.0f);
        io.value("handleSize", &Splitter::handleSize_, 0.0f, 1000.0f);
        io.value("minSize", &Splitter::minSize_);
    }
    static void saved(const Splitter& w, json& j)
    {
        j["ratio"] = w.ratio_;
        if (w.collapsible_[0]) j["firstCollapsible"] = true;
        if (w.collapsible_[1]) j["secondCollapsible"] = true;
        if (w.collapsed_ < 0) return;
        j["collapsed"] = w.collapsed_;
        if (w.restoreSize_ >= 0.0f) j["restoreSize"] = w.restoreSize_;
    }
    static void loaded(Splitter& w, const json& j)
    {
        float ratio = w.ratio_;
        if (j.contains("ratio")) fromJson(j["ratio"], ratio);
        w.setRatio(ratio);
        if (j.contains("firstCollapsible")) w.setCollapsible(0, jsonValue<bool>(j["firstCollapsible"]));
        if (j.contains("secondCollapsible")) w.setCollapsible(1, jsonValue<bool>(j["secondCollapsible"]));
        if (!j.contains("collapsed")) return;
        w.setCollapsed(jsonValue<int>(j["collapsed"]), true);
        if (j.contains("restoreSize")) fromJson(j["restoreSize"], w.restoreSize_);
    }
    template<typename Io>
    static void fields(Io& io, TabLayout*)
    {
        io.name("tabPosition", &TabLayout::tabPosition_, kTabSides);
        io.value("closable", &TabLayout::closable_);
        io.value("tabBarSize", &TabLayout::tabBarSize_);
        io.value("currentIndex", &TabLayout::currentIndex_);
    }
    static void childSaved(const TabLayout& w, const Widget* child, json& j)
    {
        for (const auto& tab: w.tabs_)
            if (tab.content == child) j["tab"] = tab.label;
    }
    static void childLoaded(TabLayout& w, Widget* child, const json& j)
    {
        String label;
        if (j.contains("tab")) fromJson(j["tab"], label);
        const int current = w.currentIndex_;
        w.addTabWidget(label, child);
        w.currentIndex_ = current;
    }
    static void finished(TabLayout& w, const json&)
    {
        w.currentIndex_ = clamp(w.currentIndex_, 0, max2(0, w.tabCount() - 1));
    }
    template<typename Io>
    static void fields(Io& io, Carousel*)
    {
        io.value("currentPage", &Carousel::currentPage_);
        io.value("autoPlay", &Carousel::autoPlay_);
        io.value("interval", &Carousel::autoInterval_, 0.0f, 1e6f);
        io.value("loop", &Carousel::loop_);
        io.value("arrows", &Carousel::showArrows_);
        io.value("dots", &Carousel::showDots_);
        io.value("animDuration", &Carousel::animDuration_, 0.0f, 3600.0f);
        io.name("ease", &Carousel::easeType_, kEases);
    }
    static void childLoaded(Carousel& w, Widget* child, const json&)
    {
        w.addPageWidget(child);
    }
    static void finished(Carousel& w, const json&)
    {
        w.currentPage_ = clamp(w.currentPage_, 0, max2(0, w.pageCount() - 1));
        w.showOnlyCurrentPage();
    }
    template<typename Io>
    static void fields(Io& io, PageView*)
    {
        io.value("animDuration", &PageView::transDuration_, 0.0f, 3600.0f);
    }
    static void saved(const PageView& w, json& j)
    {
        if (w.currentIdx_ > 0) j["currentPage"] = w.currentIdx_;
    }
    static void childLoaded(PageView& w, Widget* child, const json&)
    {
        w.addPageImpl(child);
    }
    static void finished(PageView& w, const json& j)
    {
        int page = 0;
        if (j.contains("currentPage")) fromJson(j["currentPage"], page);
        if (w.pages_.empty()) return;
        w.currentIdx_ = clamp(page, 0, w.pageCount() - 1);
        for (int i = 0; i < w.pageCount(); ++i) w.pages_[static_cast<size_t>(i)]->setVisible(i == w.currentIdx_);
    }
    template<typename Io>
    static void fields(Io& io, SlidePanel*)
    {
        io.name("side", &SlidePanel::side_, kSides);
        io.value("width", &SlidePanel::panelWidth_);
        io.value("animDuration", &SlidePanel::animDuration_, 0.0f, 3600.0f);
        io.name("ease", &SlidePanel::easeType_, kEases);
        io.value("scrim", &SlidePanel::showScrim_);
    }
    template<typename Io>
    static void fields(Io& io, ScrollBar*)
    {
        io.name("orientation", &ScrollBar::orientation_, kBarDirs);
        io.value("contentSize", &ScrollBar::contentSize_, 0.0f, 1e9f);
        io.value("viewSize", &ScrollBar::viewSize_, 0.0f, 1e9f);
        io.value("value", &ScrollBar::scrollValue_);
    }
    static void loaded(ScrollBar& w, const json&)
    {
        w.clampScroll();
    }
    template<typename Io>
    static void fields(Io& io, ScrollView*)
    {
        io.value("horizontal", &ScrollView::horizontal_);
        io.value("scrollX", &ScrollView::scrollX_);
        io.value("scrollY", &ScrollView::scrollY_);
    }
    static bool ownChild(const ScrollView& w, const Widget* child)
    {
        return child != w.vbar_ && child != w.hbar_;
    }
    static void childSaved(const ScrollView& w, const Widget* child, json& j)
    {
        if (w.contentWidget_ == child) j["content"] = true;
    }
    static void childLoaded(ScrollView& w, Widget* child, const json& j)
    {
        if (j.contains("content")) w.contentWidget_ = child;
    }
    template<typename Io>
    static void fields(Io& io, FloatWindow*)
    {
        io.value("title", &FloatWindow::title_);
        io.value("x", &FloatWindow::floatX_);
        io.value("y", &FloatWindow::floatY_);
        io.value("width", &FloatWindow::floatW_, 0.0f, 1e6f);
        io.value("height", &FloatWindow::floatH_, 0.0f, 1e6f);
        io.value("titleBarHeight", &FloatWindow::titleBarH_, 0.0f, 1e4f);
        io.value("closable", &FloatWindow::closable_);
        io.value("minimizable", &FloatWindow::minimizable_);
        io.value("resizable", &FloatWindow::resizable_);
        io.value("minimized", &FloatWindow::minimized_);
    }
    static void childSaved(const FloatWindow& w, const Widget* child, json& j)
    {
        if (w.content_ == child) j["content"] = true;
    }
    static void childLoaded(FloatWindow& w, Widget* child, const json& j)
    {
        if (j.contains("content") && !w.content_) w.content_ = child;
    }
    template<typename Io>
    static void fields(Io& io, TitleBar*)
    {
        io.value("title", &TitleBar::title_);
        io.value("barHeight", &TitleBar::barHeight_, 0.0f, 1000.0f);
        io.name("buttons", &TitleBar::style_, kButtonStyles);
    }
    static void saved(const TitleBar& w, json& j)
    {
        if (!w.shown_[0] || !w.shown_[1] || !w.shown_[2]) j["shown"] = jsonArray(w.shown_[0], w.shown_[1], w.shown_[2]);
        const char* const keys[] = { "leading", "center", "trailing" };
        const BoxLayout* const parts[] = { w.leading_, w.center_, w.trailing_ };
        for (int i = 0; i < 3; ++i)
        {
            if (parts[i]->children().empty()) continue;
            json list = json::array();
            for (const Widget* c: parts[i]->children()) list.push_back(WidgetSerializer::save(c));
            j[keys[i]] = ct::detail::move(list);
        }
    }
    static void loaded(TitleBar& w, const json& j)
    {
        const json& shown = listOf(j, "shown");
        for (size_t i = 0; i < 3 && i < shown.size(); ++i) fromJson(shown[i], w.shown_[i]);
        for (const json& c: listOf(j, "leading").items()) WidgetSerializer::load(c, w.leading_);
        for (const json& c: listOf(j, "center").items()) WidgetSerializer::load(c, w.center_);
        for (const json& c: listOf(j, "trailing").items()) WidgetSerializer::load(c, w.trailing_);
    }
    template<typename Io>
    static void fields(Io& io, DockPanel*)
    {
        io.value("closeHides", &DockPanel::closeHides_);
        io.value("tabBarHeight", &DockPanel::tabBarH_, 0.0f, 1000.0f);
        io.value("handleSize", &DockPanel::handleW_, 0.0f, 1000.0f);
        io.value("settingsKey", &DockPanel::settingsKey_);
    }
    static void savePanels(const ct::Vector<DockNode::Tab>& tabs, json& to)
    {
        for (const DockNode::Tab& tab: tabs)
        {
            json one = json::object();
            one["name"] = tab.name;
            if (tab.id != tab.name) one["id"] = tab.id;
            if (tab.icon != IconId::None) one["icon"] = toJson(tab.icon);
            if (tab.content) one["content"] = WidgetSerializer::save(tab.content);
            to.push_back(ct::detail::move(one));
        }
    }
    static void savePanels(const DockNode* node, json& to)
    {
        if (!node) return;
        savePanels(node->tabs, to);
        savePanels(node->first, to);
        savePanels(node->second, to);
    }
    static void saved(const DockPanel& w, json& j)
    {
        json panels = json::array();
        savePanels(w.root_, panels);
        savePanels(w.hidden_, panels);
        if (panels.empty()) return;
        j["panels"] = ct::detail::move(panels);
        j["layout"] = w.saveLayout();
    }
    static void loaded(DockPanel& w, const json& j)
    {
        for (const json& one: listOf(j, "panels").items())
        {
            String name, id;
            IconId icon = IconId::None;
            if (one.contains("name")) fromJson(one["name"], name);
            id = name;
            if (one.contains("id")) fromJson(one["id"], id);
            if (one.contains("icon")) fromJson(one["icon"], icon);
            Widget* content = one.contains("content") ? WidgetSerializer::load(one["content"], &w) : nullptr;
            if (!content) continue;
            w.addPanel(name, content, id);
            if (icon != IconId::None) w.setPanelIcon(name, icon);
        }
        String layout;
        if (j.contains("layout")) fromJson(j["layout"], layout);
        if (!layout.empty()) w.restoreLayout(layout);
    }

    // ── Menus ─────────────────────────────────────────────────────────────
    static json menuToJson(const Menu& menu, int depth = 0)
    {
        json list = json::array();
        for (int i = 0; i < menu.actionCount(); ++i)
        {
            const Action* a = menu.action(i);
            json one = json::object();
            if (a->isSeparator()) one["separator"] = true;
            if (!a->text().empty()) one["text"] = a->text();
            if (!a->shortcut().empty()) one["shortcut"] = a->shortcut();
            if (a->icon() != IconId::None) one["icon"] = toJson(a->icon());
            if (!a->isEnabled()) one["enabled"] = false;
            if (a->isCheckable()) one["checkable"] = true;
            if (a->isChecked()) one["checked"] = true;
            if (a->submenu() && depth < 32) one["menu"] = menuToJson(*a->submenu(), depth + 1);
            list.push_back(ct::detail::move(one));
        }
        return list;
    }
    static void menuFromJson(Menu& menu, const json& list, int depth = 0)
    {
        for (const json& one: list.items())
        {
            bool separator = false, enabled = true, checkable = false, checked = false;
            String text, shortcut;
            IconId icon = IconId::None;
            if (one.contains("separator")) fromJson(one["separator"], separator);
            if (separator)
            {
                menu.addSeparator();
                continue;
            }
            if (one.contains("text")) fromJson(one["text"], text);
            if (one.contains("menu") && one["menu"].is_array() && depth < 32)
            {
                menuFromJson(*menu.addSubmenu(text), one["menu"], depth + 1);
            }
            else
                menu.addAction(text);
            Action* a = menu.action(menu.actionCount() - 1);
            if (one.contains("shortcut")) fromJson(one["shortcut"], shortcut);
            if (one.contains("icon")) fromJson(one["icon"], icon);
            if (one.contains("enabled")) fromJson(one["enabled"], enabled);
            if (one.contains("checkable")) fromJson(one["checkable"], checkable);
            if (one.contains("checked")) fromJson(one["checked"], checked);
            if (!shortcut.empty()) a->setShortcut(shortcut);
            if (icon != IconId::None) a->setIcon(icon);
            if (checkable) a->setCheckable(true);
            if (checked) a->setChecked(true);
            if (!enabled) a->setEnabled(false);
        }
    }
    static void saved(const MenuBar& w, json& j)
    {
        json menus = json::array();
        for (int i = 0; i < w.menuCount(); ++i)
        {
            json one = json::object();
            one["title"] = w.menuTitle(i);
            one["actions"] = menuToJson(*w.menu(i));
            menus.push_back(ct::detail::move(one));
        }
        if (!menus.empty()) j["menus"] = ct::detail::move(menus);
    }
    static void loaded(MenuBar& w, const json& j)
    {
        for (const json& one: listOf(j, "menus").items())
        {
            String title;
            if (one.contains("title")) fromJson(one["title"], title);
            menuFromJson(*w.addMenu(title), listOf(one, "actions"));
        }
    }
    template<typename Io>
    static void fields(Io& io, SplitButton*)
    {
        io.value("text", &SplitButton::text_);
    }
    static void saved(const SplitButton& w, json& j)
    {
        if (w.dropMenu_ && w.dropMenu_->actionCount()) j["actions"] = menuToJson(*w.dropMenu_);
    }
    static void loaded(SplitButton& w, const json& j)
    {
        if (w.dropMenu_) menuFromJson(*w.dropMenu_, listOf(j, "actions"));
    }

    // ── Audio ─────────────────────────────────────────────────────────────
    template<typename Io>
    static void fields(Io& io, Knob*)
    {
        io.value("min", &Knob::min_);
        io.value("max", &Knob::max_);
        io.value("value", &Knob::value_);
        io.value("default", &Knob::default_);
        io.value("sensitivity", &Knob::sensitivity_);
        io.value("label", &Knob::label_);
        io.value("valueText", &Knob::valueText_);
        io.value("showValue", &Knob::showValue_);
        io.value("ownArcColor", &Knob::hasArcColor_);
        io.value("arcColor", &Knob::arcColor_);
        io.value("trackColor", &Knob::trackColor_);
        io.value("bodyColor", &Knob::bgColor_);
        io.value("bodyTopColor", &Knob::bodyTopColor_);
        io.value("rimColor", &Knob::rimColor_);
        io.value("indicatorColor", &Knob::indicatorColor_);
    }
    template<typename Io>
    static void fields(Io& io, Fader*)
    {
        io.value("min", &Fader::min_);
        io.value("max", &Fader::max_);
        io.value("value", &Fader::value_);
        io.name("orientation", &Fader::orientation_, kDirs);
        io.value("label", &Fader::label_);
        io.value("valueText", &Fader::valueText_);
        io.value("showValue", &Fader::showValue_);
        io.value("showTicks", &Fader::showTicks_);
        io.value("ownFillColor", &Fader::hasFillColor_);
        io.value("fillColor", &Fader::fillColor_);
        io.value("trackColor", &Fader::trackColor_);
        io.value("capColor", &Fader::capColor_);
    }
    template<typename Io>
    static void fields(Io& io, LinearKnob*)
    {
        io.value("min", &LinearKnob::min_);
        io.value("max", &LinearKnob::max_);
        io.value("value", &LinearKnob::value_);
        io.value("default", &LinearKnob::default_);
        io.value("vertical", &LinearKnob::vertical_);
        io.value("label", &LinearKnob::label_);
        io.value("showValue", &LinearKnob::showValue_);
        io.value("fillColor", &LinearKnob::fillColor_);
        io.value("trackColor", &LinearKnob::trackColor_);
        io.value("thumbColor", &LinearKnob::thumbColor_);
    }
    template<typename Io>
    static void fields(Io& io, ADSRWidget*)
    {
        io.value("attack", &ADSRWidget::a_, 0.001f, 1e6f);
        io.value("decay", &ADSRWidget::d_, 0.001f, 1e6f);
        io.value("sustain", &ADSRWidget::s_, 0.0f, 1.0f);
        io.value("release", &ADSRWidget::r_, 0.001f, 1e6f);
        io.value("lineColor", &ADSRWidget::lineColor_);
        io.value("fillColor", &ADSRWidget::fillColor_);
        io.value("bgColor", &ADSRWidget::bgColor_);
        io.value("handleColor", &ADSRWidget::handleColor_);
        io.value("showLabels", &ADSRWidget::showLabels_);
    }
    template<typename Io>
    static void fields(Io& io, VUMeter*)
    {
        io.name("orientation", &VUMeter::orient_, kDirs);
        io.value("showScale", &VUMeter::showScale_);
        io.value("peakHold", &VUMeter::peakHold_);
        io.value("peakDecay", &VUMeter::peakDecay_);
        io.value("barSpacing", &VUMeter::barSpacing_, 0, 1000);
    }
    static void saved(const VUMeter& w, json& j)
    {
        j["channels"] = w.channelCount();
    }
    static void loaded(VUMeter& w, const json& j)
    {
        int n = w.channelCount();
        if (j.contains("channels")) fromJson(j["channels"], n);
        w.setChannelCount(clamp(n, 0, 64));
    }
    template<typename Io>
    static void fields(Io& io, SpectrumAnalyzer*)
    {
        io.value("frequencies", &SpectrumAnalyzer::freqLabels_);
        io.value("sampleRate", &SpectrumAnalyzer::sampleRate_, 1.0f, 1e9f);
        io.value("logFrequency", &SpectrumAnalyzer::logFreq_);
        io.value("showLabels", &SpectrumAnalyzer::showLabels_);
        io.value("peakHold", &SpectrumAnalyzer::peakHold_);
        io.value("peakDecay", &SpectrumAnalyzer::peakDecay_);
        io.value("smoothing", &SpectrumAnalyzer::smoothing_, 0.0f, 1.0f);
        io.value("barSpacing", &SpectrumAnalyzer::barSpacing_, 0, 1000);
        io.value("lowColor", &SpectrumAnalyzer::colorLow_);
        io.value("highColor", &SpectrumAnalyzer::colorHigh_);
        io.value("bgColor", &SpectrumAnalyzer::bgColor_);
    }
    template<typename Io>
    static void fields(Io& io, WaveformView*)
    {
        io.value("waveColor", &WaveformView::waveColor_);
        io.value("bgColor", &WaveformView::bgColor_);
        io.value("playheadColor", &WaveformView::playheadColor_);
        io.value("centreLine", &WaveformView::showCentre_);
    }
    template<typename Io>
    static void fields(Io& io, PianoRoll*)
    {
        io.value("lowPitch", &PianoRoll::pitchLo_, 0, 127);
        io.value("highPitch", &PianoRoll::pitchHi_, 0, 127);
        io.value("beatsPerBar", &PianoRoll::bpb_, 1, 1000);
        io.value("start", &PianoRoll::viewStart_);
        io.value("end", &PianoRoll::viewEnd_);
        io.value("keyWidth", &PianoRoll::keyW_, 0.0f, 10000.0f);
        io.value("rowHeight", &PianoRoll::rowH_, 1.0f, 10000.0f);
        io.value("noteColor", &PianoRoll::noteColor_);
        io.value("octaveLabels", &PianoRoll::showOctave_);
        io.value("velocity", &PianoRoll::showVelocity_);
        io.value("velocityLane", &PianoRoll::showLane_);
        io.value("laneHeight", &PianoRoll::laneH_, 10.0f, 10000.0f);
        io.value("multiSelect", &PianoRoll::multi_);
    }
    static void saved(const PianoRoll& w, json& j)
    {
        if (w.notes_.empty()) return;
        json notes = json::array();
        notes.reserve(w.notes_.size());
        for (const PianoNote& n: w.notes_) notes.push_back(jsonArray(n.pitch, n.start, n.length, n.velocity));
        j["notes"] = ct::detail::move(notes);
    }
    static void loaded(PianoRoll& w, const json& j)
    {
        w.setPitchRange(w.pitchLo_, w.pitchHi_);
        w.setTimeRange(w.viewStart_, w.viewEnd_);
        w.setMultiSelect(w.multi_);
        for (const json& n: listOf(j, "notes").items())
        {
            if (!n.is_array() || n.size() < 4u) continue;
            PianoNote note{ 60, 0.0f, 1.0f, 0.8f };
            fromJson(n[0], note.pitch);
            fromJson(n[1], note.start);
            fromJson(n[2], note.length);
            fromJson(n[3], note.velocity);
            w.addNote(note.pitch, note.start, note.length, note.velocity);
        }
    }
    template<typename Io>
    static void fields(Io& io, StepSequencer*)
    {
        io.value("stepsPerBeat", &StepSequencer::stepsPerBeat_, 1, 1024);
        io.value("defaultVelocity", &StepSequencer::defaultVelocity_, 0.0f, 1.0f);
        io.value("nameWidth", &StepSequencer::nameWidth_, 0.0f, 4096.0f);
        io.value("playStep", &StepSequencer::playStep_, -1, 1023);
    }
    static void saved(const StepSequencer& w, json& j)
    {
        j["steps"] = w.steps_;
        json rows = json::array();
        for (int r = 0; r < w.rowCount(); ++r)
        {
            const auto& row = w.rows_[static_cast<size_t>(r)];
            json one = json::object();
            if (!row.name.empty()) one["name"] = row.name;
            if (row.hasColor) one["color"] = colorToJson(row.color);
            json hits = json::array(); // step, velocity, step, velocity...
            for (int s = 0; s < w.steps_; ++s)
                if (w.step(r, s) > 0.0f)
                {
                    hits.push_back(json(s));
                    hits.push_back(json(w.step(r, s)));
                }
            if (!hits.empty()) one["hits"] = ct::detail::move(hits);
            rows.push_back(ct::detail::move(one));
        }
        j["rows"] = ct::detail::move(rows);
    }
    static void loaded(StepSequencer& w, const json& j)
    {
        int steps = w.steps_;
        if (j.contains("steps")) fromJson(j["steps"], steps);
        const json& rows = listOf(j, "rows");
        w.setSize(rows.empty() ? w.rowCount() : static_cast<int>(min2(static_cast<int>(rows.size()), 1024)), steps);
        for (int r = 0; r < w.rowCount() && r < static_cast<int>(rows.size()); ++r)
        {
            const json& one = rows[r];
            String name;
            if (one.contains("name")) fromJson(one["name"], name);
            w.setRowName(r, name);
            if (one.contains("color"))
            {
                Color color;
                fromJson(one["color"], color);
                w.setRowColor(r, color);
            }
            const json& hits = listOf(one, "hits");
            for (size_t i = 0; i + 1 < hits.size(); i += 2)
            {
                int step = -1;
                float velocity = 0.0f;
                fromJson(hits[i], step);
                fromJson(hits[i + 1], velocity);
                w.setStep(r, step, velocity);
            }
        }
    }
    template<typename Io>
    static void bandFields(Io& io)
    {
        io.name("type", &EqBand::type, kBands);
        io.value("frequency", &EqBand::frequency);
        io.value("gain", &EqBand::gain);
        io.value("q", &EqBand::q);
        io.value("enabled", &EqBand::enabled);
    }
    template<typename Io>
    static void fields(Io& io, EqualizerCurve*)
    {
        io.value("sampleRate", &EqualizerCurve::sampleRate_, 1000.0f, 1e7f);
        io.value("gainRange", &EqualizerCurve::range_, 1.0f, 200.0f);
        io.value("ownCurveColor", &EqualizerCurve::hasCurveColor_);
        io.value("curveColor", &EqualizerCurve::curveColor_);
    }
    static void saved(const EqualizerCurve& w, json& j)
    {
        if (!w.bands_.empty()) j["bands"] = listToJson(w.bands_, [](auto& io) { bandFields(io); });
    }
    static void loaded(EqualizerCurve& w, const json& j)
    {
        listFromJson<EqBand>(listOf(j, "bands"), [](auto& io) { bandFields(io); }, [&w](const EqBand& b) { w.addBand(b); });
    }
    static void saved(const Spectrogram& w, json& j)
    {
        const Spectrogram plain;
        if (w.columns_ != plain.columns_) j["history"] = w.columns_;
        if (w.low_ != plain.low_ || w.high_ != plain.high_) j["range"] = jsonArray(w.low_, w.high_);
        if (w.sampleRate_ != plain.sampleRate_) j["sampleRate"] = w.sampleRate_;
        if (w.log_ != plain.log_) j["logFrequency"] = w.log_;
        if (w.labels_ != plain.labels_) j["showLabels"] = w.labels_;
        if (w.palette_ != plain.palette_) j["palette"] = nameOf(w.palette_, kPalettes);
    }
    static void loaded(Spectrogram& w, const json& j)
    {
        int columns = w.columns_;
        float low = w.low_, high = w.high_, rate = w.sampleRate_;
        bool log = w.log_, labels = w.labels_;
        Spectrogram::Palette palette = w.palette_;
        const json& range = listOf(j, "range");
        if (j.contains("history")) fromJson(j["history"], columns);
        if (range.size() >= 2u)
        {
            fromJson(range[0], low);
            fromJson(range[1], high);
        }
        if (j.contains("sampleRate")) fromJson(j["sampleRate"], rate);
        if (j.contains("logFrequency")) fromJson(j["logFrequency"], log);
        if (j.contains("showLabels")) fromJson(j["showLabels"], labels);
        if (j.contains("palette")) fromName(j["palette"], palette, kPalettes);
        w.setHistory(columns);
        w.setRange(low, high);
        w.setSampleRate(rate);
        w.setLogFrequency(log);
        w.setShowLabels(labels);
        w.setPalette(palette);
    }
    template<typename Io>
    static void fields(Io& io, BalanceWheel*)
    {
        io.value("label", &BalanceWheel::label_);
        io.value("x", &BalanceWheel::x_, -1.0f, 1.0f);
        io.value("y", &BalanceWheel::y_, -1.0f, 1.0f);
        io.value("low", &BalanceWheel::low_);
        io.value("high", &BalanceWheel::high_);
        io.value("neutral", &BalanceWheel::neutral_);
        io.value("level", &BalanceWheel::level_);
    }

    // ── Automotive ────────────────────────────────────────────────────────
    template<typename Io>
    static void fields(Io& io, RadialGauge*)
    {
        io.value("min", &RadialGauge::min_);
        io.value("max", &RadialGauge::max_);
        io.value("beyondRange", &RadialGauge::beyond_);
        io.value("startAngle", &RadialGauge::startAngle_);
        io.value("sweepAngle", &RadialGauge::sweepAngle_);
        io.value("arcWidth", &RadialGauge::arcWidth_);
        io.value("unit", &RadialGauge::unit_);
        io.value("label", &RadialGauge::label_);
        io.value("showTicks", &RadialGauge::showTicks_);
        io.value("tickInterval", &RadialGauge::tickInterval_);
        io.value("decimals", &RadialGauge::decimals_, 0, 9);
        io.value("arcColor", &RadialGauge::arcColor_);
        io.value("arcBgColor", &RadialGauge::arcBgColor_);
        io.value("glowColor", &RadialGauge::glowColor_);
        io.value("valueColor", &RadialGauge::valueColor_);
        io.value("glow", &RadialGauge::showGlow_);
        io.value("needle", &RadialGauge::showNeedle_);
        io.value("needleColor", &RadialGauge::needleColor_);
        io.value("needleWidth", &RadialGauge::needleWidth_);
        io.value("needleLength", &RadialGauge::needleLen_);
        io.value("filledArc", &RadialGauge::filledArc_);
    }
    static void saved(const RadialGauge& w, json& j)
    {
        if (w.hasValue()) j["value"] = w.given_;
        else
            j["value"] = json();
    }
    static void loaded(RadialGauge& w, const json& j)
    {
        w.setRange(w.min_, w.max_);
        float value = 0.0f;
        if (!j.contains("value")) return;
        if (j["value"].is_null()) value = NAN;
        else
            fromJson(j["value"], value);
        w.setValue(value);
    }
    template<typename Io>
    static void fields(Io& io, PowerBar*)
    {
        io.value("min", &PowerBar::min_);
        io.value("max", &PowerBar::max_);
        io.value("value", &PowerBar::value_);
        io.value("unit", &PowerBar::unit_);
        io.value("showTicks", &PowerBar::showTicks_);
        io.value("tickCount", &PowerBar::tickCount_, 0, 10000);
        io.value("positiveColor", &PowerBar::posColor_);
        io.value("negativeColor", &PowerBar::negColor_);
        io.value("barBgColor", &PowerBar::barBgColor_);
    }
    template<typename Io>
    static void fields(Io& io, InfoTile*)
    {
        io.value("icon", &InfoTile::icon_);
        io.value("value", &InfoTile::value_);
        io.value("suffix", &InfoTile::suffix_);
        io.value("iconColor", &InfoTile::iconColor_);
        io.value("valueColor", &InfoTile::valueColor_);
    }
    static void saved(const DriveMode& w, json& j)
    {
        json modes = json::array();
        for (const auto& m: w.modes_)
        {
            json one = json::object();
            one["name"] = m.name;
            one["color"] = colorToJson(m.color);
            modes.push_back(ct::detail::move(one));
        }
        if (!modes.empty()) j["modes"] = ct::detail::move(modes);
        if (w.current_ != 0) j["mode"] = w.current_;
    }
    static void loaded(DriveMode& w, const json& j)
    {
        for (const json& one: listOf(j, "modes").items())
        {
            String name;
            Color color;
            if (one.contains("name")) fromJson(one["name"], name);
            if (one.contains("color")) fromJson(one["color"], color);
            w.addMode(name, color);
        }
        int mode = 0;
        if (j.contains("mode")) fromJson(j["mode"], mode);
        w.setMode(mode);
    }
    template<typename Io>
    static void fields(Io& io, DigitalSpeed*)
    {
        io.value("value", &DigitalSpeed::value_);
        io.value("scale", &DigitalSpeed::scale_, 0.0f, 1000.0f);
        io.value("unit", &DigitalSpeed::unit_);
        io.value("valueColor", &DigitalSpeed::valueColor_);
        io.value("unitColor", &DigitalSpeed::unitColor_);
    }
    template<typename Io>
    static void fields(Io& io, BatteryGauge*)
    {
        io.value("percent", &BatteryGauge::percent_, 0.0f, 100.0f);
        io.value("charging", &BatteryGauge::charging_);
    }

    // ── Charts and curves ─────────────────────────────────────────────────
    template<typename Io>
    static void chartSeriesFields(Io& io)
    {
        io.value("name", &ChartSeries::name);
        io.value("values", &ChartSeries::values);
        io.value("x", &ChartSeries::xs);
        io.value("samples", &ChartSeries::samples);
        io.value("color", &ChartSeries::color);
        io.value("visible", &ChartSeries::visible);
        io.value("line", &ChartSeries::line);
        io.value("markers", &ChartSeries::markers);
    }
    template<typename Io>
    static void fields(Io& io, Chart*)
    {
        io.name("kind", &Chart::kind_, kCharts);
        io.value("title", &Chart::title_);
        io.value("xTitle", &Chart::xTitle_);
        io.value("yTitle", &Chart::yTitle_);
        io.value("palette", &Chart::palette_);
        io.name("legend", &Chart::legendPosition_, kLegends);
        io.value("showValues", &Chart::showValues_);
        io.value("showPercent", &Chart::showPercent_);
        io.value("showGrid", &Chart::showGrid_);
        io.value("drawBackground", &Chart::drawBackground_);
        io.value("background", &Chart::background_);
        io.value("suffix", &Chart::valueSuffix_);
        io.value("decimals", &Chart::valueDecimals_, -1, 9);
        io.value("donutRatio", &Chart::donutRatio_, 0.0f, 0.95f);
        io.value("markerSize", &Chart::markerSize_, 0.0f, 1000.0f);
        io.value("lineWidth", &Chart::lineWidth_, 0.0f, 1000.0f);
    }
    static void saved(const Chart& w, json& j)
    {
        if (w.thousandsSeparator_) j["thousands"] = String(&w.thousandsSeparator_, 1);
        if (w.bins_ != 10) j["bins"] = w.bins_;
        if (!w.categories_.empty()) j["categories"] = toJson(w.categories_);
        json hidden = json::array();
        for (int i = 0; i < w.categoryCount(); ++i)
            if (!w.categoryVisible(i)) hidden.push_back(json(i));
        if (!hidden.empty()) j["hidden"] = ct::detail::move(hidden);
        if (!w.series_.empty()) j["series"] = listToJson(w.series_, [](auto& io) { chartSeriesFields(io); });
    }
    static void loaded(Chart& w, const json& j)
    {
        String sep;
        ct::Vector<String> categories;
        if (j.contains("thousands")) fromJson(j["thousands"], sep);
        if (!sep.empty()) w.setThousandsSeparator(sep[0]);
        if (j.contains("categories")) fromJson(j["categories"], categories);
        w.setCategories(categories);
        listFromJson<ChartSeries>(listOf(j, "series"), [](auto& io) { chartSeriesFields(io); }, [&w](ChartSeries& s) { w.series_.push_back(ct::detail::move(s)); });
        for (const json& i: listOf(j, "hidden").items())
        {
            int index = -1;
            fromJson(i, index);
            w.setCategoryVisible(index, false);
        }
        int bins = w.bins_;
        if (j.contains("bins")) fromJson(j["bins"], bins);
        w.bins_ = 0; // (so that setBins counts the samples)
        w.setBins(clamp(bins, 1, 65536));
        ++w.dataVersion_;
    }
    template<typename Io>
    static void plotSeriesFields(Io& io)
    {
        io.value("name", &PlotSeries::name);
        io.value("color", &PlotSeries::color);
        io.name("type", &PlotSeries::type, kPlots);
        io.value("visible", &PlotSeries::visible);
        io.value("lineWidth", &PlotSeries::lineWidth);
        io.value("values", &PlotSeries::values);
    }
    template<typename Io>
    static void fields(Io& io, PlotWidget*)
    {
        io.value("title", &PlotWidget::title_);
        io.value("xLabel", &PlotWidget::xLabel_);
        io.value("yLabel", &PlotWidget::yLabel_);
        io.value("min", &PlotWidget::yMin_);
        io.value("max", &PlotWidget::yMax_);
        io.value("fixedRange", &PlotWidget::fixedY_);
        io.value("autoRange", &PlotWidget::autoY_);
        io.value("maxPoints", &PlotWidget::maxPoints_);
        io.value("viewStart", &PlotWidget::viewXMin_);
        io.value("viewEnd", &PlotWidget::viewXMax_);
        io.value("showGrid", &PlotWidget::showGrid_);
        io.value("showLegend", &PlotWidget::showLegend_);
    }
    static void saved(const PlotWidget& w, json& j)
    {
        if (!w.series_.empty()) j["series"] = listToJson(w.series_, [](auto& io) { plotSeriesFields(io); });
    }
    static void loaded(PlotWidget& w, const json& j)
    {
        listFromJson<PlotSeries>(listOf(j, "series"), [](auto& io) { plotSeriesFields(io); },
                [&w](PlotSeries& s)
                {
                    const int i = w.addSeries(s.name, s.color, s.type);
                    w.series_[static_cast<size_t>(i)].lineWidth = s.lineWidth;
                    w.setPoints(i, s.values);
                    w.setSeriesVisible(i, s.visible);
                });
        if (!w.fixedY_) return;
        w.viewYMin_ = w.yMin_;
        w.viewYMax_ = w.yMax_;
    }
    template<typename Io>
    static void fields(Io& io, HistogramWidget*)
    {
        io.value("autoRange", &HistogramWidget::autoRange_);
        io.value("min", &HistogramWidget::rangeMin_);
        io.value("max", &HistogramWidget::rangeMax_);
        io.value("logScale", &HistogramWidget::logScale_);
        io.value("showValues", &HistogramWidget::showValues_);
        io.value("showMean", &HistogramWidget::showMean_);
        io.value("barColor", &HistogramWidget::barColor_);
        io.value("title", &HistogramWidget::title_);
    }
    static void saved(const HistogramWidget& w, json& j)
    {
        if (w.binCount_ != 32) j["bins"] = w.binCount_;
        if (!w.rawData_.empty()) j["data"] = toJson(w.rawData_);
        else if (!w.bins_.empty())
            j["counts"] = toJson(w.bins_);
    }
    static void loaded(HistogramWidget& w, const json& j)
    {
        int bins = w.binCount_;
        if (j.contains("bins")) fromJson(j["bins"], bins);
        w.setBinCount(bins);
        ct::Vector<float> data;
        if (j.contains("data"))
        {
            fromJson(j["data"], data);
            w.setData(data);
        }
        else if (j.contains("counts"))
        {
            fromJson(j["counts"], data);
            w.setBins(data, w.rangeMin_, w.rangeMax_);
        }
    }
    template<typename Io>
    static void fields(Io& io, GradientEditor*)
    {
        io.value("barHeight", &GradientEditor::barHeight_, 0.0f, 10000.0f);
        io.value("showAlpha", &GradientEditor::showAlpha_);
    }
    static void saved(const GradientEditor& w, json& j)
    {
        json stops = json::array();
        for (const GradientStop& s: w.stops_) stops.push_back(jsonArray(s.pos, s.color.r, s.color.g, s.color.b, s.color.a));
        j["stops"] = ct::detail::move(stops);
    }
    static void loaded(GradientEditor& w, const json& j)
    {
        if (!j.contains("stops")) return;
        w.clearStops();
        for (const json& s: listOf(j, "stops").items())
        {
            if (!s.is_array() || s.size() < 5u) continue;
            float pos = 0.0f;
            fromJson(s[0], pos);
            w.addStop(pos, Color(jsonValue<uint8_t>(s[1]), jsonValue<uint8_t>(s[2]), jsonValue<uint8_t>(s[3]), jsonValue<uint8_t>(s[4])));
        }
        w.selected_ = -1;
    }
    template<typename Io>
    static void keyFields(Io& io)
    {
        io.value("time", &CurveKey::time);
        io.value("value", &CurveKey::value);
        io.value("inX", &CurveKey::tanInX);
        io.value("inY", &CurveKey::tanInY);
        io.value("outX", &CurveKey::tanOutX);
        io.value("outY", &CurveKey::tanOutY);
        io.name("tangents", &CurveKey::tangentMode, kTangents);
    }
    template<typename Io>
    static void fields(Io& io, CurveEditor*)
    {
        io.value("bgColor", &CurveEditor::bgColor_);
        io.value("startTime", &CurveEditor::viewMinT_);
        io.value("endTime", &CurveEditor::viewMaxT_);
        io.value("low", &CurveEditor::viewMinV_);
        io.value("high", &CurveEditor::viewMaxV_);
        io.value("snapTime", &CurveEditor::snapTime_, 0.0f, 1e9f);
        io.value("snapValue", &CurveEditor::snapValue_, 0.0f, 1e9f);
        io.value("limited", &CurveEditor::limited_);
        io.value("minTime", &CurveEditor::limMinT_);
        io.value("maxTime", &CurveEditor::limMaxT_);
        io.value("minValue", &CurveEditor::limMinV_);
        io.value("maxValue", &CurveEditor::limMaxV_);
        io.value("doubleClickEdit", &CurveEditor::doubleClickEdit_);
        io.value("monotone", &CurveEditor::monotone_);
        io.value("playhead", &CurveEditor::playhead_);
        io.value("showPlayhead", &CurveEditor::showPlayhead_);
        io.value("multiSelect", &CurveEditor::multi_);
    }
    static void saved(const CurveEditor& w, json& j)
    {
        json curves = json::array();
        for (const CurveData& c: w.curves_)
        {
            json one = json::object();
            one["name"] = c.name;
            one["color"] = colorToJson(c.color);
            if (!c.visible) one["visible"] = false;
            one["keys"] = listToJson(c.keys, [](auto& io) { keyFields(io); });
            curves.push_back(ct::detail::move(one));
        }
        if (!curves.empty()) j["curves"] = ct::detail::move(curves);
    }
    static void loaded(CurveEditor& w, const json& j)
    {
        w.setMultiSelect(w.multi_);
        w.setViewRange(w.viewMinT_, w.viewMaxT_, w.viewMinV_, w.viewMaxV_);
        for (const json& one: listOf(j, "curves").items())
        {
            String name;
            Color color;
            bool visible = true;
            if (one.contains("name")) fromJson(one["name"], name);
            if (one.contains("color")) fromJson(one["color"], color);
            if (one.contains("visible")) fromJson(one["visible"], visible);
            CurveData& c = w.curves_[static_cast<size_t>(w.addCurve(name, color))];
            c.visible = visible;
            // (the keys of a curve are in the order of their times: one that goes back is left out)
            listFromJson<CurveKey>(listOf(one, "keys"), [](auto& io) { keyFields(io); },
                    [&c](const CurveKey& k)
                    {
                        if (c.keys.empty() || k.time >= c.keys.back().time) c.keys.push_back(k);
                    });
        }
    }

    // ── What the application feeds: how it looks, not what is in it ───────
    template<typename C, typename Io>
    static void columnFields(Io& io)
    {
        io.value("name", &C::name);
        io.value("width", &C::width, 0.0f, 100000.0f);
        io.value("minWidth", &C::minWidth, 0.0f, 100000.0f);
        io.value("sortable", &C::sortable);
        io.value("readOnly", &C::readOnly);
        io.value("stretch", &C::stretch);
    }
    template<typename G>
    static void saveColumns(const G& w, json& j)
    {
        if (!w.columns_.empty()) j["columns"] = listToJson(w.columns_, [](auto& io) { columnFields<typename G::Column>(io); });
    }
    template<typename G>
    static void loadColumns(G& w, const json& j)
    {
        listFromJson<typename G::Column>(listOf(j, "columns"), [](auto& io) { columnFields<typename G::Column>(io); },
                [&w](const typename G::Column& c) { w.columns_.push_back(c); });
        w.invalidateColumns();
    }
    template<typename Io>
    static void fields(Io& io, DataGrid*)
    {
        io.value("stretchLast", &DataGrid::stretchLast_);
        io.value("multiSelect", &DataGrid::multiSelect_);
        io.value("checkboxes", &DataGrid::showCheckboxes_);
        io.value("zebra", &DataGrid::zebraStripes_);
        io.value("readOnly", &DataGrid::readOnly_);
    }
    static void saved(const DataGrid& w, json& j)
    {
        saveColumns(w, j);
    }
    static void loaded(DataGrid& w, const json& j)
    {
        loadColumns(w, j);
    }
    template<typename Io>
    static void fields(Io& io, TreeGrid*)
    {
        io.value("stretchLast", &TreeGrid::stretchLast_);
        io.value("multiSelect", &TreeGrid::multiSelect_);
        io.value("checkboxes", &TreeGrid::showChecks_);
        io.value("checksFollow", &TreeGrid::checkFollows_);
        io.value("zebra", &TreeGrid::zebraStripes_);
        io.value("readOnly", &TreeGrid::readOnly_);
        io.value("indent", &TreeGrid::indentWidth_, 0.0f, 1000.0f);
        io.value("rowHeight", &TreeGrid::rowHeight_, 4.0f, 1000.0f);
    }
    static void saved(const TreeGrid& w, json& j)
    {
        saveColumns(w, j);
    }
    static void loaded(TreeGrid& w, const json& j)
    {
        loadColumns(w, j);
    }
    template<typename Io>
    static void fields(Io& io, TreeView*)
    {
        io.value("multiSelect", &TreeView::multiSelect_);
        io.value("drag", &TreeView::dragEnabled_);
        io.value("rename", &TreeView::renameEnabled_);
    }
    template<typename Io>
    static void fields(Io& io, Outliner*)
    {
        io.value("drag", &Outliner::dragEnabled_);
        io.value("multiSelect", &Outliner::multiSelect_);
        io.value("rename", &Outliner::renameEnabled_);
    }
    template<typename Io>
    static void fields(Io& io, PropertyGrid*)
    {
        io.value("descHeight", &PropertyGrid::descHeight_, 0.0f, 10000.0f);
        io.value("resetButtons", &PropertyGrid::resetButtons_);
    }
    template<typename Io>
    static void fields(Io& io, AssetBrowser*)
    {
        io.value("path", &AssetBrowser::path_);
        io.name("view", &AssetBrowser::viewMode_, kViews);
        io.value("thumbSize", &AssetBrowser::thumbSize_, 24.0f, 10000.0f);
        io.value("multiSelect", &AssetBrowser::multiSelect_);
        io.value("rename", &AssetBrowser::renameEnabled_);
    }
    template<typename Io>
    static void fields(Io& io, ThumbnailGrid*)
    {
        io.value("thumbWidth", &ThumbnailGrid::thumbW_, 1.0f, 10000.0f);
        io.value("thumbHeight", &ThumbnailGrid::thumbH_, 1.0f, 10000.0f);
        io.value("spacing", &ThumbnailGrid::spacing_, 0.0f, 10000.0f);
        io.value("showLabels", &ThumbnailGrid::showLabels_);
        io.value("cardRadius", &ThumbnailGrid::cardRadius_, 0.0f, 10000.0f);
        io.value("labelSize", &ThumbnailGrid::labelSize_, 1.0f, 1000.0f);
        io.value("bgColor", &ThumbnailGrid::bgColor_);
        io.value("multiSelect", &ThumbnailGrid::multiSelect_);
        io.value("renameEnabled", &ThumbnailGrid::renameEnabled_);
    }
    template<typename Io>
    static void fields(Io& io, ConsoleWidget*)
    {
        io.value("timestamps", &ConsoleWidget::showTimestamp_);
        io.value("autoScroll", &ConsoleWidget::autoScroll_);
        io.value("collapse", &ConsoleWidget::collapse_);
        io.value("toolbar", &ConsoleWidget::showToolbar_);
        io.value("input", &ConsoleWidget::showInput_);
    }
    template<typename Io>
    static void fields(Io& io, NodeEditor*)
    {
        io.value("bgColor", &NodeEditor::bgColor_);
        io.value("gridSnap", &NodeEditor::gridSnap_, 0.0f, 10000.0f);
        io.value("multiSelect", &NodeEditor::multiSelect_);
        io.value("minimap", &NodeEditor::minimap_);
        io.value("minimapWidth", &NodeEditor::minimapW_, 40.0f, 2000.0f);
        io.value("minimapHeight", &NodeEditor::minimapH_, 40.0f, 2000.0f);
    }
    static void loaded(NodeEditor& w, const json&)
    {
        w.acceptsFocus_ = w.editRequests_ || w.multiSelect_;
    }
    template<typename Io>
    static void fields(Io& io, Timeline*)
    {
        io.value("bgColor", &Timeline::bgColor_);
        io.value("fps", &Timeline::fps_, 0.001, 100000.0);
        io.value("snapping", &Timeline::snapping_);
        io.value("wheelScrollsTracks", &Timeline::wheelScrollsTracks_);
    }
    template<typename Io>
    static void fields(Io& io, TilePalette*)
    {
        io.value("tileWidth", &TilePalette::tileW_, 1, 65536);
        io.value("tileHeight", &TilePalette::tileH_, 1, 65536);
        io.value("spacing", &TilePalette::spacing_, 0, 65536);
        io.value("margin", &TilePalette::margin_, 0, 65536);
        io.value("showGrid", &TilePalette::showGrid_);
    }
    template<typename Io>
    static void fields(Io& io, SpriteSheetEditor*)
    {
        io.value("snap", &SpriteSheetEditor::snap_, 1, 65536);
    }

    // ── Views ─────────────────────────────────────────────────────────────
    template<typename Io>
    static void fields(Io& io, Canvas*)
    {
        io.value("bgColor", &Canvas::bgColor_);
    }
    template<typename Io>
    static void fields(Io& io, ImageView*)
    {
        io.value("tint", &ImageView::tint_);
        io.value("fitRadius", &ImageView::fitRadius_);
        io.value("icon", &ImageView::icon_);
        io.value("iconSize", &ImageView::iconSize_, 0.0f, 10000.0f);
    }
    static void saved(const ImageView& w, json& j)
    {
        if (w.offsetX_ != 0 || w.offsetY_ != 0) j["offset"] = jsonArray(w.offsetX_, w.offsetY_);
    }
    static void loaded(ImageView& w, const json& j)
    {
        const json& o = listOf(j, "offset");
        if (o.size() < 2u) return;
        fromJson(o[0], w.offsetX_);
        fromJson(o[1], w.offsetY_);
    }
    template<typename Io>
    static void fields(Io& io, VideoCanvas*)
    {
        io.name("fit", &VideoCanvas::fit_, kFits);
        io.value("pixelAspect", &VideoCanvas::pixelAspect_, 0.01f, 100.0f);
        io.value("margin", &VideoCanvas::margin_, 0.0f, 10000.0f);
        io.value("background", &VideoCanvas::background_);
        io.value("checkerboard", &VideoCanvas::checker_);
        io.value("grid", &VideoCanvas::grid_);
        io.value("safeAreas", &VideoCanvas::safe_);
        io.value("quarterTurns", &VideoCanvas::turns_, 0, 3);
        io.value("flipX", &VideoCanvas::flipX_);
        io.value("flipY", &VideoCanvas::flipY_);
    }
    template<typename Io>
    static void fields(Io& io, Viewport3D*)
    {
        io.value("flipY", &Viewport3D::flipY_);
        io.value("orbitSpeed", &Viewport3D::orbitSpeed_);
        io.value("panSpeed", &Viewport3D::panSpeed_);
        io.value("zoomSpeed", &Viewport3D::zoomSpeed_);
        io.value("yaw", &Viewport3D::yaw_);
        io.value("pitch", &Viewport3D::pitch_);
    }
    template<typename Io>
    static void fields(Io& io, ViewCube*)
    {
        io.value("yaw", &ViewCube::yaw_);
        io.value("pitch", &ViewCube::pitch_);
        io.value("animMs", &ViewCube::animMs_, 0.0f, 1e6f);
        io.value("orbitSpeed", &ViewCube::orbitSpeed_);
        io.value("axes", &ViewCube::axesVisible_);
    }
    template<typename Io>
    static void fields(Io& io, Gizmo2D*)
    {
        io.value("x", &Gizmo2D::posX_);
        io.value("y", &Gizmo2D::posY_);
        io.value("rotation", &Gizmo2D::rotation_);
        io.value("scaleX", &Gizmo2D::scaleX_);
        io.value("scaleY", &Gizmo2D::scaleY_);
        io.name("mode", &Gizmo2D::mode_, kModes);
        io.value("snapTranslate", &Gizmo2D::snapTranslate_);
        io.value("snapRotate", &Gizmo2D::snapRotate_);
        io.value("snapScale", &Gizmo2D::snapScale_);
        io.value("axisLength", &Gizmo2D::axisLen_);
        io.value("handleSize", &Gizmo2D::handleSize_);
    }

    // ── The two bars of icons ─────────────────────────────────────────────
    static void saved(const SideTabBar& w, json& j)
    {
        saveBar(w, j);
    }
    static void loaded(SideTabBar& w, const json& j)
    {
        loadBar(&w, j);
    }
    static void saved(const ToolBar& w, json& j)
    {
        saveBar(w, j);
    }
    static void loaded(ToolBar& w, const json& j)
    {
        loadBar(&w, j);
    }
    static void saveBar(const SideTabBar& w, json& j)
    {
        if (w.side() == SideTabBar::Side::Right) j["side"] = "Right";
        if (!w.collapsible()) j["collapsible"] = false;
        if (!w.showLabels()) j["showLabels"] = false;
        if (w.coloredIcons()) j["coloredIcons"] = true;
        if (w.railWidth() > 0.0f) j["railWidth"] = w.railWidth();
        j["buttonHeight"] = w.buttonHeight();
        j["iconSize"] = w.iconSize();
        j["pageWidth"] = w.pageWidth();
        j["currentIndex"] = w.currentIndex();
        // The children are the pages' contents, saved with their page so the
        // icon, label and state come back attached to the right widget.
        json pages = json::array();
        for (int i = 0; i < w.pageCount(); ++i)
        {
            json pj = json::object();
            pj["icon"] = static_cast<int>(w.pageIcon(i));
            pj["label"] = w.pageLabel(i);
            if (!w.pageTooltip(i).empty()) pj["tooltip"] = w.pageTooltip(i);
            if (!w.isPageEnabled(i)) pj["enabled"] = false;
            if (!w.isPageVisible(i)) pj["visible"] = false;
            if (w.pageBadge(i)) pj["badge"] = true;
            if (const Widget* content = w.pageWidget(i)) pj["content"] = WidgetSerializer::save(content);
            pages.push_back(pj);
        }
        j["pages"] = pages;
    }

    static void loadBar(SideTabBar* w, const json& j)
    {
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
                Widget* content = pj.contains("content") ? WidgetSerializer::load(pj["content"], w) : nullptr;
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
    }

    static void saveBar(const ToolBar& w, json& j)
    {
        if (w.coloredIcons()) j["coloredIcons"] = true;
        if (!w.bottomBorder()) j["bottomBorder"] = false;
        if (!w.isDraggable()) j["draggable"] = false;
        j["buttonSize"] = w.buttonSize();
        j["iconPadding"] = w.iconPadding();
        j["spacing"] = w.spacing();
        // The items, in the order they are drawn (a drag may have moved them). What is left out is what a file cannot
        // hold: the sprite sheet (image or texture, and its cell size), the images registered at run time (only the
        // built-in icons survive, as in the SideTabBar) and the connections to buttonClicked and toggleChanged. The id of
        // every item is saved (a bar that had items removed or dragged has ids that are not 1, 2, 3 in this order): a file
        // without them (saved before round 6) is loaded with the ids given again, from 1, in the order of the list.
        json items = json::array();
        for (int i = 0; i < w.itemCount(); ++i)
        {
            const int id = w.itemIdAt(i);
            json ij = json::object();
            ij["id"] = id;
            const ToolBar::ItemType kind = w.itemType(id);
            ij["type"] = kind == ToolBar::ItemType::Toggle ? "Toggle"
                    : kind == ToolBar::ItemType::Separator ? "Separator"
                    : kind == ToolBar::ItemType::Spacer    ? "Spacer"
                                                           : "Button";
            if (kind == ToolBar::ItemType::Button || kind == ToolBar::ItemType::Toggle)
            {
                if (w.itemCell(id) >= 0) ij["cell"] = w.itemCell(id);
                else
                    ij["icon"] = static_cast<int>(w.itemIcon(id));
                if (!w.itemTooltip(id).empty()) ij["tooltip"] = w.itemTooltip(id);
                if (!w.isItemEnabled(id)) ij["enabled"] = false;
                if (kind == ToolBar::ItemType::Toggle && w.isItemChecked(id)) ij["checked"] = true;
            }
            if (!w.isItemVisible(id)) ij["visible"] = false;
            if (!w.isItemDraggable(id)) ij["draggable"] = false;
            items.push_back(ij);
        }
        j["items"] = items;
    }

    static void loadBar(ToolBar* w, const json& j)
    {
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
    }

    // ── A type with nothing of these ──────────────────────────────────────
    static void saved(const Widget&, json&)
    {
    }
    static void loaded(Widget&, const json&)
    {
    }
    static void finished(Widget&, const json&)
    {
    }
    static bool ownChild(const Widget&, const Widget*)
    {
        return true;
    }
    static void childSaved(const Widget&, const Widget*, json&)
    {
    }
    static void childLoaded(Widget&, Widget*, const json&)
    {
    }

    // ── By type ───────────────────────────────────────────────────────────
    enum Children
    {
        Kept,  // its children are the application's
        Parts, // they are parts of the widget, which makes them itself (or saved() wrote them)
    };
    struct Type
    {
        void* id;
        const char* name;
        Children children;
        Widget* (*make)();
        void (*save)(const Widget&, json&);
        void (*load)(Widget&, const json&);
        void (*finish)(Widget&, const json&);
        bool (*own)(const Widget&, const Widget*);
        void (*saveChild)(const Widget&, const Widget*, json&);
        void (*loadChild)(Widget&, Widget*, const json&);
    };

    template<typename T>
    static Widget* create(T*)
    {
        return new T();
    }
    static Widget* create(BoxLayout*)
    {
        return new BoxLayout(LayoutDir::Vertical);
    }
    template<typename T>
    static Widget* make()
    {
        return create(static_cast<T*>(nullptr));
    }
    template<typename T>
    static void save(const Widget& w, json& j)
    {
        const T& self = static_cast<const T&>(w);
        T* plain = static_cast<T*>(make<T>());
        Saving<T> io{ self, *plain, j };
        fields(io, static_cast<T*>(nullptr));
        delete plain;
        saved(self, j);
    }
    template<typename T>
    static void load(Widget& w, const json& j)
    {
        T& self = static_cast<T&>(w);
        Loading<T> io{ self, j };
        fields(io, static_cast<T*>(nullptr));
        loaded(self, j);
    }
    template<typename T>
    static Type type(Children children = Kept)
    {
        Type t;
        t.id = T::classPtrStatic();
        t.name = T::typeNameStatic();
        t.children = children;
        t.make = &make<T>;
        t.save = &save<T>;
        t.load = &load<T>;
        t.finish = [](Widget& w, const json& j) { finished(static_cast<T&>(w), j); };
        t.own = [](const Widget& w, const Widget* c) { return ownChild(static_cast<const T&>(w), c); };
        t.saveChild = [](const Widget& w, const Widget* c, json& j) { childSaved(static_cast<const T&>(w), c, j); };
        t.loadChild = [](Widget& w, Widget* c, const json& j) { childLoaded(static_cast<T&>(w), c, j); };
        return t;
    }

    // (a type before the one it derives from)
    static const ct::Vector<Type>& types()
    {
        static const ct::Vector<Type> all = {
            type<Label>(), type<LinkLabel>(), type<Spacer>(), type<Line>(), type<Button>(), type<ImageButton>(), type<IconButton>(), type<Panel>(),
            type<CheckBox>(), type<RadioButton>(), type<Switch>(), type<Toolbar>(), type<BusyIndicator>(),
            type<Slider>(), type<ProgressBar>(), type<SpinBox>(), type<SpinSlider>(Parts), type<RangeSlider>(), type<DatePicker>(), type<TimePicker>(),
            type<ColorPicker>(), type<ColorButton>(Parts),
            type<TextInput>(), type<CodeEditor>(), type<TextEdit>(), type<RichText>(), type<SearchBar>(), type<ShortcutEdit>(), type<Breadcrumbs>(),
            type<ComboBox>(), type<ListBox>(Parts), type<ListWidget>(),
            type<BoxLayout>(), type<GridLayout>(), type<FormLayout>(), type<FlowLayout>(), type<AnchorLayout>(), type<BorderLayout>(), type<Overlay>(),
            type<Collapsible>(), type<StatusBar>(), type<StackLayout>(), type<Splitter>(), type<TabLayout>(), type<Carousel>(), type<PageView>(),
            type<SlidePanel>(), type<ScrollBar>(), type<ScrollView>(), type<FloatWindow>(), type<TitleBar>(Parts), type<DockPanel>(Parts),
            type<SideTabBar>(Parts), type<ToolBar>(Parts), type<MenuBar>(), type<SplitButton>(),
            type<Knob>(), type<Fader>(), type<LinearKnob>(), type<ADSRWidget>(), type<VUMeter>(), type<SpectrumAnalyzer>(), type<WaveformView>(),
            type<PianoRoll>(), type<StepSequencer>(), type<EqualizerCurve>(), type<Spectrogram>(), type<BalanceWheel>(),
            type<RadialGauge>(), type<PowerBar>(), type<InfoTile>(), type<DriveMode>(), type<DigitalSpeed>(), type<BatteryGauge>(),
            type<Chart>(), type<PlotWidget>(), type<HistogramWidget>(), type<GradientEditor>(), type<CurveEditor>(), type<PlotChart>(Parts),
            type<DataGrid>(Parts), type<TreeGrid>(Parts), type<TreeView>(Parts), type<Outliner>(Parts), type<PropertyGrid>(Parts), type<AssetBrowser>(Parts),
            type<ThumbnailGrid>(Parts), type<ConsoleWidget>(Parts), type<NodeEditor>(Parts), type<StateMachineEditor>(Parts), type<Timeline>(Parts),
            type<TilePalette>(), type<SpriteSheetEditor>(),
            type<Canvas>(), type<ImageView>(), type<VideoCanvas>(), type<Viewport3D>(), type<ViewCube>(), type<Gizmo2D>(),
            type<Widget>(),
        };
        return all;
    }
    static const Type& typeOf(const Widget* w)
    {
        const ct::Vector<Type>& all = types();
        for (const Type& t: all)
            if (w && w->isClassPtr(t.id)) return t;
        return all.back();
    }
    static const Type* typeNamed(const String& name)
    {
        for (const Type& t: types())
            if (name == t.name) return &t;
        return nullptr;
    }

    // ── What every widget has ─────────────────────────────────────────────
    static void saveBase(const Widget& w, json& j)
    {
        const Rect& r = w.rect_;
        if (!w.id_.empty()) j["id"] = w.id_;
        if (r.x != 0 || r.y != 0 || r.w != 0 || r.h != 0) j["rect"] = jsonArray(r.x, r.y, r.w, r.h);
        if (!w.visible_) j["visible"] = false;
        if (!w.enabled_) j["enabled"] = false;
        if (!(w.margins_ == Edges())) j["margins"] = edgesToJson(w.margins_);
        if (w.layoutAlign_ != Align::Fill) j["align"] = nameOf(w.layoutAlign_, kAligns);
        if (w.stretch_ != 0.0f) j["stretch"] = w.stretch_;
        if (w.fixedSize_.x != 0.0f || w.fixedSize_.y != 0.0f) j["fixedSize"] = jsonArray(w.fixedSize_.x, w.fixedSize_.y);
        if (!w.tooltip_.empty()) j["tooltip"] = w.tooltip_;
        if (w.tooltipDelay_ != 0.6f) j["tooltipDelay"] = w.tooltipDelay_;
        if (!w.tabStop_) j["tabStop"] = false;
        if (w.cursor_ != CursorType::Arrow) j["cursor"] = nameOf(w.cursor_, kCursors);
        if (w.tags_.empty()) return;
        ct::Vector<String> tags; // (in order: a set has none, and the same tree must give the same file)
        for (const String& t: w.tags_)
        {
            size_t at = 0;
            while (at < tags.size() && tags[at] < t) ++at;
            tags.insert(tags.begin() + static_cast<ptrdiff_t>(at), t);
        }
        j["tags"] = toJson(tags);
    }
    static void loadBase(Widget& w, const json& j)
    {
        float n[4] = { 0, 0, 0, 0 };
        const json& r = listOf(j, "rect");
        if (r.size() >= 4u)
        {
            for (size_t i = 0; i < 4; ++i) fromJson(r[i], n[i]);
            w.setRect({ n[0], n[1], n[2], n[3] });
        }
        if (j.contains("id")) fromJson(j["id"], w.id_);
        if (j.contains("visible")) w.setVisible(jsonValue<bool>(j["visible"]));
        if (j.contains("enabled")) w.setEnabled(jsonValue<bool>(j["enabled"]));
        if (j.contains("margins")) fromJson(j["margins"], w.margins_);
        if (j.contains("align")) fromName(j["align"], w.layoutAlign_, kAligns);
        if (j.contains("stretch")) fromJson(j["stretch"], w.stretch_);
        const json& size = listOf(j, "fixedSize");
        if (size.size() >= 2u)
        {
            fromJson(size[0], w.fixedSize_.x);
            fromJson(size[1], w.fixedSize_.y);
        }
        if (j.contains("tooltip")) fromJson(j["tooltip"], w.tooltip_);
        if (j.contains("tooltipDelay")) fromJson(j["tooltipDelay"], w.tooltipDelay_);
        if (j.contains("tabStop")) fromJson(j["tabStop"], w.tabStop_);
        if (j.contains("cursor")) fromName(j["cursor"], w.cursor_, kCursors);
        for (const json& t: listOf(j, "tags").items()) w.addTag(jsonValue<String>(t));
        w.markDirty();
        w.invalidateLayout();
    }
};

} // namespace retained
} // namespace ig

// ═════════════════════════════════════════════════════════════════════════════
//  Save and load
// ═════════════════════════════════════════════════════════════════════════════

String WidgetSerializer::typeName(const Widget* w)
{
    if (!w) return "Widget";
    // (a type the application registered is saved by its own name)
    if (factories().find(String(w->typeName()))) return w->typeName();
    return WidgetFields::typeOf(w).name;
}

json WidgetSerializer::save(const Widget* root)
{
    json j = json::object();
    if (!root) return j;
    const WidgetFields::Type& type = WidgetFields::typeOf(root);
    j["type"] = typeName(root);
    WidgetFields::saveBase(*root, j);
    type.save(*root, j);
    if (const WidgetSaver* saver = savers().find(String(root->typeName()))) (*saver)(root, j);
    if (type.children == WidgetFields::Parts) return j;

    json children = json::array();
    for (const Widget* child: root->children())
    {
        if (!type.own(*root, child)) continue;
        if (widget_cast<ListWidget>(root) && widget_cast<ScrollBar>(child)) continue;
        json cj = save(child);
        type.saveChild(*root, child, cj);
        children.push_back(ct::detail::move(cj));
    }
    if (!children.empty()) j["children"] = ct::detail::move(children);
    return j;
}

Widget* WidgetSerializer::load(const json& j, Widget* parent)
{
    if (!parent || !j.contains("type")) return nullptr;
    const String name = jsonValue<String>(j["type"]);
    Widget* w = nullptr;
    const WidgetFields::Type* type = nullptr;
    if (const WidgetFactory* factory = factories().find(name))
    {
        w = (*factory)(j, parent);
        if (!w) return nullptr;
        type = &WidgetFields::typeOf(w);
    }
    else
    {
        type = WidgetFields::typeNamed(name);
        if (!type)
        {
            fprintf(stderr, "WidgetSerializer: unknown type '%s'\n", name.c_str());
            return nullptr;
        }
        w = parent->addChild(type->make());
    }
    WidgetFields::loadBase(*w, j);
    type->load(*w, j);
    if (type->children == WidgetFields::Kept)
    {
        // (files of before have the scroll bars a view makes itself among its children)
        const bool ownBars = widget_cast<ScrollView>(w) || widget_cast<ListWidget>(w);
        for (const json& cj: listOf(j, "children").items())
        {
            if (ownBars && cj.contains("type") && jsonValue<String>(cj["type"]) == "ScrollBar") continue;
            if (Widget* child = load(cj, w)) type->loadChild(*w, child, cj);
        }
    }
    type->finish(*w, j);
    return w;
}

void WidgetSerializer::registerBuiltinTypes()
{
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
