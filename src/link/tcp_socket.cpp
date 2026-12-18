#include "link/tcp_socket.h"

#include <array>
#include <utility>

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <unistd.h>
#include <cerrno>
#endif

// The operating system differences of the live link, all in this file.

namespace
{
constexpr int listenBacklog = 8;
constexpr size_t receiveChunk = 64 * 1024;

#ifdef _WIN32
using NativeSocket = SOCKET;
using SendLength = int;

bool startSockets()
{
   static const bool isStarted = []
   {
      WSADATA data{};
      return WSAStartup(MAKEWORD(2, 2), &data) == 0;
   }();
   return isStarted;
}

bool wouldBlock()
{
   return WSAGetLastError() == WSAEWOULDBLOCK;
}

bool isConnecting()
{
   return WSAGetLastError() == WSAEWOULDBLOCK;
}

// select() ignores its first argument on Windows.
int selectRange(NativeSocket)
{
   return 0;
}

void closeNative(NativeSocket socket)
{
   closesocket(socket);
}

void makeNonBlocking(NativeSocket socket)
{
   u_long isNonBlocking = 1;
   ioctlsocket(socket, FIONBIO, &isNonBlocking);
}

constexpr int sendFlags = 0;
#else
using NativeSocket = int;
using SendLength = size_t;

bool startSockets()
{
   return true;
}

bool wouldBlock()
{
   return (errno == EAGAIN) || (errno == EWOULDBLOCK) || (errno == EINTR);
}

bool isConnecting()
{
   return errno == EINPROGRESS;
}

int selectRange(NativeSocket socket)
{
   return socket + 1;
}

void closeNative(NativeSocket socket)
{
   ::close(socket);
}

void makeNonBlocking(NativeSocket socket)
{
   fcntl(socket, F_SETFL, fcntl(socket, F_GETFL, 0) | O_NONBLOCK);
#ifdef SO_NOSIGPIPE
   // macOS: a game that went away must not end Kinetik with SIGPIPE
   int isOn = 1;
   setsockopt(socket, SOL_SOCKET, SO_NOSIGPIPE, &isOn, sizeof(isOn));
#endif
}

#ifdef MSG_NOSIGNAL
constexpr int sendFlags = MSG_NOSIGNAL;
#else
constexpr int sendFlags = 0;
#endif
#endif

NativeSocket native(intptr_t handle)
{
   return static_cast<NativeSocket>(handle);
}

timeval timevalOf(std::chrono::milliseconds duration)
{
   const auto seconds = std::chrono::duration_cast<std::chrono::seconds>(duration);
   const auto micros = std::chrono::duration_cast<std::chrono::microseconds>(duration - seconds);
   return {static_cast<decltype(timeval::tv_sec)>(seconds.count()), static_cast<decltype(timeval::tv_usec)>(micros.count())};
}

// Waits until the socket can be written (connected) or failed, at most `timeout`.
bool waitUntilConnected(NativeSocket socket, std::chrono::milliseconds timeout)
{
   fd_set writable;
   fd_set failed;
   FD_ZERO(&writable);
   FD_ZERO(&failed);
   FD_SET(socket, &writable);
   FD_SET(socket, &failed);
   timeval wait = timevalOf(timeout);
   if (select(selectRange(socket), nullptr, &writable, &failed, &wait) <= 0)
   {
      return false;
   }
   int error = 0;
   socklen_t length = sizeof(error);
   getsockopt(socket, SOL_SOCKET, SO_ERROR, reinterpret_cast<char*>(&error), &length);
   return FD_ISSET(socket, &writable) && (error == 0);
}
}  // namespace

TcpSocket::~TcpSocket()
{
   close();
}

TcpSocket::TcpSocket(TcpSocket&& other) noexcept : _handle(std::exchange(other._handle, invalidHandle))
{
}

TcpSocket& TcpSocket::operator=(TcpSocket&& other) noexcept
{
   if (this != &other)
   {
      close();
      _handle = std::exchange(other._handle, invalidHandle);
   }
   return *this;
}

