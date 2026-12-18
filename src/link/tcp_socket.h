#pragma once

#include <chrono>
#include <cstdint>
#include <string>
#include <string_view>

// Whether an IPv4 address (host byte order) belongs to this computer's loopback network,
// 127.0.0.0/8, which only programs on this computer can connect from.
bool isLoopbackAddress(uint32_t address);

// A TCP socket that never blocks, the same on Windows, Linux and macOS. Only the live link uses it:
// the editor listens, and kinetik_mcp connects to an open editor.
class TcpSocket
{
public:
   TcpSocket() = default;
   ~TcpSocket();
   TcpSocket(TcpSocket&& other) noexcept;
   TcpSocket& operator=(TcpSocket&& other) noexcept;
   TcpSocket(const TcpSocket&) = delete;
   TcpSocket& operator=(const TcpSocket&) = delete;

   // Listens on `port` (0: any free port), on this computer only unless `isOpenToNetwork`.
   // Closed when the port is taken; `error` then says why.
   static TcpSocket listen(uint16_t port, bool isOpenToNetwork, std::string& error);

   // Connects to a program listening on `port` of this computer, waiting at most `timeout`.
   // Closed when nothing listens there; `error` then says why.
   static TcpSocket connectLocal(uint16_t port, std::chrono::milliseconds timeout, std::string& error);

   bool isOpen() const
   {
      return _handle != invalidHandle;
   }

   // The port a listening socket got.
   uint16_t localPort() const;

   // A connection that is waiting, or a closed socket when there is none.
   TcpSocket accept() const;

   // Sends what the connection takes right now and removes it from `data`; false when it is gone.
   bool sendSome(std::string& data) const;

   // Whether the other side of the connection is a program on this computer (a loopback address).
   bool isFromThisComputer() const;

   // Appends what has arrived to `buffer`; false when the other side closed the connection.
   bool receiveInto(std::string& buffer) const;

   // Waits until something arrives or the connection closes, at most `timeout`; false on timeout.
   bool waitForData(std::chrono::milliseconds timeout) const;

   void close();

private:
   static constexpr intptr_t invalidHandle = -1;

   explicit TcpSocket(intptr_t handle) : _handle(handle)
   {
   }

   intptr_t _handle = invalidHandle;
};
