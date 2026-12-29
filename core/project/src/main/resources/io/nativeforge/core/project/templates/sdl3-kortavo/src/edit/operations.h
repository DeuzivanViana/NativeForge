// Everything that can be done to clips. Each works on a project that is a copy: when it fails, the copy is thrown away
// (see Editor), so none has to clean up after itself.
#pragma once

#include <string>

#include "base/status.h"
#include "edit/placement.h"

namespace kortavo::edit {

// ---------------------------------------------------------------- adding
timeline::AssetId addAsset(Project& project, timeline::Asset asset);
// A picture or video into the main track, at the cut nearest to `at`.
ClipId insertIntoMain(Project& project, timeline::AssetId asset, Micros at);
// Media over the main track, or sound under it, starting at `at`.
ClipId addMedia(Project& project, timeline::AssetId asset, Micros at);
// Anything else: text, stickers, backdrops, effects.
ClipId addClip(Project& project, timeline::Content content, Micros at, Micros duration);
ClipId insertContentIntoMain(Project& project, timeline::Content content, Micros at, Micros duration);

// ---------------------------------------------------------------- cutting
// Cuts a clip in two; the right half is the new one.
Status split(Project& project, ClipId id, Micros at, ClipId* right = nullptr);
void remove(Project& project, ClipId id);
ClipId duplicate(Project& project, ClipId id);
struct Span {
    Micros from, to;
};
// Takes these parts, in order, out of the main track.
void cutOut(Project& project, const std::vector<Span>& spans);
// Moves an edge to `at`, as far as its file and its neighbours allow.
void trimStart(Project& project, ClipId id, Micros at);
void trimEnd(Project& project, ClipId id, Micros at);

// ---------------------------------------------------------------- moving
// Off the main track: to `start`, on the same track when there is room. `lanes` goes up or down among tracks of the kind.
void moveTo(Project& project, ClipId id, Micros start, int lanes = 0);
// On the main track: to between the clips that surround `at`.
void reorder(Project& project, ClipId id, Micros at);
Status liftToOverlay(Project& project, ClipId id);
Status dropToMain(Project& project, ClipId id);
// Gives a clip off the main track another content, and with it a track where that belongs.
void reform(Project& project, ClipId id, const std::function<void(Clip&)>& change);

// ---------------------------------------------------------------- media
// Every photo of the main track is seen this long. Returns how many there are.
int setPictureTimes(Project& project, Micros duration);
void setSpeed(Project& project, ClipId id, double speed);
// Holds the picture at `at` for a while: cuts there and puts a still picture in between.
Status freezeFrame(Project& project, ClipId id, Micros at, Micros duration, ClipId* still = nullptr);
// The sound of a video becomes a clip of its own.
Status detachAudio(Project& project, ClipId id, ClipId* sound = nullptr);
// Another file in the same place, with the same look.
Status replaceMedia(Project& project, ClipId id, timeline::AssetId asset);

// ---------------------------------------------------------------- transitions
// The longest a transition after this clip can be; 0 when nothing follows it.
Micros longestTransition(const Project& project, ClipId id);
void setTransition(Project& project, ClipId id, const std::string& transition, Micros duration);
void setAllTransitions(Project& project, const std::string& transition, Micros duration);

}  // namespace kortavo::edit
