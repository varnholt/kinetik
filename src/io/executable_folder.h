#pragma once

#include <filesystem>

// The folder of the running program, where files that ship with it (the pose model, the examples) lie.
std::filesystem::path executableFolder();
