// A computer: for trying the program and its web panel without a phone.
#ifndef __ANDROID__

#include <SDL3/SDL.h>

#include "platform/device.h"
#include "watch/drawn_camera.h"

namespace vigil::platform {
namespace {

class DesktopDevice final : public Device {
public:
    void copy(const std::string& text) override { SDL_SetClipboardText(text.c_str()); }
    void askOwner(const std::string&, std::function<void()> answer) override { answer(); }
};

class NoVault final : public security::KeyVault {
public:
    std::optional<security::Bytes> wrap(const security::Bytes&) override { return std::nullopt; }
    std::optional<security::Bytes> unwrap(const security::Bytes&) override { return std::nullopt; }
    std::string name() const override { return "nowhere"; }
};

}  // namespace

std::unique_ptr<Device> makeDevice() { return std::make_unique<DesktopDevice>(); }
std::unique_ptr<security::KeyVault> makeKeyVault() { return std::make_unique<NoVault>(); }
std::unique_ptr<watch::Camera> makeCamera() { return std::make_unique<watch::DrawnCamera>(); }

}  // namespace vigil::platform

#endif
