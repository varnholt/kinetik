// Live link client for C++ games: receives the character from the Kinetik editor while it is being
// edited. One header; needs nlohmann/json (https://github.com/nlohmann/json).
//
//    live_link::Client link;
//    link.onSnapshot = [](const live_link::Snapshot& snapshot)
//    {
//       live_link::writeSnapshot(snapshot, "assets/hero");  // then reload hero.json and hero.atlas
//    };
//    link.connect("127.0.0.1", live_link::defaultPort);
//    ... every frame: link.poll();
//
// Protocol: link/PROTOCOL.md in the Kinetik repository.
//
// MIT License. Copyright (c) 2026 the Kinetik authors. Permission is hereby granted, free of
// charge, to any person obtaining a copy of this file, to deal in it without restriction,
// including the rights to use, copy, modify, merge, publish, distribute, sublicense and/or sell
// copies, provided this notice is kept. THE FILE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND.

#pragma once

#include <array>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <functional>
#include <string>
#include <utility>
#include <vector>

#include <nlohmann/json.hpp>

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#ifdef _MSC_VER
#pragma comment(lib, "ws2_32.lib")
#endif
#else
#include <arpa/inet.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>
#include <cerrno>
#endif

namespace live_link
{
constexpr int protocolVersion = 1;
constexpr uint16_t defaultPort = 7531;

struct File
{
   std::string name;
   std::string bytes;
};

// The character as a Spine runtime loads it.
struct Snapshot
{
   uint64_t revision = 0;
   std::string name;      // files are <name>.json, <name>.atlas and the pages
   std::string skeleton;  // Spine JSON
   std::string atlas;     // Spine atlas text
   std::vector<File> pages;
};

// What the editor shows right now.
struct Playback
{
   std::string animation;  // empty: the setup pose
   int frame = 0;
   double seconds = 0;
   bool isPlaying = false;
};

namespace detail
{
#ifdef _WIN32
using Socket = SOCKET;
constexpr Socket noSocket = INVALID_SOCKET;
inline void closeSocket(Socket s)
{
   closesocket(s);
}
inline bool wouldBlock()
{
   return WSAGetLastError() == WSAEWOULDBLOCK;
}
inline void makeNonBlocking(Socket s)
{
   u_long isOn = 1;
   ioctlsocket(s, FIONBIO, &isOn);
}
inline bool startSockets()
{
   static const bool isStarted = []
   {
      WSADATA data{};
      return WSAStartup(MAKEWORD(2, 2), &data) == 0;
   }();
   return isStarted;
}
constexpr int sendFlags = 0;
#else
using Socket = int;
constexpr Socket noSocket = -1;
inline void closeSocket(Socket s)
{
   ::close(s);
}
inline bool wouldBlock()
{
   return (errno == EAGAIN) || (errno == EWOULDBLOCK) || (errno == EINTR);
}
inline void makeNonBlocking(Socket s)
{
   fcntl(s, F_SETFL, fcntl(s, F_GETFL, 0) | O_NONBLOCK);
#ifdef SO_NOSIGPIPE
   int isOn = 1;
   setsockopt(s, SOL_SOCKET, SO_NOSIGPIPE, &isOn, sizeof(isOn));
#endif
}
inline bool startSockets()
{
   return true;
}
#ifdef MSG_NOSIGNAL
constexpr int sendFlags = MSG_NOSIGNAL;
#else
constexpr int sendFlags = 0;
#endif
#endif

inline std::string decodeBase64(const std::string& text)
{
   static const std::string alphabet = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
   std::string bytes;
   uint32_t bits = 0;
   int bitCount = 0;
   for (const char digit : text)
   {
      const size_t value = alphabet.find(digit);
      if (value == std::string::npos)
      {
         break;  // padding
      }
      bits = (bits << 6) | static_cast<uint32_t>(value);
      bitCount += 6;
      if (bitCount >= 8)
      {
         bitCount -= 8;
         bytes += static_cast<char>((bits >> bitCount) & 0xff);
      }
   }
   return bytes;
}
}  // namespace detail

// Writes <name>.json, <name>.atlas and the page images into `folder`; false if a file failed.
inline bool writeSnapshot(const Snapshot& snapshot, const std::filesystem::path& folder)
{
   std::error_code error;
   std::filesystem::create_directories(folder, error);
   const auto write = [&](const std::string& name, const std::string& bytes)
   {
      std::ofstream out(folder / name, std::ios::binary);
      out.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
      return static_cast<bool>(out);
   };
   bool isWritten = true;
   for (const File& page : snapshot.pages)
   {
      isWritten = write(page.name, page.bytes) && isWritten;
   }
   isWritten = write(snapshot.name + ".atlas", snapshot.atlas) && isWritten;
   // the skeleton last: a game watching the folder reloads once everything it needs is there
   return write(snapshot.name + ".json", snapshot.skeleton) && isWritten;
}

// Connects to the editor and calls back as messages arrive. Never blocks after connect(); call
// poll() every frame.
class Client
{
public:
   std::function<void(const Snapshot&)> onSnapshot;
   std::function<void(const Playback&)> onPlayback;
   std::function<void(uint64_t revision)> onChanged;

