#include "base/status.h"

#include <cstring>
#include <utility>

namespace inode {

Status Status::failure(std::string message) {
    Status status;
    status.failed_ = true;
    status.message_ = message.empty() ? "Failed" : std::move(message);
    return status;
}

Status Status::fromErrno(std::string_view what, int error) {
    return failure(std::string(what) + ": " + std::strerror(error));
}

Status Status::cancelled() {
    Status status = failure("Cancelled");
    status.cancelled_ = true;
    return status;
}

}  // namespace inode
