#pragma once

#include "platform/sdl_handles.h"
#include "ui/canvas.h"

namespace inode::platform {

// Decodes pictures with SDL3_image: PNG, JPEG, WebP, GIF, BMP, SVG...
class SdlPictures final : public ui::PictureLoader {
public:
    explicit SdlPictures(SDL_Renderer* renderer) : renderer_(renderer) {}
    std::unique_ptr<ui::Picture> load(const std::string& path, Status& status) override;
    ui::Pixels decodeSquare(const std::string& path, int side, float radius) const override;
    std::unique_ptr<ui::Picture> upload(const ui::Pixels& pixels) override;

private:
    SDL_Renderer* renderer_;
};

}  // namespace inode::platform
