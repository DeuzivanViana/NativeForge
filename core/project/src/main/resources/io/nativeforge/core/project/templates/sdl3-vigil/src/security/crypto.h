// The few cryptographic operations the program needs, over Mbed TLS. Nothing here is invented: AES-256-GCM, HKDF and
// SHA-256, with one way to use each.
#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

struct mbedtls_ctr_drbg_context;

namespace vigil::security {

using Bytes = std::vector<uint8_t>;
using Key = std::array<uint8_t, 32>;
using Digest = std::array<uint8_t, 32>;

// The generator every random number comes from. It may be used by several threads.
mbedtls_ctr_drbg_context& randomSource();
void fillRandom(void* out, size_t size);
template <typename Array>
Array randomArray() {
    Array array;
    fillRandom(array.data(), array.size());
    return array;
}

Digest sha256(std::string_view data);
// A key for one purpose, made from another key. Knowing it tells nothing about the other one.
Key deriveKey(const Key& key, std::string_view purpose, std::string_view salt = {});

constexpr size_t kTagSize = 16;

// Encrypts with a number that names the message. The same key must never see the same number twice; `context` is not
// secret, but decrypting needs the same one.
Bytes encrypt(const Key& key, uint64_t number, std::string_view context, const uint8_t* data, size_t size);
// Nothing when a bit of it, the number or the context is not the original one.
std::optional<Bytes> decrypt(const Key& key, uint64_t number, std::string_view context, const uint8_t* data, size_t size);

// For things that are rewritten under the same key: a new random number each time, kept in front.
Bytes seal(const Key& key, std::string_view context, const Bytes& data);
std::optional<Bytes> unseal(const Key& key, std::string_view context, const Bytes& sealed);

std::string toHex(const uint8_t* data, size_t size);
template <typename Array>
std::string toHex(const Array& array) {
    return toHex(array.data(), array.size());
}
std::optional<Bytes> fromHex(std::string_view text);

}  // namespace vigil::security
