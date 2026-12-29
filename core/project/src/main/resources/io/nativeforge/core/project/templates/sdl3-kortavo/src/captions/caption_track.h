#pragma once

#include <string>
#include <vector>

#include "captions/cue.h"
#include "timeline/project.h"

namespace kortavo::captions {

// Puts cues on the caption track, in the style of the captions there are. Where they would overlap, the earlier ends
// sooner. `replace` clears the track first. Each language has a track of its own, so that several can be seen at once: a
// new one gets a place beside the others.
void addToProject(timeline::Project& project, const std::vector<Cue>& cues, bool replace, const std::string& language = {});
std::vector<Cue> fromProject(const timeline::Project& project, const std::string& language);
// Those there are captions in, the first one first. An empty one is captions of which nobody said the language.
std::vector<std::string> languagesOf(const timeline::Project& project);
void removeLanguage(timeline::Project& project, const std::string& language);

// Every caption of a language looks the same: a change of one goes to all.
void styleAll(timeline::Project& project, const timeline::Clip& like);
// Of a size that can be read on a canvas of this shape.
timeline::Clip defaultCaption(const timeline::Canvas& canvas);

}  // namespace kortavo::captions
