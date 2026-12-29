#pragma once

#include <memory>

#include "platform/mailbox.h"
#include "platform/sdl_handles.h"
#include "studio/phone.h"

namespace kortavo::platform {

// What SDL does the same way everywhere: choosing files, copying and pictures.
class SdlPhone : public studio::Phone {
public:
    SdlPhone(SDL_Window* window, Mailbox& mailbox) : window_(window), mailbox_(mailbox) {}

    void pick(studio::PickKind kind, bool many, std::function<void(std::vector<studio::PickedFile>)> picked) override;
    Status copy(const std::string& source, const std::string& path, Progress& progress) override;
    Status savePicture(const Pixels& pixels, const std::string& path) override;
    void keepAwake(bool awake) override;
    void showSystemBars(bool, Color) override {}
    bool prefersDark() const override;
    std::string clipboard() const override;
    void setClipboard(const std::string& text) override;
    std::string language() const override;
    Status openPage(const std::string& address) override;

    // With every frame.
    virtual void update() {}
    // How many pixels of the window the keyboard covers.
    virtual int keyboardHeight() const { return 0; }

private:
    SDL_Window* window_;
    Mailbox& mailbox_;
};

// android_phone.cpp or desktop_phone.cpp.
std::unique_ptr<SdlPhone> makePhone(SDL_Window* window, Mailbox& mailbox);

}  // namespace kortavo::platform
