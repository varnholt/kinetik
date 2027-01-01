# Make your character walk

You need a character with hands and feet to drag, as at the end of
[Rig a character step by step](rig-a-character.md). To try it without your own, open the **Ninja** from the start
screen.

There are two ways. Borrowing a walk takes a minute. Posing one yourself takes longer, and the walk is yours.

## Borrow a walk

Press **F1** and pick **Make it walk**. Kinetik fits the storm mage's walk to your character and leads you through
changing it. What happens in detail: [Copy animations](copy-animations.md).

## Pose a walk yourself

Every walk goes through the same four poses. Then the other leg does the same.

![The four poses of the first step: contact, down, passing, up](media/walk/poses.png)

| Frame | Pose | What to do |
|---|---|---|
| **0** | Contact | Front heel on the ground, far ahead. Back foot far behind, its heel up. |
| **2** | Down | The body sinks: this is the lowest point. The front foot is flat and takes the weight. |
| **4** | Passing | The standing leg is nearly straight. The other foot passes it, lifted. |
| **6** | Up | The body is at its highest. The free leg swings ahead, the standing foot is behind. |

### 1. Make the animation

Click the **plus** above the animation list. Name it **my_walk**, set **Frames** to **16** and **Frame rate** to
**16**, tick **Two-step cycle** and click **Create**. One step takes half a second.

### 2. Pose the first step

Turn on **Auto key**. Go to frame **0**, then **2**, **4** and **6**, and pose each one:

1. Drag the **hips** first: a little down for contact, most for down, back up for passing.
2. Drag the **feet**. The standing foot moves the same distance backwards from pose to pose. That is what keeps it
   from sliding on the ground.
3. Drag the **hands**. Arms swing against the legs: front leg ahead, front arm behind.

### 3. Let Kinetik make the second step

Press **Ctrl+M**, or **Animation > Build second half from first half**. It swaps the front and back limbs and puts
the result on frames 8 to 14. The bones need matching names for this: `front` and `back`, `near` and `far`, or `left`
and `right`.

![All 16 frames of the walk](media/walk/cycle.png)

### 4. Close the loop and play

Press **L**, so the end leads back to the start. Press **Space** to play.

## Something looks off

| You see | Try this |
|---|---|
| The feet slide | Move the standing foot evenly. Turn on the motion path (**P**) to see its way. |
| It looks like squatting | The hips are too low, or the standing leg is bent. Straighten it in passing and up. |
| It looks stiff | More up and down in the hips, and turn the torso a little against the hips. |
| It marches | Smaller arm swings, feet lower over the ground. |
| A knee bends backwards | Select the foot and press **Shift+B**. |
| Hair and cloth hang still | Let them [sway](follow-through.md). |

A heavy character walks slower and sinks deeper. A tired one keeps the head low and the feet near the ground. For
a run, use fewer frames, lean the body forward, and let both feet leave the ground in the up pose.

Next: [get it into your game](exporting.md).
