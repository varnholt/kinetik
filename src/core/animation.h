#pragma once

#include <algorithm>
#include <array>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include "core/affine.h"
#include "core/mesh.h"
#include "core/sequence.h"
#include "core/slot_values.h"

// Animations are authored on a frame grid, because the result is pixel-art frames. A cycle
// of N frames shows frames 0 .. N-1; a key at frame N closes the loop (it is interpolated
// towards, never shown). Values are offsets from the setup pose, as in Spine.

enum class CurveType
{
   Linear,
   Stepped,
   Bezier
};

// Bezier handles that ease like a straight line.
constexpr std::array<double, 4> linearBezierHandles{1.0 / 3.0, 1.0 / 3.0, 2.0 / 3.0, 2.0 / 3.0};

// Easing from a key to the next one. Bezier handles are normalized: x is time (0..1), y is
// progress (0..1, may overshoot).
struct Curve
{
   CurveType type = CurveType::Linear;
   std::array<double, 4> handles{0.0, 0.0, 1.0, 1.0};
   // Value units added to the height of the out and the in handle of a bezier. Progress alone
   // cannot shape a segment between two equal keys; these let it bulge (a bump) anyway, and the
   // bump keeps its size when a key changes later.
   std::array<double, 2> valueOffsets{0.0, 0.0};

   // How far the value has come at normalized time t (0..1); ignores the value offsets.
   double progressAt(double t) const;
   // The value at normalized time t of a segment from `from` to `to`, value offsets included.
   double valueAt(double t, double from, double to) const;
   bool hasValueOffsets() const;

   friend bool operator==(const Curve&, const Curve&) = default;
};

struct EasingPreset
{
   const char* label;
   Curve curve;
};

// Named easings offered in the editor. All are Spine-compatible curves.
const std::vector<EasingPreset>& easingPresets();

template <typename Value>
struct Key
{
   friend bool operator==(const Key&, const Key&) = default;

   int frame = 0;
   Value value{};
   Curve curve;                  // easing towards the next key; of move and scale keys: x, and y while linked
   std::optional<Curve> curveY;  // move and scale keys: y's own easing, once unlinked from x
};

// The easing of a key's y: its own one once unlinked, else the shared one.
template <typename Value>
const Curve& curveOfY(const Key<Value>& key)
{
   return key.curveY ? *key.curveY : key.curve;
}

template <typename Value>
using Keys = std::vector<Key<Value>>;

// The keyable settings of an IK constraint, as in Spine's IK timeline.
struct IkValue
{
   double mix = 1;            // how strongly the IK pulls the limb to its target (0..1)
   double softness = 0;       // two bones: distance before full reach where the limb starts to ease out
   bool bendPositive = true;  // two bones: which way the elbow or knee bends
   bool compress = false;     // one bone: shrinks along its length when the target is closer
   bool stretch = false;      // grows along its length when the target is out of reach

   friend bool operator==(const IkValue&, const IkValue&) = default;
};

// The keyable mixes of a path constraint, as in Spine's path mix timeline (0..1 each).
struct PathMix
{
   double rotate = 1;  // how strongly the bones turn along the path
   double x = 1;       // how strongly they move onto it, sideways
   double y = 1;       // and up and down

   friend bool operator==(const PathMix&, const PathMix&) = default;
};

// The keyable mixes of a transform constraint, as in Spine's transform timeline (0..1 each): how
// much of the target's rotation, position, scale and shear the bones take.
struct TransformMix
{
   double rotate = 1;
   double x = 1;
   double y = 1;
   double scaleX = 1;
   double scaleY = 1;
   double shearY = 1;

   friend bool operator==(const TransformMix&, const TransformMix&) = default;
};

// The keys of one path constraint: where the chain starts on the path, the gap between its
// bones and the mixes. Values are absolute, as in Spine's path timelines.
struct PathTimelines
{
   friend bool operator==(const PathTimelines&, const PathTimelines&) = default;

   Keys<double> position;
   Keys<double> spacing;
   Keys<PathMix> mix;

