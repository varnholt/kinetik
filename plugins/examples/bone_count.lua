-- Panel: how many bones, parts and animations the character has.

local showParts = true

app.add_panel{
   title = "Bone count",
   draw = function(ui)
      local project = app.project()
      if project == nil then
         ui.label("Open a character to count its bones.")
         return
      end
      ui.label("Bones: " .. #project.bones)
      showParts = ui.checkbox("Show parts", showParts)
      if showParts then
         ui.label("Parts: " .. #project.parts)
      end
      ui.label("Animations: " .. #project.animations)
   end,
}
