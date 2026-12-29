#pragma once

#include "timeline/project.h"

namespace kortavo::engine {

// A project of nothing but one part of one file, as large as it is: to look at a file, or to write it anew.
inline timeline::Project soloProject(timeline::Asset asset, Micros from, Micros length) {
    timeline::Project project;
    asset.id = project.newId<timeline::AssetId>();
    project.canvas.ratioWidth = std::max(asset.width, 1);
    project.canvas.ratioHeight = std::max(asset.height, 1);
    timeline::Clip clip;
    clip.id = project.newId<timeline::ClipId>();
    clip.duration = length;
    clip.content = timeline::MediaContent{.asset = asset.id, .sourceStart = from};
    project.assets.push_back(std::move(asset));
    project.main().clips.push_back(std::move(clip));
    return project;
}

}  // namespace kortavo::engine
