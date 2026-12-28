#include "pairing.h"

#include <mbedtls/base64.h>
#include <mbedtls/md.h>
#include <mbedtls/sha256.h>

#include <algorithm>
#include <vector>

#include "bytes.h"

namespace vigil::link {
namespace {

const std::string kPrefix = "VIGIL1:";
constexpr size_t kChecksum = 4;
constexpr char kProofPurpose[] = "vigil device proof 1";
constexpr char kBeaconStart[4] = {'V', 'G', 'L', '1'};

std::array<uint8_t, 32> sha256(const uint8_t* data, size_t size) {
    std::array<uint8_t, 32> digest{};
    mbedtls_sha256(data, size, digest.data(), 0);
    return digest;
}

}  // namespace

std::string Pairing::toLine() const {
    std::vector<uint8_t> bytes = ByteWriter()
                                     .raw(address.data(), address.size())
                                     .number(port)
                                     .raw(phoneId.data(), phoneId.size())
                                     .raw(key.data(), key.size())
                                     .raw(certificate.data(), certificate.size())
                                     .take();
    const auto digest = sha256(bytes.data(), bytes.size());
    bytes.insert(bytes.end(), digest.begin(), digest.begin() + kChecksum);
    std::string text(bytes.size() * 4 / 3 + 8, '\0');
    size_t length = 0;
    mbedtls_base64_encode(reinterpret_cast<unsigned char*>(text.data()), text.size(), &length, bytes.data(), bytes.size());
    text.resize(length);
    return kPrefix + text;
}

std::optional<Pairing> Pairing::fromLine(const std::string& line) {
    if (line.compare(0, kPrefix.size(), kPrefix) != 0) return std::nullopt;
    const std::string text = line.substr(kPrefix.size());
    std::vector<uint8_t> bytes(text.size());
    size_t length = 0;
    const auto* from = reinterpret_cast<const unsigned char*>(text.data());
    if (mbedtls_base64_decode(bytes.data(), bytes.size(), &length, from, text.size()) != 0 || length <= kChecksum) return std::nullopt;
    bytes.resize(length);
    const auto digest = sha256(bytes.data(), length - kChecksum);
    if (!std::equal(bytes.end() - kChecksum, bytes.end(), digest.begin())) return std::nullopt;

    ByteReader reader(bytes.data(), length - kChecksum);
    Pairing pairing;
    reader.raw(pairing.address.data(), pairing.address.size());
    pairing.port = reader.number<uint16_t>();
    reader.raw(pairing.phoneId.data(), pairing.phoneId.size());
    reader.raw(pairing.key.data(), pairing.key.size());
    reader.raw(pairing.certificate.data(), pairing.certificate.size());
    return reader.finished() ? std::optional(pairing) : std::nullopt;
}

Digest proofFor(const Digest& key, const Digest& nonce, const Digest& certificate) {
    const std::vector<uint8_t> message =
        ByteWriter().raw(kProofPurpose, sizeof kProofPurpose).raw(nonce.data(), nonce.size()).raw(certificate.data(), certificate.size()).take();
    Digest proof{};
    mbedtls_md_hmac(mbedtls_md_info_from_type(MBEDTLS_MD_SHA256), key.data(), key.size(), message.data(), message.size(), proof.data());
    return proof;
}

bool sameSecret(const Digest& a, const Digest& b) {
    volatile uint8_t difference = 0;
    for (size_t i = 0; i < a.size(); i++) difference = static_cast<uint8_t>(difference | (a[i] ^ b[i]));
    return difference == 0;
}

std::array<uint8_t, Beacon::kSize> Beacon::encode() const {
    const std::vector<uint8_t> bytes = ByteWriter().raw(kBeaconStart, sizeof kBeaconStart).raw(phoneId.data(), phoneId.size()).number(port).take();
    std::array<uint8_t, kSize> packet{};
    std::copy(bytes.begin(), bytes.end(), packet.begin());
    return packet;
}

std::optional<Beacon> Beacon::decode(const uint8_t* data, size_t size) {
    if (size != kSize || !std::equal(kBeaconStart, kBeaconStart + sizeof kBeaconStart, data)) return std::nullopt;
    ByteReader reader(data + sizeof kBeaconStart, size - sizeof kBeaconStart);
    Beacon beacon;
    reader.raw(beacon.phoneId.data(), beacon.phoneId.size());
    beacon.port = reader.number<uint16_t>();
    return beacon;
}

}  // namespace vigil::link
