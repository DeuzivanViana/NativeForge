// Setting up through the Serial Monitor. The USB cable is the proof that it is the owner who does it: nothing can be
// changed over the network.
#pragma once

#include <string>

#include "storage.h"

namespace vigil::device {

class Console {
public:
    explicit Console(Storage& storage) : storage_(storage) {}

    void begin();
    void update();

    bool settingsChanged() const { return changed_; }
    bool takeSettingsChanged();

private:
    enum class Expecting { Command, WifiName, WifiPassword };

    void handle(const std::string& line);
    void runCommand(const std::string& line);
    void printStatus() const;

    Storage& storage_;
    Expecting expecting_ = Expecting::Command;
    std::string line_, wifiName_;
    bool changed_ = false;
};

}  // namespace vigil::device
