#include "core/physics.h"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace
{
constexpr double stepsPerSecond = 60.0;
// A loop is played at most this often before its frames are taken; a sway that never settles
// (no damping) is taken from there.
constexpr int maxPrerollLoops = 12;
// A loop repeats once its sway starts each round within this of the round before.
constexpr double repeatTolerance = 1e-5;
// Massless bones would move infinitely fast.
constexpr double lightestMass = 1e-3;
// Step times may land a rounding error after a frame's time.
constexpr double timeTolerance = 1e-9;

// How far one constraint's bone has swayed from its animated pose, in world space.
struct Sway
{
   Vec2 move;
   double turnRadians = 0;
   double stretch = 1;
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

// The state of one physics constraint between steps: Spine 4.2's PhysicsConstraint, stepped once
// per call at a fixed time step.
class ConstraintSway
{
public:
   void reset()
   {
      *this = ConstraintSway{};
   }

   // Moves time on by `seconds` while the bone's animated world transform is `world`, and returns
   // the sway to add to it.
   Sway step(
      const PhysicsConstraintData& data,
      const PhysicsValue& value,
      const Affine& world,
      double length,
      double seconds,
      double referenceScale
   )
   {
      const Vec2 origin{world.tx, world.ty};
      if (_isAtRest)
      {
         _isAtRest = false;
         _lastOrigin = origin;
      }
      else
      {
         const double limit = data.limit * seconds;
         const double kept = std::pow(value.damping, physicsDampingRate * seconds);
         const double massInverse = 1.0 / std::max(value.mass, lightestMass);
         stepMove(data, value, origin, limit, kept, massInverse * seconds, seconds, referenceScale);
         const Vec2 swayedOrigin = origin + current(data, value).move;
         stepTurnAndStretch(data, value, world, swayedOrigin, length, limit, kept, massInverse * seconds, seconds, referenceScale);
      }
      const Sway sway = current(data, value);
      _previousOrigin = origin + sway.move;
      _tip = swayedAxis(world, sway) * length;
      return sway;
   }

   // The sway as it is now, without moving time on.
   Sway current(const PhysicsConstraintData& data, const PhysicsValue& value) const
   {
      Sway sway;
      sway.move = {_moveOffset.x * value.mix * data.x, _moveOffset.y * value.mix * data.y};
      sway.turnRadians = _turnOffset * value.mix * (data.rotate + data.shearX);
      sway.stretch = 1.0 + _stretchOffset * value.mix * data.scaleX;
      return sway;
   }

   // How different this state is from `other`, the largest difference of any value.
   double differenceFrom(const ConstraintSway& other) const
   {
      const double values[] = {
         _moveOffset.x - other._moveOffset.x,
         _moveOffset.y - other._moveOffset.y,
         _moveVelocity.x - other._moveVelocity.x,
         _moveVelocity.y - other._moveVelocity.y,
         _turnOffset - other._turnOffset,
         _turnVelocity - other._turnVelocity,
         _stretchOffset - other._stretchOffset,
         _stretchVelocity - other._stretchVelocity
      };
      double largest = 0;
      for (double v : values)
      {
         largest = std::max(largest, std::abs(v));
      }
      return largest;
   }

private:
   static Vec2 swayedAxis(const Affine& world, const Sway& sway)
   {
      const double c = std::cos(sway.turnRadians);
      const double s = std::sin(sway.turnRadians);
      return Vec2{c * world.a - s * world.c, s * world.a + c * world.c} * sway.stretch;
   }

   // The bone's origin stays behind by `inertia` of how far it moved and springs back.
   void stepMove(
      const PhysicsConstraintData& data,
      const PhysicsValue& value,
      Vec2 origin,
      double limit,
      double kept,
      double massStep,
      double seconds,
      double referenceScale
   )
   {
      if (data.x > 0)
      {
         _moveOffset.x += clampToLimit((_lastOrigin.x - origin.x) * value.inertia, limit);
         _moveVelocity.x += (value.wind * referenceScale - _moveOffset.x * value.strength) * massStep;
         _moveOffset.x += _moveVelocity.x * seconds;
         _moveVelocity.x *= kept;
      }
      if (data.y > 0)
      {
         _moveOffset.y += clampToLimit((_lastOrigin.y - origin.y) * value.inertia, limit);
         _moveVelocity.y -= (value.gravity * referenceScale + _moveOffset.y * value.strength) * massStep;
         _moveOffset.y += _moveVelocity.y * seconds;
         _moveVelocity.y *= kept;
      }
      _lastOrigin = origin;
   }

   // The bone's tip stays behind when its origin moves, and the bone turns (and stretches) back.
   void stepTurnAndStretch(
      const PhysicsConstraintData& data,
      const PhysicsValue& value,
      const Affine& world,
      Vec2 origin,
      double length,
      double limit,
      double kept,
      double massStep,
      double seconds,
      double referenceScale
   )
   {
      const bool turns = (data.rotate > 0) || (data.shearX > 0);
      const bool stretches = data.scaleX > 0;
      if (!turns && !stretches)
      {
         return;
      }
      const double angle = std::atan2(world.c, world.a);
      const double dx = clampToLimit(_previousOrigin.x - origin.x, limit);
      const double dy = clampToLimit(_previousOrigin.y - origin.y, limit);
      const double span = length * std::hypot(world.a, world.c);
      double direction = angle;
      if (turns)
      {
         const double turnShare = (data.rotate + data.shearX) * value.mix;
         const double behind = std::atan2(dy + _tip.y, dx + _tip.x) - angle - _turnOffset * turnShare;
         _turnOffset += wrapRadians(behind) * value.inertia;
         direction = _turnOffset * turnShare + angle;
      }
      const double c = std::cos(direction);
      const double s = std::sin(direction);
      if (stretches && (span > 0))
      {
         _stretchOffset += (dx * c + dy * s) * value.inertia / span;
      }
      if (stretches)
      {
         _stretchVelocity += (value.wind * c - value.gravity * s - _stretchOffset * value.strength) * massStep;
         _stretchOffset += _stretchVelocity * seconds;
         _stretchVelocity *= kept;
      }
      if (turns)
      {
         const double lever = length / referenceScale;
         _turnVelocity -= ((value.wind * s + value.gravity * c) * lever + _turnOffset * value.strength) * massStep;
         _turnOffset += _turnVelocity * seconds;
         _turnVelocity *= kept;
      }
   }

   bool _isAtRest = true;
   Vec2 _lastOrigin;      // the animated origin at the last step, for the inertia of the move
   Vec2 _previousOrigin;  // the swayed origin at the last step
   Vec2 _tip;             // the swayed bone's axis times its length at the last step
   Vec2 _moveOffset;
   Vec2 _moveVelocity;
   double _turnOffset = 0;
   double _turnVelocity = 0;
   double _stretchOffset = 0;
   double _stretchVelocity = 0;
};

// Adds a bone's world sway to its local transform in `pose`.
void addSway(const Rig& rig, const WorldPose& world, int bone, const Sway& sway, Pose& pose)
{
   const int parent = rig.bones[bone].parent;
   const Affine parentWorld = (parent < 0) ? Affine{} : world.bones[parent];
   BoneLocal& local = pose.bones[bone];
   local.position = local.position + parentWorld.inverse().applyToDirection(sway.move);
   local.rotation += radiansToDegrees(sway.turnRadians) * (parentWorld.isMirrored() ? -1.0 : 1.0);
   local.scale.x *= sway.stretch;
}

bool isSwaying(const PhysicsConstraintData& data, const PhysicsValue& value)
{
   return (value.mix != 0.0) && (data.bone >= 0);
}

// Every physics constraint of a rig, simulated together.
class Simulation
{
public:
   explicit Simulation(const Rig& rig) : _rig(rig), _constraints(rig.physicsConstraints.size())
   {
   }

   // Moves time on by one step while the animation shows `pose` with `values`, and adds the sway.
   void step(Pose& pose, const std::vector<PhysicsValue>& values, double seconds)
   {
      Pose solved = pose;
      WorldPose world = solveAndBakeIk(_rig, solved);
      for (size_t i = 0; i < _constraints.size(); ++i)
      {
         const PhysicsConstraintData& data = _rig.physicsConstraints[i];
         if (!isSwaying(data, values[i]))
         {
            continue;
         }
         const Sway sway =
            _constraints[i].step(data, values[i], world.bones[data.bone], _rig.bones[data.bone].length, seconds, _rig.referenceScale);
         addSway(_rig, world, data.bone, sway, solved);
         addSway(_rig, world, data.bone, sway, pose);
         updateWorldBelow(_rig, solved, world, data.bone);
      }
   }

   // Adds the sway as it is now to `pose`, without moving time on.
   void apply(Pose& pose, const std::vector<PhysicsValue>& values) const
   {
      Pose solved = pose;
      WorldPose world = solveAndBakeIk(_rig, solved);
      for (size_t i = 0; i < _constraints.size(); ++i)
      {
         const PhysicsConstraintData& data = _rig.physicsConstraints[i];
         if (!isSwaying(data, values[i]))
         {
            continue;
         }
         const Sway sway = _constraints[i].current(data, values[i]);
         addSway(_rig, world, data.bone, sway, solved);
         addSway(_rig, world, data.bone, sway, pose);
         updateWorldBelow(_rig, solved, world, data.bone);
      }
   }

   void reset(int constraint)
   {
      _constraints[constraint].reset();
   }

   double differenceFrom(const Simulation& other) const
   {
      double largest = 0;
      for (size_t i = 0; i < _constraints.size(); ++i)
      {
         largest = std::max(largest, _constraints[i].differenceFrom(other._constraints[i]));
      }
      return largest;
   }

private:
   const Rig& _rig;
   std::vector<ConstraintSway> _constraints;
};

// How an animation's time maps to its frames while it plays, for the simulation.
struct Timeline
{
   const Animation& animation;
   double frameSeconds;
   double playFrames;  // frames of one playthrough (ping-pong: there and back)

   explicit Timeline(const Animation& a)
       : animation(a), frameSeconds(a.frameMilliseconds / millisecondsPerSecond), playFrames(static_cast<double>(a.playbackFrames().size()))
   {
   }

   bool repeats() const
   {
      return animation.loopMode != LoopMode::Once;
   }

   // The (fractional) frame shown `position` frames into a playthrough.
   double frameAt(double position) const
   {
      const double last = static_cast<double>(animation.frameCount - 1);
      switch (animation.loopMode)
      {
         case LoopMode::Loop:
            return std::fmod(position, playFrames);
         case LoopMode::PingPong:
         {
            const double inRound = std::fmod(position, playFrames);
            return (inRound <= last) ? inRound : (playFrames - inRound);
         }
         case LoopMode::Once:
            break;
      }
      return std::min(position, last);
   }
};

bool isResetBetween(const PhysicsTimelines& timelines, double fromFrame, double toFrame)
{
   const bool wrapped = toFrame < fromFrame;
   return std::ranges::any_of(
      timelines.resets,
      [&](int reset) { return wrapped ? ((reset > fromFrame) || (reset <= toFrame)) : ((reset > fromFrame) && (reset <= toFrame)); }
   );
}

// Runs the simulation of one animation step by step, from rest.
class AnimationRun
{
public:
   AnimationRun(const Rig& rig, const Animation& animation) : _rig(rig), _timeline(animation), _simulation(rig)
   {
      const double playSeconds = _timeline.playFrames * _timeline.frameSeconds;
      // A whole number of steps per playthrough, so every round steps on the same times.
      _stepsPerRound = std::max(1, static_cast<int>(std::lround(playSeconds * stepsPerSecond)));
      _stepSeconds = _timeline.repeats() ? (playSeconds / _stepsPerRound) : (1.0 / stepsPerSecond);
   }

   // Plays rounds until the sway at the start of a round repeats, so the next round loops cleanly.
   void playUntilRepeating()
   {
      for (int round = 0; round < maxPrerollLoops; ++round)
      {
         const Simulation before = _simulation;
         for (int i = 0; i < _stepsPerRound; ++i)
         {
            step();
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
      const Animation& animation = _timeline.animation;
      std::vector<Pose> poses;
      poses.reserve(animation.frameCount);
      const long long firstStep = _step;
      for (int frame = 0; frame < animation.frameCount; ++frame)
      {
         const double frameTime = frame * _timeline.frameSeconds;
         while ((_step - firstStep) * _stepSeconds <= frameTime + timeTolerance)
         {
            step();
         }
         Pose pose = samplePose(_rig, animation, frame);
         _simulation.apply(pose, samplePhysics(_rig, animation, frame));
         poses.push_back(std::move(pose));
      }
      return poses;
   }

private:
   void step()
   {
      const double position = (_step * _stepSeconds) / _timeline.frameSeconds;
      const double frame = _timeline.frameAt(position);
      for (const auto& [constraint, timelines] : _timeline.animation.physics)
      {
         if (isResetBetween(timelines, _previousFrame, frame))
         {
            resetConstraint(constraint);
         }
      }
      _previousFrame = frame;
      Pose pose = samplePose(_rig, _timeline.animation, frame);
      _simulation.step(pose, samplePhysics(_rig, _timeline.animation, frame), _stepSeconds);
      ++_step;
   }

   void resetConstraint(int constraint)
   {
      if (constraint != allPhysicsConstraints)
      {
         _simulation.reset(constraint);
         return;
      }
      for (size_t i = 0; i < _rig.physicsConstraints.size(); ++i)
      {
         _simulation.reset(static_cast<int>(i));
      }
   }

   const Rig& _rig;
   Timeline _timeline;
   Simulation _simulation;
   int _stepsPerRound = 1;
   double _stepSeconds = 1.0 / stepsPerSecond;
   long long _step = 0;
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
}  // namespace

std::vector<PhysicsValue> samplePhysics(const Rig& rig, const Animation& animation, double frame)
{
   std::vector<PhysicsValue> values;
   values.reserve(rig.physicsConstraints.size());
   for (const PhysicsConstraintData& data : rig.physicsConstraints)
   {
      values.push_back(data.setup);
   }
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
   return values;
}

std::vector<int> swayingBones(const Rig& rig, const Animation& animation)
{
   std::vector<int> bones;
   for (size_t i = 0; i < rig.physicsConstraints.size(); ++i)
   {
      if (swaysIn(rig, animation, static_cast<int>(i)))
      {
         bones.push_back(rig.physicsConstraints[i].bone);
      }
   }
   return bones;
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
