#include "blobs.h"

#include <algorithm>

namespace vigil::vision {
namespace {

constexpr int kSmallestPiece = 3;  // cells; less is noise even next to something larger

// Pieces above each other belong together over a larger gap than pieces side by side: people are upright.
bool belongTogether(const CellBox& a, const CellBox& b) {
    const int gapX = std::max(a.left, b.left) - std::min(a.right, b.right);
    const int gapY = std::max(a.top, b.top) - std::min(a.bottom, b.bottom);
    return gapX <= 1 && gapY <= 3 && (gapX < 0 || gapY < 0);
}

}  // namespace

void BlobFinder::resize(const GridSize& size) {
    size_ = size;
    scratch_.assign(static_cast<size_t>(size.cells()), 0);
    stack_.reserve(static_cast<size_t>(size.cells()));
    blobs_.reserve(kMostBlobs);
}

void BlobFinder::clean(std::vector<uint8_t>& marks) {
    // A cell keeps its mark with 3 of its 9 neighbours (itself included) marked and gets one with 6.
    const int width = size_.width, height = size_.height;
    for (int y = 0; y < height; y++) {
        for (int x = 0; x < width; x++) {
            int near = 0;
            for (int ny = std::max(y - 1, 0); ny <= std::min(y + 1, height - 1); ny++) {
                for (int nx = std::max(x - 1, 0); nx <= std::min(x + 1, width - 1); nx++) near += marks[static_cast<size_t>(ny * width + nx)];
            }
            const auto at = static_cast<size_t>(y * width + x);
            scratch_[at] = near >= (marks[at] ? 3 : 6);
        }
    }
    marks.swap(scratch_);
}

Blob BlobFinder::flood(int start, std::vector<uint8_t>& pending) {
    const int width = size_.width, height = size_.height;
    Blob blob{{start % width, start / width, start % width + 1, start / width + 1}, 0};
    pending[static_cast<size_t>(start)] = 0;
    stack_.push_back(static_cast<uint16_t>(start));
    while (!stack_.empty()) {
        const int cell = stack_.back(), x = cell % width, y = cell / width;
        stack_.pop_back();
        blob.cells++;
        blob.box.include({x, y, x + 1, y + 1});
        for (int ny = std::max(y - 1, 0); ny <= std::min(y + 1, height - 1); ny++) {
            for (int nx = std::max(x - 1, 0); nx <= std::min(x + 1, width - 1); nx++) {
                const int next = ny * width + nx;
                if (!pending[static_cast<size_t>(next)]) continue;
                pending[static_cast<size_t>(next)] = 0;
                stack_.push_back(static_cast<uint16_t>(next));
            }
        }
    }
    return blob;
}

void BlobFinder::joinNeighbours() {
    for (size_t i = 0; i < blobs_.size(); i++) {
        for (size_t j = i + 1; j < blobs_.size();) {
            if (!belongTogether(blobs_[i].box, blobs_[j].box)) {
                j++;
                continue;
            }
            blobs_[i].box.include(blobs_[j].box);
            blobs_[i].cells += blobs_[j].cells;
            blobs_.erase(blobs_.begin() + static_cast<long>(j));
            j = i + 1;  // the larger box may reach others now
        }
    }
}

const std::vector<Blob>& BlobFinder::find(std::vector<uint8_t>& marks, int least) {
    clean(marks);
    scratch_ = marks;
    blobs_.clear();
    for (int cell = 0; cell < size_.cells() && blobs_.size() < kMostBlobs; cell++) {
        if (!scratch_[static_cast<size_t>(cell)]) continue;
        const Blob blob = flood(cell, scratch_);
        if (blob.cells >= kSmallestPiece) blobs_.push_back(blob);
    }
    joinNeighbours();
    blobs_.erase(std::remove_if(blobs_.begin(), blobs_.end(), [least](const Blob& blob) { return blob.cells < least; }), blobs_.end());
    std::sort(blobs_.begin(), blobs_.end(), [](const Blob& a, const Blob& b) { return a.cells > b.cells; });
    return blobs_;
}

}  // namespace vigil::vision
