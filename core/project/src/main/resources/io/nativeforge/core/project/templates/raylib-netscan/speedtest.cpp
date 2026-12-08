// Speed test against Cloudflare's public speed endpoints (the ones speed.cloudflare.com uses):
//
//   latency   16 TCP handshakes to the server: the handshake is one round trip, measured in native
//             code without HTTP overhead; median = ping, mean difference = jitter
//   download  4 parallel HTTPS streams of __down?bytes=N for 10 s
//   upload    4 parallel HTTPS POSTs to __up for 10 s
//   loaded    handshakes keep running during both transfers: the extra delay under load is
//             "bufferbloat", graded A+ to F
//
// Throughput is sampled every 250 ms; the first quarter (TCP slow start) is left out of the result.
// HTTPS goes through Android's own Java stack (see platform.cpp): no TLS library is needed.
#include "netspecter.h"

#include <netdb.h>
#include <netinet/in.h>
#include <sys/socket.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>

namespace {

const char* const kServer = "speed.cloudflare.com";
const double kSeconds = 10.0;  // per direction
const int kStreams = 4;

Ip4 resolve(const char* host) {
    addrinfo hints{};
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_STREAM;
    addrinfo* list = nullptr;
    if (getaddrinfo(host, "443", &hints, &list) != 0 || list == nullptr) return 0;
    const Ip4 ip = ntohl(reinterpret_cast<sockaddr_in*>(list->ai_addr)->sin_addr.s_addr);
    freeaddrinfo(list);
    return ip;
}

// One TCP handshake = one round trip.
float handshakeMs(Ip4 ip) {
    std::vector<TcpProbe> probe = {{ip, 443}};
    probeTcp(probe, 2000, 1);
    return probe[0].state == 1 ? probe[0].ms : -1;
}

float median(std::vector<float> values) {
    if (values.empty()) return -1;
    std::sort(values.begin(), values.end());
    return values[values.size() / 2];
}

std::string jsonField(const std::string& json, const char* key) {
    const std::string needle = std::string("\"") + key + "\"";
    size_t at = json.find(needle);
    if (at == std::string::npos) return "";
    at = json.find(':', at + needle.size());
    if (at == std::string::npos) return "";
    at++;
    while (at < json.size() && json[at] == ' ') at++;
    if (at < json.size() && json[at] == '"') {
        const size_t end = json.find('"', at + 1);
        return end == std::string::npos ? "" : json.substr(at + 1, end - at - 1);
    }
    size_t end = at;
    while (end < json.size() && json[end] != ',' && json[end] != '}') end++;
    return json.substr(at, end - at);
}

std::string traceField(const std::string& trace, const char* key) {
    const std::string needle = std::string("\n") + key + "=";
    const std::string text = "\n" + trace;
    const size_t at = text.find(needle);
    if (at == std::string::npos) return "";
    const size_t end = text.find('\n', at + needle.size());
    return text.substr(at + needle.size(), end == std::string::npos ? std::string::npos : end - at - needle.size());
}

}  // namespace

bool fetchPublicInfo(PublicInfo& info) {
    const std::string meta = platform::httpGet(std::string("https://") + kServer + "/meta", 6000);
    if (!meta.empty()) {
        info.ip = jsonField(meta, "clientIp");
        info.isp = jsonField(meta, "asOrganization");
        info.asn = jsonField(meta, "asn");
        info.city = jsonField(meta, "city");
        info.country = jsonField(meta, "country");
        info.colo = jsonField(meta, "colo");
    }
    if (info.ip.empty()) {  // older endpoint, plain key=value lines
        const std::string trace = platform::httpGet(std::string("https://") + kServer + "/cdn-cgi/trace", 6000);
        info.ip = traceField(trace, "ip");
        info.colo = traceField(trace, "colo");
        info.country = traceField(trace, "loc");
    }
    return !info.ip.empty();
}

const char* bufferbloatGrade(double idleMs, double loadedMs) {
    if (idleMs < 0 || loadedMs < 0) return "-";
    const double extra = loadedMs - idleMs;
    if (extra < 5) return "A+";
    if (extra < 30) return "A";
    if (extra < 60) return "B";
    if (extra < 200) return "C";
    if (extra < 400) return "D";
    return "F";
}

