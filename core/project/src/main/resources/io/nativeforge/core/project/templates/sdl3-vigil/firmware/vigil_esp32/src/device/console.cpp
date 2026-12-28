#include "console.h"

#include <Arduino.h>
#include <WiFi.h>

#include <utility>

namespace vigil::device {
namespace {

constexpr size_t kLongestLine = 256;
constexpr char kHelp[] =
    "\nVigil. Type one of these and press Enter:\n"
    "  wifi       set the Wi-Fi network (it asks for the name and the password)\n"
    "  VIGIL1:... the pairing line, copied from the phone's web panel\n"
    "  status     how things are\n"
    "  forget     erase the network and the pairing\n";

}  // namespace

void Console::begin() {
    Serial.println(kHelp);
    printStatus();
}

void Console::update() {
    while (Serial.available() > 0) {
        const char c = static_cast<char>(Serial.read());
        if (c == '\r') continue;
        if (c != '\n') {
            if (line_.size() < kLongestLine) line_ += c;
            continue;
        }
        handle(std::exchange(line_, {}));
    }
}

bool Console::takeSettingsChanged() { return std::exchange(changed_, false); }

void Console::handle(const std::string& line) {
    switch (std::exchange(expecting_, Expecting::Command)) {
        case Expecting::Command: runCommand(line); break;
        case Expecting::WifiName:
            wifiName_ = line;
            expecting_ = Expecting::WifiPassword;
            Serial.println("Password (WPA2 or WPA3; it is not shown here):");
            break;
        case Expecting::WifiPassword:
            storage_.setWifi(wifiName_, line);
            changed_ = true;
            Serial.println("Saved.");
            break;
    }
}

void Console::runCommand(const std::string& line) {
    if (line.empty()) return;
    if (line == "wifi") {
        expecting_ = Expecting::WifiName;
        Serial.println("Name of the network (2.4 GHz):");
    } else if (line.compare(0, 6, "VIGIL1") == 0) {
        const bool good = storage_.setPairing(line);
        changed_ = changed_ || good;
        Serial.println(good ? "Paired with this phone." : "The line is not complete. Copy it again.");
    } else if (line == "status") {
        printStatus();
    } else if (line == "forget") {
        storage_.forgetEverything();
        changed_ = true;
        Serial.println("Everything is erased.");
    } else {
        Serial.println(kHelp);
    }
}

void Console::printStatus() const {
    Serial.printf("Network: %s%s\n", storage_.hasWifi() ? storage_.wifiName().c_str() : "not set", WiFi.isConnected() ? " (connected)" : "");
    Serial.printf("Phone:   %s\n", storage_.pairing() ? "paired" : "not paired");
    Serial.printf("Memory:  %u bytes free\n", static_cast<unsigned>(ESP.getFreeHeap()));
}

}  // namespace vigil::device
