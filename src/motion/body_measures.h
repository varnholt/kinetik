#pragma once

#include <vector>

#include "motion/body_track.h"

// What a whole clip says about the person in it, measured over the frames where the joints were
// seen. Lengths are in video pixels.
struct BodyMeasures
{
   double torso = 0;  // hip centre to neck
   double upperArm = 0;
   double forearm = 0;
   double thigh = 0;
   double shin = 0;
   double ankleFloor = 0;  // video y of the ankles while the feet are on the ground
   double facing = 0;      // > 0: faces right in the video, < 0: left, about 0: faces the camera
};

BodyMeasures measureBody(const BodyTrack& track);

// The middle value; 0 for none.
double median(std::vector<double> values);

// Where a joint is, also when the tracker did not name it: the neck between the shoulders, the
// hip centre between the hips, the heel at the ankle.
Vec2 jointPosition(const BodyFrame& body, Joint joint);
bool isJointSeen(const BodyFrame& body, Joint joint);

// True if the person faces sideways clearly enough to tell near limbs from far ones.
bool facesSideways(const BodyMeasures& measures);
