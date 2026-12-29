// The phone through NativeForge's android-bridge library: see the headers in <nf/>.
#ifdef __ANDROID__

#include <nf/android.hpp>

#include <cstdio>
#include <filesystem>

#include "base/files.h"
#include "platform/sdl_phone.h"

namespace claquete::platform {
namespace {

constexpr int kSaveRequest = 1;
constexpr char kGallery[] = "Claquete";

const char* typeOf(const std::string& path) {
    if (path.ends_with(".mp4")) return "video/mp4";
    if (path.ends_with(".png")) return "image/png";
    if (path.ends_with(".vtt")) return "text/vtt";
    return "application/x-subrip";
}

Status statusOf(nf_result result, const char* problem) { return result == NF_OK || result == NF_CANCELLED ? Status::success() : Status::failure(problem); }

class AndroidPhone final : public SdlPhone {
public:
    using SdlPhone::SdlPhone;

    Status publish(const std::string& path, Progress& progress, std::string& place) override {
        const std::vector<nf::storage::Volume> volumes = nf::storage::volumes();
        const std::string root = volumes.empty() ? "/storage/emulated/0" : volumes.front().path;
        const std::string shelf = path.ends_with(".png") ? "Pictures" : "Movies";
        const std::string folder = files::join(files::join(root, shelf), kGallery);
        // From Android 11 on, and before 10 with the storage permission, apps may add files of their own there.
        std::error_code error;
        std::filesystem::create_directories(folder, error);
        const std::string target = files::freePath(folder, files::nameOf(path));
        if (const Status status = copy(path, target, progress); !status.ok()) {
            std::remove(target.c_str());
            return status;
        }
        nf::storage::scan(target);
        place = shelf + "/" + kGallery;
        return Status::success();
    }

    Status saveAs(const std::string& path) override { return statusOf(nf::files::save(kSaveRequest, path, typeOf(path), files::nameOf(path).c_str()), "This phone cannot save files"); }
    Status share(const std::string& path) override { return statusOf(nf::shareFile(path, typeOf(path)), "No installed app takes this file"); }
    void tick() override { nf::haptics::play(NF_HAPTIC_TICK); }
    void update() override {
        // Where a file was saved to is told by the system itself; the answers only have to leave the queue.
        while (nf::poll()) {}
    }
    int keyboardHeight() const override { return nf::device::keyboardHeight(); }
};

}  // namespace

std::unique_ptr<SdlPhone> makePhone(SDL_Window* window, Mailbox& mailbox) { return std::make_unique<AndroidPhone>(window, mailbox); }

}  // namespace claquete::platform

#endif
