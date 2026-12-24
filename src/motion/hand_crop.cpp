#include "motion/hand_crop.h"

#include <algorithm>

#include "motion/body_measures.h"

namespace
{
// The hand's middle, from the wrist, in forearm lengths along the forearm.
constexpr double handCentreReach = 0.35;
// The square's side in forearm lengths: room for a spread or bent hand pointing any way.
constexpr double handSpan = 1.0;
// A forearm that points at the camera looks short; the hand does not shrink with it.
constexpr double smallestSpanPerTorso = 0.4;
}  // namespace

std::optional<HandCrop> handCrop(const BodyFrame& body, Hand hand)
{
   const Joint elbow = elbowOf(hand);
   const Joint wrist = wristOf(hand);
   if (!isSeen(body[elbow]) || !isSeen(body[wrist]))
   {
      return std::nullopt;
   }
   const Vec2 forearm = body[wrist].position - body[elbow].position;
   double side = lengthOf(forearm) * handSpan;
   if (isJointSeen(body, Joint::Neck) && isJointSeen(body, Joint::HipCentre))
   {
      const double torso = lengthOf(jointPosition(body, Joint::Neck) - jointPosition(body, Joint::HipCentre));
      side = std::max(side, torso * smallestSpanPerTorso);
   }
   if (side <= 0)
   {
      return std::nullopt;
   }
   return HandCrop{body[wrist].position + forearm * handCentreReach, side};
}
