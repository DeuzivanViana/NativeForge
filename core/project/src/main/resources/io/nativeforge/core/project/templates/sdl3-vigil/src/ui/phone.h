// What the screens ask of the phone. platform/ implements it.
#pragma once

#include <functional>
#include <string>

namespace vigil::ui {

class Phone {
public:
    virtual ~Phone() = default;

    virtual void copy(const std::string& text) = 0;
    // Asks for the fingerprint, the face or the phone's PIN. `answer` comes later, on the thread of the screens, or never
    // when it was not the owner. A phone without a screen lock has nothing to ask for, and answers at once.
    virtual void askOwner(const std::string& why, std::function<void()> answer) = 0;
};

}  // namespace vigil::ui
