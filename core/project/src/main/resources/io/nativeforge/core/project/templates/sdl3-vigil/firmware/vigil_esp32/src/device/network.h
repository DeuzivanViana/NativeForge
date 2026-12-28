// The Wi-Fi network and the way to the phone in it.
#pragma once

#include <string>

#include "storage.h"

namespace vigil::device {

class Network {
public:
    explicit Network(const Storage& storage) : storage_(storage) {}

    // Waits for the network, calling `meanwhile` again and again. False when it did not work this time.
    bool connect(void (*meanwhile)());
    void disconnect();
    // Where the phone says it is, or where it was when it was paired if it says nothing.
    std::string findPhone(const link::Pairing& pairing);

private:
    const Storage& storage_;
};

}  // namespace vigil::device
