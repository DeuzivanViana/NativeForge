#pragma once

#include <vector>

#include "studio/session.h"
#include "studio/worker.h"

namespace claquete::studio {

// Where imported files go.
enum class ImportAs { Main, Overlay, Sound, Replacement };

// Copies the chosen files into the project, finds out what they are, and puts them on the timeline at the playhead.
// The worker must not outlive the session.
void importFiles(Session& session, Worker& worker, std::vector<PickedFile> files, ImportAs as);
// The same for a file that is in the project's folder already, such as a recording; it goes to `at`.
bool addRecording(Session& session, const std::string& path, Micros at);

}  // namespace claquete::studio
