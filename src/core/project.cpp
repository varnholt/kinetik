#include "core/project.h"

#include <algorithm>
#include <cmath>

#include "core/smooth_frames.h"
#include "io/file_bytes.h"
#include "io/file_kinds.h"
#include "io/json_member.h"
#include "io/mix_setup_json.h"
#include "io/sound_file.h"
#include "io/spine_43.h"
#include "io/spine_skeleton_file.h"
#include "io/utf8_path.h"

namespace
{
constexpr const char* projectSuffix = ".kinetik.json";
// Projects saved before the rename to Kinetik; still opened, and saved under their old name.
constexpr const char* legacyProjectSuffix = ".puppet.json";

// Pictures are looked for as their name plus ".png", as Spine games look for them. A "HERO.PNG"
// counts where the file system ignores case (Windows, macOS); on Linux "HERO.png" would be missing.
bool isPictureFoundByName(const std::filesystem::path& file)
{
   std::error_code error;
   return hasFileKind(file, {".png"}) && std::filesystem::exists(std::filesystem::path(file).replace_extension(".png"), error);
}

bool hasSuffix(const std::filesystem::path& path, const std::string& suffix)
{
   const std::string name = path.filename().string();
   return (name.size() > suffix.size()) && (name.compare(name.size() - suffix.size(), suffix.size(), suffix) == 0);
}

bool hasProjectSuffix(const std::filesystem::path& path)
{
   return hasSuffix(path, projectSuffix) || hasSuffix(path, legacyProjectSuffix);
}

// "hero" for "hero.kinetik.json".
std::string projectNameOf(const std::filesystem::path& projectFile)
{
   const std::string file = projectFile.filename().string();
   const std::string suffix = projectSuffix;
   return hasSuffix(projectFile, suffix) ? file.substr(0, file.size() - suffix.size()) : projectFile.stem().string();
}

// A Spine file from elsewhere carries no sprite cell. The default one is sized for small pixel
// characters and would crop a bigger skeleton, so the cell is fitted around every frame of every
// animation instead, with a pixel scale that keeps it about as large as the default cell.
void fitCellToAnimations(Project& project)
{
   std::vector<const Animation*> animations;
   for (const Animation& animation : project.spine.animations)
   {
      animations.push_back(&animation);
   }
   const SmoothFraming framing = frameAnimations(project, animations, defaultSkin, 1.0);
   if ((framing.width <= 1) && (framing.height <= 1))
   {
      return;
   }
   PixelSettings& pixel = project.settings.pixel;
   const CellLayout usual;
   const double fit = std::max(static_cast<double>(framing.width) / usual.width, static_cast<double>(framing.height) / usual.height);
   pixel.scale = std::max(1, static_cast<int>(std::ceil(fit)));
   pixel.shrink.scale = pixel.scale;
   const double scale = pixel.scale;
   // The root sits on a whole sprite pixel, at or right of and below where the framing put it;
   // the cell grows by that shift so the art still fits.
   pixel.cell.origin = {std::ceil(framing.view.tx / scale), std::ceil(framing.view.ty / scale)};
   const double shiftX = (pixel.cell.origin.x * scale) - framing.view.tx;
   const double shiftY = (pixel.cell.origin.y * scale) - framing.view.ty;
   pixel.cell.width = static_cast<int>(std::ceil((framing.width + shiftX) / scale));
   pixel.cell.height = static_cast<int>(std::ceil((framing.height + shiftY) / scale));
}

std::filesystem::file_time_type modificationTime(const std::filesystem::path& path)
{
   std::error_code ignored;
   return std::filesystem::last_write_time(path, ignored);
}

// The link to `file` from `folder`, for a link that was `link` before. Absolute links and links to
// files that are not there stay as they are: a palette that was never made is looked for next to
// the project.
std::string linkFrom(const std::filesystem::path& folder, const std::filesystem::path& file, const std::string& link)
{
   if (link.empty() || std::filesystem::path(link).is_absolute() || !std::filesystem::exists(file))
   {
      return link;
   }
   return std::filesystem::proximate(file, folder).generic_string();
}

// True if `file` exists and holds a picture other than `image`.
bool isOtherImage(const std::filesystem::path& file, const Image& image)
{
   if (!std::filesystem::exists(file))
   {
      return false;
   }
   const auto existing = loadPng(file);
   return !existing || (existing->width != image.width) || (existing->pixels != image.pixels);
}

std::shared_ptr<const Sound> makeSound(std::vector<uint8_t> file)
{
   Sound sound;
   sound.clip = decodeSound(file).value_or(SoundClip{});
   sound.peaks = soundPeaks(sound.clip);
   sound.file = std::move(file);
   return std::make_shared<const Sound>(std::move(sound));
}

double positiveModulo(double value, double modulus)
{
   const double r = std::fmod(value, modulus);
   return (r < 0) ? r + modulus : r;
}
// Calls `visit(key, mesh)` for every mesh of the rig, keyed "<skin>/<slot>/<attachment>".
template <typename RigType, typename Visit>
void forEachKeyedMesh(RigType& rig, Visit&& visit)
{
   const auto keyOf = [&](const std::string& skin, int slot, const std::string& attachment)
   { return skin + "/" + rig.slots[slot].name + "/" + attachment; };
   for (int slot = 0; slot < static_cast<int>(rig.slots.size()); ++slot)
   {
      for (auto& attachment : rig.slots[slot].attachments)
      {
         if (attachment.mesh)
         {
            visit(keyOf(defaultSkinName, slot, attachment.name), *attachment.mesh);
         }
      }
   }
   for (auto& skin : rig.skins)
   {
      for (auto& entry : skin.attachments)
      {
         if (entry.attachment.mesh)
         {
            visit(keyOf(skin.name, entry.slot, entry.attachment.name), *entry.attachment.mesh);
         }
      }
   }
}

// The detail of each mesh that was cut from its picture, for the project file.
std::map<std::string, double> meshDetailsOf(const Rig& rig)
{
   std::map<std::string, double> details;
   forEachKeyedMesh(
      rig,
      [&](const std::string& key, const Mesh& mesh)
      {
         if (mesh.detail)
         {
            details[key] = *mesh.detail;
         }
      }
   );
   return details;
}

// The Spine file has no detail; the project file has it for the meshes cut from their pictures.
void restoreMeshDetails(Rig& rig, const std::map<std::string, double>& details)
{
   forEachKeyedMesh(
      rig,
      [&](const std::string& key, Mesh& mesh)
      {
         if (const auto it = details.find(key); it != details.end())
         {
            mesh.detail = it->second;
         }
      }
   );
}
}  // namespace

