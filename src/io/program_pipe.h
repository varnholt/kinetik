#pragma once

#include <cstdio>
#include <filesystem>
#include <string>

// Runs a program (like FFmpeg) through a pipe: Kinetik reads what it prints or feeds it data. The
// command goes through the system's shell.

#ifdef _WIN32
using CommandText = std::wstring;
#else
using CommandText = std::string;
#endif

// A path as one quoted argument.
CommandText quoted(const std::filesystem::path& path);

CommandText commandText(const char* text);

// The program `name` as the start of a command: the copy that ships with Kinetik (in the `ffmpeg/bin`
// folder next to its executable) when there is one, else the one the system finds on its PATH.
CommandText programCommand(const char* name);

// Appended to a command so that what it prints as errors is not shown.
CommandText discardErrors();

// Appended to a command so that nothing it prints is shown.
CommandText discardOutput();

enum class PipeDirection
{
   Read,   // Kinetik reads what the program prints
   Write,  // Kinetik feeds the program's input
};

// Starts `command`; null if that failed. Binary data passes unchanged.
FILE* openPipe(const CommandText& command, PipeDirection direction);

// Waits for the program to end; its exit code (0 means success).
int closePipe(FILE* pipe);

// Everything the program prints.
std::string readAll(const CommandText& command);
