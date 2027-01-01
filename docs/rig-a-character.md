# Rig a character step by step

In this tutorial you turn 15 loose pictures into a ninja you can pose. It takes one sitting, and
the same steps work for your own drawings. Rather be shown than read? Press **F1** and pick
**Rig my own character**.

The pictures are in `examples/ninja/parts` next to Kinetik. Copy these 15 into a folder of their own:
`head`, `scarf`, `torso`, and the `_front` and `_back` picture of `upperarm`, `forearm`, `hand`, `thigh`,
`shin` and `boot`. Keep `scarf_low` at hand for step 6.

For your own character, draw each part as a PNG with a transparent background, standing upright,
and let neighbours overlap: the upper arm needs some sleeve below the elbow, so no gap opens when it bends.

## 1. Add the parts

Click **New character** on the start screen. Drop the folder onto the stage, or click
**Add images as parts...** in the **Rig** tab.

![15 loose parts on the stage, each with its own bone](media/rig/parts.png)

Each picture is a part with its own bone. They all hang on the **root**, the small cross.

## 2. Place the joint of a part

Click a part, here the front thigh. Drag its **round dot** to the point it turns around: the top of
the thigh. The picture stays where it is.

![The thigh picked, its dot dragged to the hip](media/rig/joint.png)

Good places for the dot:

| Part | Joint |
|---|---|
| torso | the waist |
| head, scarf | the neck |
| upper arm, forearm, hand | shoulder, elbow, wrist |
| thigh, shin, boot | hip, knee, ankle |

## 3. Drop it onto the part it hangs from

Drag the thigh by its picture until the dot lies on the torso. The torso lights up green:
let go.

![The thigh dragged onto the torso: Release to hang it on torso](media/rig/hang.png)

Now the thigh moves with the torso. Do the same with every part, from the middle outwards:

1. Torso first, to where the body should stand, a little above the cross.
2. Head and scarf on the torso.
3. Thighs on the torso, shins on the thighs, boots on the shins.
4. Upper arms on the torso, forearms on the upper arms, hands on the forearms.

Dropped on the wrong part? Pick the right one under **Hangs on** in the Rig tab, or drag the name
onto it in the **Skeleton** list.

## 4. Put the parts in order

Under **Parts, front to back**, drag a name up to draw it in front, down to draw it behind.
**Page Up** and **Page Down** move the picked part one step.

![The assembled ninja and the parts list: head and scarf on top](media/rig/draw-order.png)

For the ninja, front to back: head, scarf, front arm, torso, front leg, back leg, back arm. Within
a limb, the upper part lies over the lower one.

## 5. Mark hands and feet

Click a hand, then **Hand or foot** in the Rig tab (or press **H**). Do this for both hands and both boots.

![Orange rings on both wrists and ankles](media/rig/hands-feet.png)

Each gets an orange ring. When you pose, drag the ring and the whole arm or leg follows. The button
is grey until the part hangs below two others, as in hand, forearm, upper arm.

If a knee or elbow bends the wrong way when you pose, hover its ring and click the small button with
two arrows.

## 6. Make a part bend

The scarf's tail should flow instead of turning like a board. It needs a few bones to bend over.

1. Add `scarf_low`, put its dot at its right end and drop it onto the scarf.
2. Drag the **end of its bone** to a third of the tail.
3. Pick the **Bone tool** in the toolbar (or press **N**). Draw a bone from that end to the
   next third, and one more to the tip. Each bone you start at the end of the last one hangs on it.

   ![Three bones along the scarf's tail](media/rig/bones.png)

4. Press **V** for the Arrange tool, click the tail and click **Make it bend**.
5. Look at the **Bones** list below it. Kinetik picks the bones nearby. If an arm is in the
   list, click its **x**, or the tail will follow the arm.

   ![The bending tail with the bones it follows](media/rig/bend.png)

6. Move the tail to the back of the parts list.

A sleeve drawn in one picture bends over the elbow the same way. More: [Meshes](meshes.md). To let
the tail swing by itself: [Follow-through](follow-through.md).

## 7. Move the root bone

The root is the blue cross near the feet. Everything hangs on it: turn or move the root
and the whole character goes along.

Click the cross, or **root** at the top of the **Skeleton** list. Then drag the cross, here to between the
feet, use the arrow keys, or type its **Position** in the Rig tab. The character stays where it is.

![The root picked and dragged between the feet, with its Position in the Rig tab](media/rig/root.png)

- A game places the character by the stage's zero point, where the root starts. Position **0, 0** puts
  the root back there. Most characters can leave it there.
- To move the character instead of the root, drag the torso: everything that hangs on it comes along.
- Do this before you animate. Animations that turn or scale the root use its new place.

## 8. Take the first pose

Click **Leave Rig mode** (or press **R**). Posing now would change the rig itself, so make an animation first:
click the **plus** above the animation list and then **Create**.

Drag the orange rings. Arms and legs follow, and the pose is keyed on this frame.

![The ninja with a raised knee and an outstretched hand](media/rig/pose.png)

The dark rectangle is the size of an exported sprite. If the head sticks out, tick **Own size** under
**Animation settings** and raise the second number of **Size**. In the picture, Size is 72 x 64
and Origin 36, 62.

Press **Ctrl+S** to save. Next: [Make your character walk](walk.md).

## Coming from Spine?

The ideas in Spine's tutorials apply here: where to cut a drawing, where joints go, draw order, IK,
weights, timing. The buttons differ, so follow the clicks on this page. Kinetik saves Spine files, so a
character can move between the two.

| In Spine tutorials | In Kinetik |
|---|---|
| Setup mode, Animate mode | Rig mode on, Rig mode off |
| Slot with its attachments | Part with its images |
| Create tool | Bone tool (**N**) |
| Parent, Set Parent | **Hangs on** |
| Bone compensation, image compensation | Always on when you drag a joint or the root |
| IK constraint and its target | **Hand or foot** and its orange ring |
| Mesh, Bind, Auto weights | **Make it bend**, **Bones**, **Auto weights** |
| Transform constraint | **Copy transform** |
| Physics constraint | **Sway** ([Follow-through](follow-through.md)) |
| Ghosting | Onion skin (**O**) |
