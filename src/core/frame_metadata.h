#pragma once

#include <string>
#include <vector>

#include "core/project.h"

// What a game needs to know about an exported frame besides its pixels: the events that fire on
// it and where its hitboxes are.

struct FrameEvent
{
   std::string name;
   EventValue value;

   friend bool operator==(const FrameEvent&, const FrameEvent&) = default;
};

// A hitbox in sprite pixels: x to the right, y down, from the frame's top-left corner.
struct FrameHitbox
{
   std::string name;
   std::vector<Vec2> points;

   friend bool operator==(const FrameHitbox&, const FrameHitbox&) = default;
};

struct FrameMetadata
{
   std::vector<FrameEvent> events;
   std::vector<FrameHitbox> hitboxes;

   bool isEmpty() const
   {
      return events.empty() && hitboxes.empty();
   }

   friend bool operator==(const FrameMetadata&, const FrameMetadata&) = default;
};

FrameMetadata frameMetadata(const Project& project, const Animation& animation, int frame);
// The same for the frame's pose as framePoses() gives it, with sway, when it is at hand.
FrameMetadata frameMetadata(const Project& project, const Animation& animation, int frame, const Pose& pose);

// The metadata of the frame flipped left to right, for the mirrored direction.
FrameMetadata mirroredMetadata(const FrameMetadata& metadata, int cellWidth);