std::expected<Project, std::string> Project::open(const std::filesystem::path& path)
{
   Project project;
   std::filesystem::path skeleton;
   if (hasProjectSuffix(path))
   {
      const auto settings = loadProjectSettings(path);
      if (!settings)
      {
         return std::unexpected("Cannot read project file " + path.string());
      }
      project.settings = *settings;
      project._projectFile = std::filesystem::absolute(path);
      skeleton = project.resolve(settings->skeleton);
   }
   else
   {
      skeleton = std::filesystem::absolute(path);
      const std::string stem = path.stem().string();
      const std::filesystem::path legacyProjectFile = skeleton.parent_path() / (stem + legacyProjectSuffix);
      project._projectFile = skeleton.parent_path() / (stem + projectSuffix);
      if (std::filesystem::exists(project._projectFile))
      {
         return open(project._projectFile);
      }
      if (std::filesystem::exists(legacyProjectFile))
      {
         return open(legacyProjectFile);
      }
      project.settings.skeleton = skeleton.filename().string();
      project.settings.exports.sheetName = stem;
   }

   SpineLoadResult loaded = loadSpineSkeleton(skeleton, project.settings.timings);
   if (!loaded.ok)
   {
      return std::unexpected(loaded.error);
   }
   project.spine = std::move(loaded.document);
   restoreMeshDetails(project.spine.rig, project.settings.meshDetails);
   project.loadMissingImages();
   project.loadMissingSounds();
   project.loadPalette();
   project.readPoses();
   project.mixSetups = mixSetupsFromJson(project.settings.mixes, project.spine.animations);
   if (!hasProjectSuffix(path))
   {
      fitCellToAnimations(project);
      // A skeleton from Spine 4.3 is for a game on that runtime.
      if (const std::string version = memberOrEmptyObject(project.spine.original, "skeleton").value("spine", "");
          keepsConstraintsInOneList(version))
      {
         project.settings.exports.spineVersion = firstSingleListVersion;
      }
   }
   return project;
}

