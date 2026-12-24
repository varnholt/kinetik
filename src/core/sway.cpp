#include "core/sway.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <string>

namespace
{
constexpr double sameValueTolerance = 1e-6;
// The slider ranges.
constexpr double softestStrength = 15;
constexpr double stiffestStrength = 400;
constexpr double lightestWeight = 0.25;
constexpr double heaviestWeight = 4;
constexpr double strongestWind = 100;
constexpr double strongestGravity = 200;
constexpr double fewestWobbles = 0.2;
constexpr double largestChainGain = 0.9;
constexpr double leastInertia = 0.05;
constexpr double smallestDamping = 1e-6;

bool isNear(double a, double b)
{
   return std::abs(a - b) <= sameValueTolerance;
}

// A constraint name no constraint has yet, after the bone it sways.
std::string newConstraintName(const Rig& rig, const std::string& boneName)
{
   const auto isTaken = [&rig](const std::string& name)
   { return (rig.findPhysicsConstraint(name) >= 0) || (rig.findIkConstraint(name) >= 0); };
   std::string name = boneName + "_sway";
   for (int n = 2; isTaken(name); ++n)
   {
      name = boneName + "_sway" + std::to_string(n);
   }
   return name;
}

double linearPosition(double value, double least, double most)
{
   return std::clamp((value - least) / (most - least), 0.0, 1.0);
}

double linearValue(double position, double least, double most)
{
   return least + (most - least) * position;
}

double logPosition(double value, double least, double most)
{
   return (value > 0) ? std::clamp(std::log(value / least) / std::log(most / least), 0.0, 1.0) : 0.0;
}

double logValue(double position, double least, double most)
{
   return least * std::pow(most / least, position);
}

// How many swings it makes before it calms down: its swing frequency over the rate the damping
// takes speed away. Infinite without damping.
double wobblesOf(const PhysicsValue& value)
{
   const double frequency = std::sqrt(std::max(value.strength, 0.0) / std::max(value.mass, lightestWeight));
   const double calming = -physicsDampingRate * std::log(std::clamp(value.damping, smallestDamping, 1.0));
   return (calming > 0) ? (frequency / calming) : std::numeric_limits<double>::infinity();
}

void setWobbles(PhysicsValue& value, double wobbles)
{
   const double frequency = std::sqrt(std::max(value.strength, 0.0) / std::max(value.mass, lightestWeight));
   value.damping = std::exp(-frequency / wobbles / physicsDampingRate);
}

// A bone passes on about inertia times wobbles of its parent's swing to the bone below it. Kept
// under one, a long strand calms down from the root to the tip instead of building up.
double mostWobbles(const PhysicsValue& value)
{
   return std::max(fewestWobbles, largestChainGain / std::max(value.inertia, leastInertia));
}

PhysicsValue styleValue(double inertia, double strength, double mass, double settling, double gravity)
{
   PhysicsValue value;
   value.inertia = inertia;
   value.strength = strength;
   value.mass = mass;
   value.gravity = gravity;
   setFeel(value, SwayFeel::Settling, settling);
   return value;
}

void setStyle(PhysicsConstraintData& data, const SwayStyle& style)
{
   const double wind = data.setup.wind;
   const double gravity = data.setup.gravity;
   data.setup = style.value;
   data.setup.wind = wind;
   data.setup.gravity = gravity;
   data.rotate = style.rotate;
   data.scaleX = style.scaleX;
   data.x = 0;
   data.y = 0;
   data.shearX = 0;
}
}  // namespace

const std::vector<SwayStyle>& swayStyles()
{
   static const std::vector<SwayStyle> styles{
      {"Soft hair", "Light and loose: trails behind and swings out a little", styleValue(0.6, 50, 1, 0.5, 0)},
      {"Stiff cloth", "Follows closely and stops quickly: capes, sleeves, a stiff skirt", styleValue(0.5, 200, 1, 0.3, 0)},
      {"Heavy chain", "Slow and weighty, hangs down: chains, long braids, tails", styleValue(0.8, 30, 3, 0.6, 40)},
      {"Bouncy", "Springs, wobbles for a while and stretches: ears, antennae, jelly", styleValue(0.3, 150, 1, 0.9, 0), 1, 0.5},
   };
   return styles;
}

int styleOf(const PhysicsConstraintData& data)
{
   const std::vector<SwayStyle>& styles = swayStyles();
   for (size_t i = 0; i < styles.size(); ++i)
   {
      const SwayStyle& style = styles[i];
      const bool isSame = isNear(data.setup.inertia, style.value.inertia) && isNear(data.setup.strength, style.value.strength) &&
                          isNear(data.setup.damping, style.value.damping) && isNear(data.setup.mass, style.value.mass) &&
                          isNear(data.rotate, style.rotate) && isNear(data.scaleX, style.scaleX);
      if (isSame)
      {
         return static_cast<int>(i);
      }
   }
   return -1;
}

const std::vector<SwaySlider>& swaySliders()
{
   static const std::vector<SwaySlider> sliders{
      {SwayFeel::Stiffness, "Stiffness", "floppy", "stiff", "How hard it springs back into shape"},
      {SwayFeel::Settling, "Settling", "settles fast", "slow", "How long it keeps swinging before it comes to rest"},
      {SwayFeel::Weight, "Weight", "light", "heavy", "Heavier parts swing slower"},
      {SwayFeel::Wind, "Wind", "left", "right", "A steady breeze that blows it sideways"},
      {SwayFeel::Gravity, "Gravity", "none", "strong", "Pulls it down, so it droops and hangs"},
   };
   return sliders;
}

