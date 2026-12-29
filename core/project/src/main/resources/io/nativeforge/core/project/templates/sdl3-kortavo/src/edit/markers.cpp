#include "edit/markers.h"

#include <algorithm>

#include "edit/snapping.h"

namespace kortavo::edit {

std::optional<Micros> markerNear(const timeline::Project& project, Micros time, Micros reach) { return snap(project.markers, time, reach).target; }

void toggleMarker(timeline::Project& project, Micros time, Micros reach) {
    if (const auto near = markerNear(project, time, reach)) std::erase(project.markers, *near);
    else project.markers.insert(std::upper_bound(project.markers.begin(), project.markers.end(), time), time);
}

}  // namespace kortavo::edit
