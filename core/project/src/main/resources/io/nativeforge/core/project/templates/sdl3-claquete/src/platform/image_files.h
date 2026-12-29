#pragma once

#include <string>

#include "base/pixels.h"
#include "base/status.h"
#include "media/frame.h"

namespace claquete::platform {

// A photo, upright, no larger than a movie needs. Null when it cannot be read.
media::FramePtr loadImage(const std::string& path);
Status savePng(const Pixels& pixels, const std::string& path);

}  // namespace claquete::platform
