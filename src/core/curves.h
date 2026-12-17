#pragma once

#include <vector>

#include "core/animation.h"

// The value of one bone channel over time, as the Graph panel shows and shapes it. Translate
// and scale keys hold x and y together, so their x and y channels share one curve per segment.
enum class CurveChannel
{
   Rotate,
   TranslateX,
   TranslateY,
   ScaleX,
   ScaleY
};

const char* curveChannelLabel(CurveChannel channel);

// The channels of a bone that have keys, in the order above.
std::vector<CurveChannel> keyedChannels(const BoneTimelines& timelines);

struct ChannelKey
{
   int frame = 0;
   double value = 0;
   Curve curve;  // easing towards the next key
};

std::vector<ChannelKey> channelKeys(const BoneTimelines& timelines, CurveChannel channel);

// The channel's value at a (possibly fractional) frame, eased like the animation plays it.
double channelValueAt(const BoneTimelines& timelines, CurveChannel channel, double frame);

// The curve from key `keyIndex` of the channel to the next key, or null if there is none.
Curve* segmentCurve(BoneTimelines& timelines, CurveChannel channel, int keyIndex);

enum class Handle
{
   Out,  // leaves the first key of a segment
   In    // arrives at the second key
};

// Moves one bezier handle to normalized time `x` (kept within the segment) and progress `y`,
// turning a linear or stepped segment into a bezier that starts out linear.
void moveHandle(Curve& curve, Handle handle, double x, double y);
