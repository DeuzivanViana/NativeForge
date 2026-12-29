// The panels of the editor. Each is made here by name; what they are made of is nobody else's business.
#pragma once

#include <memory>

#include "ui/panel.h"

namespace kortavo::ui::panels {

using PanelPtr = std::unique_ptr<Panel>;

// ---------------------------------------------------------------- the selected clip: clip_panels.cpp
PanelPtr speed(Desk& desk);
PanelPtr volume(Desk& desk);
PanelPtr steady(Desk& desk);
PanelPtr animation(Desk& desk);
PanelPtr transform(Desk& desk);
PanelPtr blend(Desk& desk);

// ---------------------------------------------------------------- its picture: look_panels.cpp
PanelPtr filter(Desk& desk);
PanelPtr adjust(Desk& desk);
PanelPtr crop(Desk& desk);
PanelPtr mask(Desk& desk);
PanelPtr chromaKey(Desk& desk);
PanelPtr transition(Desk& desk);  // to the clip after it
PanelPtr backdropColor(Desk& desk);

// ---------------------------------------------------------------- its stack of effects: effect_panel.cpp
PanelPtr effect(Desk& desk);

// ---------------------------------------------------------------- all that moves: key_panel.cpp
PanelPtr keyframes(Desk& desk);

// ---------------------------------------------------------------- vector shapes: shape_panels.cpp
PanelPtr shapes(Desk& desk);  // to choose from
PanelPtr shape(Desk& desk);   // the selected one
PanelPtr draw(Desk& desk);    // with a finger on the preview

// ---------------------------------------------------------------- the points of a path: point_panel.cpp
// Of the selected shape or text, which becomes a path first when it is none.
void editPoints(Desk& desk);

// ---------------------------------------------------------------- text: text_panels.cpp
PanelPtr text(Desk& desk, bool writing);
// What a new text says until the user writes: the first letter takes its place.
inline constexpr char kNewText[] = "Your text";

// ---------------------------------------------------------------- captions: caption_panels.cpp
PanelPtr captions(Desk& desk);
PanelPtr writeCaptions(Desk& desk);  // by a recognizer
PanelPtr translate(Desk& desk, const std::string& from);

// ---------------------------------------------------------------- the project: project_panels.cpp
PanelPtr backdrops(Desk& desk);
PanelPtr canvas(Desk& desk);
PanelPtr voice(Desk& desk);
PanelPtr utilities(Desk& desk);
void goToTime(Desk& desk);  // asks for one

}  // namespace kortavo::ui::panels
