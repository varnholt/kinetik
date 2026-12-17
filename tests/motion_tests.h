#pragma once

// Checks of motion from video: smoothing, mapping, retargeting and key reduction on generated
// movements, and the video reader and pose model where the system has them.
struct MotionTestCounts
{
   int checks = 0;
   int failures = 0;
};

MotionTestCounts runMotionTests();
