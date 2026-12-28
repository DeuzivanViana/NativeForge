#pragma once

#include <string>
#include <string_view>

namespace inode {

// The outcome of an operation: success, or a message that says what failed and why.
class [[nodiscard]] Status {
public:
    static Status success() { return {}; }
    static Status failure(std::string message);
    // "<what>: <strerror(error)>", the way command line tools report errors.
    static Status fromErrno(std::string_view what, int error);
    static Status cancelled();

    bool ok() const { return !failed_; }
    bool wasCancelled() const { return cancelled_; }
    const std::string& message() const { return message_; }

private:
    bool failed_ = false;
    bool cancelled_ = false;
    std::string message_;
};

}  // namespace inode