   bool isEmpty() const
   {
      return position.empty() && spacing.empty() && mix.empty();
   }
};

// The keyable settings of a physics constraint, as in Spine 4.2's physics timelines: how a bone
// sways behind the movement and settles.
struct PhysicsValue
{
   double inertia = 1;     // how much the bone stays behind when the bones above it move (0..1)
   double strength = 100;  // how hard it springs back to the animated pose
   double damping = 1;     // the share of its speed it keeps each 1/60 second; less settles sooner
   double mass = 1;        // heavier swings slower
   double wind = 0;        // a steady push along x
   double gravity = 0;     // a steady pull down
   double mix = 1;         // how much of the sway shows (0: none)

   friend bool operator==(const PhysicsValue&, const PhysicsValue&) = default;
};

// Spine's damping is the share of speed kept per 1/60 second, whatever the simulation step.
constexpr double physicsDampingRate = 60.0;

// A physics reset key: on its frame the sway starts over from rest (Spine's physics reset
// timeline). It holds no value.
struct PhysicsReset
{
   friend bool operator==(const PhysicsReset&, const PhysicsReset&) = default;
};

inline PhysicsReset interpolate(PhysicsReset a, PhysicsReset, double)
{
   return a;
}

// Keys of the physics settings, and the frames on which the sway starts over.
struct PhysicsTimelines
{
   friend bool operator==(const PhysicsTimelines&, const PhysicsTimelines&) = default;

   Keys<double> inertia;
   Keys<double> strength;
   Keys<double> damping;
   Keys<double> mass;
   Keys<double> wind;
   Keys<double> gravity;
   Keys<double> mix;
   Keys<PhysicsReset> resets;

   bool isEmpty() const
   {
      return inertia.empty() && strength.empty() && damping.empty() && mass.empty() && wind.empty() && gravity.empty() && mix.empty() &&
             resets.empty();
   }
};

// One physics setting: its name in Spine files, its value and its keys.
struct PhysicsProperty
{
   const char* name;
   double PhysicsValue::*value;
   Keys<double> PhysicsTimelines::*keys;
};

inline constexpr std::array<PhysicsProperty, 7> physicsProperties{{
   {"inertia", &PhysicsValue::inertia, &PhysicsTimelines::inertia},
   {"strength", &PhysicsValue::strength, &PhysicsTimelines::strength},
   {"damping", &PhysicsValue::damping, &PhysicsTimelines::damping},
   {"mass", &PhysicsValue::mass, &PhysicsTimelines::mass},
   {"wind", &PhysicsValue::wind, &PhysicsTimelines::wind},
   {"gravity", &PhysicsValue::gravity, &PhysicsTimelines::gravity},
   {"mix", &PhysicsValue::mix, &PhysicsTimelines::mix},
}};

// Physics keys under this index change every constraint that takes the setting from the whole
// skeleton (Spine's global physics timelines).
constexpr int allPhysicsConstraints = -1;

// A slider's keys: the frame it stands on and how much of it shows, each with keys of its own.
struct SliderTimelines
{
   bool isEmpty() const
   {
      return frame.empty() && mix.empty();
   }

   friend bool operator==(const SliderTimelines&, const SliderTimelines&) = default;

   Keys<double> frame;
   Keys<double> mix;
};

struct BoneTimelines
{
   friend bool operator==(const BoneTimelines&, const BoneTimelines&) = default;

   Keys<double> rotate;
   Keys<Vec2> translate;
   Keys<Vec2> scale;
   Keys<Vec2> shear;  // degrees added to the setup shear, as Spine's shear timeline

   bool isEmpty() const
   {
      return rotate.empty() && translate.empty() && scale.empty() && shear.empty();
   }
};

using AttachmentName = std::optional<std::string>;

enum class LoopMode
{
   Loop,
   PingPong,
   Once
};

// The sprite cell of an animation: size in sprite pixels and where the rig's root lands.
struct CellLayout
{
   int width = 72;
   int height = 48;
   Vec2 origin{36, 48};

