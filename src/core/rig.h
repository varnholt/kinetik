#pragma once

#include <optional>
#include <string>
#include <vector>

#include "core/affine.h"
#include "core/animation.h"
#include "core/paths.h"
#include "core/sequence.h"

// Setup data of a 2D cutout rig, following the Spine skeleton model: bones in a hierarchy,
// slots in draw order (back to front), region attachments of the default skin and of other
// skins, and IK constraints. Units are pixels of the large art; y points up; rotations are degrees,
// counter-clockwise.

// How much of its parent's transform a bone takes (Spine's "inherit" field, "transform" before 4.2).
// Every mode follows the parent's position.
enum class TransformMode
{
   Normal,                  // position, rotation, scale and mirroring
   OnlyTranslation,         // the position only: the bone keeps its own rotation and size in the world
   NoRotationOrReflection,  // position and scale, but not the rotation or mirroring
   NoScale,                 // position, rotation and mirroring, not the scale, e.g. a boot under a squashed shin
   NoScaleOrReflection      // position and rotation only
};

struct BoneData
{
   friend bool operator==(const BoneData&, const BoneData&) = default;

   std::string name;
   int parent = -1;
   Vec2 position;
   double rotation = 0;
   Vec2 scale{1, 1};
   double length = 0;
   std::string color;
   TransformMode transform = TransformMode::Normal;
   Vec2 shear;  // degrees: x leans the bone's x axis, y its y axis, as Spine's shearX and shearY
};

// A picture on a bone. Placed whole (Spine's region attachment), or, with a mesh, cut into
// triangles whose points follow bones so it bends. The placement stays with a mesh: it tells
// where new points land on the picture.
struct RegionAttachment
{
   friend bool operator==(const RegionAttachment&, const RegionAttachment&) = default;

   std::string name;
   std::string path;  // image name without extension; empty means `name`
   Vec2 position;
   double rotation = 0;
   Vec2 scale{1, 1};
   double width = 0;
   double height = 0;
   std::optional<Mesh> mesh;
   std::optional<MeshLink> link;      // the mesh is shared with another part (then `mesh` is its copy)
   std::optional<Sequence> sequence;  // plays a list of images named after `imageBase()`

   // The image name the file gives, without a sequence's running number.
   const std::string& imageBase() const
   {
      return path.empty() ? name : path;
   }

   // The image shown without animation: the setup image of a sequence.
   std::string imageName() const
   {
      return imageNameAt(sequence ? sequence->setupIndex : 0);
   }

   // The image of picture `index` of a sequence; the one image of a plain picture.
   std::string imageNameAt(int index) const
   {
      return sequence ? sequenceImageName(imageBase(), *sequence, index) : imageBase();
   }
};

// A polygon a game uses as a hitbox or hurtbox (Spine's bounding box attachment). It is never
// drawn into the art; like any attachment it shows while its slot shows it.
struct BoundingBoxAttachment
{
   std::string name;
   std::vector<Vec2> vertices;  // corners in the slot's bone space

   friend bool operator==(const BoundingBoxAttachment&, const BoundingBoxAttachment&) = default;
};

// A mask (Spine's clipping attachment): while its slot shows it, the parts drawn after it, up to
// and including the end slot, show only inside its outline. It draws nothing itself.
struct ClippingAttachment
{
   std::string name;
   std::vector<std::vector<BoneInfluence>> points;  // the outline's corners in order, each with the bones it follows
   int endSlot = -1;                                // the last slot it clips; -1 clips every part drawn after it

   friend bool operator==(const ClippingAttachment&, const ClippingAttachment&) = default;
};

// How a part's pixels are laid over what is drawn behind it, as Spine's slot "blend" says.
// Additive and screen brighten (fire, glow, light); multiply darkens (shadows, soot).
enum class BlendMode
{
   Normal,
   Additive,
   Multiply,
   Screen,
};

struct SlotData
{
   friend bool operator==(const SlotData&, const SlotData&) = default;

   std::string name;
   int bone = 0;
   std::optional<std::string> setupAttachment;
   std::vector<RegionAttachment> attachments;         // the default skin's
   std::vector<BoundingBoxAttachment> boundingBoxes;  // the default skin's
   std::vector<PathAttachment> paths;                 // the default skin's
   std::vector<ClippingAttachment> clippings;         // the default skin's
   Color color;                                       // the colour without animation
   BlendMode blend = BlendMode::Normal;
   std::optional<Color> dark;  // Spine tint black, RGB only
};

// An event animations can fire (footstep, hit, spawn), with the values its keys start from.
struct EventData
{
   friend bool operator==(const EventData&, const EventData&) = default;

   std::string name;
   EventValue defaults;
   std::string audio;  // a sound file the Spine runtimes can play with the event
};

// An attachment a skin puts into a slot. Its name is the one the slot and the animations ask
// for (e.g. "torso"); its image is the skin's own (e.g. "torso_armour").
struct SkinAttachment
{
   friend bool operator==(const SkinAttachment&, const SkinAttachment&) = default;

