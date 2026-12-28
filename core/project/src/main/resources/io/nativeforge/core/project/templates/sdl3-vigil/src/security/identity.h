// The phone's certificate and its private key: what the ESP32 and the browsers recognise it by.
#pragma once

#include <memory>
#include <string>

#include "security/crypto.h"

struct mbedtls_x509_crt;
struct mbedtls_pk_context;

namespace vigil::security {

class Identity {
public:
    // A new P-256 key and a certificate signed by itself.
    static Identity create();
    // Nothing when the bytes are not what toBytes() returned.
    static std::optional<Identity> fromBytes(const Bytes& bytes);
    Bytes toBytes() const;

    ~Identity();
    Identity(Identity&&) noexcept;
    Identity& operator=(Identity&&) noexcept;

    // SHA-256 of the certificate.
    const Digest& fingerprint() const { return fingerprint_; }
    // The same as browsers show it: "4F:0A:..." in upper case.
    std::string readableFingerprint() const;

    mbedtls_x509_crt* certificate() const;
    mbedtls_pk_context* key() const;

private:
    struct Parts;
    explicit Identity(std::unique_ptr<Parts> parts);

    std::unique_ptr<Parts> parts_;
    Digest fingerprint_{};
};

}  // namespace vigil::security
