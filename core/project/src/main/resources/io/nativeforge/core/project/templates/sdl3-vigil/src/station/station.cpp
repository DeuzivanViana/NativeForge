#include "station/station.h"

#include <algorithm>
#include <stdexcept>

#include "net/address.h"

namespace vigil::station {
namespace {

using security::Bytes;
using security::Key;

constexpr char kIdentity[] = "identity", kPairing[] = "pairing", kSessions[] = "sessions", kSettings[] = "settings", kJournal[] = "journal";

// The first byte of the file of the master key.
enum KeyFormat : uint8_t { Plain = 0, Wrapped = 1 };

}  // namespace

Station::Station(std::string folder, std::unique_ptr<security::KeyVault> vault, std::unique_ptr<watch::Camera> camera, Ports ports)
    : folder_(std::move(folder)), vault_(std::move(vault)), camera_(std::move(camera)), ports_(ports), master_(loadMasterKey()),
      fileKey_(security::deriveKey(master_, "vigil files")), services_(std::make_unique<Services>(*this)) {}

Station::~Station() = default;

Station::Services::Services(Station& station)
    : journal(station.sealedFile(kJournal)), identity(station.loadIdentity()), settingsFile(station.sealedFile(kSettings)),
      sessionsFile(station.sealedFile(kSessions)), settings(storage::decodeSettings(settingsFile.read().value_or(Bytes()))),
      clips(station.folder_ + "/clips", station.master_, uint64_t{settings.storageLimitMb} << 20),
      guard(*station.camera_, clips, journal, settings, [this](const storage::Settings& changed) { settingsFile.write(encode(changed)); }),
      link(identity, journal, [this](const watch::AnalyzedFrame& frame) { guard.onAnalyzed(frame, true); }),
      pairing(station.sealedFile(kPairing), identity, link, journal), panel(identity, {guard, clips, journal, access, pairing}) {
    if (const auto saved = sessionsFile.read()) access.restore(*saved);
    access.onChange([this] { sessionsFile.write(access.save()); });
    link.configure(settings.detection);
    if (!link.start(station.ports_.device)) journal.add(storage::Topic::System, "The port for the ESP32 is taken by another program");
    panelRuns = panel.start(station.ports_.panel);
    if (!panelRuns) journal.add(storage::Topic::System, "The port of the web panel is taken by another program");
    guard.connectDevice(&link);
    guard.start();
}

Station::Services::~Services() {
    // First whoever calls the others from a thread of its own.
    panel.stop();
    guard.stop();
    link.stop();
}

storage::SealedFile Station::sealedFile(const std::string& name) const { return {folder_ + "/" + name + ".sealed", fileKey_}; }

Key Station::loadMasterKey() {
    const std::string path = folder_ + "/master.key";
    const auto keep = [this](bool wrapped) {
        keyProtected_ = wrapped;
        keyPlace_ = wrapped ? vault_->name() : "the app's private folder";
    };
    Key key;
    if (const auto saved = storage::readFile(path); saved && !saved->empty()) {
        const bool wrapped = saved->front() == Wrapped;
        const Bytes content(saved->begin() + 1, saved->end());
        const auto opened = wrapped ? vault_->unwrap(content) : content;
        if (opened && opened->size() == key.size()) {
            std::copy(opened->begin(), opened->end(), key.begin());
            keep(wrapped);
            return key;
        }
        // The key belongs to another phone, or the Keystore lost its own. What it encrypted stays closed, but the file is kept:
        // perhaps the Keystore only had a bad moment.
        storage::writeFile(path + ".lost", *saved);
    }
    key = security::randomArray<Key>();
    const auto wrapped = vault_->wrap({key.begin(), key.end()});
    Bytes file = wrapped.value_or(Bytes(key.begin(), key.end()));
    file.insert(file.begin(), wrapped ? Wrapped : Plain);
    if (!storage::writeFile(path, file)) throw std::runtime_error("The app's folder cannot be written: " + folder_);
    keep(wrapped.has_value());
    return key;
}

security::Identity Station::loadIdentity() const {
    const storage::SealedFile file = sealedFile(kIdentity);
    if (const auto saved = file.read()) {
        if (auto identity = security::Identity::fromBytes(*saved)) return std::move(*identity);
    }
    security::Identity identity = security::Identity::create();
    file.write(identity.toBytes());
    return identity;
}

std::vector<std::string> Station::panelAddresses() const {
    std::vector<std::string> addresses;
    if (!services_->panelRuns) return addresses;
    for (const net::NetworkInterface& network : net::localNetworks()) {
        addresses.push_back("https://" + net::toText(network.address) + ":" + std::to_string(services_->panel.port()));
    }
    return addresses;
}

void Station::resetSecurity() {
    services_.reset();  // nobody uses the old files any more
    for (const char* name : {kIdentity, kPairing, kSessions}) sealedFile(name).write({});
    services_ = std::make_unique<Services>(*this);
    services_->journal.add(storage::Topic::Security, "Certificate and keys were made anew");
}

}  // namespace vigil::station
