// Where the program's one master key is kept.
#pragma once

#include <optional>
#include <string>

#include "security/crypto.h"

namespace vigil::security {

// Wraps the master key so that its file is of no use elsewhere. platform/ does it with the Android Keystore.
class KeyVault {
public:
    virtual ~KeyVault() = default;
    // Nothing when it does not work on this device.
    virtual std::optional<Bytes> wrap(const Bytes& secret) = 0;
    virtual std::optional<Bytes> unwrap(const Bytes& wrapped) = 0;
    // For people: "Android Keystore".
    virtual std::string name() const = 0;
};

}  // namespace vigil::security
