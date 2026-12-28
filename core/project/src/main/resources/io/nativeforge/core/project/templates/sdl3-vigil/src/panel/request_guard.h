// Turns away requests that a page of this panel would never send, before anything else looks at them.
#pragma once

#include <optional>
#include <string>
#include <vector>

#include "net/http.h"

namespace vigil::panel {

// The names under which the panel may be opened, such as "192.168.0.7:8443".
std::vector<std::string> ownHosts(uint16_t port);

// Why the request is refused, or nothing when it may go on.
std::optional<net::Response> refuse(const net::Request& request, const std::vector<std::string>& hosts);

// What makes browsers defend the page: no foreign scripts, no frames, nothing kept in caches.
void addSecurityHeaders(net::Response& response);

}  // namespace vigil::panel
