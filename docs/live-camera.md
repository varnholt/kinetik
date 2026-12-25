# Live camera

![The webcam picture with the joints found, and the character copying the pose on the stage](media/live-camera.png)

Stand in front of your webcam and the character copies you as you move. Record, and your moves
become keys. It is [motion from video](motion-from-video.md) without filming first, and it
records like [act it out](act-it-out.md).

- Pick an animation, then click the video camera button (the second one above the animations list) (or **Animation >
  Live camera...**).
- The window shows what the camera sees, with the joints found. The character on the stage takes
  your pose.
- **Mirror**: like a mirror, raise your right arm and the character raises the arm on the same
  side of the screen. Turn it off to see yourself as others do.
- **Follow**: which parts copy you: head, body, arms, legs. The others keep playing their keys.
  For only the arms, sit close; for the legs, stand back so the camera sees your feet.
- **Camera**: shows up when the computer has more than one.
- **Record** (or **Shift+R** while the camera follows you): after a count-in the animation plays
  and each loop records the parts that follow you. Each loop is one undo step. **Shift+R** stops;
  then **Detail** and **Smoothing** clean up the last loop, as in act it out.
- Press **K** to key just the pose you hold on the current frame.

Tracking runs on your own computer, nothing is uploaded or saved. Closing the window turns the
camera off. On macOS, allow camera access when prompted, then reopen **Live camera**.
If you denied access, open **System Settings > Privacy & Security > Camera** to change it.
Linux cameras can supply either YUYV or MJPEG frames.
