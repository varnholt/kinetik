#include "plugins/script_plugin.h"

#include <exception>
#include <fstream>
#include <iterator>
#include <sstream>

#include <nlohmann/json.hpp>

// Lua is compiled as C++ (see cmake/lua.cmake), so its headers are included without extern "C".
#include <lauxlib.h>
#include <lua.h>
#include <lualib.h>

#include "core/project.h"
#include "plugins/plugin_api.h"
#include "plugins/plugin_exporter.h"

namespace
{
// A script that runs longer than this in one call is stopped, so a endless loop cannot hang the
// program. Counted in Lua instructions, checked every `instructionsPerCheck`.
constexpr int64_t instructionBudget = 200'000'000;
constexpr int instructionsPerCheck = 10'000;
// Tables nested deeper than this are not turned into JSON (they are most likely circular).
constexpr int maxJsonDepth = 64;

ScriptPlugin*& pluginSlot(lua_State* lua)
{
   return *static_cast<ScriptPlugin**>(lua_getextraspace(lua));
}

std::string stringField(lua_State* lua, int table, const char* key, const std::string& fallback = {})
{
   lua_getfield(lua, table, key);
   const std::string value = lua_isstring(lua, -1) ? lua_tostring(lua, -1) : fallback;
   lua_pop(lua, 1);
   return value;
}

std::vector<std::string> stringListField(lua_State* lua, int table, const char* key)
{
   std::vector<std::string> list;
   lua_getfield(lua, table, key);
   if (lua_istable(lua, -1))
   {
      const lua_Integer count = luaL_len(lua, -1);
      for (lua_Integer i = 1; i <= count; ++i)
      {
         lua_rawgeti(lua, -1, i);
         if (lua_isstring(lua, -1))
         {
            list.emplace_back(lua_tostring(lua, -1));
         }
         lua_pop(lua, 1);
      }
   }
   lua_pop(lua, 1);
   return list;
}

// Keeps the function `key` of the table at `table` in the registry; LUA_NOREF if there is none.
int functionReference(lua_State* lua, int table, const char* key)
{
   lua_getfield(lua, table, key);
   if (!lua_isfunction(lua, -1))
   {
      lua_pop(lua, 1);
      return LUA_NOREF;
   }
   return luaL_ref(lua, LUA_REGISTRYINDEX);
}

void setNumber(lua_State* lua, const char* key, double value)
{
   lua_pushnumber(lua, value);
   lua_setfield(lua, -2, key);
}

void setInteger(lua_State* lua, const char* key, lua_Integer value)
{
   lua_pushinteger(lua, value);
   lua_setfield(lua, -2, key);
}

void setString(lua_State* lua, const char* key, const std::string& value)
{
   lua_pushstring(lua, value.c_str());
   lua_setfield(lua, -2, key);
}

nlohmann::ordered_json toJson(lua_State* lua, int index, int depth)
{
   index = lua_absindex(lua, index);
   switch (lua_type(lua, index))
   {
      case LUA_TBOOLEAN:
         return lua_toboolean(lua, index) != 0;
      case LUA_TNUMBER:
         return lua_isinteger(lua, index) ? nlohmann::ordered_json(lua_tointeger(lua, index))
                                          : nlohmann::ordered_json(lua_tonumber(lua, index));
      case LUA_TSTRING:
         return lua_tostring(lua, index);
      case LUA_TTABLE:
         break;
      default:
         return nullptr;
   }
   if (depth > maxJsonDepth)
   {
      luaL_error(lua, "to_json: tables nested too deep");
   }
   const lua_Integer length = static_cast<lua_Integer>(lua_rawlen(lua, index));
   if (length > 0)
   {
      auto array = nlohmann::ordered_json::array();
      for (lua_Integer i = 1; i <= length; ++i)
      {
         lua_rawgeti(lua, index, i);
         array.push_back(toJson(lua, -1, depth + 1));
         lua_pop(lua, 1);
      }
      return array;
   }
   auto object = nlohmann::ordered_json::object();
   lua_pushnil(lua);
   while (lua_next(lua, index) != 0)
   {
      lua_pushvalue(lua, -2);  // lua_tostring would turn a number key on the stack into a string
      const char* key = lua_tostring(lua, -1);
      if (key != nullptr)
      {
         object[key] = toJson(lua, -2, depth + 1);
      }
      lua_pop(lua, 2);
   }
   return object;
}

void pushVec2Keys(lua_State* lua, const Keys<Vec2>& keys)
{
   lua_createtable(lua, static_cast<int>(keys.size()), 0);
   for (size_t i = 0; i < keys.size(); ++i)
   {
      lua_createtable(lua, 0, 3);
      setInteger(lua, "frame", keys[i].frame);
      setNumber(lua, "x", keys[i].value.x);
      setNumber(lua, "y", keys[i].value.y);
      lua_rawseti(lua, -2, static_cast<lua_Integer>(i + 1));
   }
}

void pushAnimationSummary(lua_State* lua, const Animation& animation)
{
   lua_createtable(lua, 0, 4);
   setString(lua, "name", animation.name);
   setInteger(lua, "frames", animation.frameCount);
   setNumber(lua, "fps", framesPerSecond(animation.frameMilliseconds));
   setString(lua, "loop", loopModeName(animation.loopMode));
}

// An animation with the keys of its bones, by bone name: rotate, move and scale.
void pushAnimation(lua_State* lua, const Rig& rig, const Animation& animation)
{
   pushAnimationSummary(lua, animation);
   lua_createtable(lua, 0, static_cast<int>(animation.bones.size()));
   for (const auto& [bone, timelines] : animation.bones)
   {
      if ((bone < 0) || (bone >= static_cast<int>(rig.bones.size())))
      {
         continue;
      }
      lua_createtable(lua, 0, 3);
      lua_createtable(lua, static_cast<int>(timelines.rotate.size()), 0);
      for (size_t i = 0; i < timelines.rotate.size(); ++i)
      {
         lua_createtable(lua, 0, 2);
         setInteger(lua, "frame", timelines.rotate[i].frame);
         setNumber(lua, "value", timelines.rotate[i].value);
         lua_rawseti(lua, -2, static_cast<lua_Integer>(i + 1));
      }
      lua_setfield(lua, -2, "rotate");
      pushVec2Keys(lua, timelines.translate);
      lua_setfield(lua, -2, "move");
      pushVec2Keys(lua, timelines.scale);
      lua_setfield(lua, -2, "scale");
      lua_setfield(lua, -2, rig.bones[static_cast<size_t>(bone)].name.c_str());
   }
   lua_setfield(lua, -2, "bones");
}

// A copy of the project for reading: changing it changes nothing in the program.
void pushProject(lua_State* lua, const Project& project)
{
   const Rig& rig = project.spine.rig;
   lua_createtable(lua, 0, 5);
   setString(lua, "file", project.projectFile().string());
   lua_createtable(lua, static_cast<int>(rig.bones.size()), 0);
   for (size_t i = 0; i < rig.bones.size(); ++i)
   {
      const BoneData& bone = rig.bones[i];
      lua_createtable(lua, 0, 8);
      setString(lua, "name", bone.name);
      if (bone.parent >= 0)
      {
         setString(lua, "parent", rig.bones[static_cast<size_t>(bone.parent)].name);
      }
      setNumber(lua, "x", bone.position.x);
      setNumber(lua, "y", bone.position.y);
      setNumber(lua, "rotation", bone.rotation);
      setNumber(lua, "scale_x", bone.scale.x);
      setNumber(lua, "scale_y", bone.scale.y);
      setNumber(lua, "length", bone.length);
      lua_rawseti(lua, -2, static_cast<lua_Integer>(i + 1));
   }
   lua_setfield(lua, -2, "bones");
   lua_createtable(lua, static_cast<int>(rig.slots.size()), 0);
   for (size_t i = 0; i < rig.slots.size(); ++i)
   {
      lua_createtable(lua, 0, 2);
      setString(lua, "name", rig.slots[i].name);
      setString(lua, "bone", rig.bones[static_cast<size_t>(rig.slots[i].bone)].name);
      lua_rawseti(lua, -2, static_cast<lua_Integer>(i + 1));
   }
   lua_setfield(lua, -2, "parts");
   lua_createtable(lua, static_cast<int>(rig.skins.size()), 0);
   for (size_t i = 0; i < rig.skins.size(); ++i)
   {
      lua_pushstring(lua, rig.skins[i].name.c_str());
      lua_rawseti(lua, -2, static_cast<lua_Integer>(i + 1));
   }
   lua_setfield(lua, -2, "skins");
   lua_createtable(lua, static_cast<int>(project.spine.animations.size()), 0);
   for (size_t i = 0; i < project.spine.animations.size(); ++i)
   {
      pushAnimation(lua, rig, project.spine.animations[i]);
      lua_rawseti(lua, -2, static_cast<lua_Integer>(i + 1));
   }
   lua_setfield(lua, -2, "animations");
}
}  // namespace

