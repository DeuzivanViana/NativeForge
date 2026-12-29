#pragma once

#include "studio/session.h"
#include "studio/worker.h"

namespace kortavo::studio {

// The selected clip runs the other way. The first time its file is written anew, backwards; from then on it only changes
// files.
void reverseClip(Session& session, Worker& worker);

}  // namespace kortavo::studio
