#pragma once

#include <filesystem>
#include <functional>
#include <string>
#include <vector>

class Project;

// The few widgets a plugin panel can draw. The editor draws them with its own look; tests use
// their own stand-in.
class PanelUi
{
public:
   virtual ~PanelUi() = default;

   virtual void label(const std::string& text) = 0;
   // True when clicked.
   virtual bool button(const std::string& text) = 0;
   // True when changed.
   virtual bool slider(const std::string& label, double& value, double min, double max) = 0;
   virtual bool checkbox(const std::string& label, bool& value) = 0;
   virtual bool textField(const std::string& label, std::string& text) = 0;
   // A PNG file, `width` pixels wide (0: its own width).
   virtual void image(const std::filesystem::path& file, double width) = 0;
};

// The program the plugins run in: the editor, or none on the command line.
class PluginHost
{
public:
   virtual ~PluginHost() = default;

   // The open project, or null.
   virtual Project* project() = 0;
   // The animation picked in the editor; empty for none.
   virtual std::string selectedAnimation() = 0;
   // Runs `change` as one undoable step named `label`.
   virtual void edit(const std::string& label, const std::function<void()>& change) = 0;
   // Adds PNG files as parts of the open project.
   virtual void addParts(const std::vector<std::filesystem::path>& files) = 0;
   virtual void showStatus(const std::string& message) = 0;
};

// A command a plugin adds to the palette, and maybe to a menu and a shortcut.
struct PluginCommand
{
   std::string name;
   std::string shortcut;  // like "Ctrl+Shift+M"; empty: none
   std::string menu;      // the menu it is listed in; empty: the palette only
   std::string context;   // "everywhere", "rig" or "animating"
   std::function<void()> run;
};

// A kind of file a plugin reads.
struct PluginImporter
{
   std::string name;
   std::vector<std::string> fileKinds;  // lower case, with the dot: ".csv"
   std::function<void(const std::vector<std::filesystem::path>& files)> import;
};

// A small window a plugin draws with the widgets of PanelUi.
struct PluginPanel
{
   std::string title;
   std::function<void(PanelUi& ui)> draw;
};

// A script or compiled add-on found in a plugin folder, and what it contributes while enabled.
// Export formats go straight into the exporter registry; the rest is offered to the editor.
class Plugin
{
public:
   explicit Plugin(std::filesystem::path file) : _file(std::move(file))
   {
   }

   virtual ~Plugin() = default;

   const std::filesystem::path& file() const
   {
      return _file;
   }

   std::string name() const
   {
      return _file.stem().string();
   }

   virtual bool isScript() const = 0;

   bool isLoaded() const
   {
      return _isLoaded;
   }

   // Why it could not load or what went wrong last; empty when all is well.
   const std::string& error() const
   {
      return _error;
   }

   // How many errors it reported since it was found, so a caller can tell a new one.
   size_t errorCount() const
   {
      return _errorCount;
   }

   // What it logged, newest last.
   const std::vector<std::string>& messages() const
   {
      return _messages;
   }

   const std::vector<PluginCommand>& commands() const
   {
      return _commands;
   }

   const std::vector<PluginImporter>& importers() const
   {
      return _importers;
   }

   const std::vector<PluginPanel>& panels() const
   {
      return _panels;
   }

   const std::vector<std::string>& exporterIds() const
   {
      return _exporterIds;
   }

   // Runs the plugin's file and keeps what it registers; false and an error when that fails.
   bool load();
   // Takes back everything it registered.
   void unload();

   void log(const std::string& message);
   void reportError(const std::string& error);

protected:
   // Starts the plugin; it registers its contributions through the add functions.
   virtual bool start() = 0;
   // Frees what start took, also after a start that failed half way.
   virtual void stop() = 0;

   void addCommand(PluginCommand command);
   void addImporter(PluginImporter importer);
   void addPanel(PluginPanel panel);
   // Remembers an export format added to the registry, so unload can remove it.
   void rememberExporter(const std::string& id);

private:
   std::filesystem::path _file;
   bool _isLoaded = false;
   std::string _error;
   size_t _errorCount = 0;
   std::vector<std::string> _messages;
   std::vector<PluginCommand> _commands;
   std::vector<PluginImporter> _importers;
   std::vector<PluginPanel> _panels;
   std::vector<std::string> _exporterIds;
};
