// The phone stands where the camera looks, so anybody may touch it. What gives access or stops the watch is only for whoever
// can unlock the phone; once they did, they are not asked again for a while.
#pragma once

#include <cstdint>
#include <functional>
#include <string>

#include "ui/phone.h"

namespace vigil::ui {

class OwnerLock {
public:
    static constexpr int64_t kOpenFor = 120'000;  // milliseconds

    explicit OwnerLock(Phone& phone) : phone_(phone) {}

    void update(int64_t now) { now_ = now; }
    bool isOpen() const { return openedAt_ >= 0 && now_ - openedAt_ < kOpenFor; }
    void close() { openedAt_ = -1; }
    // Runs `action` at once, or when the owner has proved who they are.
    void open(const std::string& why, std::function<void()> action) {
        if (isOpen()) {
            action();
            return;
        }
        phone_.askOwner(why, [this, action = std::move(action)] {
            openedAt_ = now_;
            action();
        });
    }

private:
    Phone& phone_;
    int64_t now_ = 0, openedAt_ = -1;
};

}  // namespace vigil::ui
