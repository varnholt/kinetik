#pragma once

#include <chrono>
#include <deque>
#include <string>

struct StatusMessage
{
   std::string text;
   bool isError = false;
   std::chrono::steady_clock::time_point time;
};

// The messages of the status bar. Information fades after a few seconds; an error stays until
// it is dismissed or a newer message replaces it, so the artist has time to read it. The most
// recent messages are kept for review.
class StatusLog
{
public:
   using Clock = std::chrono::steady_clock;

   static constexpr double infoSeconds = 6.0;
   static constexpr double fadeSeconds = 1.0;
   static constexpr size_t recentCount = 30;

   void add(std::string text, bool isError, Clock::time_point now = Clock::now());
   void dismiss();

   // The newest message, also when it is no longer shown; null before the first one.
   const StatusMessage* latest() const;
   // How visible the newest message is at `now`: 1 while shown, fading to 0.
   float visibility(Clock::time_point now = Clock::now()) const;
   // Newest first.
   const std::deque<StatusMessage>& recent() const
   {
      return _recent;
   }

private:
   std::deque<StatusMessage> _recent;
   bool _isDismissed = false;
};
