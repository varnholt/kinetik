#pragma once

#include <optional>
#include <string>
#include <vector>

#include "core/image.h"
#include "core/layered_image.h"
#include "core/project.h"
#include "motion/body_track.h"

class PoseDetector;

// Auto-rig: a first rig for a drawing of a character, which the artist then fixes in Rig mode.
// Kinetik suggests bones with their pivots at the joints, hands and feet with IK, and, for a
// single flat picture, the parts it cuts the picture into. All positions are canvas pixels of
// the drawing (x to the right, y down).

// Where the suggestion comes from; the dialog tells the artist.
enum class RigSource
{
   PoseModel,   // a person's joints, found by the pose model
   LayerNames,  // the names and places of the drawing's layers
   Outline,     // a figure's legs, arms and head, read from the outline of the picture
   Shape        // the outline of the picture: bones along its middle
};

struct ProposedBone
{
   std::string name;
   int parent = -1;         // index into the proposal's bones; -1: the rig's root
   Vec2 start;              // the pivot
   Vec2 end;                // the tip
   bool isLimbEnd = false;  // a hand or foot: the two bones above it get IK
};

// Which bone a part (a layer of the drawing, by name) hangs on.
struct PartOnBone
{
   std::string part;
   int bone = -1;
};

struct RigProposal
{
   RigSource source = RigSource::Shape;
   std::string note;                 // why this source, when it is not the one hoped for
   std::vector<ProposedBone> bones;  // parents before their children
   std::vector<PartOnBone> parts;    // back to front
};

// The standard skeleton (hip, torso, head, upper and lower arms and legs, hands, feet) with its
// pivots at the joints of a person seen in a picture. Hands and feet are limb ends. Nothing when
// the shoulders and hips were not found. Every bone carries a part of its own name, except the hip.
// The parts draw legs first, then the torso, the arms and the head on top, so raised arms pass
// behind the face.
std::optional<RigProposal> proposeFromJoints(const BodyFrame& joints);

// Bones for the parts of a layered drawing, by their names (arm, forearm, hand, leg, shin, foot,
// head, torso, with l, r, left or right) and where they lie: each limb turns at the end nearest
// to the joint it hangs from. Layers with other names (hair, eyes) hang on the part they lie on.
RigProposal proposeFromLayers(const std::vector<DrawnLayer>& layers);

// A chain of bones along the middle of the picture's shape, for drawings that are not people.
RigProposal proposeFromShape(const Image& picture);

// The proposal for one flat picture: the person the detector finds in it, with arms the detector
// misplaced (as on big-headed characters) taken from the figure's outline; else the person the
// outline shows (two legs, a head, arms); else bones along its shape, with a note that says why.
// `detector` may be null (no pose model in this build); `missingDetector` then says what is missing.
RigProposal proposeForPicture(const Image& picture, PoseDetector* detector, const std::string& missingDetector);

// Cuts a flat picture into the proposal's parts: every drawn pixel goes to the part whose bone is
// nearest, and pixels close to a joint go to the parts on both sides too, so bending opens no gap.
// For a person's skeleton, whole patches of one colour stay together: hair that hangs from the
// head goes with the head, not the arms, and a skirt or coat that spans both legs goes with the
// torso, not the thighs. The layers are named after the parts, in the proposal's order.
LayeredImage cutIntoParts(const Image& picture, const RigProposal& proposal);

// The proposal with the whole picture as one part (named `part`) on the bone nearest its middle.
RigProposal withWholePicture(RigProposal proposal, const std::string& part, const Image& picture);

// The layers of a project's parts as they lie in the drawing they came from (its layer source).
std::vector<DrawnLayer> partsOnCanvas(const Project& project);

// Builds the proposed bones into `project`, whose parts (by layer name) are already there on the
// canvas of its layer source: each part moves onto its proposed bone without moving on screen,
// the bones the parts had before go, and hands and feet get their IK.
void applyProposal(Project& project, const RigProposal& proposal);

// Brings `drawing` into `project` as parts (see importLayers) and rigs them with `proposal`.
// A project with parts already keeps them; the drawing lands with its root where the rig's is.
void importAndRig(Project& project, const LayeredImage& drawing, const RigProposal& proposal, const std::string& sourceFile);
