#include "edit/cuts.h"

namespace kortavo::edit {

std::optional<Micros> nextCut(const timeline::Project& project, timeline::ClipId around, Micros from, int direction) {
    const timeline::Track* track = project.trackOf(around);
    std::optional<Micros> best;
    const auto look = [&](Micros cut) {
        if (direction < 0 ? cut < from && (!best || cut > *best) : cut > from && (!best || cut < *best)) best = cut;
    };
    look(0);
    look(project.duration());
    for (const timeline::Clip& clip : (track == nullptr ? project.main() : *track).clips) {
        look(clip.start);
        look(clip.end());
    }
    return best;
}

}  // namespace kortavo::edit
