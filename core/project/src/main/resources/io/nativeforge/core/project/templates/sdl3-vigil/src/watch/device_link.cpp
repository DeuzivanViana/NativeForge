#include "watch/device_link.h"

#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>

#include <algorithm>
#include <chrono>
#include <cstring>
#include <utility>

#include "base/clock.h"

namespace vigil::watch {
namespace {

using namespace std::chrono_literals;

constexpr net::ServerLimits kLimits{.connections = 6, .perAddress = 3, .handshakeTimeout = 15000};  // an ESP32 needs seconds
constexpr uint32_t kProofTimeout = 5000, kReportTimeout = 10000;  // milliseconds
constexpr int64_t kLongestSilence = 1500;                             // milliseconds; an ESP32 needs about 100
constexpr auto kBeaconEvery = 3s, kSignOfLife = 4s;

void sendBeacon(const link::Beacon& beacon) {
    const int socket = ::socket(AF_INET, SOCK_DGRAM | SOCK_CLOEXEC, 0);
    if (socket < 0) return;
    const int on = 1;
    ::setsockopt(socket, SOL_SOCKET, SO_BROADCAST, &on, sizeof on);
    const auto packet = beacon.encode();
    for (const net::NetworkInterface& network : net::localNetworks()) {
        if (network.broadcast == net::Ipv4{}) continue;
        sockaddr_in to{};
        to.sin_family = AF_INET;
        to.sin_port = htons(link::Beacon::kPort);
        std::memcpy(&to.sin_addr, network.broadcast.data(), network.broadcast.size());
        ::sendto(socket, packet.data(), packet.size(), 0, reinterpret_cast<const sockaddr*>(&to), sizeof to);
    }
    ::close(socket);
}

}  // namespace

DeviceLink::DeviceLink(const security::Identity& identity, storage::Journal& journal, Listener listener)
    : identity_(identity), journal_(journal), listener_(std::move(listener)), server_(identity, kLimits) {}

DeviceLink::~DeviceLink() { stop(); }

bool DeviceLink::start(uint16_t port) {
    stop();
    stopping_ = false;
    if (!server_.start(port, [this](net::TlsConnection& connection) { talk(connection); })) return false;
    beacons_ = std::thread([this] { sendBeacons(); });
    return true;
}

void DeviceLink::stop() {
    {
        const std::lock_guard lock(mutex_);
        stopping_ = true;
    }
    wake_.notify_all();
    if (beacons_.joinable()) beacons_.join();
    server_.stop();
}

void DeviceLink::setKey(const std::optional<link::Digest>& key) {
    {
        const std::lock_guard lock(mutex_);
        key_ = key;
        session_++;  // whoever is connected used the old one
    }
    wake_.notify_all();
}

std::array<uint8_t, 8> DeviceLink::phoneId() const {
    std::array<uint8_t, 8> id;
    std::copy_n(identity_.fingerprint().begin(), id.size(), id.begin());
    return id;
}

DeviceStatus DeviceLink::status() const {
    const std::lock_guard lock(mutex_);
    return status_;
}

bool DeviceLink::isAnswering() const {
    const std::lock_guard lock(mutex_);
    return status_.connected && (!(job_ || busy_) || steadyMs() - busySince_ < kLongestSilence);
}

bool DeviceLink::isReady() const {
    const std::lock_guard lock(mutex_);
    return status_.connected && !job_ && !busy_;
}

void DeviceLink::submit(std::shared_ptr<const media::GrayPicture> picture, uint32_t time) {
    {
        const std::lock_guard lock(mutex_);
        busySince_ = steadyMs();
        job_ = Job{std::move(picture), time, busySince_};
    }
    wake_.notify_all();
}

void DeviceLink::configure(const vision::DetectionSettings& settings) {
    {
        const std::lock_guard lock(mutex_);
        settings_ = settings;
        settingsChanged_ = true;
    }
    wake_.notify_all();
}

std::optional<link::Hello> DeviceLink::authenticate(link::Channel& channel, const std::string& address) {
    link::Digest key;
    {
        const std::lock_guard lock(mutex_);
        if (!key_ || throttle_.waitFor(address, wallSeconds()) > 0) return std::nullopt;
        key = *key_;
    }
    link::Challenge challenge;
    challenge.nonce = security::randomArray<link::Digest>();
    std::vector<uint8_t> body;
    if (!channel.send(link::MessageType::Challenge, encode(challenge)) || !channel.receive(link::MessageType::Hello, body)) return std::nullopt;
    const auto hello = link::decodeHello(body);
    const bool good = hello && hello->version == link::kProtocolVersion &&
                      link::sameSecret(hello->proof, link::proofFor(key, challenge.nonce, identity_.fingerprint()));
    {
        const std::lock_guard lock(mutex_);
        if (good && key_ == key) {
            throttle_.succeed(address);
            return hello;
        }
        throttle_.fail(address, wallSeconds());
    }
    // Only real attempts, which the throttle makes rare: nobody can fill the journal until older entries are gone.
    journal_.add(storage::Topic::Security, "Refused a device at " + address + ": it does not have the pairing key");
    return std::nullopt;
}

void DeviceLink::talk(net::TlsConnection& connection) {
    link::Channel channel(connection);
    connection.setReadTimeout(kProofTimeout);
    const auto hello = authenticate(channel, connection.address());
    if (!hello) return;
    connection.setReadTimeout(kReportTimeout);
    uint64_t mine = 0;
    {
        const std::lock_guard lock(mutex_);
        mine = ++session_;
        status_ = {true, hello->name, connection.address(), hello->mostPixels, wallSeconds(), {}, mine};
        settingsChanged_ = true;  // the first settings tell the device that it is welcome
        job_.reset();
        busy_ = false;
    }
    wake_.notify_all();
    journal_.add(storage::Topic::Device, hello->name + " connected from " + connection.address());
    work(channel, mine);
    {
        const std::lock_guard lock(mutex_);
        if (status_.session == mine) status_.connected = false;  // otherwise another one took its place
    }
    journal_.add(storage::Topic::Device, hello->name + " disconnected");
}

void DeviceLink::work(link::Channel& channel, uint64_t mine) {
    for (uint32_t number = 0;; number++) {
        std::optional<vision::DetectionSettings> settings;
        std::optional<Job> job;
        {
            std::unique_lock lock(mutex_);
            const bool woken = wake_.wait_for(lock, kSignOfLife, [&] { return stopping_ || session_ != mine || settingsChanged_ || job_; });
            if (stopping_ || session_ != mine) return;
            // Said again when there is nothing else to say, or the device would think that the phone is gone.
            if (std::exchange(settingsChanged_, false) || !woken) settings = settings_;
            job = std::exchange(job_, std::nullopt);
            busy_ = job.has_value();
        }
        if (settings && !channel.send(link::MessageType::Settings, link::encode(*settings))) return;
        if (job && !exchange(channel, *job, number)) return;
        const std::lock_guard lock(mutex_);
        if (session_ == mine) busy_ = false;
    }
}

bool DeviceLink::exchange(link::Channel& channel, const Job& job, uint32_t number) {
    const media::GrayPicture& picture = *job.picture;
    const link::FrameHeader header{number, job.time, static_cast<uint16_t>(picture.size.width), static_cast<uint16_t>(picture.size.height)};
    std::vector<uint8_t> body;
    if (!channel.sendFrame(header, picture.pixels.data()) || !channel.receive(link::MessageType::Report, body)) return false;
    const auto report = link::decodeReport(body);
    if (!report || report->frame != number) return false;
    {
        const std::lock_guard lock(mutex_);
        status_.health = report->health;
    }
    listener_({*report, job.picture, static_cast<uint32_t>(steadyMs() - job.submitted)});
    return true;
}

void DeviceLink::sendBeacons() {
    std::unique_lock lock(mutex_);
    while (!stopping_) {
        // Only while a paired device may be looking for the phone.
        if (key_ && !status_.connected) {
            lock.unlock();
            sendBeacon({phoneId(), server_.port()});
            lock.lock();
        }
        wake_.wait_for(lock, kBeaconEvery, [this] { return stopping_; });
    }
}

}  // namespace vigil::watch
