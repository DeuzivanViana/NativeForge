// A computer standing in for the phone, to work on the program without one.
#ifndef __ANDROID__

#include <SDL3/SDL.h>

#include "files/path.h"
#include "platform/clipboard.h"
#include "platform/phone.h"
#include "platform/shortcuts.h"

namespace inode::platform {
namespace {

class DesktopStorage final : public browser::Storage {
public:
    DesktopStorage() {
        const char* home = SDL_GetUserFolder(SDL_FOLDER_HOME);
        home_ = home != nullptr ? home : "/";
        if (home_.size() > 1 && home_.back() == '/') home_.pop_back();
        const std::unique_ptr<char, decltype(&SDL_free)> own(SDL_GetPrefPath("NativeForge", "Inode"), SDL_free);
        scratch_ = files::join(own ? own.get() : "/tmp", "unpacked");
    }

    std::vector<browser::Volume> volumes() const override { return {{"Home", home_}}; }

    std::vector<browser::Volume> shortcuts() const override {
        std::vector<browser::Volume> folders = wellKnownFolders(home_);
        addShortcut(folders, "Root", "/");
        return folders;
    }

    std::string scratchFolder() const override { return scratch_; }
    Access access() const override { return Access::Granted; }
    std::string accessHint() const override { return {}; }
    Status requestAccess() override { return Status::success(); }
    Status openAppSettings() override { return Status::success(); }
    void announceChanges(const std::vector<std::string>&) override {}

private:
    std::string home_, scratch_;
};

class DesktopApps final : public browser::OtherApps {
public:
    Status open(const std::string& path) override {
        return SDL_OpenURL(("file://" + path).c_str()) ? Status::success() : Status::failure(std::string("Cannot open the file: ") + SDL_GetError());
    }
    Status share(const std::string&) override { return Status::failure("Sharing needs a phone"); }
    void copyText(const std::string& text) override { writeClipboard(text); }
    std::string copiedText() const override { return readClipboard(); }
};

class NoPackages final : public browser::Packages {
public:
    std::optional<browser::PackageInfo> read(const std::string&) const override { return std::nullopt; }
    Status saveIcon(const std::string&, const std::string&, int) const override { return Status::failure("Needs a phone"); }
    Status install(const std::string&) override { return Status::failure("Installing needs a phone"); }
    std::vector<browser::InstalledApp> installed() const override { return {}; }
    bool seesAll() const override { return true; }
    std::vector<std::string> parts(const std::string&) const override { return {}; }
    Status saveInstalledIcon(const std::string&, const std::string&, int) const override { return Status::failure("Needs a phone"); }
    Status launch(const std::string&) override { return Status::failure("Needs a phone"); }
    Status showSettings(const std::string&) override { return Status::failure("Needs a phone"); }
    Status uninstall(const std::string&) override { return Status::failure("Needs a phone"); }
};

class DesktopPhone final : public Phone {
public:
    browser::Services services() override { return {storage_, apps_, packages_}; }

private:
    DesktopStorage storage_;
    DesktopApps apps_;
    NoPackages packages_;
};

}  // namespace

std::unique_ptr<Phone> makePhone() { return std::make_unique<DesktopPhone>(); }

}  // namespace inode::platform

#endif