Project Project::create(const std::filesystem::path& projectFile, const std::string& skeletonName)
{
   Project project;
   project._projectFile = std::filesystem::absolute(projectFile);
   const std::string name = projectNameOf(project._projectFile);
   const std::string imagesFolder = name + "_images";
   project.settings.skeleton = skeletonName;
   project.settings.exports.sheetName = name;
   // A new character is not pixel art until the artist asks for it: it exports smooth frames.
   ExportSettings& exports = project.settings.exports;
   exports.engineSpriteset = false;
   exports.asepriteSheet = false;
   exports.gifs = false;
   exports.pngSequences = true;
   project.spine.imagesFolder = project._projectFile.parent_path() / imagesFolder;
   const std::string soundsFolder = name + "_sounds";
   project.spine.soundsFolder = project._projectFile.parent_path() / soundsFolder;
   project.spine.original = OrderedJson{
      {"skeleton", {{"images", "./" + imagesFolder + "/"}, {"audio", "./" + soundsFolder + "/"}}}, {"bones", OrderedJson::array()}
   };
   return project;
}

void Project::moveTo(const std::filesystem::path& projectFile, const std::string& skeletonName)
{
   const Project placed = create(projectFile, skeletonName);
   const std::filesystem::path layerSourceFile = resolve(settings.layerSource.file);
   const std::filesystem::path paletteFile = resolve(settings.pixel.palette);
   const std::filesystem::path referenceSheet = resolve(settings.reference.sheet);
   const std::filesystem::path referenceAnimations = resolve(settings.reference.animations);
   _projectFile = placed._projectFile;
   const std::filesystem::path folder = _projectFile.parent_path();
   settings.layerSource.file = linkFrom(folder, layerSourceFile, settings.layerSource.file);
   settings.pixel.palette = linkFrom(folder, paletteFile, settings.pixel.palette);
   settings.reference.sheet = linkFrom(folder, referenceSheet, settings.reference.sheet);
   settings.reference.animations = linkFrom(folder, referenceAnimations, settings.reference.animations);
   settings.skeleton = placed.settings.skeleton;
   settings.exports.sheetName = placed.settings.exports.sheetName;
   spine.imagesFolder = placed.spine.imagesFolder;
   spine.original["skeleton"]["images"] = placed.spine.original["skeleton"]["images"];
   for (const auto& [name, image] : _images)
   {
      _unsavedImages.insert(name);
   }
   spine.soundsFolder = placed.spine.soundsFolder;
   spine.original["skeleton"]["audio"] = placed.spine.original["skeleton"]["audio"];
   for (const auto& [name, sound] : _sounds)
   {
      _unsavedSounds.insert(name);
   }
}

void Project::relocate(const std::filesystem::path& projectFile)
{
   const std::filesystem::path imagesInFolder = std::filesystem::relative(spine.imagesFolder, _projectFile.parent_path());
   const std::filesystem::path soundsInFolder = std::filesystem::relative(spine.soundsFolder, _projectFile.parent_path());
   _projectFile = std::filesystem::absolute(projectFile);
   spine.imagesFolder = (_projectFile.parent_path() / imagesInFolder).lexically_normal();
   spine.soundsFolder = (_projectFile.parent_path() / soundsInFolder).lexically_normal();
   _fileTimes.clear();
   for (const auto& [name, image] : _images)
   {
      const std::filesystem::path file = spine.imagesFolder / (name + ".png");
      _fileTimes[file.string()] = modificationTime(file);
   }
   const std::filesystem::path paletteFile = resolve(settings.pixel.palette);
   _fileTimes[paletteFile.string()] = modificationTime(paletteFile);
}

std::filesystem::path Project::skeletonFile() const
{
   return resolve(settings.skeleton);
}

std::filesystem::path Project::resolve(const std::string& relative) const
{
   if (relative.empty())
   {
      return {};
   }
   const std::filesystem::path p(relative);
   return p.is_absolute() ? p : (_projectFile.parent_path() / p).lexically_normal();
}

