#include "editor/window_icon.h"

#include "editor/opengl.h"  // before GLFW, see there

#include <GLFW/glfw3.h>

#include <cstddef>
#include <vector>

#include "core/image.h"

extern const unsigned char appIcon[];
extern const std::size_t appIcon_size;

namespace
{
// The system picks the size closest to what it needs (small for the title bar, large for Alt+Tab)
// and scales it; whole fractions of the 512 pixel source keep the small sizes sharp.
constexpr int iconShrinkFactors[] = {2, 4, 8, 16, 32};
}  // namespace

void setWindowIcon(GLFWwindow* window)
{
   const auto source = decodeImage(appIcon, appIcon_size);
   if (!source)
   {
      return;
   }
   std::vector<Image> sizes;
   for (const int factor : iconShrinkFactors)
   {
      sizes.push_back(scaledDownAveraged(*source, factor));
   }
   std::vector<GLFWimage> images;
   for (Image& size : sizes)
   {
      images.push_back({size.width, size.height, reinterpret_cast<unsigned char*>(size.pixels.data())});
   }
   glfwSetWindowIcon(window, static_cast<int>(images.size()), images.data());
}
