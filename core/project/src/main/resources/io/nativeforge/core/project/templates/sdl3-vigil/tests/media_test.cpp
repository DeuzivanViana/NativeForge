#include <array>

#include "check.h"
#include "media/picture.h"
#include "media/video.h"

using namespace vigil::media;

namespace {

// 4 x 2 pixels, all different.
constexpr std::array<uint8_t, 8> kLuma = {10, 20, 30, 40, 50, 60, 70, 80};
constexpr std::array<uint8_t, 2> kGray = {128, 128};
constexpr YuvImage kImage{kLuma.data(), kGray.data(), kGray.data(), 4, 2, 4, 2, 1};

VideoSample sampleAt(int64_t time, bool key) { return {time, key, {0}}; }

}  // namespace

TEST(picturesAreTurnedUpright) {
    CHECK(toGray(kImage, 0, {4, 2}).pixels == std::vector<uint8_t>(kLuma.begin(), kLuma.end()));
    CHECK((toGray(kImage, 90, {2, 4}).pixels == std::vector<uint8_t>{50, 10, 60, 20, 70, 30, 80, 40}));
    CHECK((toGray(kImage, 180, {4, 2}).pixels == std::vector<uint8_t>{80, 70, 60, 50, 40, 30, 20, 10}));
    CHECK((toGray(kImage, 270, {2, 4}).pixels == std::vector<uint8_t>{40, 80, 30, 70, 20, 60, 10, 50}));
}

TEST(smallerPicturesAreAverages) { CHECK((toGray(kImage, 0, {2, 1}).pixels == std::vector<uint8_t>{35, 55})); }

TEST(sizesFollowTheWayThePhoneIsHeld) {
    const YuvImage camera{kLuma.data(), kGray.data(), kGray.data(), 640, 480, 640, 320, 1};
    CHECK((uprightSize(camera, 0, 320, 240) == Size{320, 240}));
    CHECK((uprightSize(camera, 90, 320, 240) == Size{240, 320}));
}

TEST(parametersLeaveTheVideoForTheFormat) {
    VideoFormat format;
    const std::vector<uint8_t> stream{0, 0, 0, 1, 0x67, 1, 2, 3, 0, 0, 1, 0x68, 4, 0, 0, 0, 1, 0x65, 9, 8};
    const auto sample = toMp4Sample(stream.data(), stream.size(), format);
    CHECK((format.sps == std::vector<uint8_t>{0x67, 1, 2, 3}));
    CHECK((format.pps == std::vector<uint8_t>{0x68, 4}));
    CHECK((sample == std::vector<uint8_t>{0, 0, 0, 3, 0x65, 9, 8}));
}

TEST(thePreRollBeginsWithAKeyFrame) {
    PreRoll before(2'000'000);
    for (int i = 0; i < 100; i++) before.add(sampleAt(i * 100'000, i % 10 == 0));
    const auto samples = before.take();
    CHECK(!samples.empty() && samples.front().key);
    CHECK(samples.size() >= 20 && samples.size() <= 31);
    CHECK(before.take().empty());
}

TEST(theMp4HeaderPointsAtTheFirstSample) {
    const VideoFormat format{{640, 480}, 90, {0x67, 0x42, 0x00, 0x1E}, {0x68, 0xCE}};
    const auto header = mp4Header(format, {{100, 33, true}, {50, 33, false}}, 1'700'000'000);
    const std::string text(header.begin(), header.end());
    for (const char* box : {"ftyp", "moov", "avc1", "avcC", "stss", "mdat"}) CHECK(text.find(box) != std::string::npos);
    // The offset of the one chunk is the length of the header.
    const size_t chunks = text.find("stco");
    size_t offset = 0;
    for (size_t i = 0; i < 4; i++) offset = offset << 8 | header[chunks + 12 + i];
    CHECK_EQ(header.size(), offset);
}
