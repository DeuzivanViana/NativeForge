#pragma once

#include <string>
#include <string_view>

#include "base/status.h"
#include "timeline/project.h"

namespace claquete::storage {

// Projects as JSON. Files of newer or older versions open as far as they are understood: what is missing gets its
// default, and what makes no sense is refused or left out, since files can come from anywhere.
std::string toJson(const timeline::Project& project);
Status fromJson(std::string_view json, timeline::Project& project);

}  // namespace claquete::storage
