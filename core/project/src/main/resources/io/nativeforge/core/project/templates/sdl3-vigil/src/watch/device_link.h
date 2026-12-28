// The port the ESP32 connects to. It sends pictures there and gets reports back.
#pragma once

#include <atomic>
#include <condition_variable>
#include <mutex>
#include <optional>
#include <string>
#include <thread>

#include "link/pairing.h"
#include "net/tls_server.h"
#include "security/access.h"
#include "storage/journal.h"
#include "watch/analyzer.h"

namespace vigil::watch {

struct DeviceStatus {
    bool connected = false;
    std::string name, address;
    uint32_t mostPixels = 0;
    int64_t since = 0;  // seconds since 1970
    link::DeviceHealth health;
    uint64_t session = 0;
};

class DeviceLink final : public Analyzer {
public:
    static constexpr uint16_t kPort = 8765;

    DeviceLink(const security::Identity& identity, storage::Journal& journal, Listener listener);
    ~DeviceLink() override;

    bool start(uint16_t port = kPort);
    void stop();
    uint16_t port() const { return server_.port(); }

    // The key of the paired ESP32. Another key ends the connection of the old one; without any, nobody gets in.
    void setKey(const std::optional<link::Digest>& key);

    // Names the phone in its beacons.
    std::array<uint8_t, 8> phoneId() const;

    DeviceStatus status() const;
    // Connected, and not silent for so long that somebody else should look instead.
    bool isAnswering() const;

    bool isReady() const override;
    void submit(std::shared_ptr<const media::GrayPicture> picture, uint32_t time) override;
    void configure(const vision::DetectionSettings& settings) override;

private:
    struct Job {
        std::shared_ptr<const media::GrayPicture> picture;
        uint32_t time = 0;
        int64_t submitted = 0;
    };

    void talk(net::TlsConnection& connection);
    std::optional<link::Hello> authenticate(link::Channel& channel, const std::string& address);
    // Sends pictures and settings until something goes wrong or another device takes the place of session `mine`.
    void work(link::Channel& channel, uint64_t mine);
    bool exchange(link::Channel& channel, const Job& job, uint32_t number);
    void sendBeacons();

    const security::Identity& identity_;
    storage::Journal& journal_;
    Listener listener_;

    mutable std::mutex mutex_;
    std::condition_variable wake_;
    std::optional<link::Digest> key_;
    security::Throttle throttle_;
    vision::DetectionSettings settings_;
    bool settingsChanged_ = false;
    std::optional<Job> job_;
    bool busy_ = false;
    int64_t busySince_ = 0;
    uint64_t session_ = 0;  // counts the accepted devices; the latest one is served
    DeviceStatus status_;
    bool stopping_ = false;

    std::thread beacons_;
    net::TlsServer server_;  // last: its threads use everything above
};

}  // namespace vigil::watch
