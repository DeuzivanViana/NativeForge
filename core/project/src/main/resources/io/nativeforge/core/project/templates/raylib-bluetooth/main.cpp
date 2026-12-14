// Halo: a Bluetooth inspector written with raylib.
//
//   DEVICES  every BLE and Classic device in range: smoothed RSSI, trend, estimated distance,
//            address type, vendor and what the advertisement says it is. Filters and sorting.
//   RADAR    the same devices by estimated distance. Bluetooth gives no direction: the angle
//            only keeps each device in its own place.
//   ADAPTER  what this phone's controller supports (2M and Coded PHY, extended advertising,
//            LE Audio...), scan settings, live statistics, paired devices, CSV export.
//   Tap a device for its page: RSSI chart and statistics, advertising interval, PHYs, decoded
//   payloads (iBeacon, Eddystone, Apple Continuity, Microsoft Swift Pair, Fast Pair, Ruuvi,
//   BTHome, trackers...), the raw AD structures, and a GATT inspection on demand.
//
// Scanning only listens; nothing is sent to other devices except by the GATT inspection you
// start yourself, which only reads. DEMO simulates devices where there is no Bluetooth.
//
// Android's Bluetooth APIs report to Java callbacks, so the NativeForge host provides a small
// helper (BluetoothScanner) that platform.cpp drives through JNI. Parsing and statistics are
// plain C++ (adv.cpp, devices.cpp) and also run on a computer, in demo mode.
#include "app.h"

#include <algorithm>
#include <cmath>

using namespace halo;

// ---------------------------------------------------------------- shared formatting

std::string agoText(double seconds) {
    if (seconds < 1.5) return "now";
    if (seconds < 60) return format("%.0f s ago", seconds);
    if (seconds < 3600) return format("%.0f min ago", seconds / 60);
    return format("%.1f h ago", seconds / 3600);
}

std::string distanceText(float metres) {
    if (metres < 0) return "--";
    if (metres < 1) return format("%.1f m", metres);
    if (metres < 10) return format("%.1f m", metres);
    return format("%.0f m", metres);
}

std::string phyName(int phy) {
    switch (phy) {
        case 1: return "LE 1M";
        case 2: return "LE 2M";
        case 3: return "LE Coded";
        case 0: return "none";
        default: return format("%d", phy);
    }
}

const Device* findDevice(const App& app, const std::string& address) {
    for (const Device& d : app.devices) {
        if (d.address == address) return &d;
    }
    return nullptr;
}

void showToast(App& app, const std::string& text) {
    app.toast = text;
    app.toastUntil = now() + 2.2;
}

std::string deviceReport(const Device& d) {
    std::string out = format("%s\n%s (%s)\n", d.title().c_str(), d.address.c_str(), addressKindName(d.kind));
    if (d.vendor) out += format("Vendor (OUI): %s\n", d.vendor);
    out += format("RSSI %.0f dBm, avg %.1f, min %.0f, max %.0f, sd %.1f, %llu packets\n", d.rssi, d.meanRssi(), d.minRssi,
                  d.maxRssi, d.deviation(), static_cast<unsigned long long>(d.packets));
    if (d.intervalMs() > 0) out += format("Advertising interval ~%.0f ms\n", d.intervalMs());
    if (d.distance() > 0) out += format("Distance ~%s (reference %d dBm at 1 m)\n", distanceText(d.distance()).c_str(), d.referencePower());
    for (const Finding& f : d.findings) {
        out += f.title + "\n";
        for (const Fact& fact : f.facts) out += "  " + fact.label + ": " + fact.value + "\n";
    }
    for (const AdStructure& ad : d.advert.structures) {
        const char* name = adTypeName(ad.type);
        out += format("AD 0x%02X %s: %s\n", ad.type, name ? name : "?", hex(ad.data, true).c_str());
    }
    if (d.classOfDevice) out += format("Class of Device 0x%06X: %s, %s\n", d.classOfDevice, majorClassName(d.classOfDevice).c_str(),
                                       minorClassName(d.classOfDevice).c_str());
    return out;
}