// The functions of the `app` table and of the tables handed to callbacks. Each one turns C++
// exceptions into Lua errors, so a failure stays inside the script's call.
struct ScriptApi
{
   static ScriptPlugin& plugin(lua_State* lua)
   {
      return *pluginSlot(lua);
   }

   template <int (*Function)(lua_State*)>
   static int guarded(lua_State* lua)
   {
      std::string error;
      try
      {
         return Function(lua);
      }
      catch (const std::exception& exception)
      {
         error = exception.what();
      }
      return luaL_error(lua, "%s", error.c_str());
   }

   static void countInstructions(lua_State* lua, lua_Debug*)
   {
      ScriptPlugin& self = plugin(lua);
      self._instructionsLeft -= instructionsPerCheck;
      if (self._instructionsLeft < 0)
      {
         luaL_error(lua, "the script ran too long and was stopped");
      }
   }

   static Project& project(lua_State* lua)
   {
      ScriptPlugin& self = plugin(lua);
      Project* project = (self._host != nullptr) ? self._host->project() : nullptr;
      if (project == nullptr)
      {
         luaL_error(lua, "no project is open");
      }
      return *project;
   }

   // The project's animation and bone named by the first two arguments, for an edit.
   static std::pair<Animation*, int> editTarget(lua_State* lua)
   {
      if (plugin(lua)._editDepth == 0)
      {
         luaL_error(lua, "changes go inside app.edit(label, function() ... end), so they can be undone");
      }
      Project& document = project(lua);
      const std::string animationName = luaL_checkstring(lua, 1);
      const std::string boneName = luaL_checkstring(lua, 2);
      Animation* animation = nullptr;
      for (Animation& candidate : document.spine.animations)
      {
         if (candidate.name == animationName)
         {
            animation = &candidate;
         }
      }
      if (animation == nullptr)
      {
         luaL_error(lua, "no animation %s", animationName.c_str());
      }
      const int bone = document.spine.rig.findBone(boneName);
      if (bone < 0)
      {
         luaL_error(lua, "no bone %s", boneName.c_str());
      }
      return {animation, bone};
   }

