#include "core/slot_values.h"

#include <algorithm>
#include <ranges>

namespace
{
double blend(double a, double b, double t)
{
   return a + (b - a) * t;
}

bool contains(const std::vector<int>& values, int value)
{
   return std::ranges::find(values, value) != values.end();
}

// Moves every slot of `slots` one place towards the end of `order`, past a slot that is not
// moving; slots already at the end stay.
DrawOrder stepTowardsEnd(DrawOrder order, const std::vector<int>& slots)
{
   for (int i = static_cast<int>(order.size()) - 2; i >= 0; --i)
   {
      if (contains(slots, order[i]) && !contains(slots, order[i + 1]))
      {
         std::swap(order[i], order[i + 1]);
      }
   }
   return order;
}
}  // namespace

Color interpolate(const Color& a, const Color& b, double t)
{
   return {blend(a.r, b.r, t), blend(a.g, b.g, t), blend(a.b, b.b, t), blend(a.a, b.a, t)};
}

DrawOrder interpolate(const DrawOrder& a, const DrawOrder&, double)
{
   return a;
}

EventValue interpolate(const EventValue& a, const EventValue&, double)
{
   return a;
}

DrawOrder setupDrawOrder(int slotCount)
{
   DrawOrder order(std::max(0, slotCount));
   for (int i = 0; i < slotCount; ++i)
   {
      order[i] = i;
   }
   return order;
}

DrawOrder completeDrawOrder(const DrawOrder& order, int slotCount)
{
   DrawOrder complete;
   std::vector<bool> isPlaced(std::max(0, slotCount), false);
   for (int slot : order)
   {
      if ((slot >= 0) && (slot < slotCount) && !isPlaced[slot])
      {
         complete.push_back(slot);
         isPlaced[slot] = true;
      }
   }
   for (int slot = 0; slot < slotCount; ++slot)
   {
      if (!isPlaced[slot])
      {
         complete.push_back(slot);
      }
   }
   return complete;
}

DrawOrder movedInDrawOrder(const DrawOrder& order, const std::vector<int>& slots, DrawStep step)
{
   switch (step)
   {
      case DrawStep::Forward:
         return stepTowardsEnd(order, slots);
      case DrawStep::Backward:
      {
         DrawOrder reversed(order.rbegin(), order.rend());
         reversed = stepTowardsEnd(reversed, slots);
         return {reversed.rbegin(), reversed.rend()};
      }
      case DrawStep::ToFront:
      case DrawStep::ToBack:
      {
         DrawOrder moving;
         DrawOrder staying;
         for (int slot : order)
         {
            (contains(slots, slot) ? moving : staying).push_back(slot);
         }
         DrawOrder result = (step == DrawStep::ToFront) ? staying : moving;
         const DrawOrder& rest = (step == DrawStep::ToFront) ? moving : staying;
         result.insert(result.end(), rest.begin(), rest.end());
         return result;
      }
   }
   return order;
}

DrawOrder movedToPosition(const DrawOrder& order, int slot, int position)
{
   DrawOrder result = order;
   std::erase(result, slot);
   position = std::clamp(position, 0, static_cast<int>(result.size()));
   result.insert(result.begin() + position, slot);
   return result;
}
