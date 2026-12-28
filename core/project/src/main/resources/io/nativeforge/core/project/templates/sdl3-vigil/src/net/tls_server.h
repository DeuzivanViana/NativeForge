// Encrypted connections from the local network. TLS 1.3, or 1.2 with forward secrecy for the ESP32; nothing older or weaker.
#pragma once

#include <atomic>
#include <functional>
#include <list>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <thread>

#include "link/channel.h"
#include "net/address.h"
#include "security/identity.h"

namespace vigil::net {

// One connection, used by one thread.
class TlsConnection : public link::ByteStream {
public:
    // Reads what is there, at most `size` bytes. 0 when it is over or the time is.
    virtual size_t readSome(void* out, size_t size) = 0;
    // How long a read may wait. The whole of a slow request has to fit in the deadline of its reader.
    virtual void setReadTimeout(uint32_t milliseconds) = 0;
    virtual const std::string& address() const = 0;
};

struct ServerLimits {
    int connections = 16;
    int perAddress = 8;
    uint32_t handshakeTimeout = 8000;  // milliseconds
};

class TlsServer {
public:
    using Handler = std::function<void(TlsConnection&)>;

    // The identity must outlive the server.
    TlsServer(const security::Identity& identity, ServerLimits limits);
    ~TlsServer();
    TlsServer(const TlsServer&) = delete;
    TlsServer& operator=(const TlsServer&) = delete;

    // Runs `handler` on a thread of its own for each connection. False when the port is taken.
    bool start(uint16_t port, Handler handler);
    // Ends every connection and waits for the handlers.
    void stop();
    bool isRunning() const { return running_; }
    // The real one when it was started with 0.
    uint16_t port() const { return port_; }

private:
    struct Config;
    struct Client {
        std::thread thread;
        std::atomic<bool> done{false};
        int socket = -1;
        std::string address;
    };

    void acceptClients();
    void serve(Client& client);
    void forgetFinished(bool all);
    bool hasRoomFor(const std::string& address) const;

    std::unique_ptr<Config> config_;
    ServerLimits limits_;
    Handler handler_;
    std::atomic<bool> running_{false};
    uint16_t port_ = 0;
    int listener_ = -1;
    std::thread acceptor_;
    mutable std::mutex mutex_;  // of clients_
    std::list<Client> clients_;
};

}  // namespace vigil::net