   static int log(lua_State* lua)
   {
      std::string message;
      const int count = lua_gettop(lua);
      for (int i = 1; i <= count; ++i)
      {
         message += (i > 1) ? " " : "";
         message += luaL_tolstring(lua, i, nullptr);
         lua_pop(lua, 1);
      }
      plugin(lua).log(message);
      return 0;
   }

   static int status(lua_State* lua)
   {
      ScriptPlugin& self = plugin(lua);
      const std::string message = luaL_checkstring(lua, 1);
      self.log(message);
      if (self._host != nullptr)
      {
         self._host->showStatus(message);
      }
      return 0;
   }

   static int toJsonText(lua_State* lua)
   {
      luaL_checkany(lua, 1);
      const std::string text = toJson(lua, 1, 0).dump(3);
      lua_pushstring(lua, text.c_str());
      return 1;
   }

   static int projectView(lua_State* lua)
   {
      ScriptPlugin& self = plugin(lua);
      const Project* document = (self._host != nullptr) ? self._host->project() : nullptr;
      if (self._job != nullptr)
      {
         document = &self._job->project();
      }
      if (document == nullptr)
      {
         lua_pushnil(lua);
         return 1;
      }
      pushProject(lua, *document);
      return 1;
   }

   static int selectedAnimation(lua_State* lua)
   {
      ScriptPlugin& self = plugin(lua);
      const std::string name = (self._host != nullptr) ? self._host->selectedAnimation() : std::string();
      if (name.empty())
      {
         lua_pushnil(lua);
      }
      else
      {
         lua_pushstring(lua, name.c_str());
      }
      return 1;
   }

