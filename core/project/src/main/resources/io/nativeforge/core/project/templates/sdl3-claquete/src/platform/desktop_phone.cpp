// A computer standing in for the phone, to work on the program without one.
#ifndef __ANDROID__

#include <cstdio>
#include <filesystem>

#include "base/files.h"
#include "platform/sdl_phone.h"

namespace claquete::platform {
namespace {

class DesktopPhone final : public SdlPhone {
public:
    using SdlPhone::SdlPhone;

    Status publish(const std::string& path, Progress& progress, std::string& place) override {
        const char* videos = SDL_GetUserFolder(path.ends_with(".png") ? SDL_FOLDER_PICTURES : SDL_FOLDER_VIDEOS);
        if (videos == nullptr) return Status::failure("There is no folder for videos");
        std::error_code error;
        std::filesystem::create_directories(videos, error);
        place = videos;
        return copy(path, files::freePath(videos, files::nameOf(path)), progress);
    }

    Status saveAs(const std::string& path) override { return Status::failure("It is at " + path); }
    Status share(const std::string&) override { return Status::failure("Sharing needs a phone"); }
    void tick() override {}
};

}  // namespace

std::unique_ptr<SdlPhone> makePhone(SDL_Window* window, Mailbox& mailbox) { return std::make_unique<DesktopPhone>(window, mailbox); }

}  // namespace claquete::platform

#endif
