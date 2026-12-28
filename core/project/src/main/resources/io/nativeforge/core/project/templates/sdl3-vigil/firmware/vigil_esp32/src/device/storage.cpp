#include "storage.h"

namespace vigil::device {
namespace {

constexpr char kSpace[] = "vigil", kWifiName[] = "wifi", kWifiPassword[] = "password", kPairing[] = "pairing";

}  // namespace

void Storage::begin() {
    preferences_.begin(kSpace, false);
    wifiName_ = preferences_.getString(kWifiName, "").c_str();
    wifiPassword_ = preferences_.getString(kWifiPassword, "").c_str();
    pairing_ = link::Pairing::fromLine(preferences_.getString(kPairing, "").c_str());
}

void Storage::setWifi(const std::string& name, const std::string& password) {
    wifiName_ = name;
    wifiPassword_ = password;
    preferences_.putString(kWifiName, name.c_str());
    preferences_.putString(kWifiPassword, password.c_str());
}

bool Storage::setPairing(const std::string& line) {
    const auto pairing = link::Pairing::fromLine(line);
    if (!pairing) return false;
    pairing_ = pairing;
    preferences_.putString(kPairing, line.c_str());
    return true;
}

void Storage::forgetEverything() {
    preferences_.clear();
    wifiName_.clear();
    wifiPassword_.clear();
    pairing_.reset();
}

}  // namespace vigil::device
