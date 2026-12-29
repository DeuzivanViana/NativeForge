#pragma once

#include "studio/session.h"
#include "studio/worker.h"

namespace kortavo::studio {

// Takes the parts of the main track out in which nobody speaks. One step to undo.
void cutSilences(Session& session, Worker& worker);

}  // namespace kortavo::studio