   static int edit(lua_State* lua)
   {
      const std::string label = luaL_checkstring(lua, 1);
      luaL_checktype(lua, 2, LUA_TFUNCTION);
      ScriptPlugin& self = plugin(lua);
      project(lua);
      // The change runs in a protected call inside the editor's undo step, so a failing script
      // never leaves the editor half way; the error is raised again once the step is closed.
      std::string error;
      self._host->edit(
         label,
         [&]
         {
            ++self._editDepth;
            lua_pushvalue(lua, 2);
            if (lua_pcall(lua, 0, 0, 0) != LUA_OK)
            {
               error = lua_tostring(lua, -1);
               lua_pop(lua, 1);
            }
            --self._editDepth;
         }
      );
      if (!error.empty())
      {
         return luaL_error(lua, "%s", error.c_str());
      }
      return 0;
   }

   static int setRotate(lua_State* lua)
   {
      const auto [animation, bone] = editTarget(lua);
      setKey(animation->bones[bone].rotate, static_cast<int>(luaL_checkinteger(lua, 3)), luaL_checknumber(lua, 4));
      return 0;
   }

   static int setMove(lua_State* lua)
   {
      const auto [animation, bone] = editTarget(lua);
      setKey(
         animation->bones[bone].translate,
         static_cast<int>(luaL_checkinteger(lua, 3)),
         Vec2{luaL_checknumber(lua, 4), luaL_checknumber(lua, 5)}
      );
      return 0;
   }

   static int setScale(lua_State* lua)
   {
      const auto [animation, bone] = editTarget(lua);
      setKey(
         animation->bones[bone].scale, static_cast<int>(luaL_checkinteger(lua, 3)), Vec2{luaL_checknumber(lua, 4), luaL_checknumber(lua, 5)}
      );
      return 0;
   }

   static int addAnimation(lua_State* lua)
   {
      if (plugin(lua)._editDepth == 0)
      {
         return luaL_error(lua, "changes go inside app.edit(label, function() ... end), so they can be undone");
      }
      Project& document = project(lua);
      Animation animation;
      animation.name = luaL_checkstring(lua, 1);
      animation.frameCount = static_cast<int>(luaL_optinteger(lua, 2, animation.frameCount));
      if (animation.frameCount < 1)
      {
         return luaL_error(lua, "an animation needs at least one frame");
      }
      for (const Animation& existing : document.spine.animations)
      {
         if (existing.name == animation.name)
         {
            return luaL_error(lua, "there is already an animation %s", animation.name.c_str());
         }
      }
      document.spine.animations.push_back(std::move(animation));
      return 0;
   }

