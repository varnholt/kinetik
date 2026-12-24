#include "editor/status_log.h"

#include <algorithm>

void StatusLog::add(std::string text, bool isError, Clock::time_point now)
{
   _recent.push_front({std::move(text), isError, now});
   if (_recent.size() > recentCount)
   {
      _recent.pop_back();
   }
   _isDismissed = false;
}

void StatusLog::dismiss()
{
   _isDismissed = true;
}

const StatusMessage* StatusLog::latest() const
{
   return _recent.empty() ? nullptr : &_recent.front();
}

float StatusLog::visibility(Clock::time_point now) const
{
   const StatusMessage* message = latest();
   if ((message == nullptr) || message->text.empty() || _isDismissed)
   {
      return 0.0f;
   }
   if (message->isError)
   {
      return 1.0f;
   }
   const double age = std::chrono::duration<double>(now - message->time).count();
   return static_cast<float>(std::clamp((infoSeconds - age) / fadeSeconds, 0.0, 1.0));
}
