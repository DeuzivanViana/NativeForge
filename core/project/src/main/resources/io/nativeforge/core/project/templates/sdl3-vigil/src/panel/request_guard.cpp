#include "panel/request_guard.h"

#include <algorithm>

#include "net/address.h"

namespace vigil::panel {
namespace {

constexpr std::pair<const char*, const char*> kSecurityHeaders[] = {
    {"Content-Security-Policy",
     "default-src 'none'; script-src 'self'; style-src 'self'; img-src 'self' blob:; media-src 'self'; connect-src 'self'; "
     "base-uri 'none'; form-action 'none'; frame-ancestors 'none'; require-trusted-types-for 'script'"},
    {"X-Content-Type-Options", "nosniff"},
    {"X-Frame-Options", "DENY"},
    {"Referrer-Policy", "no-referrer"},
    {"Cross-Origin-Opener-Policy", "same-origin"},
    {"Cross-Origin-Resource-Policy", "same-origin"},
    {"Permissions-Policy", "camera=(), microphone=(), geolocation=()"},
    {"Cache-Control", "no-store"},
};

}  // namespace

std::vector<std::string> ownHosts(uint16_t port) {
    const std::string suffix = ":" + std::to_string(port);
    std::vector<std::string> hosts{"localhost" + suffix, "127.0.0.1" + suffix};
    for (const net::NetworkInterface& network : net::localNetworks()) hosts.push_back(net::toText(network.address) + suffix);
    return hosts;
}

std::optional<net::Response> refuse(const net::Request& request, const std::vector<std::string>& hosts) {
    // A foreign name that was made to point here ("DNS rebinding") would let another site read the answers.
    const std::string host = request.header("host");
    if (std::find(hosts.begin(), hosts.end(), host) == hosts.end()) return net::Response::error(421, "This is not the address of the panel.");

    if (request.method != "GET" && request.method != "HEAD" && request.method != "POST") return net::Response::error(405, "This method is not used here.");

    // Browsers say where a request comes from. Following a link to the page is fine; its data is for the page alone.
    const std::string site = request.header("sec-fetch-site");
    const bool isData = request.path.starts_with("/api/");
    if (isData && !site.empty() && site != "same-origin" && site != "none") return net::Response::error(403, "Only the panel itself may ask for this.");

    // Other sites cannot send this header, nor hide their origin.
    if (request.method == "POST" && (request.header("x-vigil") != "1" || request.header("origin") != "https://" + host)) {
        return net::Response::error(403, "Only the panel itself may ask for this.");
    }
    return std::nullopt;
}

void addSecurityHeaders(net::Response& response) {
    for (const auto& [name, value] : kSecurityHeaders) response.headers.emplace_back(name, value);
}

}  // namespace vigil::panel
