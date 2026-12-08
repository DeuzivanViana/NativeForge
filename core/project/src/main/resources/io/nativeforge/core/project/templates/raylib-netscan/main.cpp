// NetSpecter: a LAN scanner with a hacker terminal look, written with raylib.
//
//   SCAN   finds every device on the Wi-Fi network (ping sweep, TCP probes, NetBIOS, mDNS,
//          SSDP/UPnP, ARP, reverse DNS) on a radar, then guesses what each one is: router,
//          iPhone, Chromecast, printer... Tap a device for everything that was learned and why.
//   NET    the link as Android sees it: Wi-Fi signal, band and channel, subnet maths, gateway
//          latency, DNS, public IP and provider
//   SPEED  latency, jitter, download, upload and bufferbloat against Cloudflare's servers
//   PORTS  TCP port scan of any device with service names and banners
//   NERD   live traffic counters and scan telemetry: packets, vendors, latency histogram, TTLs
//   LOG    every probe and answer, as it happens
//
// Only scan networks you own or may test. Everything here is ordinary traffic (pings, connects,
// name queries); the port scan of a device you don't own can still be unwelcome.
//
// Android APIs come through JNI in platform.cpp; the networking is plain sockets in net.cpp and
// discovery.cpp, so most of it also runs on a Linux computer. Sounds are synthesized (sound.cpp),
// the CRT effect is a fragment shader (ui.cpp).
#include "ui.h"

#include <algorithm>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <map>

namespace {

enum Tab { kScan, kNet, kSpeed, kPorts, kNerd, kLog, kTabCount };
const char* const kTabNames[] = {"SCAN", "NET", "SPEED", "PORTS", "NERD", "LOG"};

std::string textf(const char* pattern, ...) __attribute__((format(printf, 1, 2)));
std::string textf(const char* pattern, ...) {
    char text[512];
    va_list args;
    va_start(args, pattern);
    vsnprintf(text, sizeof text, pattern, args);
    va_end(args);
    return text;
}

void push(std::vector<float>& values, float value, size_t limit = 120) {
    values.push_back(value);
    if (values.size() > limit) values.erase(values.begin());
}

std::string bytesText(double bytes) {
    if (bytes < 0) return "-";
    if (bytes < 1024) return textf("%.0f B", bytes);
    if (bytes < 1024 * 1024) return textf("%.1f KB", bytes / 1024);
    if (bytes < 1024.0 * 1024 * 1024) return textf("%.1f MB", bytes / 1024 / 1024);
    return textf("%.2f GB", bytes / 1024 / 1024 / 1024);
}

std::string msText(float ms) {
    if (ms < 0) return "--";
    if (ms < 1) return "<1 ms";
    return textf(ms < 10 ? "%.1f ms" : "%.0f ms", ms);
}

std::string rateText(double bytesPerSecond) {
    const double bits = bytesPerSecond * 8;
    if (bits < 1e3) return textf("%.0f bit/s", bits);
    if (bits < 1e6) return textf("%.1f kbit/s", bits / 1e3);
    return textf("%.2f Mbit/s", bits / 1e6);
}

uint32_t mix(uint32_t x) {
    x ^= x >> 16;
    x *= 0x45D9F3Bu;
    x ^= x >> 16;
    return x;
}

// ---------------------------------------------------------------- background helpers

// Pings the gateway once a second for the NET tab's latency graph. Falls back to a TCP handshake
// when ICMP sockets are not allowed.
class GatewayMonitor {
public:
    ~GatewayMonitor() { stop(); }
    void start(Ip4 ip) {
        if (ip == target && worker.joinable()) return;
        stop();
        target = ip;
        quit = false;
        worker = std::thread([this] { run(); });
    }
    void stop() {
        quit = true;
        if (worker.joinable()) worker.join();
    }
    void read(std::vector<float>& out, int& sent, int& lost) {
        std::lock_guard<std::mutex> guard(lock);
        out = samples;
        sent = pings;
        lost = losses;
    }

private:
    void run() {
        while (!quit) {
            float ms = pingOnce(target, 900);
            if (ms < 0) {
                std::vector<TcpProbe> probe = {{target, 53}, {target, 80}};
                probeTcp(probe, 900, 2);
                for (const TcpProbe& p : probe) {
                    if ((p.state == 1 || p.state == 2) && (ms < 0 || p.ms < ms)) ms = p.ms;
                }
            }
            {
                std::lock_guard<std::mutex> guard(lock);
                pings++;
                if (ms < 0) losses++;
                else push(samples, ms);
            }
            for (int i = 0; i < 10 && !quit; i++) std::this_thread::sleep_for(std::chrono::milliseconds(100));
        }
    }
    std::thread worker;
    std::atomic<bool> quit{false};
    std::mutex lock;
    std::vector<float> samples;
    int pings = 0, losses = 0;
    Ip4 target = 0;
};

class PublicLookup {
public:
    ~PublicLookup() {
        if (worker.joinable()) worker.join();
    }
    void start() {
        if (busy) return;
        if (worker.joinable()) worker.join();
        busy = true;
        {
            std::lock_guard<std::mutex> guard(lock);
            state = "querying speed.cloudflare.com/meta ...";
        }
        worker = std::thread([this] {
            PublicInfo found;
            const bool ok = fetchPublicInfo(found);
            {
                std::lock_guard<std::mutex> guard(lock);
                info = found;
                state = ok ? "" : "unavailable (no internet?)";
            }
            platform::threadExit();
            busy = false;
        });
    }
    void read(PublicInfo& out, std::string& status) {
        std::lock_guard<std::mutex> guard(lock);
        out = info;
        status = state;
    }

private:
    std::thread worker;
    std::atomic<bool> busy{false};
    std::mutex lock;
    PublicInfo info;
    std::string state = "tap REFRESH";
};

// ---------------------------------------------------------------- app state

struct Wave {
    Vector2 at;
    double started;
    Color color;
};

struct App {
    Tab tab = kScan;
    Scanner scanner;
    PortScanner portScanner;
    SpeedTest speed;
    GatewayMonitor gatewayMonitor;
    PublicLookup publicLookup;
    bool publicAsked = false;

    // Network context
    Interface lan;
    bool hasLan = false;
    Ip4 gateway = 0;
    std::vector<Ip4> dns;
    DeviceDetails device;
    WifiDetails wifi;
    LinkDetails link;
    double lastNetworkPoll = -100, lastWifiPoll = -100;
    std::vector<float> rssi;

    // Traffic
    TrafficCounters traffic, previousTraffic;
    double lastTrafficPoll = -100;
    std::vector<float> rxRate, txRate;

    // Scan
    uint64_t scanVersion = 0;
    std::vector<Device> devices;
    ScanStats stats;
    bool wasScanning = false;
    std::map<Ip4, double> revealed;
    std::vector<Wave> waves;
    Ip4 detail = 0;
    bool detailOpen = false;
    Scroll listScroll, detailScroll, netScroll, nerdScroll, logScroll, portScroll, speedScroll;
    double nextChatter = 0;
    float sweep = 0;
    int foundCount = 0;

    // Ports
    Ip4 portTarget = 0;
    PortMode portMode = PortMode::Top;
    std::vector<OpenPort> openPorts;
    std::vector<int> portOrder;
    std::vector<PortState> portStates;
    int portsDone = 0, portsClosed = 0, portsFiltered = 0;
    double portStarted = 0, portFinished = 0;
    Ip4 portScanned = 0;
    bool wasPortScanning = false;
    Texture2D portMap{};
    Image portImage{};

    // Speed
    bool wasSpeedTesting = false;
    float needle = 0;

    // Log
    std::vector<LogLine> log;
    size_t logIndex = 0;

    // Boot screen
    std::vector<std::string> bootLines;
    double bootStarted = 0;
    bool booting = true;
    size_t bootTyped = 0;

