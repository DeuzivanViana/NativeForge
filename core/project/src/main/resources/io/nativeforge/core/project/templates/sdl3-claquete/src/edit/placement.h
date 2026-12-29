// Where clips may lie: which track has room, the main track without gaps, and what moves along with it.
#pragma once

#include <functional>

#include "timeline/project.h"

namespace claquete::edit {

using timeline::Clip;
using timeline::ClipId;
using timeline::Project;
using timeline::Track;
using timeline::TrackKind;

// The kind of track a clip belongs on, besides the main one.
TrackKind naturalTrack(const Project& project, const Clip& clip);

bool hasRoom(const Track& track, Micros start, Micros end, ClipId except = ClipId::None);
// Puts the clip on the first track of its kind with room at its place, starting with `preferred`, or on a new one.
void place(Project& project, Clip clip, TrackKind kind, timeline::TrackId preferred = timeline::TrackId::None);
// Takes a clip off its track. The clip must exist.
Clip take(Project& project, ClipId id);
// Tracks without clips go, but for the main one.
void removeEmptyTracks(Project& project);

// Runs a change of the main track: closes its gaps after it and, in linked projects, moves what lies over a main clip
// along with that clip. Music stays where it is.
void changeMain(Project& project, const std::function<void(Track& main)>& change);

}  // namespace claquete::edit