std::string devicesCsv(const App& app) {
    std::string out = "address,address_type,name,kind,brand,vendor,transport,rssi,rssi_avg,rssi_min,rssi_max,packets,interval_ms,distance_m,tags\n";
    auto quoted = [](std::string s) {
        for (char& c : s) {
            if (c == '"') c = '\'';
        }
        return "\"" + s + "\"";
    };
    for (const Device& d : app.devices) {
        std::string tags;
        for (const std::string& t : tagNames(d.analysis.tags)) tags += (tags.empty() ? "" : " ") + t;
        out += format("%s,%s,", d.address.c_str(), addressKindShort(d.kind)) + quoted(d.name) + "," + quoted(d.analysis.kind) + "," +
               quoted(d.analysis.brand) + "," + quoted(d.vendor ? d.vendor : "") +
               format(",%s,%.0f,%.1f,%.0f,%.0f,%llu,%.0f,%.2f,", d.transports == 3 ? "dual" : d.transports == kClassic ? "classic" : "le",
                      d.rssi, d.meanRssi(), d.minRssi, d.maxRssi, static_cast<unsigned long long>(d.packets), d.intervalMs(), d.distance()) +
               tags + "\n";
    }
    return out;
}

namespace {

// ---------------------------------------------------------------- model

void refresh(App& app) {
    const double t = now();
    if (t - app.lastSnapshot < 0.1) return;  // ten copies a second are plenty for the eye
    app.lastSnapshot = t;
    app.registry.forget(kForgetSeconds[app.forget]);
    app.version = app.registry.snapshot(app.version, app.devices, app.stats);

    app.view.clear();
    for (int i = 0; i < static_cast<int>(app.devices.size()); i++) {
        const Device& d = app.devices[i];
        bool keep = true;
        switch (app.filter) {
            case kLeOnly: keep = d.transports & kLe; break;
            case kClassicOnly: keep = d.transports & kClassic; break;
            case kNamed: keep = !d.name.empty(); break;
            case kBeacons: keep = d.analysis.tags & kTagBeacon; break;
            case kTrackers: keep = d.isTracker(); break;
            default: break;
        }
        if (keep) app.view.push_back(i);
    }
    std::stable_sort(app.view.begin(), app.view.end(), [&](int a, int b) {
        const Device &x = app.devices[a], &y = app.devices[b];
        switch (app.sort) {
            case kByRecent: return x.firstSeen > y.firstSeen;
            case kByName: return x.title() < y.title();
            default: {
                // Devices gone quiet sink, so the list does not jump around with every packet.
                const bool xStale = t - x.lastSeen > 10, yStale = t - y.lastSeen > 10;
                if (xStale != yStale) return yStale;
                return x.smooth > y.smooth;
            }
        }
    });
    if (t - app.adapterAt > 2) {
        app.adapterAt = t;
        app.adapter = platform::adapter();
    }
    platform::setScan(app.scanning, app.le, app.classic, app.lowLatency);
    // Ask once at start, like other scanners; the banner's Allow button asks again.
    static bool asked = false;
    if (!asked && platform::status() == Radio::NoPermission) {
        asked = true;
        platform::requestPermissions();
    }

    const std::string text = platform::inspection();
    if (text != app.gattText) {
        app.gattText = text;
        app.gatt = parseGattReport(text);
    }
}

// ---------------------------------------------------------------- chrome

void drawHeader(App& app, Rectangle area) {
    const float x = U(18);
    drawText("Halo", x, area.y + U(10), U(24), pal::text, Face::Bold);
    const Radio radio = platform::status();
    const bool live = app.scanning && (radio == Radio::Ready || radio == Radio::Demo);
    std::string sub = radio == Radio::Demo ? "Bluetooth inspector · demo" : "Bluetooth inspector";
    drawText(sub, x, area.y + U(38), U(10.5f), pal::dim);

    // Scan / pause, with a breathing dot while scanning.
    const std::string label = app.scanning ? "Scanning" : "Paused";
    const float w = textWidth(label, U(12), Face::Bold) + U(36);
    const Rectangle button{area.x + area.width - w - U(16), area.y + U(14), w, U(32)};
    roundRect(button, button.height / 2, live ? alpha(pal::accent, 0.16f) : pal::raised);
    roundRectLines(button, button.height / 2, std::max(1.0f, U(0.6f)), live ? alpha(pal::accent, 0.6f) : pal::line);
    const Vector2 dot{button.x + U(15), button.y + button.height / 2};
    if (live) {
        const float pulse = std::fmod(ui.time, 1.6f) / 1.6f;
        DrawCircleV(dot, U(4) + U(7) * pulse, alpha(pal::accent, 0.35f * (1 - pulse)));
    }
    DrawCircleV(dot, U(4), live ? pal::accent : pal::faint);
    drawText(label, button.x + U(25), button.y + (button.height - U(12)) / 2 - U(0.5f), U(12), live ? pal::text : pal::dim, Face::Bold);
    if (tapped(button)) app.scanning = !app.scanning;
}

// What blocks scanning, with the button that fixes it.
float drawBanner(Rectangle area) {
    const Radio radio = platform::status();
    if (radio == Radio::Ready || radio == Radio::Demo) return 0;
    const Rectangle box{area.x + U(14), area.y, area.width - U(28), U(92)};
    card(box);
    roundRect({box.x, box.y, U(4), box.height}, U(2), pal::amber);
    drawText(platform::statusText(radio), box.x + U(16), box.y + U(12), U(13), pal::text, Face::Bold);
    const char* help = radio == Radio::NoPermission ? "Scanning needs the Nearby devices / Location permission."
                     : radio == Radio::Off ? "Turn Bluetooth on to see devices around you."
                     : radio == Radio::LocationOff ? "Android only delivers Bluetooth scan results with Location on."
                     : "Simulated devices still show everything Halo can decode.";
    drawTextFit(help, box.x + U(16), box.y + U(31), U(10.5f), pal::dim, box.width - U(28));
    const float by = box.y + box.height - U(40), bw = (box.width - U(44)) / 2;
    const Rectangle fix{box.x + U(16), by, bw, U(30)}, demoButton{box.x + U(28) + bw, by, bw, U(30)};
    switch (radio) {
        case Radio::NoPermission:
            if (button(fix, "Allow", true)) platform::requestPermissions();
            if (button(demoButton, "App settings")) platform::openSettings(2);
            break;
        case Radio::Off:
            if (button(fix, "Turn on", true)) platform::openSettings(0);
            if (button(demoButton, "Demo")) platform::setDemo(true);
            break;
        case Radio::LocationOff:
            if (button(fix, "Location settings", true)) platform::openSettings(1);
            if (button(demoButton, "Demo")) platform::setDemo(true);
            break;
        default:
            if (button(fix, "Use demo", true)) platform::setDemo(true);
            break;
    }
    return box.height + U(10);
}

void drawTabIcon(Tab tab, Vector2 c, Color color) {
    const float t = std::max(1.5f, U(1.6f));
    if (tab == kDevices) {
        for (int i = -1; i <= 1; i++) {
            DrawCircleV({c.x - U(7), c.y + i * U(5.5f)}, U(1.4f), color);
            DrawLineEx({c.x - U(3.5f), c.y + i * U(5.5f)}, {c.x + U(8), c.y + i * U(5.5f)}, t, color);
        }
    } else if (tab == kRadar) {
        DrawRing(c, U(8.5f) - t, U(8.5f), 0, 360, 32, color);
        DrawRing(c, U(4.5f) - t, U(4.5f), 0, 360, 24, color);
        DrawCircleV({c.x + U(3), c.y - U(5)}, U(1.8f), color);
    } else {
        roundRectLines({c.x - U(7), c.y - U(7), U(14), U(14)}, U(3), t, color);
        for (int i = -1; i <= 1; i += 2) {
            DrawLineEx({c.x + i * U(3), c.y - U(10)}, {c.x + i * U(3), c.y - U(7)}, t, color);
            DrawLineEx({c.x + i * U(3), c.y + U(7)}, {c.x + i * U(3), c.y + U(10)}, t, color);
        }
        DrawRectangleV({c.x - U(2.5f), c.y - U(2.5f)}, {U(5), U(5)}, color);
    }
}

void drawNav(App& app, Rectangle area) {
    DrawRectangleRec(area, pal::surface);
    DrawLineEx({area.x, area.y}, {area.x + area.width, area.y}, std::max(1.0f, U(0.6f)), pal::line);
    static const char* const names[] = {"Devices", "Radar", "Adapter"};
    const float w = area.width / static_cast<float>(kTabCount);
    for (int i = 0; i < kTabCount; i++) {
        const Rectangle r{area.x + w * i, area.y, w, area.height};
        const bool active = app.tab == i && !app.detailOpen;
        const Color color = active ? pal::accent : pal::dim;
        if (active) roundRect({r.x + w / 2 - U(28), r.y + U(7), U(56), U(26)}, U(13), alpha(pal::accent, 0.15f));
        drawTabIcon(static_cast<Tab>(i), {r.x + w / 2, r.y + U(20)}, color);
        drawTextCenter(names[i], r.x + w / 2, r.y + U(38), U(10.5f), color, active ? Face::Bold : Face::Sans);
        if (tapped(r)) {
            app.tab = static_cast<Tab>(i);
            app.detailOpen = false;
        }
    }
}

void drawToast(App& app) {
    if (now() > app.toastUntil || app.toast.empty()) return;
    const float w = textWidth(app.toast, U(12)) + U(32);
    const Rectangle r{(ui.width - w) / 2, ui.height - U(124), w, U(36)};
    roundRect(r, U(18), mix(pal::raised, pal::text, 0.1f));
    drawTextCenter(app.toast, ui.width / 2, r.y + U(11), U(12), pal::text);
}

}  // namespace

