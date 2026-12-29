#pragma once

#include <optional>

#include "timeline/project.h"

namespace freecut::edit {

// Where to go from `from`: the next cut before (`direction` -1) or after it (1), on the track of the clip `around` or,
// without one, on the main track. Nothing when there is none left.
std::optional<Micros> nextCut(const timeline::Project& project, timeline::ClipId around, Micros from, int direction);

}  // namespace freecut::edit