    bool muted = false;
    std::string status;
    double statusUntil = 0;
};

void say(App& app, const std::string& text) {
    app.status = text;
    app.statusUntil = ui.time + 3;
}

// ---------------------------------------------------------------- network context

void refreshNetwork(App& app) {
    app.hasLan = findLan(app.lan);
    app.link = platform::link();
    app.dns.clear();
    for (const std::string& server : app.link.dns) {
        Ip4 ip = 0;
        if (parseIp(server, ip)) app.dns.push_back(ip);
    }
    Ip4 gateway = app.link.gateway;
    if (app.hasLan && (gateway == 0 || (gateway & app.lan.mask) != (app.lan.ip & app.lan.mask))) {
        gateway = (app.lan.ip & app.lan.mask) + 1;  // the usual .1 when Android does not say
    }
    app.gateway = app.hasLan ? gateway : 0;
    if (app.gateway != 0) app.gatewayMonitor.start(app.gateway);
    app.lastNetworkPoll = ui.time;
}

void startScan(App& app) {
    refreshNetwork(app);
    if (!app.hasLan) {
        say(app, "No Wi-Fi or Ethernet LAN: connect to a network first");
        sfx(Sfx::Alert);
        glitch(0.6f);
        return;
    }
    app.revealed.clear();
    app.waves.clear();
    app.foundCount = 0;
    app.detailOpen = false;
    app.scanner.start(app.lan, app.gateway, app.dns, app.device.maker + " " + app.device.model);
    sfx(Sfx::Glitch);
    glitch(0.7f);
}

const Device* findDevice(const App& app, Ip4 ip) {
    for (const Device& d : app.devices) {
        if (d.ip == ip) return &d;
    }
    return nullptr;
}

// ---------------------------------------------------------------- per-frame updates

void update(App& app) {
    const double now = ui.time;
    if (now - app.lastNetworkPoll > 8) refreshNetwork(app);
    if (now - app.lastWifiPoll > 1) {
        app.wifi = platform::wifi();
        if (app.wifi.connected) push(app.rssi, static_cast<float>(app.wifi.rssi));
        app.lastWifiPoll = now;
    }
    if (now - app.lastTrafficPoll >= 1) {
        app.previousTraffic = app.traffic;
        app.traffic = platform::traffic();
        if (app.previousTraffic.known && app.traffic.known) {
            const float seconds = static_cast<float>(now - app.lastTrafficPoll);
            push(app.rxRate, static_cast<float>(app.traffic.totalRx - app.previousTraffic.totalRx) / seconds);
            push(app.txRate, static_cast<float>(app.traffic.totalTx - app.previousTraffic.totalTx) / seconds);
        }
        app.lastTrafficPoll = now;
    }

    // Scan results and their effects.
    app.scanner.snapshot(app.scanVersion, app.devices, app.stats);
    for (Ip4 ip : app.scanner.takeFound()) {
        app.revealed[ip] = now;
        if (ip != app.stats.self) {
            sfx(Sfx::Found, app.foundCount++);
            glitch(0.12f);
        }
    }
    const bool scanning = app.scanner.running();
    if (scanning && now > app.nextChatter) {
        sfx(Sfx::Chatter);
        app.nextChatter = now + 0.12 + (mix(static_cast<uint32_t>(now * 1000)) % 250) / 1000.0;
    }
    if (app.wasScanning && !scanning) {
        sfx(Sfx::Done);
        glitch(0.45f);
        say(app, textf("Scan complete: %d devices", app.stats.alive));
    }
    app.wasScanning = scanning;

    // Port scanner.
    app.portScanner.snapshot(app.openPorts, app.portOrder, app.portStates, app.portsDone, app.portsClosed, app.portsFiltered, app.portStarted,
                             app.portFinished, app.portScanned);
    for (int port : app.portScanner.takeOpened()) {
        (void)port;
        sfx(Sfx::Open);
        glitch(0.1f);
    }
    if (app.wasPortScanning && !app.portScanner.running()) sfx(Sfx::Done);
    app.wasPortScanning = app.portScanner.running();

    // Speed test drone and end.
    const SpeedResult speed = app.speed.snapshot();
    const bool transferring = speed.phase == SpeedPhase::Download || speed.phase == SpeedPhase::Upload;
    soundDrone(transferring ? std::max(0.5f, speed.liveMbps) : 0);
    if (app.wasSpeedTesting && !app.speed.running()) {
        sfx(speed.phase == SpeedPhase::Failed ? Sfx::Alert : Sfx::Done);
        glitch(0.4f);
    }
    app.wasSpeedTesting = app.speed.running();

    app.logIndex = logRead(app.logIndex, app.log);
    if (app.log.size() > 3000) app.log.erase(app.log.begin(), app.log.begin() + 500);

    if (IsKeyPressed(KEY_BACK) && app.detailOpen) app.detailOpen = false;
}

// ---------------------------------------------------------------- cards (NET, NERD, details)

struct Row {
    std::string key, value;
    Color color = pal::white;
    bool wrap = false;  // full-width wrapped text, no key
};

struct Card {
    Card(std::string name, Color tint) : title(std::move(name)), color(tint) {}
    std::string title;
    Color color = pal::green;
    std::vector<Row> rows;
    const std::vector<float>* spark = nullptr;
    float low = 0, high = 1;
    Color sparkColor = pal::green;
    const std::vector<float>* spark2 = nullptr;  // drawn over the first, same scale
    Color spark2Color = pal::cyan;
    std::vector<std::pair<std::string, float>> bars;  // label, 0..1
    std::vector<std::string> barValues;
    Color barColor = pal::green;
    const char* button = nullptr;
};

// Draws the card at y (or only measures it when it is off screen); returns its height and sets
// `pressed` when its button was tapped.
float drawCard(const Card& card, float x, float y, float width, Rectangle view, bool* pressed = nullptr) {
    const float pad = U(8), rowH = U(17), keyW = U(96), textSize = U(11.5f);
    float height = U(24);
    for (const Row& r : card.rows) height += r.wrap ? drawWrapped(r.value, 0, 0, U(10.5f), r.color, width - 2 * pad, false) + U(3) : rowH;
    if (card.spark) height += U(52);
    height += static_cast<float>(card.bars.size()) * U(17);
    if (card.button) height += U(40);
    height += pad;
    if (y > view.y + view.height || y + height < view.y) return height;

    frame({x, y, width, height}, card.color);
    drawText(card.title.c_str(), x + pad, y + U(6), U(11), card.color);
    DrawRectangleRec({x + pad, y + U(20), width - 2 * pad, std::max(1.0f, U(0.6f))}, alpha(card.color, 0.25f));
    float cy = y + U(26);
    for (const Row& r : card.rows) {
        if (r.wrap) {
            cy += drawWrapped(r.value, x + pad, cy, U(10.5f), r.color, width - 2 * pad) + U(3);
            continue;
        }
        drawText(r.key.c_str(), x + pad, cy + U(1), U(10), pal::greenDim);
        drawTextFit(r.value, x + pad + keyW, cy, textSize, r.color, width - 2 * pad - keyW);
        cy += rowH;
    }
    if (card.spark) {
        const Rectangle area{x + pad, cy + U(4), width - 2 * pad, U(42)};
        sparkline(area, *card.spark, card.low, card.high, card.sparkColor);
        if (card.spark2) sparkline(area, *card.spark2, card.low, card.high, card.spark2Color, false);
        cy += U(52);
    }
    for (size_t i = 0; i < card.bars.size(); i++) {
        const float labelW = U(110), valueW = U(44);
        drawTextFit(card.bars[i].first, x + pad, cy + U(2), U(10), pal::white, labelW - U(4));
        bar({x + pad + labelW, cy + U(4), width - 2 * pad - labelW - valueW, U(8)}, card.bars[i].second, card.barColor);
        if (i < card.barValues.size()) drawTextRight(card.barValues[i].c_str(), x + width - pad, cy + U(2), U(10), pal::greenDim);
        cy += U(17);
    }
    if (card.button) {
        if (button({x + pad, cy + U(4), width - 2 * pad, U(30)}, card.button, card.color) && pressed) *pressed = true;
    }
    return height;
}

// ---------------------------------------------------------------- header and tabs

void drawHeader(App& app, float top) {
    const float m = U(10);
    const char* title = "NETSPECTER";
    const float size = U(21);
    // Glitch: shifted copies in magenta and cyan.
    if (ui.glitch > 0.05f) {
        const float j = U(3) * ui.glitch;
        drawText(title, m - j, top, size, alpha(pal::magenta, 0.7f));
        drawText(title, m + j, top + U(1), size, alpha(pal::cyan, 0.7f));
    }
    drawGlow(title, m, top, size, pal::green);
    drawText("v1.0", m + textWidth(title, size) + U(6), top + U(10), U(9), pal::greenDim);

    // Toggles: CRT shader and sound.
    const float bw = U(40), bh = U(22);
    if (button({ui.width - m - bw, top, bw, bh}, app.muted ? "MUTE" : "SND", pal::green, !app.muted)) {
        app.muted = !app.muted;
        soundMute(app.muted);
    }
    if (button({ui.width - m - 2 * bw - U(6), top, bw, bh}, "CRT", pal::green, ui.fx)) ui.fx = !ui.fx;

    // Status line with a blinking cursor.
    std::string line;
    if (app.statusUntil > ui.time) line = "> " + app.status;
    else if (app.hasLan) line = textf("> %s %s/%d  gw %s", app.lan.name.c_str(), ipText(app.lan.ip).c_str(), prefixLength(app.lan.mask), ipText(app.gateway).c_str());
    else line = "> no LAN: " + (app.link.transport.empty() ? std::string("offline") : app.link.transport);
    if (std::fmod(ui.time, 1.0f) < 0.5f) line += "_";
    char clock[16];
    const time_t now = time(nullptr);
    strftime(clock, sizeof clock, "%H:%M:%S", localtime(&now));
    drawTextRight(clock, ui.width - m, top + U(28), U(10), pal::greenDim);
    drawTextFit(line, m, top + U(28), U(10), app.statusUntil > ui.time ? pal::amber : pal::green, ui.width - 2 * m - U(60));
}

void drawTabs(App& app, float y, float height) {
    const float m = U(6);
    const float w = (ui.width - 2 * m) / static_cast<float>(kTabCount);
    for (int i = 0; i < kTabCount; i++) {
        const Rectangle r{m + w * i + U(2), y, w - U(4), height};
        const bool active = app.tab == i;
        // A little activity light on tabs with work running.
        const bool busy = (i == kScan && app.scanner.running()) || (i == kPorts && app.portScanner.running()) || (i == kSpeed && app.speed.running());
        if (button(r, kTabNames[i], pal::green, active)) {
            if (app.tab != i) {
                app.tab = static_cast<Tab>(i);
                sfx(Sfx::Tab);
                glitch(0.25f);
                if (app.tab == kNet && !app.publicAsked) {
                    app.publicAsked = true;
                    app.publicLookup.start();
                }
            }
        }
        if (busy && std::fmod(ui.time, 0.6f) < 0.3f) DrawCircleV({r.x + r.width - U(6), r.y + U(6)}, U(2.5f), pal::amber);
    }
}

// ---------------------------------------------------------------- SCAN tab

void drawRadar(App& app, Vector2 center, float radius) {
    const bool scanning = app.scanner.running();
    const float speed = scanning ? 220.0f : 70.0f;
    const float before = app.sweep;
    app.sweep = std::fmod(app.sweep + speed * GetFrameTime(), 360.0f);
    if (scanning && app.sweep < before) sfx(Sfx::Ping);

    DrawCircleV(center, radius, alpha(pal::panel, 0.9f));
    for (int i = 1; i <= 4; i++) DrawCircleLinesV(center, radius * i / 4, alpha(pal::green, i == 4 ? 0.6f : 0.18f));
    DrawLineV({center.x - radius, center.y}, {center.x + radius, center.y}, alpha(pal::green, 0.15f));
    DrawLineV({center.x, center.y - radius}, {center.x, center.y + radius}, alpha(pal::green, 0.15f));
    for (int a = 0; a < 360; a += 10) {
        const float r = DEG2RAD * a, inner = radius * (a % 30 == 0 ? 0.92f : 0.96f);
        DrawLineV({center.x + std::cos(r) * inner, center.y + std::sin(r) * inner}, {center.x + std::cos(r) * radius, center.y + std::sin(r) * radius},
                  alpha(pal::green, 0.4f));
    }
    // Sweep with a fading trail.
    for (int i = 0; i < 30; i++) {
        const float a0 = app.sweep - static_cast<float>(i + 1) * 2.0f, a1 = app.sweep - static_cast<float>(i) * 2.0f;
        DrawCircleSector(center, radius, a0, a1, 2, alpha(pal::green, 0.22f * (1.0f - i / 30.0f)));
    }
    const float s = DEG2RAD * app.sweep;
    DrawLineEx(center, {center.x + std::cos(s) * radius, center.y + std::sin(s) * radius}, std::max(1.0f, U(1.5f)), pal::green);

    // Devices: angle from a hash of the address, distance from the round-trip time.
    for (const Device& d : app.devices) {
        if (d.firstSeen == 0) continue;
        float distance = 0;
        if (!d.self) {
            const float rtt = d.rttBest >= 0 ? d.rttBest : 200.0f;
            distance = 0.28f + 0.56f * std::min(1.0f, std::log10(1.0f + rtt) / std::log10(1.0f + 250.0f));
            distance += static_cast<float>(mix(d.ip * 31u) % 100) / 100.0f * 0.12f;  // spread equal latencies apart
        }
        const float angle = static_cast<float>(mix(d.ip) % 3600) / 10.0f;
        const Vector2 at{center.x + std::cos(DEG2RAD * angle) * radius * distance, center.y + std::sin(DEG2RAD * angle) * radius * distance};
        const float since = std::fmod(app.sweep - angle + 720.0f, 360.0f);  // degrees since the sweep passed
        const float glow = 0.35f + 0.65f * std::exp(-since / 70.0f);
        const Color c = d.self ? pal::white : typeColor(d.type);
        if (d.gateway) {
            const float k = U(5);
            DrawTriangle({at.x, at.y - k}, {at.x - k, at.y}, {at.x + k, at.y}, alpha(c, glow));
            DrawTriangle({at.x - k, at.y}, {at.x, at.y + k}, {at.x + k, at.y}, alpha(c, glow));
        } else {
            DrawCircleV(at, U(5) * glow, alpha(c, 0.25f * glow));
            DrawCircleV(at, U(2.6f), alpha(c, glow));
        }
        if (since < 50 || d.self) drawText(d.self ? "YOU" : textf(".%u", d.ip & 255).c_str(), at.x + U(5), at.y - U(4), U(8), alpha(c, glow));
        auto revealed = app.revealed.find(d.ip);
        if (revealed != app.revealed.end() && ui.time - revealed->second < 0.05) app.waves.push_back({at, ui.time, c});
    }
    // Expanding rings where devices just answered.
    for (size_t i = app.waves.size(); i-- > 0;) {
        const float t = static_cast<float>(ui.time - app.waves[i].started);
        if (t > 1.2f) {
            app.waves.erase(app.waves.begin() + static_cast<long>(i));
            continue;
        }
        DrawCircleLinesV(app.waves[i].at, U(4) + t * U(30), alpha(app.waves[i].color, 1.0f - t / 1.2f));
    }
}

void drawDeviceDetails(App& app, Rectangle area);

void drawScan(App& app, Rectangle area) {
    if (app.detailOpen) {
        drawDeviceDetails(app, area);
        return;
    }
    const bool wide = area.width > area.height * 1.15f;
    const bool scanning = app.scanner.running();
    const ScanStats& st = app.stats;
    const float m = U(10);

    // Radar and the numbers beside it (or above the list, in landscape on the left).
    const float radarSize = wide ? std::min(area.height * 0.42f, U(170)) : std::min(U(160), area.width * 0.46f);
    const Rectangle top = wide ? Rectangle{area.x + m, area.y + U(4), U(210), area.height - U(8)}
                               : Rectangle{area.x + m, area.y + U(4), area.width - 2 * m, radarSize + U(8)};
    const Vector2 center = wide ? Vector2{top.x + top.width / 2, top.y + radarSize / 2 + U(4)} : Vector2{top.x + radarSize / 2, top.y + radarSize / 2 + U(4)};
    drawRadar(app, center, radarSize / 2);

    const float sx = wide ? top.x : top.x + radarSize + U(12);
    float sy = wide ? top.y + radarSize + U(14) : top.y + U(2);
    const float sw = wide ? top.width : top.width - radarSize - U(12);
    const Color phaseColor = scanning ? pal::amber : st.finished > 0 ? pal::green : pal::greenDim;
    drawText("STATUS", sx, sy, U(9), pal::greenDim);
    sy += U(12);
    const std::string phase = scanning ? textf("[%d/%d] %s", st.phase, st.phases, st.phaseName.c_str())
                                       : st.finished > 0 ? st.phaseName : app.hasLan ? "IDLE - READY" : "NO LAN";
    drawTextFit(phase, sx, sy, U(11), phaseColor, sw);
    sy += U(16);
    bar({sx, sy, sw, U(7)}, scanning || st.finished > 0 ? st.progress : 0, phaseColor);
    sy += U(13);
    const double elapsed = st.started > 0 ? (scanning ? nowSeconds() : st.finished) - st.started : 0;
    const Row rows[] = {
        {"HOSTS", textf("%d / %d", st.alive, st.targets), pal::white},
        {"ELAPSED", textf("%.1f s", elapsed), pal::white},
        {"PKTS TX", textf("%lld", st.icmpSent + st.tcpProbes + st.udpSent), pal::white},
        {"PKTS RX", textf("%lld", st.icmpReplies + st.tcpAnswers + st.udpReplies), pal::white},
        {"NAMES", textf("mdns %d nbns %d dns %d", st.mdnsAnswers, st.netbiosAnswers, st.dnsAnswers), pal::white},
    };
    for (const Row& r : rows) {
        if (wide && (r.key == "PKTS TX" || r.key == "PKTS RX")) continue;  // short landscape column
        drawText(r.key.c_str(), sx, sy, U(9.5f), pal::greenDim);
        drawTextFit(r.value, sx + U(58), sy, U(10.5f), r.color, sw - U(58));
        sy += U(14);
    }

    // Scan button.
    const float buttonY = wide ? sy + U(8) : top.y + top.height + U(4);
    const Rectangle scanButton{wide ? sx : area.x + m, buttonY, wide ? sw : area.width - 2 * m, U(36)};
    if (scanning) {
        if (button(scanButton, "[ ABORT SCAN ]", pal::red)) app.scanner.stop();
    } else if (button(scanButton, st.finished > 0 ? "[ RESCAN NETWORK ]" : "[ SCAN NETWORK ]", pal::green, false, app.hasLan)) {
        startScan(app);
    }

    // Device list.
    const Rectangle list = wide ? Rectangle{top.x + top.width + U(12), area.y + U(4), area.x + area.width - (top.x + top.width + U(12)) - m, area.height - U(8)}
                                : Rectangle{area.x + m, scanButton.y + scanButton.height + U(8), area.width - 2 * m, area.y + area.height - (scanButton.y + scanButton.height + U(8))};
    frame(list, pal::green, 0.35f);
    const int shown = static_cast<int>(std::count_if(app.devices.begin(), app.devices.end(), [](const Device& d) { return d.firstSeen != 0; }));
    if (scanning || shown <= 1) drawRain(list, scanning ? 0.55f : 0.25f);
    if (scanning) drawScanBand(list, pal::green);
    sectionTitle(textf("DEVICES [%d]", shown).c_str(), list.x + U(8), list.y + U(6), list.width - U(16), pal::green);
    const Rectangle rowsArea{list.x, list.y + U(22), list.width, list.height - U(24)};
    const float rowH = U(44);
    app.listScroll.content = static_cast<float>(shown) * rowH;
    app.listScroll.update(rowsArea);
    beginClip(rowsArea);
    float y = rowsArea.y - app.listScroll.offset;
    for (const Device& d : app.devices) {
        if (d.firstSeen == 0) continue;
        const Rectangle row{rowsArea.x + U(4), y, rowsArea.width - U(8), rowH - U(4)};
        y += rowH;
        if (row.y > rowsArea.y + rowsArea.height || row.y + row.height < rowsArea.y) continue;
        auto revealedAt = app.revealed.find(d.ip);
        const float age = revealedAt == app.revealed.end() ? 10.0f : static_cast<float>(ui.time - revealedAt->second);
        if (age < 0.6f) DrawRectangleRec(row, alpha(pal::green, 0.35f * (1 - age / 0.6f)));
        const bool held = ui.down && !ui.dragging && CheckCollisionPointRec(ui.pressAt, row);
        DrawRectangleRec(row, alpha(pal::bg, 0.8f));  // keeps the rain behind readable
        DrawRectangleRec(row, alpha(pal::green, held ? 0.18f : 0.04f));
        const Color c = d.self ? pal::white : typeColor(d.type);
        DrawRectangleRec({row.x, row.y, U(2), row.height}, c);
        drawText(textf("[%s]", typeTag(d.type)).c_str(), row.x + U(7), row.y + U(5), U(11), c);
        const float nameX = row.x + U(50), rightW = U(62);
        drawScramble(d.name, nameX, row.y + U(4), U(12.5f), pal::white, age / 0.8f, row.width - U(50) - rightW);
        std::string second = ipText(d.ip);
        const std::string what = !d.model.empty() ? d.model : d.vendor;
        if (!what.empty()) second += "  " + what;
        if (!d.os.empty() && d.os.find("TTL") == std::string::npos && what.find(d.os) == std::string::npos) second += "  " + d.os;
        drawTextFit(second, nameX, row.y + U(21), U(10), pal::greenDim, row.width - U(50) - rightW);
        const std::string rtt = d.self ? "YOU" : d.gateway ? "GW" : msText(d.rttBest);
        drawTextRight(rtt.c_str(), row.x + row.width - U(6), row.y + U(5), U(11), d.self || d.gateway ? pal::amber : pal::green);
        if (d.confidence > 0) {
            bar({row.x + row.width - U(50), row.y + U(25), U(44), U(5)}, d.confidence / 100.0f, alpha(c, 0.8f));
        }
        if (tapped(row)) {
            app.detail = d.ip;
            app.detailOpen = true;
            app.detailScroll = Scroll{};
            sfx(Sfx::Tab);
            glitch(0.2f);
        }
    }
    endClip();
    if (shown <= 1 && !scanning) {
        drawTextCenter(app.hasLan ? "NO TARGETS ACQUIRED" : "CONNECT TO WI-FI", rowsArea.x + rowsArea.width / 2, rowsArea.y + rowsArea.height / 2 - U(10), U(13), pal::green);
        drawTextCenter(app.hasLan ? "tap SCAN NETWORK" : "the scan needs a local network", rowsArea.x + rowsArea.width / 2, rowsArea.y + rowsArea.height / 2 + U(8), U(10), pal::greenDim);
    }
}

std::string seenVia(const Device& d) {
    std::string via;
    auto add = [&](bool on, const char* name) {
        if (on) via += (via.empty() ? "" : " + ") + std::string(name);
    };
    add(d.viaIcmp, "ICMP");
    add(d.viaTcp, "TCP");
    add(d.viaNetbios, "NetBIOS");
    add(d.viaMdns, "mDNS");
    add(d.viaSsdp, "SSDP");
    add(d.viaArp, "ARP");
    return via.empty() ? (d.self ? "this device" : "-") : via;
}

void drawDeviceDetails(App& app, Rectangle area) {
    const Device* found = findDevice(app, app.detail);
    if (found == nullptr) {
        app.detailOpen = false;
        return;
    }
    const Device d = *found;  // a copy: the list may change while drawing
    const float m = U(10);
    const Color c = d.self ? pal::white : typeColor(d.type);

    // Title block.
    drawText(textf("[%s]", typeTag(d.type)).c_str(), area.x + m, area.y + U(6), U(16), c);
    drawTextFit(d.name, area.x + m + U(56), area.y + U(4), U(17), pal::white, area.width - 2 * m - U(56));
    drawTextFit(textf("%s  %d%% sure", typeName(d.type), d.confidence), area.x + m + U(56), area.y + U(26), U(10.5f), c, area.width - 2 * m - U(56));
    bar({area.x + m, area.y + U(44), area.width - 2 * m, U(5)}, d.confidence / 100.0f, c);

    const float buttonsH = U(36);
    const Rectangle view{area.x + m, area.y + U(56), area.width - 2 * m, area.height - U(56) - buttonsH - U(10)};
    std::vector<Card> cards;
    Card identity{"IDENTITY", c};
    identity.rows = {
        {"IP", ipText(d.ip)},
        {"MAC", d.hasMac ? macText(d.mac) + (d.randomMac ? "  (private)" : "") : d.self ? "hidden by Android" : "not visible (see NERD tab)", d.hasMac ? pal::white : pal::grey},
        {"VENDOR", d.vendor.empty() ? (d.randomMac ? "none: randomized MAC" : "-") : d.vendor},
        {"MODEL", d.model.empty() ? "-" : d.model},
        {"OS", d.os.empty() ? "-" : d.os},
    };
    cards.push_back(identity);

    Card discovery{"DISCOVERY", pal::green};
    discovery.rows = {
        {"SEEN VIA", seenVia(d)},
        {"LATENCY", d.rttBest >= 0 ? textf("%.2f ms best, %.2f ms last", d.rttBest, d.rtt) : "-"},
        {"TTL", d.ttl > 0 ? textf("%d", d.ttl) : "-"},
    };
    if (!d.dnsName.empty()) discovery.rows.push_back({"DNS", d.dnsName});
    if (!d.mdnsName.empty()) discovery.rows.push_back({"MDNS", d.mdnsName + ".local"});
    if (!d.netbiosName.empty()) discovery.rows.push_back({"NETBIOS", d.netbiosName + (d.netbiosGroup.empty() ? "" : " @ " + d.netbiosGroup)});
    if (!d.upnpName.empty()) discovery.rows.push_back({"UPNP", d.upnpName});
    if (!d.upnpMaker.empty() || !d.upnpModel.empty()) discovery.rows.push_back({"UPNP MODEL", d.upnpMaker + " " + d.upnpModel});
    if (!d.upnpType.empty()) discovery.rows.push_back({"UPNP TYPE", d.upnpType});
    if (!d.ssdpServer.empty()) discovery.rows.push_back({"SSDP", d.ssdpServer});
    if (!d.hinfo.empty()) discovery.rows.push_back({"HINFO", d.hinfo});
    cards.push_back(discovery);

    if (!d.openPorts.empty()) {
        Card ports{textf("OPEN PORTS (quick probe) [%zu]", d.openPorts.size()), pal::amber};
        for (int p : d.openPorts) ports.rows.push_back({textf("%d/tcp", p), serviceName(p), pal::white});
        cards.push_back(ports);
    }
    if (!d.services.empty()) {
        Card services{textf("MDNS SERVICES [%zu]", d.services.size()), pal::cyan};
        for (const MdnsService& s : d.services) {
            std::string txt;
            for (const auto& kv : s.txt) {
                if (txt.size() > 120) break;
                txt += (txt.empty() ? "" : " ") + kv.first + "=" + kv.second;
            }
            services.rows.push_back({"", s.type + (s.port ? textf(" :%d", s.port) : "") + "  \"" + s.instance + "\"", pal::white, true});
            if (!txt.empty()) services.rows.push_back({"", "  " + txt, pal::greenDim, true});
        }
        cards.push_back(services);
    }
    Card evidence{"WHY THIS GUESS", pal::magenta};
    for (const std::string& e : d.evidence) evidence.rows.push_back({"", "+ " + e, pal::white, true});
    if (d.evidence.empty()) evidence.rows.push_back({"", "no clues yet: the device only answered a probe", pal::grey, true});
    cards.push_back(evidence);

    float total = 0;
    for (const Card& card : cards) total += drawCard(card, 0, -100000, view.width, {0, 0, 0, 0}) + U(8);
    app.detailScroll.content = total;
    app.detailScroll.update(view);
    beginClip(view);
    float y = view.y - app.detailScroll.offset;
    for (const Card& card : cards) y += drawCard(card, view.x, y, view.width, view) + U(8);
    endClip();

    // Buttons.
    const float by = area.y + area.height - buttonsH - U(4), bw = (area.width - 2 * m - U(12)) / 3;
    if (button({area.x + m, by, bw, buttonsH}, "< BACK", pal::green)) app.detailOpen = false;
    if (button({area.x + m + bw + U(6), by, bw, buttonsH}, "PORT SCAN", pal::amber)) {
        app.portTarget = d.ip;
        app.tab = kPorts;
        app.portScanner.start(d.ip, app.portMode);
        glitch(0.4f);
    }
    if (button({area.x + m + 2 * (bw + U(6)), by, bw, buttonsH}, "COPY", pal::cyan)) {
        std::string text = textf("%s  %s  [%s %d%%]\n", ipText(d.ip).c_str(), d.name.c_str(), typeName(d.type), d.confidence);
        for (const Card& card : cards) {
            text += "-- " + card.title + "\n";
            for (const Row& r : card.rows) text += (r.key.empty() ? "" : r.key + ": ") + r.value + "\n";
        }
#if defined(__ANDROID__)
        platform::copyText(text);
#else
        SetClipboardText(text.c_str());
#endif
        say(app, "Device details copied");
    }
}

// ---------------------------------------------------------------- NET tab

const char* signalWord(int rssi) {
    if (rssi >= -55) return "excellent";
    if (rssi >= -67) return "good";
    if (rssi >= -75) return "fair";
    if (rssi >= -85) return "weak";
    return "unusable";
}

std::string bandAndChannel(int frequency) {
    if (frequency >= 2412 && frequency <= 2484) return textf("2.4 GHz, channel %d", frequency == 2484 ? 14 : (frequency - 2407) / 5);
    if (frequency >= 5150 && frequency <= 5895) return textf("5 GHz, channel %d", (frequency - 5000) / 5);
    if (frequency >= 5925 && frequency <= 7125) return textf("6 GHz, channel %d", (frequency - 5950) / 5);
    return frequency > 0 ? textf("%d MHz", frequency) : "-";
}

const char* wifiStandard(int standard) {
    switch (standard) {
        case 1: return "802.11a/b/g (legacy)";
        case 4: return "802.11n (Wi-Fi 4)";
        case 5: return "802.11ac (Wi-Fi 5)";
        case 6: return "802.11ax (Wi-Fi 6/6E)";
        case 7: return "802.11ad (WiGig)";
        case 8: return "802.11be (Wi-Fi 7)";
        default: return "-";
    }
}

std::string binaryMask(Ip4 mask) {
    std::string text;
    for (int i = 31; i >= 0; i--) {
        text += (mask >> i) & 1 ? '1' : '0';
        if (i % 8 == 0 && i > 0) text += '.';
    }
    return text;
}

std::string uptimeText() {
    double seconds = 0;
    if (FILE* file = fopen("/proc/uptime", "r")) {
        if (fscanf(file, "%lf", &seconds) != 1) seconds = 0;
        fclose(file);
    }
    const long s = static_cast<long>(seconds);
    return seconds > 0 ? textf("%ldd %02ldh %02ldm", s / 86400, (s / 3600) % 24, (s / 60) % 60) : "-";
}

void drawNet(App& app, Rectangle area) {
    const float m = U(10);
    const Rectangle view{area.x + m, area.y + U(4), area.width - 2 * m, area.height - U(8)};
    std::vector<Card> cards;

    Card link{"LINK", pal::green};
    link.rows = {
        {"TRANSPORT", app.link.transport.empty() ? "unknown" : app.link.transport},
        {"INTERFACE", app.link.interfaceName.empty() ? (app.hasLan ? app.lan.name : "-") : app.link.interfaceName},
        {"METERED", app.link.metered ? "yes" : "no"},
        {"VPN", app.link.vpn ? "active" : "no"},
    };
    if (app.link.downKbps > 0) link.rows.push_back({"ANDROID EST.", textf("%.1f down / %.1f up Mbps", app.link.downKbps / 1000.0, app.link.upKbps / 1000.0)});
    cards.push_back(link);

    Card wifi{"WI-FI", pal::cyan};
    if (app.wifi.connected) {
        uint8_t bssid[6] = {0};
        unsigned v[6];
        std::string bssidVendor;
        if (sscanf(app.wifi.bssid.c_str(), "%x:%x:%x:%x:%x:%x", &v[0], &v[1], &v[2], &v[3], &v[4], &v[5]) == 6) {
            for (int i = 0; i < 6; i++) bssid[i] = static_cast<uint8_t>(v[i]);
            bssidVendor = macVendor(bssid);
        }
        wifi.rows = {
            {"SSID", app.wifi.ssid.empty() ? "hidden (Android needs location permission)" : app.wifi.ssid, app.wifi.ssid.empty() ? pal::grey : pal::white},
            {"BSSID", app.wifi.bssid.empty() ? "hidden" : app.wifi.bssid + (bssidVendor.empty() ? "" : "  " + bssidVendor), app.wifi.bssid.empty() ? pal::grey : pal::white},
            {"SIGNAL", textf("%d dBm  %s", app.wifi.rssi, signalWord(app.wifi.rssi)), app.wifi.rssi >= -67 ? pal::green : app.wifi.rssi >= -80 ? pal::amber : pal::red},
            {"LINK RATE", app.wifi.txMbps > 0 ? textf("tx %d / rx %d Mbps", app.wifi.txMbps, app.wifi.rxMbps) : textf("%d Mbps", app.wifi.linkMbps)},
            {"BAND", bandAndChannel(app.wifi.frequency)},
            {"STANDARD", wifiStandard(app.wifi.standard)},
        };
        if (app.wifi.dhcpServer) wifi.rows.push_back({"DHCP", textf("%s, lease %d h", ipText(app.wifi.dhcpServer).c_str(), app.wifi.leaseSeconds / 3600)});
        wifi.spark = &app.rssi;
        wifi.low = -100;
        wifi.high = -30;
        wifi.sparkColor = pal::cyan;
    } else {
        wifi.rows = {{"", "not connected to Wi-Fi", pal::grey, true}};
    }
    cards.push_back(wifi);

    if (app.hasLan) {
        const Ip4 ip = app.lan.ip, mask = app.lan.mask, network = ip & mask, broadcast = network | ~mask;
        const int prefix = prefixLength(mask);
        const long long usable = prefix >= 31 ? (prefix == 31 ? 2 : 1) : (1LL << (32 - prefix)) - 2;
        Card subnet{"IPV4 SUBNET", pal::green};
        subnet.rows = {
            {"ADDRESS", textf("%s/%d", ipText(ip).c_str(), prefix)},
            {"NETMASK", ipText(mask)},
            {"BINARY", binaryMask(mask), pal::greenDim},
            {"WILDCARD", ipText(~mask)},
            {"NETWORK", ipText(network)},
            {"BROADCAST", ipText(broadcast)},
            {"HOSTS", textf("%s - %s (%lld usable)", ipText(network + 1).c_str(), ipText(broadcast - 1).c_str(), usable)},
            {"RANGE", isPrivate(ip) ? ((ip >> 22) == (0x64400000u >> 22) ? "100.64/10 carrier NAT" : "RFC 1918 private") : "public"},
        };
        cards.push_back(subnet);

        Card gw{"GATEWAY", pal::amber};
        std::vector<float> samples;
        int sent = 0, lost = 0;
        app.gatewayMonitor.read(samples, sent, lost);
        static std::vector<float> gatewaySamples;
        gatewaySamples = samples;
        float low = 1e9f, high = 0, sum = 0;
        for (float s : samples) {
            low = std::min(low, s);
            high = std::max(high, s);
            sum += s;
        }
        const Device* router = findDevice(app, app.gateway);
        gw.rows = {{"ADDRESS", ipText(app.gateway)}};
        if (router) {
            gw.rows.push_back({"DEVICE", router->name + (router->model.empty() ? "" : " | " + router->model)});
            if (router->hasMac) gw.rows.push_back({"MAC", macText(router->mac) + "  " + router->vendor});
        }
        gw.rows.push_back({"LATENCY", samples.empty() ? "measuring..." : textf("now %.1f  avg %.1f  min %.1f  max %.1f ms", samples.back(), sum / samples.size(), low, high)});
        gw.rows.push_back({"LOSS", sent ? textf("%d of %d (%.1f%%)", lost, sent, 100.0 * lost / sent) : "-", lost ? pal::amber : pal::white});
        gw.spark = &gatewaySamples;
        gw.low = 0;
        gw.high = std::max(10.0f, high * 1.2f);
        gw.sparkColor = pal::amber;
        cards.push_back(gw);
    }

    Card dns{"DNS", pal::green};
    for (const std::string& s : app.link.dns) dns.rows.push_back({"SERVER", s});
    if (app.link.dns.empty()) dns.rows.push_back({"SERVER", "-"});
    dns.rows.push_back({"PRIVATE DNS", app.link.privateDnsActive ? (app.link.privateDnsServer.empty() ? "on (automatic)" : app.link.privateDnsServer) : "off"});
    for (const std::string& domain : app.link.domains) dns.rows.push_back({"SEARCH", domain});
    cards.push_back(dns);

    Card pub{"PUBLIC SIDE", pal::magenta};
    PublicInfo info;
    std::string state;
    app.publicLookup.read(info, state);
    if (!state.empty()) pub.rows.push_back({"", state, pal::grey, true});
    if (!info.ip.empty()) {
        pub.rows.push_back({"PUBLIC IP", info.ip});
        if (!info.isp.empty()) pub.rows.push_back({"PROVIDER", info.isp + (info.asn.empty() ? "" : "  AS" + info.asn)});
        if (!info.city.empty() || !info.country.empty()) pub.rows.push_back({"LOCATION", info.city + (info.city.empty() ? "" : ", ") + info.country});
        if (!info.colo.empty()) pub.rows.push_back({"CDN EDGE", "Cloudflare " + info.colo});
    }
    pub.button = "REFRESH";
    cards.push_back(pub);

    Card v6{"IPV6", pal::green};
    for (const Interface& i : listInterfaces()) {
        for (const std::string& a : i.ipv6) v6.rows.push_back({i.name, a});
    }
    if (v6.rows.empty()) v6.rows.push_back({"", "no IPv6 addresses", pal::grey, true});
    cards.push_back(v6);

    Card self{"THIS DEVICE", pal::white};
    self.rows = {
        {"MODEL", app.device.maker + " " + app.device.model},
        {"SYSTEM", app.device.sdk ? textf("Android %s (API %d)", app.device.android.c_str(), app.device.sdk) : app.device.android},
        {"ABI", app.device.abi},
        {"UPTIME", uptimeText()},
    };
    cards.push_back(self);

    float total = 0;
    for (const Card& card : cards) total += drawCard(card, 0, -100000, view.width, {0, 0, 0, 0}) + U(8);
    app.netScroll.content = total;
    app.netScroll.update(view);
    beginClip(view);
    float y = view.y - app.netScroll.offset;
    bool refresh = false;
    for (const Card& card : cards) y += drawCard(card, view.x, y, view.width, view, card.button ? &refresh : nullptr) + U(8);
    endClip();
    if (refresh) app.publicLookup.start();
}

// ---------------------------------------------------------------- SPEED tab

float gaugeFraction(float mbps) { return std::clamp(std::log10(1.0f + std::max(0.0f, mbps)) / std::log10(1001.0f), 0.0f, 1.0f); }

void drawGauge(Vector2 c, float radius, float value, Color color, const char* label, const char* phase) {
    const float start = 135, sweep = 270;
    DrawRing(c, radius * 0.86f, radius, start, start + sweep, 64, alpha(pal::greenDark, 0.8f));
    DrawRing(c, radius * 0.86f, radius, start, start + sweep * gaugeFraction(value), 64, color);
    DrawRing(c, radius * 0.80f, radius * 0.82f, start, start + sweep, 64, alpha(color, 0.3f));
    static const float marks[] = {0, 1, 5, 10, 25, 50, 100, 250, 500, 1000};
    for (float mark : marks) {
        const float a = DEG2RAD * (start + sweep * gaugeFraction(mark));
        const Vector2 dir{std::cos(a), std::sin(a)};
        DrawLineEx({c.x + dir.x * radius * 0.72f, c.y + dir.y * radius * 0.72f}, {c.x + dir.x * radius * 0.79f, c.y + dir.y * radius * 0.79f}, std::max(1.0f, U(1.2f)), alpha(color, 0.8f));
        const std::string text = mark >= 1000 ? "1G" : textf("%.0f", mark);
        const float size = U(8.5f);
        drawText(text.c_str(), c.x + dir.x * radius * 0.62f - textWidth(text.c_str(), size) / 2, c.y + dir.y * radius * 0.62f - size / 2, size, pal::greenDim);
    }
    // Needle.
    const float a = DEG2RAD * (start + sweep * gaugeFraction(value));
    const Vector2 tip{c.x + std::cos(a) * radius * 0.9f, c.y + std::sin(a) * radius * 0.9f};
    DrawLineEx(c, tip, U(3), alpha(color, 0.3f));
    DrawLineEx(c, tip, U(1.5f), pal::white);
    DrawCircleV(c, U(5), color);
    drawTextCenter(label, c.x, c.y + radius * 0.22f, U(30), pal::white);
    drawTextCenter("Mbps", c.x, c.y + radius * 0.22f + U(32), U(10), pal::greenDim);
    drawTextCenter(phase, c.x, c.y + radius * 0.62f, U(11), color);
}

void drawSpeed(App& app, Rectangle area) {
    const float m = U(10);
    const SpeedResult r = app.speed.snapshot();
    const bool running = app.speed.running();
    const bool up = r.phase == SpeedPhase::Upload;
    const Color color = up ? pal::cyan : r.phase == SpeedPhase::Failed ? pal::red : pal::green;
    const float shown = running ? r.liveMbps : r.phase == SpeedPhase::Done ? static_cast<float>(r.downloadMbps) : 0;
    app.needle += (shown - app.needle) * std::min(1.0f, GetFrameTime() * 6);
    const char* phases[] = {"READY", "LOCATING SERVER", "PING", "DOWNLOAD", "UPLOAD", "COMPLETE", "FAILED"};

    const Rectangle view{area.x + m, area.y + U(4), area.width - 2 * m, area.height - U(48)};
    app.speedScroll.update(view);
    beginClip(view);
    float y = view.y - app.speedScroll.offset;
    const float radius = std::min(view.width * 0.42f, U(130));
    const Vector2 center{view.x + view.width / 2, y + radius + U(6)};
    drawGauge(center, radius, app.needle, color, textf(app.needle < 100 ? "%.1f" : "%.0f", app.needle).c_str(), phases[static_cast<int>(r.phase)]);
    if (running) bar({view.x + view.width * 0.2f, center.y + radius * 0.82f, view.width * 0.6f, U(4)}, r.phaseProgress, color);
    y = center.y + radius * 0.92f + U(8);

    // Result tiles.
    auto tile = [&](Rectangle t, const char* name, const std::string& value, const char* unit, Color c) {
        frame(t, c, 0.5f);
        drawText(name, t.x + U(6), t.y + U(5), U(9), pal::greenDim);
        drawText(value.c_str(), t.x + U(6), t.y + U(17), U(16), c);
        drawText(unit, t.x + U(6) + textWidth(value.c_str(), U(16)) + U(3), t.y + U(23), U(9), pal::greenDim);
    };
    const float tw = (view.width - U(18)) / 4, th = U(44);
    auto number = [](double v, const char* f) { return v < 0 ? std::string("--") : textf(f, v); };
    tile({view.x, y, tw, th}, "PING", number(r.idleMs, "%.0f"), "ms", pal::white);
    tile({view.x + tw + U(6), y, tw, th}, "JITTER", number(r.jitterMs, "%.1f"), "ms", pal::white);
    tile({view.x + 2 * (tw + U(6)), y, tw, th}, "DOWN", number(r.downloadMbps, r.downloadMbps >= 100 ? "%.0f" : "%.1f"), "Mbps", pal::green);
    tile({view.x + 3 * (tw + U(6)), y, tw, th}, "UP", number(r.uploadMbps, r.uploadMbps >= 100 ? "%.0f" : "%.1f"), "Mbps", pal::cyan);
    y += th + U(6);
    const double loaded = std::max(r.loadedDownMs, r.loadedUpMs);
    const char* grade = bufferbloatGrade(r.idleMs, loaded);
    tile({view.x, y, tw, th}, "LOADED DN", number(r.loadedDownMs, "%.0f"), "ms", pal::white);
    tile({view.x + tw + U(6), y, tw, th}, "LOADED UP", number(r.loadedUpMs, "%.0f"), "ms", pal::white);
    tile({view.x + 2 * (tw + U(6)), y, tw, th}, "BLOAT", grade, "", grade[0] == 'A' ? pal::green : grade[0] == '-' ? pal::grey : grade[0] <= 'C' ? pal::amber : pal::red);
    tile({view.x + 3 * (tw + U(6)), y, tw, th}, "DATA", bytesText(static_cast<double>(r.bytesUsed)), "", pal::white);
    y += th + U(8);

    // Throughput over time.
    const Rectangle graph{view.x, y, view.width, U(84)};
    frame(graph, pal::green, 0.4f);
    drawText("THROUGHPUT / 250 ms", graph.x + U(6), graph.y + U(4), U(9), pal::greenDim);
    float high = 1;
    for (float v : r.downSamples) high = std::max(high, v);
    for (float v : r.upSamples) high = std::max(high, v);
    const Rectangle plot{graph.x + U(6), graph.y + U(16), graph.width - U(12), graph.height - U(22)};
    sparkline(plot, r.downSamples, 0, high * 1.1f, pal::green);
    sparkline(plot, r.upSamples, 0, high * 1.1f, pal::cyan, false);
    drawTextRight(textf("%.0f Mbps", high * 1.1f).c_str(), graph.x + graph.width - U(6), graph.y + U(4), U(9), pal::greenDim);
    y += graph.height + U(8);

    // Server and provider.
    std::vector<std::string> lines;
    if (!r.error.empty()) lines.push_back("ERROR: " + r.error);
    if (!r.colo.empty() || !r.ip.empty()) lines.push_back(textf("server %s  edge %s", r.server.c_str(), r.colo.c_str()));
    if (!r.ip.empty()) lines.push_back("you " + r.ip + (r.isp.empty() ? "" : "  " + r.isp) + (r.asn.empty() ? "" : " AS" + r.asn));
    if (r.peakDownload > 0) lines.push_back(textf("peak down %.1f Mbps, peak up %.1f Mbps, %d streams, %d%% ping loss", r.peakDownload, r.peakUpload, r.streams, std::max(0, r.lossPercent)));
    lines.push_back("Cloudflare speed endpoints: TCP handshakes for ping, 4 HTTPS streams for 10 s each way");
    for (const std::string& line : lines) {
        y += drawWrapped(line, view.x, y, U(9.5f), line.rfind("ERROR", 0) == 0 ? pal::red : pal::greenDim, view.width) + U(2);
    }
    app.speedScroll.content = y + app.speedScroll.offset - view.y + U(8);
    endClip();

    const Rectangle run{area.x + m, area.y + area.height - U(40), area.width - 2 * m, U(36)};
    if (running) {
        if (button(run, "[ ABORT TEST ]", pal::red)) app.speed.stop();
    } else if (button(run, r.phase == SpeedPhase::Done ? "[ RUN AGAIN ]" : "[ RUN SPEED TEST ]", pal::green)) {
        app.speed.start();
        glitch(0.5f);
        sfx(Sfx::Glitch);
    }
}

// ---------------------------------------------------------------- PORTS tab

Color portColor(PortState s) {
    switch (s) {
        case PortState::Open: return pal::green;
        case PortState::Closed: return alpha(pal::greenDim, 0.30f);
        case PortState::Filtered: return alpha(pal::red, 0.40f);
        case PortState::Testing: return pal::amber;
        default: return alpha(pal::greenDark, 0.35f);
    }
}

void drawPorts(App& app, Rectangle area) {
    const float m = U(10);
    const bool running = app.portScanner.running();
    // Targets: every device found, or the gateway before any scan.
    std::vector<Ip4> targets;
    for (const Device& d : app.devices) {
        if (d.firstSeen != 0) targets.push_back(d.ip);
    }
    if (targets.empty() && app.gateway) targets.push_back(app.gateway);
    if (app.portTarget == 0 || std::find(targets.begin(), targets.end(), app.portTarget) == targets.end()) app.portTarget = targets.empty() ? 0 : targets.front();

    float y = area.y + U(4);
    const float arrow = U(40);
    const Rectangle selector{area.x + m + arrow + U(6), y, area.width - 2 * m - 2 * (arrow + U(6)), U(40)};
    auto step = [&](int direction) {
        if (targets.empty()) return;
        const auto at = std::find(targets.begin(), targets.end(), app.portTarget);
        long index = (at - targets.begin() + direction + static_cast<long>(targets.size())) % static_cast<long>(targets.size());
        app.portTarget = targets[static_cast<size_t>(index)];
    };
    if (button({area.x + m, y, arrow, U(40)}, "<", pal::green, false, !running)) step(-1);
    if (button({area.x + area.width - m - arrow, y, arrow, U(40)}, ">", pal::green, false, !running)) step(1);
    frame(selector, pal::amber);
    const Device* target = findDevice(app, app.portTarget);
    drawTextCenter(app.portTarget ? ipText(app.portTarget).c_str() : "no target: scan first", selector.x + selector.width / 2, selector.y + U(5), U(13), pal::white);
    drawTextCenter(target ? (std::string("[") + typeTag(target->type) + "] " + target->name).c_str() : (app.portTarget == app.gateway ? "gateway" : ""),
                   selector.x + selector.width / 2, selector.y + U(23), U(9.5f), target ? typeColor(target->type) : pal::greenDim);
    y += U(46);

    const std::string topLabel = textf("TOP %zu", topPorts().size());
    const char* modes[] = {topLabel.c_str(), "1-1024", "ALL 65535"};
    const float mw = (area.width - 2 * m - U(12)) / 3;
    for (int i = 0; i < 3; i++) {
        if (button({area.x + m + i * (mw + U(6)), y, mw, U(28)}, modes[i], pal::cyan, static_cast<int>(app.portMode) == i, !running)) app.portMode = static_cast<PortMode>(i);
    }
    y += U(34);
    const Rectangle go{area.x + m, y, area.width - 2 * m, U(36)};
    if (running) {
        if (button(go, "[ ABORT ]", pal::red)) app.portScanner.stop();
    } else if (button(go, "[ SCAN PORTS ]", pal::amber, false, app.portTarget != 0)) {
        app.portScanner.start(app.portTarget, app.portMode);
        glitch(0.4f);
        sfx(Sfx::Glitch);
    }
    y += U(42);

    // Stats line.
    const int total = static_cast<int>(app.portOrder.size());
    const double elapsed = app.portStarted > 0 ? (running ? nowSeconds() : app.portFinished) - app.portStarted : 0;
    const std::string line = total ? textf("%s  %d/%d  open %zu  closed %d  filtered %d  %.0f p/s  %.1f s", ipText(app.portScanned).c_str(), app.portsDone, total,
                                            app.openPorts.size(), app.portsClosed, app.portsFiltered, elapsed > 0 ? app.portsDone / elapsed : 0.0, elapsed)
                                     : "connect() scan: open = handshake, closed = RST, filtered = silence";
    drawTextFit(line, area.x + m, y, U(9.5f), pal::greenDim, area.width - 2 * m);
    y += U(16);
    if (total) bar({area.x + m, y, area.width - 2 * m, U(5)}, static_cast<float>(app.portsDone) / total, pal::amber);
    y += U(11);

    // Port map: one cell per port (TOP / 1-1024) or one pixel per port (all 65535, a 256 x 256 texture).
    const float mapSize = std::min(area.width - 2 * m, area.height * 0.34f);
    const Rectangle map{area.x + (area.width - mapSize) / 2, y, mapSize, mapSize};
    frame({map.x - U(3), map.y - U(3), map.width + U(6), map.height + U(6)}, pal::green, 0.6f);
    if (total > 0 && total <= 1024 && !app.portStates.empty()) {
        const int columns = total <= 256 ? 16 : 32;
        const int rows = (total + columns - 1) / columns;
        const float cw = map.width / columns, ch = map.height / std::max(rows, columns / 2);
        for (int i = 0; i < total; i++) {
            const PortState s = app.portStates[static_cast<size_t>(app.portOrder[static_cast<size_t>(i)])];
            Rectangle cell{map.x + (i % columns) * cw, map.y + (i / columns) * ch, cw - std::max(1.0f, U(0.8f)), ch - std::max(1.0f, U(0.8f))};
            DrawRectangleRec(cell, portColor(s));
            if (s == PortState::Open) DrawRectangleLinesEx({cell.x - U(1), cell.y - U(1), cell.width + U(2), cell.height + U(2)}, 1, pal::white);
        }
    } else if (total > 1024 && !app.portStates.empty()) {
        if (app.portMap.id == 0) {
            app.portImage = GenImageColor(256, 256, BLANK);
            app.portMap = LoadTextureFromImage(app.portImage);
        }
        auto* pixels = static_cast<Color*>(app.portImage.data);
        for (int p = 0; p < 65536; p++) pixels[p] = p == 0 ? BLANK : portColor(app.portStates[static_cast<size_t>(p)]);
        UpdateTexture(app.portMap, app.portImage.data);
        DrawTexturePro(app.portMap, {0, 0, 256, 256}, map, {0, 0}, 0, WHITE);
        for (const OpenPort& p : app.openPorts) {  // open ports are single pixels: mark and label them
            const float px = map.x + (p.port % 256 + 0.5f) * map.width / 256, py = map.y + (p.port / 256 + 0.5f) * map.height / 256;
            DrawCircleLinesV({px, py}, U(4), pal::white);
            DrawLineV({px + U(3), py + U(3)}, {px + U(9), py + U(9)}, pal::white);
            if (app.openPorts.size() <= 16) drawText(textf("%d", p.port).c_str(), px + U(10), py + U(6), U(8.5f), pal::white);
        }
    } else {
        drawTextCenter("PORT MAP", map.x + map.width / 2, map.y + map.height / 2 - U(6), U(11), pal::greenDim);
    }
    y += mapSize + U(10);

    // Open ports.
    const Rectangle list{area.x + m, y, area.width - 2 * m, area.y + area.height - y - U(4)};
    frame(list, pal::green, 0.35f);
    sectionTitle(textf("OPEN [%zu]", app.openPorts.size()).c_str(), list.x + U(8), list.y + U(6), list.width - U(16), pal::green);
    const Rectangle rows{list.x, list.y + U(22), list.width, list.height - U(24)};
    const float rowH = U(30);
    app.portScroll.content = static_cast<float>(app.openPorts.size()) * rowH;
    app.portScroll.update(rows);
    beginClip(rows);
    float ry = rows.y - app.portScroll.offset;
    for (const OpenPort& p : app.openPorts) {
        if (ry + rowH >= rows.y && ry <= rows.y + rows.height) {
            drawText(textf("%5d/tcp", p.port).c_str(), rows.x + U(8), ry + U(2), U(11), pal::green);
            drawText(p.service.empty() ? "?" : p.service.c_str(), rows.x + U(86), ry + U(2), U(11), pal::white);
            drawTextRight(textf("%.1f ms", p.ms).c_str(), rows.x + rows.width - U(8), ry + U(2), U(10), pal::greenDim);
            drawTextFit(p.banner.empty() ? (running ? "..." : "-") : p.banner, rows.x + U(8), ry + U(16), U(9), pal::cyan, rows.width - U(16));
        }
        ry += rowH;
    }
    endClip();
}

// ---------------------------------------------------------------- NERD tab

void drawNerd(App& app, Rectangle area) {
    const float m = U(10);
    const Rectangle view{area.x + m, area.y + U(4), area.width - 2 * m, area.height - U(8)};
    std::vector<Card> cards;

    Card traffic{"LIVE TRAFFIC (whole phone)", pal::green};
    const float rx = app.rxRate.empty() ? 0 : app.rxRate.back(), tx = app.txRate.empty() ? 0 : app.txRate.back();
    float high = 1024;
    for (float v : app.rxRate) high = std::max(high, v);
    for (float v : app.txRate) high = std::max(high, v);
    traffic.rows = {
        {"RX NOW", rateText(rx), pal::green},
        {"TX NOW", rateText(tx), pal::cyan},
        {"SINCE BOOT", app.traffic.known ? "rx " + bytesText(static_cast<double>(app.traffic.totalRx)) + "  tx " + bytesText(static_cast<double>(app.traffic.totalTx)) : "-"},
    };
    if (app.traffic.appRx >= 0) traffic.rows.push_back({"THIS APP", "rx " + bytesText(static_cast<double>(app.traffic.appRx)) + "  tx " + bytesText(static_cast<double>(app.traffic.appTx))});
    traffic.spark = &app.rxRate;
    traffic.spark2 = &app.txRate;
    traffic.low = 0;
    traffic.high = high * 1.1f;
    cards.push_back(traffic);

    const ScanStats& st = app.stats;
    const double duration = st.started > 0 ? (app.scanner.running() ? nowSeconds() : st.finished) - st.started : 0;
    Card telemetry{"SCAN TELEMETRY", pal::amber};
    telemetry.rows = {
        {"ICMP", textf("%lld sent, %lld replies (%.0f%%)", st.icmpSent, st.icmpReplies, st.icmpSent ? 100.0 * st.icmpReplies / st.icmpSent : 0.0)},
        {"TCP", textf("%lld probes, %lld answered", st.tcpProbes, st.tcpAnswers)},
        {"UDP", textf("%lld sent, %lld replies", st.udpSent, st.udpReplies)},
        {"NAME REPLIES", textf("mDNS %d  SSDP %d  NBNS %d  DNS %d", st.mdnsAnswers, st.ssdpAnswers, st.netbiosAnswers, st.dnsAnswers)},
        {"ARP", st.arpSource.empty() ? "-" : textf("%d entries via %s", st.arpEntries, st.arpSource.c_str())},
        {"DURATION", duration > 0 ? textf("%.2f s, %.1f addresses/s", duration, st.targets / std::max(0.001, duration)) : "-"},
        {"SUBNET", st.network ? textf("%s/%d, %d addresses", ipText(st.network).c_str(), prefixLength(st.mask), st.targets) : "-"},
    };
    cards.push_back(telemetry);

    // Types, vendors, latency, TTL families.
    int typeCounts[static_cast<int>(DeviceType::Count)] = {0};
    std::map<std::string, int> vendors;
    int buckets[8] = {0};
    static const char* const bucketNames[] = {"< 2 ms", "2-5 ms", "5-10 ms", "10-20 ms", "20-50 ms", "50-100 ms", "100-200 ms", "> 200 ms"};
    static const float limits[] = {2, 5, 10, 20, 50, 100, 200, 1e9f};
    int ttl64 = 0, ttl128 = 0, ttl255 = 0, ttlNone = 0, randomMacs = 0, withMac = 0, alive = 0;
    for (const Device& d : app.devices) {
        if (d.firstSeen == 0) continue;
        alive++;
        typeCounts[static_cast<int>(d.type)]++;
        vendors[d.vendor.empty() ? (d.randomMac ? "(private MAC)" : "(unknown)") : d.vendor]++;
        if (d.rttBest >= 0 && !d.self) {
            int b = 0;
            while (d.rttBest >= limits[b]) b++;
            buckets[b]++;
        }
        if (d.ttl == 0) ttlNone++;
        else if (d.ttl <= 64) ttl64++;
        else if (d.ttl <= 128) ttl128++;
        else ttl255++;
        randomMacs += d.randomMac;
        withMac += d.hasMac;
    }
    const float denominator = static_cast<float>(std::max(1, alive));
    Card types{"DEVICE TYPES", pal::magenta};
    types.barColor = pal::magenta;
    for (int t = 0; t < static_cast<int>(DeviceType::Count); t++) {
        if (typeCounts[t] == 0) continue;
        types.bars.emplace_back(typeName(static_cast<DeviceType>(t)), typeCounts[t] / denominator);
        types.barValues.push_back(textf("%d", typeCounts[t]));
    }
    if (types.bars.empty()) types.rows.push_back({"", "run a scan first", pal::grey, true});
    cards.push_back(types);

    Card vendorCard{"VENDORS (MAC OUI)", pal::cyan};
    vendorCard.barColor = pal::cyan;
    std::vector<std::pair<int, std::string>> sorted;
    for (const auto& v : vendors) sorted.emplace_back(v.second, v.first);
    std::sort(sorted.rbegin(), sorted.rend());
    for (size_t i = 0; i < sorted.size() && i < 8; i++) {
        vendorCard.bars.emplace_back(sorted[i].second, sorted[i].first / denominator);
        vendorCard.barValues.push_back(textf("%d", sorted[i].first));
    }
    vendorCard.rows.push_back({"MAC SEEN", textf("%d of %d devices, %d randomized", withMac, alive, randomMacs)});
    vendorCard.rows.push_back({"OUI DB", textf("%d prefixes, %d vendors", ouiCount(), ouiVendorCount())});
    cards.push_back(vendorCard);

    Card latency{"LATENCY HISTOGRAM", pal::green};
    int maxBucket = 1;
    for (int b : buckets) maxBucket = std::max(maxBucket, b);
    for (int b = 0; b < 8; b++) {
        latency.bars.emplace_back(bucketNames[b], static_cast<float>(buckets[b]) / maxBucket);
        latency.barValues.push_back(textf("%d", buckets[b]));
    }
    cards.push_back(latency);

    Card ttl{"TTL FAMILIES (OS hint)", pal::amber};
    ttl.barColor = pal::amber;
    ttl.bars = {{"64 Unix/Android/iOS", ttl64 / denominator}, {"128 Windows", ttl128 / denominator}, {"255 network/RTOS", ttl255 / denominator}, {"no ICMP reply", ttlNone / denominator}};
    ttl.barValues = {textf("%d", ttl64), textf("%d", ttl128), textf("%d", ttl255), textf("%d", ttlNone)};
    cards.push_back(ttl);

    Card render{"RENDERER", pal::white};
    render.rows = {
        {"FPS", textf("%d (%.1f ms/frame)", GetFPS(), GetFrameTime() * 1000)},
        {"SCREEN", textf("%.0f x %.0f px, 1 unit = %.2f px", ui.width, ui.height, ui.unit)},
        {"CRT SHADER", ui.fx ? "on: scanlines, glow, fringes, grain" : "off"},
        {"FONT", ui.fontName},
        {"RAYLIB", RAYLIB_VERSION},
    };
    cards.push_back(render);

    float total = 0;
    for (const Card& card : cards) total += drawCard(card, 0, -100000, view.width, {0, 0, 0, 0}) + U(8);
    app.nerdScroll.content = total;
    app.nerdScroll.update(view);
    beginClip(view);
    float y = view.y - app.nerdScroll.offset;
    for (const Card& card : cards) y += drawCard(card, view.x, y, view.width, view) + U(8);
    endClip();
}

// ---------------------------------------------------------------- LOG tab

void drawLog(App& app, Rectangle area) {
    const float m = U(10);
    const float bw = (area.width - 2 * m - U(12)) / 3;
    const float by = area.y + area.height - U(38);
    const Rectangle view{area.x + m, area.y + U(4), area.width - 2 * m, by - area.y - U(10)};
    frame(view, pal::green, 0.5f);
    const float lineH = U(13), size = U(9.5f);
    const Rectangle text{view.x + U(6), view.y + U(4), view.width - U(12), view.height - U(8)};
    app.logScroll.content = static_cast<float>(app.log.size()) * lineH;
    if (app.logScroll.content > 0 && app.logScroll.offset == 0 && !ui.dragging && app.log.size() * lineH > text.height && app.logScroll.velocity == 0 && !app.logScroll.follow) {
        app.logScroll.follow = true;  // start at the newest line
    }
    app.logScroll.update(text);
    beginClip(text);
    const size_t first = static_cast<size_t>(std::max(0.0f, app.logScroll.offset / lineH));
    for (size_t i = first; i < app.log.size(); i++) {
        const float y = text.y + static_cast<float>(i) * lineH - app.logScroll.offset;
        if (y > text.y + text.height) break;
        const LogLine& line = app.log[i];
        const Color c = line.level == LogLevel::Good ? pal::green : line.level == LogLevel::Warn ? pal::amber : line.level == LogLevel::Bad ? pal::red
                        : line.level == LogLevel::Data ? pal::cyan : pal::greenDim;
        drawText(textf("%8.3f", line.time).c_str(), text.x, y, size, alpha(pal::greenDim, 0.7f));
        drawTextFit(line.text, text.x + U(58), y, size, c, text.width - U(58));
    }
    endClip();
    if (button({area.x + m, by, bw, U(34)}, "CLEAR", pal::red)) {
        logClear();
        app.log.clear();
        app.logScroll = Scroll{};
    }
    if (button({area.x + m + bw + U(6), by, bw, U(34)}, "COPY", pal::cyan)) {
#if defined(__ANDROID__)
        platform::copyText(logText());
#else
        SetClipboardText(logText().c_str());
#endif
        say(app, "Log copied to the clipboard");
    }
    if (button({area.x + m + 2 * (bw + U(6)), by, bw, U(34)}, "FOLLOW", pal::green, app.logScroll.follow)) app.logScroll.follow = !app.logScroll.follow;
}

// ---------------------------------------------------------------- boot screen

void prepareBoot(App& app) {
    const DeviceDetails& d = app.device;
    app.bootLines = {
        "NETSPECTER // LAN RECON TERMINAL v1.0",
        "built on-device with NativeForge + raylib " RAYLIB_VERSION,
        "",
        "[ OK ] CRT post-processing shader",
        "[ OK ] audio synth: 24 voices @ 44.1 kHz",
        "[ OK ] font: " + ui.fontName,
        textf("[ OK ] OUI database: %d prefixes, %d vendors", ouiCount(), ouiVendorCount()),
        "[ OK ] host: " + d.maker + " " + d.model + (d.sdk ? textf(" / Android %s (API %d)", d.android.c_str(), d.sdk) : ""),
        app.hasLan ? textf("[ OK ] iface %s %s/%d", app.lan.name.c_str(), ipText(app.lan.ip).c_str(), prefixLength(app.lan.mask)) : "[WARN] no Wi-Fi/Ethernet LAN found",
        app.hasLan ? "[ OK ] gateway " + ipText(app.gateway) + (app.link.dns.empty() ? "" : "  dns " + app.link.dns.front()) : "[WARN] speed test still works on mobile data",
        "",
        "> ACCESS GRANTED",
    };
    app.bootStarted = ui.time;
    sfx(Sfx::Boot);
}

void drawBoot(App& app) {
    const float m = U(14), size = U(11.5f), lineH = U(17);
    const float elapsed = static_cast<float>(ui.time - app.bootStarted);
    size_t budget = static_cast<size_t>(elapsed * 260);  // characters typed so far
    size_t typed = 0;
    float y = ui.height * 0.22f;
    drawRain({0, 0, ui.width, ui.height}, 0.18f);
    for (const std::string& line : app.bootLines) {
        if (budget == 0) break;
        const size_t n = std::min(line.size(), budget);
        budget -= n;
        typed += n;
        const std::string shown = line.substr(0, n);
        const Color c = line.rfind("[WARN]", 0) == 0 ? pal::amber : line.rfind(">", 0) == 0 ? pal::white : line.rfind("[ OK ]", 0) == 0 ? pal::green : pal::greenDim;
        if (line.rfind(">", 0) == 0) drawGlow(shown.c_str(), m, y, U(18), c);
        else drawText(shown.c_str(), m, y, size, c);
        y += line.rfind(">", 0) == 0 ? U(26) : lineH;
        if (budget == 0 && std::fmod(ui.time, 0.5f) < 0.25f) DrawRectangleRec({m + textWidth(shown.c_str(), size), y - lineH, U(7), size}, pal::green);
    }
    if (typed > app.bootTyped + 6) {
        sfx(Sfx::Type);
        app.bootTyped = typed;
    }
    size_t total = 0;
    for (const std::string& line : app.bootLines) total += line.size();
    const bool finished = typed >= total && elapsed > total / 260.0f + 0.7f;
    drawTextCenter("tap to skip", ui.width / 2, ui.height - U(40), U(9), pal::greenDim);
    if (finished || (ui.released && elapsed > 0.2f)) {
        app.booting = false;
        glitch(0.9f);
        sfx(Sfx::Glitch);
        if (app.hasLan) startScan(app);  // like the real tools: scan as soon as it opens
    }
}

}  // namespace

