// Compressed video (H.264) on its way from the encoder to a file.
#pragma once

#include <cstdint>
#include <deque>
#include <vector>

#include "media/picture.h"

namespace vigil::media {

// One compressed frame, as MP4 files hold it: each part (NAL unit) after its length in 4 bytes, big end first.
struct VideoSample {
    int64_t time = 0;  // microseconds
    bool key = false;  // it does not need the frames before it
    std::vector<uint8_t> data;
};

struct VideoFormat {
    Size size;              // as encoded, before turning
    Rotation rotation = 0;
    std::vector<uint8_t> sps, pps;  // what a decoder needs first, without start codes

    bool isKnown() const { return !sps.empty() && !pps.empty(); }
};

// Encoders write "Annex B": parts divided by the bytes 0 0 1. This turns one frame into an MP4 sample and moves the SPS and
// PPS, when it has them, to `format`.
std::vector<uint8_t> toMp4Sample(const uint8_t* annexB, size_t size, VideoFormat& format);

// The last seconds before anything happened. A recording starts with them.
class PreRoll {
public:
    explicit PreRoll(int64_t microseconds) : length_(microseconds) {}

    void add(VideoSample sample);
    void clear() { samples_.clear(); }
    // Everything it has, beginning with a key frame. It is empty afterwards.
    std::vector<VideoSample> take();

private:
    int64_t length_;
    std::deque<VideoSample> samples_;
};

// What an MP4 file says about a sample.
struct SampleEntry {
    uint32_t size = 0;
    uint32_t duration = 0;  // milliseconds
    bool key = false;
};

// The start of an MP4 file, up to the point where the samples follow one after the other in the same order.
std::vector<uint8_t> mp4Header(const VideoFormat& format, const std::vector<SampleEntry>& samples, int64_t recordedAt);

}  // namespace vigil::media
