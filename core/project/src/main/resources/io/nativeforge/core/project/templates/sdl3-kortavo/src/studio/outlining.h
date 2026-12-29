#pragma once

#include "studio/session.h"

namespace kortavo::studio {

// Makes the selected text or ready shape a path, whose points can be moved. It looks the same as before; a text can no
// longer be written afterwards.
Status toPath(Session& session);

}  // namespace kortavo::studio