int main() {
    InitWindow(0, 0, "@PROJECT_NAME@");  // 0 x 0: the whole screen
    SetTargetFPS(60);
    platform::init();
    soundInit();
    uiInit();

    static App app;  // static: threads in it outlive nothing but main
    app.device = platform::device();
    refreshNetwork(app);
    logLine(LogLevel::Info, "NetSpecter started on %s %s", app.device.maker.c_str(), app.device.model.c_str());
    prepareBoot(app);

    while (!WindowShouldClose()) {
        uiLayout();
        uiInput();
        update(app);
        beginFrame();
        if (app.booting) {
            drawBoot(app);
        } else {
            const float top = U(8);
            drawHeader(app, top);
            const float tabsH = U(38);
            const Rectangle content{0, top + U(46), ui.width, ui.height - top - U(46) - tabsH - U(10)};
            switch (app.tab) {
                case kScan: drawScan(app, content); break;
                case kNet: drawNet(app, content); break;
                case kSpeed: drawSpeed(app, content); break;
                case kPorts: drawPorts(app, content); break;
                case kNerd: drawNerd(app, content); break;
                default: drawLog(app, content); break;
            }
            drawTabs(app, ui.height - tabsH - U(6), tabsH);
        }
        endFrame();
    }

    app.scanner.stop();
    app.portScanner.stop();
    app.speed.stop();
    app.gatewayMonitor.stop();
    if (app.portMap.id != 0) {
        UnloadTexture(app.portMap);
        UnloadImage(app.portImage);
    }
    soundQuit();
    uiQuit();
    CloseWindow();
    platform::threadExit();
    return 0;
}
