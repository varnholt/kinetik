#include "editor/editor_plugins.h"

#include <algorithm>
#include <cctype>

#include "editor/editor.h"
#include "editor/scripted_panel.h"

namespace
{
constexpr int functionKeyCount = 12;

CommandContext contextOf(const std::string& name)
{
   if (name == "rig")
   {
      return CommandContext::RigMode;
   }
   return (name == "animating") ? CommandContext::Animating : CommandContext::Everywhere;
}

std::string lowerCase(std::string text)
{
   std::ranges::transform(text, text.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
   return text;
}

ImGuiKeyChord keyOf(const std::string& name)
{
   if (name.size() == 1)
   {
      const char c = static_cast<char>(std::toupper(static_cast<unsigned char>(name[0])));
      if ((c >= 'A') && (c <= 'Z'))
      {
         return ImGuiKey_A + (c - 'A');
      }
      if ((c >= '0') && (c <= '9'))
      {
         return ImGuiKey_0 + (c - '0');
      }
   }
   for (int i = 1; i <= functionKeyCount; ++i)
   {
      if (lowerCase(name) == ("f" + std::to_string(i)))
      {
         return ImGuiKey_F1 + (i - 1);
      }
   }
   return 0;
}
}  // namespace

ImGuiKeyChord parseShortcut(const std::string& shortcut)
{
   ImGuiKeyChord chord = 0;
   ImGuiKeyChord key = 0;
   size_t start = 0;
   while (start < shortcut.size())
   {
      const size_t plus = std::min(shortcut.find('+', start), shortcut.size());
      const std::string part = lowerCase(shortcut.substr(start, plus - start));
      start = plus + 1;
      if (part == "ctrl")
      {
         chord |= ImGuiMod_Ctrl;
      }
      else if (part == "shift")
      {
         chord |= ImGuiMod_Shift;
      }
      else if (part == "alt")
      {
         chord |= ImGuiMod_Alt;
      }
      else if ((key == 0) && (keyOf(part) != 0))
      {
         key = keyOf(part);
      }
      else
      {
         return 0;
      }
   }
   return (key == 0) ? 0 : (chord | key);
}

EditorPlugins::EditorPlugins(Editor& editor) : _editor(editor), _manager(this)
{
}

EditorPlugins::~EditorPlugins() = default;

std::vector<std::filesystem::path> EditorPlugins::defaultFolders() const
{
   std::vector<std::filesystem::path> folders;
   const std::filesystem::path user = PluginManager::userFolder();
   if (!user.empty())
   {
      folders.push_back(user);
   }
   if (_editor.hasProject())
   {
      folders.push_back(_editor.project().projectFile().parent_path() / "plugins");
   }
   return folders;
}

void EditorPlugins::load(const std::vector<std::filesystem::path>& folders)
{
   _manager.setDisabledNames(_editor.userSettings().disabledPlugins);
   _manager.loadFolders(folders);
   offerContributions();
}

void EditorPlugins::reload()
{
   _manager.setDisabledNames(_editor.userSettings().disabledPlugins);
   _manager.reload();
   offerContributions();
}

void EditorPlugins::setEnabled(Plugin& plugin, bool isEnabled)
{
   _manager.setEnabled(plugin, isEnabled);
   std::set<std::string>& disabled = _editor.userSettings().disabledPlugins;
   if (isEnabled)
   {
      disabled.erase(plugin.name());
   }
   else
   {
      disabled.insert(plugin.name());
   }
   _editor.saveUserSettings();
   offerContributions();
}

void EditorPlugins::followProject()
{
   const std::filesystem::path projectFile = _editor.hasProject() ? _editor.project().projectFile() : std::filesystem::path();
   if (projectFile != _projectFile)
   {
      _projectFile = projectFile;
      load(defaultFolders());
   }
}

Plugin* EditorPlugins::ownerOf(const std::string& kind, const std::string& name) const
{
   for (const auto& plugin : _manager.plugins())
   {
      const bool offers =
         ((kind == "command") && std::ranges::any_of(plugin->commands(), [&](const auto& c) { return c.name == name; })) ||
         ((kind == "importer") && std::ranges::any_of(plugin->importers(), [&](const auto& i) { return i.name == name; })) ||
         ((kind == "panel") && std::ranges::any_of(plugin->panels(), [&](const auto& p) { return p.title == name; }));
      if (plugin->isLoaded() && offers)
      {
         return plugin.get();
      }
   }
   return nullptr;
}

const PluginCommand* EditorPlugins::findCommand(const std::string& name) const
{
   const Plugin* plugin = ownerOf("command", name);
   if (plugin == nullptr)
   {
      return nullptr;
   }
   return &*std::ranges::find_if(plugin->commands(), [&](const auto& c) { return c.name == name; });
}

const PluginImporter* EditorPlugins::findImporter(const std::string& name) const
{
   const Plugin* plugin = ownerOf("importer", name);
   if (plugin == nullptr)
   {
      return nullptr;
   }
   return &*std::ranges::find_if(plugin->importers(), [&](const auto& i) { return i.name == name; });
}

const PluginPanel* EditorPlugins::findPanel(const std::string& title) const
{
   const Plugin* plugin = ownerOf("panel", title);
   if (plugin == nullptr)
   {
      return nullptr;
   }
   return &*std::ranges::find_if(plugin->panels(), [&](const auto& p) { return p.title == title; });
}

void EditorPlugins::runReportingErrors(const std::string& kind, const std::string& name, const std::function<void()>& run)
{
   Plugin* plugin = ownerOf(kind, name);
   if (plugin == nullptr)
   {
      return;
   }
   const size_t errorsBefore = plugin->errorCount();
   run();
   if (plugin->errorCount() > errorsBefore)
   {
      _editor.showError(plugin->name() + ": " + plugin->error());
   }
}

void EditorPlugins::runCommand(const std::string& name)
{
   const PluginCommand* command = findCommand(name);
   if (command == nullptr)
   {
      return;
   }
   // A copy: the script may register more commands while it runs, which moves the list.
   const std::function<void()> run = command->run;
   runReportingErrors("command", name, run);
}

void EditorPlugins::runImporter(const std::string& name, const std::vector<std::filesystem::path>& files)
{
   const PluginImporter* importer = findImporter(name);
   if (importer == nullptr)
   {
      showStatus(name + " is not available: its plugin is disabled");
      return;
   }
   const auto import = importer->import;
   runReportingErrors("importer", name, [&] { import(files); });
}

void EditorPlugins::drawPanel(const std::string& title, PanelUi& ui)
{
   const PluginPanel* panel = findPanel(title);
   if (panel != nullptr)
   {
      const auto draw = panel->draw;
      runReportingErrors("panel", title, [&] { draw(ui); });
   }
}

Project* EditorPlugins::project()
{
   return _editor.hasProject() ? &_editor.project() : nullptr;
}

std::string EditorPlugins::selectedAnimation()
{
   const Animation* animation = _editor.hasProject() ? _editor.animation() : nullptr;
   return (animation != nullptr) ? animation->name : std::string();
}

void EditorPlugins::edit(const std::string& label, const std::function<void()>& change)
{
   _editor.edit(label, change);
}

void EditorPlugins::addParts(const std::vector<std::filesystem::path>& files)
{
   _editor.addParts(files, _editor.stageMiddle());
}

void EditorPlugins::showStatus(const std::string& message)
{
   _editor.showStatus(message);
}

void EditorPlugins::offerContributions()
{
   for (const auto& plugin : _manager.plugins())
   {
      for (const PluginCommand& command : plugin->commands())
      {
         offerCommand(*plugin, command);
      }
      for (const PluginImporter& importer : plugin->importers())
      {
         offerImporter(importer);
      }
      for (const PluginPanel& panel : plugin->panels())
      {
         offerPanel(panel);
      }
   }
}

void EditorPlugins::offerCommand(Plugin& plugin, const PluginCommand& command)
{
   if (_offeredCommands.contains(command.name))
   {
      return;
   }
   if (_editor.findCommand(command.name) != nullptr)
   {
      plugin.log("The command " + command.name + " exists already; pick another name");
      return;
   }
   const CommandContext context = contextOf(command.context);
   ImGuiKeyChord chord = parseShortcut(command.shortcut);
   if (!command.shortcut.empty() && (chord == 0))
   {
      plugin.log("Cannot read the shortcut " + command.shortcut + " of " + command.name);
   }
   const bool isTaken = std::ranges::any_of(
      _editor.commands(), [&](const Command& other) { return other.hasShortcut(chord) && canOverlap(other.context, context); }
   );
   if ((chord != 0) && isTaken)
   {
      plugin.log("The shortcut " + command.shortcut + " of " + command.name + " is taken; the command has none");
      chord = 0;
   }
   const std::string name = command.name;
   _editor.addCommand(
      name,
      (chord != 0) ? command.shortcut : std::string(),
      chord,
      [this, name] { runCommand(name); },
      [this, name] { return findCommand(name) != nullptr; },
      context
   );
   if (!command.menu.empty())
   {
      _editor.mainMenu().addItem(command.menu, name);
   }
   _offeredCommands.insert(name);
}

void EditorPlugins::offerImporter(const PluginImporter& importer)
{
   if (_offeredImporters.contains(importer.name))
   {
      return;
   }
   Importer entry;
   entry.name = importer.name;
   for (const std::string& kind : importer.fileKinds)
   {
      entry.fileKinds.push_back(lowerCase(kind));
   }
   entry.needsProject = true;
   const std::string name = importer.name;
   entry.import = [this, name](Editor&, const std::vector<std::filesystem::path>& files) { runImporter(name, files); };
   entry.isAvailable = [this, name] { return findImporter(name) != nullptr; };
   _editor.importers().add(std::move(entry));
   _offeredImporters.insert(name);
}

void EditorPlugins::offerPanel(const PluginPanel& panel)
{
   if (_offeredPanels.contains(panel.title))
   {
      return;
   }
   _editor.addPanel(std::make_unique<ScriptedPanel>(panel.title));
   _offeredPanels.insert(panel.title);
}