int main() {
    SetConfigFlags(FLAG_MSAA_4X_HINT | FLAG_WINDOW_RESIZABLE);
    InitWindow(0, 0, "@PROJECT_NAME@");  // 0 x 0: the whole screen
    SetTargetFPS(60);
    uiInit();

    static App app;  // static: the scan thread writes into its registry until shutdown
    platform::init(&app.registry);

    while (!WindowShouldClose()) {
        uiFrame();
        refresh(app);
        if (IsKeyPressed(KEY_BACK) && app.detailOpen) app.detailOpen = false;

        BeginDrawing();
        ClearBackground(pal::bg);
        const Rectangle header{0, U(4), ui.width, U(60)};
        const float navHeight = U(56);
        const Rectangle nav{0, ui.height - navHeight, ui.width, navHeight};
        float top = header.y + header.height;
        if (!app.detailOpen) {
            drawHeader(app, header);
            top += drawBanner({0, top, ui.width, 0});
        } else {
            top = U(4);
        }
        const Rectangle content{0, top, ui.width, nav.y - top};
        if (app.detailOpen) {
            drawDetail(app, content);
        } else {
            switch (app.tab) {
                case kDevices: drawDevices(app, content); break;
                case kRadar: drawRadar(app, content); break;
                default: drawAdapter(app, content); break;
            }
        }
        drawNav(app, nav);
        drawToast(app);
        EndDrawing();
    }

    platform::shutdown();
    uiQuit();
    CloseWindow();
    return 0;
}