double feelPosition(const PhysicsValue& value, SwayFeel feel)
{
   switch (feel)
   {
      case SwayFeel::Stiffness:
         return logPosition(value.strength, softestStrength, stiffestStrength);
      case SwayFeel::Settling:
         return linearPosition(wobblesOf(value), fewestWobbles, mostWobbles(value));
      case SwayFeel::Weight:
         return logPosition(value.mass, lightestWeight, heaviestWeight);
      case SwayFeel::Wind:
         return linearPosition(value.wind, -strongestWind, strongestWind);
      case SwayFeel::Gravity:
         return linearPosition(value.gravity, 0, strongestGravity);
   }
   return 0;
}

void setFeel(PhysicsValue& value, SwayFeel feel, double position)
{
   position = std::clamp(position, 0.0, 1.0);
   const double settling = feelPosition(value, SwayFeel::Settling);
   switch (feel)
   {
      case SwayFeel::Stiffness:
         value.strength = logValue(position, softestStrength, stiffestStrength);
         break;
      case SwayFeel::Settling:
         setWobbles(value, linearValue(position, fewestWobbles, mostWobbles(value)));
         return;
      case SwayFeel::Weight:
         value.mass = logValue(position, lightestWeight, heaviestWeight);
         break;
      case SwayFeel::Wind:
         value.wind = linearValue(position, -strongestWind, strongestWind);
         return;
      case SwayFeel::Gravity:
         value.gravity = linearValue(position, 0, strongestGravity);
         return;
   }
   // A stiffer or heavier sway settles after as many swings as before.
   setFeel(value, SwayFeel::Settling, settling);
}

std::vector<int> swayableBones(const Rig& rig, int bone)
{
   std::vector<int> bones;
   if ((bone < 0) || (rig.bones[bone].parent < 0))
   {
      return bones;
   }
   for (int b = bone; b < static_cast<int>(rig.bones.size()); ++b)
   {
      const bool isDrivenByIk = rig.isIkTarget(b) || (rig.ikConstraintContaining(b) >= 0);
      if (rig.isDescendant(b, bone) && (rig.bones[b].length > 0) && !isDrivenByIk)
      {
         bones.push_back(b);
      }
   }
   return bones;
}

std::vector<int> swayConstraintsFrom(const Rig& rig, int bone)
{
   std::vector<int> constraints;
   for (size_t i = 0; (bone >= 0) && (i < rig.physicsConstraints.size()); ++i)
   {
      if (rig.isDescendant(rig.physicsConstraints[i].bone, bone))
      {
         constraints.push_back(static_cast<int>(i));
      }
   }
   return constraints;
}

int makeSway(Rig& rig, int bone, const SwayStyle& style)
{
   // Bones come parents first, so the bones below a parent swing with the moved parent: a wave
   // runs down the chain.
   for (int b : swayableBones(rig, bone))
   {
      if (rig.physicsConstraintOn(b) >= 0)
      {
         continue;
      }
      PhysicsConstraintData data;
      data.name = newConstraintName(rig, rig.bones[b].name);
      data.bone = b;
      data.order = rig.nextConstraintOrder();
      setStyle(data, style);
      rig.physicsConstraints.push_back(data);
   }
   applySwayStyle(rig, bone, style);
   return static_cast<int>(swayConstraintsFrom(rig, bone).size());
}

std::vector<int> swayingStrandsBelow(const Rig& rig, int bone)
{
   std::vector<int> strands;
   for (size_t i = 0; i < rig.bones.size(); ++i)
   {
      const int below = static_cast<int>(i);
      const int parent = rig.bones[i].parent;
      const bool startsStrand = (rig.physicsConstraintOn(below) >= 0) && ((parent < 0) || (rig.physicsConstraintOn(parent) < 0));
      if ((below != bone) && rig.isDescendant(below, bone) && startsStrand)
      {
         strands.push_back(below);
      }
   }
   return strands;
}

void applySwayStyle(Rig& rig, int bone, const SwayStyle& style)
{
   for (int constraint : swayConstraintsFrom(rig, bone))
   {
      setStyle(rig.physicsConstraints[constraint], style);
   }
}

void removePhysicsConstraints(
   Rig& rig,
   std::vector<Animation>& animations,
   const std::function<bool(const PhysicsConstraintData&)>& shouldRemove
)
{
   std::vector<int> newIndex(rig.physicsConstraints.size(), -1);
   std::vector<PhysicsConstraintData> kept;
   for (size_t i = 0; i < rig.physicsConstraints.size(); ++i)
   {
      if (!shouldRemove(rig.physicsConstraints[i]))
      {
         newIndex[i] = static_cast<int>(kept.size());
         kept.push_back(rig.physicsConstraints[i]);
      }
   }
   rig.physicsConstraints = std::move(kept);
   for (Animation& animation : animations)
   {
      std::map<int, PhysicsTimelines> physics;
      for (auto& [constraint, timelines] : animation.physics)
      {
         const int index = (constraint == allPhysicsConstraints) ? allPhysicsConstraints : newIndex[constraint];
         if ((constraint == allPhysicsConstraints) || (index >= 0))
         {
            physics[index] = std::move(timelines);
         }
      }
      animation.physics = std::move(physics);
   }
}

void removeSway(Rig& rig, std::vector<Animation>& animations, int bone)
{
   removePhysicsConstraints(rig, animations, [&rig, bone](const PhysicsConstraintData& data) { return rig.isDescendant(data.bone, bone); });
}
