// Videos and sound that run backwards. Phones decode forwards only, so the part a clip uses is written to a file of its
// own, the other way around (engine/reverser.h); here a clip goes from one file to the other and back.
#pragma once

#include "base/status.h"
#include "timeline/project.h"

namespace kortavo::edit {

// The file the clip has to go to: the original of a reversed one, or a reversed one that has all the clip uses. Null
// when it must be made first.
const timeline::Asset* otherWayAround(const timeline::Project& project, const timeline::Clip& clip);
// The same part of the same recording, in the other direction.
Status turnAround(timeline::Project& project, timeline::ClipId id, timeline::AssetId other);

}  // namespace kortavo::edit