   friend bool operator==(const CellLayout&, const CellLayout&) = default;
};

constexpr double millisecondsPerSecond = 1000.0;
// The fastest frame rate the editor offers; sprite animations rarely go past it.
constexpr double maxFramesPerSecond = 60.0;

// Animations store how long a frame lasts; the editor shows and edits frames per second.
inline double framesPerSecond(double frameMilliseconds)
{
   return millisecondsPerSecond / frameMilliseconds;
}

inline double frameMillisecondsAt(double framesPerSecond)
{
   return millisecondsPerSecond / framesPerSecond;
}

// The frame `frame` stands for in a cycle of `frameCount` frames, also before frame 0.
inline int wrapFrame(int frame, int frameCount)
{
   return ((frame % frameCount) + frameCount) % frameCount;
}

struct Animation
{
   friend bool operator==(const Animation&, const Animation&) = default;

   std::string name;
   int frameCount = 12;
   double frameMilliseconds = 1000.0 / 12.0;
   LoopMode loopMode = LoopMode::Loop;
   bool facesRight = true;          // the drawn direction; the other one is exported mirrored
   std::optional<CellLayout> cell;  // empty: the project's cell

   std::map<int, BoneTimelines> bones;               // by bone index
   std::map<int, Keys<AttachmentName>> attachments;  // by slot index
   std::map<int, Keys<IkValue>> ik;                  // by IK constraint index
   std::map<int, PathTimelines> paths;               // by path constraint index
   std::map<int, Keys<TransformMix>> transforms;     // by transform constraint index
   std::map<int, SliderTimelines> sliders;           // by slider index
   std::map<int, Keys<Color>> colors;                // by slot index
   std::map<int, Keys<Color>> darkColors;            // by slot index: tint black, RGB (Spine's two-colour keys)
   Keys<DrawOrder> drawOrder;
   std::map<int, Keys<EventValue>> events;               // by event index (Rig::events); a key fires on its frame
   std::map<int, PhysicsTimelines> physics;              // by physics constraint index, or allPhysicsConstraints
   std::map<DeformTarget, Keys<VertexOffsets>> deforms;  // mesh and path points pushed on frames
   std::map<DeformTarget, Keys<SequenceKey>> sequences;  // the images sequence pictures show

   int lastKeyFrame() const;
   bool hasKeyAt(int frame) const;

   // The frames shown in order for one playthrough (ping-pong returns without repeating ends).
   std::vector<int> playbackFrames() const;
};

// The (fractional) frame shown `position` frames into playing `animation`: a loop starts over, a
// ping-pong turns back at its last frame, a once-only animation holds its last frame.
double frameAtPosition(const Animation& animation, double position);

// Calls `visit(keys)` on every key list of `animation`: the rotate, translate, scale and shear keys of
// each bone, then the attachment, IK, path, transform, colour, tint black, draw order, event, physics and deform
// keys.
// Takes const and mutable animations.
template <typename AnimationType, typename Visit>
void forEachKeyList(AnimationType& animation, Visit&& visit)
{
   for (auto& [bone, timelines] : animation.bones)
   {
      visit(timelines.rotate);
      visit(timelines.translate);
      visit(timelines.scale);
      visit(timelines.shear);
   }
   for (auto& [slot, keys] : animation.attachments)
   {
      visit(keys);
   }
   for (auto& [constraint, keys] : animation.ik)
   {
      visit(keys);
   }
   for (auto& [slider, timelines] : animation.sliders)
   {
      visit(timelines.frame);
      visit(timelines.mix);
   }
   for (auto& [constraint, timelines] : animation.paths)
   {
      visit(timelines.position);
      visit(timelines.spacing);
      visit(timelines.mix);
   }
   for (auto& [constraint, keys] : animation.transforms)
   {
      visit(keys);
   }
   for (auto& [slot, keys] : animation.colors)
   {
      visit(keys);
   }
   for (auto& [slot, keys] : animation.darkColors)
   {
      visit(keys);
   }
   visit(animation.drawOrder);
   for (auto& [event, keys] : animation.events)
   {
      visit(keys);
   }
   for (auto& [constraint, timelines] : animation.physics)
   {
      for (const PhysicsProperty& property : physicsProperties)
      {
         visit(timelines.*(property.keys));
      }
      visit(timelines.resets);
   }
   for (auto& [target, keys] : animation.deforms)
   {
      visit(keys);
   }
   for (auto& [target, keys] : animation.sequences)
   {
      visit(keys);
   }
}

