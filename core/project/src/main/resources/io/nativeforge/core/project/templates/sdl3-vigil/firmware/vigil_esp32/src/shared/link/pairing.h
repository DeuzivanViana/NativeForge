// What an ESP32 has to know to talk to one phone and no other. The phone makes it; the user carries it over, as one line
// of text through the USB cable, so it never travels over the network.
#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <string>

#include "messages.h"

namespace vigil::link {

struct Pairing {
    std::array<uint8_t, 4> address{};   // of the phone when it was made; Beacon follows it when it changes
    uint16_t port = 0;
    std::array<uint8_t, 8> phoneId{};   // names the phone in its beacons; not a secret
    Digest key{};                       // proves that the ESP32 is the paired one
    Digest certificate{};               // SHA-256 of the phone's certificate, which proves that the phone is the paired one

    std::string toLine() const;
    // Nothing when a character is missing or wrong.
    static std::optional<Pairing> fromLine(const std::string& line);
};

// The answer to a challenge. The certificate is part of it, so it is worth nothing on another connection.
Digest proofFor(const Digest& key, const Digest& nonce, const Digest& certificate);

// Compares secrets in the same time wherever they differ.
bool sameSecret(const Digest& a, const Digest& b);

// The phone tells its network where it is while its ESP32 is not connected. Anyone can send such a packet: it only says
// where to try, and the certificate decides.
struct Beacon {
    static constexpr uint16_t kPort = 8766;
    static constexpr size_t kSize = 14;

    std::array<uint8_t, 8> phoneId{};
    uint16_t port = 0;

    std::array<uint8_t, kSize> encode() const;
    static std::optional<Beacon> decode(const uint8_t* data, size_t size);
};

}  // namespace vigil::link
