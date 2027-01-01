#include "core/physics.h"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace
{
// A game's update rate: the sway gets the animation's movement this often a second.
constexpr double updatesPerSecond = 60.0;
// A loop is played at most this often before its frames are taken; a sway that never settles
// (no damping) is taken from there.
constexpr int maxPrerollLoops = 12;
// A loop repeats once its sway starts each round within this of the round before.
constexpr double repeatTolerance = 1e-5;
// Massless bones would move infinitely fast.
constexpr double lightestMass = 1e-3;
// Step times may land a rounding error after a frame's time.
constexpr double timeTolerance = 1e-9;
// The step of a constraint without a valid fps: Spine's default.
constexpr int defaultPhysicsFps = 60;

// How far one constraint's bone has swayed from its animated pose, in world space.
struct Sway
{
   Vec2 move;
   double turnRadians = 0;
   double stretch = 1;
   double widen = 1;  // what the stretch does to the width
};

double clampToLimit(double value, double limit)
{
   return std::clamp(value, -limit, limit);
}

// Wraps an angle difference into [-pi, pi], as Spine does.
double wrapRadians(double radians)
{
   constexpr double fullTurn = 2.0 * std::numbers::pi;
   return radians - std::ceil(radians / fullTurn - 0.5) * fullTurn;
}

// The width factor of a bone stretched by `stretch`. As in Spine 4.3, a bone that keeps its volume
// follows a line once it is strongly shortened, so it never gets endlessly wide.
double widthFactor(WidthMode mode, double stretch)
{
   constexpr double strongShortening = 0.7;
   constexpr double shortenedBase = 4.0;
   constexpr double shortenedSlope = 3.67347;
   if (mode == WidthMode::Uniform)
   {
      return stretch;
   }
   if (mode == WidthMode::Volume)
   {
      const double length = std::abs(stretch);
      return (length >= strongShortening) ? (1.0 / length) : (shortenedBase - shortenedSlope * length);
   }
   return 1.0;
}

double stepSeconds(const PhysicsConstraintData& data)
{
   return 1.0 / ((data.fps > 0) ? data.fps : defaultPhysicsFps);
}

bool turns(const PhysicsConstraintData& data)
{
   return (data.rotate > 0) || (data.shearX > 0);
}

// The sway of a state as it is now.
Sway currentSway(const PhysicsState& state, const PhysicsConstraintData& data, const PhysicsValue& value)
{
   Sway sway;
   sway.move = {state.moveOffset.x * value.mix * data.x, state.moveOffset.y * value.mix * data.y};
   sway.turnRadians = state.turnOffset * value.mix * (data.rotate + data.shearX);
   sway.stretch = 1.0 + state.stretchOffset * value.mix * data.scaleX;
   sway.widen = (data.scaleX > 0) ? widthFactor(data.width, sway.stretch) : 1.0;
   return sway;
}

Vec2 swayedAxis(const Affine& world, const Sway& sway)
{
   const double c = std::cos(sway.turnRadians);
   const double s = std::sin(sway.turnRadians);
   return Vec2{c * world.a - s * world.c, s * world.a + c * world.c} * sway.stretch;
}

// What one update of a constraint works with.
struct UpdateInput
{
   const PhysicsConstraintData& data;
   const PhysicsValue& value;
   const Affine& world;  // the bone's animated world transform
   double length = 0;
   double limit = 0;  // the largest distance followed in this update
   int steps = 0;     // simulation steps of 1 / fps in this update
   double step = 0;
   double kept = 1;      // the share of the speed kept per step
   double massStep = 0;  // a step divided by the mass
   double referenceScale = 1;
};

// The bone's origin stays behind by `inertia` of how far it moved and springs back.
void updateMove(PhysicsState& state, const UpdateInput& in, Vec2 origin)
{
   const PhysicsValue& value = in.value;
   if (in.data.x > 0)
   {
      state.moveOffset.x += clampToLimit((state.lastOrigin.x - origin.x) * value.inertia, in.limit);
      state.lastOrigin.x = origin.x;
   }
   if (in.data.y > 0)
   {
      state.moveOffset.y += clampToLimit((state.lastOrigin.y - origin.y) * value.inertia, in.limit);
      state.lastOrigin.y = origin.y;
   }
   for (int i = 0; i < in.steps; ++i)
   {
      if (in.data.x > 0)
      {
         state.moveVelocity.x += (value.wind * in.referenceScale - state.moveOffset.x * value.strength) * in.massStep;
         state.moveOffset.x += state.moveVelocity.x * in.step;
         state.moveVelocity.x *= in.kept;
      }
      if (in.data.y > 0)
      {
         state.moveVelocity.y -= (value.gravity * in.referenceScale + state.moveOffset.y * value.strength) * in.massStep;
         state.moveOffset.y += state.moveVelocity.y * in.step;
         state.moveVelocity.y *= in.kept;
      }
   }
}

// The bone's tip stays behind when its origin moves, and the bone turns (and stretches) back.
// `origin` is the origin after the move's sway.
void updateTurnAndStretch(PhysicsState& state, const UpdateInput& in, Vec2 origin)
{
   const PhysicsValue& value = in.value;
   const bool isTurning = turns(in.data);
   const bool isStretching = in.data.scaleX > 0;
   if (!isTurning && !isStretching)
   {
      return;
   }
   const double angle = std::atan2(in.world.c, in.world.a);
   const double dx = clampToLimit(state.previousOrigin.x - origin.x, in.limit);
   const double dy = clampToLimit(state.previousOrigin.y - origin.y, in.limit);
   const double turnShare = (in.data.rotate + in.data.shearX) * value.mix;
   double direction = angle;
   if (isTurning)
   {
      const double behind = std::atan2(dy + state.tip.y, dx + state.tip.x) - angle - state.turnOffset * turnShare;
      state.turnOffset += wrapRadians(behind) * value.inertia;
      direction = state.turnOffset * turnShare + angle;
   }
   double c = std::cos(direction);
   double s = std::sin(direction);
   const double span = in.length * std::hypot(in.world.a, in.world.c);
   if (isStretching && (span > 0))
   {
      state.stretchOffset += (dx * c + dy * s) * value.inertia / span;
   }
   const double lever = in.length / in.referenceScale;
   for (int i = 0; i < in.steps; ++i)
   {
      if (isStretching)
      {
         state.stretchVelocity += (value.wind * c - value.gravity * s - state.stretchOffset * value.strength) * in.massStep;
         state.stretchOffset += state.stretchVelocity * in.step;
         state.stretchVelocity *= in.kept;
      }
      if (isTurning)
      {
         state.turnVelocity -= ((value.wind * s + value.gravity * c) * lever + state.turnOffset * value.strength) * in.massStep;
         state.turnOffset += state.turnVelocity * in.step;
         state.turnVelocity *= in.kept;
         // The pull of wind and gravity follows the bone as it turns, step by step.
         direction = state.turnOffset * turnShare + angle;
         c = std::cos(direction);
         s = std::sin(direction);
      }
   }
}

// Spine 4.2's PhysicsConstraint.update: time moves on by `seconds` while the bone's animated world
// transform is `world`; the inertia is taken once, the springs move in whole steps of 1 / fps and
// the rest of the time waits for the next update. Returns the sway to add to the bone.
Sway updateState(
   PhysicsState& state,
   const PhysicsConstraintData& data,
   const PhysicsValue& value,
   const Affine& world,
   double length,
   double seconds,
   double referenceScale
)
{
   const Vec2 origin{world.tx, world.ty};
   if (state.isAtRest)
   {
      state.isAtRest = false;
      state.lastOrigin = origin;
   }
   else
   {
      const double step = stepSeconds(data);
      state.remaining += seconds;
      const int steps = static_cast<int>(std::floor((state.remaining + timeTolerance) / step));
      state.remaining = std::max(0.0, state.remaining - steps * step);
      const UpdateInput in{
         data,
         value,
         world,
         length,
         data.limit * seconds,
         steps,
         step,
         std::pow(value.damping, physicsDampingRate * step),
         step / std::max(value.mass, lightestMass),
         referenceScale
      };
      updateMove(state, in, origin);
      updateTurnAndStretch(state, in, origin + currentSway(state, data, value).move);
   }
   const Sway sway = currentSway(state, data, value);
   state.previousOrigin = origin + sway.move;
   state.tip = swayedAxis(world, sway) * length;
   return sway;
}

double differenceBetween(const PhysicsState& a, const PhysicsState& b)
{
   const double values[] = {
      a.moveOffset.x - b.moveOffset.x,
      a.moveOffset.y - b.moveOffset.y,
      a.moveVelocity.x - b.moveVelocity.x,
      a.moveVelocity.y - b.moveVelocity.y,
      a.turnOffset - b.turnOffset,
      a.turnVelocity - b.turnVelocity,
      a.stretchOffset - b.stretchOffset,
      a.stretchVelocity - b.stretchVelocity
   };
   double largest = 0;
   for (double v : values)
   {
      largest = std::max(largest, std::abs(v));
   }
   return largest;
}

// Adds a bone's world sway to its local transform in `pose` and moves the bones below it along.
void addSway(const Rig& rig, WorldPose& world, int bone, const Sway& sway, Pose& pose)
{
   const int parent = rig.bones[bone].parent;
   const Affine parentWorld = (parent < 0) ? Affine{} : world.bones[parent];
   BoneLocal& local = pose.bones[bone];
   local.position = local.position + parentWorld.inverse().applyToDirection(sway.move);
   local.rotation += radiansToDegrees(sway.turnRadians) * (parentWorld.isMirrored() ? -1.0 : 1.0);
   local.scale.x *= sway.stretch;
   local.scale.y *= sway.widen;
   updateWorldBelow(rig, pose, world, bone);
}

bool isSwaying(const PhysicsConstraintData& data, const PhysicsValue& value)
{
   return (value.mix != 0.0) && (data.bone >= 0);
}

bool isResetBetween(const PhysicsTimelines& timelines, double fromFrame, double toFrame)
{
   const bool wrapped = toFrame < fromFrame;
   return std::ranges::any_of(
      timelines.resets,
      [&](const Key<PhysicsReset>& reset)
      {
         const double at = reset.frame;
         return wrapped ? ((at > fromFrame) || (at <= toFrame)) : ((at > fromFrame) && (at <= toFrame));
      }
   );
}

// Runs the simulation of one animation update by update, from rest.
class AnimationRun
{
public:
   AnimationRun(const Rig& rig, const Animation& animation)
       : _rig(rig), _animation(animation), _frameSeconds(animation.frameMilliseconds / millisecondsPerSecond), _simulation(rig)
   {
      const double playSeconds = static_cast<double>(animation.playbackFrames().size()) * _frameSeconds;
      // A whole number of updates per playthrough, so every round updates on the same times.
      _updatesPerRound = std::max(1, static_cast<int>(std::lround(playSeconds * updatesPerSecond)));
      _updateSeconds = repeats() ? (playSeconds / _updatesPerRound) : (1.0 / updatesPerSecond);
   }

   // Plays rounds until the sway at the start of a round repeats, so the next round loops cleanly.
   void playUntilRepeating()
   {
      for (int round = 0; round < maxPrerollLoops; ++round)
      {
         const SwaySimulation before = _simulation;
         for (int i = 0; i < _updatesPerRound; ++i)
         {
            update();
         }
         if (_simulation.differenceFrom(before) <= repeatTolerance)
         {
            return;
         }
      }
   }

   // The pose of each frame of one playthrough's first pass, from the current state on.
   std::vector<Pose> recordFrames()
   {
      std::vector<Pose> poses;
      poses.reserve(_animation.frameCount);
      const long long firstUpdate = _update;
      for (int frame = 0; frame < _animation.frameCount; ++frame)
      {
         const double frameTime = frame * _frameSeconds;
         while ((_update - firstUpdate) * _updateSeconds <= frameTime + timeTolerance)
         {
            update();
         }
         poses.push_back(_simulation.apply(samplePose(_rig, _animation, frame), samplePhysics(_rig, _animation, frame)));
      }
      return poses;
   }

private:
   bool repeats() const
   {
      return _animation.loopMode != LoopMode::Once;
   }

   void update()
   {
      const double frame = frameAtPosition(_animation, (_update * _updateSeconds) / _frameSeconds);
      for (const auto& [constraint, timelines] : _animation.physics)
      {
         if (isResetBetween(timelines, _previousFrame, frame))
         {
            _simulation.reset(constraint);
         }
      }
      _previousFrame = frame;
      _simulation.update(samplePose(_rig, _animation, frame), samplePhysics(_rig, _animation, frame), _updateSeconds);
      ++_update;
   }

   const Rig& _rig;
   const Animation& _animation;
   double _frameSeconds;
   SwaySimulation _simulation;
   int _updatesPerRound = 1;
   double _updateSeconds = 1.0 / updatesPerSecond;
   long long _update = 0;
   double _previousFrame = -1;
};

// The ratio of a scale to the setup's, as scale keys hold it; a zero setup scale keeps 1.
double scaleRatio(double scale, double setup)
{
   return (setup != 0.0) ? (scale / setup) : 1.0;
}

bool swaysIn(const Rig& rig, const Animation& animation, int constraint)
{
   for (int frame = 0; frame <= animation.frameCount; ++frame)
   {
      if (isSwaying(rig.physicsConstraints[constraint], samplePhysics(rig, animation, frame)[constraint]))
      {
         return true;
      }
   }
   return false;
}

void applyKeys(const Keys<double>& keys, double frame, double& value)
{
   if (const auto keyed = sampleKeys(keys, frame))
   {
      value = *keyed;
   }
}

// Changes `values` (one per constraint) by the physics keys `animation` has at `frame`.
void applyPhysicsKeys(const Rig& rig, const Animation& animation, double frame, std::vector<PhysicsValue>& values)
{
   for (const auto& [constraint, timelines] : animation.physics)
   {
      for (size_t p = 0; p < physicsProperties.size(); ++p)
      {
         const PhysicsProperty& property = physicsProperties[p];
         for (size_t i = 0; i < values.size(); ++i)
         {
            const bool isTarget =
               (constraint == allPhysicsConstraints) ? rig.physicsConstraints[i].isGlobal[p] : (constraint == static_cast<int>(i));
            if (isTarget)
            {
               applyKeys(timelines.*(property.keys), frame, values[i].*(property.value));
            }
         }
      }
   }
}
}  // namespace

