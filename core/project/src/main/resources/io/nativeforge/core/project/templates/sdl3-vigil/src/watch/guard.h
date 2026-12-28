// The watch itself: it passes pictures from the camera to whoever analyses them, records what they find, and knows how
// everything is going. The screen and the web panel only ask and tell this class.
#pragma once

#include <array>
#include <atomic>
#include <deque>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "storage/clip_store.h"
#include "storage/journal.h"
#include "storage/settings.h"
#include "watch/camera.h"
#include "watch/device_link.h"
#include "watch/local_analyzer.h"
#include "watch/recorder.h"

namespace vigil::watch {

// Where things moved, for the panel: how often each part of the picture was in a detection.
class HeatMap {
public:
    static constexpr int kColumns = 16, kRows = 12;
    using Cells = std::array<uint32_t, kColumns * kRows>;

    void add(const vision::Analysis& analysis);
    const Cells& cells() const { return cells_; }

private:
    Cells cells_{};
};

struct ActivityPoint {
    int64_t time = 0;       // milliseconds since 1970
    uint16_t activity = 0;  // thousandths
    vision::Kind kind = vision::Kind::None;
};

struct GuardStatus {
    storage::Settings settings;
    bool cameraWorks = false;
    std::string camera;
    bool recording = false;
    bool byDevice = false;  // the ESP32 is looking, not the phone
    DeviceStatus device;
    vision::Verdict verdict;
    media::Size analysedSize;
    float framesPerSecond = 0;  // analysed ones
    uint32_t roundTrip = 0;     // milliseconds
    uint16_t analysisTime = 0;
    uint64_t framesAnalysed = 0;
    int64_t watchingSince = 0;  // seconds since 1970
};

class Guard {
public:
    // Called with the settings when they changed, to save them.
    using SaveSettings = std::function<void(const storage::Settings&)>;

    Guard(Camera& camera, storage::ClipStore& clips, storage::Journal& journal, const storage::Settings& settings, SaveSettings save);
    ~Guard();
    Guard(const Guard&) = delete;
    Guard& operator=(const Guard&) = delete;

    // An ESP32 may do the analysis. Without a link, or while it does not answer, the phone does it itself.
    void connectDevice(DeviceLink* link) { link_ = link; }
    void onAnalyzed(const AnalyzedFrame& frame, bool fromDevice);

    void start();
    void stop();
    // The app went to the background, where Android takes the camera away, or came back.
    void pause(bool paused) { paused_ = paused; }
    // How the phone is held, see CameraRequest.
    void setDeviceTurn(int degrees) { deviceTurn_ = degrees; }

    storage::Settings settings() const;
    void change(const storage::Settings& settings, const std::string& byWhom);

    GuardStatus status() const;
    std::vector<ActivityPoint> history() const;
    HeatMap::Cells heatMap() const;

    // The camera's picture for people, at most 640 x 480, and a number that changes with it.
    std::shared_ptr<const media::RgbPicture> livePicture(uint64_t* number = nullptr) const;
    // The one that was analysed last, as the ESP32 got it.
    std::shared_ptr<const media::GrayPicture> analysedPicture(uint64_t* number = nullptr) const;

private:
    void work();
    void keepCameraRunning(int64_t now);
    void handleFrame(const CameraFrame& frame, int64_t now);
    void followAlarm(int64_t now);
    void say(const std::string& text);
    Analyzer& currentAnalyzer();
    storage::StreamQuality affordableQuality(const storage::Settings& settings) const;

    Camera& camera_;
    storage::ClipStore& clips_;
    storage::Journal& journal_;
    SaveSettings save_;
    std::atomic<DeviceLink*> link_{nullptr};

    // Used by the worker thread alone.
    Recorder recorder_;
    CameraRequest running_;
    bool cameraRuns_ = false;
    int64_t nextCameraTry_ = 0, nextAnalysis_ = 0, nextPreview_ = 0;
    vision::Alarm followed_;

    mutable std::mutex mutex_;
    GuardStatus status_;
    std::deque<ActivityPoint> history_;
    std::deque<int64_t> analysisTimes_;
    HeatMap heatMap_;
    std::shared_ptr<const media::RgbPicture> live_;
    std::shared_ptr<const media::GrayPicture> analysed_;
    uint64_t liveNumber_ = 0;

    std::atomic<bool> watching_{false}, paused_{false};
    std::atomic<int> deviceTurn_{0};
    std::thread worker_;
    LocalAnalyzer local_;  // last: its thread calls onAnalyzed
};

}  // namespace vigil::watch
