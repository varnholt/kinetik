#pragma once

#include <functional>

// Runs `task(0)` .. `task(count - 1)` on the calling thread and on helper threads, and returns once
// all of them are done. The helpers are started at the first call and then kept for every later
// one: a browser page starts a thread only between two of its frames, so a job that started threads
// for each picture would advance one picture per frame, and stall whenever the page is busy.
// Where the calling thread may not wait for others (usableThreadCount), the tasks run there, one
// after the other. Tasks may call this themselves.
void runInParallel(int count, const std::function<void(int)>& task);
