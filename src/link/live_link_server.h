#pragma once

#include <optional>
#include <string>
#include <vector>

#include "link/link_protocol.h"
#include "link/tcp_socket.h"

struct LinkSettings
{
   uint16_t port = defaultLinkPort;
   bool isOpenToNetwork = false;  // off: only games on this computer can connect
   bool acceptsAgents = false;    // AI agents (kinetik_mcp) may edit through the link

   bool operator==(const LinkSettings&) const = default;
};

// A tool call from an AI agent, and the connection to answer on.
struct LinkToolRequest
{
   int client = 0;
   LinkToolCall call;
   // Agents may edit only from this computer, even when the link is open to the network: their
   // tools save and read files.
   bool isFromThisComputer = false;
};

// What connected programs asked for since the last poll.
struct LinkRequests
{
   std::vector<LinkPlayRequest> plays;
   std::vector<LinkToolRequest> tools;
};

// Kinetik's side of the live link: games connect, get the latest character and playback at once,
// and then every new one. It never blocks and runs no thread: call poll() often.
class LiveLinkServer
{
public:
   // False when it cannot listen; error() says why.
   bool start(const LinkSettings& settings);
   void stop();

   bool isRunning() const
   {
      return _listener.isOpen();
   }

   uint16_t port() const
   {
      return _port;
   }

   const std::string& error() const
   {
      return _error;
   }

   // The games connected now, by the names they gave.
   std::vector<std::string> clientNames() const;

   // Takes in new games, sends what waits for them and reads what they ask for.
   LinkRequests poll();

   // Whether the hello to new connections says that AI agents may edit.
   void setAcceptsAgents(bool acceptsAgents);

   // Sends a tool result to the connection that asked; nothing when it has gone.
   void answerTool(int client, const LinkToolResult& result);

   void publishSnapshot(LinkSnapshot snapshot);
   void publishPlayback(const LinkPlayback& playback);

private:
   // What waits to be sent. A newer snapshot or playback replaces one that has not started to
   // go out yet, so a game that stops reading costs at most one of each.
   enum class MessageKind
   {
      Once,
      Snapshot,
      Playback
   };

   struct QueuedMessage
   {
      MessageKind kind;
      std::string line;
   };

   struct Client
   {
      int id = 0;
      TcpSocket socket;
      LineReader incoming;
      std::string sending;  // the message on its way, maybe partly sent
      std::vector<QueuedMessage> queued;
      std::string name;
      bool isFromThisComputer = false;
   };

   void acceptClients();
   void sendToAll(MessageKind kind, const std::string& line);
   static void enqueue(Client& client, MessageKind kind, std::string line);
   // Sends what the client takes now; false when it went away.
   static bool sendClient(Client& client);
   // Reads one client's messages; false when it went away.
   bool readClient(Client& client, LinkRequests& requests);

   TcpSocket _listener;
   uint16_t _port = 0;
   std::string _error;
   std::vector<Client> _clients;
   int _nextClientId = 1;
   bool _acceptsAgents = false;
   std::optional<LinkSnapshot> _snapshot;
   std::optional<LinkPlayback> _playback;
};
