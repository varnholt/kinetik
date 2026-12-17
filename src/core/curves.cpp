#include "core/curves.h"

namespace
{
// Handles of a bezier that eases like a straight line.
constexpr std::array<double, 4> linearHandles{1.0 / 3.0, 1.0 / 3.0, 2.0 / 3.0, 2.0 / 3.0};

double component(Vec2 v, CurveChannel channel)
{
   return ((channel == CurveChannel::TranslateX) || (channel == CurveChannel::ScaleX)) ? v.x : v.y;
}

template <typename Value, typename Read>
std::vector<ChannelKey> toChannelKeys(const Keys<Value>& keys, Read read)
{
   std::vector<ChannelKey> result;
   for (const auto& key : keys)
   {
      result.push_back({key.frame, read(key.value), key.curve});
   }
   return result;
}

template <typename Value>
Curve* curveAfter(Keys<Value>& keys, int keyIndex)
{
   return ((keyIndex >= 0) && (keyIndex + 1 < std::ssize(keys))) ? &keys[keyIndex].curve : nullptr;
}
}  // namespace

const char* curveChannelLabel(CurveChannel channel)
{
   switch (channel)
   {
      case CurveChannel::Rotate:
         return "Rotate";
      case CurveChannel::TranslateX:
         return "Move X";
      case CurveChannel::TranslateY:
         return "Move Y";
      case CurveChannel::ScaleX:
         return "Scale X";
      case CurveChannel::ScaleY:
         return "Scale Y";
   }
   return "";
}

std::vector<CurveChannel> keyedChannels(const BoneTimelines& timelines)
{
   std::vector<CurveChannel> channels;
   if (!timelines.rotate.empty())
   {
      channels.push_back(CurveChannel::Rotate);
   }
   if (!timelines.translate.empty())
   {
      channels.insert(channels.end(), {CurveChannel::TranslateX, CurveChannel::TranslateY});
   }
   if (!timelines.scale.empty())
   {
      channels.insert(channels.end(), {CurveChannel::ScaleX, CurveChannel::ScaleY});
   }
   return channels;
}

std::vector<ChannelKey> channelKeys(const BoneTimelines& timelines, CurveChannel channel)
{
   const auto read = [channel](Vec2 v) { return component(v, channel); };
   switch (channel)
   {
      case CurveChannel::Rotate:
         return toChannelKeys(timelines.rotate, [](double v) { return v; });
      case CurveChannel::TranslateX:
      case CurveChannel::TranslateY:
         return toChannelKeys(timelines.translate, read);
      case CurveChannel::ScaleX:
      case CurveChannel::ScaleY:
         return toChannelKeys(timelines.scale, read);
   }
   return {};
}

double channelValueAt(const BoneTimelines& timelines, CurveChannel channel, double frame)
{
   switch (channel)
   {
      case CurveChannel::Rotate:
         return sampleKeys(timelines.rotate, frame).value_or(0.0);
      case CurveChannel::TranslateX:
      case CurveChannel::TranslateY:
         return component(sampleKeys(timelines.translate, frame).value_or(Vec2{}), channel);
      case CurveChannel::ScaleX:
      case CurveChannel::ScaleY:
         return component(sampleKeys(timelines.scale, frame).value_or(Vec2{1, 1}), channel);
   }
   return 0.0;
}

Curve* segmentCurve(BoneTimelines& timelines, CurveChannel channel, int keyIndex)
{
   switch (channel)
   {
      case CurveChannel::Rotate:
         return curveAfter(timelines.rotate, keyIndex);
      case CurveChannel::TranslateX:
      case CurveChannel::TranslateY:
         return curveAfter(timelines.translate, keyIndex);
      case CurveChannel::ScaleX:
      case CurveChannel::ScaleY:
         return curveAfter(timelines.scale, keyIndex);
   }
   return nullptr;
}

void moveHandle(Curve& curve, Handle handle, double x, double y)
{
   if (curve.type != CurveType::Bezier)
   {
      curve.type = CurveType::Bezier;
      curve.handles = linearHandles;
   }
   const size_t first = (handle == Handle::Out) ? 0 : 2;
   curve.handles[first] = std::clamp(x, 0.0, 1.0);
   curve.handles[first + 1] = y;
}
