# Your first animation

Let's make this jump. You pose 5 frames, Kinetik draws the rest.

To follow along, click **Relay** under **Start from an example** on the start screen: the robot's
hands and feet are ready to drag. The pictures below show another character; the steps are the
same. Saving asks for a new folder for your copy; the example itself stays as it is.

## 1. Plan a few key poses

Pick the big moments of the move. For a jump:

![rest, crouch, take-off, rise, apex](media/jump_keys.png)

Frames 1, 4 and 6 are filled in for you.

## 2. Make a new animation

Click **New cycle** (the plus above the animation list), or press **Ctrl+Shift+N**.

![New cycle](media/new_cycle.png)

- Name: **my_jump**
- Frames: **8**
- Frame rate: **14**

Click **Create**.

On the left, set **Playback** to **Once**. A jump plays one time.

## 3. Pose

1. Turn on **Auto key** (the red button). Everything you change is saved on this frame.
2. Go to frame **2** with the **.** key.
3. Drag the **hands and feet**. Arms and legs bend by themselves.
4. Drag the **hips** to move the whole body down into the crouch.
5. Check the preview on the right. That's what the game shows.

Repeat on frames **3**, **5** and **7**.

Right-click a bone on the stage for what you can do with it: key the pose, copy and paste it,
mirror it, flip the bend of an arm or leg, let it sway. Dragging with the right button held moves
the view.

A knee or elbow bends the wrong way? Select the foot or hand and click the round button next
to it (**Shift+B**). The flip is saved on this frame, like any other change.

![Wrong bend, one click, fixed](media/flip_bend.png)

Rarer IK options (softness, stretch) are in **Properties** under **Inverse kinematics**.

## 4. Play

Press **Space**.

Something looks off? Change that frame and play again.

## 5. Save

- **Ctrl+S** saves.
- **Ctrl+E** exports frames, game files, videos and more ([Exporting](exporting.md)).
  Making pixel art? See [Pixel art](pixel-art.md).

---

## Handy keys

| Key | Does |
|---|---|
| **,** and **.** | previous / next frame |
| **Space** | play |
| **K** | save the pose on this frame (when Auto key is off) |
| **Shift+B** | flip the bend of the selected arm or leg |
| **O** | show the frames before and after |
| **Ctrl+Z** | undo |
| **Ctrl+K** | find any command |
| **Ctrl+A** | select all keys: then drag, copy or delete them ([more](dopesheet.md)) |

## Walking or running?

- Set **Playback** to **Loop**.
- Tick **Two-step cycle** when you create it.
- Pose only the first step, then press **Ctrl+M**. The second step is made for you.

## Next

- Animate your own drawing: [Your own character](your-character.md).
- Every other page is listed in the [README](../README.md#start-here).
