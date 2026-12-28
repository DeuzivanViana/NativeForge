// What survives a power cut, in the ESP32's NVS memory.
//
// Whoever takes the ESP32 home can read it from the chip. That is why the pairing key opens nothing but this one
// connection, and why pairing again on the phone makes a stolen one worthless. docs/SECURITY.md says how to encrypt the chip.
#pragma once

#include <Preferences.h>

#include <optional>
#include <string>

#include "../shared/link/pairing.h"

namespace vigil::device {

class Storage {
public:
    void begin();

    bool hasWifi() const { return !wifiName_.empty(); }
    const std::string& wifiName() const { return wifiName_; }
    const std::string& wifiPassword() const { return wifiPassword_; }
    void setWifi(const std::string& name, const std::string& password);

    const std::optional<link::Pairing>& pairing() const { return pairing_; }
    // False when the line is damaged. The old pairing stays then.
    bool setPairing(const std::string& line);

    void forgetEverything();

private:
    Preferences preferences_;
    std::string wifiName_, wifiPassword_;
    std::optional<link::Pairing> pairing_;
};

}  // namespace vigil::device
