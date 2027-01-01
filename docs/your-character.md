# Your own character

![The start screen: three ways to start a character](media/start-screen.png)

Start from what you have:

- **New character**: an empty stage. Drop your part images onto it (head, torso, upper arm ...).
- **Import layers from Photoshop or Aseprite**: every visible layer becomes a part, in place and in
  order, each with a bone. Save the drawing again later and the parts update, the rig stays.
  Photoshop files may be 8 or 16 bits, RGB, CMYK or greyscale. In an animated Aseprite file, a
  layer that looks different in a later frame brings that look along as another image of its
  part ("mouth_3" for frame 3 of "mouth"), to switch to with part keys. Dropping a Photoshop or
  Aseprite file onto the stage in Rig mode imports its layers the same way.
- **Auto-rig a character picture**: see [below](#auto-rig).

## Rig mode

![Rig mode: the torso picked, its joint and the parts list](media/rig-mode.png)

Press **R** (or the **Rig** button) to build or fix the character. New to this?
[Rig a character step by step](rig-a-character.md) goes through it with the ninja's pictures.

- **Drag a part's round dot** to the joint it turns around, the end of its bone to where the next
  part starts.
- **Drop a loose part onto the part it hangs from**, or pick it under **Hangs on**.
- **Right-click a part or bone** for its commands: rename it, make it a hand or foot, move it
  forward or back, make it bend, let a tail follow a path, delete it.
- **Drag the root's cross** to move the root bone, or type its **Position** in the Rig tab. The
  character stays where it is.
- **N** draws extra bones; one started at the end of the picked bone continues it. **Page Up** / **Page Down** move a part in front of or behind others.
- **H** marks a hand or foot. It gets IK: drag it and the arm or leg follows.

  ![The ninja: hands and a foot dragged, the arms and the leg follow](media/clips/ik.gif)

- **Leave Rig mode** (or **R**) goes back to animating.

**Inherits** in Properties sets what a bone takes from its parent besides the position. **No scale**
keeps a boot its size under a squashed shin; **Position only** keeps a head upright while the body
leans. These are Spine's transform modes and are saved as such. The two bones of a leg or arm IK should inherit
everything: Spine 4.2 games skip the IK otherwise. To squash such a leg, scale a bone above it
(a hip).

**Copy transform** in Properties makes the selected bone copy another bone's movement, like a sword
that stays in a hand. Nothing jumps: the bone follows the other one's changes from where it is.
Sliders set how much of the turning, moving, scaling and shearing it copies; key them while
animating to let go of the hand. **Stop copying** frees the bone again.

Saved as Spine JSON with the images, so Spine runtimes can load it. To save Spine's binary format instead, pick **Spine binary skeleton (*.skel)** in Save As, or end the file name with `.skel`.

## Auto-rig

![Auto-rig: bones found at the joints, the picture cut into parts](media/auto-rig.png)

Drop in one picture of the character (start screen, or **Auto-rig** in Rig mode).

- Kinetik finds the joints and suggests bones, hands and feet with IK. A plain or stylised figure
  the pose model does not take for a person is read from its outline: two legs, two arms and a
  head, each a part of its own.
- **Cut into parts**: the picture is cut at the joints, with overlap so nothing tears. Long hair
  stays with the head, a skirt or coat hem with the hips, and the arms draw behind the head, so
  raised arms pass behind the face.
- **One picture that bends**: the picture stays whole and bends with the bones.
- Layered files are rigged by their layer names; other shapes (a tail, a snake) get a chain of
  bones along their middle.

One undo takes it all back. Fix anything afterwards in Rig mode.
