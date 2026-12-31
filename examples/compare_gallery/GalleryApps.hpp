#pragma once

namespace ig
{
class Context;
}

// The windows of the demo's "Examples" menu.
namespace igui_gallery
{

/// @brief One checkable item per app, inside an open menu.
void appsMenu(ig::Context& ui);
/// @brief The open ones.
void drawApps(ig::Context& ui);
/// @brief Opens one by its name in the menu, or "all". False when there is none.
bool openApp(const char* name);

} // namespace igui_gallery
