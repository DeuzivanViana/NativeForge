#pragma once

#include "studio/session.h"
#include "studio/worker.h"

namespace claquete::studio {

// Finds the beats of the selected clip's file and marks them, for other clips to snap to. A second time takes them away.
void markBeats(Session& session, Worker& worker);

}  // namespace claquete::studio
