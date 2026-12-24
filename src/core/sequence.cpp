#include "core/sequence.h"

#include <algorithm>
#include <cmath>

namespace
{
constexpr std::array<const char*, sequenceModes.size()>
   modeNames{"hold", "once", "loop", "pingpong", "onceReverse", "loopReverse", "pingpongReverse"};

// Spine adds this before rounding down, so a frame landing exactly on an image change shows it.
constexpr double roundingSlack = 0.0001;
}  // namespace

std::string sequenceImageName(const std::string& base, const Sequence& sequence, int index)
{
   std::string number = std::to_string(sequence.start + index);
   if (static_cast<int>(number.size()) < sequence.digits)
   {
      number.insert(0, static_cast<size_t>(sequence.digits) - number.size(), '0');
   }
   return base + number;
}

const char* sequenceModeName(SequenceMode mode)
{
   return modeNames[static_cast<size_t>(mode)];
}

SequenceMode sequenceModeNamed(const std::string& name)
{
   const auto it = std::ranges::find(modeNames, name);
   return (it == modeNames.end()) ? SequenceMode::Hold : sequenceModes[static_cast<size_t>(it - modeNames.begin())];
}

SequenceKey interpolate(const SequenceKey& a, const SequenceKey&, double)
{
   return a;
}

int sequenceIndexAt(const SequenceKey& key, int count, double framesSinceKey)
{
   int index = key.index;
   if ((key.mode == SequenceMode::Hold) || (count <= 0))
   {
      return std::clamp(index, 0, std::max(0, count - 1));
   }
   if (key.delay > 0)
   {
      index += static_cast<int>((framesSinceKey / key.delay) + roundingSlack);
   }
   const int bounce = (count * 2) - 2;  // images played forward and back again, ends once
   switch (key.mode)
   {
      case SequenceMode::Once:
         index = std::min(count - 1, index);
         break;
      case SequenceMode::Loop:
         index %= count;
         break;
      case SequenceMode::PingPong:
         index = (bounce == 0) ? 0 : (index % bounce);
         index = (index >= count) ? (bounce - index) : index;
         break;
      case SequenceMode::OnceReverse:
         index = std::max(count - 1 - index, 0);
         break;
      case SequenceMode::LoopReverse:
         index = count - 1 - (index % count);
         break;
      case SequenceMode::PingPongReverse:
         index = (bounce == 0) ? 0 : ((index + count - 1) % bounce);
         index = (index >= count) ? (bounce - index) : index;
         break;
      case SequenceMode::Hold:
         break;
   }
   return std::clamp(index, 0, count - 1);
}
