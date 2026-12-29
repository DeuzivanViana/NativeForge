#include <cmath>
#include <numbers>

#include "audio/pcm_converter.h"
#include "check.h"
#include "media/exif.h"
#include "media/media_library.h"

using namespace claquete;

namespace {

// The start of a JPEG whose Exif part says `orientation`, with its numbers in the byte order of `order`.
std::vector<uint8_t> photo(char order, uint8_t orientation) {
    const auto number = [&](int value, int bytes) {
        std::vector<uint8_t> out(static_cast<size_t>(bytes));
        for (int i = 0; i < bytes; i++) out[static_cast<size_t>(order == 'I' ? i : bytes - 1 - i)] = static_cast<uint8_t>(value >> (8 * i));
        return out;
    };
    std::vector<uint8_t> tiff{static_cast<uint8_t>(order), static_cast<uint8_t>(order)};
    const auto add = [&](const std::vector<uint8_t>& bytes) { tiff.insert(tiff.end(), bytes.begin(), bytes.end()); };
    add(number(42, 2));
    add(number(8, 4));       // where the directory is
    add(number(1, 2));       // one entry
    add(number(0x0112, 2));  // the orientation
    add(number(3, 2));       // a short
    add(number(1, 4));
    add(number(orientation, 2));
    add(number(0, 2));
    std::vector<uint8_t> file{0xFF, 0xD8, 0xFF, 0xE1, 0, static_cast<uint8_t>(2 + 6 + tiff.size()), 'E', 'x', 'i', 'f', 0, 0};
    file.insert(file.end(), tiff.begin(), tiff.end());
    return file;
}

int rotationOf(const std::vector<uint8_t>& file) { return media::exifRotation(file.data(), file.size()); }

}  // namespace

TEST(photos_are_turned_the_way_they_were_held) {
    for (const char order : {'I', 'M'}) {
        CHECK_EQ(0, rotationOf(photo(order, 1)));
        CHECK_EQ(180, rotationOf(photo(order, 3)));
        CHECK_EQ(90, rotationOf(photo(order, 6)));
        CHECK_EQ(270, rotationOf(photo(order, 8)));
    }
}

TEST(a_broken_photo_is_upright) {
    const std::vector<uint8_t> whole = photo('M', 6);
    for (size_t size = 0; size < whole.size() - 4; size++) CHECK_EQ(0, media::exifRotation(whole.data(), size));
    CHECK_EQ(0, rotationOf({'P', 'N', 'G', 0, 0, 0}));
}

TEST(sound_of_another_rate_keeps_its_length_and_pitch) {
    constexpr int kRate = 44'100;
    audio::PcmConverter converter(kRate, 1);
    std::vector<float> in(kRate), out;
    for (size_t i = 0; i < in.size(); i++) in[i] = static_cast<float>(std::sin(2 * std::numbers::pi * 440 * static_cast<double>(i) / kRate));
    // In uneven blocks, the way decoders give it.
    for (size_t at = 0; at < in.size();) {
        const size_t frames = std::min<size_t>(1000 + at % 77, in.size() - at);
        converter.convert(in.data() + at, frames, out);
        at += frames;
    }
    CHECK(std::abs(static_cast<int>(out.size() / 2) - media::kSampleRate) <= 2);
    int crossings = 0;
    float steepest = 0;
    for (size_t i = 2; i < out.size(); i += 2) {
        crossings += out[i - 2] < 0 && out[i] >= 0;
        steepest = std::max(steepest, std::abs(out[i] - out[i - 2]));
    }
    CHECK(std::abs(crossings - 440) <= 1);
    CHECK(steepest < 0.06f);  // no click between the blocks
}

TEST(the_middle_channel_is_heard_on_both_sides) {
    audio::PcmConverter converter(media::kSampleRate, 6);
    std::vector<float> in(6 * 100, 0.0f), out;
    for (size_t i = 0; i < 100; i++) in[i * 6 + 2] = 1;
    converter.convert(in.data(), 100, out);
    CHECK(out[100] > 0.3f);
    CHECK_EQ(out[100], out[101]);
}