bool Project::save()
{
   storeTimings();
   ProjectSettings written = settings;
   written.meshDetails = meshDetailsOf(spine.rig);
   written.poses = writePoses();
   written.mixes = mixSetupsToJson(mixSetups, spine.animations);
   _saveError.clear();
   if (!saveChangedImages() || !saveChangedSounds() || !saveSpineSkeleton(spine, skeletonFile(), _saveError) ||
       !saveProjectSettings(written, _projectFile))
   {
      return false;
   }
   for (const std::string& name : _unsavedImages)
   {
      const std::filesystem::path file = spine.imagesFolder / (name + ".png");
      _fileTimes[file.string()] = modificationTime(file);
   }
   _unsavedImages.clear();
   return true;
}

const std::string& Project::saveError() const
{
   return _saveError;
}

bool Project::saveChangedImages() const
{
   if (_unsavedImages.empty())
   {
      return true;
   }
   for (const std::string& name : _unsavedImages)
   {
      const auto it = _images.find(name);
      if (it == _images.end())
      {
         continue;
      }
      // an image name may hold folders ("arms/left"), as Spine attachment paths do
      const std::filesystem::path file = spine.imagesFolder / (name + ".png");
      std::error_code error;
      std::filesystem::create_directories(file.parent_path(), error);
      if (!savePng(*it->second, file))
      {
         return false;
      }
   }
   return true;
}

// Writes the sounds events use. One that was picked and dropped again waits: undo may bring it back.
bool Project::saveChangedSounds()
{
   for (const EventData& event : spine.rig.events)
   {
      const std::string& name = event.audio;
      if (!_unsavedSounds.contains(name))
      {
         continue;
      }
      const std::filesystem::path relative = utf8Path(name);
      const auto it = _sounds.find(name);
      // A file named by its full path, as a Spine file may do, stays where it is.
      if ((it == _sounds.end()) || relative.is_absolute())
      {
         continue;
      }
      if (!writeFileBytes(spine.soundsFolder / relative, it->second->file))
      {
         return false;
      }
      _unsavedSounds.erase(name);
   }
   return true;
}

void Project::storeTimings()
{
   settings.timings.clear();
   for (const Animation& a : spine.animations)
   {
      AnimationTiming t;
      t.frameMilliseconds = a.frameMilliseconds;
      t.frameCount = a.frameCount;
      t.loopMode = a.loopMode;
      t.facesRight = a.facesRight;
      t.cell = a.cell;
      settings.timings[a.name] = t;
   }
}

const Image* Project::image(const std::string& name) const
{
   const auto it = _images.find(name);
   return (it == _images.end()) ? nullptr : it->second.get();
}

void Project::setImage(const std::string& name, Image image)
{
   _images[name] = std::make_shared<const Image>(std::move(image));
   _unsavedImages.insert(name);
}

void Project::restoreImages(PartImages images)
{
   for (const auto& [name, image] : images)
   {
      const auto current = _images.find(name);
      if ((current == _images.end()) || (current->second != image))
      {
         _unsavedImages.insert(name);
      }
   }
   _images = std::move(images);
}

std::string Project::addImage(const std::string& name, Image image)
{
   auto isTakenByOther = [this, &image](const std::string& candidate)
   {
      const auto loaded = _images.find(candidate);
      if (loaded != _images.end())
      {
         return (loaded->second->width != image.width) || (loaded->second->pixels != image.pixels);
      }
      return isOtherImage(spine.imagesFolder / (candidate + ".png"), image);
   };
   std::string unique = name;
   for (int number = 2; isTakenByOther(unique); ++number)
   {
      unique = name + "_" + std::to_string(number);
   }
   setImage(unique, std::move(image));
   return unique;
}

void Project::loadMissingImages()
{
   for (const std::string& name : spine.rig.imageNames())
   {
      if (_images.contains(name))
      {
         continue;
      }
      const std::filesystem::path file = spine.imagesFolder / (name + ".png");
      if (auto image = loadPng(file))
      {
         _images[name] = std::make_shared<const Image>(std::move(*image));
         _fileTimes[file.string()] = modificationTime(file);
      }
   }
}

const Sound* Project::sound(const std::string& name) const
{
   const auto it = _sounds.find(name);
   return (it == _sounds.end()) ? nullptr : it->second.get();
}

const SoundClip* Project::soundClip(const std::string& name) const
{
   const Sound* found = sound(name);
   return ((found == nullptr) || found->clip.samples.empty()) ? nullptr : &found->clip;
}

// Whether another sound than `file` is called `name`, in the project or on the disk.
bool Project::isSoundNameTaken(const std::string& name, const std::vector<uint8_t>& file) const
{
   if (const Sound* loaded = sound(name))
   {
      return loaded->file != file;
   }
   const auto onDisk = readFileBytes(spine.soundsFolder / utf8Path(name));
   return onDisk && (*onDisk != file);
}

