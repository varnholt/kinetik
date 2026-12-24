#include "core/curves.h"

#include <cmath>

namespace
{
// Key values closer than this count as equal: the segment between them is flat.
constexpr double flatEpsilon = 1e-9;
// Pulling a bezier's two handles up by h raises the curve at parameter s by 3 s (1 - s) h. Near
// the keys that factor goes to zero, so the grab point counts as at least this far inside.
constexpr double bendGrabMargin = 0.25;

bool isYChannel(CurveChannel channel)
{
   return (channel == CurveChannel::TranslateY) || (channel == CurveChannel::ScaleY) || (channel == CurveChannel::ShearY);
}

double component(Vec2 v, CurveChannel channel)
{
   return isYChannel(channel) ? v.y : v.x;
}

bool isFlat(const ChannelKey& from, const ChannelKey& to)
{
   return std::abs(to.value - from.value) <= flatEpsilon;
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

std::vector<ChannelKey> toChannelKeys(const Keys<Vec2>& keys, CurveChannel channel)
{
   std::vector<ChannelKey> result;
   for (const auto& key : keys)
   {
      result.push_back({key.frame, component(key.value, channel), isYChannel(channel) ? curveOfY(key) : key.curve});
   }
   return result;
}

// The move, scale or shear keys behind an x or y channel, or null for rotation. Takes const and
// mutable timelines.
template <typename Timelines>
auto* axisKeys(Timelines& timelines, CurveChannel channel)
{
   switch (channel)
   {
      case CurveChannel::TranslateX:
      case CurveChannel::TranslateY:
         return &timelines.translate;
      case CurveChannel::ScaleX:
      case CurveChannel::ScaleY:
         return &timelines.scale;
      case CurveChannel::ShearX:
      case CurveChannel::ShearY:
         return &timelines.shear;
      case CurveChannel::Rotate:
         break;
   }
   return static_cast<decltype(&timelines.translate)>(nullptr);
}

bool startsSegment(int keyIndex, size_t keyCount)
{
   return (keyIndex >= 0) && (static_cast<size_t>(keyIndex) + 1 < keyCount);
}

// The curve that eases the channel from key `keyIndex` on. With `isOwnNeeded`, a linked y gets
// a copy of its own first, so a change to it leaves x alone (and the other way round).
Curve* channelCurve(BoneTimelines& timelines, CurveChannel channel, int keyIndex, bool isOwnNeeded)
{
   if (channel == CurveChannel::Rotate)
   {
      return startsSegment(keyIndex, timelines.rotate.size()) ? &timelines.rotate[keyIndex].curve : nullptr;
   }
   Keys<Vec2>& keys = *axisKeys(timelines, channel);
   if (!startsSegment(keyIndex, keys.size()))
   {
      return nullptr;
   }
   Key<Vec2>& key = keys[keyIndex];
   if (isOwnNeeded && !key.curveY)
   {
      key.curveY = key.curve;
   }
   return (isYChannel(channel) && key.curveY) ? &*key.curveY : &key.curve;
}

void makeBezier(Curve& curve)
{
   if (curve.type != CurveType::Bezier)
   {
      curve.type = CurveType::Bezier;
      curve.handles = linearBezierHandles;
      curve.valueOffsets = {0.0, 0.0};
   }
}

size_t handleIndex(Handle handle)
{
   return (handle == Handle::Out) ? 0 : 1;
}

// Puts a handle at `target`. A moving segment keeps the handle's bump and solves its progress;
// a flat one has no progress to solve, so the height goes into the bump.
void placeHandle(Curve& curve, Handle handle, const ChannelKey& from, const ChannelKey& to, GraphPoint target)
{
   makeBezier(curve);
   const size_t index = handleIndex(handle);
   const double change = to.value - from.value;
   curve.handles[index * 2] = std::clamp((target.frame - from.frame) / (to.frame - from.frame), 0.0, 1.0);
   if (isFlat(from, to))
   {
      curve.valueOffsets[index] = target.value - from.value;
      return;
   }
   curve.handles[index * 2 + 1] = (target.value - from.value - curve.valueOffsets[index]) / change;
}

// The channel's keys of the segment after `keyIndex`, eased by `curve`.
std::pair<ChannelKey, ChannelKey> segmentKeys(const BoneTimelines& timelines, CurveChannel channel, int keyIndex, const Curve& curve)
{
   const std::vector<ChannelKey> keys = channelKeys(timelines, channel);
   ChannelKey from = keys[keyIndex];
   from.curve = curve;
   return {from, keys[keyIndex + 1]};
}

bool isSegmentFlat(const BoneTimelines& timelines, CurveChannel channel, int keyIndex)
{
   const std::vector<ChannelKey> keys = channelKeys(timelines, channel);
   return isFlat(keys[keyIndex], keys[keyIndex + 1]);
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
      case CurveChannel::ShearX:
         return "Shear X";
      case CurveChannel::ShearY:
         return "Shear Y";
   }
   return "";
}

bool isAxisChannel(CurveChannel channel)
{
   return channel != CurveChannel::Rotate;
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
   if (!timelines.shear.empty())
   {
      channels.insert(channels.end(), {CurveChannel::ShearX, CurveChannel::ShearY});
   }
   return channels;
}

std::vector<ChannelKey> channelKeys(const BoneTimelines& timelines, CurveChannel channel)
{
   if (channel == CurveChannel::Rotate)
   {
      return toChannelKeys(timelines.rotate, [](double v) { return v; });
   }
   return toChannelKeys(*axisKeys(timelines, channel), channel);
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
      case CurveChannel::ShearX:
      case CurveChannel::ShearY:
         return component(sampleKeys(timelines.shear, frame).value_or(Vec2{}), channel);
   }
   return 0.0;
}

