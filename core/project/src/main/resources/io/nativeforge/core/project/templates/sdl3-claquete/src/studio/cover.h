#pragma once

#include "studio/tools.h"
#include "studio/worker.h"

namespace claquete::studio {

// The picture of a project for the list, made on the worker.
void makeCover(Tools& tools, Worker& worker, const std::string& id, const timeline::Project& project);

// The picture at `time` as large as an export, saved for the gallery. `done` gets where it is.
void saveStill(Tools& tools, Worker& worker, const timeline::Project& project, Micros time, std::function<void(const Status&, const std::string& place)> done);

}  // namespace claquete::studio