   static int addParts(lua_State* lua)
   {
      ScriptPlugin& self = plugin(lua);
      project(lua);
      luaL_checktype(lua, 1, LUA_TTABLE);
      std::vector<std::filesystem::path> files;
      const lua_Integer count = luaL_len(lua, 1);
      for (lua_Integer i = 1; i <= count; ++i)
      {
         lua_rawgeti(lua, 1, i);
         files.emplace_back(reinterpret_cast<const char8_t*>(luaL_checkstring(lua, -1)));
         lua_pop(lua, 1);
      }
      self._host->addParts(files);
      return 0;
   }

   static int addCommand(lua_State* lua)
   {
      luaL_checktype(lua, 1, LUA_TTABLE);
      ScriptPlugin& self = plugin(lua);
      PluginCommand command;
      command.name = stringField(lua, 1, "name");
      command.shortcut = stringField(lua, 1, "shortcut");
      command.menu = stringField(lua, 1, "menu");
      command.context = stringField(lua, 1, "context", "everywhere");
      const int run = functionReference(lua, 1, "run");
      if (command.name.empty() || (run == LUA_NOREF))
      {
         return luaL_error(lua, "app.add_command needs a name and a run function");
      }
      command.run = [&self, run] { self.callReference(run, [] { return 0; }); };
      self.addCommand(std::move(command));
      return 0;
   }

   static int addImporter(lua_State* lua)
   {
      luaL_checktype(lua, 1, LUA_TTABLE);
      ScriptPlugin& self = plugin(lua);
      PluginImporter importer;
      importer.name = stringField(lua, 1, "name");
      importer.fileKinds = stringListField(lua, 1, "file_kinds");
      const int import = functionReference(lua, 1, "import");
      if (importer.name.empty() || importer.fileKinds.empty() || (import == LUA_NOREF))
      {
         return luaL_error(lua, "app.add_importer needs a name, file_kinds and an import function");
      }
      importer.import = [&self, import](const std::vector<std::filesystem::path>& files)
      {
         self.callReference(
            import,
            [&]
            {
               lua_createtable(self._lua, static_cast<int>(files.size()), 0);
               for (size_t i = 0; i < files.size(); ++i)
               {
                  lua_pushstring(self._lua, reinterpret_cast<const char*>(files[i].u8string().c_str()));
                  lua_rawseti(self._lua, -2, static_cast<lua_Integer>(i + 1));
               }
               return 1;
            }
         );
      };
      self.addImporter(std::move(importer));
      return 0;
   }

   static int addPanel(lua_State* lua)
   {
      luaL_checktype(lua, 1, LUA_TTABLE);
      ScriptPlugin& self = plugin(lua);
      PluginPanel panel;
      panel.title = stringField(lua, 1, "title");
      const int draw = functionReference(lua, 1, "draw");
      if (panel.title.empty() || (draw == LUA_NOREF))
      {
         return luaL_error(lua, "app.add_panel needs a title and a draw function");
      }
      panel.draw = [&self, draw](PanelUi& ui)
      {
         self._ui = &ui;
         self.callReference(
            draw,
            [&]
            {
               lua_getglobal(self._lua, "app");
               lua_getfield(self._lua, -1, "ui");
               lua_remove(self._lua, -2);
               return 1;
            }
         );
         self._ui = nullptr;
      };
      self.addPanel(std::move(panel));
      return 0;
   }

   static OutputStyle styleOf(const std::string& name)
   {
      return (name == "smooth") ? OutputStyle::Smooth : OutputStyle::PixelArt;
   }

