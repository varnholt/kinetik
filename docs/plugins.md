# Plugins

![Three example scripts in the Plugins panel, one of them showing its own panel](media/plugins.png)

Plugins add export formats, importers, panels and commands to Kinetik. Both scripts and compiled
add-ons can key bones, part images and colours, fire events, and add animations, skins and
events, each change one undo step.

- Put `.lua` scripts or compiled add-ons into your plugin folder, or into a `plugins` folder next
  to the project.
- The **Plugins** tab (next to Properties) lists them. Untick one to turn it off; it stays off
  next time.
- **Reload** picks up changes to a script. A plugin with a mistake shows its error there and never
  stops Kinetik.
- Plugin export formats show up in [Export](exporting.md) and in `kinetik_cli --plugins`.

Writing your own: [plugins/README.md](../plugins/README.md), with examples in
[plugins/examples](../plugins/examples).
