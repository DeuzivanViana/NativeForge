// The parts of the program that depend on where it runs. android_*.cpp has them for phones, desktop.cpp for computers.
#pragma once

#include <memory>

#include "security/key_vault.h"
#include "ui/phone.h"
#include "watch/camera.h"

namespace vigil::platform {

// A Phone whose answers arrive in update(), which the window calls on every frame.
class Device : public ui::Phone {
public:
    virtual void update() {}
};

std::unique_ptr<Device> makeDevice();
std::unique_ptr<security::KeyVault> makeKeyVault();
// The real one, or a drawn scene where there is none.
std::unique_ptr<watch::Camera> makeCamera();

}  // namespace vigil::platform