   int slot = 0;
   RegionAttachment attachment;
};

// A path a skin puts into a slot in place of the default skin's path of the same name.
struct SkinPath
{
   friend bool operator==(const SkinPath&, const SkinPath&) = default;

   int slot = 0;
   PathAttachment path;
};

// A named set of parts that replaces some images of the default skin: an outfit, a team
// colour, a variant. Parts the skin does not hold show the default skin's.
struct Skin
{
   friend bool operator==(const Skin&, const Skin&) = default;

   std::string name;
   std::vector<SkinAttachment> attachments;
   std::vector<SkinPath> paths;

   const RegionAttachment* find(int slot, const std::string& attachmentName) const;
   const PathAttachment* findPath(int slot, const std::string& pathName) const;

   // Puts `attachment` into `slot`, replacing the skin's attachment of the same name.
   void set(int slot, const RegionAttachment& attachment);

   // Removes the skin's own attachment `attachmentName` from `slot`, so the default one shows again.
   void remove(int slot, const std::string& attachmentName);
};

// The skin index meaning the default skin, which the slots themselves hold.
constexpr int defaultSkin = -1;
constexpr const char* defaultSkinName = "default";

// How a bone's width follows when a constraint changes its length (Spine 4.3's scaleY modes).
enum class WidthMode
{
   Keep,     // the width stays
   Uniform,  // as much as the length
   Volume    // the other way round: longer is thinner, shorter is wider
};

// Spine's names of the width modes; an unknown name keeps the width.
const char* widthModeName(WidthMode mode);
WidthMode widthModeNamed(const std::string& name);

struct IkConstraintData
{
   friend bool operator==(const IkConstraintData&, const IkConstraintData&) = default;

   std::string name;
   std::vector<int> bones;  // one or two bones, parent first

   bool hasBend() const
   {
      return bones.size() == 2;
   }

   int target = 0;
   int order = 0;                      // when it runs among all constraints (IK, paths, physics), lowest first
   IkValue setup;                      // the values without animation
   WidthMode width = WidthMode::Keep;  // what stretch and compress do to the bone's width
};

// One constraint in the order the solver runs them.
struct ConstraintStep
{
   enum class Kind
   {
      Ik,
      Transform,
      Path,
      Physics,
      Slider
   };

   Kind kind = Kind::Ik;
   int index = 0;  // into the rig's list of that kind

   friend bool operator==(const ConstraintStep&, const ConstraintStep&) = default;
};

// A property of a bone a transform constraint can read or change, in Spine's names.
enum class BoneProperty
{
   Rotate,
   X,
   Y,
   ScaleX,
   ScaleY,
   ShearY
};

// Spine's names of the properties ("rotate", "x", ...); an unknown name gives none.
const char* bonePropertyName(BoneProperty property);
std::optional<BoneProperty> bonePropertyNamed(const std::string& name);

// One property of the target that drives one property of the constrained bones (Spine 4.3):
// `fromOffset` of the one gives `toOffset` of the other, from there it grows by `scale`.
struct PropertyMapping
{
   friend bool operator==(const PropertyMapping&, const PropertyMapping&) = default;

   BoneProperty from = BoneProperty::Rotate;
   double fromOffset = 0;
   BoneProperty to = BoneProperty::Rotate;
   double toOffset = 0;
   double max = 1;  // with isClamped the value stays between toOffset and this
   double scale = 1;
};

// Bones that copy another bone's rotation, position, scale and shear, as much as the mixes say
// (Spine's transform constraint): a weapon that stays in a hand, a shadow that follows a body. In
// world mode the bones take the target's placement on the stage; in local mode its values relative
// to its parent. Relative adds the target's transform to the bones' own instead of replacing it.
struct TransformConstraintData
{
   friend bool operator==(const TransformConstraintData&, const TransformConstraintData&) = default;

   std::string name;
   std::vector<int> bones;
   int target = 0;
   int order = 0;  // when it runs among all constraints, lowest first
   bool isLocal = false;
   bool isRelative = false;
   double offsetRotation = 0;  // degrees added to the target's rotation
   Vec2 offset;                // added to the target's position, in the target's space
   Vec2 offsetScale;           // added to the target's scale
   double offsetShearY = 0;    // degrees added to the target's shear y
   TransformMix setup;         // the mixes without animation

   // Spine 4.3: any property can drive any other. Empty: each one drives itself, as the fields
   // above say; else `isLocal` is for the constrained bones and `isSourceLocal` for the target.
   std::vector<PropertyMapping> mappings;
   bool isSourceLocal = false;
   bool isClamped = false;
};

// Plays an animation on top of the others, at a time a dial sets: by hand, by keys, or by a property
// of a bone (Spine 4.3's slider). Turning one bone can open a whole flower this way.
struct SliderConstraintData
{
   friend bool operator==(const SliderConstraintData&, const SliderConstraintData&) = default;

   bool isDrivenByBone() const
   {
      return source >= 0;
   }

