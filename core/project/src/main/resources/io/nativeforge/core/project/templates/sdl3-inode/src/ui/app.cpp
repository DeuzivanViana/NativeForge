#include "ui/app.h"

#include <algorithm>
#include <cmath>

#include "files/listing.h"
#include "files/operations.h"
#include "files/path.h"
#include "ui/browser_screen.h"
#include "ui/job_sheet.h"

namespace inode::ui {
namespace {

constexpr float kSlop = 9;                    // units a finger may move and still tap
constexpr uint64_t kDoubleTapMs = 320, kLeaveMs = 2000, kLookAgainMs = 1000;
constexpr float kFlingKeeps = 0.04f;          // of its speed after a second
constexpr float kSlowestFling = 30;           // units per second
constexpr float kWheelStep = 160;             // units
constexpr float kWheelZoom = 1.15f;
constexpr float kLongestFrame = 0.1f;         // seconds

// The panes start in the main volume and its Download folder.
std::array<std::string, 2> startFolders(const browser::Storage& storage) {
    const std::string root = storage.volumes().front().path;
    const std::string downloads = files::join(root, "Download");
    files::Item item;
    return {root, files::stat(downloads, item).ok() && item.directory ? downloads : root};
}

// What was unpacked in earlier runs is not needed any more.
void emptyScratch(const std::string& folder) {
    std::vector<files::Item> old;
    if (!files::list(folder, true, old).ok()) return;
    std::vector<std::string> paths;
    for (const files::Item& item : old) paths.push_back(files::join(folder, item.name));
    Progress progress;
    Report report;
    (void)files::remove(paths, progress, report);
}

}  // namespace

App::App(Parts parts)
    : parts_(std::move(parts)),
      saved_(parts_.settings.load()),
      browser_(saved_, startFolders(parts_.services.storage)),
      thumbnails_(parts_.pictures, parts_.services, parts_.wake),
      access_(parts_.services.storage.access()) {
    emptyScratch(parts_.services.storage.scratchFolder());
    layers_.push_back(std::make_unique<BrowserScreen>(*this));
}

App::~App() {
    job_.reset();  // stops the worker before anything it uses goes away
    saveSettings();
}

void App::resize(const Viewport& viewport) {
    viewport_ = viewport;
    pointer_.setSlop(kSlop * viewport.unit);
}

// ---------------------------------------------------------------- input

void App::onPointer(PointerAction action, Point at, uint64_t now) {
    switch (action) {
        case PointerAction::Down:
            pointer_.down(at, now);
            flingVelocity_ = 0;
            scroll_ = touch_.scrollAt(at);
            break;
        case PointerAction::Move: {
            const Point moved = pointer_.move(at, now);
            if (moved.x == 0 && moved.y == 0) break;
            if (scroll_.offset != nullptr) *scroll_.offset = std::clamp(*scroll_.offset - moved.y, 0.0f, scroll_.max);
            else top().onPan(moved);
            break;
        }
        case PointerAction::Up: released(pointer_.up(now), at, now); break;
        case PointerAction::Cancel: pointer_.cancel(); break;
    }
}

void App::released(Pointer::Release release, Point at, uint64_t now) {
    switch (release) {
        case Pointer::Release::Nothing: break;
        case Pointer::Release::Tap: tapped(at, now); break;
        case Pointer::Release::SwipeLeft: touch_.swipe(pointer_.start(), -1); break;
        case Pointer::Release::SwipeRight: touch_.swipe(pointer_.start(), 1); break;
        case Pointer::Release::Drag:
            if (scroll_.offset != nullptr) flingVelocity_ = pointer_.velocityY();
            break;
    }
}

void App::tapped(Point at, uint64_t now) {
    if (touch_.tap(at)) return;
    top().onTap(at);
    if (now - lastTap_ < kDoubleTapMs) {
        top().onDoubleTap(at);
        lastTap_ = 0;
    } else {
        lastTap_ = now;
    }
}

void App::onZoom(const Zoom& zoom) {
    pointer_.cancel();
    top().onZoom(zoom);
}

void App::onWheel(Point at, float steps) {
    if (const TouchMap::Scroll scroll = touch_.scrollAt(at); scroll.offset != nullptr) {
        *scroll.offset = std::clamp(*scroll.offset - steps * kWheelStep * viewport_.unit, 0.0f, scroll.max);
    } else {
        top().onZoom({at, at, std::pow(kWheelZoom, steps)});
    }
}

void App::onKey(Key key, uint64_t now) {
    if (key == Key::Back) back(now);
    else top().onKey(key);
}

void App::onText(std::string_view text) { top().onText(text); }

void App::back(uint64_t now) {
    if (top().onBack()) return;
    if (layers_.size() > 1) {
        close(top());
    } else if (now - lastBack_ < kLeaveMs) {
        running_ = false;
    } else {
        lastBack_ = now;
        notify("Press Back again to leave", Tone::Info);
    }
}

void App::onReturn() {
    if (job_ == nullptr) browser_.reload();
}

// ---------------------------------------------------------------- time

void App::update(uint64_t now) {
    closed_.clear();
    thumbnails_.update();
    if (pointer_.takeLongPress(now)) touch_.longPress(pointer_.start());
    fling(now);
    lastUpdate_ = now;
    const browser::Storage::Access access = parts_.services.storage.access();
    if (std::exchange(access_, access) != access && access == browser::Storage::Access::Granted) browser_.reload();
    if (!job_ && !pointer_.pressed() && now - lastLook_ >= kLookAgainMs) {
        browser_.lookAgain();
        lastLook_ = now;
    }
    if (job_ && job_->finished()) finishJob();
    if (!pointer_.pressed()) saveSettings();
}

void App::fling(uint64_t now) {
    if (flingVelocity_ == 0 || scroll_.offset == nullptr) return;
    const float seconds = std::min(static_cast<float>(now - lastUpdate_) / 1000.0f, kLongestFrame);
    const float before = *scroll_.offset;
    *scroll_.offset = std::clamp(before - flingVelocity_ * seconds, 0.0f, scroll_.max);
    flingVelocity_ *= std::pow(kFlingKeeps, seconds);
    const bool atTheEnd = seconds > 0 && *scroll_.offset == before;
    if (atTheEnd || std::fabs(flingVelocity_) < kSlowestFling * viewport_.unit) flingVelocity_ = 0;
}

bool App::isAnimating() const {
    return flingVelocity_ != 0 || pointer_.pressed() || toast_.isShown() || access_ == browser::Storage::Access::Asking ||
           std::any_of(layers_.begin(), layers_.end(), [](const auto& layer) { return layer->isAnimating(); });
}

void App::saveSettings() {
    browser::Settings current = browser_.settings();
    if (current == saved_) return;
    parts_.settings.save(current);
    saved_ = std::move(current);
}

void App::draw(Canvas& canvas, uint64_t now) {
    touch_.beginFrame();
    Painter painter(canvas, touch_, viewport_, now);
    // From the last layer that hides everything below it.
    auto first = layers_.end() - 1;
    while ((*first)->isOverlay()) --first;
    for (auto layer = first; layer != layers_.end(); ++layer) (*layer)->draw(painter);
    toast_.draw(painter);
    touch_.endFrame();
}

// ---------------------------------------------------------------- Workbench

void App::show(std::unique_ptr<Layer> layer) {
    stopScrolling();
    layers_.push_back(std::move(layer));
}

void App::close(const Layer& layer) {
    const auto found = std::find_if(layers_.begin() + 1, layers_.end(), [&layer](const auto& candidate) { return candidate.get() == &layer; });
    if (found == layers_.end()) return;
    stopScrolling();
    closed_.push_back(std::move(*found));
    layers_.erase(found);
}

// What was being scrolled may belong to a layer that goes away.
void App::stopScrolling() {
    scroll_ = {};
    flingVelocity_ = 0;
}

void App::notify(std::string message, Tone tone) { toast_.show(std::move(message), tone); }

void App::run(std::string title, Job::Work work, Job::Done done) {
    if (job_) {
        notify("Wait for the current task to finish", Tone::Problem);
        return;
    }
    job_ = std::make_unique<Job>(std::move(title), std::move(work), std::move(done), parts_.wake);
    auto sheet = std::make_unique<JobSheet>(*job_);
    jobSheet_ = sheet.get();
    show(std::move(sheet));
}

void App::finishJob() {
    close(*jobSheet_);
    // Moved out first: finishing may start the next one (unpack, then open).
    const std::unique_ptr<Job> finished = std::move(job_);
    finished->complete();
    closed_.clear();  // the sheet refers to the job that ends here
}

}  // namespace inode::ui