std::vector<PhysicsValue> samplePhysics(const Rig& rig, const Animation& animation, double frame)
{
   std::vector<PhysicsValue> values;
   values.reserve(rig.physicsConstraints.size());
   for (const PhysicsConstraintData& data : rig.physicsConstraints)
   {
      values.push_back(data.setup);
   }
   applyPhysicsKeys(rig, animation, frame, values);
   return values;
}

SwaySimulation::SwaySimulation(const Rig& rig) : _rig(&rig), _states(rig.physicsConstraints.size())
{
}

Pose SwaySimulation::update(Pose pose, const std::vector<PhysicsValue>& values, double seconds)
{
   // Each swaying constraint moves time on where it runs among the constraints.
   class Update : public PhysicsStep
   {
   public:
      Update(const Rig& rig, std::vector<PhysicsState>& states, const std::vector<PhysicsValue>& values, double seconds)
          : _rig(rig), _states(states), _values(values), _seconds(seconds)
      {
      }

      void run(int constraint, Pose& pose, WorldPose& world) override
      {
         const PhysicsConstraintData& data = _rig.physicsConstraints[constraint];
         const PhysicsValue& value = _values[constraint];
         if (isSwaying(data, value))
         {
            const Sway sway = updateState(
               _states[constraint], data, value, world.bones[data.bone], _rig.bones[data.bone].length, _seconds, _rig.referenceScale
            );
            addSway(_rig, world, data.bone, sway, pose);
         }
      }

   private:
      const Rig& _rig;
      std::vector<PhysicsState>& _states;
      const std::vector<PhysicsValue>& _values;
      double _seconds;
   };
   Update update(*_rig, _states, values, seconds);
   solveWithPhysics(*_rig, pose, update);
   return pose;
}

