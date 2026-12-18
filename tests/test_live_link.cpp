// The live link: its messages, and a game client getting the character from Kinetik's server.

#include <chrono>
#include <filesystem>
#include <fstream>
#include <optional>
#include <thread>

#include <live_link_client.h>

#include "check.h"
#include "core/project.h"
#include "link/link_snapshot.h"
#include "link/live_link_server.h"

namespace
{
constexpr std::chrono::seconds linkTimeout{10};
constexpr std::chrono::milliseconds linkPause{5};

void testMessagesRoundTrip(const Check& check)
{
   const LinkSnapshot sent{7, "hero", "{\"bones\":[]}", "hero.png\nsize: 2,2\n", {{"hero.png", std::string("\x89PNG\0\xff", 6)}}};
   const auto snapshot = decodeLinkMessage(encodeLinkMessage(sent));
   const auto* received = snapshot ? std::get_if<LinkSnapshot>(&*snapshot) : nullptr;
   check(
      (received != nullptr) && (received->revision == 7) && (received->name == "hero") && (received->skeleton == sent.skeleton) &&
         (received->atlas == sent.atlas) && (received->pages.size() == 1) && (received->pages[0].bytes == sent.pages[0].bytes),
      "a snapshot survives encoding, binary page bytes included"
   );

   const LinkPlayback playback{"walk", 3, 0.25, true};
   const auto decoded = decodeLinkMessage(encodeLinkMessage(playback));
   check(decoded && (std::get<LinkPlayback>(*decoded) == playback), "the playback state survives encoding");

   const std::string line = encodeLinkMessage(LinkPlayRequest{"jump"});
   check(line.back() == '\n' && (line.find('\n') == line.size() - 1), "a message is exactly one line");
   const auto request = decodeLinkMessage(line);
   check(request && (std::get<LinkPlayRequest>(*request).animation == "jump"), "a game's play request is read");

   check(!decodeLinkMessage("{\"type\":\"teleport\"}"), "an unknown message is skipped");
   check(!decodeLinkMessage("not json"), "a broken line is skipped");
   check(!decodeLinkMessage("{\"type\":\"play\",\"animation\":5}"), "a field of the wrong kind is skipped");

   for (const std::string bytes : {"", "a", "ab", "abc", "abcd"})
   {
      check(decodeBase64(encodeBase64(bytes)) == bytes, "base64 round trip of " + std::to_string(bytes.size()) + " bytes");
   }
   check(encodeBase64("Man") == "TWFu" && encodeBase64("Ma") == "TWE=", "base64 matches the standard alphabet and padding");
}

void testLineReader(const Check& check)
{
   LineReader reader(8);
   reader.buffer() += "one\r\ntw";
   const auto first = reader.nextLine();
   check(first && (*first == "one") && !reader.nextLine(), "a line is handed out once complete, without its line end");
   reader.buffer() += "o\nmuch too long a line\nthree\n";
   check(reader.nextLine() == "two" && reader.nextLine() == "three", "a line over the limit is dropped, the next one is kept");
}

// Runs the server and the client in turns until `isDone`, or gives up.
template <class Condition>
bool pumpUntil(LiveLinkServer& server, live_link::Client& client, Condition isDone)
{
   const auto end = std::chrono::steady_clock::now() + linkTimeout;
   while (!isDone() && (std::chrono::steady_clock::now() < end))
   {
      server.poll();
      client.poll();
      std::this_thread::sleep_for(linkPause);
   }
   return isDone();
}

void testServerAndClient(const Check& check)
{
   LiveLinkServer server;
   check(server.start({0, false}) && (server.port() != 0), "the server listens on a free port of this computer");
   auto project = Project::open(EXAMPLE_PROJECT_FILE);
   check(project.has_value(), "the example project opens");
   if (!project || !server.isRunning())
   {
      return;
   }
   server.publishSnapshot(makeLinkSnapshot(*project, 1));

   live_link::Client client("test game");
   std::optional<live_link::Snapshot> snapshot;
   client.onSnapshot = [&](const live_link::Snapshot& s) { snapshot = s; };
   check(client.connect("127.0.0.1", server.port()), "the C++ client connects");
   check(pumpUntil(server, client, [&] { return snapshot.has_value(); }), "a game that connects gets the character at once");
   check(
      pumpUntil(server, client, [&] { return !server.clientNames().empty() && (server.clientNames()[0] == "test game"); }),
      "the server knows the game by name"
   );
   if (!snapshot)
   {
      return;
   }
   check(snapshot->name == "player" && !snapshot->pages.empty(), "the snapshot holds the skeleton's name and atlas pages");
   check(snapshot->pages[0].bytes.substr(1, 3) == "PNG", "the pages arrive as PNG files");

   const auto folder = std::filesystem::temp_directory_path() / "kinetik_tests" / "live_link";
   std::filesystem::remove_all(folder);
   check(live_link::writeSnapshot(*snapshot, folder), "the client writes the snapshot");
   check(
      std::filesystem::exists(folder / "player.atlas") && std::filesystem::exists(folder / snapshot->pages[0].name),
      "the written folder has the atlas and its pages"
   );
   std::ifstream json(folder / "player.json");
   const auto parsed = nlohmann::json::parse(json, nullptr, false);
   check(parsed.contains("bones") && parsed.contains("animations"), "the written skeleton is Spine JSON with bones and animations");

   client.requestPlay("walk");
   std::vector<LinkPlayRequest> requests;
   const auto end = std::chrono::steady_clock::now() + linkTimeout;
   while (requests.empty() && (std::chrono::steady_clock::now() < end))
   {
      client.poll();
      requests = server.poll().plays;
      std::this_thread::sleep_for(linkPause);
   }
   check((requests.size() == 1) && (requests[0].animation == "walk"), "a game can ask the editor to play an animation");

   server.stop();
   check(pumpUntil(server, client, [&] { return !client.isConnected(); }), "the client notices when the editor stops the link");
}
// A game that stops reading while the artist keeps editing: the editor keeps only the newest
// character for it instead of piling up every change.
void testStalledGameGetsOnlyTheNewest(const Check& check)
{
   LiveLinkServer server;
   if (!server.start({0, false}))
   {
      check(false, "the server starts for the stalled game test");
      return;
   }
   constexpr uint64_t publishCount = 200;
   const std::string bigSkeleton(1024 * 1024, 'x');
   server.publishSnapshot({1, "hero", bigSkeleton, "", {}});

   live_link::Client client("stalled game");
   uint64_t receivedCount = 0;
   uint64_t lastRevision = 0;
   client.onSnapshot = [&](const live_link::Snapshot& s)
   {
      ++receivedCount;
      lastRevision = s.revision;
   };
   check(client.connect("127.0.0.1", server.port()), "the stalled game connects");
   check(pumpUntil(server, client, [&] { return receivedCount == 1; }), "the stalled game gets the first character");

   for (uint64_t revision = 2; revision <= publishCount; ++revision)
   {
      server.publishSnapshot({revision, "hero", bigSkeleton, "", {}});
      server.poll();  // the game does not read meanwhile
   }
   check(pumpUntil(server, client, [&] { return lastRevision == publishCount; }), "the game catches up to the newest character");
   check(receivedCount < publishCount / 4, "the changes it missed are not all sent: " + std::to_string(receivedCount) + " snapshots");
}
}  // namespace

void testLiveLink(const Check& check)
{
   testMessagesRoundTrip(check);
   testLineReader(check);
   testServerAndClient(check);
   testStalledGameGetsOnlyTheNewest(check);
}
