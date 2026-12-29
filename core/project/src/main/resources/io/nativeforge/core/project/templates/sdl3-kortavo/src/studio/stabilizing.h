#pragma once

#include "studio/session.h"
#include "studio/worker.h"

namespace kortavo::studio {

// Whether it is known how the camera moved during all of the clip.
bool motionKnown(const timeline::Project& project, const timeline::Clip& clip);
// Takes the trembling out of the selected clip, after a look at its video when that is still needed.
void stabilize(Session& session, Worker& worker);

}  // namespace kortavo::studio