   explicit Client(std::string gameName = "C++ game") : _gameName(std::move(gameName))
   {
   }

   ~Client()
   {
      disconnect();
   }

   Client(const Client&) = delete;
   Client& operator=(const Client&) = delete;

   bool connect(const std::string& host = "127.0.0.1", uint16_t port = defaultPort)
   {
      disconnect();
      if (!detail::startSockets())
      {
         return false;
      }
      sockaddr_in address{};
      address.sin_family = AF_INET;
      address.sin_port = htons(port);
      if (inet_pton(AF_INET, host.c_str(), &address.sin_addr) != 1)
      {
         return false;
      }
      _socket = ::socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
      if (_socket == detail::noSocket)
      {
         return false;
      }
      if (::connect(_socket, reinterpret_cast<const sockaddr*>(&address), sizeof(address)) != 0)
      {
         disconnect();
         return false;
      }
      detail::makeNonBlocking(_socket);
      send({{"type", "hello"}, {"protocol", protocolVersion}, {"name", _gameName}});
      return true;
   }

   void disconnect()
   {
      if (_socket != detail::noSocket)
      {
         detail::closeSocket(_socket);
         _socket = detail::noSocket;
      }
      _incoming.clear();
      _outgoing.clear();
   }

   bool isConnected() const
   {
      return _socket != detail::noSocket;
   }

   // Asks the editor to show and play an animation.
   void requestPlay(const std::string& animation)
   {
      send({{"type", "play"}, {"animation", animation}});
   }

   // Sends what waits and handles what arrived; false once the editor is gone.
   bool poll()
   {
      if (!isConnected())
      {
         return false;
      }
      if (!flush() || !receive())
      {
         disconnect();
         return false;
      }
      for (size_t end = _incoming.find('\n'); end != std::string::npos; end = _incoming.find('\n'))
      {
         const std::string line = _incoming.substr(0, end);
         _incoming.erase(0, end + 1);
         handle(nlohmann::json::parse(line, nullptr, false));
      }
      return true;
   }

private:
   void send(const nlohmann::json& message)
   {
      _outgoing += message.dump() + '\n';
      flush();
   }

   bool flush()
   {
      if (_outgoing.empty() || !isConnected())
      {
         return true;
      }
      const auto sent = ::send(_socket, _outgoing.data(), static_cast<int>(_outgoing.size()), detail::sendFlags);
      if (sent < 0)
      {
         return detail::wouldBlock();
      }
      _outgoing.erase(0, static_cast<size_t>(sent));
      return true;
   }

   bool receive()
   {
      std::array<char, 64 * 1024> chunk{};
      while (true)
      {
         const auto received = ::recv(_socket, chunk.data(), static_cast<int>(chunk.size()), 0);
         if (received == 0)
         {
            return false;
         }
         if (received < 0)
         {
            return detail::wouldBlock();
         }
         _incoming.append(chunk.data(), static_cast<size_t>(received));
      }
   }

   void handle(const nlohmann::json& message)
   {
      if (!message.is_object())
      {
         return;
      }
      const std::string type = message.value("type", "");
      if ((type == "snapshot") && onSnapshot)
      {
         Snapshot snapshot{
            message.value("revision", uint64_t{0}), message.value("name", ""), message.value("skeleton", ""), message.value("atlas", ""), {}
         };
         for (const auto& page : message.value("pages", nlohmann::json::array()))
         {
            snapshot.pages.push_back({page.value("name", ""), detail::decodeBase64(page.value("png", ""))});
         }
         onSnapshot(snapshot);
      }
      else if ((type == "playback") && onPlayback)
      {
         onPlayback(
            {message.value("animation", ""), message.value("frame", 0), message.value("seconds", 0.0), message.value("playing", false)}
         );
      }
      else if ((type == "changed") && onChanged)
      {
         onChanged(message.value("revision", uint64_t{0}));
      }
   }

   std::string _gameName;
   detail::Socket _socket = detail::noSocket;
   std::string _incoming;
   std::string _outgoing;
};
}  // namespace live_link
