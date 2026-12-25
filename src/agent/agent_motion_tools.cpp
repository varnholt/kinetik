#include <algorithm>
#include <array>
#include <string>

#include "agent/agent_arguments.h"
#include "agent/agent_tools.h"
#include "core/background_job.h"
#include "editor/editor.h"
#include "io/utf8_path.h"
#include "motion/body_mapping.h"
#include "motion/body_measures.h"
#include "motion/motion_bake.h"
#include "motion/motion_retarget.h"
#include "motion/motion_tracking.h"

// Motion from video for agents: the same steps as the editor's dialog (track the person, match
// body parts to bones, turn the track into eased keys), in one call.

namespace
{
constexpr double defaultDetail = 0.4;  // as the dialog starts
constexpr double defaultFramesPerSecond = 12;

struct FacingName
{
   Facing facing;
   const char* name;
};

constexpr std::array<FacingName, 3> facingNames{{{Facing::Auto, "auto"}, {Facing::AsFilmed, "as_filmed"}, {Facing::Mirrored, "mirrored"}}};

Facing facingNamed(const std::string& name)
{
   const auto it = std::ranges::find(facingNames, name, &FacingName::name);
   if (it == facingNames.end())
   {
      throw ToolError("facing is auto, as_filmed or mirrored, not " + name);
   }
   return it->facing;
}

// True if the tracker saw any joint of the body in any frame: a person was in the video.
bool showsPerson(const BodyTrack& track)
{
   return std::ranges::any_of(
      track.frames,
      [](const BodyFrame& body)
      { return std::any_of(body.joints.begin(), body.joints.begin() + bodyJointCount, [](const JointSample& j) { return isSeen(j); }); }
   );
}

// Which bone follows which body part, as the dialog lists them.
Json describeMatches(const Rig& rig, const BodyMapping& mapping)
{
   Json matches = Json::object();
   for (int part = 0; part < bodyPartCount; ++part)
   {
      const int bone = mapping.bones[static_cast<size_t>(part)];
      if (bone != unmapped)
      {
         matches[bodyPartInfo(static_cast<BodyPart>(part)).label] = rig.bones[bone].name;
      }
   }
   return matches;
}

std::string uniqueAnimationName(const Project& project, const std::string& base)
{
   const auto isTaken = [&project](const std::string& name)
   { return std::ranges::find(project.spine.animations, name, &Animation::name) != project.spine.animations.end(); };
   if (!isTaken(base))
   {
      return base;
   }
   for (int number = 2;; ++number)
   {
      const std::string candidate = base + "_" + std::to_string(number);
      if (!isTaken(candidate))
      {
         return candidate;
      }
   }
}
}  // namespace

void AgentTools::addMotionTools()
{
   add(
      {"motion_from_video",
       "Turns a filmed person into a new animation, like Motion from video in the editor: tracks the person in the video, matches "
       "body parts to the character's bones by name, and keys the bones with eased curves. Hands and feet on IK chains are "
       "placed through their IK targets. Works best with one person, filmed from the side or the front, whole body in the "
       "picture. Answers which bone follows which body part and how many keys came out. Takes a few seconds per second of "
       "video.",
       objectSchema(
          {{"video", stringProperty("The video file (MP4, MOV, AVI, WebM, ...)")},
           {"name", stringProperty("Optional: the new animation's name; default the video's file name")},
           {"fps", numberProperty("Optional: frames per second of the animation; default that of the shown animation, else 12")},
           {"detail", numberProperty("Optional: 0 keeps only the big moves (few keys), 1 every nuance (many keys); default 0.4")},
           {"loop",
            booleanProperty(
               "Optional: find one cycle of the move (a walk, a run) and loop it, from where the person sets off; default false"
            )},
           {"facing", stringProperty("Optional: auto (turns the person the way the character faces, default), as_filmed or mirrored")},
           {"keep_travel", booleanProperty("Optional: the hips follow the person across the picture; default false, in place")},
           {"start_seconds", numberProperty("Optional: where in the video the move starts")},
           {"end_seconds", numberProperty("Optional: where it ends; default the end of the video")}},
          {"video"}
       )},
      [this](const Json& arguments)
      {
         Project& project = openProject(_editor);
         const std::filesystem::path video = utf8Path(arguments.at("video").get<std::string>().c_str());
         // fingers take two more looks per frame: only worth it for a character with hands to move
         const bool hasHands = autoMapBody(project.spine.rig, NearSide::Left).mapsHands();
         JobProgress progress;
         auto clip = trackVideo(video, hasHands ? FingerTracking::On : FingerTracking::Off, progress);
         if (!clip)
         {
            throw ToolError(clip.error());
         }
         const BodyTrack& track = clip->track;
         if (!showsPerson(track))
         {
            throw ToolError("Read " + std::to_string(track.frames.size()) + " frames of the video, but found no person in them");
         }
         const Rig& rig = project.spine.rig;
         const BodyMapping mapping = autoMapBody(rig, nearSideOf(measureBody(track)));
         const Animation* shown = _editor.animation();

         RetargetSettings settings;
         settings.facing = facingNamed(arguments.value("facing", "auto"));
         settings.keepsTravel = arguments.value("keep_travel", false);
         settings.rigFacesRight = (shown != nullptr) ? shown->facesRight : true;
         settings.startSeconds = std::clamp(arguments.value("start_seconds", 0.0), 0.0, track.lastSeconds());
         settings.endSeconds = std::clamp(arguments.value("end_seconds", track.lastSeconds()), settings.startSeconds, track.lastSeconds());
         const bool isLoop = arguments.value("loop", false);
         Json loop;
         if (isLoop)
         {
            const LoopMatch match = findLoop(track, settings.startSeconds, settings.endSeconds);
            settings.startSeconds = match.startSeconds;
            settings.endSeconds = match.endSeconds;
            loop = {
               {"start_seconds", readable(match.startSeconds)},
               {"cycle_seconds", readable(match.endSeconds - match.startSeconds)},
               {"clean", isCleanLoop(match)}
            };
         }

         BakeSettings bake;
         const std::u8string stem = video.stem().u8string();
         bake.name = uniqueAnimationName(project, arguments.value("name", std::string(stem.begin(), stem.end())));
         bake.framesPerSecond =
            arguments.value("fps", (shown != nullptr) ? framesPerSecond(shown->frameMilliseconds) : defaultFramesPerSecond);
         bake.detail = std::clamp(arguments.value("detail", defaultDetail), 0.0, 1.0);
         bake.isLoop = isLoop;
         if (bake.framesPerSecond <= 0)
         {
            throw ToolError("fps must be more than 0");
         }
         Animation motion = bakeMotion(rig, planRetarget(rig, mapping, track, settings), track, bake);
         if (shown != nullptr)
         {
            motion.cell = shown->cell;
         }
         _editor.edit("motion from video", [&] { project.spine.animations.push_back(motion); });
         _editor.selectAnimation(static_cast<int>(project.spine.animations.size()) - 1);

         Json result = {
            {"animation", motion.name},
            {"frames", motion.frameCount},
            {"keys", keyCount(motion)},
            {"video_frames_tracked", track.frames.size()},
            {"bones_by_body_part", describeMatches(rig, mapping)}
         };
         if (isLoop)
         {
            result["loop"] = loop;
         }
         return textResult(result.dump(1));
      }
   );
}
