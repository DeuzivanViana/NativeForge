#include "watch/pairing_desk.h"

#include <algorithm>

#include "net/address.h"

namespace vigil::watch {

PairingDesk::PairingDesk(storage::SealedFile file, const security::Identity& identity, DeviceLink& link, storage::Journal& journal)
    : identity_(identity), link_(link), journal_(journal), file_(std::move(file)) {
    link::Digest key;
    const auto saved = file_.read();
    paired_ = saved && saved->size() == key.size();
    if (!paired_) return;
    std::copy(saved->begin(), saved->end(), key.begin());
    link_.setKey(key);
}

bool PairingDesk::isPaired() const {
    const std::lock_guard lock(mutex_);
    return paired_;
}

bool PairingDesk::open(int64_t now) {
    const auto networks = net::localNetworks();
    if (networks.empty()) return false;
    link::Pairing pairing;
    pairing.address = networks.front().address;
    pairing.port = link_.port();
    pairing.phoneId = link_.phoneId();
    pairing.key = security::randomArray<link::Digest>();
    pairing.certificate = identity_.fingerprint();
    if (!file_.write({pairing.key.begin(), pairing.key.end()})) return false;
    link_.setKey(pairing.key);
    journal_.add(storage::Topic::Security, "Pairing opened on the phone");
    const std::lock_guard lock(mutex_);
    paired_ = true;
    line_ = pairing.toLine();
    opened_ = now;
    return true;
}

void PairingDesk::close() {
    const std::lock_guard lock(mutex_);
    line_.clear();
}

int64_t PairingDesk::secondsLeft(int64_t now) const {
    const DeviceStatus device = link_.status();
    const std::lock_guard lock(mutex_);
    const bool done = device.connected && device.since >= opened_;
    return line_.empty() || done || now < opened_ ? 0 : std::max<int64_t>(opened_ + kOpenFor - now, 0);
}

std::string PairingDesk::line(int64_t now) const {
    if (secondsLeft(now) == 0) return {};
    const std::lock_guard lock(mutex_);
    return line_;
}

void PairingDesk::forget() {
    link_.setKey(std::nullopt);
    file_.write({});
    const std::lock_guard lock(mutex_);
    paired_ = false;
    line_.clear();
}

}  // namespace vigil::watch
