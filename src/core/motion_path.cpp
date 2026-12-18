#include "core/motion_path.h"

#include <algorithm>
#include <cmath>

#include "core/cycle_tools.h"

namespace
{
// An IK chain does not move its end by exactly as much as its target when the bone is not the
// end of the chain, so the target is moved again until the point lands.
constexpr int ikReachPasses = 8;
constexpr double reachTolerance = 0.01;
constexpr int poseChainLength = 2;

bool tracksOrigin(const Rig& rig, int bone)
{
   return rig.isIkTarget(bone) || (rig.bones[bone].length <= 0) || (rig.bones[bone].parent < 0);
}

template <typename Value>
void addKeyFrames(const Keys<Value>& keys, std::set<int>& frames)
{
   for (const auto& key : keys)
   {
      frames.insert(key.frame);
   }
}

void addBoneKeyFrames(const Animation& animation, int bone, std::set<int>& frames)
{
   const auto timelines = animation.bones.find(bone);
   if (timelines == animation.bones.end())
   {
      return;
   }
   addKeyFrames(timelines->second.rotate, frames);
   addKeyFrames(timelines->second.translate, frames);
   addKeyFrames(timelines->second.scale, frames);
}

// Changes `pose` so the tracked point of `bone` reaches `target`; returns the bones it changed.
std::vector<int> reachTrackedPoint(const Rig& rig, Pose& pose, int bone, Vec2 target)
{
   if (tracksOrigin(rig, bone))
   {
      moveBoneTo(rig, pose, bone, target);
      return {bone};
   }
   const int constraint = rig.ikConstraintContaining(bone);
   if (constraint >= 0)
   {
      const int ikTarget = rig.ikConstraints[constraint].target;
      for (int pass = 0; pass < ikReachPasses; ++pass)
      {
         const WorldPose world = solveWorld(rig, pose);
         const Vec2 miss = target - trackedPoint(rig, world, bone);
         if (std::hypot(miss.x, miss.y) < reachTolerance)
         {
            break;
         }
         moveBoneTo(rig, pose, ikTarget, world.origin(ikTarget) + miss);
      }
      return {ikTarget};
   }
   reachWithChain(rig, pose, bone, poseChainLength, target);
   std::vector<int> changed;
   for (int b = bone; (b >= 0) && (static_cast<int>(changed.size()) < poseChainLength); b = rig.bones[b].parent)
   {
      changed.push_back(b);
   }
   return changed;
}

// A bone channel keyed for the first time holds its one value on every frame. So that moving one
// point does not move the rest of the path, such channels first get keys with the values they
// have now on `holdFrames`.
void holdUnanimatedChannels(const Rig& rig, Animation& animation, int bone, const std::set<int>& holdFrames)
{
   BoneTimelines& timelines = animation.bones[bone];
   const bool holdsRotation = timelines.rotate.empty();
   const bool holdsPosition = timelines.translate.empty();
   const BoneData& setup = rig.bones[bone];
   for (int frame : holdFrames)
   {
      const BoneLocal now = samplePose(rig, animation, frame).bones[bone];
      if (holdsRotation)
      {
         setKey(timelines.rotate, frame, now.rotation - setup.rotation);
      }
      if (holdsPosition)
      {
         setKey(timelines.translate, frame, now.position - setup.position);
      }
   }
}

// The point `distance` along the polyline through `points`.
Vec2 pointAlong(const std::vector<Vec2>& points, double distance)
{
   for (size_t i = 1; i < points.size(); ++i)
   {
      const Vec2 step = points[i] - points[i - 1];
      const double length = std::hypot(step.x, step.y);
      if ((distance <= length) && (length > 0))
      {
         return points[i - 1] + step * (distance / length);
      }
      distance -= length;
   }
   return points.back();
}
}  // namespace

Vec2 trackedPoint(const Rig& rig, const WorldPose& world, int bone)
{
   return tracksOrigin(rig, bone) ? world.origin(bone) : world.tip(bone, rig.bones[bone].length);
}

std::vector<Vec2> motionTrail(const Rig& rig, const std::vector<Pose>& framePoses, int bone)
{
   std::vector<Vec2> trail;
   trail.reserve(framePoses.size());
   for (const Pose& pose : framePoses)
   {
      trail.push_back(trackedPoint(rig, solveWorld(rig, pose), bone));
   }
   return trail;
}

std::set<int> keyedPathFrames(const Rig& rig, const Animation& animation, int bone)
{
   std::set<int> frames;
   for (int b = bone; b >= 0; b = rig.bones[b].parent)
   {
      addBoneKeyFrames(animation, b, frames);
   }
   const int constraint = rig.ikConstraintContaining(bone);
   if (constraint >= 0)
   {
      addBoneKeyFrames(animation, rig.ikConstraints[constraint].target, frames);
   }
   return frames;
}

void movePathPoint(const Rig& rig, Animation& animation, int frame, int bone, Vec2 target)
{
   std::set<int> holdFrames = keyedPathFrames(rig, animation, bone);
   holdFrames.insert(0);
   holdFrames.insert(std::max(animation.frameCount - 1, 0));
   holdFrames.erase(frame);
   Pose pose = samplePose(rig, animation, frame);
   const std::vector<int> changedBones = reachTrackedPoint(rig, pose, bone, target);
   for (int changed : changedBones)
   {
      holdUnanimatedChannels(rig, animation, changed, holdFrames);
   }
   for (int changed : changedBones)
   {
      keyBone(rig, animation, frame, changed, pose.bones[changed]);
   }
}

void evenOutPathSpacing(const Rig& rig, Animation& animation, int bone, int firstFrame, int lastFrame)
{
   if (lastFrame - firstFrame < 2)
   {
      return;
   }
   std::vector<Vec2> points;
   for (int f = firstFrame; f <= lastFrame; ++f)
   {
      points.push_back(trackedPoint(rig, solveWorld(rig, samplePose(rig, animation, f)), bone));
   }
   double total = 0;
   for (size_t i = 1; i < points.size(); ++i)
   {
      total += std::hypot(points[i].x - points[i - 1].x, points[i].y - points[i - 1].y);
   }
   // Every target comes from the arc as it was: keying one frame changes the frames around it.
   const int steps = lastFrame - firstFrame;
   std::vector<Vec2> targets;
   for (int step = 1; step < steps; ++step)
   {
      targets.push_back(pointAlong(points, total * step / steps));
   }
   for (int step = 1; step < steps; ++step)
   {
      movePathPoint(rig, animation, firstFrame + step, bone, targets[step - 1]);
   }
}
