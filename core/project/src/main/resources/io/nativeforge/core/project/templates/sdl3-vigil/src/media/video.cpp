#include "media/video.h"

#include <algorithm>
#include <string_view>

namespace vigil::media {
namespace {

constexpr int kSps = 7, kPps = 8, kDelimiter = 9;
constexpr uint32_t kTimescale = 1000;
constexpr int64_t kEpoch1904 = 2082844800;  // MP4 counts from 1904

// Where the next start code (0 0 1) begins, or the end.
size_t findStartCode(const uint8_t* data, size_t size, size_t from) {
    for (size_t i = from; i + 2 < size; i++) {
        if (data[i] == 0 && data[i + 1] == 0 && data[i + 2] == 1) return i;
    }
    return size;
}

// A box: its size, a name of four letters and what is in it, often other boxes. The size is filled in at the end.
class BoxWriter {
public:
    BoxWriter& u8(uint32_t value) { return big(value, 1); }
    BoxWriter& u16(uint32_t value) { return big(value, 2); }
    BoxWriter& u32(uint32_t value) { return big(value, 4); }
    BoxWriter& text(std::string_view value) {
        bytes.insert(bytes.end(), value.begin(), value.end());
        return *this;
    }
    BoxWriter& raw(const std::vector<uint8_t>& value) {
        bytes.insert(bytes.end(), value.begin(), value.end());
        return *this;
    }
    BoxWriter& zeros(size_t count) {
        bytes.insert(bytes.end(), count, 0);
        return *this;
    }

    template <typename Content>
    void box(std::string_view name, Content content) {
        const size_t start = bytes.size();
        u32(0).text(name);
        content();
        setSize(start, bytes.size() - start);
    }
    // With a version and flags.
    template <typename Content>
    void fullBox(std::string_view name, uint32_t versionAndFlags, Content content) {
        box(name, [&] {
            u32(versionAndFlags);
            content();
        });
    }
    void setSize(size_t at, size_t value) {
        for (size_t i = 0; i < 4; i++) bytes[at + i] = static_cast<uint8_t>(value >> (24 - 8 * i));
    }

