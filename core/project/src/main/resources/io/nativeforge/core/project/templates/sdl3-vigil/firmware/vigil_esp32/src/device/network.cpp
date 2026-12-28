#include "network.h"

#include <WiFi.h>
#include <WiFiUdp.h>

#include <algorithm>

namespace vigil::device {
namespace {

constexpr uint32_t kConnectTime = 15000, kBeaconTime = 4000;  // milliseconds; the phone calls every 3 seconds

}  // namespace

bool Network::connect(void (*meanwhile)()) {
    if (WiFi.isConnected()) return true;
    WiFi.mode(WIFI_STA);
    WiFi.setSleep(false);                       // sleeping would delay every picture
    WiFi.setMinSecurity(WIFI_AUTH_WPA2_PSK);    // an open or WEP copy of the network is not the network
    WiFi.begin(storage_.wifiName().c_str(), storage_.wifiPassword().c_str());
    for (const uint32_t start = millis(); !WiFi.isConnected(); delay(20)) {
        meanwhile();
        if (millis() - start < kConnectTime) continue;
        Serial.println("No connection to the Wi-Fi network. Trying again.");
        WiFi.disconnect();
        return false;
    }
    Serial.printf("Wi-Fi connected, my address is %s\n", WiFi.localIP().toString().c_str());
    return true;
}

void Network::disconnect() { WiFi.disconnect(); }

std::string Network::findPhone(const link::Pairing& pairing) {
    WiFiUDP udp;
    udp.begin(link::Beacon::kPort);
    for (const uint32_t start = millis(); millis() - start < kBeaconTime; delay(20)) {
        uint8_t packet[link::Beacon::kSize + 1];
        if (udp.parsePacket() <= 0) continue;
        const int size = udp.read(packet, sizeof packet);
        const auto beacon = link::Beacon::decode(packet, static_cast<size_t>(std::max(size, 0)));
        if (beacon && beacon->phoneId == pairing.phoneId) return udp.remoteIP().toString().c_str();
    }
    const auto& a = pairing.address;
    return IPAddress(a[0], a[1], a[2], a[3]).toString().c_str();
}

}  // namespace vigil::device
