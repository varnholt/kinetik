#pragma once

#include "core/rig.h"
#include "io/spine_json.h"

// Spine's mesh and linked mesh attachments in JSON. Points that follow only the slot's bone are
// written as a plain mesh, others with their bone weights, as the Spine runtimes read them.

// True for the picture attachments the rig holds: regions, meshes and linked meshes.
bool isPictureAttachment(const OrderedJson& attachment);

// Reads the mesh (or the link of a linked mesh) of `json` into `attachment`; `slotBone` is the
// bone of the slot it is in. A linked mesh gets its mesh later, from the mesh it links to.
void readMesh(const OrderedJson& json, int slotBone, RegionAttachment& attachment);

// Writes `attachment`'s mesh or link into `out`, leaving fields it does not change as they are; a
// plain picture loses the mesh fields `out` may still have.
void writeMeshFields(const RegionAttachment& attachment, int slotBone, OrderedJson& out);
