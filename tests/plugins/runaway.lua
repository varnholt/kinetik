-- A command that never ends; it must be stopped, not hang the program.
app.add_command{name = "Run forever", run = function()
   while true do
   end
end}
