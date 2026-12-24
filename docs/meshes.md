# Meshes: parts that bend

![The wing bone turned: the wing bends smoothly](media/clips/meshes.gif)

A plain picture turns with its bone. A mesh lets it bend over several bones, like a sleeve over an
elbow.

- In Rig mode, pick the part and click **Make it bend**. Kinetik lays points over it and lets each
  follow the bones nearby. **Detail** sets how many points. Once you have moved, added or
  removed points by hand (or the mesh came from a Spine file), **Detail** asks before it cuts the
  mesh again.
- **Edit points** (or **M**): drag the points; double-click adds one, right-click removes one.
- **Bones** lists the bones the mesh follows. **Add a bone to follow** binds another one (its
  weight starts at 0); the cross next to a bone stops following it, and its share goes to the
  other bones.
- Type exact weights: with **Edit points** click a point, Shift+click more, then drag or
  double-click the number next to a bone in **Bones**. The other bones share the rest.
- **Paint weights** (or **Shift+W**): paint how strongly the points follow a bone (**More**,
  **Less**, **Smooth**). The brush's **Bone** lists the mesh's bones; the crosshair button (or
  Alt+click) picks one on the stage.
  **Auto weights** starts over, **Plain picture** undoes the mesh.
- While animating, **D** pushes points on this frame only, e.g. a cheek squashed by a punch.

Meshes show in every export and are read and written as Spine meshes.
