#pragma once

#include <memory>
#include <string_view>
#include <vector>

#include "exporters/exporter.h"

// Every export format, in the order the export dialog lists them and an export writes them.
const std::vector<std::unique_ptr<Exporter>>& exporters();

// The format with this id, or null.
const Exporter* findExporter(std::string_view id);

// Adds a format after the built-in ones.
void addExporter(std::unique_ptr<Exporter> exporter);

// Takes away the format with this id, like a plugin's when it is unloaded.
void removeExporter(std::string_view id);

// Whether the export settings ask for pixel art: at least one pixel art format is chosen. The
// editor shows the pixel preview for these projects, and smooth art in the mix preview otherwise.
bool makesPixelArt(const ExportSettings& settings);