std::expected<std::string, std::string> Project::addSound(const std::string& name, std::vector<uint8_t> file)
{
   const auto sound = makeSound(std::move(file));
   if (sound->clip.samples.empty())
   {
      return std::unexpected(name + " is not a WAV, OGG or MP3 sound");
   }
   // A skeleton from elsewhere may have no sounds folder; its first sound makes one.
   const bool hasSounds = std::ranges::any_of(spine.rig.events, [](const EventData& event) { return !event.audio.empty(); });
   OrderedJson& skeleton = spine.original["skeleton"];
   if (!hasSounds && skeleton.value("audio", "").empty())
   {
      const std::string folder = projectNameOf(_projectFile) + "_sounds";
      skeleton["audio"] = "./" + folder + "/";
      spine.soundsFolder = _projectFile.parent_path() / utf8Path(folder);
   }
   const size_t dot = std::min(name.rfind('.'), name.size());
   std::string unique = name;
   for (int number = 2; isSoundNameTaken(unique, sound->file); ++number)
   {
      unique = name.substr(0, dot) + "_" + std::to_string(number) + name.substr(dot);
   }
   _sounds[unique] = sound;
   _unsavedSounds.insert(unique);
   return unique;
}

void Project::adoptSounds(const Project& source, std::vector<EventData>& events)
{
   for (EventData& event : events)
   {
      const Sound* sound = event.audio.empty() ? nullptr : source.sound(event.audio);
      if (sound == nullptr)
      {
         continue;
      }
      if (const auto name = addSound(event.audio, sound->file))
      {
         event.audio = *name;
      }
   }
}

void Project::loadMissingSounds()
{
   for (const EventData& event : spine.rig.events)
   {
      if (event.audio.empty() || _sounds.contains(event.audio))
      {
         continue;
      }
      if (auto file = readFileBytes(spine.soundsFolder / utf8Path(event.audio)))
      {
         _sounds[event.audio] = makeSound(std::move(*file));
      }
   }
}

std::vector<std::string> Project::imagesInFolder() const
{
   std::vector<std::string> names;
   std::error_code error;
   for (auto it = std::filesystem::recursive_directory_iterator(spine.imagesFolder, error);
        !error && (it != std::filesystem::recursive_directory_iterator());
        it.increment(error))
   {
      if (it->is_regular_file() && isPictureFoundByName(it->path()))
      {
         names.push_back(std::filesystem::relative(it->path(), spine.imagesFolder).replace_extension().generic_string());
      }
   }
   std::ranges::sort(names);
   return names;
}

void Project::loadPalette()
{
   const std::filesystem::path file = resolve(settings.pixel.palette);
   if (auto loaded = loadPaletteJson(file))
   {
      palette = std::move(*loaded);
      _fileTimes[file.string()] = modificationTime(file);
      return;
   }
   // Without a palette file, use the colours of the parts themselves.
   Image all;
   for (const auto& [name, image] : _images)
   {
      all.pixels.insert(all.pixels.end(), image->pixels.begin(), image->pixels.end());
   }
   all.width = static_cast<int>(all.pixels.size());
   all.height = all.width > 0 ? 1 : 0;
   constexpr int maxAutoColors = 64;
   palette = paletteFromImage(all, maxAutoColors);
}

bool Project::reloadChangedFiles()
{
   bool changed = false;
   for (auto& [file, time] : _fileTimes)
   {
      const auto now = modificationTime(file);
      if (now != time)
      {
         time = now;
         changed = true;
      }
   }
   if (changed)
   {
      std::erase_if(_images, [this](const auto& entry) { return !_unsavedImages.contains(entry.first); });
      loadMissingImages();
      loadPalette();
   }
   return changed;
}

CellLayout Project::cellOf(const Animation* animation) const
{
   return ((animation != nullptr) && animation->cell) ? *animation->cell : settings.pixel.cell;
}

int Project::markerSlot() const
{
   return spine.rig.findSlot(settings.pixel.markerSlot);
}

