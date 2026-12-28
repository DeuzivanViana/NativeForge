// The whole program without a screen: it creates every part, connects them, and keeps their secrets on the phone.
#pragma once

#include <memory>
#include <string>
#include <vector>

#include "panel/web_panel.h"
#include "security/access.h"
#include "security/identity.h"
#include "security/key_vault.h"
#include "storage/clip_store.h"
#include "storage/journal.h"
#include "watch/device_link.h"
#include "watch/guard.h"
#include "watch/pairing_desk.h"

namespace vigil::station {

struct Ports {
    uint16_t device = watch::DeviceLink::kPort, panel = panel::WebPanel::kPort;
};

class Station {
public:
    // `folder` must be private to the app and must exist.
    Station(std::string folder, std::unique_ptr<security::KeyVault> vault, std::unique_ptr<watch::Camera> camera, Ports ports = {});
    ~Station();
    Station(const Station&) = delete;
    Station& operator=(const Station&) = delete;

    watch::Guard& guard() { return services_->guard; }
    storage::ClipStore& clips() { return services_->clips; }
    storage::Journal& journal() { return services_->journal; }
    security::AccessControl& access() { return services_->access; }
    watch::PairingDesk& pairing() { return services_->pairing; }
    panel::WebPanel& panel() { return services_->panel; }
    const watch::DeviceLink& link() const { return services_->link; }
    const security::Identity& identity() const { return services_->identity; }

    // Where a browser finds the panel, one address for each network. Empty when it could not start.
    std::vector<std::string> panelAddresses() const;
    // Where the master key is, for people.
    const std::string& keyPlace() const { return keyPlace_; }
    bool isKeyProtected() const { return keyProtected_; }

    // A new certificate and new keys for everybody: the ESP32 has to be paired and every browser has to log in again.
    // The recordings stay.
    void resetSecurity();

private:
    // In the order of who needs whom.
    struct Services {
        Services(Station& station);
        ~Services();

        storage::Journal journal;
        security::Identity identity;
        storage::SealedFile settingsFile, sessionsFile;
        security::AccessControl access;
        storage::Settings settings;
        storage::ClipStore clips;
        watch::Guard guard;
        watch::DeviceLink link;
        watch::PairingDesk pairing;
        panel::WebPanel panel;
        bool panelRuns = false;
    };

    security::Key loadMasterKey();
    storage::SealedFile sealedFile(const std::string& name) const;
    security::Identity loadIdentity() const;

    const std::string folder_;
    const std::unique_ptr<security::KeyVault> vault_;
    const std::unique_ptr<watch::Camera> camera_;
    const Ports ports_;
    std::string keyPlace_;
    bool keyProtected_ = false;
    const security::Key master_, fileKey_;
    std::unique_ptr<Services> services_;
};

}  // namespace vigil::station
