-- Export format: a JSON list of each animation's sprites, with the PNG of every sprite.
-- Turn it on in the export dialog ("Frame list (JSON)") or with kinetik_cli --format frame_list.

app.add_exporter{
   id = "frame_list",
   label = "Frame list (JSON)",
   file_kinds = {".json", ".png"},
   export_animation = function(job, animation)
      local frames = {}
      for index, sprite in ipairs(job:sprites(animation.name)) do
         local image = string.format("frame_list/%s_%02d.png", animation.name, index)
         job:write_sprite(animation.name, index, image)
         frames[#frames + 1] = {image = image, duration_ms = sprite.duration_ms, width = sprite.width, height = sprite.height}
      end
      local list = {animation = animation.name, fps = animation.fps, loop = animation.loop, frames = frames}
      job:write_text("frame_list/" .. animation.name .. ".json", app.to_json(list))
   end,
}
