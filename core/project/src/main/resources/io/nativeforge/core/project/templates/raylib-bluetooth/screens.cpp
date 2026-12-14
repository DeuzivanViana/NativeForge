// The three tabs: the device list, the proximity radar and the adapter page.
#include "app.h"

#include <algorithm>
#include <cmath>
#include <map>

using namespace halo;

namespace {

uint32_t hashText(const std::string& text) {
    uint32_t h = 2166136261u;  // FNV-1a
    for (char c : text) h = (h ^ static_cast<uint8_t>(c)) * 16777619u;
    return h;
}

const char* transportName(int transports) {
    return transports == (kLe | kClassic) ? "DUAL" : transports == kClassic ? "BR/EDR" : "LE";
}

Color tagColor(const std::string& tag) {
    if (tag == "TRACKER") return pal::red;
    if (tag == "BEACON") return pal::teal;
    if (tag == "SENSOR") return pal::green;
    if (tag == "PAIRING" || tag == "AUDIO") return pal::violet;
    return pal::dim;
}

std::vector<float> recentRssi(const Device& d, size_t count) {
    std::vector<float> values;
    const size_t from = d.samples.size() > count ? d.samples.size() - count : 0;
    for (size_t i = from; i < d.samples.size(); i++) values.push_back(d.samples[i].rssi);
    return values;
}

void openDevice(App& app, const std::string& address) {
    app.selected = address;
    app.detailOpen = true;
    app.detailScroll = Scroll();
}

void emptyState(Rectangle area, const char* title, const char* detail) {
    const Vector2 c{area.x + area.width / 2, area.y + area.height * 0.38f};
    for (int i = 0; i < 3; i++) {
        const float phase = std::fmod(ui.time / 2.4f + i / 3.0f, 1.0f);
        DrawRing(c, U(10) + U(60) * phase - std::max(1.0f, U(1.2f)), U(10) + U(60) * phase, 0, 360, 64,
                 alpha(pal::accent, 0.5f * (1 - phase)));
    }
    DrawCircleV(c, U(6), pal::accent);
    drawTextCenter(title, c.x, c.y + U(84), U(14), pal::text, Face::Bold);
    drawTextCenter(detail, c.x, c.y + U(104), U(11), pal::dim);
}

}  // namespace

// ---------------------------------------------------------------- devices

