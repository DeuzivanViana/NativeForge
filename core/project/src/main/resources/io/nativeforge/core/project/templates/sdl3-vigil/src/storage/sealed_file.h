// Small encrypted files that are rewritten as a whole: settings, keys, the journal.
#pragma once

#include <optional>
#include <string>

#include "security/crypto.h"

namespace vigil::storage {

std::optional<security::Bytes> readFile(const std::string& path);
// All or nothing: a power cut leaves the old file. Only this app can read it.
bool writeFile(const std::string& path, const security::Bytes& data);

class SealedFile {
public:
    SealedFile(std::string path, const security::Key& key) : path_(std::move(path)), key_(key) {}

    // Nothing when there is no such file, or somebody changed it.
    std::optional<security::Bytes> read() const;
    bool write(const security::Bytes& data) const;

private:
    std::string name() const;

    std::string path_;
    security::Key key_;
};

}  // namespace vigil::storage