   static int addExporter(lua_State* lua)
   {
      luaL_checktype(lua, 1, LUA_TTABLE);
      ScriptPlugin& self = plugin(lua);
      PluginExporterSpec spec;
      spec.id = stringField(lua, 1, "id");
      spec.label = stringField(lua, 1, "label", spec.id);
      spec.fileKinds = stringListField(lua, 1, "file_kinds");
      spec.style = styleOf(stringField(lua, 1, "style"));
      const int exportSkin = functionReference(lua, 1, "export_skin");
      const int exportAnimation = functionReference(lua, 1, "export_animation");
      if ((exportSkin == LUA_NOREF) && (exportAnimation == LUA_NOREF))
      {
         return luaL_error(lua, "app.add_exporter needs export_skin or export_animation");
      }
      if (exportSkin != LUA_NOREF)
      {
         spec.exportSkin = [&self, exportSkin](ExportJob& job) { self.runExport(job, exportSkin, nullptr); };
      }
      if (exportAnimation != LUA_NOREF)
      {
         spec.exportAnimation = [&self, exportAnimation](ExportJob& job, const Animation& animation)
         { self.runExport(job, exportAnimation, &animation); };
      }
      const std::string id = spec.id;
      const std::string error = addPluginExporter(std::move(spec));
      if (!error.empty())
      {
         return luaL_error(lua, "%s", error.c_str());
      }
      self.rememberExporter(id);
      return 0;
   }

   // --- the export job, valid during an export call ---------------------------------------------
   static ExportJob& job(lua_State* lua)
   {
      ExportJob* current = plugin(lua)._job;
      if (current == nullptr)
      {
         luaL_error(lua, "the export is over: use the job only inside export_skin or export_animation");
      }
      return *current;
   }

   static const Animation& jobAnimation(lua_State* lua, int index)
   {
      const Animation* animation = findJobAnimation(job(lua), luaL_checkstring(lua, index));
      if (animation == nullptr)
      {
         luaL_error(lua, "the export has no animation %s", lua_tostring(lua, index));
      }
      return *animation;
   }

   static int jobWriteText(lua_State* lua)
   {
      lua_pushboolean(lua, writeJobText(job(lua), luaL_checkstring(lua, 2), luaL_checkstring(lua, 3)));
      return 1;
   }

   static int jobSprites(lua_State* lua)
   {
      const SpriteFrames& sprites = job(lua).sprites(jobAnimation(lua, 2));
      lua_createtable(lua, static_cast<int>(sprites.frames.size()), 0);
      for (size_t i = 0; i < sprites.frames.size(); ++i)
      {
         lua_createtable(lua, 0, 4);
         setInteger(lua, "width", sprites.frames[i].width);
         setInteger(lua, "height", sprites.frames[i].height);
         setInteger(lua, "duration_ms", (i < sprites.durationsMs.size()) ? sprites.durationsMs[i] : 0);
         setInteger(lua, "source_frame", (i < sprites.sourceFrames.size()) ? sprites.sourceFrames[i] : 0);
         lua_rawseti(lua, -2, static_cast<lua_Integer>(i + 1));
      }
      return 1;
   }

   static int jobWriteSprite(lua_State* lua)
   {
      const Animation& animation = jobAnimation(lua, 2);
      const int index = static_cast<int>(luaL_checkinteger(lua, 3)) - 1;  // Lua counts from 1
      lua_pushboolean(lua, writeJobSprite(job(lua), animation, index, luaL_checkstring(lua, 4)));
      return 1;
   }

   static int jobWriteSheet(lua_State* lua)
   {
      ExportJob& current = job(lua);
      current.writeSheetImageOnce();
      lua_pushstring(lua, current.sheetImageFile().c_str());
      return 1;
   }

   static int jobError(lua_State* lua)
   {
      job(lua).addError(luaL_checkstring(lua, 2));
      return 0;
   }

   static int jobNote(lua_State* lua)
   {
      job(lua).addNote(luaL_checkstring(lua, 2));
      return 0;
   }

   // --- panel widgets, valid while a panel draws ------------------------------------------------
   static PanelUi& ui(lua_State* lua)
   {
      PanelUi* current = plugin(lua)._ui;
      if (current == nullptr)
      {
         luaL_error(lua, "widgets are drawn only inside a panel's draw function");
      }
      return *current;
   }

