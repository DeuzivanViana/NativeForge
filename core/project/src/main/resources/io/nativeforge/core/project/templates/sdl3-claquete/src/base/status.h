#pragma once

#include <string>
#include <utility>

namespace claquete {

// The outcome of an operation: success, or a sentence for the user that says what failed.
class [[nodiscard]] Status {
public:
    static Status success() { return {}; }
    static Status failure(std::string message) { return Status(std::move(message), false); }
    static Status cancelled() { return Status("Cancelled", true); }

    bool ok() const { return message_.empty(); }
    bool wasCancelled() const { return cancelled_; }
    const std::string& message() const { return message_; }

private:
    Status() = default;
    Status(std::string message, bool cancelled) : message_(std::move(message)), cancelled_(cancelled) {}

    std::string message_;
    bool cancelled_ = false;
};

}  // namespace claquete
