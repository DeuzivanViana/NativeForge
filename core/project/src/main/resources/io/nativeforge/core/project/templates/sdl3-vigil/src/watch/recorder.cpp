#include "watch/recorder.h"

#include <algorithm>

#include "base/clock.h"

namespace vigil::watch {
namespace {

constexpr uint8_t kNotable = 10;          // percent
constexpr int64_t kPictureEvery = 700;    // milliseconds

int sizeOf(const vision::Detection& detection) { return detection.area.width * detection.area.height; }

}  // namespace

void Recorder::addVideo(const media::VideoFormat& format, media::VideoSample sample) {
    format_ = format;
    if (!clip_) {
        before_.add(std::move(sample));
        return;
    }
    if (waitsForKey_ && !sample.key) return;
    waitsForKey_ = false;
    if (!clip_->add(format_, sample)) stop();  // no room left on the phone: keep what there is
}

bool Recorder::follow(const vision::Verdict& verdict, int64_t now, const std::function<std::vector<uint8_t>()>& picture) {
    const vision::Alarm& alarm = verdict.alarm;
    if (!alarm.active) {
        stop();
        return true;
    }
    if (clip_ && now - began_ > kLongest) stop();
    if (!clip_) {
        inPicture_ = verdict.analysis.strongest();
        return begin(alarm, now, picture());
    }
    const storage::ClipInfo& info = clip_->info();
    // A little more certainty is not worth writing.
    const bool changed = alarm.kind > info.kind || alarm.confidence >= info.confidence + kNotable;
    return (!changed || clip_->update(alarm.kind, alarm.confidence)) && improvePicture(verdict.analysis.strongest(), now, picture);
}

bool Recorder::begin(const vision::Alarm& alarm, int64_t now, const std::vector<uint8_t>& picture) {
    clip_ = store_.record(alarm.kind, alarm.confidence, wallSeconds(), picture);
    if (!clip_) return false;
    began_ = pictured_ = now;
    const std::vector<media::VideoSample> before = before_.take();
    waitsForKey_ = before.empty();
    return std::all_of(before.begin(), before.end(), [this](const media::VideoSample& sample) { return clip_->add(format_, sample); });
}

bool Recorder::improvePicture(const vision::Detection& seen, int64_t now, const std::function<std::vector<uint8_t>()>& picture) {
    const bool clearer = seen.kind > inPicture_.kind || (seen.kind == inPicture_.kind && sizeOf(seen) > sizeOf(inPicture_) * 5 / 4);
    if (!clearer || now - pictured_ < kPictureEvery) return true;
    inPicture_ = seen;
    pictured_ = now;
    return clip_->setPicture(picture());
}

void Recorder::stop() {
    if (clip_) store_.finish(std::move(clip_));
    clip_ = nullptr;
}

void Recorder::restartVideo() {
    stop();
    before_.clear();
    format_ = {};
}

}  // namespace vigil::watch
