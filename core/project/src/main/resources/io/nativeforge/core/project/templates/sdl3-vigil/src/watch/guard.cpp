#include "watch/guard.h"

#include <algorithm>
#include <chrono>

#include "base/clock.h"

namespace vigil::watch {
namespace {

constexpr auto kLoopPause = std::chrono::milliseconds(5);
constexpr int64_t kCameraRetry = 2000, kPreviewEvery = 80;  // milliseconds
constexpr size_t kMostHistory = 600, kRateWindow = 20;
constexpr int64_t kHistoryStep = 500;                       // milliseconds between two points
constexpr media::Size kLiveSize{640, 480};
constexpr int kThumbnailQuality = 80;

int64_t wallMs() {
    return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch()).count();
}

const char* describe(vision::Kind kind) {
    switch (kind) {
        case vision::Kind::Person: return "Person";
        case vision::Kind::Motion: return "Movement";
        case vision::Kind::Light: return "Change of light";
        case vision::Kind::Tamper: return "Camera covered or turned";
        case vision::Kind::None: break;
    }
    return "Nothing";
}

}  // namespace

void HeatMap::add(const vision::Analysis& analysis) {
    for (int i = 0; i < analysis.count; i++) {
        const vision::Detection& found = analysis.detections[static_cast<size_t>(i)];
        // A change of the whole picture says nothing about a place.
        if (found.kind != vision::Kind::Person && found.kind != vision::Kind::Motion) continue;
        const vision::Area& area = found.area;
        const int left = area.x * kColumns / 1000, right = std::min((area.x + area.width) * kColumns / 1000, kColumns - 1);
        const int top = area.y * kRows / 1000, bottom = std::min((area.y + area.height) * kRows / 1000, kRows - 1);
        for (int y = top; y <= bottom; y++) {
            for (int x = left; x <= right; x++) cells_[static_cast<size_t>(y * kColumns + x)]++;
        }
    }
}

Guard::Guard(Camera& camera, storage::ClipStore& clips, storage::Journal& journal, const storage::Settings& settings, SaveSettings save)
    : camera_(camera), clips_(clips), journal_(journal), save_(std::move(save)), recorder_(clips),
      local_([this](const AnalyzedFrame& frame) { onAnalyzed(frame, false); }) {
    status_.settings = settings;
    local_.configure(settings.detection);
}

Guard::~Guard() { stop(); }

void Guard::start() {
    if (watching_.exchange(true)) return;
    {
        const std::lock_guard lock(mutex_);
        status_.watchingSince = wallSeconds();
    }
    worker_ = std::thread([this] { work(); });
}

void Guard::stop() {
    if (!watching_.exchange(false)) return;
    worker_.join();
}

void Guard::say(const std::string& text) { journal_.add(storage::Topic::Alarm, text); }

storage::Settings Guard::settings() const {
    const std::lock_guard lock(mutex_);
    return status_.settings;
}

void Guard::change(const storage::Settings& settings, const std::string& byWhom) {
    storage::Settings before;
    {
        const std::lock_guard lock(mutex_);
        before = status_.settings;
        status_.settings = settings;
    }
    if (settings == before) return;
    local_.configure(settings.detection);
    if (DeviceLink* link = link_) link->configure(settings.detection);
    clips_.setLimit(uint64_t{settings.storageLimitMb} << 20);
    if (settings.armed != before.armed) journal_.add(storage::Topic::Security, (settings.armed ? "Armed " : "Disarmed ") + byWhom);
    save_(settings);
}

GuardStatus Guard::status() const {
    const DeviceLink* link = link_;
    const DeviceStatus device = link != nullptr ? link->status() : DeviceStatus{};
    const std::lock_guard lock(mutex_);
    GuardStatus status = status_;
    status.device = device;
    return status;
}

std::vector<ActivityPoint> Guard::history() const {
    const std::lock_guard lock(mutex_);
    return {history_.begin(), history_.end()};
}

HeatMap::Cells Guard::heatMap() const {
    const std::lock_guard lock(mutex_);
    return heatMap_.cells();
}

std::shared_ptr<const media::RgbPicture> Guard::livePicture(uint64_t* number) const {
    const std::lock_guard lock(mutex_);
    if (number != nullptr) *number = liveNumber_;
    return live_;
}

std::shared_ptr<const media::GrayPicture> Guard::analysedPicture(uint64_t* number) const {
    const std::lock_guard lock(mutex_);
    if (number != nullptr) *number = status_.framesAnalysed;
    return analysed_;
}

Analyzer& Guard::currentAnalyzer() {
    DeviceLink* link = link_;
    const bool answers = link != nullptr && link->isAnswering();
    const std::lock_guard lock(mutex_);
    const bool byDevice = answers && status_.settings.analysis == storage::AnalysisBy::Automatic;
    status_.byDevice = byDevice;
    return byDevice ? static_cast<Analyzer&>(*link) : local_;
}

storage::StreamQuality Guard::affordableQuality(const storage::Settings& settings) const {
    const DeviceLink* link = link_;
    const DeviceStatus device = link != nullptr ? link->status() : DeviceStatus{};
    auto quality = settings.stream;
    const auto pixels = [&quality] { return static_cast<uint32_t>(profileOf(quality).longSide * profileOf(quality).shortSide); };
    while (device.connected && settings.analysis == storage::AnalysisBy::Automatic && quality != storage::StreamQuality::Light && pixels() > device.mostPixels) {
        quality = static_cast<storage::StreamQuality>(static_cast<int>(quality) - 1);
    }
    return quality;
}

