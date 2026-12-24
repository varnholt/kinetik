#pragma once

#include <array>
#include <string>

#include "core/affine.h"
#include "core/rig.h"

// A bone's transform relative to its parent, as the setup pose and animations give it.
struct BoneLocal
{
   friend bool operator==(const BoneLocal&, const BoneLocal&) = default;

   Vec2 position;
   double rotation = 0;
   Vec2 scale{1, 1};
   Vec2 shear;  // degrees, as BoneData::shear
};

// The bone's transform in the setup pose.
inline BoneLocal setupLocal(const BoneData& bone)
{
   return {bone.position, bone.rotation, bone.scale, bone.shear};
}

// The world transform of a bone with `local` below a parent with world transform `parent`, taking
// what `mode` lets it inherit, as the Spine runtimes compute it. A root bone has the identity as
// its parent.
Affine boneWorld(TransformMode mode, const Affine& parent, const BoneLocal& local);

// The local transform that gives a bone the world transform `world` below `parent`: the inverse
// of boneWorld. As in Spine, a lean of the axes comes back as shear y; shear x stays 0.
BoneLocal boneLocalFromWorld(TransformMode mode, const Affine& parent, const Affine& world);

// True if the bone turns the other way when its parent is mirrored.
bool inheritsReflection(TransformMode mode);

// Spine's names of the transform modes ("normal", "onlyTranslation", ...); unknown names are Normal.
const char* transformModeName(TransformMode mode);
TransformMode transformModeNamed(const std::string& name);

constexpr std::array allTransformModes{
   TransformMode::Normal,
   TransformMode::OnlyTranslation,
   TransformMode::NoRotationOrReflection,
   TransformMode::NoScale,
   TransformMode::NoScaleOrReflection,
};
