#pragma once

#include <algorithm>
#include <atomic>
#include <functional>
#include <mutex>
#include <optional>
#include <thread>

// How far a background job got, and a way to ask it to stop: the work counts `done` up to
// `total` and stops early once `isCancelled` turns true.
struct JobProgress
{
   std::atomic<int> done = 0;
   std::atomic<int> total = 0;
   std::atomic<bool> isCancelled = false;

   // The share done (0..1); 0 while the total is not known yet.
   float fraction() const
   {
      const int all = total;
      return (all > 0) ? std::min(1.0f, static_cast<float>(done) / static_cast<float>(all)) : 0.0f;
   }
};

// Work on a thread of its own, so the editor stays responsive while it runs, like an export or
// tracking a video. Cancelling asks the work to stop and does not wait for it, so the editor never
// freezes; a cancelled job still hands back its result, which tells how far it got. A job type
// derives from it and starts its work with startWork.
template <typename Result>
class BackgroundJob
{
public:
   BackgroundJob() = default;
   ~BackgroundJob()
   {
      cancel();
      join();
   }
   BackgroundJob(const BackgroundJob&) = delete;
   BackgroundJob& operator=(const BackgroundJob&) = delete;

   void cancel()
   {
      _progress.isCancelled = true;
   }

   bool isRunning() const
   {
      const std::lock_guard lock(_mutex);
      return _isRunning;
   }

   bool isCancelled() const
   {
      return _progress.isCancelled;
   }

   // The share of the work done (0..1).
   float progress() const
   {
      return _progress.fraction();
   }

   // The result once the work has ended; empty while it runs and after it was taken.
   std::optional<Result> takeResult()
   {
      std::optional<Result> result;
      {
         const std::lock_guard lock(_mutex);
         result.swap(_result);
      }
      if (result)
      {
         join();
      }
      return result;
   }

protected:
   // Runs `work` on the job's thread once the previous work has stopped.
   void startWork(std::function<Result(JobProgress&)> work)
   {
      cancel();
      join();
      _progress.done = 0;
      _progress.total = 0;
      _progress.isCancelled = false;
      {
         const std::lock_guard lock(_mutex);
         _result.reset();
         _isRunning = true;
      }
      _thread = std::thread(
         [this, work = std::move(work)]
         {
            Result result = work(_progress);
            const std::lock_guard lock(_mutex);
            _result = std::move(result);
            _isRunning = false;
         }
      );
   }

private:
   void join()
   {
      if (_thread.joinable())
      {
         _thread.join();
      }
   }

   JobProgress _progress;
   mutable std::mutex _mutex;
   std::optional<Result> _result;
   bool _isRunning = false;
   std::thread _thread;
};