   std::string name;
   std::string animation;  // by name, as Spine stores it
   Animation played;       // a copy of that animation, kept up to date by syncSliders: a rig knows no animations
   SliderValue setup;
   bool isAdditive = false;  // added to the pose instead of replacing it
   bool isLooped = false;    // starts over past the end instead of holding the last frame

   int source = -1;  // the bone that drives the time, -1 for none
   BoneProperty property = BoneProperty::Rotate;
   bool isSourceLocal = false;
   double from = 0;           // the property's value at the frame `to`
   double to = 0;             // in frames
   double framesPerUnit = 1;  // of the property: degrees, pixels or a scale factor

   int order = 0;  // among all constraints
};

// A bone that sways behind the movement and settles by itself, like hair, cloth, a tail or ears
// (Spine 4.2's physics constraint). x, y, rotate, scaleX and shearX say how much of each kind of
// sway the bone takes (0..1); shear sways as a turn here.
struct PhysicsConstraintData
{
   friend bool operator==(const PhysicsConstraintData&, const PhysicsConstraintData&) = default;

   std::string name;
   int bone = 0;
   double x = 0;
   double y = 0;
   double rotate = 0;
   double scaleX = 0;
   double shearX = 0;
   double limit = 5000;                // the fastest movement the sway follows, in pixels per second
   int fps = 60;                       // how often a second the sway is worked out (Spine's step is 1 / fps)
   int order = 0;                      // when it runs among all constraints, lowest first; new sways run last
   WidthMode width = WidthMode::Keep;  // what a sway along the bone does to its width (Spine 4.3)
   PhysicsValue setup;                 // the values without animation
   // Per setting (as in physicsProperties): the whole skeleton's physics keys change it.
   std::array<bool, physicsProperties.size()> isGlobal{};
};

struct Rig
{
   friend bool operator==(const Rig&, const Rig&) = default;

   std::vector<BoneData> bones;  // parents always come before their children
   std::vector<SlotData> slots;  // draw order, back to front
   std::vector<IkConstraintData> ikConstraints;
   std::vector<PathConstraintData> pathConstraints;
   std::vector<TransformConstraintData> transformConstraints;
   std::vector<Skin> skins;  // besides the default skin
   std::vector<EventData> events;
   std::vector<SliderConstraintData> sliders;              // run by their order among the constraints
   std::vector<PhysicsConstraintData> physicsConstraints;  // run by their order among the constraints
   double referenceScale = 100;                            // Spine's: wind and gravity grow with it

   int findBone(const std::string& name) const;
   int findSlot(const std::string& name) const;
   int findIkConstraint(const std::string& name) const;
   int findPathConstraint(const std::string& name) const;
   int findTransformConstraint(const std::string& name) const;
   int findEvent(const std::string& name) const;
   int findSlider(const std::string& name) const;
   int findPhysicsConstraint(const std::string& name) const;
   // The physics constraint that makes `bone` sway, or -1.
   int physicsConstraintOn(int bone) const;

   // The skin's index, `defaultSkin` for "default", or nullopt if there is no such skin.
   std::optional<int> findSkin(const std::string& name) const;
   const std::string& skinName(int skin) const;

   // The default skin's attachment `name` of `slot`.
   const RegionAttachment* findAttachment(int slot, const std::string& name) const;
   // The default skin's bounding box `name` of `slot` (hitboxes are the same in every skin).
   const BoundingBoxAttachment* findBoundingBox(int slot, const std::string& name) const;
   const ClippingAttachment* findClipping(int slot, const std::string& name) const;

   // The attachment `name` of `slot` as `skin` shows it: the skin's own, else the default one.
   const RegionAttachment* resolveAttachment(int slot, const std::string& name, int skin) const;

   // The default skin's path `name` of `slot`.
   const PathAttachment* findPath(int slot, const std::string& name) const;

   // The path `name` of `slot` as `skin` shows it: the skin's own, else the default one.
   const PathAttachment* resolvePath(int slot, const std::string& name, int skin) const;

   // Every attachment name `slot` knows, in the default skin or any other, without repeats.
   std::vector<std::string> attachmentNames(int slot) const;

   // Every image name an attachment of any skin uses, without repeats.
   std::vector<std::string> imageNames() const;

   // True if `bone` is `ancestor` or lies below it.
   bool isDescendant(int bone, int ancestor) const;

   // Bones whose position is driven by IK (the target is what the user drags instead).
   bool isIkTarget(int bone) const;

   // The IK constraint whose chain holds `bone`, or -1.
   int ikConstraintContaining(int bone) const;

   // The IK constraint `bone` drives as its target, else the one whose chain holds it, or -1.
   int ikConstraintFor(int bone) const;

   // The path constraint that moves `bone`, or -1.
   int pathConstraintContaining(int bone) const;

   // The transform constraint that moves `bone`, or -1.
   int transformConstraintContaining(int bone) const;

   // All constraints by their order, as Spine runs them; on equal order IK goes first, then
   // transform, path and physics constraints.
   std::vector<ConstraintStep> constraintSolveOrder() const;

   // The order a new constraint gets so it runs after all others.
   int nextConstraintOrder() const;
};
