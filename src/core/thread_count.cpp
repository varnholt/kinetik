#include "core/thread_count.h"

#include <algorithm>
#include <thread>

#ifdef __EMSCRIPTEN__
#include <emscripten/threading.h>
#endif

unsigned usableThreadCount()
{
#ifdef __EMSCRIPTEN__
   // A browser page's main thread hands out workers for new threads, and takes back those of
   // finished ones, only while it is idle: a job there that waits for its own threads may wait
   // forever.
   if (emscripten_is_main_browser_thread())
   {
      return 1;
   }
#endif
   return std::max(1u, std::thread::hardware_concurrency());
}
