#pragma once

#include <string>
#include <vector>

#include "exporters/exporter.h"
#include "io/spine_json.h"

// What a game's Spine runtime loads: the skeleton as Spine JSON, and the part images packed
// into texture pages with Spine's .atlas file. Named after the skeleton: `<name>.json`,
// `<name>.atlas`, `<name>.png` (more pages: `<name>_2.png`, ...).
class SpineRuntimeExporter : public Exporter
{
public:
   std::string_view id() const override;
   std::string_view label() const override;
   std::vector<std::string_view> fileKinds() const override;
   OutputStyle style() const override;
   bool isChosen(const ExportSettings& settings) const override;
   void setChosen(ExportSettings& settings, bool isChosen) const override;
   void exportSkin(ExportJob& job) const override;
};

// The skeleton's name in a game: the skeleton file's name, or "skeleton".
std::string runtimeSkeletonName(const Project& project);

// The image file of atlas page `page` (from 0): `<name>.png`, `<name>_2.png`, ...
std::string atlasPageFileName(const std::string& name, size_t page);

// The Spine runtime versions the export can be loaded with, newest first.
const std::vector<std::string>& runtimeSpineVersions();

// The skeleton as a game sees it, in the Spine version of the export settings (4.2 when it has
// physics constraints, which 4.1 lacks). The pixel grid marker, an editing aid, starts hidden, and every
// timeline holds its first key from the start of the animation, as in the editor.
// `notes` receives a sentence about each thing that version cannot do.
OrderedJson runtimeSkeleton(const Project& project, std::vector<std::string>* notes = nullptr);
