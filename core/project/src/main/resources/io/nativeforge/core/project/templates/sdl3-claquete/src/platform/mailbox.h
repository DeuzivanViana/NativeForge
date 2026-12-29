#pragma once

#include <functional>
#include <mutex>
#include <utility>
#include <vector>

namespace claquete::platform {

// Brings answers from threads of the system to the one of the screen.
class Mailbox {
public:
    using Letter = std::function<void()>;

    explicit Mailbox(std::function<void()> wake) : wake_(std::move(wake)) {}

    void post(Letter letter) {
        {
            const std::lock_guard lock(mutex_);
            letters_.push_back(std::move(letter));
        }
        wake_();
    }
    // On the thread of the screen, with every frame.
    void deliver() {
        std::vector<Letter> letters;
        {
            const std::lock_guard lock(mutex_);
            letters.swap(letters_);
        }
        for (const Letter& letter : letters) letter();
    }

private:
    std::function<void()> wake_;
    std::mutex mutex_;
    std::vector<Letter> letters_;
};

}  // namespace claquete::platform
