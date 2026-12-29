#include "render/scopes.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

namespace kortavo::render {
namespace {

constexpr int kPart = 128, kHeight = 96, kGap = 6;

void lighten(uint8_t* pixel, int channel, int by) { pixel[channel] = static_cast<uint8_t>(std::min(255, pixel[channel] + by)); }

void drawWaveform(const Pixels& picture, Pixels& scopes) {
    const auto rows = static_cast<float>(picture.height);
    for (int x = 0; x < kPart; x++) {
        const int column = x * picture.width / kPart;
        for (int y = 0; y < picture.height; y++) {
            const uint8_t* p = picture.at(column, y);
            const float light = (0.2126f * p[0] + 0.7152f * p[1] + 0.0722f * p[2]) / 255;
            uint8_t* to = scopes.at(x, kHeight - 1 - static_cast<int>(light * (kHeight - 1)));
            for (int channel = 0; channel < 3; channel++) lighten(to, channel, static_cast<int>(1200 / rows) + 20);
        }
    }
}

void drawHistogram(const Pixels& picture, Pixels& scopes) {
    std::array<std::array<float, kPart>, 3> counts{};
    for (size_t i = 0; i + 3 < picture.rgba.size(); i += 4) {
        for (size_t channel = 0; channel < 3; channel++) counts[channel][picture.rgba[i + channel] * size_t{kPart} / 256]++;
    }
    float most = 1;
    for (const auto& channel : counts) most = std::max(most, *std::max_element(channel.begin() + 1, channel.end() - 1));
    for (int channel = 0; channel < 3; channel++) {
        for (int x = 0; x < kPart; x++) {
            // The root shows what there is little of, too.
            const float part = std::sqrt(std::min(counts[static_cast<size_t>(channel)][static_cast<size_t>(x)] / most, 1.0f));
            const int height = static_cast<int>(part * (kHeight - 1));
            for (int y = 0; y < height; y++) lighten(scopes.at(kPart + kGap + x, kHeight - 1 - y), channel, 190);
        }
    }
}

}  // namespace

Pixels scopesOf(const Pixels& picture) {
    Pixels scopes = Pixels::blank(2 * kPart + kGap, kHeight);
    for (size_t i = 3; i < scopes.rgba.size(); i += 4) scopes.rgba[i] = 175;
    if (picture.empty()) return scopes;
    drawWaveform(picture, scopes);
    drawHistogram(picture, scopes);
    for (int x = 0; x < kPart; x++) {
        for (const int y : {0, kHeight / 2, kHeight - 1}) lighten(scopes.at(x, y), 1, 60);
    }
    return scopes;
}

}  // namespace kortavo::render
