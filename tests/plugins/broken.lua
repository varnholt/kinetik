-- A script with a mistake: it calls a function that does not exist while loading.
app.add_command{name = "Broken", run = function() end}
app.does_not_exist()
