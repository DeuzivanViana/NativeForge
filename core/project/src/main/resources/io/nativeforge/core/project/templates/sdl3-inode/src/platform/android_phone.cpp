// The phone through NativeForge's android-bridge library: see the headers in <nf/>.
#ifdef __ANDROID__

#include <SDL3/SDL.h>
#include <nf/android.hpp>

#include "files/path.h"
#include "platform/phone.h"
#include "platform/shortcuts.h"

namespace inode::platform {
namespace {

constexpr int kStorageRequest = 1;
constexpr int kFirstWithSettingsPage = 30;  // Android 11

Status statusOf(nf_result result, const char* unavailable) {
    switch (result) {
        case NF_OK:
        case NF_CANCELLED: return Status::success();
        case NF_UNAVAILABLE: return Status::failure(unavailable);
        case NF_NO_PERMISSION: return Status::failure("Android does not allow this app to do that yet: see its settings");
        default: return Status::failure("Android refused (see the log)");
    }
}

class AndroidStorage final : public browser::Storage {
public:
    AndroidStorage() {
        refresh();
        // Older phones ask with a dialog. Newer ones open a settings page, which should not come before the user
        // has seen the program and pressed Allow.
        if (access_ == Access::Denied && SDL_GetAndroidSDKVersion() < kFirstWithSettingsPage) ask();
    }

    std::vector<browser::Volume> volumes() const override {
        std::vector<browser::Volume> found;
        for (const nf::storage::Volume& volume : nf::storage::volumes()) found.push_back({volume.name, volume.path, volume.removable});
        if (found.empty()) found.push_back({"Internal storage", "/storage/emulated/0"});
        return found;
    }

    std::vector<browser::Volume> shortcuts() const override {
        std::vector<browser::Volume> folders = wellKnownFolders(volumes().front().path);
        if (const char* path = SDL_GetAndroidInternalStoragePath()) addShortcut(folders, "App files (private)", path);
        if (const char* path = SDL_GetAndroidExternalStoragePath()) addShortcut(folders, "App files (shared)", path);
        addShortcut(folders, "System", "/system");
        addShortcut(folders, "Root", "/");
        return folders;
    }

    std::string scratchFolder() const override {
        const char* cache = SDL_GetAndroidCachePath();
        return files::join(cache != nullptr ? cache : "/data/local/tmp", "unpacked");
    }

    Access access() const override { return access_; }

    std::string accessHint() const override {
        if (access_ == Access::Asking) return "Waiting for your answer about the storage permission.";
        return "Android shows this app only its own files until you allow access to the storage.";
    }

    Status requestAccess() override {
        return statusOf(ask(), "This app cannot ask for access: export it again with the \"All files access\" permission");
    }

    Status openAppSettings() override { return statusOf(nf_open_app_settings(), "This phone has no settings page for apps"); }

    void announceChanges(const std::vector<std::string>& paths) override {
        for (const std::string& path : paths) nf::storage::scan(path);
    }

    void refresh() { access_ = nf::storage::access() == NF_OK ? Access::Granted : Access::Denied; }

private:
    nf_result ask() {
        const nf_result result = nf::storage::requestAccess(kStorageRequest);
        access_ = result == NF_OK ? Access::Asking : Access::Denied;
        return result;
    }

    Access access_ = Access::Denied;
};

class AndroidApps final : public browser::OtherApps {
public:
    Status open(const std::string& path) override { return statusOf(nf::openFile(path), "No installed app opens this kind of file"); }
    Status share(const std::string& path) override { return statusOf(nf::shareFile(path), "No installed app takes this kind of file"); }
    void copyText(const std::string& text) override { SDL_SetClipboardText(text.c_str()); }
};

class AndroidPackages final : public browser::Packages {
public:
    std::optional<browser::PackageInfo> read(const std::string& path) const override {
        const std::optional<nf::package::Info> info = nf::package::read(path);
        if (!info) return std::nullopt;
        return browser::PackageInfo{info->label, info->id, info->version, info->versionCode, info->minSdk, info->targetSdk};
    }

    Status saveIcon(const std::string& path, const std::string& png, int size) const override {
        return statusOf(nf::package::saveIcon(path, png, size), "The package has no icon");
    }

    Status install(const std::string& path) override { return statusOf(nf::package::install(path), "This phone has no package installer"); }
};

class AndroidPhone final : public Phone {
public:
    browser::Services services() override { return {storage_, apps_, packages_}; }

    void update() override {
        while (const std::optional<nf::Event> event = nf::poll()) {
            if (event->type == NF_EVENT_PERMISSION && event->id == kStorageRequest) storage_.refresh();
        }
    }

    void onReturn() override {
        // While the question is on the screen its answer decides, not this look in between.
        if (storage_.access() != browser::Storage::Access::Asking) storage_.refresh();
    }

private:
    AndroidStorage storage_;
    AndroidApps apps_;
    AndroidPackages packages_;
};

}  // namespace

std::unique_ptr<Phone> makePhone() { return std::make_unique<AndroidPhone>(); }

}  // namespace inode::platform

#endif