void drawDevices(App& app, Rectangle area) {
    const double t = now();
    const float x = U(16), w = area.width - U(32);
    float y = area.y + U(2);

    int live = 0, trackers = 0;
    for (const Device& d : app.devices) {
        if (t - d.lastSeen < 10) live++;
        if (d.isTracker()) trackers++;
    }
    const float rate = app.stats.rate.empty() ? 0 : app.stats.rate.back();
    const std::string count = format("%zu devices", app.devices.size());
    drawText(count, x + U(2), y + U(4), U(14), pal::text, Face::Bold);
    std::string detail = format("%d live", live);
    if (trackers) detail += format(" · %d tracker%s", trackers, trackers > 1 ? "s" : "");
    detail += format(" · %.0f/s", rate);
    drawText(detail, x + U(10) + textWidth(count, U(14), Face::Bold), y + U(6), U(11), pal::dim);
    static const char* const sorts[] = {"Signal", "Newest", "Name"};
    const std::string sortLabel = std::string("Sort: ") + sorts[app.sort];
    const float sw = textWidth(sortLabel, U(11)) + U(20);
    if (chip({x + w - sw, y, sw, U(26)}, sortLabel, false)) app.sort = static_cast<Sort>((app.sort + 1) % kSortCount);
    y += U(34);

    static const char* const filters[] = {"All", "BLE", "Classic", "Named", "Beacons", "Trackers"};
    float total = 0;
    for (const char* f : filters) total += textWidth(f, U(11)) + U(20);
    const float gap = std::max(U(4), std::min(U(8), (w - total) / (kFilterCount - 1)));
    float cx = x;
    for (int i = 0; i < kFilterCount; i++) {
        const float cw = textWidth(filters[i], U(11)) + U(20);
        if (chip({cx, y, cw, U(28)}, filters[i], app.filter == i)) {
            app.filter = static_cast<Filter>(i);
            app.listScroll = Scroll();
            app.lastSnapshot = 0;
        }
        cx += cw + gap;
    }
    y += U(38);

    const Rectangle list{0, y, area.width, area.y + area.height - y};
    if (app.view.empty()) {
        emptyState(list, app.devices.empty() ? "Listening…" : "Nothing matches this filter",
                   app.devices.empty() ? "Devices appear as soon as they advertise" : "Try another filter");
        return;
    }
    const float rowH = U(74), gapH = U(8);
    app.listScroll.content = app.view.size() * (rowH + gapH) + U(8);
    app.listScroll.update(list);
    beginClip(list);
    for (size_t i = 0; i < app.view.size(); i++) {
        const float ry = list.y + i * (rowH + gapH) - app.listScroll.offset;
        if (ry + rowH < list.y || ry > list.y + list.height) continue;
        const Device& d = app.devices[app.view[i]];
        const Rectangle row{x, ry, w, rowH};
        const bool stale = t - d.lastSeen > 10;
        card(row);
        if (d.isTracker()) roundRect({row.x, row.y + U(14), U(3), rowH - U(28)}, U(1.5f), pal::red);
        signalArcs({row.x + U(30), row.y + rowH / 2}, U(19), stale ? -127 : d.smooth, t - d.lastSeen < 0.12);

        const float textX = row.x + U(58), right = row.x + row.width - U(14);
        drawTextFit(d.title(), textX, row.y + U(11), U(14), stale ? pal::dim : pal::text, row.width - U(150), Face::Bold);
        const std::string value = format("%.0f", stale ? d.rssi : d.smooth);
        drawText("dBm", right - textWidth("dBm", U(9.5f)), row.y + U(16), U(9.5f), pal::faint);
        drawTextRight(value, right - textWidth("dBm", U(9.5f)) - U(3), row.y + U(9), U(18), stale ? pal::faint : rssiColor(d.smooth), Face::Bold);

        const float addressW = drawTextFit(d.address, textX, row.y + U(32), U(10.5f), pal::dim, U(120), Face::Mono);
        float px = textX + addressW + U(6);
        px += pill(px, row.y + U(31), addressKindShort(d.kind), pal::dim, 8.5f) + U(4);
        const std::string where = stale ? agoText(t - d.lastSeen) : "≈ " + distanceText(d.distance());
        drawTextRight(where, right, row.y + U(33), U(10.5f), pal::dim);

        float tx = textX;
        const float tagY = row.y + U(50);
        tx += pill(tx, tagY, transportName(d.transports), pal::accent, 8.5f) + U(4);
        for (const std::string& tag : tagNames(d.analysis.tags)) {
            if (tx + pillWidth(tag, 8.5f) > right - U(70)) break;
            tx += pill(tx, tagY, tag, tagColor(tag), 8.5f) + U(4);
        }
        const std::string source = d.vendor ? d.vendor : d.analysis.brand;
        if (!source.empty() && tx + U(30) < right - U(70)) drawTextFit(source, tx + U(2), tagY + U(2), U(10), pal::faint, right - U(72) - tx);
        sparkline({right - U(60), tagY, U(60), U(14)}, recentRssi(d, 40), -100, -30, stale ? pal::faint : rssiColor(d.smooth));

        if (tapped(row)) openDevice(app, d.address);
    }
    endClip();
}

// ---------------------------------------------------------------- radar