   static int uiLabel(lua_State* lua)
   {
      ui(lua).label(luaL_tolstring(lua, 1, nullptr));
      return 0;
   }

   static int uiButton(lua_State* lua)
   {
      lua_pushboolean(lua, ui(lua).button(luaL_checkstring(lua, 1)));
      return 1;
   }

   static int uiSlider(lua_State* lua)
   {
      double value = luaL_checknumber(lua, 2);
      ui(lua).slider(luaL_checkstring(lua, 1), value, luaL_optnumber(lua, 3, 0.0), luaL_optnumber(lua, 4, 1.0));
      lua_pushnumber(lua, value);
      return 1;
   }

   static int uiCheckbox(lua_State* lua)
   {
      bool value = lua_toboolean(lua, 2) != 0;
      ui(lua).checkbox(luaL_checkstring(lua, 1), value);
      lua_pushboolean(lua, value);
      return 1;
   }

   static int uiTextField(lua_State* lua)
   {
      std::string text = luaL_optstring(lua, 2, "");
      ui(lua).textField(luaL_checkstring(lua, 1), text);
      lua_pushstring(lua, text.c_str());
      return 1;
   }

   static int uiImage(lua_State* lua)
   {
      ui(lua).image(std::filesystem::path(reinterpret_cast<const char8_t*>(luaL_checkstring(lua, 1))), luaL_optnumber(lua, 2, 0.0));
      return 0;
   }

   static void registerFunctions(lua_State* lua, const luaL_Reg* functions)
   {
      lua_newtable(lua);
      luaL_setfuncs(lua, functions, 0);
   }

   static void install(lua_State* lua)
   {
      static const luaL_Reg appFunctions[] = {
         {"log", guarded<log>},
         {"status", guarded<status>},
         {"to_json", guarded<toJsonText>},
         {"project", guarded<projectView>},
         {"selected_animation", guarded<selectedAnimation>},
         {"edit", guarded<edit>},
         {"set_rotate", guarded<setRotate>},
         {"set_move", guarded<setMove>},
         {"set_scale", guarded<setScale>},
         {"add_animation", guarded<addAnimation>},
         {"add_parts", guarded<addParts>},
         {"add_command", guarded<addCommand>},
         {"add_importer", guarded<addImporter>},
         {"add_panel", guarded<addPanel>},
         {"add_exporter", guarded<addExporter>},
         {nullptr, nullptr}
      };
      static const luaL_Reg uiFunctions[] = {
         {"label", guarded<uiLabel>},
         {"button", guarded<uiButton>},
         {"slider", guarded<uiSlider>},
         {"checkbox", guarded<uiCheckbox>},
         {"text_field", guarded<uiTextField>},
         {"image", guarded<uiImage>},
         {nullptr, nullptr}
      };
      static const luaL_Reg jobFunctions[] = {
         {"write_text", guarded<jobWriteText>},
         {"sprites", guarded<jobSprites>},
         {"write_sprite", guarded<jobWriteSprite>},
         {"write_sheet", guarded<jobWriteSheet>},
         {"error", guarded<jobError>},
         {"note", guarded<jobNote>},
         {nullptr, nullptr}
      };
      registerFunctions(lua, appFunctions);
      lua_pushinteger(lua, PLUGIN_API_VERSION);
      lua_setfield(lua, -2, "api_version");
      registerFunctions(lua, uiFunctions);
      lua_setfield(lua, -2, "ui");
      registerFunctions(lua, jobFunctions);
      lua_setfield(lua, -2, "job");
      lua_setglobal(lua, "app");
      lua_pushcfunction(lua, guarded<log>);
      lua_setglobal(lua, "print");
   }

