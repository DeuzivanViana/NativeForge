#include "tls_client.h"

#include <mbedtls/ctr_drbg.h>
#include <mbedtls/entropy.h>
#include <mbedtls/net_sockets.h>
#include <mbedtls/sha256.h>
#include <mbedtls/ssl.h>
#if defined(MBEDTLS_SSL_PROTO_TLS1_3)
#include <psa/crypto.h>
#endif

#include "pairing.h"

namespace vigil::link {
namespace {

constexpr uint32_t kSilence = 15000;  // milliseconds without a word from the phone: it is gone

bool isBusy(int result) { return result == MBEDTLS_ERR_SSL_WANT_READ || result == MBEDTLS_ERR_SSL_WANT_WRITE; }

}  // namespace

struct TlsClient::Connection {
    mbedtls_net_context socket;
    mbedtls_ssl_context ssl;
    mbedtls_ssl_config config;
    mbedtls_entropy_context entropy;
    mbedtls_ctr_drbg_context random;
    const Digest& expected;
    bool isPairedPhone = false;

    explicit Connection(const Digest& certificate) : expected(certificate) {
        mbedtls_net_init(&socket);
        mbedtls_ssl_init(&ssl);
        mbedtls_ssl_config_init(&config);
        mbedtls_entropy_init(&entropy);
        mbedtls_ctr_drbg_init(&random);
    }
    ~Connection() {
        mbedtls_ssl_close_notify(&ssl);
        mbedtls_net_free(&socket);
        mbedtls_ssl_free(&ssl);
        mbedtls_ssl_config_free(&config);
        mbedtls_ctr_drbg_free(&random);
        mbedtls_entropy_free(&entropy);
    }

    // Called with the phone's certificate. The handshake itself proves that the phone has its private key.
    static int checkCertificate(void* self, mbedtls_x509_crt* certificate, int depth, uint32_t* flags) {
        auto& connection = *static_cast<Connection*>(self);
        Digest digest{};
        mbedtls_sha256(certificate->raw.p, certificate->raw.len, digest.data(), 0);
        if (depth == 0) connection.isPairedPhone = sameSecret(digest, connection.expected);
        *flags = connection.isPairedPhone ? 0 : MBEDTLS_X509_BADCERT_NOT_TRUSTED;
        return 0;
    }

    bool configure() {
#if defined(MBEDTLS_SSL_PROTO_TLS1_3)
        if (psa_crypto_init() != PSA_SUCCESS) return false;
#endif
        if (mbedtls_ctr_drbg_seed(&random, mbedtls_entropy_func, &entropy, nullptr, 0) != 0) return false;
        if (mbedtls_ssl_config_defaults(&config, MBEDTLS_SSL_IS_CLIENT, MBEDTLS_SSL_TRANSPORT_STREAM, MBEDTLS_SSL_PRESET_DEFAULT) != 0) return false;
        // "Optional" only lets the handshake end without a certificate authority: checkCertificate decides, in connect().
        mbedtls_ssl_conf_authmode(&config, MBEDTLS_SSL_VERIFY_OPTIONAL);
        mbedtls_ssl_conf_verify(&config, checkCertificate, this);
        mbedtls_ssl_conf_min_tls_version(&config, MBEDTLS_SSL_VERSION_TLS1_2);
        mbedtls_ssl_conf_rng(&config, mbedtls_ctr_drbg_random, &random);
        mbedtls_ssl_conf_read_timeout(&config, kSilence);
        return mbedtls_ssl_setup(&ssl, &config) == 0 && mbedtls_ssl_set_hostname(&ssl, nullptr) == 0;
    }

    bool open(const std::string& address, uint16_t port) {
        if (!configure()) return false;
        if (mbedtls_net_connect(&socket, address.c_str(), std::to_string(port).c_str(), MBEDTLS_NET_PROTO_TCP) != 0) return false;
        mbedtls_ssl_set_bio(&ssl, &socket, mbedtls_net_send, nullptr, mbedtls_net_recv_timeout);
        int result = 0;
        do result = mbedtls_ssl_handshake(&ssl);
        while (isBusy(result));
        return result == 0 && isPairedPhone;
    }
};

TlsClient::TlsClient(const Digest& certificate) : certificate_(certificate) {}
TlsClient::~TlsClient() = default;

bool TlsClient::connect(const std::string& address, uint16_t port) {
    connection_.reset();  // first, so there are never two in the ESP32's memory
    connection_ = std::make_unique<Connection>(certificate_);
    if (connection_->open(address, port)) return true;
    connection_.reset();
    return false;
}

bool TlsClient::read(void* out, size_t size) {
    auto* to = static_cast<unsigned char*>(out);
    while (connection_ && size > 0) {
        const int result = mbedtls_ssl_read(&connection_->ssl, to, size);
        if (isBusy(result)) continue;
#if defined(MBEDTLS_SSL_PROTO_TLS1_3) && defined(MBEDTLS_ERR_SSL_RECEIVED_NEW_SESSION_TICKET)
        if (result == MBEDTLS_ERR_SSL_RECEIVED_NEW_SESSION_TICKET) continue;
#endif
        if (result <= 0) connection_.reset();
        else {
            to += result;
            size -= static_cast<size_t>(result);
        }
    }
    return connection_ != nullptr;
}

bool TlsClient::write(const void* data, size_t size) {
    const auto* from = static_cast<const unsigned char*>(data);
    while (connection_ && size > 0) {
        const int result = mbedtls_ssl_write(&connection_->ssl, from, size);
        if (isBusy(result)) continue;
        if (result <= 0) connection_.reset();
        else {
            from += result;
            size -= static_cast<size_t>(result);
        }
    }
    return connection_ != nullptr;
}

}  // namespace vigil::link
