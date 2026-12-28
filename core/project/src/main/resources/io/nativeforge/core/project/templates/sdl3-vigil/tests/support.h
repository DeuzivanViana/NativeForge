// What several tests need.
#pragma once

#include <chrono>
#include <filesystem>
#include <fstream>
#include <string>
#include <thread>

#include "security/crypto.h"

namespace support {

// An empty folder that is deleted at the end.
class TemporaryFolder {
public:
    TemporaryFolder() : path_(std::filesystem::temp_directory_path() / ("vigil-" + vigil::security::toHex(vigil::security::randomArray<std::array<uint8_t, 8>>()))) {
        std::filesystem::create_directories(path_);
    }
    ~TemporaryFolder() { std::filesystem::remove_all(path_); }
    TemporaryFolder(const TemporaryFolder&) = delete;
    TemporaryFolder& operator=(const TemporaryFolder&) = delete;

    std::string file(const std::string& name = "") const { return (path_ / name).string(); }
    // Changes one byte of a file, as an attacker or a broken disk would.
    void damage(const std::string& name, long offset) const {
        std::fstream stream(path_ / name, std::ios::in | std::ios::out | std::ios::binary);
        stream.seekg(offset);
        const char byte = static_cast<char>(stream.get() ^ 1);
        stream.seekp(offset);
        stream.put(byte);
    }

private:
    std::filesystem::path path_;
};

// Waits up to five seconds for what another thread does.
template <typename Condition>
bool eventually(Condition condition) {
    for (int i = 0; i < 500; i++) {
        if (condition()) return true;
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    return false;
}

}  // namespace support
