-- Command: mirrors the picked animation left to right, as one undo step.
-- Every turn goes the other way and every move goes to the other side.

local function mirror()
   local name = app.selected_animation()
   if name == nil then
      app.status("Pick an animation to mirror")
      return
   end
   local animation
   for _, candidate in ipairs(app.project().animations) do
      if candidate.name == name then
         animation = candidate
      end
   end
   app.edit("mirror " .. name, function()
      for bone, keys in pairs(animation.bones) do
         for _, key in ipairs(keys.rotate) do
            app.set_rotate(name, bone, key.frame, -key.value)
         end
         for _, key in ipairs(keys.move) do
            app.set_move(name, bone, key.frame, -key.x, key.y)
         end
      end
   end)
   app.status("Mirrored " .. name)
end

app.add_command{
   name = "Mirror animation",
   shortcut = "Ctrl+Alt+M",
   menu = "Animation",
   context = "animating",
   run = mirror,
}
