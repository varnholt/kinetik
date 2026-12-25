#pragma once

// How many threads a job started on the calling thread may split into, the calling thread
// included: the processor's cores, at least 1.
unsigned usableThreadCount();
