#include "io/program_pipe.h"

#include "io/executable_folder.h"

namespace
{
constexpr size_t readChunk = 4096;

#ifdef _WIN32
constexpr const char* programExtension = ".exe";
#else
constexpr const char* programExtension = "";
#endif
}  // namespace

#ifdef _WIN32
CommandText quoted(const std::filesystem::path& path)
{
   return L"\"" + path.wstring() + L"\"";
}

CommandText commandText(const char* text)
{
   return CommandText(text, text + std::char_traits<char>::length(text));
}

CommandText discardErrors()
{
   return L" 2>NUL";
}

CommandText discardOutput()
{
   return L" >NUL 2>&1";
}

FILE* openPipe(const CommandText& command, PipeDirection direction)
{
   // cmd.exe drops the first and the last quote of a command that holds more than two; the extra
   // pair keeps a quoted program path and quoted file names intact.
   return _wpopen((L"\"" + command + L"\"").c_str(), (direction == PipeDirection::Read) ? L"rb" : L"wb");
}

int closePipe(FILE* pipe)
{
   return _pclose(pipe);
}
#else
CommandText quoted(const std::filesystem::path& path)
{
   std::string text = "'";
   for (const char c : path.string())
   {
      text += (c == '\'') ? std::string("'\\''") : std::string(1, c);
   }
   return text + "'";
}

CommandText commandText(const char* text)
{
   return text;
}

CommandText discardErrors()
{
   return " 2>/dev/null";
}

CommandText discardOutput()
{
   return " >/dev/null 2>&1";
}

FILE* openPipe(const CommandText& command, PipeDirection direction)
{
   return popen(command.c_str(), (direction == PipeDirection::Read) ? "r" : "w");
}

int closePipe(FILE* pipe)
{
   return pclose(pipe);
}
#endif

CommandText programCommand(const char* name)
{
   const std::filesystem::path shipped = executableFolder() / "ffmpeg" / "bin" / (std::string(name) + programExtension);
   std::error_code error;
   return std::filesystem::is_regular_file(shipped, error) ? quoted(shipped) : commandText(name);
}

std::string readAll(const CommandText& command)
{
   FILE* pipe = openPipe(command, PipeDirection::Read);
   if (pipe == nullptr)
   {
      return {};
   }
   std::string text;
   char buffer[readChunk];
   for (size_t n; (n = std::fread(buffer, 1, sizeof(buffer), pipe)) > 0;)
   {
      text.append(buffer, n);
   }
   closePipe(pipe);
   return text;
}