Pose SwaySimulation::apply(Pose pose, const std::vector<PhysicsValue>& values) const
{
   // Each swaying constraint adds the sway it has now, where it runs among the constraints.
   class Apply : public PhysicsStep
   {
   public:
      Apply(const Rig& rig, const std::vector<PhysicsState>& states, const std::vector<PhysicsValue>& values)
          : _rig(rig), _states(states), _values(values)
      {
      }

      void run(int constraint, Pose& pose, WorldPose& world) override
      {
         const PhysicsConstraintData& data = _rig.physicsConstraints[constraint];
         const PhysicsValue& value = _values[constraint];
         if (isSwaying(data, value))
         {
            addSway(_rig, world, data.bone, currentSway(_states[constraint], data, value), pose);
         }
      }

   private:
      const Rig& _rig;
      const std::vector<PhysicsState>& _states;
      const std::vector<PhysicsValue>& _values;
   };
   Apply apply(*_rig, _states, values);
   solveWithPhysics(*_rig, pose, apply);
   return pose;
}

void SwaySimulation::reset(int constraint)
{
   if (constraint != allPhysicsConstraints)
   {
      _states[constraint] = PhysicsState{};
      return;
   }
   std::ranges::fill(_states, PhysicsState{});
}

double SwaySimulation::differenceFrom(const SwaySimulation& other) const
{
   double largest = 0;
   for (size_t i = 0; i < _states.size(); ++i)
   {
      largest = std::max(largest, differenceBetween(_states[i], other._states[i]));
   }
   return largest;
}

