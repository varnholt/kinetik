#include "link/live_link_server.h"

#include <algorithm>

namespace
{
// Games only send short requests; longer lines are dropped.
constexpr size_t maxRequestLength = 64 * 1024;
constexpr const char* serverName = "Kinetik";
constexpr const char* unnamedGame = "game";
}  // namespace

bool LiveLinkServer::start(const LinkSettings& settings)
{
   stop();
   _error.clear();
   _listener = TcpSocket::listen(settings.port, settings.isOpenToNetwork, _error);
   _port = _listener.isOpen() ? _listener.localPort() : 0;
   return _listener.isOpen();
}

void LiveLinkServer::stop()
{
   _clients.clear();
   _listener.close();
   _port = 0;
}

std::vector<std::string> LiveLinkServer::clientNames() const
{
   std::vector<std::string> names;
   for (const Client& client : _clients)
   {
      names.push_back(client.name.empty() ? std::string(unnamedGame) : client.name);
   }
   return names;
}

std::vector<LinkPlayRequest> LiveLinkServer::poll()
{
   std::vector<LinkPlayRequest> requests;
   if (!isRunning())
   {
      return requests;
   }
   acceptClients();
   std::erase_if(_clients, [&](Client& client) { return !readClient(client, requests) || !client.socket.sendSome(client.outgoing); });
   return requests;
}

void LiveLinkServer::acceptClients()
{
   for (TcpSocket socket = _listener.accept(); socket.isOpen(); socket = _listener.accept())
   {
      Client client{std::move(socket), LineReader(maxRequestLength), {}, {}};
      client.outgoing = encodeLinkMessage(LinkHello{linkProtocolVersion, serverName});
      if (_snapshot)
      {
         client.outgoing += encodeLinkMessage(*_snapshot);
      }
      if (_playback)
      {
         client.outgoing += encodeLinkMessage(*_playback);
      }
      _clients.push_back(std::move(client));
   }
}

bool LiveLinkServer::readClient(Client& client, std::vector<LinkPlayRequest>& requests)
{
   const bool isConnected = client.socket.receiveInto(client.incoming.buffer());
   while (const auto line = client.incoming.nextLine())
   {
      const auto message = decodeLinkMessage(*line);
      if (!message)
      {
         continue;
      }
      if (const auto* hello = std::get_if<LinkHello>(&*message))
      {
         client.name = hello->name;
      }
      else if (const auto* request = std::get_if<LinkPlayRequest>(&*message))
      {
         requests.push_back(*request);
      }
   }
   return isConnected;
}

void LiveLinkServer::sendToAll(const std::string& line)
{
   for (Client& client : _clients)
   {
      client.outgoing += line;
   }
}

void LiveLinkServer::publishSnapshot(LinkSnapshot snapshot)
{
   sendToAll(encodeLinkMessage(LinkChanged{snapshot.revision}) + encodeLinkMessage(snapshot));
   _snapshot = std::move(snapshot);
}

void LiveLinkServer::publishPlayback(const LinkPlayback& playback)
{
   sendToAll(encodeLinkMessage(playback));
   _playback = playback;
}
