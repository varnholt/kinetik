#pragma once

#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "core/project.h"

// What the exported web page plays (resources/web_player.html reads it). Every frame is worked
// out here, by the code that draws Kinetik's own pictures: where the points of each part are, its
// colours and its masks. The page only draws triangles, so bones, IK, paths, meshes and sway look
// as they do in the editor, without a copy of that code in JavaScript.
//
// "skins"       the names of the skins that show anything
// "skin"        the index of the one shown first
// "step"        art pixels per whole number in "points"
// "pages"       the texture pages as data addresses
// "shapes"      pictures cut into triangles: "page", "uvs" (x, y per point, in page pixels), "triangles"
// "animations"  "name", "ms" per frame, "playback" (loop, pingpong, once), "frames", and per
//               skin in "looks":
//    "tracks"   one part (or mask) through the animation: "shape" (none for a mask), "count" of
//               points, "shown" (first frame, number of frames, ...), "at" in "points", and
//               unless they are plain "blend", "colors" and "darks" (one, or one per shown frame)
//    "lists"    draw lists, back to front: a track's index, or maskStart - index to start
//               a mask, or maskEnd to end it
//    "order"    per frame, the index of its draw list
// "points"      base64 of every track's points, frame by frame (x, y). Each number is written as
//               its difference to the same point a frame earlier; in the first frame, to the
//               point before it. Differences are zigzag numbers, seven bits per byte, lowest first.
nlohmann::ordered_json webPageData(const Project& project, const std::vector<const Animation*>& animations, int shownSkin);

// Entries of a draw list that are no part: maskEnd ends the mask, maskStart - n starts mask track n.
constexpr int webMaskEnd = -1;
constexpr int webMaskStart = -2;

// The bytes as base64 text.
std::string base64(const std::string& bytes);
