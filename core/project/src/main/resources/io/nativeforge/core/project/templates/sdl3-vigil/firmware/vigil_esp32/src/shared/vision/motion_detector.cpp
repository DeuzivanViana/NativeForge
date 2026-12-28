#include "motion_detector.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>

namespace vigil::vision {
namespace {

// Milliseconds.
constexpr uint32_t kLearningTime = 1500;
constexpr uint32_t kShortestSettling = 1000, kLongestSettling = 5000;
constexpr uint32_t kLightProof = 250, kMotionProof = 350;       // how long something must last to count
constexpr uint32_t kFaintProof = 90;                            // two frames: a faint shadow is soon gone
constexpr uint32_t kShapeProof = 1000, kShapeProofWithHeat = 400;
constexpr float kFastLearning = 250, kSceneLearning = 6000;     // time to learn two thirds of a change
constexpr float kThingLearning = 45000, kLightLearning = 8000;  // a parked car becomes part of the scene in minutes

constexpr uint8_t kFaintCertainty = 50;  // percent, for what only Sensitivity::Max reports
constexpr int kJump = 16;               // gray levels between two frames
constexpr float kWholeFrame = 0.5f;     // part of the frame that must jump
constexpr float kSameScene = 0.4f;      // less of the texture left: the camera looks elsewhere, or at nothing
constexpr float kPersonScore = 1.8f;    // from here on, things that only stand like a person are rare
constexpr int kPersonProof = 2;         // frames
constexpr int kMostLooksPerProof = 5;   // someone who walks by is recognised at least in one look of five
constexpr int kSmallestPerson = 26;     // pixels of height the classifier can use

struct Thresholds {
    int difference;     // gray levels
    float leastCells;   // part of the grid
};

Thresholds thresholdsFor(Sensitivity sensitivity) {
    switch (sensitivity) {
        case Sensitivity::Low: return {24, 0.008f};
        case Sensitivity::High: return {10, 0.0018f};
        case Sensitivity::Max: return {4, 0.0008f};
        case Sensitivity::Normal: break;
    }
    return {15, 0.0035f};
}

// Where the classifier looks around a blob: it may hold a shadow too, or lack the legs. Parts of the blob's height.
struct Guess {
    float right, down, scale;
};
constexpr std::array<Guess, 12> kGuesses = {{
    {0, 0, 1.0f}, {0, 0, 1.15f}, {0, -0.05f, 0.88f}, {0.07f, 0, 1.0f}, {-0.07f, 0, 1.0f}, {0, 0.06f, 1.3f},
    {0.05f, 0, 1.15f}, {-0.05f, 0, 1.15f}, {0, -0.1f, 0.78f}, {0, 0.15f, 1.5f}, {0.07f, -0.05f, 0.88f}, {-0.07f, -0.05f, 0.88f},
}};

float rateFor(float milliseconds, float time) { return 1 - std::exp(-milliseconds / time); }

uint8_t percent(float value) { return static_cast<uint8_t>(std::clamp(value, 0.0f, 99.0f)); }

}  // namespace

void MotionDetector::restart(const GrayImage& frame, uint32_t now) {
    size_ = GridSize::of(frame, limits_.gridSide);
    const auto count = static_cast<size_t>(size_.cells());
    cells_.assign(count, 0);
    marks_.assign(count, 0);
    reduce(frame, size_, cells_.data());
    before_ = cells_;
    empty_.reset(cells_.data(), size_.cells());
    blobFinder_.resize(size_);
    tracker_.clear();
    phase_ = Phase::Learning;
    phaseBegan_ = now;
    lastFrame_ = now;
}

Analysis MotionDetector::analyze(const GrayImage& frame, uint32_t now, Heat heat) {
    if (!(GridSize::of(frame, limits_.gridSide) == size_) || size_.cells() == 0) restart(frame, now);
    before_.swap(cells_);
    reduce(frame, size_, cells_.data());
    const float elapsed = static_cast<float>(std::min<uint32_t>(now - lastFrame_, 1000));
    lastFrame_ = now;

    Analysis analysis;
    uint32_t sum = 0;
    for (const uint8_t cell : cells_) sum += cell;
    analysis.brightness = static_cast<uint8_t>(sum / cells_.size());
    analysis.noise = static_cast<uint8_t>(std::min(empty_.averageFlicker() * 10, 255.0f));

    if (phase_ == Phase::Learning && now - phaseBegan_ >= kLearningTime) phase_ = Phase::Watching;
    if (phase_ == Phase::Watching && changedAtOnce()) {
        const Scene scene{size_, cells_.data(), before_.data(), marks_.data(), empty_};
        upset_ = remainingTexture(scene) < kSameScene ? Kind::Tamper : Kind::Light;
        phase_ = Phase::Settling;
        phaseBegan_ = now;
        tracker_.clear();
    }
    if (phase_ == Phase::Settling) settle(now, analysis);
    if (phase_ != Phase::Watching) {
        analysis.learning = true;
        std::fill(marks_.begin(), marks_.end(), uint8_t{0});
        const float rate = rateFor(elapsed, kFastLearning);
        empty_.learn(cells_.data(), marks_.data(), rate, rate);
        return analysis;
    }

    markDifferences(analysis);
    const int least = std::max(4, static_cast<int>(thresholdsFor(settings_.sensitivity).leastCells * static_cast<float>(size_.cells())));
    const std::vector<Blob>& blobs = blobFinder_.find(marks_, least);
    tracker_.update(blobs, {size_, cells_.data(), before_.data(), marks_.data(), empty_}, now);
    lookForPeople(frame);
    const bool everyChange = settings_.sensitivity == Sensitivity::Max;
    bool forgetSoon = !blobs.empty();
    for (const Track& track : tracker_.tracks()) {
        if (!track.active || track.missed > 0) continue;
        judge(track, heat, analysis);
        // With Max, what stays where it is must not go on raising the alarm.
        forgetSoon = forgetSoon && (track.isLight() || (everyChange && !track.isMoving()));
    }
    empty_.learn(cells_.data(), marks_.data(), rateFor(elapsed, kSceneLearning), rateFor(elapsed, forgetSoon ? kLightLearning : kThingLearning));
    return analysis;
}

bool MotionDetector::changedAtOnce() const {
    int changed = 0;
    for (size_t i = 0; i < cells_.size(); i++) changed += std::abs(cells_[i] - before_[i]) >= kJump;
    return static_cast<float>(changed) > kWholeFrame * static_cast<float>(cells_.size());
}

void MotionDetector::settle(uint32_t now, Analysis& analysis) {
    analysis.activity = 1000;
    analysis.add({upset_, 90, {0, 0, 1000, 1000}});
    int restless = 0;
    for (size_t i = 0; i < cells_.size(); i++) restless += std::abs(cells_[i] - before_[i]) >= kJump / 2;
    const bool calm = static_cast<float>(restless) < 0.1f * static_cast<float>(cells_.size());
    const uint32_t lasted = now - phaseBegan_;
    if (lasted < kShortestSettling || (!calm && lasted < kLongestSettling)) return;
    empty_.reset(cells_.data(), size_.cells());
    phase_ = Phase::Watching;
}

void MotionDetector::markDifferences(Analysis& analysis) {
    empty_.estimateGain(cells_.data());
    const int least = thresholdsFor(settings_.sensitivity).difference;
    int different = 0;
    for (int i = 0; i < size_.cells(); i++) {
        const auto at = static_cast<size_t>(i);
        const int threshold = least + static_cast<int>(3 * empty_.flicker(i));
        // A cell with its usual brightness has not changed, whatever the exposure of the rest: under a passing cloud
        // the part still in the sun is not a new light.
        marks_[at] = std::abs(cells_[at] - empty_.expected(i)) > threshold && std::abs(cells_[at] - empty_.usual(i)) > threshold;
        different += marks_[at];
    }
    analysis.activity = static_cast<uint16_t>(different * 1000 / size_.cells());
}

void MotionDetector::lookForPeople(const GrayImage& frame) {
    // A few tries per frame, for one track after the other, so every frame takes the same time.
    Tracker::Tracks& tracks = tracker_.tracks();
    const auto cell = static_cast<float>(size_.cell);
    for (size_t looked = 0; looked < tracks.size(); looked++) {
        nextTrack_ = (nextTrack_ + 1) % tracks.size();
        Track& track = tracks[nextTrack_];
        const float height = static_cast<float>(track.box.height()) * cell;
        if (!track.active || track.missed > 0 || track.sightings < 2 || !track.isMoving() || height < kSmallestPerson) continue;
        float best = -10;
        for (int i = 0; i < limits_.windowsPerFrame; i++) {
            const Guess& guess = kGuesses[static_cast<size_t>(track.windowsTried++) % kGuesses.size()];
            const PersonWindow window = PersonWindow::around(track.box.centerX() * cell + guess.right * height,
                                                             track.box.centerY() * cell + guess.down * height, height * guess.scale);
            best = std::max(best, classifier_.score(frame, window));
        }
        track.looks++;
        track.bestScore = std::max(track.bestScore, best);
        track.recognised += best >= kPersonScore;
        return;
    }
}

void MotionDetector::judge(const Track& track, Heat heat, Analysis& analysis) const {
    const Area area = areaOf(track.box);
    if (track.recognised >= kPersonProof && track.recognised * kMostLooksPerProof >= track.looks) {
        analysis.add({Kind::Person, percent(60 + 10 * track.bestScore + (heat == Heat::Body ? 10.0f : 0.0f)), area});
        return;
    }
    if (track.isLight()) {
        if (track.age() >= kLightProof) analysis.add({Kind::Light, 80, area});
        return;
    }
    const bool goesSomewhere = track.asThing * 2 >= track.sightings && track.isMoving() && track.hasTravelled();

    // Not recognised, but with the shape of a person: seen from the back of a chair, from above, or too close.
    const bool upright = track.upright * 3 > track.sightings * 2;
    const uint32_t proof = heat == Heat::Body ? kShapeProofWithHeat : kShapeProof;
    if (goesSomewhere && upright && heat != Heat::Nothing && track.age() >= proof) {
        analysis.add({Kind::Person, static_cast<uint8_t>(heat == Heat::Body ? 80 : 60), area});
    } else if (goesSomewhere && track.age() >= kMotionProof) {
        analysis.add({Kind::Motion, 75, area});
    } else if (settings_.sensitivity == Sensitivity::Max && track.age() >= kFaintProof) {
        analysis.add({Kind::Motion, kFaintCertainty, area});
    }
}

Area MotionDetector::areaOf(const CellBox& box) const {
    const auto across = [this](int cells) { return static_cast<int16_t>(cells * 1000 / size_.width); };
    const auto down = [this](int cells) { return static_cast<int16_t>(cells * 1000 / size_.height); };
    return {across(box.left), down(box.top), across(box.width()), down(box.height())};
}

}  // namespace vigil::vision