SpeedTest::~SpeedTest() { stop(); }

void SpeedTest::stop() {
    cancel = true;
    if (worker.joinable()) worker.join();
}

void SpeedTest::start() {
    stop();
    {
        std::lock_guard<std::mutex> guard(lock);
        result = SpeedResult{};
        result.server = kServer;
        result.streams = kStreams;
    }
    cancel = false;
    busy = true;
    worker = std::thread(&SpeedTest::run, this);
}

SpeedResult SpeedTest::snapshot() const {
    std::lock_guard<std::mutex> guard(lock);
    return result;
}

void SpeedTest::run() {
    auto phase = [&](SpeedPhase p) {
        std::lock_guard<std::mutex> guard(lock);
        result.phase = p;
        result.phaseProgress = 0;
        result.liveMbps = 0;
    };
    auto fail = [&](const std::string& why) {
        std::lock_guard<std::mutex> guard(lock);
        result.phase = SpeedPhase::Failed;
        result.error = why;
        logLine(LogLevel::Bad, "speedtest: %s", why.c_str());
    };

    phase(SpeedPhase::Server);
    logLine(LogLevel::Info, "speedtest: resolving %s", kServer);
    const Ip4 server = resolve(kServer);
    if (server == 0) {
        fail("cannot resolve the test server: no internet?");
        platform::threadExit();
        busy = false;
        return;
    }
    PublicInfo info;
    fetchPublicInfo(info);
    {
        std::lock_guard<std::mutex> guard(lock);
        result.ip = info.ip;
        result.isp = info.isp;
        result.asn = info.asn;
        result.city = info.city;
        result.country = info.country;
        result.colo = info.colo;
    }
    logLine(LogLevel::Data, "    server %s (%s) colo %s, you are %s / %s", kServer, ipText(server).c_str(), info.colo.c_str(), info.ip.c_str(),
            info.isp.c_str());

    // ---- latency and jitter at rest
    phase(SpeedPhase::Latency);
    std::vector<float> pings;
    int lost = 0;
    for (int i = 0; i < 16 && !cancel; i++) {
        const float ms = handshakeMs(server);
        if (ms < 0) lost++;
        else pings.push_back(ms);
        {
            std::lock_guard<std::mutex> guard(lock);
            result.pingSamples = pings;
            result.phaseProgress = static_cast<float>(i + 1) / 16.0f;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(80));
    }
    double jitter = 0;
    for (size_t i = 1; i < pings.size(); i++) jitter += std::fabs(pings[i] - pings[i - 1]);
    {
        std::lock_guard<std::mutex> guard(lock);
        result.idleMs = median(pings);
        result.jitterMs = pings.size() > 1 ? jitter / static_cast<double>(pings.size() - 1) : -1;
        result.lossPercent = lost * 100 / 16;
    }
    logLine(LogLevel::Data, "    latency %.1f ms, jitter %.1f ms, %d/16 lost", median(pings), pings.size() > 1 ? jitter / (pings.size() - 1) : 0.0, lost);
    if (pings.empty() && !cancel) {
        fail("the server did not answer (firewall or no internet)");
        platform::threadExit();
        busy = false;
        return;
    }

    if (!cancel) {
        phase(SpeedPhase::Download);
        const double mbps = measure(false);
        std::lock_guard<std::mutex> guard(lock);
        result.downloadMbps = mbps;
    }
    if (!cancel && result.phase != SpeedPhase::Failed) {
        phase(SpeedPhase::Upload);
        const double mbps = measure(true);
        std::lock_guard<std::mutex> guard(lock);
        result.uploadMbps = mbps;
    }
    {
        std::lock_guard<std::mutex> guard(lock);
        if (result.phase != SpeedPhase::Failed) result.phase = cancel ? SpeedPhase::Idle : SpeedPhase::Done;
        result.liveMbps = 0;
        logLine(LogLevel::Good, "speedtest: down %.1f Mbps, up %.1f Mbps, ping %.0f ms, bufferbloat %s", result.downloadMbps, result.uploadMbps,
                result.idleMs, bufferbloatGrade(result.idleMs, std::max(result.loadedDownMs, result.loadedUpMs)));
    }
    platform::threadExit();
    busy = false;
}

