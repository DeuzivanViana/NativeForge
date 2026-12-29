#pragma once

#include <optional>

#include "timeline/project.h"

namespace kortavo::edit {

// The marker closest to `time`, when one is within `reach`.
std::optional<Micros> markerNear(const timeline::Project& project, Micros time, Micros reach);
// Marks `time`, or takes away the marker that is there.
void toggleMarker(timeline::Project& project, Micros time, Micros reach);

}  // namespace kortavo::edit
