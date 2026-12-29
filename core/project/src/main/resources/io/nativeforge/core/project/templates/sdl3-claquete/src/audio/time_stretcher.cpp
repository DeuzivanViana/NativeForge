#include "audio/time_stretcher.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace claquete::audio {
namespace {

// In frames at 48 kHz: pieces of 42 ms, half of it shared with the next, moved by up to 12 ms to where they fit.
constexpr size_t kPiece = 2048, kOverlap = 1024, kHop = kPiece - kOverlap, kSearch = 576;
constexpr size_t kCoarse = 8, kSkip = 4;  // steps of the first, rough search

}  // namespace

void TimeStretcher::read(const Source& source, float* samples, size_t frames) {
    if (std::fabs(speed_ - 1) < 1e-6) {
        const size_t got = source(samples, frames);
        std::fill(samples + got * 2, samples + frames * 2, 0.0f);
    } else if (keepPitch_) {
        readPieces(source, samples, frames);
    } else {
        readTape(source, samples, frames);
    }
}

// At least `frames` in input_, with silence after the end of the source.
void TimeStretcher::fill(const Source& source, size_t frames) {
    const size_t have = input_.size() / 2;
    if (have >= frames) return;
    input_.resize(frames * 2);
    const size_t got = source(input_.data() + have * 2, frames - have);
    std::fill(input_.begin() + static_cast<std::ptrdiff_t>((have + got) * 2), input_.end(), 0.0f);
}

void TimeStretcher::drop(size_t frames) {
    input_.erase(input_.begin(), input_.begin() + static_cast<std::ptrdiff_t>(std::min(frames * 2, input_.size())));
    position_ -= static_cast<double>(frames);
}

void TimeStretcher::readTape(const Source& source, float* samples, size_t frames) {
    fill(source, static_cast<size_t>(position_ + static_cast<double>(frames) * speed_) + 2);
    for (size_t i = 0; i < frames; i++) {
        const auto at = static_cast<size_t>(position_);
        const auto part = static_cast<float>(position_ - static_cast<double>(at));
        for (size_t c = 0; c < 2; c++) samples[i * 2 + c] = input_[at * 2 + c] * (1 - part) + input_[at * 2 + 2 + c] * part;
        position_ += speed_;
    }
    drop(static_cast<size_t>(position_));
}

void TimeStretcher::readPieces(const Source& source, float* samples, size_t frames) {
    while (output_.size() < frames * 2) addPiece(source);
    std::memcpy(samples, output_.data(), frames * 2 * sizeof(float));
    output_.erase(output_.begin(), output_.begin() + static_cast<std::ptrdiff_t>(frames * 2));
}

void TimeStretcher::addPiece(const Source& source) {
    const auto near = static_cast<size_t>(position_);
    fill(source, near + kSearch + kPiece);
    const size_t at = tail_.empty() ? near : bestOffset(near);
    const float* piece = input_.data() + at * 2;
    for (size_t i = 0; i < kOverlap; i++) {
        const float t = static_cast<float>(i) / static_cast<float>(kOverlap);
        for (size_t c = 0; c < 2; c++) {
            const float before = tail_.empty() ? piece[i * 2 + c] : tail_[i * 2 + c];
            output_.push_back(before * (1 - t) + piece[i * 2 + c] * t);
        }
    }
    static_assert(kHop == kOverlap, "a piece is its fade in and its fade out");
    tail_.assign(piece + kHop * 2, piece + kPiece * 2);
    position_ += static_cast<double>(kHop) * speed_;
    // The search looks back, so a little of what is behind stays.
    if (position_ > static_cast<double>(kSearch)) drop(static_cast<size_t>(position_) - kSearch);
}

// Where, around `near`, the sound continues the tail best.
size_t TimeStretcher::bestOffset(size_t near) const {
    const auto likeness = [&](size_t at) {
        float product = 0, energy = 1e-6f;
        for (size_t i = 0; i < kOverlap; i += kSkip) {
            const float a = tail_[i * 2] + tail_[i * 2 + 1], b = input_[(at + i) * 2] + input_[(at + i) * 2 + 1];
            product += a * b;
            energy += b * b;
        }
        return product / std::sqrt(energy);
    };
    const auto search = [&](size_t from, size_t to, size_t step) {
        size_t best = from;
        float bestLikeness = likeness(from);
        for (size_t at = from + step; at <= to; at += step) {
            if (const float now = likeness(at); now > bestLikeness) {
                bestLikeness = now;
                best = at;
            }
        }
        return best;
    };
    const size_t from = near > kSearch ? near - kSearch : 0, to = near + kSearch;
    const size_t rough = search(from, to, kCoarse);
    return search(rough > from + kCoarse ? rough - kCoarse : from, std::min(rough + kCoarse, to), 1);
}

}  // namespace claquete::audio
