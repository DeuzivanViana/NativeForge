// Addresses of this phone in its networks.
#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace vigil::net {

using Ipv4 = std::array<uint8_t, 4>;

struct NetworkInterface {
    std::string name;
    Ipv4 address{};
    Ipv4 broadcast{};
};

// The networks it is in, Wi-Fi first. Mobile data is not one of them: nobody there should reach the camera.
std::vector<NetworkInterface> localNetworks();

std::string toText(const Ipv4& address);

// Home networks, and this device itself. Everybody else is refused, even if the router lets them through.
bool isLocal(const Ipv4& address);

}  // namespace vigil::net
