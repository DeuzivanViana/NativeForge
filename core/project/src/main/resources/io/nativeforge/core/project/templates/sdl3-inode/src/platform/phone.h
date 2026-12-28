#pragma once

#include <memory>

#include "browser/phone.h"

namespace inode::platform {

// The device the program runs on. One of android_phone.cpp and desktop_phone.cpp implements it.
class Phone {
public:
    virtual ~Phone() = default;
    virtual browser::Services services() = 0;
    // Takes the answers of the system; called with every frame.
    virtual void update() {}
    // Pixels at the bottom of the window that the on-screen keyboard covers.
    virtual int keyboardHeight() const { return 0; }
    // The program is in front again: the user may come from the settings.
    virtual void onReturn() {}
};

std::unique_ptr<Phone> makePhone();

}  // namespace inode::platform
