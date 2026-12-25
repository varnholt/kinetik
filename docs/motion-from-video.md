# Motion from video

![The tracked skeleton on the video, the character copying it, and the options](media/motion-from-video.png)

Film the move with a phone or webcam; Kinetik turns it into keys on your character.

- Click the video file button (the first one above the animations list) and choose the video.
- Film one person, whole body in the picture. Walks and runs from the side. The camera may pan
  to follow them: Kinetik measures the way they walk against the background.
- Tracking runs on your own computer. Nothing is uploaded.
- Left: the video with the joints found. Right: your character doing the same.
- Drag the blue edges of the bar under the video to use only part of it. **Find the cycle** trims
  it to one step of a walk or one beat of a dance.
- **Detail**: few keys for the big moves, or many for every nuance. Keys sit at the turns of a
  move and ease into each other, as you would key it by hand.
- **Facing**, **Travel** (in place or moving), **New animation** or **Replace frames**, then **Apply**.
- A bone got the wrong body part? Click the body part on the video, then the bone.
- **Fingers**: when your character has bones named hand, thumb, index, middle, ring or little
  (or pinky), Kinetik tracks the fingers too and turns those bones with them. A finger's child
  bones follow its further segments. Tracking then takes about three times as long. Hands need
  to be clearly visible; film closer for finger work. Characters without such bones are tracked
  as before. Set the bones by hand under **Hands and fingers**.

The result is a normal animation: clean it up like any other. One undo takes it back.

No time to film? The [live camera](live-camera.md) lets the character copy you in front of the
webcam and records it straight away.

Windows and macOS read phone and camera videos (MP4, MOV) themselves. Other kinds, such as WebM,
and every video on Linux go through [FFmpeg](https://ffmpeg.org). The Windows and Linux downloads
include it; on macOS, install it for those other kinds.

The pose models (RTMPose body and hand, Apache 2.0) were trained partly on datasets that allow only
non-commercial use. Kinetik is free and non-commercial; check those terms before using tracked
motion in a commercial project.
