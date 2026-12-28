#include "person_classifier.h"

#include <algorithm>
#include <cmath>

#include "person_weights.h"

namespace vigil::vision {
namespace {

constexpr float kPi = 3.14159265f;
constexpr float kPersonInWindow = 0.78f;  // how much of the window's height the person takes

// atan2 within half a degree, many times faster on an ESP32.
float angleOf(float y, float x) {
    const float ax = std::fabs(x), ay = std::fabs(y);
    const float small = std::min(ax, ay), large = std::max(ax, ay);
    if (large == 0) return 0;
    const float a = small / large, s = a * a;
    float angle = ((-0.0464964749f * s + 0.15931422f) * s - 0.327622764f) * s * a + a;
    if (ay > ax) angle = kPi / 2 - angle;
    if (x < 0) angle = kPi - angle;
    return y < 0 ? -angle : angle;
}

// Weight of the pixels of a block: those in the middle count more.
struct BlockTables {
    std::array<float, 16> falloff;  // Gaussian, one side
    std::array<float, 16> second;   // how much a pixel belongs to the second cell

    BlockTables() {
        for (int i = 0; i < 16; i++) {
            const float off = static_cast<float>(i) - 8;
            falloff[static_cast<size_t>(i)] = std::exp(-off * off / (2 * 4.0f * 4.0f));
            second[static_cast<size_t>(i)] = std::clamp((static_cast<float>(i) + 0.5f) / 8 - 0.5f, -1.0f, 2.0f);
        }
    }
};

const BlockTables& tables() {
    static const BlockTables built;
    return built;
}

template <size_t size>
void scaleToLength(std::array<float, size>& values, float extra) {
    float sum = 0;
    for (const float value : values) sum += value * value;
    const float scale = 1.0f / (std::sqrt(sum) + extra);
    for (float& value : values) value *= scale;
}

}  // namespace

PersonWindow PersonWindow::around(float centerX, float centerY, float personHeight) {
    const float height = personHeight / kPersonInWindow;
    return {centerX - height / 4, centerY - height / 2, height};
}

void PersonClassifier::sampleRow(const GrayImage& image, const PersonWindow& window, int y, float* out) const {
    // Bilinear, from -1 to kWidth: the gradients at the border look one pixel further.
    const float step = window.height / kHeight;
    const float sourceY = std::clamp(window.y + (static_cast<float>(y) + 0.5f) * step - 0.5f, 0.0f, static_cast<float>(image.height - 1));
    const int top = static_cast<int>(sourceY), bottom = std::min(top + 1, image.height - 1);
    const float down = sourceY - static_cast<float>(top);
    const uint8_t* above = image.row(top);
    const uint8_t* below = image.row(bottom);
    for (int x = -1; x <= kWidth; x++) {
        const float sourceX = std::clamp(window.x + (static_cast<float>(x) + 0.5f) * step - 0.5f, 0.0f, static_cast<float>(image.width - 1));
        const int left = static_cast<int>(sourceX), right = std::min(left + 1, image.width - 1);
        const float across = sourceX - static_cast<float>(left);
        const float upper = static_cast<float>(above[left]) * (1 - across) + static_cast<float>(above[right]) * across;
        const float lower = static_cast<float>(below[left]) * (1 - across) + static_cast<float>(below[right]) * across;
        *out++ = upper * (1 - down) + lower * down;
    }
}

void PersonClassifier::loadGradients(const GrayImage& image, const PersonWindow& window, int firstRow, int lastRow) {
    std::array<std::array<float, kWidth + 2>, 3> rows;
    for (int i = 0; i < 2; i++) sampleRow(image, window, firstRow - 1 + i, rows[static_cast<size_t>(i)].data());
    for (int y = firstRow; y < lastRow; y++) {
        auto& next = rows[static_cast<size_t>((y - firstRow + 2) % 3)];
        const auto& current = rows[static_cast<size_t>((y - firstRow + 1) % 3)];
        const auto& previous = rows[static_cast<size_t>((y - firstRow) % 3)];
        sampleRow(image, window, y + 1, next.data());
        auto& strength = strength_[static_cast<size_t>(y % kBlock)];
        auto& direction = direction_[static_cast<size_t>(y % kBlock)];
        for (size_t x = 0; x < kWidth; x++) {
            const float dx = current[x + 2] - current[x], dy = next[x + 1] - previous[x + 1];
            strength[x] = std::sqrt(dx * dx + dy * dy);
            float angle = angleOf(dy, dx);
            if (angle < 0) angle += kPi;  // light on dark and dark on light are the same edge
            direction[x] = static_cast<uint8_t>(static_cast<int>(angle * (256 / kPi)) & 255);
        }
    }
}

PersonClassifier::Histogram PersonClassifier::describe(int blockX) const {
    const BlockTables& table = tables();
    Histogram histogram{};
    for (size_t y = 0; y < kBlock; y++) {
        // The strip is a ring of rows: blocks begin every 8 rows, so the first row is 0 or 8.
        const size_t ring = (y + stripStart_) % kBlock;
        for (size_t x = 0; x < kBlock; x++) {
            const size_t column = static_cast<size_t>(blockX * kCell) + x;
            const float strength = strength_[ring][column] * table.falloff[x] * table.falloff[y];
            // Shared between the two nearest directions and up to four nearest cells.
            const float bin = static_cast<float>(direction_[ring][column]) * (static_cast<float>(kBins) / 256) - 0.5f + 0.5f * kBins / 256;
            const int lower = static_cast<int>(std::floor(bin));
            const float upperShare = bin - static_cast<float>(lower);
            const auto first = static_cast<size_t>((lower + kBins) % kBins), second = static_cast<size_t>((lower + 1) % kBins);
            const float right = table.second[x], bottom = table.second[y];
            const auto vote = [&](size_t cell, float share) {
                if (share <= 0) return;
                histogram[cell * kBins + first] += strength * share * (1 - upperShare);
                histogram[cell * kBins + second] += strength * share * upperShare;
            };
            const float leftShare = right < 0 ? 1 + right : 1 - right, rightShare = right > 1 ? 2 - right : right;
            const float topShare = bottom < 0 ? 1 + bottom : 1 - bottom, bottomShare = bottom > 1 ? 2 - bottom : bottom;
            // Cells column by column, as the weights are.
            vote(0, leftShare * topShare);
            vote(1, leftShare * bottomShare);
            vote(2, rightShare * topShare);
            vote(3, rightShare * bottomShare);
        }
    }
    scaleToLength(histogram, kBlockValues * 0.1f);
    for (float& value : histogram) value = std::min(value, 0.2f);
    scaleToLength(histogram, 1e-3f);
    return histogram;
}

float PersonClassifier::score(const GrayImage& image, const PersonWindow& window) {
    float sum = kPersonBias;
    for (int blockY = 0; blockY < kBlocksDown; blockY++) {
        const int firstRow = blockY * kCell;
        loadGradients(image, window, blockY == 0 ? 0 : firstRow + kCell, firstRow + kBlock);
        stripStart_ = static_cast<size_t>(firstRow % kBlock);
        for (int blockX = 0; blockX < kBlocksAcross; blockX++) {
            const Histogram histogram = describe(blockX);
            const float* weight = kPersonWeights.data() + (blockX * kBlocksDown + blockY) * kBlockValues;
            for (const float value : histogram) sum += value * *weight++;
        }
    }
    return sum;
}

}  // namespace vigil::vision
