#include "core/parallel.h"

#include <algorithm>
#include <condition_variable>
#include <deque>
#include <mutex>
#include <thread>
#include <vector>

#include "core/thread_count.h"

namespace
{
// One call of runInParallel: which task, how many indices, how many were handed out and how many
// are done.
struct Batch
{
   const std::function<void(int)>& task;
   int count = 0;
   int next = 0;
   int finished = 0;
};

// Threads that wait for batches and run their indices.
class HelperThreads
{
public:
   explicit HelperThreads(unsigned threadCount)
   {
      for (unsigned i = 0; i < threadCount; ++i)
      {
         _threads.emplace_back([this] { help(); });
      }
   }

   ~HelperThreads()
   {
      {
         const std::lock_guard lock(_mutex);
         _isStopping = true;
      }
      _changed.notify_all();
      for (std::thread& thread : _threads)
      {
         thread.join();
      }
   }

   HelperThreads(const HelperThreads&) = delete;
   HelperThreads& operator=(const HelperThreads&) = delete;

   void run(int count, const std::function<void(int)>& task)
   {
      Batch batch{task, count};
      std::unique_lock lock(_mutex);
      _waiting.push_back(&batch);
      _changed.notify_all();
      // The caller works on its own batch too, so a task that runs a batch itself never waits for
      // indices that nobody runs.
      while (batch.next < batch.count)
      {
         runNextIndex(batch, lock);
      }
      _changed.wait(lock, [&batch] { return batch.finished == batch.count; });
   }

private:
   void help()
   {
      std::unique_lock lock(_mutex);
      while (true)
      {
         _changed.wait(lock, [this] { return _isStopping || !_waiting.empty(); });
         if (_isStopping)
         {
            return;
         }
         runNextIndex(*_waiting.front(), lock);
      }
   }

   // Takes the next index of `batch` and runs it without the lock; a batch whose indices are all
   // handed out leaves the queue, so nothing touches it once its caller has seen it finish.
   void runNextIndex(Batch& batch, std::unique_lock<std::mutex>& lock)
   {
      const int index = batch.next++;
      if (batch.next == batch.count)
      {
         _waiting.erase(std::ranges::find(_waiting, &batch));
      }
      lock.unlock();
      batch.task(index);
      lock.lock();
      if (++batch.finished == batch.count)
      {
         _changed.notify_all();
      }
   }

   std::mutex _mutex;
   std::condition_variable _changed;  // a batch arrived or finished, or the threads stop
   std::deque<Batch*> _waiting;       // batches with indices nobody has taken yet
   bool _isStopping = false;
   std::vector<std::thread> _threads;
};
}  // namespace

void runInParallel(int count, const std::function<void(int)>& task)
{
   if ((count <= 1) || (usableThreadCount() <= 1))
   {
      for (int index = 0; index < count; ++index)
      {
         task(index);
      }
      return;
   }
   static HelperThreads helpers(std::max(1u, std::thread::hardware_concurrency()) - 1);
   helpers.run(count, task);
}
