#pragma once

#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <string>

#include "audio/analysis.h"
#include "base/pixels.h"
#include "timeline/project.h"

namespace kortavo::engine {

// Small pictures and waveforms on the disk, so that a project opens with its timeline drawn. Two files for each
// imported one, which can be deleted at any time. From any thread.
class PreviewCache {
public:
    // In an existing folder or one that can be made; an empty name keeps nothing.
    explicit PreviewCache(std::string folder);

    std::shared_ptr<const Pixels> picture(const timeline::Asset& asset, Micros time);
    void add(const timeline::Asset& asset, Micros time, const Pixels& pixels);

    std::shared_ptr<const audio::Waveform> waveform(const timeline::Asset& asset) const;
    void add(const timeline::Asset& asset, const audio::Waveform& waveform) const;

private:
    // Where in the file each picture is.
    using Index = std::map<Micros, long>;

    std::string pathFor(const timeline::Asset& asset, const char* extension) const;
    Index& indexOf(const timeline::Asset& asset);

    std::string folder_;
    std::mutex mutex_;
    std::map<timeline::AssetId, Index> indexes_;
};

}  // namespace kortavo::engine