void drawRadar(App& app, Rectangle area) {
    const double t = now();
    const float size = std::min(area.width - U(32), area.height - U(170));
    const Vector2 c{area.x + area.width / 2, area.y + U(8) + size / 2};
    const float radius = size / 2;
    constexpr float kMaxMetres = 30;
    auto radiusFor = [&](float metres) {
        if (metres < 0) return radius;
        return radius * std::log10(1 + std::min(metres, kMaxMetres)) / std::log10(1 + kMaxMetres);
    };

    DrawCircleV(c, radius, alpha(pal::surface, 0.9f));
    for (float m : {0.5f, 1.0f, 2.0f, 5.0f, 10.0f, 30.0f}) {
        const float r = radiusFor(m);
        DrawRing(c, r - std::max(1.0f, U(0.6f)), r, 0, 360, 96, alpha(pal::line, 0.9f));
        drawText(m < 1 ? "0.5 m" : format("%.0f m", m), c.x + U(4), c.y - r + U(2), U(9), pal::faint);
    }
    DrawLineEx({c.x - radius, c.y}, {c.x + radius, c.y}, std::max(1.0f, U(0.5f)), alpha(pal::line, 0.6f));
    DrawLineEx({c.x, c.y - radius}, {c.x, c.y + radius}, std::max(1.0f, U(0.5f)), alpha(pal::line, 0.6f));
    // The sweep is decoration: it only shows the scan is running.
    if (app.scanning) {
        const float sweep = std::fmod(ui.time * 90.0f, 360.0f);
        for (int i = 0; i < 12; i++) DrawCircleSector(c, radius, sweep - i * 3 - 3, sweep - i * 3, 4, alpha(pal::accent, 0.10f * (1 - i / 12.0f)));
    }
    DrawCircleV(c, U(5), pal::accent);

    const Device* focus = findDevice(app, app.radarFocus);
    std::vector<const Device*> nearest;
    for (int index : app.view) {
        const Device& d = app.devices[index];
        if (t - d.lastSeen > 30) continue;
        nearest.push_back(&d);
        const float angle = (hashText(d.address) % 3600) / 10.0f * DEG2RAD;
        const float r = radiusFor(d.distance());
        const Vector2 p{c.x + std::cos(angle) * r, c.y + std::sin(angle) * r};
        const Color color = d.isTracker() ? pal::red : rssiColor(d.smooth);
        const float age = static_cast<float>(t - d.lastSeen);
        if (age < 0.6f) DrawCircleV(p, U(5) + U(10) * age / 0.6f, alpha(color, 0.35f * (1 - age / 0.6f)));
        DrawCircleV(p, focus == &d ? U(7) : U(4.5f), alpha(color, age > 10 ? 0.35f : 1.0f));
        if (focus == &d) DrawRing(p, U(9), U(10.5f), 0, 360, 32, color);
        if (ui.released && !ui.dragging && !ui.consumed && CheckCollisionPointCircle(ui.pointer, p, U(16))) {
            app.radarFocus = d.address;
            ui.consumed = true;
        }
    }

    // Below the radar: the focused device, then the nearest ones.
    float y = c.y + radius + U(14);
    const float x = U(16), w = area.width - U(32);
    if (focus != nullptr) {
        const Rectangle box{x, y, w, U(58)};
        card(box);
        signalArcs({box.x + U(26), box.y + box.height / 2}, U(16), focus->smooth, t - focus->lastSeen < 0.12);
        drawTextFit(focus->title(), box.x + U(50), box.y + U(11), U(13.5f), pal::text, w - U(150), Face::Bold);
        drawText(focus->address, box.x + U(50), box.y + U(32), U(10.5f), pal::dim, Face::Mono);
        drawTextRight(format("%.0f dBm  ≈ %s", focus->smooth, distanceText(focus->distance()).c_str()), box.x + w - U(32),
                      box.y + U(13), U(12), rssiColor(focus->smooth), Face::Bold);
        drawTextRight("details", box.x + w - U(32), box.y + U(33), U(10.5f), pal::accent);
        chevron({box.x + w - U(18), box.y + box.height / 2}, U(10), false, pal::accent);
        if (tapped(box)) openDevice(app, focus->address);
        y += box.height + U(10);
    } else {
        drawTextCenter("Tap a dot to identify it", area.width / 2, y + U(4), U(11.5f), pal::dim);
        y += U(26);
    }
    std::sort(nearest.begin(), nearest.end(), [](const Device* a, const Device* b) { return a->smooth > b->smooth; });
    for (size_t i = 0; i < nearest.size() && y + U(26) < area.y + area.height - U(22); i++) {
        const Device& d = *nearest[i];
        const Rectangle row{x, y, w, U(24)};
        DrawCircleV({x + U(8), y + U(12)}, U(4), d.isTracker() ? pal::red : rssiColor(d.smooth));
        drawTextFit(d.title(), x + U(20), y + U(5), U(12), pal::text, w * 0.55f);
        drawTextRight(format("%.0f dBm", d.smooth), x + w - U(70), y + U(5), U(11.5f), pal::dim);
        drawTextRight(distanceText(d.distance()), x + w, y + U(5), U(11.5f), pal::text, Face::Bold);
        if (tapped(row)) app.radarFocus = d.address;
        y += U(26);
    }
    drawTextCenter("Distance is estimated from RSSI; the angle is not a direction.", area.width / 2,
                   area.y + area.height - U(18), U(9.5f), pal::faint);
}

