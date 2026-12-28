// Follows blobs from frame to frame. One frame proves little; what something does for a second tells it from noise.
#pragma once

#include <array>
#include <cstdint>
#include <vector>

#include "appearance.h"
#include "blobs.h"

namespace vigil::vision {

struct Track {
    bool active = false;
    CellBox box;
    uint32_t firstSeen = 0, lastSeen = 0;  // milliseconds
    int sightings = 0;
    int missed = 0;            // frames in a row without it
    int asThing = 0, asLight = 0;
    int upright = 0;           // sightings with the shape of a standing person
    float startX = 0, startY = 0;
    float travelled = 0;       // the farthest it got from where it began, in cells
    float moving = 0;          // recent part of its cells that change between frames
    int windowsTried = 0;      // where the person classifier looks next
    int looks = 0;             // frames in which it looked
    int recognised = 0;        // and saw a person
    float bestScore = 0;

    uint32_t age() const { return lastSeen - firstSeen; }
    bool isLight() const { return asLight > asThing; }
    bool isMoving() const { return moving > 0.06f; }
    bool hasTravelled() const;
};

class Tracker {
public:
    static constexpr int kMostTracks = 8;
    using Tracks = std::array<Track, kMostTracks>;

    void clear() { tracks_ = {}; }
    // Matches the blobs of a new frame with what is being followed.
    void update(const std::vector<Blob>& blobs, const Scene& scene, uint32_t now);

    Tracks& tracks() { return tracks_; }

private:
    Track* closest(const CellBox& box, const std::array<bool, kMostTracks>& taken);
    Track* freeSlot();

    Tracks tracks_{};
};

}  // namespace vigil::vision
