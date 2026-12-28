// Finds people, other movement, new lights and a covered camera in a stream of gray frames.
//
//   frame -> grid -> differences to the empty scene -> blobs -> tracks -> person, motion or light
//
// It is plain C++17 without files, threads or clocks, so the same code runs on the ESP32, on the phone and in the tests.
// docs/DETECTION.md explains each step and its limits.
#pragma once

#include <cstdint>
#include <vector>

#include "background.h"
#include "blobs.h"
#include "detection.h"
#include "image.h"
#include "person_classifier.h"
#include "settings.h"
#include "tracker.h"

namespace vigil::vision {

// What a heat sensor (PIR) next to the camera says. It sees warm bodies, which a camera cannot.
enum class Heat : uint8_t { NoSensor, Nothing, Body };

struct DetectorLimits {
    int gridSide = 80;         // cells along the frame's long side: memory grows with its square
    int windowsPerFrame = 6;   // tries of the person classifier: time grows with it
};

class MotionDetector {
public:
    explicit MotionDetector(DetectorLimits limits = {}) : limits_(limits) {}

    void configure(const DetectionSettings& settings) { settings_ = settings; }

    // `now` is any clock in milliseconds. A frame of another size starts over.
    Analysis analyze(const GrayImage& frame, uint32_t now, Heat heat = Heat::NoSensor);

private:
    enum class Phase : uint8_t {
        Learning,  // the first frames
        Watching,
        Settling,  // after the whole frame changed at once
    };

    void restart(const GrayImage& frame, uint32_t now);
    bool changedAtOnce() const;
    void settle(uint32_t now, Analysis& analysis);
    void markDifferences(Analysis& analysis);
    void lookForPeople(const GrayImage& frame);
    void judge(const Track& track, Heat heat, Analysis& analysis) const;
    Area areaOf(const CellBox& box) const;

    DetectorLimits limits_;
    DetectionSettings settings_;

    GridSize size_;
    std::vector<uint8_t> cells_, before_, marks_;
    Background empty_;
    BlobFinder blobFinder_;
    Tracker tracker_;
    PersonClassifier classifier_;

    Phase phase_ = Phase::Learning;
    Kind upset_ = Kind::None;    // what changed the whole frame
    uint32_t phaseBegan_ = 0;
    uint32_t lastFrame_ = 0;
    size_t nextTrack_ = 0;
};

}  // namespace vigil::vision
