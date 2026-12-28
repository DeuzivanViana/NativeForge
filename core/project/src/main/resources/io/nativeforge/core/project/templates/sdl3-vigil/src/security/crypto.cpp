#include "security/crypto.h"

#include <mbedtls/ctr_drbg.h>
#include <mbedtls/entropy.h>
#include <mbedtls/gcm.h>
#include <mbedtls/hkdf.h>
#include <mbedtls/md.h>
#include <mbedtls/sha256.h>
#include <psa/crypto.h>

#include <algorithm>
#include <stdexcept>

namespace vigil::security {
namespace {

constexpr size_t kNonceSize = 12;
constexpr size_t kMostPerCall = MBEDTLS_CTR_DRBG_MAX_REQUEST;

using Nonce = std::array<uint8_t, kNonceSize>;

const unsigned char* bytesOf(std::string_view text) { return reinterpret_cast<const unsigned char*>(text.data()); }

// A program that cannot encrypt must not go on as if it had.
void require(bool good, const char* what) {
    if (!good) throw std::runtime_error(std::string("Cryptography failed: ") + what);
}

class RandomSource {
public:
    RandomSource() {
        mbedtls_entropy_init(&entropy_);
        mbedtls_ctr_drbg_init(&generator);
        require(psa_crypto_init() == PSA_SUCCESS, "psa_crypto_init");
        require(mbedtls_ctr_drbg_seed(&generator, mbedtls_entropy_func, &entropy_, nullptr, 0) == 0, "random numbers");
    }
    ~RandomSource() {
        mbedtls_ctr_drbg_free(&generator);
        mbedtls_entropy_free(&entropy_);
    }
    RandomSource(const RandomSource&) = delete;
    RandomSource& operator=(const RandomSource&) = delete;

    mbedtls_ctr_drbg_context generator;

private:
    mbedtls_entropy_context entropy_;
};

class Gcm {
public:
    explicit Gcm(const Key& key) {
        mbedtls_gcm_init(&context_);
        require(mbedtls_gcm_setkey(&context_, MBEDTLS_CIPHER_ID_AES, key.data(), key.size() * 8) == 0, "AES key");
    }
    ~Gcm() { mbedtls_gcm_free(&context_); }
    Gcm(const Gcm&) = delete;
    Gcm& operator=(const Gcm&) = delete;

    Bytes encrypt(const Nonce& nonce, std::string_view context, const uint8_t* data, size_t size) {
        Bytes out(size + kTagSize);
        require(mbedtls_gcm_crypt_and_tag(&context_, MBEDTLS_GCM_ENCRYPT, size, nonce.data(), nonce.size(), bytesOf(context), context.size(),
                                          data, out.data(), kTagSize, out.data() + size) == 0,
                "encryption");
        return out;
    }
    std::optional<Bytes> decrypt(const Nonce& nonce, std::string_view context, const uint8_t* data, size_t size) {
        if (size < kTagSize) return std::nullopt;
        Bytes out(size - kTagSize);
        const int result = mbedtls_gcm_auth_decrypt(&context_, out.size(), nonce.data(), nonce.size(), bytesOf(context), context.size(),
                                                    data + out.size(), kTagSize, data, out.data());
        return result == 0 ? std::optional(std::move(out)) : std::nullopt;
    }

private:
    mbedtls_gcm_context context_;
};

Nonce nonceOf(uint64_t number) {
    Nonce nonce{};
    for (size_t i = nonce.size(); number != 0; number >>= 8) nonce[--i] = static_cast<uint8_t>(number);
    return nonce;
}

int hexValue(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    return -1;
}

}  // namespace

mbedtls_ctr_drbg_context& randomSource() {
    static RandomSource source;
    return source.generator;
}

void fillRandom(void* out, size_t size) {
    auto* to = static_cast<unsigned char*>(out);
    while (size > 0) {
        const size_t part = std::min(size, kMostPerCall);
        require(mbedtls_ctr_drbg_random(&randomSource(), to, part) == 0, "random numbers");
        to += part;
        size -= part;
    }
}

Digest sha256(std::string_view data) {
    Digest digest{};
    require(mbedtls_sha256(bytesOf(data), data.size(), digest.data(), 0) == 0, "SHA-256");
    return digest;
}

Key deriveKey(const Key& key, std::string_view purpose, std::string_view salt) {
    Key derived{};
    require(mbedtls_hkdf(mbedtls_md_info_from_type(MBEDTLS_MD_SHA256), bytesOf(salt), salt.size(), key.data(), key.size(), bytesOf(purpose),
                         purpose.size(), derived.data(), derived.size()) == 0,
            "HKDF");
    return derived;
}

Bytes encrypt(const Key& key, uint64_t number, std::string_view context, const uint8_t* data, size_t size) {
    return Gcm(key).encrypt(nonceOf(number), context, data, size);
}

std::optional<Bytes> decrypt(const Key& key, uint64_t number, std::string_view context, const uint8_t* data, size_t size) {
    return Gcm(key).decrypt(nonceOf(number), context, data, size);
}

Bytes seal(const Key& key, std::string_view context, const Bytes& data) {
    const auto nonce = randomArray<Nonce>();
    Bytes sealed(nonce.begin(), nonce.end());
    const Bytes encrypted = Gcm(key).encrypt(nonce, context, data.data(), data.size());
    sealed.insert(sealed.end(), encrypted.begin(), encrypted.end());
    return sealed;
}

std::optional<Bytes> unseal(const Key& key, std::string_view context, const Bytes& sealed) {
    Nonce nonce;
    if (sealed.size() < nonce.size()) return std::nullopt;
    std::copy_n(sealed.begin(), nonce.size(), nonce.begin());
    return Gcm(key).decrypt(nonce, context, sealed.data() + nonce.size(), sealed.size() - nonce.size());
}

std::string toHex(const uint8_t* data, size_t size) {
    constexpr char kDigits[] = "0123456789abcdef";
    std::string text;
    for (size_t i = 0; i < size; i++) {
        text += kDigits[data[i] >> 4];
        text += kDigits[data[i] & 15];
    }
    return text;
}

std::optional<Bytes> fromHex(std::string_view text) {
    if (text.size() % 2 != 0) return std::nullopt;
    Bytes bytes;
    for (size_t i = 0; i < text.size(); i += 2) {
        const int high = hexValue(text[i]), low = hexValue(text[i + 1]);
        if (high < 0 || low < 0) return std::nullopt;
        bytes.push_back(static_cast<uint8_t>(high * 16 + low));
    }
    return bytes;
}

}  // namespace vigil::security
