-- Command: makes the picked animation flash red when hit, as one undo step.
-- Every part is keyed red on the first frame and back to its own colour two frames later, and
-- a "hit" event fires on the first frame, so the game can play a sound.

local flashFrames = 2

local function hitFlash()
   local name = app.selected_animation()
   if name == nil then
      app.status("Pick an animation to flash")
      return
   end
   local project = app.project()
   app.edit("hit flash " .. name, function()
      for _, part in ipairs(project.parts) do
         local own = part.color
         app.set_color(name, part.name, 0, 1, 0.2, 0.2, own.a)
         app.set_color(name, part.name, flashFrames, own.r, own.g, own.b, own.a)
      end
      app.set_event(name, "hit", 0)
   end)
   app.status("Added a hit flash to " .. name)
end

app.add_command{
   name = "Hit flash",
   menu = "Animation",
   context = "animating",
   run = hitFlash,
}
