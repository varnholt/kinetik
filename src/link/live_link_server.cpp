#include "link/live_link_server.h"

#include <algorithm>

namespace
{
constexpr const char* serverName = "Kinetik";
constexpr const char* unnamedGame = "game";
}  // namespace

bool LiveLinkServer::start(const LinkSettings& settings)
{
   stop();
   _error.clear();
#ifdef __EMSCRIPTEN__
   (void)settings;  // a browser page cannot accept network connections
   _error = "games can only connect to the desktop editor";
   return false;
#else
   _listener = TcpSocket::listen(settings.port, settings.isOpenToNetwork, _error);
   _port = _listener.isOpen() ? _listener.localPort() : 0;
   return _listener.isOpen();
#endif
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

LinkRequests LiveLinkServer::poll()
{
   LinkRequests requests;
   if (!isRunning())
   {
      return requests;
   }
   acceptClients();
   std::erase_if(_clients, [&](Client& client) { return !readClient(client, requests) || !sendClient(client); });
   return requests;
}

void LiveLinkServer::acceptClients()
{
   for (TcpSocket socket = _listener.accept(); socket.isOpen(); socket = _listener.accept())
   {
      const bool isFromThisComputer = socket.isFromThisComputer();
      Client client{_nextClientId++, std::move(socket), LineReader(maxLinkRequestLength), {}, {}, {}, isFromThisComputer};
      const bool acceptsThisAgent = _acceptsAgents && isFromThisComputer;
      enqueue(client, MessageKind::Once, encodeLinkMessage(LinkHello{linkProtocolVersion, serverName, acceptsThisAgent}));
      if (_snapshot)
      {
         enqueue(client, MessageKind::Snapshot, encodeLinkMessage(*_snapshot));
      }
      if (_playback)
      {
         enqueue(client, MessageKind::Playback, encodeLinkMessage(*_playback));
      }
      _clients.push_back(std::move(client));
   }
}

bool LiveLinkServer::readClient(Client& client, LinkRequests& requests)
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
         requests.plays.push_back(*request);
      }
      else if (const auto* call = std::get_if<LinkToolCall>(&*message))
      {
         requests.tools.push_back({client.id, *call, client.isFromThisComputer});
      }
   }
   return isConnected;
}

void LiveLinkServer::enqueue(Client& client, MessageKind kind, std::string line)
{
   if (kind != MessageKind::Once)
   {
      std::erase_if(client.queued, [kind](const QueuedMessage& queued) { return queued.kind == kind; });
   }
   client.queued.push_back({kind, std::move(line)});
}

bool LiveLinkServer::sendClient(Client& client)
{
   while (true)
   {
      if (client.sending.empty())
      {
         if (client.queued.empty())
         {
            return true;
         }
         client.sending = std::move(client.queued.front().line);
         client.queued.erase(client.queued.begin());
      }
      if (!client.socket.sendSome(client.sending))
      {
         return false;
      }
      if (!client.sending.empty())
      {
         return true;  // the connection takes no more right now
      }
   }
}

void LiveLinkServer::sendToAll(MessageKind kind, const std::string& line)
{
   for (Client& client : _clients)
   {
      enqueue(client, kind, line);
   }
}

void LiveLinkServer::setAcceptsAgents(bool acceptsAgents)
{
   _acceptsAgents = acceptsAgents;
}

void LiveLinkServer::answerTool(int client, const LinkToolResult& result)
{
   const auto asking = std::ranges::find(_clients, client, &Client::id);
   if (asking != _clients.end())
   {
      enqueue(*asking, MessageKind::Once, encodeLinkMessage(result));
   }
}

void LiveLinkServer::publishSnapshot(LinkSnapshot snapshot)
{
   sendToAll(MessageKind::Snapshot, encodeLinkMessage(LinkChanged{snapshot.revision}) + encodeLinkMessage(snapshot));
   _snapshot = std::move(snapshot);
}

void LiveLinkServer::publishPlayback(const LinkPlayback& playback)
{
   sendToAll(MessageKind::Playback, encodeLinkMessage(playback));
   _playback = playback;
}
