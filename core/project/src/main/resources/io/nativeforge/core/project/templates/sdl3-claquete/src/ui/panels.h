// The panels of the editor. Each is made here by name; what they are made of is nobody else's business.
#pragma once

#include <memory>

#include "ui/panel.h"

namespace claquete::ui::panels {

using PanelPtr = std::unique_ptr<Panel>;

// ---------------------------------------------------------------- the selected clip: clip_panels.cpp
PanelPtr speed(Desk& desk);
PanelPtr volume(Desk& desk);
PanelPtr animation(Desk& desk);
PanelPtr transform(Desk& desk);
PanelPtr blend(Desk& desk);

// ---------------------------------------------------------------- its picture: look_panels.cpp
PanelPtr filter(Desk& desk);
PanelPtr effect(Desk& desk);
PanelPtr adjust(Desk& desk);
PanelPtr crop(Desk& desk);
PanelPtr mask(Desk& desk);
PanelPtr chromaKey(Desk& desk);
PanelPtr transition(Desk& desk);  // to the clip after it
PanelPtr shapeColor(Desk& desk);

// ---------------------------------------------------------------- text: text_panels.cpp
PanelPtr text(Desk& desk, bool writing);
// What a new text says until the user writes: the first letter takes its place.
inline constexpr char kNewText[] = "Your text";

// ---------------------------------------------------------------- the project: project_panels.cpp
PanelPtr stickers(Desk& desk);
PanelPtr backdrops(Desk& desk);
PanelPtr canvas(Desk& desk);
PanelPtr captions(Desk& desk);
PanelPtr voice(Desk& desk);

}  // namespace claquete::ui::panels
