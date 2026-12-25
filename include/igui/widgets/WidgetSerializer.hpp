#pragma once

#include "Widget.hpp"
#include <ct/json.hpp>

using json = ct::Json;

namespace ig
{
namespace retained
{
// ═════════════════════════════════════════════════════════════════════════════
//  WidgetSerializer - save / load widget trees to/from JSON
//
//  Every widget of the toolkit: how it looks and what is typed or chosen in it, only what differs from a new one, its
//  children and their place in it (tab, region, anchors), menus, docked panels. Not in a file: images, connections, the
//  group of a RadioButton, and what the application feeds (rows of grids and trees, clips, nodes, samples, logs).
// ═════════════════════════════════════════════════════════════════════════════

class WidgetSerializer
{
public:
    using WidgetFactory = ct::Function<Widget*(const json& j, Widget* parent)>;
    using WidgetSaver = ct::Function<void(const Widget* w, json& j)>;

    /// @brief A type of the application: the factory makes the widget from what was saved. The fields of the toolkit's class it
    ///        derives from and its children are saved and loaded as for that class; the saver adds what is its own.
    static void registerType(const String& typeName, WidgetFactory factory);
    static void registerType(const String& typeName, WidgetFactory factory, WidgetSaver saver);
    /// @brief The name a widget is saved with: its own when it is registered, else that of the toolkit's class it is.
    static String typeName(const Widget* w);

    // Serialize
    static json save(const Widget* root);
    static bool saveToFile(const Widget* root, const String& path);

    // Deserialize
    static Widget* load(const json& j, Widget* parent);
    static Widget* loadFromFile(const String& path, Widget* parent);

    /// @brief Not needed any more: the types of the toolkit are always known.
    static void registerBuiltinTypes();

private:
    static ct::HashMap<String, WidgetFactory>& factories();
    static ct::HashMap<String, WidgetSaver>& savers();
};


} // namespace retained
} // namespace ig
