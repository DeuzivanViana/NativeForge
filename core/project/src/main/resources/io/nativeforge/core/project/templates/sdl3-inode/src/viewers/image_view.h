#pragma once

#include "ui/geometry.h"

namespace inode::viewers {

// Where a picture is on the screen: fitted, or zoomed in and moved around. Only geometry, so it can be tested alone.
class ImageView {
public:
    void setPicture(float width, float height);
    void setArea(const ui::Rect& area);

    void fit() { zoom_ = 0; }
    bool isFitted() const { return zoom_ == 0; }
    void pan(ui::Point by);
    // Keeps the point of the picture that was under `from` under `to`.
    void zoom(ui::Point from, ui::Point to, float scale);
    void toggleZoom(ui::Point at);

    ui::Rect rect() const;
    float scale() const { return isFitted() ? fitScale() : zoom_; }  // screen pixels per picture pixel

private:
    float fitScale() const;
    void keepInside();

    ui::Rect area_;
    float width_ = 1, height_ = 1;
    float zoom_ = 0;     // 0: as large as fits
    ui::Point corner_;   // top left of the picture, when zoomed
};

}  // namespace inode::viewers
