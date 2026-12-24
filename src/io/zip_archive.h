#pragma once

#include <expected>
#include <filesystem>
#include <string>
#include <vector>

// Zip archives, so a project folder travels as one file where only single files can (the
// browser page's uploads and downloads).

// Writes `files`, which lie in `folder` or below, into a new zip archive under their paths
// relative to `folder`. The files are stored as they are: the images in a project are compressed
// already.
std::expected<void, std::string>
writeZip(const std::filesystem::path& zipFile, const std::filesystem::path& folder, const std::vector<std::filesystem::path>& files);

// Unpacks a zip archive into `folder`, keeping its folders, and returns the files it made.
// Entries that would land outside `folder` are skipped.
std::expected<std::vector<std::filesystem::path>, std::string>
extractZip(const std::filesystem::path& zipFile, const std::filesystem::path& folder);
