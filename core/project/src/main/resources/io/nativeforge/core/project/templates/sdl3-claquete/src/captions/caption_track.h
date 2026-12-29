#pragma once

#include "captions/cue.h"
#include "timeline/project.h"

namespace claquete::captions {

// Puts cues on the caption track, in the style of the captions there are. Where they would overlap, the earlier ends
// sooner. `replace` clears the track first.
void addToProject(timeline::Project& project, const std::vector<Cue>& cues, bool replace);
std::vector<Cue> fromProject(const timeline::Project& project);

// Every caption looks the same: a change of one goes to all.
void styleAll(timeline::Project& project, const timeline::Clip& like);
// Of a size that can be read on a canvas of this shape.
timeline::Clip defaultCaption(const timeline::Canvas& canvas);

}  // namespace claquete::captions
