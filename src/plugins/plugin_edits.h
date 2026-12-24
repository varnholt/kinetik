#pragma once

#include <optional>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "core/slot_values.h"

class Project;

// The changes scripts and compiled add-ons make to a project, and what they read of it. Both
// kinds of plugin share them, so they can do the same things. Names are the ones the editor
// shows; a name that does not exist throws std::invalid_argument saying which.
// The caller runs a change inside the editor's undo step (PluginHost::edit).
namespace pluginEdits
{
void keyRotate(Project& project, const std::string& animation, const std::string& bone, int frame, double degrees);
void keyMove(Project& project, const std::string& animation, const std::string& bone, int frame, double x, double y);
void keyScale(Project& project, const std::string& animation, const std::string& bone, int frame, double x, double y);

// Keys the image `part` shows from `frame` on; nothing hides the part.
void keyImage(Project& project, const std::string& animation, const std::string& part, int frame, const std::optional<std::string>& image);
// Keys the tint of `part`. Before its first key the part keeps its own colour.
void keyColor(Project& project, const std::string& animation, const std::string& part, int frame, const Color& color);
// Fires `event` on `frame`, with `value`, else the event's own values. A new name adds the event.
void keyEvent(Project& project, const std::string& animation, const std::string& event, int frame, const std::optional<EventValue>& value);

void addAnimation(Project& project, const std::string& name, int frameCount);

// Adds an empty skin: every part shows the default skin's image until the skin gets its own.
void addSkin(Project& project, const std::string& name);
void removeSkin(Project& project, const std::string& name);
// Makes `skin` show the PNG `image` (from the project's images folder) in place of the part's
// image `attachment` (empty: the part's own one); nothing gives the default image back.
void setSkinImage(
   Project& project,
   const std::string& skin,
   const std::string& part,
   const std::optional<std::string>& image,
   const std::string& attachment
);

// Adds an event animations can fire, with the values its keys start from.
void addEvent(Project& project, const std::string& name, const EventValue& defaults);

// A copy of the project for reading: bones, parts with their images and colours, skins, events,
// and the animations with their keys. See plugins/README.md for the fields.
nlohmann::ordered_json projectView(const Project& project);
}  // namespace pluginEdits
