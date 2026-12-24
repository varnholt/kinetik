// Tests for runInParallel: every index runs once, also when tasks run batches of their own.

#include <atomic>
#include <vector>

#include "check.h"
#include "core/parallel.h"

namespace
{
constexpr int indexCount = 1000;
constexpr int outerCount = 8;
constexpr int innerCount = 50;

void testEveryIndexOnce(const Check& check)
{
   std::vector<std::atomic<int>> runs(indexCount);
   runInParallel(indexCount, [&runs](int index) { ++runs[index]; });
   bool isEachOnce = true;
   for (const std::atomic<int>& run : runs)
   {
      isEachOnce = isEachOnce && (run == 1);
   }
   check(isEachOnce, "runInParallel runs every index exactly once");
}

void testNestedBatches(const Check& check)
{
   std::atomic<int> innerRuns = 0;
   runInParallel(outerCount, [&innerRuns](int) { runInParallel(innerCount, [&innerRuns](int) { ++innerRuns; }); });
   check(innerRuns == outerCount * innerCount, "tasks that run batches of their own finish them all");
}
}  // namespace

void testParallel(const Check& check)
{
   testEveryIndexOnce(check);
   testNestedBatches(check);
}
