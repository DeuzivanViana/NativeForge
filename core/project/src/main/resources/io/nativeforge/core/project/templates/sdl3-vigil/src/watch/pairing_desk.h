// Gives an ESP32 the key it needs to connect. The key is only shown for a few minutes after somebody asked for it on the
// phone itself, and each pairing makes a new one.
#pragma once

#include <mutex>
#include <optional>
#include <string>

#include "link/pairing.h"
#include "storage/sealed_file.h"
#include "watch/device_link.h"

namespace vigil::watch {

class PairingDesk {
public:
    static constexpr int64_t kOpenFor = 5 * 60;  // seconds

    PairingDesk(storage::SealedFile file, const security::Identity& identity, DeviceLink& link, storage::Journal& journal);

    bool isPaired() const;
    // Makes a new key; the ESP32 paired before stops working. False without a network to pair in.
    bool open(int64_t now);
    void close();
    // What to paste into the ESP32's console. Empty while the desk is closed, or once the ESP32 has connected.
    std::string line(int64_t now) const;
    int64_t secondsLeft(int64_t now) const;
    void forget();

private:
    const security::Identity& identity_;
    DeviceLink& link_;
    storage::Journal& journal_;
    storage::SealedFile file_;

    mutable std::mutex mutex_;
    bool paired_ = false;
    std::string line_;
    int64_t opened_ = 0;
};

}  // namespace vigil::watch
