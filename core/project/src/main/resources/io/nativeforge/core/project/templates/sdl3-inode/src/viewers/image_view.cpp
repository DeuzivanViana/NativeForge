#include "viewers/image_view.h"

#include <algorithm>

namespace inode::viewers {
namespace {

constexpr float kDoubleTapZoom = 3;  // times the fitted size
constexpr float kMostZoom = 24, kMostPixelZoom = 16;

// One axis: centred when it fits, without an empty gap at the edges when it does not.
float placed(float position, float length, float areaStart, float areaLength) {
    if (length <= areaLength) return areaStart + (areaLength - length) / 2;
    return std::clamp(position, areaStart + areaLength - length, areaStart);
}

}  // namespace

void ImageView::setPicture(float width, float height) {
    width_ = std::max(1.0f, width);
    height_ = std::max(1.0f, height);
    fit();
}

void ImageView::setArea(const ui::Rect& area) {
    area_ = area;
    if (!isFitted()) keepInside();
}

float ImageView::fitScale() const { return std::min(area_.w / width_, area_.h / height_); }

ui::Rect ImageView::rect() const {
    const float w = width_ * scale(), h = height_ * scale();
    return {placed(corner_.x, w, area_.x, area_.w), placed(corner_.y, h, area_.y, area_.h), w, h};
}

void ImageView::keepInside() {
    const ui::Rect inside = rect();
    corner_ = {inside.x, inside.y};
}

void ImageView::pan(ui::Point by) {
    if (isFitted()) return;
    corner_ = {corner_.x + by.x, corner_.y + by.y};
    keepInside();
}

void ImageView::zoom(ui::Point from, ui::Point to, float factor) {
    const ui::Rect before = rect();
    const float smallest = fitScale(), wanted = scale() * factor;
    if (wanted <= smallest) {
        fit();
        return;
    }
    const float next = std::min(wanted, std::max(smallest * kMostZoom, kMostPixelZoom));
    const float applied = next / scale();
    zoom_ = next;
    corner_ = {to.x - (from.x - before.x) * applied, to.y - (from.y - before.y) * applied};
    keepInside();
}

void ImageView::toggleZoom(ui::Point at) {
    if (isFitted()) zoom(at, at, kDoubleTapZoom);
    else fit();
}

}  // namespace inode::viewers