    std::vector<uint8_t> bytes;

private:
    BoxWriter& big(uint32_t value, int count) {
        for (int shift = 8 * (count - 1); shift >= 0; shift -= 8) bytes.push_back(static_cast<uint8_t>(value >> shift));
        return *this;
    }
};

// Turns the picture when it is shown, so the encoder can leave it as the sensor sees it.
void writeMatrix(BoxWriter& out, Rotation rotation, Size size) {
    constexpr uint32_t kOne = 0x10000, kMinusOne = 0xFFFF0000;
    const uint32_t width = static_cast<uint32_t>(size.width) << 16, height = static_cast<uint32_t>(size.height) << 16;
    uint32_t a = kOne, b = 0, c = 0, d = kOne, x = 0, y = 0;
    if (rotation == 90) a = 0, b = kOne, c = kMinusOne, d = 0, x = height;
    if (rotation == 180) a = kMinusOne, d = kMinusOne, x = width, y = height;
    if (rotation == 270) a = 0, b = kMinusOne, c = kOne, d = 0, y = width;
    out.u32(a).u32(b).u32(0).u32(c).u32(d).u32(0).u32(x).u32(y).u32(0x40000000);
}

void writeDecoderSettings(BoxWriter& out, const VideoFormat& format) {
    const auto width = static_cast<uint32_t>(format.size.width), height = static_cast<uint32_t>(format.size.height);
    out.box("avc1", [&] {
        out.zeros(6).u16(1).zeros(16).u16(width).u16(height).u32(0x480000).u32(0x480000).u32(0).u16(1).zeros(32).u16(24).u16(0xFFFF);
        out.box("avcC", [&] {
            out.u8(1).u8(format.sps[1]).u8(format.sps[2]).u8(format.sps[3]).u8(0xFF);  // profile and level; lengths take 4 bytes
            out.u8(0xE1).u16(static_cast<uint32_t>(format.sps.size())).raw(format.sps);
            out.u8(1).u16(static_cast<uint32_t>(format.pps.size())).raw(format.pps);
        });
    });
}

void writeSampleTables(BoxWriter& out, const VideoFormat& format, const std::vector<SampleEntry>& samples, size_t& offsetPosition) {
    const auto count = static_cast<uint32_t>(samples.size());
    out.fullBox("stsd", 0, [&] {
        out.u32(1);
        writeDecoderSettings(out, format);
    });
    out.fullBox("stts", 0, [&] {  // durations
        out.u32(count);
        for (const SampleEntry& sample : samples) out.u32(1).u32(sample.duration);
    });
    out.fullBox("stss", 0, [&] {  // key frames, counted from 1
        const auto keys = std::count_if(samples.begin(), samples.end(), [](const SampleEntry& sample) { return sample.key; });
        out.u32(static_cast<uint32_t>(keys));
        for (uint32_t i = 0; i < count; i++) {
            if (samples[i].key) out.u32(i + 1);
        }
    });
    out.fullBox("stsc", 0, [&] { out.u32(1).u32(1).u32(count).u32(1); });  // all of them in one piece
    out.fullBox("stsz", 0, [&] {
        out.u32(0).u32(count);
        for (const SampleEntry& sample : samples) out.u32(sample.size);
    });
    out.fullBox("stco", 0, [&] {
        out.u32(1);
        offsetPosition = out.bytes.size();
        out.u32(0);
    });
}

}  // namespace

std::vector<uint8_t> toMp4Sample(const uint8_t* annexB, size_t size, VideoFormat& format) {
    std::vector<uint8_t> sample;
    size_t start = findStartCode(annexB, size, 0);
    while (start + 3 < size) {
        const size_t begin = start + 3;
        start = findStartCode(annexB, size, begin);
        size_t end = start;
        while (end > begin && annexB[end - 1] == 0) end--;  // zeros before the next start code are not part of this one
        if (end == begin) continue;
        const int type = annexB[begin] & 31;
        if (type == kSps && end - begin >= 4) format.sps.assign(annexB + begin, annexB + end);
        else if (type == kPps) format.pps.assign(annexB + begin, annexB + end);
        else if (type != kSps && type != kDelimiter) {
            const auto length = static_cast<uint32_t>(end - begin);
            for (int shift = 24; shift >= 0; shift -= 8) sample.push_back(static_cast<uint8_t>(length >> shift));
            sample.insert(sample.end(), annexB + begin, annexB + end);
        }
    }
    return sample;
}

void PreRoll::add(VideoSample sample) {
    samples_.push_back(std::move(sample));
    // Keep a key frame that is old enough, and everything after it.
    const int64_t oldest = samples_.back().time - length_;
    const auto nextKey = [this] { return std::find_if(samples_.begin() + 1, samples_.end(), [](const VideoSample& each) { return each.key; }); };
    for (auto next = nextKey(); next != samples_.end() && next->time <= oldest; next = nextKey()) samples_.erase(samples_.begin(), next);
}

std::vector<VideoSample> PreRoll::take() {
    const auto first = std::find_if(samples_.begin(), samples_.end(), [](const VideoSample& sample) { return sample.key; });
    std::vector<VideoSample> taken(std::make_move_iterator(first), std::make_move_iterator(samples_.end()));
    samples_.clear();
    return taken;
}

std::vector<uint8_t> mp4Header(const VideoFormat& format, const std::vector<SampleEntry>& samples, int64_t recordedAt) {
    uint32_t duration = 0;
    uint64_t videoSize = 0;
    for (const SampleEntry& sample : samples) {
        duration += sample.duration;
        videoSize += sample.size;
    }
    const auto date = static_cast<uint32_t>(recordedAt + kEpoch1904);
    const auto width = static_cast<uint32_t>(format.size.width) << 16, height = static_cast<uint32_t>(format.size.height) << 16;
    size_t offsetPosition = 0;

    BoxWriter out;
    out.box("ftyp", [&] { out.text("isom").u32(0x200).text("isomiso2avc1mp41"); });
    out.box("moov", [&] {
        out.fullBox("mvhd", 0, [&] {
            out.u32(date).u32(date).u32(kTimescale).u32(duration).u32(0x10000).u16(0x100).zeros(10);
            writeMatrix(out, 0, {});
            out.zeros(24).u32(2);
        });
        out.box("trak", [&] {
            out.fullBox("tkhd", 3, [&] {
                out.u32(date).u32(date).u32(1).u32(0).u32(duration).zeros(8).u16(0).u16(0).u16(0).u16(0);
                writeMatrix(out, format.rotation, format.size);
                out.u32(width).u32(height);
            });
            out.box("mdia", [&] {
                out.fullBox("mdhd", 0, [&] { out.u32(date).u32(date).u32(kTimescale).u32(duration).u16(0x55C4).u16(0); });  // no language
                out.fullBox("hdlr", 0, [&] { out.u32(0).text("vide").zeros(12).text("Vigil").u8(0); });
                out.box("minf", [&] {
                    out.fullBox("vmhd", 1, [&] { out.zeros(8); });
                    out.box("dinf", [&] { out.fullBox("dref", 0, [&] { out.u32(1).fullBox("url ", 1, [] {}); }); });
                    out.box("stbl", [&] { writeSampleTables(out, format, samples, offsetPosition); });
                });
            });
        });
    });
    out.u32(static_cast<uint32_t>(videoSize + 8)).text("mdat");
    out.setSize(offsetPosition, out.bytes.size());
    return std::move(out.bytes);
}

}  // namespace vigil::media