// ---------------------------------------------------------------- adapter

namespace {

constexpr float kPadUnits = 14;

float sectionTitle(const std::string& text, float x, float y) {
    drawText(text, x, y, U(11), pal::dim, Face::Bold);
    return U(22);
}

float keyValue(const std::string& key, const std::string& value, float x, float y, float w, Face face = Face::Sans) {
    drawText(key, x, y, U(12), pal::dim);
    const float valueX = x + std::min(U(130), w * 0.42f);
    const float h = drawWrapped(value.empty() ? "--" : value, valueX, y, U(12), pal::text, x + w - valueX, face);
    return std::max(U(22), h + U(6));
}

}  // namespace

void drawAdapter(App& app, Rectangle area) {
    const double t = now();
    const AdapterInfo& info = app.adapter;
    app.adapterScroll.update(area);
    beginClip(area);
    const float x = U(16), w = area.width - U(32), pad = U(kPadUnits);
    const float start = area.y + U(4) - app.adapterScroll.offset;
    float y = start;

    // Each card is measured first and drawn before its rows, which would be covered otherwise.
    // ---- this phone
    {
        y += sectionTitle("THIS PHONE", x + U(4), y);
        const float top = y;
        const bool hidden = info.address == "02:00:00:00:00:00";
        struct Row {
            std::string key, value;
            Face face;
        };
        std::vector<Row> rows = {
            {"Phone", info.phone, Face::Sans},
            {"Android", info.sdk ? format("%s (API %d)", info.android.c_str(), info.sdk) : info.android, Face::Sans},
            {"Adapter name", info.name, Face::Sans},
            {"Adapter address", hidden ? "hidden by Android since 6.0" : info.address, Face::Mono},
        };
        float height = pad * 2 + rows.size() * U(22);
        card({x, top, w, height});
        float iy = top + pad;
        for (const Row& row : rows) iy += keyValue(row.key, row.value, x + pad, iy, w - pad * 2, row.face);
        y = top + height + U(16);
    }

    // ---- controller features
    {
        y += sectionTitle("CONTROLLER", x + U(4), y);
        struct Feature {
            const char* name;
            const char* detail;
            int state;
        };
        const Feature features[] = {
            {"LE 2M PHY", "twice the data rate (Bluetooth 5)", info.known ? info.le2M : -1},
            {"LE Coded PHY", "long range, ~4x the reach (Bluetooth 5)", info.known ? info.leCoded : -1},
            {"Extended advertising", "payloads up to 1650 bytes, secondary channels", info.known ? info.extendedAdvertising : -1},
            {"Periodic advertising", "synchronised broadcasts (Auracast, ESL)", info.known ? info.periodicAdvertising : -1},
            {"Multiple advertisement", "several advertising sets at once", info.known ? info.multipleAdvertisement : -1},
            {"Offloaded filtering", "scan filters run in the controller", info.known ? info.offloadedFiltering : -1},
            {"Offloaded batching", "results batched in the controller", info.known ? info.offloadedBatching : -1},
            {"LE Audio", "LC3, broadcast audio (Android 13+)", info.leAudio},
        };
        const float rowH = U(40);
        const int count = sizeof features / sizeof features[0];
        const float height = pad * 2 + count * rowH + U(22);
        const float top = y;
        card({x, top, w, height});
        float iy = top + pad;
        for (const Feature& f : features) {
            checkMark({x + pad + U(11), iy + U(14)}, U(11), f.state);
            drawText(f.name, x + pad + U(32), iy + U(2), U(12.5f), pal::text);
            drawTextFit(f.detail, x + pad + U(32), iy + U(19), U(10), pal::dim, w - pad * 2 - U(32));
            iy += rowH;
        }
        drawText(info.maxAdvertisingDataLength ? format("Max advertising data: %d bytes", info.maxAdvertisingDataLength)
                                               : std::string("Max advertising data: unknown"),
                 x + pad, iy + U(2), U(11), pal::dim);
        y = top + height + U(16);
    }

    // ---- scan settings
    {
        y += sectionTitle("SCAN", x + U(4), y);
#if defined(__ANDROID__)
        const bool android = true;  // demo mode can be switched off only where there is a radio
#else
        const bool android = false;
#endif
        const float rowH = U(46);
        const int rows = android ? 4 : 3;
        const float height = pad * 2 + rows * rowH + U(40);
        const float top = y;
        card({x, top, w, height});
        float iy = top + pad;
        toggle({x + pad, iy, w - pad * 2, rowH - U(6)}, "Bluetooth Low Energy", "advertisements: beacons, wearables, phones", app.le);
        iy += rowH;
        toggle({x + pad, iy, w - pad * 2, rowH - U(6)}, "Classic inquiry", "discoverable BR/EDR devices; can disturb audio", app.classic);
        iy += rowH;
        toggle({x + pad, iy, w - pad * 2, rowH - U(6)}, "Low latency", "listen all the time: more results, more battery", app.lowLatency);
        iy += rowH;
        if (android) {
            bool demo = platform::demo();
            if (toggle({x + pad, iy, w - pad * 2, rowH - U(6)}, "Demo mode", "simulated devices instead of the radio", demo)) {
                platform::setDemo(demo);
                app.registry.clear();
                app.version = 0;
            }
            iy += rowH;
        }
        drawText("Forget devices", x + pad, iy + U(8), U(12), pal::dim);
        float cx = x + w - pad;
        for (int i = 2; i >= 0; i--) {
            const float cw = textWidth(kForgetNames[i], U(11)) + U(18);
            cx -= cw;
            if (chip({cx, iy + U(2), cw, U(28)}, kForgetNames[i], app.forget == i)) app.forget = i;
            cx -= U(6);
        }
        y = top + height + U(16);
    }

    // ---- activity
    {
        y += sectionTitle("ACTIVITY", x + U(4), y);
        const float top = y;
        const float height = U(kPadUnits * 2 + 272);
        card({x, top, w, height});
        float iy = top + pad;
        const float rate = app.stats.rate.empty() ? 0 : app.stats.rate.back();
        drawText(format("%.0f", rate), x + pad, iy, U(26), pal::text, Face::Bold);
        drawText("reports / s", x + pad + textWidth(format("%.0f", rate), U(26), Face::Bold) + U(6), iy + U(11), U(11), pal::dim);
        const double running = app.stats.started > 0 ? t - app.stats.started : 0;
        drawTextRight(format("%llu total · %llu BLE · %llu Classic", static_cast<unsigned long long>(app.stats.packets),
                             static_cast<unsigned long long>(app.stats.leReports), static_cast<unsigned long long>(app.stats.classicReports)),
                      x + w - pad, iy + U(4), U(10.5f), pal::dim);
        drawTextRight(running > 0 ? "for " + agoText(running).substr(0, agoText(running).size() - 4) : std::string(""), x + w - pad,
                      iy + U(19), U(10.5f), pal::faint);
        iy += U(36);
        float peak = 10;
        for (float v : app.stats.rate) peak = std::max(peak, v);
        sparkline({x + pad, iy, w - pad * 2, U(46)}, app.stats.rate, 0, peak * 1.15f, pal::accent);
        iy += U(58);

        // Address types: how many devices hide behind rotating private addresses.
        std::map<AddressKind, int> kinds;
        for (const Device& d : app.devices) kinds[d.kind]++;
        drawText("Address types", x + pad, iy, U(11), pal::dim, Face::Bold);
        iy += U(18);
        const AddressKind order[] = {AddressKind::Public, AddressKind::RandomStatic, AddressKind::Resolvable, AddressKind::NonResolvable,
                                     AddressKind::Random, AddressKind::Unknown};
        const Color colors[] = {pal::accent, pal::teal, pal::violet, pal::amber, pal::dim, pal::faint};
        float bx = x + pad;
        const float barW = w - pad * 2;
        const float n = std::max<size_t>(1, app.devices.size());
        for (int i = 0; i < 6; i++) {
            const float part = barW * kinds[order[i]] / n;
            if (part > 0) DrawRectangleRec({bx, iy, part, U(8)}, colors[i]);
            bx += part;
        }
        iy += U(14);
        float lx = x + pad;
        for (int i = 0; i < 6; i++) {
            if (kinds[order[i]] == 0) continue;
            const std::string label = format("%s %d", addressKindShort(order[i]), kinds[order[i]]);
            DrawCircleV({lx + U(4), iy + U(7)}, U(3.5f), colors[i]);
            drawText(label, lx + U(11), iy + U(1), U(10.5f), pal::dim);
            lx += textWidth(label, U(10.5f)) + U(22);
        }
        iy += U(26);

        // RSSI histogram, 5 dB bins from -100 to -30 dBm.
        drawText("Signal distribution", x + pad, iy, U(11), pal::dim, Face::Bold);
        iy += U(18);
        int bins[14] = {};
        int most = 1;
        for (const Device& d : app.devices) {
            const int bin = std::clamp(static_cast<int>((d.smooth + 100) / 5), 0, 13);
            most = std::max(most, ++bins[bin]);
        }
        const float binW = (w - pad * 2) / 14, chartH = U(54);
        for (int i = 0; i < 14; i++) {
            const float h = chartH * bins[i] / most;
            roundRect({x + pad + i * binW + U(1.5f), iy + chartH - h, binW - U(3), std::max(h, U(2))}, U(2),
                      bins[i] ? rssiColor(-100 + i * 5 + 2.5f) : pal::line);
        }
        iy += chartH + U(4);
        drawText("-100", x + pad, iy, U(9), pal::faint);
        drawTextCenter("-65", x + w / 2, iy, U(9), pal::faint);
        drawTextRight("-30 dBm", x + w - pad, iy, U(9), pal::faint);
        iy += U(20);

        // Who made what is around.
        std::map<std::string, int> brands;
        for (const Device& d : app.devices) {
            const std::string brand = !d.analysis.brand.empty() ? d.analysis.brand : d.vendor ? d.vendor : "";
            if (!brand.empty()) brands[brand]++;
        }
        std::vector<std::pair<int, std::string>> top3;
        for (const auto& [brand, count] : brands) top3.push_back({count, brand});
        std::sort(top3.rbegin(), top3.rend());
        std::string line = "Top makers: ";
        for (size_t i = 0; i < top3.size() && i < 4; i++) line += format("%s%s %d", i ? ", " : "", top3[i].second.c_str(), top3[i].first);
        drawTextFit(top3.empty() ? std::string("Top makers: --") : line, x + pad, iy, U(11), pal::text, w - pad * 2);
        y = top + height + U(16);
    }

    // ---- paired devices
    if (!info.bonded.empty()) {
        y += sectionTitle("PAIRED WITH THIS PHONE", x + U(4), y);
        const float top = y;
        const float height = pad * 2 + info.bonded.size() * U(22);
        card({x, top, w, height});
        float iy = top + pad;
        for (const std::string& entry : info.bonded) {
            drawTextFit(entry, x + pad, iy, U(11.5f), pal::text, w - pad * 2, Face::Mono);
            iy += U(22);
        }
        y = top + height + U(16);
    }

    const float bw = (w - U(10)) / 2;
    if (button({x, y, bw, U(40)}, "Copy CSV", true)) {
        platform::copyText(devicesCsv(app));
        showToast(app, format("%zu devices copied as CSV", app.devices.size()));
    }
    if (button({x + bw + U(10), y, bw, U(40)}, "Clear list")) {
        app.registry.clear();
        app.version = 0;
        app.lastSnapshot = 0;
    }
    y += U(56);
    drawWrapped(format("Fonts: %s, %s. Vendors: %d OUI prefixes. Scan error code: %d.", ui.sansName.c_str(), ui.monoName.c_str(),
                       ouiCount(), info.scanError),
                x + U(4), y, U(9.5f), pal::faint, w - U(8));
    y += U(40);
    app.adapterScroll.content = y - start;
    endClip();
}