// Interpolation helpers ------------------------------------------------------------------

double interpolate(double a, double b, double t);
Vec2 interpolate(Vec2 a, Vec2 b, double t);
IkValue interpolate(const IkValue& a, const IkValue& b, double t);
PathMix interpolate(const PathMix& a, const PathMix& b, double t);
TransformMix interpolate(const TransformMix& a, const TransformMix& b, double t);
SliderValue interpolate(const SliderValue& a, const SliderValue& b, double t);
AttachmentName interpolate(const AttachmentName& a, const AttachmentName& b, double t);

// The value at normalized time t between two neighbouring keys, eased by the first key's curves.
template <typename Value>
Value interpolateKeys(const Key<Value>& from, const Key<Value>& to, double t)
{
   return interpolate(from.value, to.value, from.curve.progressAt(t));
}

double interpolateKeys(const Key<double>& from, const Key<double>& to, double t);
Vec2 interpolateKeys(const Key<Vec2>& from, const Key<Vec2>& to, double t);

// Samples keys at a (possibly fractional) frame. Before the first key the first value holds,
// after the last key the last value holds.
template <typename Value>
std::optional<Value> sampleKeys(const Keys<Value>& keys, double frame)
{
   if (keys.empty())
   {
      return std::nullopt;
   }
   if (frame <= keys.front().frame)
   {
      return keys.front().value;
   }
   for (size_t i = 0; i + 1 < keys.size(); ++i)
   {
      const Key<Value>& from = keys[i];
      const Key<Value>& to = keys[i + 1];
      if (frame < to.frame)
      {
         const double span = static_cast<double>(to.frame - from.frame);
         return interpolateKeys(from, to, (frame - from.frame) / span);
      }
   }
   return keys.back().value;
}

// Sets (or replaces) the key at `frame`, keeping keys sorted. New keys take the easing of the
// key before them, so a whole animation keeps the style that was chosen.
template <typename Value>
void setKey(Keys<Value>& keys, int frame, const Value& value)
{
   const auto it = std::ranges::lower_bound(keys, frame, {}, &Key<Value>::frame);
   if ((it != keys.end()) && (it->frame == frame))
   {
      it->value = value;
      return;
   }
   Key<Value> key{frame, value, {}};
   if (it != keys.begin())
   {
      key.curve = std::prev(it)->curve;
      key.curveY = std::prev(it)->curveY;
   }
   keys.insert(it, key);
}

// Like `setKey`, but the first key of a list placed after frame 0 gets a held key with
// `valueBefore` at frame 0, so the change starts on `frame` (as in Spine, where the setup value
// holds until the first key). The new key eases linearly into the keys that follow.
template <typename Value>
void setKeyHoldingBefore(Keys<Value>& keys, int frame, const Value& value, const Value& valueBefore)
{
   if (!keys.empty() || (frame <= 0))
   {
      setKey(keys, frame, value);
      return;
   }
   keys.push_back({0, valueBefore, {CurveType::Stepped}});
   keys.push_back({frame, value, {}});
}

template <typename Value>
Key<Value>* findKey(Keys<Value>& keys, int frame)
{
   const auto it = std::ranges::find(keys, frame, &Key<Value>::frame);
   return (it == keys.end()) ? nullptr : &*it;
}

template <typename Value>
bool removeKey(Keys<Value>& keys, int frame)
{
   return std::erase_if(keys, [frame](const Key<Value>& k) { return k.frame == frame; }) > 0;
}
