// The web panel: a small HTTPS server on the phone, for browsers in the same network.
#pragma once

#include <functional>
#include <map>
#include <string>

#include "net/http.h"
#include "net/tls_server.h"
#include "security/access.h"
#include "storage/clip_store.h"
#include "storage/journal.h"
#include "watch/guard.h"
#include "watch/pairing_desk.h"

namespace vigil::panel {

// What the panel shows and changes. All of it must outlive the panel.
struct PanelServices {
    watch::Guard& guard;
    storage::ClipStore& clips;
    storage::Journal& journal;
    security::AccessControl& access;
    watch::PairingDesk& pairing;
};

class WebPanel {
public:
    static constexpr uint16_t kPort = 8443;

    WebPanel(const security::Identity& identity, PanelServices services);

    bool start(uint16_t port = kPort);
    void stop() { server_.stop(); }
    uint16_t port() const { return server_.port(); }

    // From any thread, one call per request.
    net::Response answer(const net::Request& request);

private:
    using Route = std::function<net::Response(const net::Request&, const security::Session&)>;
    using Routes = std::map<std::string, Route>;

    Routes makeReads();
    Routes makeWrites();
    net::Response dispatch(const net::Request& request);
    net::Response login(const net::Request& request);
    net::Response answerClip(const net::Request& request);
    net::Response playVideo(const net::Request& request, const std::string& id);

    net::Response showLive(const net::Request& request);
    net::Response changeSettings(const net::Request& request);
    net::Response logout(const net::Request& request);
    net::Response logoutEveryone(const net::Request& request);
    net::Response clearClips(const net::Request& request);

    PanelServices services_;
    const Routes reads_, writes_;  // by path; only for people who are logged in
    net::TlsServer server_;
};

}  // namespace vigil::panel
