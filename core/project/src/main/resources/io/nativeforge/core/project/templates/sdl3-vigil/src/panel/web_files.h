// The page itself: the files of web/, which cmake/embed_web.cmake puts into the program.
#pragma once

#include <span>
#include <string_view>

namespace vigil::panel {

struct WebFile {
    std::string_view path;  // "/app.js"
    std::string_view type;
    std::string_view content;
};

std::span<const WebFile> webFiles();

}  // namespace vigil::panel