// The pixel grid offset that puts the marker attachment's top-left corner on a block corner.
Vec2 Project::gridPhase() const
{
   if (settings.pixel.gridPhase)
   {
      return *settings.pixel.gridPhase;
   }
   const int slot = markerSlot();
   if ((slot < 0) || !spine.rig.slots[slot].setupAttachment)
   {
      return {};
   }
   const RegionAttachment* marker = spine.rig.findAttachment(slot, *spine.rig.slots[slot].setupAttachment);
   if (marker == nullptr)
   {
      return {};
   }
   const WorldPose world = solveWorld(spine.rig, setupPose(spine.rig));
   const Affine local = Affine::fromTransform(marker->position, marker->rotation, marker->scale);
   const Vec2 topLeft = (world.bones[spine.rig.slots[slot].bone] * local).apply({-marker->width / 2.0, marker->height / 2.0});
   const double s = settings.pixel.scale;
   return {positiveModulo(-std::round(topLeft.x), s), positiveModulo(std::round(topLeft.y), s)};
}

Affine Project::canvasView(const CellLayout& cell) const
{
   const double s = settings.pixel.scale;
   const Vec2 phase = gridPhase();
   // The root sits in sprite pixel `origin` (rounded down), shifted by the grid phase.
   Affine view;
   view.d = -1;
   view.tx = std::floor(cell.origin.x) * s + phase.x;
   view.ty = std::floor(cell.origin.y) * s + phase.y;
   return view;
}

void Project::readPoses()
{
   const Rig& rig = spine.rig;
   for (const auto& p : settings.poses)
   {
      SavedPose saved;
      saved.name = p.value("name", "pose");
      saved.pose = setupPose(rig);
      for (const auto& [boneName, b] : memberOrEmptyObject(p, "bones").items())
      {
         const int bone = rig.findBone(boneName);
         if (bone < 0)
         {
            continue;
         }
         saved.pose.bones[bone].position = {b.value("x", 0.0), b.value("y", 0.0)};
         saved.pose.bones[bone].rotation = b.value("rotation", 0.0);
         saved.pose.bones[bone].scale = {b.value("scaleX", 1.0), b.value("scaleY", 1.0)};
      }
      for (const auto& [slotName, a] : memberOrEmptyObject(p, "attachments").items())
      {
         const int slot = rig.findSlot(slotName);
         if (slot >= 0)
         {
            saved.pose.attachments[slot] = a.is_string() ? AttachmentName(a.get<std::string>()) : AttachmentName();
         }
      }
      for (const auto& [ikName, v] : memberOrEmptyObject(p, "ik").items())
      {
         const int constraint = rig.findIkConstraint(ikName);
         if (constraint >= 0)
         {
            IkValue& value = saved.pose.ik[constraint];
            value.mix = v.value("mix", value.mix);
            value.softness = v.value("softness", value.softness);
            value.bendPositive = v.value("bendPositive", value.bendPositive);
            value.compress = v.value("compress", value.compress);
            value.stretch = v.value("stretch", value.stretch);
         }
      }
      poses.push_back(saved);
   }
}

nlohmann::ordered_json Project::writePoses() const
{
   using Json = nlohmann::ordered_json;
   const Rig& rig = spine.rig;
   Json out = Json::array();
   for (const SavedPose& saved : poses)
   {
      Json bones = Json::object();
      for (size_t i = 0; i < rig.bones.size(); ++i)
      {
         const BoneLocal& b = saved.pose.bones[i];
         bones[rig.bones[i].name] =
            Json{{"x", b.position.x}, {"y", b.position.y}, {"rotation", b.rotation}, {"scaleX", b.scale.x}, {"scaleY", b.scale.y}};
      }
      Json attachments = Json::object();
      for (size_t i = 0; i < rig.slots.size(); ++i)
      {
         attachments[rig.slots[i].name] = saved.pose.attachments[i] ? Json(*saved.pose.attachments[i]) : Json(nullptr);
      }
      Json ik = Json::object();
      for (size_t i = 0; i < rig.ikConstraints.size(); ++i)
      {
         const IkValue& value = saved.pose.ik[i];
         ik[rig.ikConstraints[i].name] = Json{
            {"mix", value.mix},
            {"softness", value.softness},
            {"bendPositive", value.bendPositive},
            {"compress", value.compress},
            {"stretch", value.stretch}
         };
      }
      out.push_back(Json{{"name", saved.name}, {"bones", bones}, {"attachments", attachments}, {"ik", ik}});
   }
   return out;
}