void Guard::work() {
    while (watching_) {
        const int64_t now = steadyMs();
        keepCameraRunning(now);
        if (cameraRuns_) {
            camera_.drainVideo([this](media::VideoSample sample) { recorder_.addVideo(camera_.videoFormat(), std::move(sample)); });
            if (CameraFrame frame; camera_.nextFrame(frame)) handleFrame(frame, now);
        }
        followAlarm(now);
        std::this_thread::sleep_for(kLoopPause);
    }
    recorder_.stop();
    camera_.stop();
    cameraRuns_ = false;
}

void Guard::keepCameraRunning(int64_t now) {
    const storage::Settings wanted = settings();
    const storage::VideoProfile& video = profileOf(wanted.video);
    const CameraRequest request{wanted.frontCamera, video.size, video.bitsPerSecond, deviceTurn_};
    const bool shouldRun = !paused_;
    const bool fine = cameraRuns_ && camera_.isWorking() && request == running_;
    if (shouldRun == cameraRuns_ && (!shouldRun || fine)) return;
    if (cameraRuns_) {
        recorder_.restartVideo();
        camera_.stop();
        cameraRuns_ = false;
        nextCameraTry_ = 0;
    }
    if (shouldRun && now >= nextCameraTry_) {
        nextCameraTry_ = now + kCameraRetry;
        cameraRuns_ = camera_.start(request);
        running_ = request;
    }
    const std::lock_guard lock(mutex_);
    if (status_.cameraWorks != cameraRuns_) journal_.add(storage::Topic::System, cameraRuns_ ? "The camera is on" : "The camera is off");
    status_.cameraWorks = cameraRuns_;
    status_.camera = cameraRuns_ ? camera_.description() : "";
    if (!cameraRuns_) {
        // An old picture must not pass for what is happening now.
        live_ = nullptr;
        analysed_ = nullptr;
        status_.verdict = {};
    }
}

void Guard::handleFrame(const CameraFrame& frame, int64_t now) {
    if (now >= nextPreview_) {
        nextPreview_ = now + kPreviewEvery;
        const media::Size size = uprightSize(frame.image, frame.rotation, kLiveSize.width, kLiveSize.height);
        auto picture = std::make_shared<const media::RgbPicture>(toRgb(frame.image, frame.rotation, size));
        const std::lock_guard lock(mutex_);
        live_ = std::move(picture);
        liveNumber_++;
    }
    Analyzer& analyzer = currentAnalyzer();
    if (now < nextAnalysis_ || !analyzer.isReady()) return;
    const storage::StreamProfile& stream = profileOf(affordableQuality(settings()));
    // Counted from when it was due, so the rate is right although the camera has its own rhythm.
    nextAnalysis_ = std::max(nextAnalysis_ + 1000 / stream.framesPerSecond, now - 1000 / stream.framesPerSecond);
    const media::Size size = uprightSize(frame.image, frame.rotation, stream.longSide, stream.shortSide);
    analyzer.submit(std::make_shared<const media::GrayPicture>(toGray(frame.image, frame.rotation, size)), static_cast<uint32_t>(now));
}

void Guard::onAnalyzed(const AnalyzedFrame& frame, bool fromDevice) {
    const std::lock_guard lock(mutex_);
    // A late answer of whoever was replaced meanwhile does not count.
    if (!status_.cameraWorks || fromDevice != status_.byDevice) return;
    const vision::Analysis& analysis = frame.report.verdict.analysis;
    status_.verdict = frame.report.verdict;
    status_.roundTrip = frame.roundTrip;
    status_.analysisTime = frame.report.health.analysisTime;
    status_.analysedSize = frame.picture->size;
    status_.framesAnalysed++;
    analysed_ = frame.picture;
    heatMap_.add(analysis);

    analysisTimes_.push_back(steadyMs());
    if (analysisTimes_.size() > kRateWindow) analysisTimes_.pop_front();
    const int64_t span = analysisTimes_.back() - analysisTimes_.front();
    status_.framesPerSecond = span > 0 ? static_cast<float>(analysisTimes_.size() - 1) * 1000 / static_cast<float>(span) : 0;

    const vision::Kind kind = analysis.strongest().kind;
    const int64_t time = wallMs();
    if (history_.empty() || time - history_.back().time >= kHistoryStep) {
        history_.push_back({time, analysis.activity, kind});
        if (history_.size() > kMostHistory) history_.pop_front();
    } else {
        history_.back().activity = std::max(history_.back().activity, analysis.activity);
        history_.back().kind = std::max(history_.back().kind, kind);
    }
}

void Guard::followAlarm(int64_t now) {
    vision::Verdict verdict;
    {
        const std::lock_guard lock(mutex_);
        verdict = status_.verdict;
        if (!status_.settings.armed || !status_.cameraWorks) verdict.alarm = {};
    }
    const vision::Alarm& alarm = verdict.alarm;
    if (alarm.active && (!followed_.active || alarm.kind > followed_.kind)) {
        say(std::string(describe(alarm.kind)) + ", " + std::to_string(alarm.confidence) + "% sure");
    }
    followed_ = alarm;
    const bool written = recorder_.follow(verdict, now, [this] {
        const auto picture = livePicture();
        return picture ? toJpeg(*picture, kThumbnailQuality) : std::vector<uint8_t>();
    });
    if (!written) recorder_.stop();
    const std::lock_guard lock(mutex_);
    status_.recording = recorder_.isRecording();
}

}  // namespace vigil::watch
