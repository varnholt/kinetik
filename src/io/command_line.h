#pragma once

#include <string>
#include <vector>

// The program's command line arguments as UTF-8 text, its own name first. On Windows the `argv`
// that main receives is in the system's code page, which has no letters of other scripts, so the
// arguments are read again from the wide command line there.
std::vector<std::string> commandLineArguments(int argc, char** argv);
