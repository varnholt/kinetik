# Paths: tails and ropes

![One path point dragged: the whole neck of the dragon follows](media/clips/paths.gif)

A chain of bones can follow a curve you draw: a tail, a rope, a chain, a snake.

- In Rig mode press **Shift+P** and click the points of the curve. Drag while clicking to shape it.
  Click the last point again (or press **Enter**) to finish, the first one to close it.
- Pick the first bone of the tail and press **Shift+F** (or **Follow the path** in Properties).
  It and the bones below it now lie on the path. Bones on the side (fins, legs) go along with
  their bone; the chain runs on through the bone that starts at the tip.
- Something hangs at the end, like a head on a neck? Pick the last bone that should follow and
  click **End the chain at ...** in Properties. The bones below it stay free and keep their angle.
- In **Paths** in Properties: where the chain starts on the path, the spacing of the bones, how
  strongly they follow and turn. Key them to slide a rope along or let a tail curl.
- Drag the path's points and handles in Rig mode to change its shape.
- To change the shape on some frames only (a rope that whips, a tail that curls), pick the
  **Push tool** (D) while animating and drag a point or handle of the path. The chain follows,
  and the frame gets a key in the dopesheet row "<path> path".
- A skin can have its own version of a path (Spine files can hold one per skin). The chain
  follows the path of the skin shown, and dragging points in Rig mode changes that skin's path.

![The dragon's tail sweep: spine and tail follow one path, exported as PNG frames](media/clips/tail-path.gif)

Paths are solved exactly like the Spine runtimes and kept in Spine JSON.
