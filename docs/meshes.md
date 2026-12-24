# Meshes: parts that bend

![The wing bone turned: the wing bends smoothly](media/clips/meshes.gif)

A plain picture turns with its bone. A mesh lets it bend over several bones, like a sleeve over an
elbow.

- In Rig mode, pick the part and click **Make it bend**. Kinetik lays points over it and lets each
  follow the bones nearby. **Detail** sets how many points. Once you have moved, added or
  removed points by hand (or the mesh came from a Spine file), **Detail** asks before it cuts the
  mesh again.
- **Edit points** (or **M**): drag the points; double-click adds one, right-click removes one.
- **Paint weights** (or **Shift+W**): paint how strongly the points follow a bone (**More**,
  **Less**, **Smooth**).
  **Auto weights** starts over, **Plain picture** undoes the mesh.
- While animating, **D** pushes points on this frame only, e.g. a cheek squashed by a punch.

Meshes show in every export and are read and written as Spine meshes.