double SpeedTest::measure(bool upload) {
    std::atomic<long long> bytes{0};
    std::atomic<bool> done{false};
    std::atomic<int> failures{0};
    std::string lastError;
    std::mutex errorLock;
    const std::string down = std::string("https://") + kServer + "/__down?bytes=25000000";
    const std::string up = std::string("https://") + kServer + "/__up";
    logLine(LogLevel::Info, "speedtest: %s, %d streams, %.0f s", upload ? "upload" : "download", kStreams, kSeconds);

    std::vector<std::thread> streams;
    for (int i = 0; i < kStreams; i++) {
        streams.emplace_back([&] {
            while (!done && !cancel && failures < 6) {
                std::string error;
                const bool ok = upload ? platform::httpUpload(up, 8000000, done, bytes, error) : platform::httpDownload(down, done, bytes, error);
                if (!ok && !done) {
                    failures++;
                    std::lock_guard<std::mutex> guard(errorLock);
                    lastError = error;
                    std::this_thread::sleep_for(std::chrono::milliseconds(200));
                }
            }
            platform::threadExit();
        });
    }
    // Latency under load, from its own thread.
    std::vector<float> loaded;
    std::mutex loadedLock;
    const Ip4 server = resolve(kServer);
    std::thread pinger([&] {
        while (!done && !cancel) {
            const float ms = handshakeMs(server);
            if (ms >= 0) {
                std::lock_guard<std::mutex> guard(loadedLock);
                loaded.push_back(ms);
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(300));
        }
    });

    std::vector<float> samples;
    long long last = 0;
    const double begin = nowSeconds();
    double previous = begin;
    while (!cancel && nowSeconds() - begin < kSeconds && failures < 6 * kStreams) {
        std::this_thread::sleep_for(std::chrono::milliseconds(250));
        const double now = nowSeconds();
        const long long total = bytes.load();
        const float mbps = static_cast<float>((total - last) * 8.0 / (now - previous) / 1e6);
        last = total;
        previous = now;
        samples.push_back(mbps);
        std::lock_guard<std::mutex> guard(lock);
        (upload ? result.upSamples : result.downSamples) = samples;
        const size_t n = samples.size();
        result.liveMbps = n >= 2 ? (samples[n - 1] + samples[n - 2]) / 2 : mbps;
        result.phaseProgress = static_cast<float>((now - begin) / kSeconds);
        double& peak = upload ? result.peakUpload : result.peakDownload;
        peak = std::max(peak, static_cast<double>(result.liveMbps));
    }
    done = true;
    for (std::thread& t : streams) t.join();
    pinger.join();

    const long long total = bytes.load();
    std::lock_guard<std::mutex> guard(lock);
    result.bytesUsed += total;
    {
        std::lock_guard<std::mutex> g(loadedLock);
        (upload ? result.loadedUpMs : result.loadedDownMs) = median(loaded);
    }
    if (total < 50000) {
        result.phase = SpeedPhase::Failed;
        result.error = lastError.empty() ? "no data moved" : lastError;
        logLine(LogLevel::Bad, "speedtest: %s failed: %s", upload ? "upload" : "download", result.error.c_str());
        return -1;
    }
    // Steady state: leave out the first quarter of the samples (slow start).
    const size_t skip = samples.size() / 4;
    double sum = 0;
    for (size_t i = skip; i < samples.size(); i++) sum += samples[i];
    const double mbps = samples.size() > skip ? sum / static_cast<double>(samples.size() - skip) : 0;
    logLine(LogLevel::Data, "    %s %.1f Mbps (peak %.1f), %.1f MB moved", upload ? "up" : "down", mbps, upload ? result.peakUpload : result.peakDownload,
            total / 1e6);
    return mbps;
}
