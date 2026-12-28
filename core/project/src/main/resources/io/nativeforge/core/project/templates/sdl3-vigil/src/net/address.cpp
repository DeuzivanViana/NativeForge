#include "net/address.h"

#include <arpa/inet.h>
#include <ifaddrs.h>
#include <net/if.h>
#include <netinet/in.h>

#include <algorithm>
#include <cstring>

namespace vigil::net {
namespace {

Ipv4 ipv4Of(const sockaddr* address) {
    Ipv4 result{};
    if (address != nullptr && address->sa_family == AF_INET) {
        sockaddr_in copy;
        std::memcpy(&copy, address, sizeof copy);
        std::memcpy(result.data(), &copy.sin_addr, result.size());
    }
    return result;
}

bool isWifi(const std::string& name) { return name.starts_with("wlan") || name.starts_with("swlan") || name.starts_with("ap"); }

}  // namespace

std::vector<NetworkInterface> localNetworks() {
    std::vector<NetworkInterface> found;
    ifaddrs* list = nullptr;
    if (::getifaddrs(&list) != 0) return found;
    for (const ifaddrs* each = list; each != nullptr; each = each->ifa_next) {
        if (each->ifa_addr == nullptr || each->ifa_addr->sa_family != AF_INET) continue;
        // Mobile data is point to point, or has a public or carrier address.
        if ((each->ifa_flags & IFF_UP) == 0 || (each->ifa_flags & (IFF_LOOPBACK | IFF_POINTOPOINT)) != 0) continue;
        const std::string name = each->ifa_name;
        const Ipv4 address = ipv4Of(each->ifa_addr);
        if (!isLocal(address) || name.starts_with("rmnet") || name.starts_with("ccmni")) continue;
        const bool canBroadcast = (each->ifa_flags & IFF_BROADCAST) != 0;
        found.push_back({name, address, canBroadcast ? ipv4Of(each->ifa_broadaddr) : Ipv4{}});
    }
    ::freeifaddrs(list);
    std::stable_partition(found.begin(), found.end(), [](const NetworkInterface& each) { return isWifi(each.name); });
    return found;
}

std::string toText(const Ipv4& address) {
    std::string text;
    for (const uint8_t part : address) text += (text.empty() ? "" : ".") + std::to_string(part);
    return text;
}

bool isLocal(const Ipv4& a) {
    return a[0] == 10 || a[0] == 127 || (a[0] == 172 && a[1] >= 16 && a[1] < 32) || (a[0] == 192 && a[1] == 168) || (a[0] == 169 && a[1] == 254);
}

}  // namespace vigil::net
