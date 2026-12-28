// The ESP32's end of the encrypted connection. It trusts exactly one certificate: the one it was paired with. No
// certificate authority, name or date matters, so nobody else can answer in the phone's place.
#pragma once

#include <memory>
#include <string>

#include "channel.h"

namespace vigil::link {

class TlsClient final : public ByteStream {
public:
    explicit TlsClient(const Digest& certificate);
    ~TlsClient() override;
    TlsClient(const TlsClient&) = delete;
    TlsClient& operator=(const TlsClient&) = delete;

    // False when nobody answers there, or somebody with another certificate.
    bool connect(const std::string& address, uint16_t port);

    bool read(void* out, size_t size) override;
    bool write(const void* data, size_t size) override;

private:
    struct Connection;

    Digest certificate_;
    std::unique_ptr<Connection> connection_;
};

}  // namespace vigil::link
