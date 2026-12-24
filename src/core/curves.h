#pragma once

#include <vector>

#include "core/animation.h"

// The value of one bone channel over time, as the Graph panel shows and shapes it. Move, scale
// and shear keys hold x and y together; y follows x's easing until it is unlinked.
enum class CurveChannel
{
   Rotate,
   TranslateX,
   TranslateY,
   ScaleX,
   ScaleY,
   ShearX,
   ShearY
};

const char* curveChannelLabel(CurveChannel channel);

// Whether the channel is the x or y of move, scale or shear keys, whose easings can be linked.
bool isAxisChannel(CurveChannel channel);

// The channels of a bone that have keys, in the order above.
std::vector<CurveChannel> keyedChannels(const BoneTimelines& timelines);

struct ChannelKey
{
   int frame = 0;
   double value = 0;
   Curve curve;  // this channel's easing towards the next key
};

std::vector<ChannelKey> channelKeys(const BoneTimelines& timelines, CurveChannel channel);

// The channel's value at a (possibly fractional) frame, eased like the animation plays it.
double channelValueAt(const BoneTimelines& timelines, CurveChannel channel, double frame);

// Whether y follows x's easing on every key of the channel's move, scale or shear keys (always true
// for rotation).
bool areAxesLinked(const BoneTimelines& timelines, CurveChannel channel);

// Linking makes y follow x again and drops y's own shapes; unlinking gives y a copy of x's
// easing to shape on its own. Held (stepped) keys stay linked: a key holds as a whole.
void setAxesLinked(BoneTimelines& timelines, CurveChannel channel, bool isLinked);

// Sets the easing from key `keyIndex` of the channel to the next key. Linked axes change
// together; an unlinked axis changes alone, except to hold, which holds both.
void setSegmentEasing(BoneTimelines& timelines, CurveChannel channel, int keyIndex, const Curve& curve);

enum class Handle
{
   Out,  // leaves the first key of a segment
   In    // arrives at the second key
};

// A point of the graph: a (fractional) frame and a value in the channel's units.
struct GraphPoint
{
   double frame = 0;
   double value = 0;
};

// Where a handle of the segment from `from` to `to` sits; linear segments show the handles of a
// bezier that eases like a straight line.
GraphPoint handlePoint(const ChannelKey& from, const ChannelKey& to, Handle handle);

// Moves a handle of the segment after key `keyIndex` to `target` (kept within the segment in
// time), turning a linear segment into a bezier. Between two equal values the handle's height
// becomes a bump of its own: that unlinks y from x on this key, so the bump stays on the channel.
void dragHandle(BoneTimelines& timelines, CurveChannel channel, int keyIndex, Handle handle, GraphPoint target);

// Bends the segment after key `keyIndex` as if pulled at normalized time `grabTime`: the curve
// there moves by `raise` value units from how it was in `original`. Both handles move together,
// so a flat segment gets a symmetric bump and a moving one an overshoot or a dip.
void bendSegment(BoneTimelines& timelines, CurveChannel channel, int keyIndex, const Curve& original, double grabTime, double raise);
