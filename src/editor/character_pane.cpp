#include "editor/character_pane.h"

#include <algorithm>
#include <cmath>

#include "editor/theme.h"

namespace
{
constexpr float paneRounding = 4.0f;
}

ImVec2 fitIntoPane(ImVec2 paneMin, ImVec2 paneSize, int width, int height, float& scale)
{
   scale = std::min(paneSize.x / static_cast<float>(std::max(width, 1)), paneSize.y / static_cast<float>(std::max(height, 1)));
   return {paneMin.x + (paneSize.x - width * scale) * 0.5f, paneMin.y + (paneSize.y - height * scale) * 0.5f};
}

void drawPaneBackground(ImVec2 min, ImVec2 size)
{
   ImGui::GetWindowDrawList()->AddRectFilled(
      min, {min.x + size.x, min.y + size.y}, theme::color(theme::colors().appBackground), theme::px(paneRounding)
   );
}

float distanceToSegment(ImVec2 p, ImVec2 a, ImVec2 b)
{
   const float dx = b.x - a.x;
   const float dy = b.y - a.y;
   const float lengthSquared = dx * dx + dy * dy;
   const float t = (lengthSquared > 0) ? std::clamp(((p.x - a.x) * dx + (p.y - a.y) * dy) / lengthSquared, 0.0f, 1.0f) : 0.0f;
   const float x = a.x + dx * t - p.x;
   const float y = a.y + dy * t - p.y;
   return std::sqrt(x * x + y * y);
}

std::string boneChoices(const Rig& rig, const char* noneLabel)
{
   std::string choices = noneLabel;
   choices.push_back('\0');
   for (const BoneData& bone : rig.bones)
   {
      choices += bone.name;
      choices.push_back('\0');
   }
   choices.push_back('\0');
   return choices;
}