bool hasSway(const Rig& rig, const Animation& animation)
{
   for (size_t i = 0; i < rig.physicsConstraints.size(); ++i)
   {
      if (swaysIn(rig, animation, static_cast<int>(i)))
      {
         return true;
      }
   }
   return false;
}

std::vector<Pose> framePoses(const Rig& rig, const Animation& animation)
{
   if (!hasSway(rig, animation))
   {
      std::vector<Pose> poses;
      poses.reserve(animation.frameCount);
      for (int frame = 0; frame < animation.frameCount; ++frame)
      {
         poses.push_back(samplePose(rig, animation, frame));
      }
      return poses;
   }
   AnimationRun run(rig, animation);
   if (animation.loopMode != LoopMode::Once)
   {
      run.playUntilRepeating();
   }
   return run.recordFrames();
}

Pose framePose(const Rig& rig, const Animation& animation, int frame)
{
   if (!hasSway(rig, animation))
   {
      return samplePose(rig, animation, frame);
   }
   return framePoses(rig, animation)[wrapFrame(frame, animation.frameCount)];
}

void bakeSwayToKeys(const Rig& rig, Animation& animation)
{
   const std::vector<Pose> poses = framePoses(rig, animation);
   const bool closesLoop = animation.loopMode == LoopMode::Loop;
   for (size_t i = 0; i < rig.physicsConstraints.size(); ++i)
   {
      const PhysicsConstraintData& data = rig.physicsConstraints[i];
      if (!swaysIn(rig, animation, static_cast<int>(i)))
      {
         continue;
      }
      const BoneData& setup = rig.bones[data.bone];
      BoneTimelines& timelines = animation.bones[data.bone];
      for (int frame = 0; frame <= animation.frameCount; ++frame)
      {
         const bool isClosingKey = frame == animation.frameCount;
         if (isClosingKey && !closesLoop)
         {
            break;
         }
         const BoneLocal& local = poses[isClosingKey ? 0 : frame].bones[data.bone];
         if ((data.rotate > 0) || (data.shearX > 0))
         {
            setKey(timelines.rotate, frame, local.rotation - setup.rotation);
         }
         if ((data.x > 0) || (data.y > 0))
         {
            setKey(timelines.translate, frame, local.position - setup.position);
         }
         if (data.scaleX > 0)
         {
            setKey(timelines.scale, frame, Vec2{scaleRatio(local.scale.x, setup.scale.x), scaleRatio(local.scale.y, setup.scale.y)});
         }
      }
      animation.physics[static_cast<int>(i)].mix = {{0, 0.0, {CurveType::Stepped}}};
   }
}
