# The storm mage

![The storm mage raises her hand and a spell circle lights up](media/storm_mage/cast.gif)

A hero for a side-view game, drawn in a manga style: ink lines and flat colours. Open **File > Open example > Storm mage** and press
play.

She was painted as one picture with the FLUX.2 klein 4B model over a figure drawn by scripts, all
run locally, then cut into pieces.

## What it shows

- **Sleeves that bend**: each sleeve is one mesh shared by upper arm and forearm, so the elbow
  bends without a seam ([meshes](meshes.md)).
- **Follow-through**: cape, skirt, braid and shoulder cape swing behind. Wind keys blow them back
  while the spell is on ([follow-through](follow-through.md)).
- **Feet on IK**: the body moves, the boots stay planted. In the walk the staff is set down with
  every second step.
- **Two hand pictures**: the free hand is one picture, relaxed at her side. In the spell it changes
  to an open hand in a single frame, while the arm moves fast, so the change does not show.
- **Blend modes**: spell circle and glow are drawn with **Add** ([colour and blend](part-keys.md)).
- **Events**: `spell_start` and `spell_end` tell a game when the spell is on.

## The animations

| Animation | Frames | What happens |
| --- | --- | --- |
| idle | 138, loop | breathes and blinks, the cape moves in a light wind |
| walk | 36, loop | a calm walk with the staff |
| cast | 138 | raises the free hand, the spell circle lights up, the cape blows back |
| hurt | 33 | flinches, folds forward with closed eyes, straightens up |

![The walk](media/storm_mage/walk.gif)