bool areAxesLinked(const BoneTimelines& timelines, CurveChannel channel)
{
   const Keys<Vec2>* keys = axisKeys(timelines, channel);
   if (keys == nullptr)
   {
      return true;
   }
   // The last key's easing shapes nothing (keys moved in the Dopesheet can leave one there).
   for (size_t i = 0; i + 1 < keys->size(); ++i)
   {
      if ((*keys)[i].curveY)
      {
         return false;
      }
   }
   return true;
}

void setAxesLinked(BoneTimelines& timelines, CurveChannel channel, bool isLinked)
{
   Keys<Vec2>* keys = axisKeys(timelines, channel);
   if (keys == nullptr)
   {
      return;
   }
   for (size_t i = 0; i < keys->size(); ++i)
   {
      Key<Vec2>& key = (*keys)[i];
      // The last key eases towards nothing, so it has no y of its own to shape.
      const bool isLast = i + 1 == keys->size();
      const bool isHeld = key.curve.type == CurveType::Stepped;
      key.curveY = (isLinked || isHeld || isLast) ? std::nullopt : std::optional<Curve>(key.curve);
   }
}

void setSegmentEasing(BoneTimelines& timelines, CurveChannel channel, int keyIndex, const Curve& curve)
{
   Keys<Vec2>* keys = axisKeys(timelines, channel);
   if (keys == nullptr)
   {
      if (Curve* rotation = channelCurve(timelines, channel, keyIndex, false))
      {
         *rotation = curve;
      }
      return;
   }
   if (!startsSegment(keyIndex, keys->size()))
   {
      return;
   }
   Key<Vec2>& key = (*keys)[keyIndex];
   const bool isHeld = curve.type == CurveType::Stepped;
   if (key.curveY && !isHeld)
   {
      (isYChannel(channel) ? *key.curveY : key.curve) = curve;
      return;
   }
   key.curve = curve;
   key.curveY.reset();
}

GraphPoint handlePoint(const ChannelKey& from, const ChannelKey& to, Handle handle)
{
   Curve curve = from.curve;
   makeBezier(curve);
   const size_t index = handleIndex(handle);
   const double frame = from.frame + curve.handles[index * 2] * (to.frame - from.frame);
   return {frame, from.value + curve.handles[index * 2 + 1] * (to.value - from.value) + curve.valueOffsets[index]};
}

void dragHandle(BoneTimelines& timelines, CurveChannel channel, int keyIndex, Handle handle, GraphPoint target)
{
   if (channelCurve(timelines, channel, keyIndex, false) == nullptr)
   {
      return;
   }
   Curve& curve = *channelCurve(timelines, channel, keyIndex, isSegmentFlat(timelines, channel, keyIndex));
   const auto [from, to] = segmentKeys(timelines, channel, keyIndex, curve);
   placeHandle(curve, handle, from, to, target);
}

void bendSegment(BoneTimelines& timelines, CurveChannel channel, int keyIndex, const Curve& original, double grabTime, double raise)
{
   if (channelCurve(timelines, channel, keyIndex, false) == nullptr)
   {
      return;
   }
   Curve& curve = *channelCurve(timelines, channel, keyIndex, isSegmentFlat(timelines, channel, keyIndex));
   curve = original;
   const auto [from, to] = segmentKeys(timelines, channel, keyIndex, original);
   const double s = std::clamp(grabTime, bendGrabMargin, 1.0 - bendGrabMargin);
   const double handleRaise = raise / (3.0 * s * (1.0 - s));
   for (Handle handle : {Handle::Out, Handle::In})
   {
      GraphPoint point = handlePoint(from, to, handle);
      point.value += handleRaise;
      placeHandle(curve, handle, from, to, point);
   }
}
