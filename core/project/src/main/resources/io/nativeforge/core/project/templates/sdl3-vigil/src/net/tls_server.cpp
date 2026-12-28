#include "net/tls_server.h"

#include <mbedtls/ctr_drbg.h>
#include <mbedtls/net_sockets.h>
#include <mbedtls/ssl.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>

#include <algorithm>
#include <cstring>
#include <stdexcept>

#include "base/clock.h"

namespace vigil::net {
namespace {

constexpr int kBacklog = 16, kAcceptWait = 250;  // connections, milliseconds
constexpr uint32_t kUsualReadTimeout = 15000;
constexpr timeval kWriteTimeout{10, 0};

// For TLS 1.2. Each has forward secrecy: a stolen key does not open old recordings of the traffic.
constexpr int kCipherSuites[] = {
    MBEDTLS_TLS1_3_AES_256_GCM_SHA384,
    MBEDTLS_TLS1_3_CHACHA20_POLY1305_SHA256,
    MBEDTLS_TLS1_3_AES_128_GCM_SHA256,
    MBEDTLS_TLS_ECDHE_ECDSA_WITH_AES_128_GCM_SHA256,
    MBEDTLS_TLS_ECDHE_ECDSA_WITH_AES_256_GCM_SHA384,
    MBEDTLS_TLS_ECDHE_ECDSA_WITH_CHACHA20_POLY1305_SHA256,
    0,
};

bool isBusy(int result) { return result == MBEDTLS_ERR_SSL_WANT_READ || result == MBEDTLS_ERR_SSL_WANT_WRITE; }

class Connection final : public TlsConnection {
public:
    Connection(int socket, std::string address, const mbedtls_ssl_config& config) : address_(std::move(address)) {
        socket_.fd = socket;
        mbedtls_ssl_init(&ssl_);
        ready_ = mbedtls_ssl_setup(&ssl_, &config) == 0;
        mbedtls_ssl_set_bio(&ssl_, this, send, receive, nullptr);
        ready_ = ready_ && ::setsockopt(socket, SOL_SOCKET, SO_SNDTIMEO, &kWriteTimeout, sizeof kWriteTimeout) == 0;
        const int on = 1;
        ::setsockopt(socket, IPPROTO_TCP, TCP_NODELAY, &on, sizeof on);
    }
    ~Connection() override {
        if (ready_) mbedtls_ssl_close_notify(&ssl_);
        mbedtls_ssl_free(&ssl_);  // the server closes the socket
    }
    Connection(const Connection&) = delete;
    Connection& operator=(const Connection&) = delete;

    // The whole of it must fit in the time: someone who sends a byte now and then does not hold a place for long.
    bool handshake(uint32_t milliseconds) {
        const int64_t deadline = steadyMs() + milliseconds;
        setReadTimeout(milliseconds);
        int result = MBEDTLS_ERR_SSL_WANT_READ;
        while (ready_ && isBusy(result) && steadyMs() < deadline) {
            result = mbedtls_ssl_handshake_step(&ssl_);
            if (result == 0 && !mbedtls_ssl_is_handshake_over(&ssl_)) result = MBEDTLS_ERR_SSL_WANT_READ;
        }
        setReadTimeout(kUsualReadTimeout);
        return ready_ && result == 0;
    }

    size_t readSome(void* out, size_t size) override {
        int result = MBEDTLS_ERR_SSL_WANT_READ;
        while (ready_ && isBusy(result)) result = mbedtls_ssl_read(&ssl_, static_cast<unsigned char*>(out), size);
        if (!ready_ || result <= 0) {
            ready_ = false;
            return 0;
        }
        return static_cast<size_t>(result);
    }
    bool read(void* out, size_t size) override {
        auto* to = static_cast<uint8_t*>(out);
        while (size > 0) {
            const size_t got = readSome(to, size);
            if (got == 0) return false;
            to += got;
            size -= got;
        }
        return true;
    }
    bool write(const void* data, size_t size) override {
        const auto* from = static_cast<const unsigned char*>(data);
        while (ready_ && size > 0) {
            const int result = mbedtls_ssl_write(&ssl_, from, size);
            // A full socket that did not empty within the send timeout is a client that does not read.
            if (result <= 0) ready_ = false;
            else {
                from += result;
                size -= static_cast<size_t>(result);
            }
        }
        return ready_;
    }
    void setReadTimeout(uint32_t milliseconds) override { readTimeout_ = milliseconds; }
    const std::string& address() const override { return address_; }

private:
    static int receive(void* self, unsigned char* out, size_t size) {
        auto* connection = static_cast<Connection*>(self);
        return mbedtls_net_recv_timeout(&connection->socket_, out, size, connection->readTimeout_);
    }
    static int send(void* self, const unsigned char* data, size_t size) { return mbedtls_net_send(&static_cast<Connection*>(self)->socket_, data, size); }