TcpSocket TcpSocket::listen(uint16_t port, bool isOpenToNetwork, std::string& error)
{
   if (!startSockets())
   {
      error = "The network is not available";
      return {};
   }
   const NativeSocket socket = ::socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
   TcpSocket listener(static_cast<intptr_t>(socket));
   if (static_cast<intptr_t>(socket) == invalidHandle)
   {
      error = "The network is not available";
      return {};
   }
#ifndef _WIN32
   // lets Kinetik listen again right after a restart; on Windows the same option would let two
   // programs share the port
   int isOn = 1;
   setsockopt(socket, SOL_SOCKET, SO_REUSEADDR, &isOn, sizeof(isOn));
#endif
   sockaddr_in address{};
   address.sin_family = AF_INET;
   address.sin_port = htons(port);
   address.sin_addr.s_addr = htonl(isOpenToNetwork ? INADDR_ANY : INADDR_LOOPBACK);
   if ((bind(socket, reinterpret_cast<const sockaddr*>(&address), sizeof(address)) != 0) || (::listen(socket, listenBacklog) != 0))
   {
      error = "Port " + std::to_string(port) + " is in use by another program";
      return {};
   }
   makeNonBlocking(socket);
   return listener;
}

TcpSocket TcpSocket::connectLocal(uint16_t port, std::chrono::milliseconds timeout, std::string& error)
{
   if (!startSockets())
   {
      error = "The network is not available";
      return {};
   }
   const NativeSocket socket = ::socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
   TcpSocket connection(static_cast<intptr_t>(socket));
   if (static_cast<intptr_t>(socket) == invalidHandle)
   {
      error = "The network is not available";
      return {};
   }
   makeNonBlocking(socket);
   sockaddr_in address{};
   address.sin_family = AF_INET;
   address.sin_port = htons(port);
   address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
   const bool isConnected = ::connect(socket, reinterpret_cast<const sockaddr*>(&address), sizeof(address)) == 0;
   if (!isConnected && !(isConnecting() && waitUntilConnected(socket, timeout)))
   {
      error = "Nothing listens on port " + std::to_string(port);
      return {};
   }
   return connection;
}

uint16_t TcpSocket::localPort() const
{
   sockaddr_in address{};
   socklen_t length = sizeof(address);
   if (getsockname(native(_handle), reinterpret_cast<sockaddr*>(&address), &length) != 0)
   {
      return 0;
   }
   return ntohs(address.sin_port);
}

TcpSocket TcpSocket::accept() const
{
   const NativeSocket socket = ::accept(native(_handle), nullptr, nullptr);
   if (static_cast<intptr_t>(socket) == invalidHandle)
   {
      return {};
   }
   makeNonBlocking(socket);
   return TcpSocket(static_cast<intptr_t>(socket));
}

bool TcpSocket::sendSome(std::string& data) const
{
   if (data.empty())
   {
      return true;
   }
   const auto sent = ::send(native(_handle), data.data(), static_cast<SendLength>(data.size()), sendFlags);
   if (sent < 0)
   {
      return wouldBlock();
   }
   data.erase(0, static_cast<size_t>(sent));
   return true;
}

bool TcpSocket::receiveInto(std::string& buffer) const
{
   std::array<char, receiveChunk> chunk{};
   while (true)
   {
      const auto received = ::recv(native(_handle), chunk.data(), static_cast<SendLength>(chunk.size()), 0);
      if (received == 0)
      {
         return false;
      }
      if (received < 0)
      {
         return wouldBlock();
      }
      buffer.append(chunk.data(), static_cast<size_t>(received));
   }
}

bool isLoopbackAddress(uint32_t address)
{
   constexpr uint32_t loopbackNetwork = 0x7f000000;  // 127.0.0.0
   constexpr uint32_t loopbackMask = 0xff000000;     // /8
   return (address & loopbackMask) == loopbackNetwork;
}

bool TcpSocket::isFromThisComputer() const
{
   sockaddr_in address{};
   socklen_t length = sizeof(address);
   if (getpeername(native(_handle), reinterpret_cast<sockaddr*>(&address), &length) != 0)
   {
      return false;
   }
   return (address.sin_family == AF_INET) && isLoopbackAddress(ntohl(address.sin_addr.s_addr));
}

bool TcpSocket::waitForData(std::chrono::milliseconds timeout) const
{
   fd_set readable;
   FD_ZERO(&readable);
   FD_SET(native(_handle), &readable);
   timeval wait = timevalOf(timeout);
   return select(selectRange(native(_handle)), &readable, nullptr, nullptr, &wait) > 0;
}

void TcpSocket::close()
{
   if (isOpen())
   {
      closeNative(native(_handle));
      _handle = invalidHandle;
   }
}