   // Opens only the libraries that cannot reach files, programs or native code.
   static void openSafeLibraries(lua_State* lua)
   {
      static const luaL_Reg libraries[] = {
         {LUA_GNAME, luaopen_base},
         {LUA_COLIBNAME, luaopen_coroutine},
         {LUA_TABLIBNAME, luaopen_table},
         {LUA_STRLIBNAME, luaopen_string},
         {LUA_MATHLIBNAME, luaopen_math},
         {LUA_UTF8LIBNAME, luaopen_utf8},
      };
      for (const luaL_Reg& library : libraries)
      {
         luaL_requiref(lua, library.name, library.func, 1);
         lua_pop(lua, 1);
      }
      // These read files or compiled chunks, which could crash the program.
      for (const char* unsafe : {"dofile", "loadfile", "load"})
      {
         lua_pushnil(lua);
         lua_setglobal(lua, unsafe);
      }
   }
};

ScriptPlugin::ScriptPlugin(std::filesystem::path file, PluginHost* host) : Plugin(std::move(file)), _host(host)
{
}

ScriptPlugin::~ScriptPlugin()
{
   unload();
}

bool ScriptPlugin::start()
{
   std::ifstream in(file(), std::ios::binary);
   if (!in)
   {
      reportError("Cannot read " + file().string());
      return false;
   }
   const std::string source((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
   _lua = luaL_newstate();
   if (_lua == nullptr)
   {
      reportError("Out of memory");
      return false;
   }
   pluginSlot(_lua) = this;
   ScriptApi::openSafeLibraries(_lua);
   ScriptApi::install(_lua);
   lua_sethook(_lua, ScriptApi::countInstructions, LUA_MASKCOUNT, instructionsPerCheck);
   const std::string chunkName = "@" + file().filename().string();
   if (luaL_loadbufferx(_lua, source.data(), source.size(), chunkName.c_str(), "t") != LUA_OK)
   {
      reportError(lua_tostring(_lua, -1));
      lua_pop(_lua, 1);
      return false;
   }
   return call(0, 0);
}

void ScriptPlugin::stop()
{
   if (_lua != nullptr)
   {
      lua_close(_lua);
      _lua = nullptr;
   }
}

bool ScriptPlugin::call(int argumentCount, int resultCount)
{
   if (_callDepth == 0)
   {
      _instructionsLeft = instructionBudget;
   }
   ++_callDepth;
   int status = LUA_ERRRUN;
   std::string error;
   try
   {
      status = lua_pcall(_lua, argumentCount, resultCount, 0);
      if (status != LUA_OK)
      {
         error = lua_isstring(_lua, -1) ? lua_tostring(_lua, -1) : "the script failed";
         lua_pop(_lua, 1);
      }
   }
   catch (const std::exception& exception)
   {
      error = exception.what();
   }
   --_callDepth;
   if (!error.empty())
   {
      reportError(error);
      log("Error: " + error);
   }
   return status == LUA_OK;
}

bool ScriptPlugin::callReference(int reference, const std::function<int()>& pushArguments)
{
   if (_lua == nullptr)
   {
      return false;
   }
   lua_rawgeti(_lua, LUA_REGISTRYINDEX, reference);
   const int argumentCount = pushArguments();
   return call(argumentCount, 0);
}

void ScriptPlugin::runExport(ExportJob& job, int reference, const Animation* animation)
{
   ExportJob* const outerJob = _job;
   _job = &job;
   const bool isDone = callReference(
      reference,
      [&]
      {
         lua_getglobal(_lua, "app");
         lua_getfield(_lua, -1, "job");
         lua_remove(_lua, -2);
         setString(_lua, "folder", job.folder().string());
         setString(_lua, "skin", job.project().spine.rig.skinName(job.skin()));
         if (animation == nullptr)
         {
            return 1;
         }
         pushAnimationSummary(_lua, *animation);
         return 2;
      }
   );
   _job = outerJob;
   if (!isDone)
   {
      job.addError(name() + ": " + error());
   }
}
