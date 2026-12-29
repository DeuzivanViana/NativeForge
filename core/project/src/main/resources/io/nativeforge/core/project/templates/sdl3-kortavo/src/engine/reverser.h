#pragma once

#include <string>

#include "engine/exporter.h"

namespace kortavo::engine {

// Writes `length` of the file from `from` on to `path`, backwards, on the thread that calls it. Sound alone becomes a WAV
// file. What is unfinished is deleted.
Status reverse(const timeline::Asset& asset, Micros from, Micros length, const std::string& path, const ExportTools& tools, Progress& progress);

}  // namespace kortavo::engine
