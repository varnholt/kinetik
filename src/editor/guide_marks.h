#pragma once

#include <string>
#include <string_view>
#include <vector>

#include <imgui.h>

// Outlines the controls a guide talks about, wherever they are drawn. The guide names the controls
// it wants; a panel offers its controls by name while it draws them.
namespace guide_marks
{
// The names to outline from now on; none ends it.
void want(std::vector<std::string> names);

// Outlines the control drawn last if it goes by a wanted name, and scrolls its panel to it once.
void item(std::string_view name);

// Outlines an area of the current window, in screen pixels, if it goes by a wanted name.
void area(std::string_view name, ImVec2 min, ImVec2 max);
}  // namespace guide_marks
