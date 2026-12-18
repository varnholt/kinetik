#pragma once

#include <cstdint>

#include "core/project.h"
#include "link/link_protocol.h"

// The character as the live link sends it: the same skeleton, atlas and pages the
// "Spine JSON + texture atlas" export writes, in memory.
LinkSnapshot makeLinkSnapshot(const Project& project, uint64_t revision);