    mbedtls_net_context socket_{};
    uint32_t readTimeout_ = kUsualReadTimeout;
    mbedtls_ssl_context ssl_{};
    std::string address_;
    bool ready_ = false;
};

}  // namespace

struct TlsServer::Config {
    mbedtls_ssl_config ssl;

    explicit Config(const security::Identity& identity) {
        mbedtls_ssl_config_init(&ssl);
        mbedtls_ssl_config_defaults(&ssl, MBEDTLS_SSL_IS_SERVER, MBEDTLS_SSL_TRANSPORT_STREAM, MBEDTLS_SSL_PRESET_DEFAULT);
        mbedtls_ssl_conf_min_tls_version(&ssl, MBEDTLS_SSL_VERSION_TLS1_2);
        mbedtls_ssl_conf_ciphersuites(&ssl, kCipherSuites);
        mbedtls_ssl_conf_rng(&ssl, mbedtls_ctr_drbg_random, &security::randomSource());
        if (mbedtls_ssl_conf_own_cert(&ssl, identity.certificate(), identity.key()) != 0) throw std::runtime_error("The certificate cannot be used");
    }
    ~Config() { mbedtls_ssl_config_free(&ssl); }
    Config(const Config&) = delete;
    Config& operator=(const Config&) = delete;
};

TlsServer::TlsServer(const security::Identity& identity, ServerLimits limits) : config_(std::make_unique<Config>(identity)), limits_(limits) {}

TlsServer::~TlsServer() { stop(); }

bool TlsServer::start(uint16_t port, Handler handler) {
    stop();
    listener_ = ::socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (listener_ < 0) return false;
    const int on = 1;
    ::setsockopt(listener_, SOL_SOCKET, SO_REUSEADDR, &on, sizeof on);
    sockaddr_in address{};
    address.sin_family = AF_INET;
    address.sin_port = htons(port);
    address.sin_addr.s_addr = htonl(INADDR_ANY);
    socklen_t length = sizeof address;
    if (::bind(listener_, reinterpret_cast<sockaddr*>(&address), length) != 0 || ::listen(listener_, kBacklog) != 0 ||
        ::getsockname(listener_, reinterpret_cast<sockaddr*>(&address), &length) != 0) {
        ::close(listener_);
        listener_ = -1;
        return false;
    }
    port_ = ntohs(address.sin_port);
    handler_ = std::move(handler);
    running_ = true;
    acceptor_ = std::thread([this] { acceptClients(); });
    return true;
}

void TlsServer::stop() {
    if (!running_.exchange(false)) return;
    acceptor_.join();
    ::close(listener_);
    listener_ = -1;
    {
        const std::lock_guard lock(mutex_);
        for (const Client& client : clients_) {
            if (!client.done) ::shutdown(client.socket, SHUT_RDWR);
        }
    }
    forgetFinished(true);
}

bool TlsServer::hasRoomFor(const std::string& address) const {
    const std::lock_guard lock(mutex_);
    const auto same = std::count_if(clients_.begin(), clients_.end(), [&address](const Client& client) { return client.address == address; });
    return static_cast<int>(clients_.size()) < limits_.connections && same < limits_.perAddress;
}

void TlsServer::acceptClients() {
    while (running_) {
        forgetFinished(false);
        pollfd waiting{listener_, POLLIN, 0};
        if (::poll(&waiting, 1, kAcceptWait) <= 0) continue;
        sockaddr_in from{};
        socklen_t length = sizeof from;
        const int socket = ::accept4(listener_, reinterpret_cast<sockaddr*>(&from), &length, SOCK_CLOEXEC);
        if (socket < 0) continue;
        Ipv4 ip;
        std::memcpy(ip.data(), &from.sin_addr, ip.size());
        const std::string address = toText(ip);
        if (!isLocal(ip) || !hasRoomFor(address)) {
            ::close(socket);
            continue;
        }
        const std::lock_guard lock(mutex_);
        Client& client = clients_.emplace_back();
        client.socket = socket;
        client.address = address;
        client.thread = std::thread([this, &client] { serve(client); });
    }
}

void TlsServer::serve(Client& client) {
    try {
        Connection connection(client.socket, client.address, config_->ssl);
        if (connection.handshake(limits_.handshakeTimeout)) handler_(connection);
    } catch (const std::exception&) {
        // Out of memory or a cryptography failure: this connection ends, the camera goes on.
    }
    // The socket stays open until the thread is joined: stop() may still want to shut it down.
    client.done = true;
}

void TlsServer::forgetFinished(bool all) {
    std::list<Client> finished;
    {
        const std::lock_guard lock(mutex_);
        for (auto client = clients_.begin(); client != clients_.end();) {
            const auto next = std::next(client);
            if (all || client->done) finished.splice(finished.end(), clients_, client);
            client = next;
        }
    }
    for (Client& client : finished) {
        client.thread.join();
        ::close(client.socket);
    }
}

}  // namespace vigil::net
