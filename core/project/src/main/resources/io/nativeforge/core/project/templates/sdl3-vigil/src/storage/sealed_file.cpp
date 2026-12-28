#include "storage/sealed_file.h"

#include <fcntl.h>
#include <unistd.h>

#include <cstdio>

namespace vigil::storage {
namespace {

constexpr size_t kBlock = 64 * 1024;

class Descriptor {
public:
    Descriptor(const std::string& path, int flags) : number_(::open(path.c_str(), flags | O_CLOEXEC, 0600)) {}
    ~Descriptor() {
        if (number_ >= 0) ::close(number_);
    }
    Descriptor(const Descriptor&) = delete;
    Descriptor& operator=(const Descriptor&) = delete;
    int get() const { return number_; }
    explicit operator bool() const { return number_ >= 0; }

private:
    int number_;
};

}  // namespace

std::optional<security::Bytes> readFile(const std::string& path) {
    const Descriptor file(path, O_RDONLY);
    if (!file) return std::nullopt;
    security::Bytes data;
    while (true) {
        const size_t size = data.size();
        data.resize(size + kBlock);
        const ssize_t got = ::read(file.get(), data.data() + size, kBlock);
        if (got < 0) return std::nullopt;
        data.resize(size + static_cast<size_t>(got));
        if (got == 0) return data;
    }
}

bool writeFile(const std::string& path, const security::Bytes& data) {
    const std::string temporary = path + ".new";
    {
        const Descriptor file(temporary, O_WRONLY | O_CREAT | O_TRUNC);
        if (!file) return false;
        for (size_t written = 0; written < data.size();) {
            const ssize_t count = ::write(file.get(), data.data() + written, data.size() - written);
            if (count <= 0) return false;
            written += static_cast<size_t>(count);
        }
        if (::fsync(file.get()) != 0) return false;
    }
    return std::rename(temporary.c_str(), path.c_str()) == 0;
}

std::string SealedFile::name() const { return path_.substr(path_.rfind('/') + 1); }

std::optional<security::Bytes> SealedFile::read() const {
    const auto sealed = readFile(path_);
    // The name is part of the seal, so one file cannot be put in the place of another.
    return sealed ? security::unseal(key_, name(), *sealed) : std::nullopt;
}

bool SealedFile::write(const security::Bytes& data) const { return writeFile(path_, security::seal(key_, name(), data)); }

}  // namespace vigil::storage
