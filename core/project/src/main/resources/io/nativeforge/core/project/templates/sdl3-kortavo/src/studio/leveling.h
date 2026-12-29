#pragma once

#include "studio/session.h"
#include "studio/worker.h"

namespace kortavo::studio {

// Sets the volume of the selected clip so that it is as loud as others that were leveled, and nothing clips.
void levelVolume(Session& session, Worker& worker);

}  // namespace kortavo::studio
